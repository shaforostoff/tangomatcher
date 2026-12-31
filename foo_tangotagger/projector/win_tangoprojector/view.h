#pragma once

// Draws the scene with Direct2D: the picture or the lyrics, then the
// orchestra, the cantor and the tandas under it, or above it. A new scene fades in over the
// old one. Lyrics too long to be read at a size that fits scroll by with the
// track.

#include <windows.h>

#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <string>
#include <vector>

#include "state.h"

namespace tangoprojector
{
	class view
	{
	public:
		bool create(HWND window);
		void show(const state & s, const std::string & picture);
		//! Instead of a scene, while there is none.
		void show_message(const std::wstring & text);
		//! Draws. True while something moves and it wants to be called again.
		bool paint();
		void resize();

	private:
		template <class T> using com = Microsoft::WRL::ComPtr<T>;

		struct scene
		{
			std::wstring orchestra, cantor, tandas, message;
			com<IWICBitmapSource> picture;     //!< decoded, full size
			com<ID2D1Bitmap> bitmap;           //!< at the size it is shown
			D2D1_SIZE_F fitted_to{ 0, 0 };     //!< the room bitmap or columns were made for

			bool text_on_top = false;

			std::vector<std::wstring> lyrics;  //!< lines; empty for none
			std::size_t column_break = 0;
			std::vector<com<IDWriteTextLayout>> columns;
			bool scrolls = false;
			double position = 0, length = 0;   //!< of the track, at `clock`
			bool playing = false;
			ULONGLONG clock = 0;
		};

		void next(scene s);
		void draw(scene & s, D2D1_SIZE_F size);
		float draw_line(const std::wstring & text, float font, float y, bool down, D2D1_SIZE_F size, ID2D1Brush * brush, bool is_tandas);
		void draw_picture(scene & s, D2D1_RECT_F room);
		void draw_lyrics(scene & s, D2D1_RECT_F room, float unit);
		void lay_out_lyrics(scene & s, float width, float height, float unit);
		com<IDWriteTextLayout> text_block(const std::vector<std::wstring> & lines, std::size_t from, std::size_t to, float font, float wrap_at);
		com<IWICBitmapSource> decode(const std::string & bytes);
		bool make_target();
		void drop_target();

		HWND m_window = nullptr;
		com<ID2D1Factory> m_d2d;
		com<IDWriteFactory> m_dwrite;
		com<IWICImagingFactory> m_wic;
		com<ID2D1HwndRenderTarget> m_target;
		com<ID2D1Layer> m_layer;
		com<ID2D1SolidColorBrush> m_bright, m_soft, m_dim, m_accent, m_black;
		scene m_now, m_before;
		state m_state;                         //!< what m_now shows
		bool m_moving = false;
		ULONGLONG m_fade_start = 0;            //!< 0: no fade
	};

	std::wstring to_wide(const std::string & utf8);
}
