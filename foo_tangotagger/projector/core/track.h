#pragma once

// What a track's tags say: which dance it is, who plays and who sings.
// Standard C++ only.

#include <string>
#include <vector>

namespace tangoprojector
{
	//! 'T' tango, 'V' vals, 'M' milonga, candombe and nueva danza; 0 for
	//! anything else, which is a cortina.
	char genre_letter(const std::string & genre);

	struct track_tags
	{
		std::vector<std::string> artist;         //!< every ARTIST value
		std::vector<std::string> album_artist;
		std::vector<std::string> cantor;         //!< CANTOR, VOCALIST...
	};

	struct performers
	{
		std::string orchestra;
		std::string cantor;    //!< "Roberto Rufino, Alberto Podestá"; empty for an instrumental
		bool instrumental = false;   //!< the tags say so; without a cantor it is only likely
	};

	//! Reads every way Tango Tagger (disco_tags.h) writes ARTIST:
	//!
	//!     Carlos di Sarli - Roberto Rufino
	//!     Carlos di Sarli / Roberto Rufino
	//!     Roberto Rufino                     ALBUM ARTIST Carlos di Sarli
	//!     Carlos di Sarli                    CANTOR Roberto Rufino
	//!     Carlos di Sarli; Roberto Rufino    two values
	performers read_performers(const track_tags & tags);

	//! Which of `pictures` - file names without extension - shows this
	//! orchestra; -1 for none. Accents, case and punctuation do not matter, nor
	//! "y su Orquesta Tipica"; the surname alone is enough, but not with
	//! another first name: Francisco de Caro is not Julio de Caro.
	int find_picture(const std::vector<std::string> & pictures, const std::string & orchestra);
}
