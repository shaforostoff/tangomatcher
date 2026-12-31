#include "stdafx.h"

// View > Tango Projector, and what tells the engine about playback. The engine
// only exists while the projector is enabled.

#include <memory>

#include "projector_engine.h"

namespace tangoprojector
{
	namespace
	{
		std::unique_ptr<engine> g_engine;

		void apply_enabled()
		{
			if (!cfg_enabled) { g_engine.reset(); return; }
			if (g_engine) return;
			g_engine = std::make_unique<engine>();
			metadb_handle_ptr track;
			if (playback_control::get()->get_now_playing(track)) g_engine->track(track);
		}

		class init : public initquit
		{
			void on_init() override { apply_enabled(); }
			void on_quit() override { g_engine.reset(); }
		};
		initquit_factory_t<init> g_init;

		class callbacks : public play_callback_static
		{
			unsigned get_flags() override
			{
				return flag_on_playback_new_track | flag_on_playback_edited | flag_on_playback_time |
					flag_on_playback_seek | flag_on_playback_pause | flag_on_playback_stop;
			}
			void on_playback_new_track(metadb_handle_ptr track) override { if (g_engine) g_engine->track(track); }
			void on_playback_edited(metadb_handle_ptr track) override { if (g_engine) g_engine->edited(track); }
			void on_playback_time(double position) override { if (g_engine) g_engine->second(position); }
			void on_playback_seek(double) override { if (g_engine) g_engine->clock_changed(); }
			void on_playback_pause(bool) override { if (g_engine) g_engine->clock_changed(); }
			void on_playback_stop(play_control::t_stop_reason reason) override
			{
				if (g_engine && reason != play_control::stop_reason_starting_another) g_engine->stopped();
			}
			void on_playback_starting(play_control::t_track_command, bool) override {}
			void on_playback_dynamic_info(const file_info &) override {}
			void on_playback_dynamic_info_track(const file_info &) override {}
			void on_volume_change(float) override {}
		};
		play_callback_static_factory_t<callbacks> g_callbacks;

		// {0F0E9F55-6A0A-4B7F-8C41-5E6D2B7C1A00} and up
		constexpr GUID guid_with(unsigned char last)
		{
			return { 0x0f0e9f55, 0x6a0a, 0x4b7f, { 0x8c, 0x41, 0x5e, 0x6d, 0x2b, 0x7c, 0x1a, last } };
		}
		mainmenu_group_popup_factory g_menu(guid_with(0), mainmenu_groups::view, mainmenu_commands::sort_priority_dontcare, "Tango Projector");

		class commands : public mainmenu_commands
		{
			// Shown in this order.
			enum { enabled, network, picture, cover, lyrics, on_top, reset, info, count };

			t_uint32 get_command_count() override { return count; }
			GUID get_command(t_uint32 i) override
			{
				// on_top came later; the others keep theirs, for the user's shortcuts.
				return guid_with(static_cast<unsigned char>(i == on_top ? 8 : i > on_top ? i : 1 + i));
			}
			GUID get_parent() override { return guid_with(0); }
			void get_name(t_uint32 i, pfc::string_base & out) override
			{
				static const char * const names[] = { "Enable projector", "Allow other devices", "Show orchestra picture",
					"Show cover art", "Show lyrics", "Text on top", "Reset tanda history", "Connection info" };
				out = names[i];
			}
			bool get_description(t_uint32 i, pfc::string_base & out) override
			{
				static const char * const texts[] = {
					"Shows what plays in the Tango Projector app or in a web browser.",
					"Lets a projector computer or an iPad in the same network connect.",
					"Fills the projector with the orchestra's picture.",
					"Fills the projector with the track's cover art, or the orchestra's picture when it has none.",
					"Fills the projector with the Spanish lyrics, or the orchestra's picture when there are none.",
					"Puts the orchestra, the singer and the tandas at the top of the screen, to be seen over the dancers.",
					"Starts the evening's tandas from the beginning.",
					"Shows the addresses for the projector and the iPad." };
				out = texts[i];
				return true;
			}
			bool get_display(t_uint32 i, pfc::string_base & text, t_uint32 & flags) override
			{
				get_name(i, text);
				flags = 0;
				if ((i == enabled && cfg_enabled) || (i == network && cfg_network) || (i == on_top && cfg_text_on_top)) flags |= flag_checked;
				if (i >= picture && i <= lyrics && static_cast<int>(cfg_show) == static_cast<int>(i - picture)) flags |= flag_radiochecked;
				if (i != enabled && !g_engine) flags |= flag_disabled;
				return true;
			}
			void execute(t_uint32 i, service_ptr_t<service_base>) override
			{
				if (i == enabled)
				{
					cfg_enabled = !cfg_enabled;
					apply_enabled();
					if (g_engine) show_info();
					return;
				}
				if (!g_engine) return;
				switch (i)
				{
				case network:
					cfg_network = !cfg_network;
					g_engine->restart_server();
					if (cfg_network) show_info();
					break;
				case picture: case cover: case lyrics:
					cfg_show = static_cast<int>(i - picture);   // show_what's order
					g_engine->refresh();
					break;
				case on_top:
					cfg_text_on_top = !cfg_text_on_top;
					g_engine->refresh();
					break;
				case reset: g_engine->reset_tandas(); break;
				case info: show_info(); break;
				}
			}
			static void show_info()
			{
				const std::string text = g_engine->connection_info();
				popup_message_v3::query_t q;
				q.title = "Tango Projector";
				q.msg = text.c_str();
				q.buttons = q.defButton = popup_message_v3::buttonOK;
				q.icon = popup_message_v3::iconInformation;
				q.wndParent = core_api::get_main_window();
				popup_message_v3::get()->show_query(q);
			}
		};
		mainmenu_commands_factory_t<commands> g_commands;
	}
}
