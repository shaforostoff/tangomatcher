#pragma once

// From "this track is playing" to what the screens show.

#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include "server.h"
#include "tandas.h"
#include "track.h"

namespace tangoprojector
{
	//! What fills most of the screen. Kept in the configuration: do not renumber.
	enum class show_what { picture = 0, cover = 1, lyrics = 2 };

	class engine
	{
	public:
		//! All on the main thread. The pictures, which may take a while to
		//! read, are found on a thread of its own.
		engine();
		~engine();

		void track(metadb_handle_ptr track);     //!< a new one plays
		void edited(metadb_handle_ptr track);    //!< its tags changed
		void second(double position);            //!< it played one more second
		void clock_changed();                    //!< paused, resumed or sought
		void stopped();
		void refresh();                          //!< what to show changed
		void reset_tandas();
		void restart_server();                   //!< the port or the network setting changed

		//! For the user: where the screens are to connect, or what is wrong.
		std::string connection_info() const;

	private:
		void show(metadb_handle_ptr track);
		void push();
		void run();

		tanda_history m_tandas;
		state m_shown;                    //!< without the picture
		metadb_handle_ptr m_track;        //!< the one on the screens, for its cover
		char m_letter = 0;                //!< of the playing track; 0 when stopped, too
		double m_position = 0;            //!< of the one on the screens, when last heard of
		performers m_performers;
		std::string m_problem;
		server m_server;

		struct job { state s; metadb_handle_ptr track; performers who; show_what what; std::string folder; };
		std::thread m_thread;
		std::mutex m_mutex;               // guards the rest
		std::condition_variable m_wake;
		std::unique_ptr<job> m_job;       //!< only the latest matters
		bool m_quit = false;
		abort_callback_impl m_abort;
	};

	extern cfg_bool cfg_enabled, cfg_network, cfg_text_on_top;
	extern cfg_int cfg_show;
}
