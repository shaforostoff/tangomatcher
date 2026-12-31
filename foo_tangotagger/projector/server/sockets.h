#pragma once

// The differences between Winsock and everybody else's sockets.

#include <cstdint>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace tangoprojector
{
#ifdef _WIN32
	using socket_t = SOCKET;
	constexpr socket_t no_socket = INVALID_SOCKET;
	constexpr int send_flags = 0;
	inline void close_socket(socket_t s) { ::closesocket(s); }
	inline void shutdown_send(socket_t s) { ::shutdown(s, SD_SEND); }
	inline bool would_block() { return ::WSAGetLastError() == WSAEWOULDBLOCK; }
	inline bool set_nonblocking(socket_t s) { u_long on = 1; return ::ioctlsocket(s, FIONBIO, &on) == 0; }
	struct sockets_library
	{
		sockets_library() { WSADATA d; ::WSAStartup(MAKEWORD(2, 2), &d); }
		~sockets_library() { ::WSACleanup(); }
	};
#else
	using socket_t = int;
	constexpr socket_t no_socket = -1;
#ifdef MSG_NOSIGNAL
	constexpr int send_flags = MSG_NOSIGNAL;
#else
	constexpr int send_flags = 0;
#endif
	inline void close_socket(socket_t s) { ::close(s); }
	inline void shutdown_send(socket_t s) { ::shutdown(s, SHUT_WR); }
	inline bool would_block() { return errno == EWOULDBLOCK || errno == EAGAIN || errno == EINTR; }
	inline bool set_nonblocking(socket_t s) { return ::fcntl(s, F_SETFL, ::fcntl(s, F_GETFL, 0) | O_NONBLOCK) == 0; }
	struct sockets_library { sockets_library() {} };
#endif

	//! No SIGPIPE when the other side is gone (macOS).
	inline void prepare_connection(socket_t s)
	{
#ifdef SO_NOSIGPIPE
		const int on = 1;
		::setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
#else
		(void)s;
#endif
	}

	//! Closing it then drops the connection at once, with anything unsent.
	inline void reset_on_close(socket_t s)
	{
		linger l{};
		l.l_onoff = 1;
		::setsockopt(s, SOL_SOCKET, SO_LINGER, reinterpret_cast<const char *>(&l), sizeof l);
	}

	//! `address` in host byte order.
	inline sockaddr_in make_address(std::uint32_t address, unsigned short port)
	{
		sockaddr_in a{};
		a.sin_family = AF_INET;
		a.sin_addr.s_addr = htonl(address);
		a.sin_port = htons(port);
		return a;
	}
}
