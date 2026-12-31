// Tango Projector: shows what foobar2000 plays, full screen on the projector.

#include "client.h"   // winsock2.h, before windows.h

#include <windows.h>
#include <windowsx.h>

#include <memory>

#include "resource.h"
#include "view.h"

using namespace tangoprojector;

namespace
{
	constexpr UINT message_update = WM_APP;   // LPARAM: an update, ours to delete
	constexpr UINT_PTR timer_fade = 1, timer_pointer = 2;
	constexpr wchar_t registry_key[] = L"Software\\TangoProjector";

	enum { id_fullscreen = 1, id_automatic, id_address, id_quit, id_display = 100, id_found = 200 };

	struct display { HMONITOR handle; RECT rect; bool primary; std::wstring device; };

	HWND g_window;
	view g_view;
	client g_client;
	bool g_fullscreen = false;
	bool g_has_scene = false;
	std::size_t g_displays = 0;
	POINT g_pointer{ -1, -1 };
	std::vector<endpoint> g_found;

	// --- settings -----------------------------------------------------------

	std::wstring setting(const wchar_t * name)
	{
		wchar_t buf[512];
		DWORD size = sizeof buf;
		return ::RegGetValueW(HKEY_CURRENT_USER, registry_key, name, RRF_RT_REG_SZ, nullptr, buf, &size) == ERROR_SUCCESS ? buf : L"";
	}

	void set_setting(const wchar_t * name, const std::wstring & value)
	{
		::RegSetKeyValueW(HKEY_CURRENT_USER, registry_key, name, REG_SZ, value.c_str(), static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t)));
	}

	std::string to_utf8(const std::wstring & s)
	{
		const int in = static_cast<int>(s.size());
		std::string out(static_cast<std::size_t>(::WideCharToMultiByte(CP_UTF8, 0, s.data(), in, nullptr, 0, nullptr, nullptr)), '\0');
		::WideCharToMultiByte(CP_UTF8, 0, s.data(), in, &out[0], static_cast<int>(out.size()), nullptr, nullptr);
		return out;
	}

	// --- displays -----------------------------------------------------------

	std::vector<display> displays()
	{
		std::vector<display> all;
		::EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR m, HDC, RECT *, LPARAM p) -> BOOL
		{
			MONITORINFOEXW i{};
			i.cbSize = sizeof i;
			if (::GetMonitorInfoW(m, &i))
				reinterpret_cast<std::vector<display> *>(p)->push_back({ m, i.rcMonitor, (i.dwFlags & MONITORINFOF_PRIMARY) != 0, i.szDevice });
			return TRUE;
		}, reinterpret_cast<LPARAM>(&all));
		return all;
	}

	//! The display chosen in the menu, else one that is not the main one.
	display projector(const std::vector<display> & all)
	{
		const std::wstring chosen = setting(L"Display");
		for (const display & d : all) if (d.device == chosen) return d;
		for (const display & d : all) if (!d.primary) return d;
		return all.empty() ? display{} : all.front();
	}

	void set_fullscreen(bool on)
	{
		const std::vector<display> all = displays();
		g_displays = all.size();
		const display d = projector(all);
		g_fullscreen = on;
		RECT r = d.rect;
		if (!on)
		{
			for (const display & p : all) if (p.primary) r = p.rect;
			const int w = r.right - r.left, h = r.bottom - r.top;
			::InflateRect(&r, -w / 4, -h / 4);
		}
		::SetWindowLongPtrW(g_window, GWL_STYLE, (on ? WS_POPUP : WS_OVERLAPPEDWINDOW) | WS_VISIBLE);
		// On top only on a second display, or the DJ could not reach foobar2000.
		::SetWindowPos(g_window, on && !d.primary ? HWND_TOPMOST : HWND_NOTOPMOST, r.left, r.top, r.right - r.left, r.bottom - r.top,
			SWP_FRAMECHANGED | SWP_NOACTIVATE);
		::SetThreadExecutionState(on ? ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED : ES_CONTINUOUS);
	}

	// --- connection ---------------------------------------------------------

	void connect()
	{
		if (!g_has_scene) g_view.show_message(L"Looking for foobar2000\x2026");
		g_client.start(to_utf8(setting(L"Address")), [](update u)
		{
			auto p = std::make_unique<update>(std::move(u));
			if (::PostMessageW(g_window, message_update, 0, reinterpret_cast<LPARAM>(p.get()))) p.release();
		});
	}

	void on_update(const update & u)
	{
		// When the connection is lost the last scene stays: the dancers need
		// not know.
		if (u.has_state) { g_view.show(u.s, u.picture); g_has_scene = true; }
		else if (!g_has_scene)
			g_view.show_message(u.status == connection::several
				? L"Several computers play music here: right click to choose one" : L"Looking for foobar2000\x2026");
	}

	INT_PTR CALLBACK address_dialog(HWND dialog, UINT message, WPARAM wparam, LPARAM)
	{
		if (message == WM_INITDIALOG) { ::SetDlgItemTextW(dialog, IDC_ADDRESS, setting(L"Address").c_str()); return TRUE; }
		if (message != WM_COMMAND) return FALSE;
		if (LOWORD(wparam) == IDOK)
		{
			wchar_t buf[256] = L"";
			::GetDlgItemTextW(dialog, IDC_ADDRESS, buf, ARRAYSIZE(buf));
			std::wstring s = buf;
			s.erase(0, s.find_first_not_of(L" \t"));
			s.erase(s.find_last_not_of(L" \t") + 1);
			set_setting(L"Address", s);
			connect();
		}
		if (LOWORD(wparam) == IDOK || LOWORD(wparam) == IDCANCEL) ::EndDialog(dialog, 0);
		return TRUE;
	}

	void show_menu(POINT at)
	{
		const HMENU menu = ::CreatePopupMenu(), where = ::CreatePopupMenu(), from = ::CreatePopupMenu();

		const std::vector<display> all = displays();
		const std::wstring current = projector(all).device;
		for (std::size_t i = 0; i < all.size(); i++)
		{
			const RECT & r = all[i].rect;
			const std::wstring text = L"Display " + std::to_wstring(i + 1) + L" (" + std::to_wstring(r.right - r.left) + L" x " +
				std::to_wstring(r.bottom - r.top) + (all[i].primary ? L", main)" : L")");
			::AppendMenuW(where, all[i].device == current ? MF_CHECKED : 0, id_display + i, text.c_str());
		}

		const std::wstring address = setting(L"Address");
		::AppendMenuW(from, address.empty() ? MF_CHECKED : 0, id_automatic, L"Automatic");
		const HCURSOR before = ::SetCursor(::LoadCursor(nullptr, IDC_WAIT));
		g_found = discover(400);
		::SetCursor(before);
		bool listed = address.empty();
		for (std::size_t i = 0; i < g_found.size() && i < 50; i++)
		{
			const std::wstring host = to_wide(g_found[i].host + ":" + std::to_string(g_found[i].port));
			listed |= host == address;
			::AppendMenuW(from, host == address ? MF_CHECKED : 0, id_found + i, (to_wide(g_found[i].name) + L" (" + host + L")").c_str());
		}
		::AppendMenuW(from, MF_SEPARATOR, 0, nullptr);
		::AppendMenuW(from, listed ? 0 : MF_CHECKED, id_address, listed ? L"Address\x2026" : (L"Address: " + address + L"\x2026").c_str());

		::AppendMenuW(menu, g_fullscreen ? MF_CHECKED : 0, id_fullscreen, L"Full screen\tF");
		::AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(where), L"Projector");
		::AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(from), L"Connect to");
		::AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
		::AppendMenuW(menu, 0, id_quit, L"Quit");
		::SetForegroundWindow(g_window);
		const int id = ::TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, at.x, at.y, 0, g_window, nullptr);
		::DestroyMenu(menu);

		if (id == id_fullscreen) set_fullscreen(!g_fullscreen);
		else if (id == id_quit) ::DestroyWindow(g_window);
		else if (id == id_address) ::DialogBoxParamW(::GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDD_ADDRESS), g_window, address_dialog, 0);
		else if (id == id_automatic) { set_setting(L"Address", L""); connect(); }
		else if (id >= id_found && id - id_found < static_cast<int>(g_found.size()))
		{
			const endpoint & e = g_found[static_cast<std::size_t>(id - id_found)];
			set_setting(L"Address", to_wide(e.host + ":" + std::to_string(e.port)));
			connect();
		}
		else if (id >= id_display && id - id_display < static_cast<int>(all.size()))
		{
			set_setting(L"Display", all[static_cast<std::size_t>(id - id_display)].device);
			set_fullscreen(true);
		}
	}

	// --- window -------------------------------------------------------------

	LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
	{
		switch (message)
		{
		case message_update:
			on_update(*std::unique_ptr<update>(reinterpret_cast<update *>(lparam)));
			return 0;
		case WM_PAINT:
			::ValidateRect(window, nullptr);
			if (g_view.paint()) ::SetTimer(window, timer_fade, 15, nullptr);
			return 0;
		case WM_ERASEBKGND:
			return 1;
		case WM_TIMER:
			::KillTimer(window, wparam);
			if (wparam == timer_fade) ::InvalidateRect(window, nullptr, FALSE);
			else if (g_fullscreen)
			{
				POINT p;
				::GetCursorPos(&p);
				if (::WindowFromPoint(p) == window) ::SetCursor(nullptr);
			}
			return 0;
		case WM_SIZE:
			g_view.resize();
			return 0;
		case WM_MOUSEMOVE:
		{
			// Also sent when nothing moved.
			const POINT p{ GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam) };
			if (p.x == g_pointer.x && p.y == g_pointer.y) return 0;
			g_pointer = p;
			::SetCursor(::LoadCursor(nullptr, IDC_ARROW));
			::SetTimer(window, timer_pointer, 2000, nullptr);
			return 0;
		}
		case WM_SETCURSOR:
			if (LOWORD(lparam) == HTCLIENT) return TRUE;   // WM_MOUSEMOVE does
			break;
		case WM_LBUTTONDBLCLK:
			set_fullscreen(!g_fullscreen);
			return 0;
		case WM_KEYDOWN:
			if (wparam == 'F' || wparam == VK_F11) set_fullscreen(!g_fullscreen);
			else if (wparam == VK_ESCAPE && g_fullscreen) set_fullscreen(false);
			return 0;
		case WM_CONTEXTMENU:
		{
			POINT p{ GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam) };
			if (lparam == -1) { p = { 0, 0 }; ::ClientToScreen(window, &p); }   // the keyboard's menu key
			show_menu(p);
			return 0;
		}
		case WM_DISPLAYCHANGE:
		{
			// The projector was plugged in or out, or changed its resolution.
			const std::size_t count = displays().size();
			if (count != g_displays) set_fullscreen(count > 1);
			else if (g_fullscreen) set_fullscreen(true);
			return 0;
		}
		case WM_DESTROY:
			g_client.stop();
			::PostQuitMessage(0);
			return 0;
		}
		return ::DefWindowProcW(window, message, wparam, lparam);
	}
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, wchar_t *, int)
{
	if (FAILED(::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
	WNDCLASSW c{};
	c.style = CS_DBLCLKS;
	c.lpfnWndProc = window_proc;
	c.hInstance = instance;
	c.hIcon = ::LoadIcon(nullptr, IDI_APPLICATION);
	c.lpszClassName = L"TangoProjector";
	::RegisterClassW(&c);
	g_window = ::CreateWindowExW(0, c.lpszClassName, L"Tango Projector", WS_OVERLAPPEDWINDOW, 0, 0, 960, 600, nullptr, nullptr, instance, nullptr);
	if (g_window == nullptr || !g_view.create(g_window))
	{
		::MessageBoxW(nullptr, L"Direct2D is not available on this computer.", L"Tango Projector", MB_ICONERROR);
		return 1;
	}
	set_fullscreen(displays().size() > 1);
	connect();

	MSG m;
	while (::GetMessageW(&m, nullptr, 0, 0) > 0)
	{
		::TranslateMessage(&m);
		::DispatchMessageW(&m);
	}
	return 0;
}
