#pragma once

#include <string>

#include "track.h"

namespace tangoprojector
{
	//! The Spanish lyrics to show the whole room, or nothing: stricter than
	//! the lyrics panel. The file's own come first, unless the tags call the
	//! track instrumental. Then a built-in song's, but only under exactly this
	//! title, when no other song shares it or the composer/lyricist tags
	//! settle which it is, and when the tags name a singer: without one the
	//! recording may well be instrumental.
	std::string projector_lyrics(const metadb_handle_ptr & track, const performers & who);
}
