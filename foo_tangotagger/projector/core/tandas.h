#pragma once

// The tanda history of the evening: "TTVTTM". Standard C++ only; the caller
// brings the clock.

#include <string>
#include <vector>

namespace tangoprojector
{
	//! A new tanda starts after a cortina, or when the dance changes without
	//! one. A tanda counts only once one of its tracks has played for
	//! tanda_seconds, and a cortina after cortina_seconds: what the DJ clicks
	//! through while choosing leaves no trace.
	class tanda_history
	{
	public:
		static constexpr int tanda_seconds = 30;
		static constexpr int cortina_seconds = 5;
		static constexpr long long gap_seconds = 6 * 60 * 60;   //!< a new evening
		static constexpr int shown = 6;

		//! A track starts. `letter` as genre_letter() returns it, `now` in
		//! seconds since any fixed point that survives a restart.
		void track(char letter, long long now);
		//! One more second of the track has been played.
		void second(long long now);
		void clear();
		//! Forgets everything if the last music was a long time ago.
		void expire(long long now);

		//! The last `shown` tandas, the current one last.
		std::string letters() const;

		//! For keeping it across restarts.
		std::string save() const;
		void load(const std::string & saved);

	private:
		struct tanda
		{
			char letter;
			bool counts;          //!< has been danced to
			bool after_cortina;
		};
		std::vector<tanda> m_tandas;
		bool m_cortina = false;   //!< since the last tanda
		char m_letter = 0;        //!< of the current track
		int m_played = 0;         //!< seconds of it
		long long m_last = 0;
	};
}
