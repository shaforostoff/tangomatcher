#include "stdafx.h"

#include "projector_pictures.h"

#include "title_match.h"
#include "track.h"

#if TANGOPROJECTOR_EMBED_PICTURES
#include "embedded_pictures.h"   // generated: embedded_picture_names, from resource 1000 on
#else
#include <filesystem>
#include <fstream>
#include <iterator>
#ifdef _WIN32
#include <shlobj.h>
#endif
#endif

namespace tangoprojector
{
	namespace
	{
		int choose(const std::vector<std::string> & names, const std::string & orchestra)
		{
			const int i = find_picture(names, orchestra);
			return i >= 0 ? i : find_picture(names, "default");
		}
	}

#if TANGOPROJECTOR_EMBED_PICTURES
	std::string missing_picture_folder(const std::string &) { return std::string(); }

	picture_ptr orchestra_picture(const std::string & orchestra, const std::string &)
	{
		static const std::vector<std::string> names = embedded_picture_names();
		const int i = choose(names, orchestra);
		if (i < 0) return nullptr;
		const HINSTANCE self = core_api::get_my_instance();
		const HRSRC found = FindResource(self, MAKEINTRESOURCE(1000 + i), RT_RCDATA);
		const HGLOBAL loaded = found ? LoadResource(self, found) : nullptr;
		if (!loaded) return nullptr;
		return picture_from(std::string(static_cast<const char *>(LockResource(loaded)), SizeofResource(self, found)));
	}
#else
	namespace
	{
		namespace fs = std::filesystem;

		//! TangoTagger in the user's Pictures, wherever Windows has those.
		fs::path usual_folder()
		{
			fs::path out;
#ifdef _WIN32
			PWSTR pictures = nullptr;
			if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Pictures, 0, nullptr, &pictures))) out = fs::path(pictures) / "TangoTagger";
			CoTaskMemFree(pictures);
#else
			if (const char * home = getenv("HOME")) out = fs::path(home) / "Pictures" / "TangoTagger";
#endif
			return out;
		}

		fs::path picture_folder(const std::string & chosen)
		{
			std::vector<fs::path> folders;
			if (!chosen.empty()) folders.push_back(fs::u8path(chosen));
			pfc::string8 profile;
			if (filesystem::g_get_native_path(core_api::get_profile_path(), profile))
				folders.push_back(fs::u8path(profile.get_ptr()) / "tango-pictures");
			folders.push_back(usual_folder());
			std::error_code error;
			for (const fs::path & f : folders)
				if (fs::is_directory(f, error)) return f;
			return fs::path();
		}
	}

	std::string missing_picture_folder(const std::string & folder)
	{
		return picture_folder(folder).empty() ? usual_folder().u8string() : std::string();
	}

	picture_ptr orchestra_picture(const std::string & orchestra, const std::string & folder)
	{
		const fs::path from = picture_folder(folder);
		if (from.empty()) return nullptr;
		std::vector<fs::path> files;
		std::vector<std::string> names;
		std::error_code error;
		for (fs::directory_iterator i(from, error), end; !error && i != end; i.increment(error))
		{
			const std::string type = tangotagger::fold_key(i->path().extension().u8string());
			if (type != "jpg" && type != "jpeg" && type != "png" && type != "webp" && type != "gif" && type != "bmp") continue;
			files.push_back(i->path());
			names.push_back(i->path().stem().u8string());
		}
		const int i = choose(names, orchestra);
		if (i < 0) return nullptr;
		std::ifstream file(files[i], std::ios::binary);
		return picture_from(std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()));
	}
#endif
}
