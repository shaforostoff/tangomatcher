#pragma once

// What the plugin and the screens agree on.
//
//   GET /              the web page
//   GET /events        Server-Sent Events. Every message is the whole state
//                      (state.h), sent on connecting and on every change;
//                      an event named "ping" comes every ping_seconds
//   GET /picture/<id>  the picture the state names; an id never changes meaning
//
// Discovery: a screen sends discovery_query to UDP discovery_port, broadcast
// and to 127.0.0.1; every plugin answers discovery_reply + "<port> <name>".

namespace tangoprojector
{
	constexpr unsigned short default_port = 1945;
	constexpr unsigned short discovery_port = 1945;
	constexpr char discovery_query[] = "TANGOPROJECTOR?1";
	constexpr char discovery_reply[] = "TANGOPROJECTOR!1 ";
	constexpr int ping_seconds = 15;
	constexpr int silence_seconds = 40;   //!< a screen that heard nothing for this long reconnects
}
