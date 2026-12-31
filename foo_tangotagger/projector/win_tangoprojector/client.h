#pragma once

// Finds the plugin and keeps listening to it, on a thread of its own.

#include "sockets.h"   // winsock2.h, before windows.h

#include <windows.h>

#include <atomic>
#include <functional>
#include <string>
#include <thread>
#include <vector>

#include "state.h"

namespace tangoprojector
{
	struct endpoint
	{
		std::string host;            //!< "192.168.1.5"
		unsigned short port = 0;
		std::string name;            //!< the computer's
	};

	//! The plugins that answer within `milliseconds`. If one runs on this
	//! computer it is the only one returned.
	std::vector<endpoint> discover(int milliseconds);

	enum class connection { searching, several, connected };

	//! What the client tells the window, whole each time.
	struct update
	{
		connection status = connection::searching;
		bool has_state = false;    //!< s and picture are to be shown
		state s;
		std::string picture;       //!< the file's bytes; empty for none
	};

	class client
	{
	public:
		//! Called on the client's thread.
		using handler = std::function<void(update)>;

		~client() { stop(); }
		//! `address`: "host" or "host:port", or empty to search.
		void start(std::string address, handler h);
		void stop();

	private:
		void run();
		bool listen_to(const endpoint & e);
		socket_t request(const endpoint & e, const std::string & path);
		int receive(socket_t s, std::string & into, int seconds);
		bool fetch(const endpoint & e, const std::string & path, std::string & body);
		void pause(int milliseconds);

		sockets_library m_library;
		std::string m_address;
		handler m_handler;
		std::thread m_thread;
		std::atomic<bool> m_quit{ false };
	};
}
