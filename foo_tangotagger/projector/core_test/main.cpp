// The core, checked without foobar2000.

#include <cstdio>

#include "lyrics.h"
#include "state.h"
#include "tandas.h"
#include "track.h"

using namespace tangoprojector;

static int failures = 0;

static void check(const char * what, const std::string & got, const std::string & expected)
{
	if (got == expected) return;
	failures++;
	std::printf("FAILED %s: got \"%s\", expected \"%s\"\n", what, got.c_str(), expected.c_str());
}

// Plays a track for some seconds, on a clock of its own.
static long long now = 1000000;
static void play(tanda_history & h, char letter, int seconds)
{
	h.track(letter, now);
	for (int i = 0; i < seconds; i++) h.second(++now);
}

static void test_tandas()
{
	tanda_history h;
	for (const char t : std::string("TTVTTM"))
	{
		for (int i = 0; i < 3; i++) play(h, t, 160);
		play(h, 0, 40);
	}
	check("a milonga", h.letters(), "TTVTTM");
	play(h, 0, 40);
	check("two cortinas in a row", h.letters(), "TTVTTM");
	play(h, 'T', 1);
	check("the seventh tanda, at once", h.letters(), "TVTTMT");

	h.clear();
	play(h, 'T', 160);
	play(h, 'V', 10);
	check("a preview is shown", h.letters(), "TV");
	play(h, 'T', 160);
	check("and leaves no trace", h.letters(), "T");
	play(h, 0, 2);
	play(h, 'T', 160);
	check("a cortina clicked through", h.letters(), "T");
	play(h, 0, 30);
	play(h, 'M', 5);
	play(h, 'T', 160);
	check("a preview after a cortina", h.letters(), "TT");
	play(h, 'V', 160);
	check("no cortina between dances", h.letters(), "TTV");

	tanda_history loaded;
	loaded.load(h.save());
	check("saved and loaded", loaded.letters(), "TTV");
	play(loaded, 'V', 60);
	check("the tanda goes on after a restart", loaded.letters(), "TTV");
	play(loaded, 0, 60);
	loaded.load(loaded.save());
	play(loaded, 'V', 60);
	check("a cortina before the restart", loaded.letters(), "TTVV");
	now += 7 * 60 * 60;
	loaded.expire(now);
	check("the next evening", loaded.letters(), "");
	loaded.load("");
	loaded.load("rubbish");
	loaded.load("5 ");
	check("nothing saved", loaded.letters(), "");
}

static void test_genres()
{
	const struct { const char * genre; const char * letter; } cases[] = {
		{ "Tango", "T" }, { "tango canci\xC3\xB3n", "T" }, { "Vals", "V" }, { "VALS CRIOLLO", "V" }, { "Waltz", "V" },
		{ "Milonga", "M" }, { "Milonga candombe", "M" }, { "Candombe", "M" }, { "Nueva Danza", "M" },
		{ "nueva-danza", "M" }, { "milonga tangueada", "M" },
		{ "tango milonga", "M" }, { "Tango Vals", "V" }, { "Tango Waltz", "V" },
		{ "Cortina", "" }, { "Rock", "" }, { "", "" },
	};
	for (const auto & c : cases)
	{
		const char l = genre_letter(c.genre);
		check(c.genre, l ? std::string(1, l) : std::string(), c.letter);
	}
}

static void test_performers()
{
	const struct { track_tags tags; const char * orchestra; const char * cantor; } cases[] = {
		{ { { "Carlos di Sarli - Roberto Rufino" }, {}, {} }, "Carlos di Sarli", "Roberto Rufino" },
		{ { { "Carlos di Sarli - Instrumental" }, { "Carlos di Sarli" }, {} }, "Carlos di Sarli", "" },
		{ { { "Carlos di Sarli / Roberto Rufino" }, {}, {} }, "Carlos di Sarli", "Roberto Rufino" },
		{ { { "Carlos di Sarli" }, {}, {} }, "Carlos di Sarli", "" },
		{ { { "Roberto Rufino" }, { "Carlos di Sarli" }, {} }, "Carlos di Sarli", "Roberto Rufino" },
		{ { { "Instrumental" }, { "Carlos di Sarli" }, {} }, "Carlos di Sarli", "" },
		{ { { "Carlos di Sarli" }, {}, { "Roberto Rufino" } }, "Carlos di Sarli", "Roberto Rufino" },
		{ { { "Carlos di Sarli", "Roberto Rufino", "Alberto Podest\xC3\xA1" }, {}, {} }, "Carlos di Sarli", "Roberto Rufino, Alberto Podest\xC3\xA1" },
		{ { { "Di Sarli - Rufino - 1940" }, { "Various Artists" }, {} }, "Di Sarli", "Rufino" },
		{ { { "Di Sarli - Rufino" }, { "TangoTunes" }, {} }, "Di Sarli", "Rufino" },
		{ { { "Carlos Di Sarli y su Orquesta T\xC3\xADpica" }, { "Carlos di Sarli" }, {} }, "Carlos di Sarli", "" },
		{ { {}, {}, {} }, "", "" },
	};
	for (const auto & c : cases)
	{
		const performers p = read_performers(c.tags);
		const char * name = c.tags.artist.empty() ? "no artist" : c.tags.artist[0].c_str();
		check(name, p.orchestra, c.orchestra);
		check(name, p.cantor, c.cantor);
	}
}

static void test_pictures()
{
	const std::vector<std::string> pictures = { "Anibal Troilo", "Carlos di Sarli", "Emilio Pellajero", "Francisco Canaro",
		"Francisco Lomuto", "Juan D'Arienzo", "Julio de Caro", "Rodolfo Biagi" };
	const struct { const char * orchestra; const char * picture; } cases[] = {
		{ "An\xC3\xAD" "bal Troilo", "Anibal Troilo" }, { "CARLOS DI SARLI", "Carlos di Sarli" }, { "Di Sarli", "Carlos di Sarli" },
		{ "Orquesta T\xC3\xADpica Di Sarli", "Carlos di Sarli" }, { "Sexteto Carlos di Sarli", "Carlos di Sarli" },
		{ "Juan D\xE2\x80\x99" "Arienzo y su Orquesta", "Juan D'Arienzo" }, { "J. D'Arienzo", "Juan D'Arienzo" },
		{ "Emilio Pellejero", "Emilio Pellajero" },
		{ "Francisco de Caro", "" }, { "Daniel Lomuto", "" }, { "Francisco", "" }, { "Edgardo Donato", "" }, { "", "" },
	};
	for (const auto & c : cases)
	{
		const int i = find_picture(pictures, c.orchestra);
		check(c.orchestra, i < 0 ? std::string() : pictures[i], c.picture);
	}
}

static void test_state()
{
	const state s{ "Juan \"D'Arienzo\" \\ \n", "Alberto Podest\xC3\xA1", "TTV", "/picture/1", "uno\ndos\n\ntres", 12.5, 165.25, true, true };
	state r;
	check("round trip", from_json(to_json(s), r) && r.same_scene(s) && r.position == 12.5 && r.length == 165.25 && r.playing && r.text_on_top ? "same" : "different", "same");
	check("unknown fields", from_json("{ \"x\": 1.5, \"orchestra\" : \"\\u00c1\\ud83c\\udfb5\", \"y\": null }", r) ? r.orchestra : "rejected",
	      "\xC3\x81\xF0\x9F\x8E\xB5");
	for (const char * bad : { "", "{", "[]", "{\"a\"}", "{\"a\":\"\\u12\"}", "{\"a\":\"b\"" })
		check(bad, from_json(bad, r) ? "accepted" : "rejected", "rejected");
}

static void test_lyrics()
{
	const std::string verse = "Corrientes tres cuatro ocho,\nsegundo piso, ascensor.\nNo hay porteros ni vecinos.\nAdentro, cocktail y amor.";
	const std::string chorus = "Y todo a media luz,\nque es un brujo el amor";
	check("as it is", spanish_lyrics(verse + "\n\n" + chorus), verse + "\n\n" + chorus);
	check("CRLF and blank lines", spanish_lyrics("\r\n" + verse + "\r\n\r\n \r\n\r\n" + chorus + "\r\n"), verse + "\n\n" + chorus);
	check("links to translations", spanish_lyrics(verse + "\n\nTranslations:\nEnglish, Paul: https://a.b/c\nRussian: http://d.e"), verse);
	check("an address", spanish_lyrics(verse + "\nhttps://www.todotango.com/musica/tema/597/"), verse);
	check("verses in English", spanish_lyrics(verse + "\n\nAnd all in the half light,\nfor love is a sorcerer\n\n" + chorus), verse + "\n\n" + chorus);
	check("German", spanish_lyrics("Und alles im Halbdunkel,\ndenn die Liebe ist ein Zauberer"), "");
	check("Italian", spanish_lyrics("E tutto nella penombra,\nperche il mio amore non dorme"), "");
	check("Russian", spanish_lyrics("\xD0\x98 \xD0\xB2\xD1\x81\xD1\x91"), "");
	check("synchronised", spanish_lyrics("[00:12.30]Y todo a media luz,\n[00:15.10][01:15.10] que es un brujo el amor"), chorus);
	check("a cry", spanish_lyrics("\xC2\xA1" "Chau, Pampa m\xC3\xAD" "a!"), "\xC2\xA1" "Chau, Pampa m\xC3\xAD" "a!");
	check("nothing", spanish_lyrics(" \n "), "");
	check("break between verses", std::to_string(column_break({ "1", "2", "3", "4", "", "6", "7" })), "4");
	check("break in a verse", std::to_string(column_break({ "1", "2", "3", "4", "5", "6" })), "3");
	check("one line", std::to_string(column_break({ "1" })), "1");
}

int main()
{
	test_lyrics();
	test_tandas();
	test_genres();
	test_performers();
	test_pictures();
	test_state();
	std::printf(failures ? "%d failed\n" : "all passed\n", failures);
	return failures != 0;
}
