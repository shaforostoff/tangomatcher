#include "stdafx.h"

#include "projector_engine.h"

#include <chrono>

#include "page.h"
#include "projector_lyrics.h"
#include "projector_pictures.h"
#include "protocol.h"

namespace tangoprojector
{
	namespace
	{
		// {6BB2C5C0-5A4B-4E2C-9C5D-3B0B3C5A9E11} and up
		constexpr GUID guid_with(unsigned char last)
		{
			return { 0x6bb2c5c0, 0x5a4b, 0x4e2c, { 0x9c, 0x5d, 0x3b, 0x0b, 0x3c, 0x5a, 0x9e, last } };
		}

		cfg_string cfg_tandas(guid_with(0x13), "");

		advconfig_branch_factory branch("Tango Projector", guid_with(0x20), advconfig_branch::guid_branch_tools, 0);
		advconfig_integer_factory port_setting("Port (default: 1945)", guid_with(0x21), guid_with(0x20), 0,
			default_port, 1024, 65535, preferences_state::needs_restart);
#if !TANGOPROJECTOR_EMBED_PICTURES
		advconfig_string_factory folder_setting("Folder of orchestra pictures (empty: tango-pictures in the profile folder, "
			"or TangoTagger in Pictures)", guid_with(0x22), guid_with(0x20), 1, "");
#endif

		std::string chosen_folder()
		{
			pfc::string8 folder;
#if !TANGOPROJECTOR_EMBED_PICTURES
			folder_setting.get(folder);
#endif
			return folder.get_ptr();
		}

		long long clock_seconds()
		{
			return std::chrono::duration_cast<std::chrono::seconds>(
				std::chrono::system_clock::now().time_since_epoch()).count();
		}

		std::vector<std::string> values(const file_info & info, std::initializer_list<const char *> fields)
		{
			std::vector<std::string> out;
			for (const char * field : fields)
			{
				const t_size n = info.meta_get_count_by_name(field);
				for (t_size i = 0; i < n; i++) out.push_back(info.meta_get(field, i));
				if (!out.empty()) break;
			}
			return out;
		}

		std::string genre_of(const file_info & info)
		{
			std::string s;
			for (const std::string & v : values(info, { "GENRE" })) s += v + ' ';
			return s;
		}

		picture_ptr cover_of(metadb_handle_ptr track, abort_callback & abort)
		{
			try
			{
				const auto art = album_art_manager_v2::get()->open(pfc::list_single_ref_t<metadb_handle_ptr>(track),
					pfc::list_single_ref_t<GUID>(album_art_ids::cover_front), abort);
				const album_art_data_ptr data = art->query(album_art_ids::cover_front, abort);
				return picture_from(std::string(static_cast<const char *>(data->get_ptr()), data->get_size()));
			}
			catch (const std::exception &) { return nullptr; }   // most often: there is none
		}
	}

	cfg_bool cfg_enabled(guid_with(0x10), false);
	cfg_bool cfg_network(guid_with(0x11), false);
	cfg_bool cfg_text_on_top(guid_with(0x14), false);
	cfg_int cfg_show(guid_with(0x12), static_cast<int>(show_what::picture));

	engine::engine() : m_server(web_page)
	{
		m_tandas.load(cfg_tandas.get_ptr());
		m_tandas.expire(clock_seconds());
		m_thread = std::thread([this] { run(); });
		restart_server();
		push();
	}

	engine::~engine()
	{
		{
			std::lock_guard<std::mutex> lock(m_mutex);
			m_quit = true;
		}
		m_abort.abort();
		m_wake.notify_one();
		m_thread.join();
		m_server.stop();
	}

	void engine::restart_server()
	{
		m_problem = m_server.start(static_cast<unsigned short>(port_setting.get()), cfg_network);
		if (!m_problem.empty()) console::error(("Tango Projector: " + m_problem).c_str());
	}

	void engine::track(metadb_handle_ptr track)
	{
		m_letter = genre_letter(genre_of(track->get_info_ref()->info()));
		m_tandas.track(m_letter, clock_seconds());
		if (m_letter != 0) show(track);
		else
		{
			// A cortina leaves the last orchestra on, at the end of its lyrics.
			m_position = m_shown.length;
			push();
		}
		cfg_tandas = m_tandas.save().c_str();
	}

	void engine::edited(metadb_handle_ptr track)
	{
		const char letter = genre_letter(genre_of(track->get_info_ref()->info()));
		if (letter != m_letter) this->track(track);
		else if (letter != 0) show(track);
	}

	void engine::clock_changed()
	{
		if (m_letter != 0) m_position = playback_control::get()->playback_get_position();
		push();
	}

	void engine::stopped()
	{
		m_letter = 0;
		push();
	}

	void engine::second(double position)
	{
		if (m_letter != 0) m_position = position;
		m_tandas.second(clock_seconds());
		cfg_tandas = m_tandas.save().c_str();
	}

	void engine::show(metadb_handle_ptr track)
	{
		const metadb_info_container::ptr info = track->get_info_ref();
		m_performers = read_performers({ values(info->info(), { "ARTIST" }),
			values(info->info(), { "ALBUM ARTIST", "ALBUMARTIST" }),
			values(info->info(), { "CANTOR", "VOCALIST", "VOCAL", "SINGER" }) });
		m_shown.orchestra = m_performers.orchestra;
		m_shown.cantor = m_performers.cantor;
		m_shown.length = track->get_length();
		m_position = playback_control::get()->playback_get_position();
		m_track = track;
		push();
	}

	void engine::refresh() { push(); }

	void engine::reset_tandas()
	{
		m_tandas.clear();
		if (m_letter != 0) m_tandas.track(m_letter, clock_seconds());
		cfg_tandas = m_tandas.save().c_str();
		push();
	}

	void engine::push()
	{
		m_shown.tandas = m_tandas.letters();
		m_shown.position = m_position;
		m_shown.text_on_top = cfg_text_on_top;
		m_shown.playing = m_letter != 0 && !playback_control::get()->is_paused();
		auto j = std::make_unique<job>();
		j->s = m_shown;
		j->track = m_track;
		j->who = m_performers;
		j->what = static_cast<show_what>(static_cast<int>(cfg_show));
		j->folder = chosen_folder();
		{
			std::lock_guard<std::mutex> lock(m_mutex);
			m_job = std::move(j);
		}
		m_wake.notify_one();
	}

	void engine::run()
	{
		for (;;)
		{
			std::unique_ptr<job> j;
			{
				std::unique_lock<std::mutex> lock(m_mutex);
				m_wake.wait(lock, [this] { return m_quit || m_job; });
				if (m_quit) return;
				j = std::move(m_job);
			}
			try
			{
				picture_ptr p;
				if (j->what == show_what::cover && j->track.is_valid()) p = cover_of(j->track, m_abort);
				if (j->what == show_what::lyrics && j->track.is_valid()) j->s.lyrics = projector_lyrics(j->track, j->who);
				if (!p) p = orchestra_picture(j->s.orchestra, j->folder);
				m_server.publish(j->s, p);
			}
			catch (const std::exception & e)
			{
				console::error((std::string("Tango Projector: ") + e.what()).c_str());
			}
		}
	}

	std::string engine::connection_info() const
	{
		if (!m_problem.empty())
			return "Not running: " + m_problem + ".\n\nThe port can be changed in Preferences, Advanced, Tools, Tango Projector.";
		const std::string port = ":" + std::to_string(m_server.port());
		std::string s;
		const std::string missing = missing_picture_folder(chosen_folder());
		if (!missing.empty())
			s = "No orchestra pictures: this build of Tango Tagger comes without them. Put your own, named like Juan D'Arienzo.jpg, in\n    "
				+ missing + "\n\n";
		s += "On this computer, the Tango Projector app connects by itself.\n\n";
		std::string addresses;
		for (const std::string & a : local_addresses()) addresses += "    http://" + a + port + "\n";
		if (addresses.empty()) return s + "This computer is not in a network, so other devices cannot connect.";
		if (!cfg_network) s += "For other devices, first turn on View, Tango Projector, Allow other devices. Then:\n\n";
		s += "On another computer in the same network, the app finds this one by itself.\n\nOn an iPad, or in any web browser, open:\n" + addresses;
		if (cfg_network) s += "\nIf nothing connects, check that the firewall lets foobar2000 through, and that the wifi lets devices see each other.";
		return s;
	}
}
