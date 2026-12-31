#include "server.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <list>
#include <mutex>
#include <thread>

#include "protocol.h"
#include "sockets.h"

namespace tangoprojector
{
	namespace
	{
		using steady = std::chrono::steady_clock;

		constexpr std::size_t max_clients = 40;            // select() on Windows takes 64 sockets
		constexpr std::size_t max_request = 8 * 1024;
		constexpr std::size_t max_backlog = 256 * 1024;    // of events, before a stuck screen is dropped
		constexpr auto request_timeout = std::chrono::seconds(10);
		constexpr auto send_timeout = std::chrono::seconds(60);

		struct client
		{
			socket_t s = no_socket;
			std::string in, out;
			std::size_t sent = 0;
			bool answered = false;   //!< the request has been read
			bool events = false;     //!< stays open
			bool finished = false;   //!< everything sent, waiting for the other side to close
			bool dead = false;
			steady::time_point last = steady::now();   //!< of any progress
		};

		std::string response(const char * status, const std::string & type, const char * cache, const std::string & body)
		{
			return std::string("HTTP/1.1 ") + status + "\r\nContent-Type: " + type + "\r\nContent-Length: " +
				std::to_string(body.size()) + "\r\nCache-Control: " + cache +
				"\r\nX-Content-Type-Options: nosniff\r\nConnection: close\r\n\r\n" + body;
		}

		std::string event(const state & s) { return "data: " + to_json(s) + "\n\n"; }

		socket_t open_bound(int type, std::uint32_t address, unsigned short port)
		{
			const socket_t s = ::socket(AF_INET, type, 0);
			if (s == no_socket) return s;
			const int on = 1;
#ifdef _WIN32
			// Otherwise a second program could take over the port.
			::setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char *>(&on), sizeof on);
#else
			::setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
#endif
			sockaddr_in a = make_address(address, port);
			if (::bind(s, reinterpret_cast<sockaddr *>(&a), sizeof a) != 0 || !set_nonblocking(s))
			{
				close_socket(s);
				return no_socket;
			}
			return s;
		}
	}

	picture_ptr picture_from(std::string bytes)
	{
		const auto starts = [&](const char * magic, std::size_t n, std::size_t at = 0)
		{ return bytes.size() >= at + n && std::memcmp(bytes.data() + at, magic, n) == 0; };

		auto p = std::make_shared<picture>();
		if (starts("\xFF\xD8\xFF", 3)) p->mime = "image/jpeg";
		else if (starts("\x89PNG", 4)) p->mime = "image/png";
		else if (starts("GIF8", 4)) p->mime = "image/gif";
		else if (starts("BM", 2)) p->mime = "image/bmp";
		else if (starts("RIFF", 4) && starts("WEBP", 4, 8)) p->mime = "image/webp";
		else return nullptr;

		std::uint64_t h = 14695981039346656037ull;   // FNV-1a
		for (const char c : bytes) h = (h ^ static_cast<unsigned char>(c)) * 1099511628211ull;
		static const char digits[] = "0123456789abcdef";
		for (int i = 60; i >= 0; i -= 4) p->id += digits[(h >> i) & 15];
		p->bytes = std::move(bytes);
		return p;
	}

	struct server::impl
	{
		std::string page;
		sockets_library library;

		std::thread thread;
		std::atomic<bool> quit{ false };
		unsigned short port = 0;
		std::string reply;               // to discovery
		socket_t listener = no_socket;
		socket_t discovery = no_socket;
		socket_t wake = no_socket;       // a datagram to itself interrupts select()
		std::list<client> clients;       // the thread's

		std::mutex mutex;                // guards the rest
		state current;
		steady::time_point current_at = steady::now();   // when its position was right
		bool changed = false;
		std::vector<picture_ptr> pictures;   // the latest few; the last is the current one

		//! `current` with the position as it is now. The mutex is held.
		state current_now() const
		{
			state s = current;
			if (s.playing) s.position += std::chrono::duration<double>(steady::now() - current_at).count();
			return s;
		}

		void interrupt()
		{
			sockaddr_in a{};
			socklen_t n = sizeof a;
			if (wake != no_socket && ::getsockname(wake, reinterpret_cast<sockaddr *>(&a), &n) == 0)
				::sendto(wake, "x", 1, 0, reinterpret_cast<sockaddr *>(&a), n);
		}

		void close_all()
		{
			for (socket_t * s : { &listener, &discovery, &wake })
				if (*s != no_socket) { close_socket(*s); *s = no_socket; }
			// A connection that is still closing would keep start() from having the
			// port again, as it is exclusive on Windows. The screens reconnect.
			for (client & c : clients) { reset_on_close(c.s); close_socket(c.s); }
			clients.clear();
		}

		void answer(client & c)
		{
			c.answered = true;
			const std::string line = c.in.substr(0, c.in.find("\r\n"));
			const std::size_t a = line.find(' '), b = line.find(' ', a + 1);
			if (a == std::string::npos || b == std::string::npos)
			{
				c.out = response("400 Bad Request", "text/plain", "no-store", "");
				return;
			}
			if (line.compare(0, a, "GET") != 0)
			{
				c.out = response("405 Method Not Allowed", "text/plain", "no-store", "");
				return;
			}
			std::string path = line.substr(a + 1, b - a - 1);
			path = path.substr(0, path.find('?'));
			static const std::string pictures_at = "/picture/";
			if (path == "/")
				c.out = response("200 OK", "text/html; charset=utf-8", "no-store", page);
			else if (path == "/events")
			{
				c.events = true;
				std::lock_guard<std::mutex> lock(mutex);
				c.out = "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\nCache-Control: no-store\r\n"
				        "Connection: close\r\n\r\nretry: 2000\n" + event(current_now());
			}
			else if (path.compare(0, pictures_at.size(), pictures_at) == 0)
			{
				picture_ptr found;
				{
					std::lock_guard<std::mutex> lock(mutex);
					for (const picture_ptr & p : pictures)
						if (path.compare(pictures_at.size(), std::string::npos, p->id) == 0) found = p;
				}
				c.out = found ? response("200 OK", found->mime, "max-age=86400, immutable", found->bytes)
				              : response("404 Not Found", "text/plain", "no-store", "");
			}
			else
				c.out = response("404 Not Found", "text/plain", "no-store", "");
		}

		void receive(client & c)
		{
			char buf[4096];
			const int n = static_cast<int>(::recv(c.s, buf, sizeof buf, 0));
			if (n < 0) { c.dead = !would_block(); return; }
			if (n == 0) { c.dead = true; return; }
			if (c.answered) return;   // nothing more is expected
			c.in.append(buf, static_cast<std::size_t>(n));
			if (c.in.find("\r\n\r\n") != std::string::npos) answer(c);
			else if (c.in.size() > max_request) c.dead = true;
		}

		void send(client & c)
		{
			while (c.sent < c.out.size())
			{
				const std::size_t left = (std::min)(c.out.size() - c.sent, std::size_t(256 * 1024));
				const int n = static_cast<int>(::send(c.s, c.out.data() + c.sent, static_cast<int>(left), send_flags));
				if (n < 0) { c.dead = !would_block(); return; }
				c.sent += static_cast<std::size_t>(n);
				c.last = steady::now();
			}
			c.out.clear();
			c.sent = 0;
			if (c.answered && !c.events && !c.finished)
			{
				// Closing now could reset the connection under data the other
				// side has not read yet; let it close first.
				shutdown_send(c.s);
				c.finished = true;
			}
		}

		void accept_one()
		{
			client c;
			c.s = ::accept(listener, nullptr, nullptr);
			if (c.s == no_socket) return;
			if (clients.size() >= max_clients || !set_nonblocking(c.s)) { close_socket(c.s); return; }
			prepare_connection(c.s);
			clients.push_back(std::move(c));
		}

		void answer_discovery()
		{
			char buf[64];
			sockaddr_in from{};
			socklen_t length = sizeof from;
			const int n = static_cast<int>(::recvfrom(discovery, buf, sizeof buf, 0, reinterpret_cast<sockaddr *>(&from), &length));
			if (n == static_cast<int>(sizeof discovery_query - 1) && std::memcmp(buf, discovery_query, sizeof discovery_query - 1) == 0)
				::sendto(discovery, reply.data(), static_cast<int>(reply.size()), 0, reinterpret_cast<sockaddr *>(&from), length);
		}

		void run()
		{
			steady::time_point last_ping = steady::now();
			while (!quit)
			{
				fd_set readable, writable;
				FD_ZERO(&readable);
				FD_ZERO(&writable);
				socket_t top = 0;
				const auto add = [&](socket_t s, fd_set & set) { FD_SET(s, &set); top = (std::max)(top, s); };
				add(listener, readable);
				add(wake, readable);
				if (discovery != no_socket) add(discovery, readable);
				for (client & c : clients)
				{
					add(c.s, readable);
					if (!c.out.empty()) add(c.s, writable);
				}
				timeval timeout{ 1, 0 };
				if (::select(static_cast<int>(top) + 1, &readable, &writable, nullptr, &timeout) < 0)
				{
					std::this_thread::sleep_for(std::chrono::milliseconds(100));
					continue;
				}

				if (FD_ISSET(wake, &readable))
				{
					char buf[16];
					while (::recv(wake, buf, sizeof buf, 0) > 0) {}
				}
				if (discovery != no_socket && FD_ISSET(discovery, &readable)) answer_discovery();
				for (client & c : clients)
					if (FD_ISSET(c.s, &readable)) receive(c);

				std::string news;
				{
					std::lock_guard<std::mutex> lock(mutex);
					if (changed) news = event(current_now());
					changed = false;
				}
				const auto time = steady::now();
				if (time - last_ping >= std::chrono::seconds(ping_seconds))
				{
					last_ping = time;
					news += "event: ping\ndata: 1\n\n";
				}
				for (client & c : clients)
				{
					if (c.events) c.out += news;
					if (!c.dead && !c.out.empty()) send(c);
					if (c.events ? c.out.size() - c.sent > max_backlog
					             : time - c.last > (c.answered && !c.finished ? send_timeout : request_timeout))
						c.dead = true;
				}
				for (auto i = clients.begin(); i != clients.end();)
				{
					if (i->dead) { close_socket(i->s); i = clients.erase(i); }
					else ++i;
				}
				if (FD_ISSET(listener, &readable)) accept_one();
			}
		}
	};

	server::server(std::string page) : m(new impl) { m->page = std::move(page); }
	server::~server() { stop(); }
	unsigned short server::port() const { return m->port; }

	std::string server::start(unsigned short port, bool network)
	{
		stop();
		const std::uint32_t address = network ? INADDR_ANY : INADDR_LOOPBACK;
		m->listener = open_bound(SOCK_STREAM, address, port);
		if (m->listener == no_socket || ::listen(m->listener, 16) != 0)
		{
			m->close_all();
			return "port " + std::to_string(port) + " is in use by another program";
		}
		m->wake = open_bound(SOCK_DGRAM, INADDR_LOOPBACK, 0);
		if (m->wake == no_socket)
		{
			m->close_all();
			return "could not create a socket";
		}
		// Without it the screens still work, with the address typed in.
		m->discovery = open_bound(SOCK_DGRAM, address, discovery_port);

		char name[256] = "";
		::gethostname(name, sizeof name - 1);
		m->reply = discovery_reply + std::to_string(port) + ' ' + name;
		m->port = port;
		m->quit = false;
		m->thread = std::thread([this] { m->run(); });
		return std::string();
	}

	void server::stop()
	{
		if (m->thread.joinable())
		{
			m->quit = true;
			m->interrupt();
			m->thread.join();
		}
		m->close_all();
		m->port = 0;
	}

	void server::publish(state s, picture_ptr p)
	{
		s.picture = p ? "/picture/" + p->id : std::string();
		{
			std::lock_guard<std::mutex> lock(m->mutex);
			if (p)
			{
				auto & all = m->pictures;
				all.erase(std::remove_if(all.begin(), all.end(), [&](const picture_ptr & q) { return q->id == p->id; }), all.end());
				all.push_back(p);
				if (all.size() > 4) all.erase(all.begin());
			}
			const state before = m->current_now();
			const bool news = !s.same_scene(before) || s.playing != before.playing || s.length != before.length ||
				std::abs(s.position - before.position) > 0.5;
			if (!news) return;
			m->current = s;
			m->current_at = steady::now();
			m->changed = true;
		}
		if (m->thread.joinable()) m->interrupt();
	}
}
