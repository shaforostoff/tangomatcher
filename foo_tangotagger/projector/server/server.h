#pragma once

// Serves the state to the screens: a very small HTTP server with Server-Sent
// Events, and the answers to discovery. See core/protocol.h. One thread, plain
// sockets, no foobar2000.
//
// Not a library's because the obvious ones do not support 32 bit Windows,
// which is what foobar2000 1.x is.

#include <memory>
#include <string>
#include <vector>

#include "state.h"

namespace tangoprojector
{
	struct picture
	{
		std::string id;     //!< of the content; see picture_from
		std::string mime;
		std::string bytes;
	};
	using picture_ptr = std::shared_ptr<const picture>;

	//! Names the content and recognises its type. Null when it is not a JPEG,
	//! PNG, GIF, BMP or WebP image.
	picture_ptr picture_from(std::string bytes);

	class server
	{
	public:
		explicit server(std::string page);   //!< the web page, HTML
		~server();
		server(const server &) = delete;
		server & operator=(const server &) = delete;

		//! Starts, or restarts, listening: to this computer only, or to the
		//! whole network. Returns what went wrong, or nothing.
		std::string start(unsigned short port, bool network);
		void stop();
		unsigned short port() const;   //!< 0 when not running

		//! Sends the state to every screen. `s.picture` is filled in from `p`.
		void publish(state s, picture_ptr p);

	private:
		struct impl;
		std::unique_ptr<impl> m;
	};

	//! This computer's IPv4 addresses, without 127.0.0.1.
	std::vector<std::string> local_addresses();
}
