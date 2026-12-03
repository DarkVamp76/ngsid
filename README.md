# ngSid

*NextGenSid, a modern SID player for Linux.*

**A SID player for Linux with an OpenGL GUI, built to sound like a real SID.**

ngSid started as a Linux port of **VacSid** by **Oliver Blasnik ("R0M" / Vacuum)**, the legendary DOS SID player
that was ahead of its time. Today the C64 and the SID chip come from **libsidplayfp** (cycle-exact 6510, VIC-II and
CIA, **reSIDfp** for the sound, MOS 6581 and 8580), so tunes with raster tricks, CIA-timed samples and RSID code play as on
the real machine. What remains of VacSid is the idea, the credit, and a small synth that drives the displays
(voice cards, envelopes, digi channel). Oliver's work is the reason this project exists.

An independent project: it contains no code and no binaries from VacSid, and the original author is not affiliated with it.

## Features

- **Cycle-exact C64** through libsidplayfp: PSID and RSID, raster tricks, multispeed players, sample playback.
- **reSIDfp sound** with the SID model from the tune header (or `--6581` / `--8580`).
- **OpenGL GUI**: playlist, online HVSC browser, drag and drop, per-voice cards with note, frequency, scope and
  envelope, digi channel display (volume-register and oscillator samples), filter strip, spectrum and VU meters, fullscreen.
- **Song lengths** from the HVSC database (`DOCUMENTS/Songlengths.md5`, fetched once and cached, refreshed after 30 days):
  the time shows "elapsed / length", and at the end of a sub tune the next one plays (then the next file of the
  playlist, the HVSC folder or the favorites). Tunes not in the database get 3 minutes.
- Version display and an optional update check against GitHub releases.
- Unit tests for the display synth, PSID header parsing and the engine.

## Build

Requirements: a C99 and a C++ compiler, `make`, `curl` or `wget`, `tar`, SDL2 (development files) and `pkg-config`.
The first `make` downloads libresidfp 1.3.0 and libsidplayfp 3.1.2 (checksums verified) and builds both statically; this needs network access once.

    make                 # builds ./ngSid
    make check           # runs the self-tests (no SDL2 needed)
    sudo make install    # optional, installs to /usr/local/bin (PREFIX=... to change)

### Windows (cross build on Linux)

Requirements: MinGW-w64 with C and C++ (`sudo pacman -S mingw-w64-gcc`, Debian/Ubuntu: `g++-mingw-w64-x86-64`) and SDL2 for MinGW:
unpack `SDL2-devel-<version>-mingw.tar.gz` from the [SDL releases](https://github.com/libsdl-org/SDL/releases) into `build/win-deps/`.
libresidfp and libsidplayfp are built for Windows from the same verified tarballs (in `third_party/win`).

    make windows         # build/win/ngSid.exe + SDL2.dll
    make windows-zip     # dist/ngSid-<version>-windows-x64.zip
    wine build/win/ngSid.exe tune.sid

Windows 10 (1903) or newer. Favorites and settings go to `%APPDATA%\ngsid`, the HVSC cache and `Songlengths.md5` to `%LOCALAPPDATA%\ngsid`.
HVSC downloads use WinINet (no curl needed); an `ngsid://` link reaches a running ngSid over the named pipe `\\.\pipe\ngsid-<user>`.

Installer: the release workflow also builds `ngSid-windows-x64-setup.exe` with Inno Setup (`packaging/windows/ngsid.iss`) on a Windows runner. It installs per user without admin rights (or for all users), adds a Start menu entry, opens `.sid` files with ngSid (a task the user can untick) and registers `ngsid://` links for "Open in ngSid" on the web player.

## Use

    ./ngSid tune.sid          # or a folder, or drag and drop files onto the window
    ./ngSid                   # no argument: loads SID files from ~/Musik or ~/Music if present,
                              # otherwise opens the online HVSC browser
    ./ngSid -s 2 tune.sid     # start with song 2

Keys: `Space` pause, `Left/Right` song, `Up/Down` file, `1`-`3` mute voices, `4` mute digi, `+`/`-` volume,
`R` restart, `H` favorite on / off, `F` / `F11` fullscreen, `Esc` quit. Mouse: click a voice card to mute it,
click the playlist, drag the volume bar. Right click a tune of the online HVSC (Share, Info, Add Favorite):
the FAV tab keeps your favorites in `~/.config/ngsid/favorites.txt` (in the browser: local storage); nothing is uploaded. Started without a file or folder, ngSid opens the FAV tab and plays the favorite you listened to last (`lastfav.txt` next to the favorites; in the browser the tab is selected, nothing starts by itself).

The 6581 filter follows a measurement of a real 6581 (a C64 Ultimate recorded through its audio stream and compared with reSIDfp, tools in `tools/filter_lab/`): the cutoff of the reSIDfp default is far too high for that chip. This is one chip, so SETUP has a switch back to the reSIDfp default filter. The 8580 is untouched (it matched within a few percent).

A link may end in `#N` to pick the sub tune (`https://ngsid.org/player/#/MUSICIANS/H/Huelsbeck_Chris/Spherical.sid#2`, also `ngsid://MUSICIANS/.../Spherical.sid#2`). The web player puts the playing sub tune into the address bar, and Share on the tune that plays copies the link with its sub tune.

When a tune reaches its end (HVSC song length, else 3 minutes), the next one fades in over the last 3 seconds of the old one (equal-power crossfade). It applies to the sound of this computer and is on by default; the SETUP menu (Linux, macOS, click the C64 in the header) has a Crossfade switch. Tunes shorter than 12 seconds and the C64 Ultimate output play without it.

### C64 Ultimate as the sound output (Linux, macOS)

If you own a C64 Ultimate / Ultimate 64 on the same network, ngSid can play the tune on the real machine while it keeps showing the notes, effects and spectrum from its own (muted) engine.
Put the machine's address in `~/.config/ngsid/c64u.txt` (first line) or set `NGSID_C64U=<address>`, then press `U` or click the turning C64 in the header. Click the green badge (or press `U`) to go back.

- The tune is uploaded through the REST API (`/v1/runners:sidplay`); pause and the volume slider follow (`machine:pause`, `Vol Master`).
- Which chip plays: per SID of the tune a socket that holds the model the tune asks for, else an UltiSID (also for "any model"); a third SID takes the socket that fits best. The others are unmapped and muted in the machine's mixer. The Info page shows it ("PLAYS ON").
- The changes go to the running configuration only (never to the flash) and are put back when you switch it off or quit. A network password on the machine is not supported yet.
- Muting single voices (`1`-`3`) only affects the display: the real chip cannot be muted per voice.

Options:

| Option | Meaning |
|---|---|
| `-s N` | start song |
| `--pal`, `--ntsc` | override the clock |
| `--rate N` | sample rate |
| `--6581`, `--8580` | force the SID model (default: from the tune header, else 6581) |
| `--no-update-check` | do not ask GitHub for a newer release at startup |
| `--version` | print the version and quit |

The version is shown at the bottom of the playlist panel. At startup ngSid asks the GitHub API once (through `curl`, in the background) whether a newer release exists and then shows a clickable hint; nothing else is sent or stored. Switch it off with `--no-update-check`.

SID files are not included. The best source is the High Voltage SID Collection (<https://hvsc.de>).

## Status and limits

Multi-SID tunes (2SID and 3SID) are played completely; the GUI shows one row of voice cards per chip. The filter strip and the digi channel show SID 1 only.
Not implemented yet: SID model/filter settings beyond `--6581` / `--8580`. Please report tunes that sound different from a real SID.

## Credits

- **Oliver Blasnik ("R0M" / Vacuum)**: VacSid, the player this project is based on.
- DejaVu Sans (Bitstream Vera licence) is baked into `gui/font_data.h` for the GUI.
- **libsidplayfp** and **libresidfp** (GPL-2.0-or-later, <https://github.com/libsidplayfp/libsidplayfp>, <https://github.com/libsidplayfp/libresidfp>): cycle-exact C64 and the reSIDfp SID emulation (Dag Lem, Antti Lankila, Leandro Nini, Simon White and contributors).
- The High Voltage SID Collection crew, for keeping the music alive.

## License

GPL-3.0-or-later. Everyone may use, study, change and share it. See [`LICENSE`](LICENSE).
