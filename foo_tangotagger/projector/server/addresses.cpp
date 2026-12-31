#include "server.h"

#include "sockets.h"

#ifdef _WIN32
#include <iphlpapi.h>
#endif

namespace tangoprojector
{
	namespace
	{
		void add(std::vector<std::string> & out, const sockaddr * address)
		{
			if (address == nullptr || address->sa_family != AF_INET) return;
			const auto ip = ntohl(reinterpret_cast<const sockaddr_in *>(address)->sin_addr.s_addr);
			if ((ip >> 24) == 127 || (ip >> 16) == 0xA9FE) return;   // itself; 169.254: no network
			std::string s;
			for (int i = 24; i >= 0; i -= 8) s += (s.empty() ? "" : ".") + std::to_string((ip >> i) & 255);
			out.push_back(s);
		}
	}

	std::vector<std::string> local_addresses()
	{
		std::vector<std::string> out;
#ifdef _WIN32
		std::vector<char> buffer(16 * 1024);
		for (int attempt = 0; attempt < 3; attempt++)
		{
			ULONG size = static_cast<ULONG>(buffer.size());
			const auto list = reinterpret_cast<IP_ADAPTER_ADDRESSES *>(buffer.data());
			const ULONG result = ::GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST |
				GAA_FLAG_SKIP_DNS_SERVER, nullptr, list, &size);
			if (result == ERROR_BUFFER_OVERFLOW) { buffer.resize(size); continue; }
			if (result != NO_ERROR) break;
			for (const IP_ADAPTER_ADDRESSES * a = list; a != nullptr; a = a->Next)
			{
				if (a->OperStatus != IfOperStatusUp) continue;
				for (const IP_ADAPTER_UNICAST_ADDRESS * u = a->FirstUnicastAddress; u != nullptr; u = u->Next)
					add(out, u->Address.lpSockaddr);
			}
			break;
		}
#else
		ifaddrs * list = nullptr;
		if (::getifaddrs(&list) == 0)
		{
			for (const ifaddrs * a = list; a != nullptr; a = a->ifa_next)
				if (a->ifa_flags & IFF_UP) add(out, a->ifa_addr);
			::freeifaddrs(list);
		}
#endif
		return out;
	}
}
