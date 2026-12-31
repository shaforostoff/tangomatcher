#include "lyrics.h"

#include <algorithm>
#include <cctype>
#include <iterator>
#include <unordered_set>

#include "title_match.h"   // foo_tangotagger's: fold_words

namespace tangoprojector
{
	namespace
	{
		using word_set = std::unordered_set<std::string>;

		//! The language of a verse, by its small words. Those that Spanish
		//! shares with another language are only listed as Spanish.
		bool is_spanish(const std::string & verse)
		{
			static const word_set spanish = { "a", "al", "como", "con", "cuando", "de", "del", "el", "ella", "en", "era", "es",
				"esta", "este", "fue", "ha", "hay", "la", "las", "le", "lo", "los", "mas", "me", "mi", "mis", "muy", "no", "para",
				"pero", "por", "porque", "que", "quien", "se", "si", "sin", "soy", "su", "sus", "te", "tu", "tus", "un", "una",
				"vos", "y", "ya", "yo" };
			static const word_set others[] = {
				{ "the", "and", "you", "your", "my", "of", "to", "is", "with", "for", "that", "was", "when", "i", "im", "it",
				  "in", "on", "are", "her", "his", "she", "this", "from", "but", "not", "all", "have" },
				{ "der", "die", "das", "und", "ich", "nicht", "du", "mein", "meine", "dein", "mit", "ist", "ein", "eine", "den",
				  "wie", "von", "zu", "auf", "im", "war", "sie", "es", "dem", "wenn" },
				{ "il", "gli", "della", "nel", "nella", "sono", "perche", "e", "di", "per", "piu", "mio", "mia", "ti", "non",
				  "ho", "era", "quando", "come", "ma", "i" },
				{ "les", "des", "est", "je", "pas", "dans", "une", "qui", "mon", "ma", "et", "du", "au", "ton", "nous", "vous",
				  "ne", "sur", "pour", "avec" },
				{ "het", "een", "ik", "niet", "van", "mijn", "jij", "je", "met", "en", "dat", "voor", "zijn", "de", "die" },
			};
			std::size_t cyrillic = 0, letters = 0;
			for (const char c : verse)
			{
				const auto u = static_cast<unsigned char>(c);
				if (u >= 0xD0 && u <= 0xD3) cyrillic++;
				else if (std::isalpha(u)) letters++;
			}
			if (cyrillic > letters) return false;

			const std::vector<std::string> words = tangotagger::fold_words(verse);
			const auto hits = [&](const word_set & set)
			{ return std::count_if(words.begin(), words.end(), [&](const std::string & w) { return set.count(w) != 0; }); };
			const auto own = hits(spanish);
			// Two at least: a verse may be a name or a cry.
			return std::none_of(std::begin(others), std::end(others),
				[&](const word_set & set) { const auto n = hits(set); return n >= 2 && n > own; });
		}

		std::string trim(const std::string & s)
		{
			const std::size_t a = s.find_first_not_of(" \t");
			return a == std::string::npos ? std::string() : s.substr(a, s.find_last_not_of(" \t") - a + 1);
		}

		//! "[01:23.45]" at the start of a line, once or more.
		std::string without_times(std::string s)
		{
			while (s.size() > 6 && s[0] == '[' && std::isdigit(static_cast<unsigned char>(s[1])))
			{
				const std::size_t end = s.find(']');
				if (end == std::string::npos || s.find_first_not_of("0123456789:.", 1) != end) break;
				s = trim(s.substr(end + 1));
			}
			return s;
		}

		bool has_address(const std::string & s)
		{
			return s.find("http://") != std::string::npos || s.find("https://") != std::string::npos || s.find("www.") != std::string::npos;
		}
	}

	std::vector<std::string> split_lines(const std::string & text)
	{
		std::vector<std::string> lines(1);
		for (std::size_t i = 0; i < text.size(); i++)
		{
			if (text[i] == '\r' && i + 1 < text.size() && text[i + 1] == '\n') continue;
			if (text[i] == '\n' || text[i] == '\r') lines.emplace_back();
			else lines.back() += text[i];
		}
		return lines;
	}

	std::string spanish_lyrics(const std::string & text)
	{
		std::string out, verse;
		const auto end_verse = [&]
		{
			if (!verse.empty() && is_spanish(verse)) out += (out.empty() ? "" : "\n\n") + verse;
			verse.clear();
		};
		for (const std::string & raw : split_lines(text))
		{
			const std::string line = without_times(trim(raw));
			if (line == "Translations:") break;
			if (line.empty()) end_verse();
			else if (!has_address(line)) verse += (verse.empty() ? "" : "\n") + line;
		}
		end_verse();
		return out;
	}

	std::size_t column_break(const std::vector<std::string> & lines)
	{
		const std::size_t half = (lines.size() + 1) / 2;
		// The blank line nearest the middle; its own place is at the end of
		// the first column, where it takes no room.
		for (std::size_t away = 0; away <= lines.size() / 8 + 1; away++)
		{
			if (half + away < lines.size() && lines[half + away].empty()) return half + away;
			if (half > away && half - away < lines.size() && lines[half - away].empty()) return half - away;
		}
		return half;
	}
}
