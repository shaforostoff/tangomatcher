#include "tandas.h"

#include <cstdlib>

namespace tangoprojector
{
	void tanda_history::track(char letter, long long now)
	{
		expire(now);
		m_last = now;
		m_letter = letter;
		m_played = 0;
		if (letter == 0) return;   // counts as a cortina from cortina_seconds on

		if (!m_tandas.empty() && !m_tandas.back().counts)
		{
			// Never danced: as if it had not been there.
			m_cortina = m_cortina || m_tandas.back().after_cortina;
			m_tandas.pop_back();
		}
		if (m_tandas.empty() || m_cortina || m_tandas.back().letter != letter)
		{
			m_tandas.push_back({ letter, false, m_cortina });
			if (m_tandas.size() > 2 * shown) m_tandas.erase(m_tandas.begin());
		}
		m_cortina = false;
	}

	void tanda_history::second(long long now)
	{
		m_last = now;
		m_played++;
		if (m_letter == 0) { if (m_played >= cortina_seconds) m_cortina = true; }
		else if (m_played >= tanda_seconds && !m_tandas.empty()) m_tandas.back().counts = true;
	}

	void tanda_history::clear() { *this = tanda_history(); }

	void tanda_history::expire(long long now)
	{
		if (m_last != 0 && now - m_last > gap_seconds) clear();
	}

	std::string tanda_history::letters() const
	{
		std::string s;
		for (const tanda & t : m_tandas) s += t.letter;
		return s.size() > shown ? s.substr(s.size() - shown) : s;
	}

	std::string tanda_history::save() const
	{
		// "1767222000 1 TTV": last played, whether a cortina followed, tandas.
		std::string s = std::to_string(m_last) + (m_cortina ? " 1 " : " 0 ");
		for (const tanda & t : m_tandas)
			if (t.counts) s += t.letter;
		return s;
	}

	void tanda_history::load(const std::string & saved)
	{
		clear();
		const std::size_t a = saved.find(' ');
		if (a == std::string::npos || saved.size() < a + 3) return;
		m_last = std::atoll(saved.c_str());
		m_cortina = saved[a + 1] == '1';
		for (std::size_t i = a + 3; i < saved.size(); i++)
			if (saved[i] == 'T' || saved[i] == 'V' || saved[i] == 'M') m_tandas.push_back({ saved[i], true, true });
	}
}
