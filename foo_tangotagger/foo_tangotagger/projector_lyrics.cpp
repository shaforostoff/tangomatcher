#include "stdafx.h"

#include "projector_lyrics.h"

#include "lyrics.h"
#include "lyrics_db.h"
#include "lyrics_panel_content.h"
#include "lyrics_rows.h"

namespace tangoprojector
{
	std::string projector_lyrics(const metadb_handle_ptr & track, const performers & who)
	{
		if (who.instrumental) return std::string();
		metadb_handle_list one;
		one.add_item(track);
		// Best first; one row at least.
		const std::vector<lyrics_row> rows = find_lyrics_matches(one).rows;

		const std::string in_file = lyrics_in_file(track);
		if (!in_file.empty())
		{
			// A built-in song's, perhaps with the links to its translations.
			for (const lyrics_row & r : rows)
				if (r.matched() && (r.in_file == file_lyrics::text || r.in_file == file_lyrics::linked)) return row_song(r).text;
			const std::string text = spanish_lyrics(in_file);
			if (!text.empty()) return text;
		}

		if (who.cantor.empty()) return std::string();
		const auto exact = [&](std::size_t i) { return i < rows.size() && rows[i].match.kind == tangotagger::match_kind::exact; };
		if (!exact(0) || (exact(1) && rows[1].credit_score == rows[0].credit_score)) return std::string();
		return row_song(rows[0]).text;
	}
}
