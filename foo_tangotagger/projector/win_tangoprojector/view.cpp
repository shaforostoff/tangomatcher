#include "view.h"

#include <algorithm>
#include <cmath>
#include <memory>

#include "lyrics.h"

namespace tangoprojector
{
	namespace
	{
		constexpr float fade_milliseconds = 700;

		// Of the lyrics, in hundredths of the window's shorter side; the same
		// in web/index.html.
		constexpr float largest_lyrics = 5.5f, smallest_lyrics = 3, scrolling_lyrics = 5;

		//! How far the lyrics have scrolled, 0 to 1. The orchestra has the first
		//! bars and the last to itself.
		float progress(double position, double length)
		{
			if (length <= 0) return 0;
			return static_cast<float>((std::min)(1.0, (std::max)(0.0, (position / length - 0.08) / 0.87)));
		}
	}

	std::wstring to_wide(const std::string & utf8)
	{
		const int in = static_cast<int>(utf8.size());
		std::wstring s(static_cast<std::size_t>(::MultiByteToWideChar(CP_UTF8, 0, utf8.data(), in, nullptr, 0)), L'\0');
		::MultiByteToWideChar(CP_UTF8, 0, utf8.data(), in, &s[0], static_cast<int>(s.size()));
		return s;
	}

	bool view::create(HWND window)
	{
		m_window = window;
		return SUCCEEDED(::D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, m_d2d.GetAddressOf())) &&
			SUCCEEDED(::DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
				reinterpret_cast<IUnknown **>(m_dwrite.GetAddressOf()))) &&
			SUCCEEDED(::CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&m_wic)));
	}

	view::com<IWICBitmapSource> view::decode(const std::string & bytes)
	{
		com<IWICStream> stream;
		com<IWICBitmapDecoder> decoder;
		com<IWICBitmapFrameDecode> frame;
		com<IWICFormatConverter> converter;
		com<IWICBitmap> bitmap;
		// The bitmap keeps its own copy; `bytes` is only needed in here.
		if (bytes.empty() ||
			FAILED(m_wic->CreateStream(&stream)) ||
			FAILED(stream->InitializeFromMemory(reinterpret_cast<BYTE *>(const_cast<char *>(bytes.data())), static_cast<DWORD>(bytes.size()))) ||
			FAILED(m_wic->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder)) ||
			FAILED(decoder->GetFrame(0, &frame)) ||
			FAILED(m_wic->CreateFormatConverter(&converter)) ||
			FAILED(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) ||
			FAILED(m_wic->CreateBitmapFromSource(converter.Get(), WICBitmapCacheOnLoad, &bitmap)))
			return nullptr;
		return bitmap;
	}

	void view::show(const state & s, const std::string & picture)
	{
		const auto set_clock = [&](scene & c)
		{
			c.position = s.position;
			c.length = s.length;
			c.playing = s.playing;
			c.clock = ::GetTickCount64();
		};
		if (m_now.message.empty() && m_state.same_scene(s))
		{
			// Paused, resumed or sought.
			set_clock(m_now);
			::InvalidateRect(m_window, nullptr, FALSE);
			return;
		}
		m_state = s;
		scene n;
		set_clock(n);
		n.text_on_top = s.text_on_top;
		n.orchestra = to_wide(s.orchestra);
		n.cantor = to_wide(s.cantor);
		n.tandas = to_wide(s.tandas);
		if (s.lyrics.empty()) n.picture = decode(picture);
		else
		{
			const std::vector<std::string> lines = split_lines(s.lyrics);
			for (const std::string & l : lines) n.lyrics.push_back(to_wide(l));
			n.column_break = column_break(lines);
		}
		next(std::move(n));
	}

	void view::show_message(const std::wstring & text)
	{
		if (text == m_now.message) return;
		scene n;
		n.message = text;
		next(std::move(n));
	}

	void view::next(scene s)
	{
		m_before = std::move(m_now);
		m_now = std::move(s);
		m_fade_start = ::GetTickCount64();
		::InvalidateRect(m_window, nullptr, FALSE);
	}

	bool view::make_target()
	{
		if (m_target) return true;
		RECT r;
		::GetClientRect(m_window, &r);
		// 96 dpi: sizes are all relative to the window, so in pixels.
		if (FAILED(m_d2d->CreateHwndRenderTarget(
			D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(), 96, 96),
			D2D1::HwndRenderTargetProperties(m_window, D2D1::SizeU(r.right, r.bottom)), &m_target))) return false;
		m_target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
		m_target->CreateLayer(nullptr, &m_layer);
		m_target->CreateSolidColorBrush(D2D1::ColorF(0xffffff), &m_bright);
		m_target->CreateSolidColorBrush(D2D1::ColorF(0xd8d0c0), &m_soft);
		m_target->CreateSolidColorBrush(D2D1::ColorF(0x8a8478), &m_dim);
		m_target->CreateSolidColorBrush(D2D1::ColorF(0xffc850), &m_accent);
		m_target->CreateSolidColorBrush(D2D1::ColorF(0x000000), &m_black);
		if (m_layer && m_bright && m_soft && m_dim && m_accent && m_black) return true;
		drop_target();
		return false;
	}

	void view::drop_target()
	{
		m_target.Reset();
		m_layer.Reset();
		for (com<ID2D1SolidColorBrush> * b : { std::addressof(m_bright), std::addressof(m_soft), std::addressof(m_dim), std::addressof(m_accent), std::addressof(m_black) })
			b->Reset();
		m_now.bitmap.Reset();
		m_before.bitmap.Reset();
	}

	void view::resize()
	{
		RECT r;
		::GetClientRect(m_window, &r);
		if (m_target && FAILED(m_target->Resize(D2D1::SizeU(r.right, r.bottom)))) drop_target();
		::InvalidateRect(m_window, nullptr, FALSE);
	}

	void view::draw_picture(scene & s, D2D1_RECT_F room)
	{
		const float w = room.right - room.left, h = room.bottom - room.top;
		UINT iw = 0, ih = 0;
		if (!s.picture || w < 1 || h < 1 || FAILED(s.picture->GetSize(&iw, &ih)) || iw == 0 || ih == 0) return;
		const float scale = (std::min)(w / iw, h / ih);
		if (!s.bitmap || s.fitted_to.width != w || s.fitted_to.height != h)
		{
			// Direct2D shrinks a large picture badly, so WIC does; and a
			// picture larger than a texture could not be drawn at all.
			s.bitmap.Reset();
			com<IWICBitmapSource> source = s.picture;
			com<IWICBitmapScaler> scaler;
			if (scale < 1 && SUCCEEDED(m_wic->CreateBitmapScaler(&scaler)) &&
				SUCCEEDED(scaler->Initialize(s.picture.Get(), (std::max)(1u, static_cast<UINT>(std::lround(iw * scale))),
					(std::max)(1u, static_cast<UINT>(std::lround(ih * scale))), WICBitmapInterpolationModeFant)))
				source = scaler;
			if (FAILED(m_target->CreateBitmapFromWicBitmap(source.Get(), &s.bitmap))) return;
			s.fitted_to = { w, h };
		}
		const float x = room.left + (w - iw * scale) / 2, y = room.top + (h - ih * scale) / 2;
		m_target->DrawBitmap(s.bitmap.Get(), D2D1::RectF(x, y, x + iw * scale, y + ih * scale));
	}

	view::com<IDWriteTextLayout> view::text_block(const std::vector<std::wstring> & lines, std::size_t from, std::size_t to, float font, float wrap_at)
	{
		std::wstring text;
		for (std::size_t i = from; i < to; i++) text += lines[i] + (i + 1 < to ? L"\n" : L"");
		com<IDWriteTextFormat> format;
		com<IDWriteTextLayout> layout;
		if (FAILED(m_dwrite->CreateTextFormat(L"Georgia", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
			DWRITE_FONT_STRETCH_NORMAL, font, L"", &format))) return nullptr;
		format->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, font * 1.25f, font * 0.95f);
		if (wrap_at > 0) format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
		else format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
		m_dwrite->CreateTextLayout(text.data(), static_cast<UINT32>(text.size()), format.Get(), wrap_at, 0, &layout);
		return layout;
	}

	void view::lay_out_lyrics(scene & s, float width, float height, float unit)
	{
		s.columns.clear();
		s.scrolls = false;
		// The second column starts after the blank line at the break.
		const std::size_t count = s.lyrics.size(), end = s.column_break;
		const std::size_t start = end < count && s.lyrics[end].empty() ? end + 1 : end;
		const float gap = 8 * unit, reference = 20;

		const auto largest_font = [&](std::initializer_list<com<IDWriteTextLayout>> blocks, float column_width)
		{
			float font = largest_lyrics * unit;
			for (const com<IDWriteTextLayout> & b : blocks)
			{
				DWRITE_TEXT_METRICS m{};
				if (!b || FAILED(b->GetMetrics(&m)) || m.width <= 0 || m.height <= 0) return 0.f;
				font = (std::min)(font, reference * 0.99f * (std::min)(height / m.height, column_width / m.width));
			}
			return font;
		};
		const float one = largest_font({ text_block(s.lyrics, 0, count, reference, 0) }, width);
		const float two = start < count && end > 0 ? largest_font({ text_block(s.lyrics, 0, end, reference, 0),
			text_block(s.lyrics, start, count, reference, 0) }, (width - gap) / 2) : 0;
		const float font = (std::max)(one, two);
		if (font < smallest_lyrics * unit)
		{
			s.scrolls = true;
			s.columns.push_back(text_block(s.lyrics, 0, count, scrolling_lyrics * unit, width));
		}
		else if (one >= two) s.columns.push_back(text_block(s.lyrics, 0, count, font, 0));
		else
		{
			s.columns.push_back(text_block(s.lyrics, 0, end, font, 0));
			s.columns.push_back(text_block(s.lyrics, start, count, font, 0));
		}
	}

	void view::draw_lyrics(scene & s, D2D1_RECT_F room, float unit)
	{
		const float w = room.right - room.left, h = room.bottom - room.top;
		if (w < 1 || h < 1) return;
		if (s.columns.empty() || s.fitted_to.width != w || s.fitted_to.height != h)
		{
			lay_out_lyrics(s, w, h, unit);
			s.fitted_to = { w, h };
		}
		float total = 0, tallest = 0;
		std::vector<DWRITE_TEXT_METRICS> metrics;
		for (const com<IDWriteTextLayout> & c : s.columns)
		{
			DWRITE_TEXT_METRICS m{};
			if (!c || FAILED(c->GetMetrics(&m))) return;
			metrics.push_back(m);
			total += m.width;
			tallest = (std::max)(tallest, m.height);
		}
		if (s.scrolls)
		{
			const double position = s.position + (s.playing ? (::GetTickCount64() - s.clock) / 1000.0 : 0);
			const float done = progress(position, s.length);
			m_moving = m_moving || (s.playing && done < 1);
			m_target->PushAxisAlignedClip(room, D2D1_ANTIALIAS_MODE_ALIASED);
			m_target->DrawTextLayout(D2D1::Point2F(room.left, room.top - done * (std::max)(0.f, tallest - h)), s.columns[0].Get(), m_soft.Get());
			m_target->PopAxisAlignedClip();
			return;
		}
		// The columns together in the middle, their tops level.
		const float gap = 8 * unit;
		float x = room.left + (w - total - gap * (s.columns.size() - 1)) / 2;
		for (std::size_t i = 0; i < s.columns.size(); i++)
		{
			m_target->DrawTextLayout(D2D1::Point2F(x, room.top + (h - tallest) / 2), s.columns[i].Get(), m_soft.Get());
			x += metrics[i].width + gap;
		}
	}

	//! One centred line, shrunk if it is too wide: down from `y`, or up from it.
	//! Returns where the next one goes.
	float view::draw_line(const std::wstring & text, float font, float y, bool down, D2D1_SIZE_F size, ID2D1Brush * brush, bool is_tandas)
	{
		if (text.empty()) return y;
		com<IDWriteTextFormat> format;
		com<IDWriteTextLayout> layout;
		DWRITE_TEXT_METRICS m{};
		const float room = size.width * 0.94f;
		for (int attempt = 0; attempt < 2; attempt++)
		{
			if (FAILED(m_dwrite->CreateTextFormat(is_tandas ? L"Segoe UI" : L"Georgia", nullptr, DWRITE_FONT_WEIGHT_NORMAL,
				DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, font, L"", &format))) return y;
			format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
			if (FAILED(m_dwrite->CreateTextLayout(text.data(), static_cast<UINT32>(text.size()), format.Get(), 0, 0, &layout))) return y;
			if (is_tandas)
			{
				const DWRITE_TEXT_RANGE last{ static_cast<UINT32>(text.size() - 1), 1 };
				layout->SetDrawingEffect(m_accent.Get(), last);
				layout->SetFontWeight(DWRITE_FONT_WEIGHT_BOLD, last);
			}
			layout->GetMetrics(&m);
			if (m.widthIncludingTrailingWhitespace <= room) break;
			font *= room / m.widthIncludingTrailingWhitespace;
		}
		const float top = down ? y : y - m.height;
		m_target->DrawTextLayout(D2D1::Point2F((size.width - m.widthIncludingTrailingWhitespace) / 2, top), layout.Get(), brush);
		return down ? y + m.height : top;
	}

	void view::draw(scene & s, D2D1_SIZE_F size)
	{
		m_target->FillRectangle(D2D1::RectF(0, 0, size.width, size.height), m_black.Get());
		// The same proportions as web/index.html.
		const float unit = (std::min)(size.width, size.height) / 100;
		if (!s.message.empty())
		{
			draw_line(s.message, 4 * unit, size.height / 2 + 3 * unit, false, size, m_dim.Get(), false);
			return;
		}
		std::wstring tandas;
		for (const wchar_t c : s.tandas) { if (!tandas.empty()) tandas += L"\x2002"; tandas += c; }
		struct line { std::wstring text; float font; ID2D1Brush * brush; bool is_tandas; };
		std::vector<line> lines;
		const bool lyrics = !s.lyrics.empty();
		if (lyrics)   // one line for the names, to leave the room to the lyrics
			lines = { { s.cantor.empty() ? s.orchestra : s.orchestra + L" \x00b7 " + s.cantor, 5, m_bright.Get(), false },
				{ tandas, 4, m_dim.Get(), true } };
		else
			lines = { { s.orchestra, 8, m_bright.Get(), false }, { s.cantor, 5.5f, m_soft.Get(), false }, { tandas, 5, m_dim.Get(), true } };
		if (!s.text_on_top) std::reverse(lines.begin(), lines.end());

		float y = s.text_on_top ? 2 * unit : size.height - 2 * unit;
		for (const line & l : lines) y = draw_line(l.text, l.font * unit, y, s.text_on_top, size, l.brush, l.is_tandas);

		const float gap = (lyrics ? 2 : 1.5f) * unit;
		const D2D1_RECT_F room = s.text_on_top ? D2D1::RectF(3 * unit, y + gap, size.width - 3 * unit, size.height - 3 * unit)
			: D2D1::RectF(3 * unit, 3 * unit, size.width - 3 * unit, y - gap);
		if (lyrics) draw_lyrics(s, room, unit);
		else draw_picture(s, room);
	}

	bool view::paint()
	{
		if (!make_target()) return false;
		float t = 1;
		if (m_fade_start != 0)
		{
			t = (::GetTickCount64() - m_fade_start) / fade_milliseconds;
			if (t >= 1) { t = 1; m_fade_start = 0; m_before = scene(); }
		}
		const D2D1_SIZE_F size = m_target->GetSize();
		m_moving = false;
		m_target->BeginDraw();
		if (t < 1)
		{
			draw(m_before, size);
			m_target->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
				D2D1::IdentityMatrix(), t * t * (3 - 2 * t)), m_layer.Get());
		}
		draw(m_now, size);
		if (t < 1) m_target->PopLayer();
		if (m_target->EndDraw() == D2DERR_RECREATE_TARGET)
		{
			drop_target();
			return true;
		}
		return m_fade_start != 0 || m_moving;
	}
}
