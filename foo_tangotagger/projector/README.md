# Tango Projector

Shows the orchestra, its picture, the singer and the tandas so far (`TTVTTM`)
on a projector, another computer or an iPad, from what foobar2000 plays.

- The foobar2000 side is part of [Tango Tagger](../README.md), 1.5 and later
  on Windows. It works everything out and serves it to the screens.
- `win_tangoprojector`: the app for the projector, native and about 200 KB,
  Windows 7 and later. Nothing to install.
- `macos_tangoprojector`: the same for macOS 11 and later, in Swift, about 450 KB.
- `android_tangoprojector`: the same for a phone or a tablet with Android 7 and
  later, about 16 KB.
- `web/index.html`: the same for an iPad or any browser, served by the component.

## Use

Install Tango Tagger, turn on **View > Tango Projector > Enable projector** and
start `TangoProjector.exe`, or `TangoProjector.app` on a Mac. On the same computer they find each other. For another computer or an iPad, turn on **View > Tango
Projector > Allow other devices** in foobar2000; the app finds it by itself, and
**Connection info** shows the address to open on the iPad. Windows Firewall may
ask about foobar2000 then.

On an iPad, *Add to Home Screen* opens the page without Safari's bars. Set
Auto-Lock to *Never*, as a page without HTTPS cannot keep the screen on.

On Android, the app is always full screen and keeps the screen on while it is
shown. Held sideways, it puts the text right of the picture or the lyrics, or left
of them with **Text on top**. Touch and hold for the connection. If the wifi has no internet, a phone
with mobile data may not use it until you tell it to stay connected.

App for Windows and macOS: `F` or a double click for full screen, `Esc` for a window, right click for
the display, the connection and Quit. With a second display it starts full
screen there.

## What counts as what

| GENRE has | |
|---|---|
| vals, waltz | V |
| milonga, candombe, nueva danza | M |
| tango, without any of these | T |
| anything else | cortina: the last orchestra stays on |

A new tanda starts after a cortina, or when the letter changes without one. A
tanda counts once a track of it has played for 30 seconds, a cortina after 5, so
previews leave no trace. The history survives a restart and starts over after
6 hours without music, or with **Reset tanda history**.

The orchestra and singer are read from every form Tango Tagger writes ARTIST in,
with ALBUM ARTIST and CANTOR.

## Pictures

`images/<orchestra>.jpg`, `.png` or `.webp`, and `default.jpg` for the others.
Windows before 10 cannot show WebP. Accents, case, "y su
Orquesta Tipica" and a letter off do not matter, and the surname is enough. They
go into the component when it is built, or stay in a folder:

    -DTANGOPROJECTOR_PICTURES=EMBEDDED   compiled into the component, from
                                         TANGOPROJECTOR_PICTURES_DIR
    -DTANGOPROJECTOR_PICTURES=FOLDER     read from the first that exists: the folder
                                         in Preferences > Advanced > Tools > Tango
                                         Projector, tango-pictures in the profile
                                         folder, TangoTagger in Pictures

The default is embedded, but a folder in Tango Tagger's public domain build, as
nobody has checked who owns the pictures.

**Show cover art** in the same menu shows the track's front cover instead, and the
orchestra's picture when it has none.

**Text on top** in the same menu puts the names and the tandas above the picture or
the lyrics on every screen, to be seen over the dancers.

## Lyrics

**Show lyrics** shows the Spanish lyrics in place of the picture, in one or two
columns. Lyrics too long to read that way scroll with the track; they carry no
times, so that is only roughly where the singer is.

A whole room sees them, so this is stricter than Tango Tagger's Lyrics panel. The
picture stays when

- the tags say `Instrumental`;
- the file has no lyrics and the tags name no singer, as it may be instrumental;
- the file has no lyrics and no built-in song has exactly this title, or several
  have and COMPOSER / LYRICIST do not tell which.

From lyrics in the file, web addresses, the list of translations and verses in
other languages are left out.

## Building

    powershell -ExecutionPolicy Bypass -File scripts\build_release.ps1

puts the app in `dist\`. The component is built by
`..\scripts\build_release.ps1`.

The macOS app needs Xcode or its command line tools:

    make -C macos_tangoprojector

puts `TangoProjector.app`, for Intel and Apple silicon, in
`macos_tangoprojector/build/`, for this Mac. To give it to others,

    scripts/build_release_macos.sh

signs, notarizes and puts a zip in `dist/`; `--help` lists the variables it needs.
Without them the zip is not notarized, and on another Mac macOS blocks the first
start until it is allowed in System Settings > Privacy & Security.
macOS 15 and later also asks to allow the local network.

The Android app needs the Android SDK, its folder in `ANDROID_HOME`, and Java 17
or later:

    cd android_tangoprojector
    ./gradlew test assembleRelease

puts `TangoProjector-release.apk` in `build/outputs/apk/release/`. It is signed
with the debug key of the computer that built it: Android asks to allow the
installation, and an APK from another computer does not update it.

## Writing another screen

`demo_server <images folder> [seconds a track] [top]` plays a made-up milonga without
foobar2000. The protocol is plain HTTP on port 1945:

- `GET /events` stays open and sends Server-Sent Events: the whole state on
  connecting and on every change, and `event: ping` every 15 seconds.

      data: {"orchestra":"Carlos di Sarli","cantor":"Roberto Rufino","tandas":"TTV","picture":"/picture/5dbd02f3326d6c37","lyrics":"","position":12.400,"length":165.000,"playing":true,"text_on_top":false}

  The current tanda is the last letter. `cantor` is empty for an instrumental.
  `lyrics`, when not empty, is to be shown instead of the picture. `position` is
  the track's when sent, in seconds; count on from there while `playing`. A
  message that changes only these three is a pause or a seek, not a new scene.
  `text_on_top`: the text goes above the picture or the lyrics, not under.
  Ignore fields you do not know. Reconnect after 40 seconds of silence, and keep
  the last scene meanwhile.
- `GET /picture/<id>`: JPEG, PNG, GIF, BMP or WebP. An id never changes meaning.
- Discovery: send `TANGOPROJECTOR?1` to UDP port 1945, at 127.0.0.1 and as a
  broadcast from every network. The answer is `TANGOPROJECTOR!1 <port> <name>`.
