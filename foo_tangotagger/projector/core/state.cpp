#include "state.h"

#include <cstdint>
#include <cstdio>

namespace tangoprojector
{
	namespace
	{
		void append_string(std::string & out, const std::string & s)
		{
			out += '"';
			for (const char c : s)
			{
				if (c == '"' || c == '\\') { out += '\\'; out += c; }
				else if (static_cast<unsigned char>(c) < 0x20)
				{
					char buf[8];
					std::snprintf(buf, sizeof buf, "\\u%04x", static_cast<unsigned>(c));
					out += buf;
				}
				else out += c;
			}
			out += '"';
		}

		void append_utf8(std::string & out, std::uint32_t cp)
		{
			if (cp < 0x80) out += static_cast<char>(cp);
			else if (cp < 0x800)
			{
				out += static_cast<char>(0xC0 | (cp >> 6));
				out += static_cast<char>(0x80 | (cp & 0x3F));
			}
			else if (cp < 0x10000)
			{
				out += static_cast<char>(0xE0 | (cp >> 12));
				out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
				out += static_cast<char>(0x80 | (cp & 0x3F));
			}
			else
			{
				out += static_cast<char>(0xF0 | (cp >> 18));
				out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
				out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
				out += static_cast<char>(0x80 | (cp & 0x3F));
			}
		}

		struct reader
		{
			const std::string & s;
			std::size_t p = 0;

			char peek()
			{
				while (p < s.size() && (s[p] == ' ' || s[p] == '\t' || s[p] == '\r' || s[p] == '\n')) p++;
				return p < s.size() ? s[p] : '\0';
			}
			bool take(char c)
			{
				if (peek() != c) return false;
				p++;
				return true;
			}
			bool hex4(std::uint32_t & out)
			{
				if (s.size() - p < 4) return false;
				out = 0;
				for (int i = 0; i < 4; i++)
				{
					const char c = s[p++];
					out <<= 4;
					if (c >= '0' && c <= '9') out |= static_cast<std::uint32_t>(c - '0');
					else if (c >= 'a' && c <= 'f') out |= static_cast<std::uint32_t>(c - 'a' + 10);
					else if (c >= 'A' && c <= 'F') out |= static_cast<std::uint32_t>(c - 'A' + 10);
					else return false;
				}
				return true;
			}
			bool string(std::string & out)
			{
				out.clear();
				if (!take('"')) return false;
				while (p < s.size())
				{
					char c = s[p++];
					if (c == '"') return true;
					if (c != '\\') { out += c; continue; }
					if (p >= s.size()) return false;
					c = s[p++];
					switch (c)
					{
					case 'n': out += '\n'; break;
					case 't': out += '\t'; break;
					case 'r': out += '\r'; break;
					case 'b': out += '\b'; break;
					case 'f': out += '\f'; break;
					case 'u':
					{
						std::uint32_t cp, low;
						if (!hex4(cp)) return false;
						if (cp >= 0xD800 && cp < 0xDC00)
						{
							if (s.compare(p, 2, "\\u") != 0) return false;
							p += 2;
							if (!hex4(low) || low < 0xDC00 || low > 0xDFFF) return false;
							cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
						}
						append_utf8(out, cp);
						break;
					}
					default: out += c;
					}
				}
				return false;
			}
			//! A number, true, false or null.
			bool scalar(std::string & out)
			{
				const std::size_t start = (peek(), p);
				while (p < s.size() && s[p] != ',' && s[p] != '}' && s[p] != '{' && s[p] != '[' && s[p] != '"') p++;
				out = s.substr(start, p - start);
				return p > start;
			}
		};
	}

	//! Of to_json's plain decimals. atof would be a tenth of the app.
	static double to_number(const std::string & s)
	{
		double value = 0, scale = 1;
		bool fraction = false;
		for (const char c : s)
		{
			if (c == '.') { fraction = true; continue; }
			if (c < '0' || c > '9') break;
			value = value * 10 + (c - '0');
			if (fraction) scale *= 10;
		}
		return value / scale;
	}

	std::string to_json(const state & s)
	{
		std::string out = "{\"orchestra\":";
		append_string(out, s.orchestra);
		out += ",\"cantor\":";
		append_string(out, s.cantor);
		out += ",\"tandas\":";
		append_string(out, s.tandas);
		out += ",\"picture\":";
		append_string(out, s.picture);
		out += ",\"lyrics\":";
		append_string(out, s.lyrics);
		// Whole milliseconds, as a decimal point would depend on the locale.
		const auto number = [](double seconds)
		{
			const long long ms = seconds > 0 ? static_cast<long long>(seconds * 1000 + 0.5) : 0;
			char buf[32];
			std::snprintf(buf, sizeof buf, "%lld.%03lld", ms / 1000, ms % 1000);
			return std::string(buf);
		};
		out += ",\"position\":" + number(s.position) + ",\"length\":" + number(s.length);
		out += s.playing ? ",\"playing\":true" : ",\"playing\":false";
		out += s.text_on_top ? ",\"text_on_top\":true" : ",\"text_on_top\":false";
		out += '}';
		return out;
	}

	bool from_json(const std::string & json, state & out)
	{
		reader r{ json };
		state s;
		if (!r.take('{')) return false;
		if (!r.take('}'))
		{
			do
			{
				std::string name, value;
				if (!r.string(name) || !r.take(':')) return false;
				if (r.peek() != '"')
				{
					if (!r.scalar(value)) return false;
					if (name == "position") s.position = to_number(value);
					else if (name == "length") s.length = to_number(value);
					else if (name == "playing") s.playing = value.compare(0, 4, "true") == 0;
					else if (name == "text_on_top") s.text_on_top = value.compare(0, 4, "true") == 0;
					continue;
				}
				if (!r.string(value)) return false;
				if (name == "orchestra") s.orchestra = value;
				else if (name == "cantor") s.cantor = value;
				else if (name == "tandas") s.tandas = value;
				else if (name == "picture") s.picture = value;
				else if (name == "lyrics") s.lyrics = value;
			} while (r.take(','));
			if (!r.take('}')) return false;
		}
		out = s;
		return true;
	}
}
