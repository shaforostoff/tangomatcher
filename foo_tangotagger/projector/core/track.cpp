#include "track.h"

#include <algorithm>
#include <iterator>

#include "title_match.h"   // foo_tangotagger's: fold_key, edit_distance

namespace tangoprojector
{
	using tangotagger::fold_key;
	using tangotagger::fold_words;

	namespace
	{
		bool contains(const std::string & s, const char * what) { return s.find(what) != std::string::npos; }

		std::string trim(const std::string & s)
		{
			const std::size_t a = s.find_first_not_of(" \t\r\n");
			if (a == std::string::npos) return std::string();
			return s.substr(a, s.find_last_not_of(" \t\r\n") - a + 1);
		}

		//! The names in a set of values: split at slashes and at dashes
		//! between spaces, without years and empty pieces.
		std::vector<std::string> names_in(const std::vector<std::string> & values)
		{
			static const char * const separators[] = { " - ", " \xE2\x80\x93 ", " \xE2\x80\x94 ", "/" };
			std::vector<std::string> names;
			for (const std::string & value : values)
			{
				std::size_t from = 0;
				while (from <= value.size())
				{
					std::size_t at = value.size(), length = 1;
					for (const char * sep : separators)
					{
						const std::size_t found = value.find(sep, from);
						if (found < at) { at = found; length = std::string(sep).size(); }
					}
					const std::string name = trim(value.substr(from, at - from));
					if (name.find_first_not_of("0123456789-. ") != std::string::npos) names.push_back(name);
					from = at + length;
				}
			}
			return names;
		}

		bool same_name(const std::string & a, const std::string & b)
		{
			const std::string ka = fold_key(a), kb = fold_key(b);
			if (ka.empty() || kb.empty()) return false;
			// "Carlos di Sarli y su Orquesta Tipica", "Di Sarli"
			return contains(ka, kb.c_str()) || contains(kb, ka.c_str());
		}

		bool is_instrumental(const std::string & name)
		{
			const std::string k = fold_key(name);
			return k == "instrumental" || k == "instr" || k == "inst";
		}

		bool is_compilation(const std::string & name)
		{
			const std::string k = fold_key(name);
			return k == "variousartists" || k == "various" || k == "varios" || k == "variosartistas" || k == "va";
		}

		bool is_generic(const std::string & word)
		{
			static const char * const words[] = { "orquesta", "orq", "orchestra", "orchester", "tipica", "sexteto",
				"quinteto", "cuarteto", "trio", "conjunto", "y", "su", "la", "dir", "director" };
			return std::any_of(std::begin(words), std::end(words), [&](const char * w) { return word == w; });
		}

		std::string join(const std::vector<std::string> & words, std::size_t from)
		{
			std::string s;
			for (std::size_t i = from; i < words.size(); i++) s += words[i];
			return s;
		}
	}

	char genre_letter(const std::string & genre)
	{
		const std::string g = fold_key(genre);
		if (contains(g, "vals") || contains(g, "waltz")) return 'V';
		if (contains(g, "milong") || contains(g, "candomb") || contains(g, "nuevadanza")) return 'M';
		if (contains(g, "tango")) return 'T';   // last, for "tango milonga"
		return 0;
	}

	performers read_performers(const track_tags & tags)
	{
		std::vector<std::string> names = names_in(tags.artist);
		const std::vector<std::string> album = names_in(tags.album_artist);

		std::string orchestra;
		if (!album.empty() && !is_compilation(album.front()))
		{
			// A lone ARTIST that is not the orchestra is its singer. Several,
			// none of them the ALBUM ARTIST, mean that one is something else -
			// a record label, say.
			const bool named = std::any_of(names.begin(), names.end(),
				[&](const std::string & n) { return same_name(n, album.front()); });
			if (named || names.size() < 2) orchestra = album.front();
		}
		if (orchestra.empty() && !names.empty())
		{
			orchestra = names.front();
			names.erase(names.begin());
		}

		const std::vector<std::string> field = names_in(tags.cantor);
		performers p;
		p.orchestra = orchestra;
		for (const std::string & n : field.empty() ? names : field)
		{
			if (is_instrumental(n)) p.instrumental = true;
			if (is_instrumental(n) || same_name(n, orchestra)) continue;
			if (!p.cantor.empty()) p.cantor += ", ";
			p.cantor += n;
		}
		return p;
	}

	int find_picture(const std::vector<std::string> & pictures, const std::string & orchestra)
	{
		std::vector<std::string> words = fold_words(orchestra);
		const std::string key = join(words, 0);
		if (key.empty()) return -1;

		std::vector<std::vector<std::string>> names;
		std::vector<std::string> keys;
		for (const std::string & p : pictures)
		{
			names.push_back(fold_words(p));
			keys.push_back(join(names.back(), 0));
		}
		const int count = static_cast<int>(pictures.size());

		for (int i = 0; i < count; i++)
			if (keys[i] == key) return i;

		// "Carlos di Sarli y su Orquesta Tipica": the longest name in it.
		int best = -1;
		for (int i = 0; i < count; i++)
			if (names[i].size() > 1 && contains(key, keys[i].c_str()) && (best < 0 || keys[i].size() > keys[best].size()))
				best = i;
		if (best >= 0) return best;

		// "Orquesta Di Sarli", "C. Di Sarli": the surname, if one picture has it.
		while (!words.empty() && is_generic(words.front())) words.erase(words.begin());
		while (!words.empty() && is_generic(words.back())) words.pop_back();
		const std::string bare = join(words, 0);
		int found = -1, matches = 0;
		for (int i = 0; i < count; i++)
		{
			if (names[i].size() < 2) continue;
			const std::string surname = join(names[i], 1);
			const bool initial = words.size() > 1 && words[0].size() == 1 && words[0][0] == names[i][0][0];
			if (bare == surname || (initial && join(words, 1) == surname)) { found = i; matches++; }
		}
		if (matches == 1) return found;

		// A letter off: "Emilio Pellajero" for Emilio Pellejero.
		for (int i = 0; i < count; i++)
		{
			const int limit = tangotagger::similar_limit((std::min)(keys[i].size(), key.size()));
			if (limit > 0 && tangotagger::edit_distance(keys[i], key, limit) <= limit) return i;
		}
		return -1;
	}
}
