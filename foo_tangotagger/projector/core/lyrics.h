#pragma once

// Lyrics for the screens. Standard C++ only.

#include <string>
#include <vector>

namespace tangoprojector
{
	//! What a file's lyrics tag has to show: the Spanish verses, without web
	//! addresses, the "Translations:" list Tango Tagger can add, and the time
	//! marks of synchronised lyrics. LF line endings, one blank line at most
	//! between verses. Empty when nothing is left.
	std::string spanish_lyrics(const std::string & text);

	//! Where to break lyrics into two columns: the number of lines in the
	//! first one. Between verses if that leaves the columns about even.
	std::size_t column_break(const std::vector<std::string> & lines);

	std::vector<std::string> split_lines(const std::string & text);
}
