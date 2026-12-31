#pragma once

#include <string>

namespace tangoprojector
{
	//! What the screens show. Sent as JSON with the same names.
	struct state
	{
		std::string orchestra;
		std::string cantor;    //!< empty for an instrumental
		std::string tandas;    //!< "TTVTTM", the current tanda last
		std::string picture;   //!< "/picture/<id>", or empty
		std::string lyrics;    //!< to show instead of the picture; LF line endings; usually empty

		//! Where the track is, for scrolling the lyrics: at the moment this was
		//! sent. The screen counts on by itself while `playing`.
		double position = 0;
		double length = 0;
		bool playing = false;

		bool text_on_top = false;   //!< the text above the picture or the lyrics, not under

		//! Looks the same, apart from where the track is.
		bool same_scene(const state & o) const
		{
			return orchestra == o.orchestra && cantor == o.cantor && tandas == o.tandas && picture == o.picture && lyrics == o.lyrics &&
				text_on_top == o.text_on_top;
		}
	};

	std::string to_json(const state & s);

	//! Reads a flat JSON object; fields it does not know are skipped, so a
	//! newer plugin can add some. False when it is not one.
	bool from_json(const std::string & json, state & out);
}
