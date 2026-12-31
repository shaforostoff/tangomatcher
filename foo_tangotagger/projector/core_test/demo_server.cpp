// The plugin's server with a made-up milonga instead of foobar2000, for working
// on a screen: demo_server <folder of pictures> [seconds a track] [network] [top]
// Every third track comes with lyrics, some of them long.

#include <chrono>
#include <cstdlib>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <thread>

#include "page.h"
#include "protocol.h"
#include "server.h"
#include "tandas.h"
#include "track.h"

using namespace tangoprojector;

int main(int argc, char ** argv)
{
	if (argc < 2) { std::puts("demo_server <folder of pictures> [seconds a track] [network] [top]"); return 1; }
	const int seconds = argc > 2 ? std::atoi(argv[2]) : 5;
	std::vector<std::filesystem::path> files;
	std::vector<std::string> names;
	for (const auto & e : std::filesystem::directory_iterator(argv[1]))
	{
		files.push_back(e.path());
		names.push_back(e.path().stem().u8string());
	}

	bool network = false, top = false;
	for (int i = 3; i < argc; i++)
	{
		network = network || std::string(argv[i]) == "network";
		top = top || std::string(argv[i]) == "top";
	}

	server s(web_page);
	const std::string problem = s.start(default_port, network);
	if (!problem.empty()) { std::puts(problem.c_str()); return 1; }
	std::printf("http://127.0.0.1:%d\n", s.port());
	for (const std::string & a : local_addresses()) std::printf("http://%s:%d\n", a.c_str(), s.port());
	std::fflush(stdout);

	const struct { const char * genre; const char * artist; } evening[] = {
		{ "Tango", "Carlos di Sarli - Roberto Rufino" }, { "Tango", "An\xC3\xAD" "bal Troilo - Francisco Fiorentino" },
		{ "Vals", "Rodolfo Biagi - Instrumental" }, { "Tango", "Osvaldo Pugliese - Roberto Chanel, Jorge Vidal" },
		{ "Tango", "Pedro Laurenz - Alberto Podest\xC3\xA1" }, { "Milonga", "Francisco Canaro - Ernesto Fam\xC3\xA1" },
		{ "Tango", "Francisco Lomuto - Jorge Omar" }, { "Vals", "Orquesta sin Foto - Un cantor desconocido" },
	};
	tanda_history tandas;
	long long now = 1;
	int track = 0;
	for (;;)
		for (const auto & t : evening)
		{
			tandas.track(genre_letter(t.genre), now);
			const performers p = read_performers({ { t.artist }, {}, {} });
			int i = find_picture(names, p.orchestra);
			if (i < 0) i = find_picture(names, "default");
			picture_ptr picture;
			if (i >= 0)
			{
				std::ifstream file(files[i], std::ios::binary);
				picture = picture_from(std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()));
			}
			std::string lyrics;
			if (++track % 3 == 0)
				for (int v = 1; v <= track + 1; v++)
				{
					lyrics += v > 1 ? "\n\n" : "";
					for (int l = 1; l <= 5; l++) lyrics += (l > 1 ? "\n" : "") + std::string("Verso ") + std::to_string(v) + ", l\xC3\xADnea " + std::to_string(l) + " de esta letra";
				}
			s.publish({ p.orchestra, p.cantor, tandas.letters(), "", lyrics, 0, double(seconds), true, top }, picture);
			std::this_thread::sleep_for(std::chrono::seconds(seconds));
			for (int k = 0; k < tanda_history::tanda_seconds; k++) tandas.second(++now);
			tandas.track(0, now);
			for (int k = 0; k < tanda_history::cortina_seconds; k++) tandas.second(++now);
		}
}
