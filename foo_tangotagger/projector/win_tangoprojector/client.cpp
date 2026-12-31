#include "client.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

#include "protocol.h"
#include "server.h"   // local_addresses

namespace tangoprojector
{
	namespace
	{
		constexpr std::size_t max_picture = 64 * 1024 * 1024;

		bool readable(socket_t s, int milliseconds)
		{
			fd_set set;
			FD_ZERO(&set);
			FD_SET(s, &set);
			const timeval t{ milliseconds / 1000, (milliseconds % 1000) * 1000 };
			return ::select(0, &set, nullptr, nullptr, &t) > 0;
		}

		endpoint parse_address(const std::string & address)
		{
			endpoint e;
			e.port = default_port;
			std::string s = address;
			const std::size_t scheme = s.find("://");   // copied from the browser
			if (scheme != std::string::npos) s.erase(0, scheme + 3);
			s = s.substr(0, s.find('/'));
			const std::size_t colon = s.find(':');
			e.host = s.substr(0, colon);
			if (colon != std::string::npos)
			{
				const int port = std::atoi(s.c_str() + colon + 1);
				if (port > 0 && port < 65536) e.port = static_cast<unsigned short>(port);
			}
			return e;
		}
	}

	std::vector<endpoint> discover(int milliseconds)
	{
		// From every address, as a broadcast otherwise leaves through one
		// network only.
		std::vector<std::string> from = local_addresses();
		from.insert(from.begin(), "127.0.0.1");
		std::vector<socket_t> sockets;
		for (const std::string & address : from)
		{
			if (sockets.size() >= 32) break;
			const socket_t s = ::socket(AF_INET, SOCK_DGRAM, 0);
			if (s == no_socket) continue;
			sockaddr_in a = make_address(0, 0);
			::inet_pton(AF_INET, address.c_str(), &a.sin_addr);
			const BOOL on = TRUE;
			::setsockopt(s, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char *>(&on), sizeof on);
			if (::bind(s, reinterpret_cast<sockaddr *>(&a), sizeof a) != 0 || !set_nonblocking(s)) { close_socket(s); continue; }
			const sockaddr_in to = make_address(sockets.empty() ? INADDR_LOOPBACK : INADDR_BROADCAST, discovery_port);
			::sendto(s, discovery_query, static_cast<int>(sizeof discovery_query - 1), 0, reinterpret_cast<const sockaddr *>(&to), sizeof to);
			sockets.push_back(s);
		}

		std::vector<endpoint> found;
		const ULONGLONG end = ::GetTickCount64() + static_cast<ULONGLONG>(milliseconds);
		bool here = false;
		while (!here && !sockets.empty())
		{
			const ULONGLONG now = ::GetTickCount64();
			if (now >= end) break;
			fd_set set;
			FD_ZERO(&set);
			for (const socket_t s : sockets) FD_SET(s, &set);
			const timeval t{ static_cast<long>((end - now) / 1000), static_cast<long>((end - now) % 1000 * 1000) };
			if (::select(0, &set, nullptr, nullptr, &t) <= 0) break;
			for (const socket_t s : sockets)
			{
				if (!FD_ISSET(s, &set)) continue;
				char buf[512];
				sockaddr_in a{};
				socklen_t length = sizeof a;
				const int n = ::recvfrom(s, buf, sizeof buf, 0, reinterpret_cast<sockaddr *>(&a), &length);
				// An error here is "nobody listens on that port".
				const int prefix = static_cast<int>(sizeof discovery_reply - 1);
				if (n <= prefix || std::memcmp(buf, discovery_reply, static_cast<std::size_t>(prefix)) != 0) continue;
				const std::string rest(buf + prefix, static_cast<std::size_t>(n - prefix));
				endpoint e;
				const int port = std::atoi(rest.c_str());
				if (port <= 0 || port > 65535) continue;
				e.port = static_cast<unsigned short>(port);
				const std::size_t space = rest.find(' ');
				if (space != std::string::npos) e.name = rest.substr(space + 1);
				char host[INET_ADDRSTRLEN] = "";
				::inet_ntop(AF_INET, &a.sin_addr, host, sizeof host);
				e.host = host;
				if (e.host == "127.0.0.1") { found.assign(1, e); here = true; break; }
				// A computer on both cable and wifi answers twice.
				if (std::none_of(found.begin(), found.end(), [&](const endpoint & f)
					{ return f.host == e.host || (f.name == e.name && f.port == e.port); })) found.push_back(e);
			}
		}
		for (const socket_t s : sockets) close_socket(s);
		return found;
	}

	void client::start(std::string address, handler h)
	{
		stop();
		m_address = std::move(address);
		m_handler = std::move(h);
		m_quit = false;
		m_thread = std::thread([this] { run(); });
	}

	void client::stop()
	{
		m_quit = true;
		if (m_thread.joinable()) m_thread.join();
	}

	void client::pause(int milliseconds)
	{
		for (; milliseconds > 0 && !m_quit; milliseconds -= 100) ::Sleep(100);
	}

	//! Appends what arrives. 1, or 0 at the end, or -1: failed, silent for
	//! `seconds`, or told to stop.
	int client::receive(socket_t s, std::string & into, int seconds)
	{
		for (int tenths = seconds * 10; tenths > 0 && !m_quit; tenths--)
		{
			if (!readable(s, 100)) continue;
			char buf[16 * 1024];
			const int n = ::recv(s, buf, sizeof buf, 0);
			if (n > 0) into.append(buf, static_cast<std::size_t>(n));
			else if (n < 0 && would_block()) continue;
			return n > 0 ? 1 : n;
		}
		return -1;
	}

	socket_t client::request(const endpoint & e, const std::string & path)
	{
		addrinfo hints{};
		hints.ai_family = AF_INET;
		hints.ai_socktype = SOCK_STREAM;
		addrinfo * list = nullptr;
		if (::getaddrinfo(e.host.c_str(), std::to_string(e.port).c_str(), &hints, &list) != 0) return no_socket;
		const socket_t s = ::socket(AF_INET, SOCK_STREAM, 0);
		bool connected = false;
		if (s != no_socket && set_nonblocking(s))
		{
			if (::connect(s, list->ai_addr, static_cast<int>(list->ai_addrlen)) == 0) connected = true;
			for (int tenths = 30; tenths > 0 && !connected && !m_quit; tenths--)
			{
				fd_set writable, failed;
				FD_ZERO(&writable);
				FD_ZERO(&failed);
				FD_SET(s, &writable);
				FD_SET(s, &failed);
				const timeval t{ 0, 100000 };
				if (::select(0, nullptr, &writable, &failed, &t) <= 0) continue;
				connected = FD_ISSET(s, &writable) != 0;
				break;
			}
		}
		::freeaddrinfo(list);
		const std::string text = "GET " + path + " HTTP/1.1\r\nHost: " + e.host + "\r\n\r\n";
		if (connected && ::send(s, text.data(), static_cast<int>(text.size()), 0) == static_cast<int>(text.size())) return s;
		if (s != no_socket) close_socket(s);
		return no_socket;
	}

	bool client::fetch(const endpoint & e, const std::string & path, std::string & body)
	{
		const socket_t s = request(e, path);
		if (s == no_socket) return false;
		std::string in;
		int r;
		while ((r = receive(s, in, 10)) > 0 && in.size() < max_picture) {}
		close_socket(s);
		const std::size_t head = in.find("\r\n\r\n");
		const std::size_t length = in.find("Content-Length: ");
		if (r != 0 || head == std::string::npos || length > head || in.compare(0, 12, "HTTP/1.1 200") != 0) return false;
		body = in.substr(head + 4);
		return body.size() == std::strtoull(in.c_str() + length + 16, nullptr, 10);
	}

	//! Until the connection ends. True if it was a plugin at all.
	bool client::listen_to(const endpoint & e)
	{
		const socket_t s = request(e, "/events");
		if (s == no_socket) return false;
		std::string in;
		std::size_t head = std::string::npos;
		bool good = true;
		while (good && (head = in.find("\r\n\r\n")) == std::string::npos)
			good = in.size() < 16 * 1024 && receive(s, in, 5) > 0;
		good = good && in.compare(0, 12, "HTTP/1.1 200") == 0;
		if (good)
		{
			in.erase(0, head + 4);
			std::string picture_path, picture;
			do
			{
				// Several may have come at once; the last says it all.
				state latest;
				bool news = false;
				for (std::size_t end; (end = in.find("\n\n")) != std::string::npos; in.erase(0, end + 2))
				{
					const std::string event = "\n" + in.substr(0, end);
					const std::size_t data = event.find("\ndata: ");
					if (event.find("\nevent: ") != std::string::npos || data == std::string::npos) continue;
					news |= from_json(event.substr(data + 7), latest);
				}
				if (!news) continue;
				if (latest.picture != picture_path)
				{
					// Not remembered if it failed, to try again with the next message;
					// nor in the state, or that one would look the same and not be drawn.
					picture_path = latest.picture;
					picture.clear();
					if (!picture_path.empty() && !fetch(e, picture_path, picture))
					{
						picture.clear();
						picture_path.clear();
						latest.picture.clear();
					}
				}
				if (!m_quit) m_handler({ connection::connected, true, latest, picture });
			} while (in.size() < 1024 * 1024 && receive(s, in, silence_seconds) > 0);
		}
		close_socket(s);
		return good;
	}

	void client::run()
	{
		while (!m_quit)
		{
			endpoint to;
			if (!m_address.empty()) to = parse_address(m_address);
			else
			{
				const std::vector<endpoint> found = discover(1500);
				if (m_quit) return;
				if (found.size() == 1) to = found.front();
				else m_handler({ found.empty() ? connection::searching : connection::several, false, {}, {} });
			}
			if (!to.host.empty() && !listen_to(to) && !m_quit)
				m_handler({ connection::searching, false, {}, {} });
			pause(1000);
		}
	}
}
