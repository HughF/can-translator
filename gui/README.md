# cantr-gui

`cantr-gui` is the desktop program for configuring the CAN translator module. It is
written in C99 with SDL2 and Nuklear, for Linux, Windows and macOS; the plan for what it
does is in `docs/GUI.md` in the repository.

## Screenshots

Taken on Linux under Xvfb, connected to the fake module `cantr-simdev`.

![Rules page](docs/screens/rules.png)
![Monitor page](docs/screens/monitor.png)
![Simulate page](docs/screens/simulate.png)
![Device page](docs/screens/device.png)
![Help page](docs/screens/help.png)

## Building

SDL2 is the only dependency. Nuklear is in `third_party/`. Run these in `gui/`, or add
`-C gui` from the top of the repository.

Linux and macOS:

```sh
sudo apt install libsdl2-dev     # Debian, Ubuntu
sudo pacman -S sdl2              # Arch
brew install sdl2                # macOS
make                             # ./cantr-gui
make test                        # unit tests under ASan + UBSan
make appimage                    # portable Linux build in dist/ (needs bubblewrap)
```

Windows, cross-built on Linux with mingw-w64:

```sh
tools/win/get-sdl2.sh            # downloads the SDL2 mingw SDK, once
make windows-dist                # exe, SDL2.dll and examples, zipped, in dist/
```

The Windows build links the UCRT, so it needs Windows 10 or 11.

A universal macOS `.dmg` is made by `tools/mac/build-sdl2.sh`,
`tools/mac/build-universal.sh` and `tools/mac/make-app.sh`, in that order. Each script's
header says what arguments it takes.

## Running

```sh
./cantr-gui [--page NAME] [--port PATH] [--open FILE.ctr]
./cantr-gui --shot FILE.bmp [the options above]
```

`--shot` draws the window for a second (`--shot-delay MS` changes that), saves it as a
BMP and exits. It uses default settings and does not save any. Without a desktop, run it under
`xvfb-run -a -s '-screen 0 1600x1000x24'`; the default Xvfb screen is too small for the
window.

`CANTR_GUI_SCALE=2` overrides the screen scale. Settings are kept in
`~/.config/cantr-gui/` (`%APPDATA%\cantr-gui\` on Windows).

### Without a module

`cantr-simdev` is a fake module on a pseudo-terminal, running the same core as the
firmware. It works on Linux and macOS.

```sh
make                                          # at the top of the repository
host/cantr-simdev --link /tmp/cantr-port      # --store FILE keeps the configuration
gui/cantr-gui --port /tmp/cantr-port          # in a second terminal
```

Type frames such as `can0 123#1122` into the simdev terminal to put them on a bus. What
the module sends is printed there. `tests/link.sh` at the top of the repository shows it
being driven from a script.

## What CI builds

`.github/workflows/build.yml` runs on pushes and pull requests:

- Linux: builds `host/` and runs the top-level `make test`, builds and tests the GUI,
  and keeps a `--shot` picture of each page.
- Windows: `make windows-dist` in an Arch container, with a check of which DLLs the
  `.exe` needs. A second job starts it on a Windows runner.
- macOS: a universal `.dmg` for macOS 11 and later, with both slices started from it.

Nothing publishes a release. The app is ad-hoc signed, not notarised, so on a Mac the
first launch is right-click, then Open.

## State

- The top bar and the Rules, Monitor, Simulate, Device and Help pages are written.
- Linux: built, `make test` passes, and the program has been driven with `xdotool` under
  Xvfb against `cantr-simdev`, including a run built with ASan and UBSan. It has not been
  used with a real module or a real CAN bus.
- Windows: cross-built on Linux and started under wine with `--shot`. It has not been run
  on Windows, and serial ports have not been tried.
- macOS: the build scripts have not been run.
- CI: the repository has no remote, so the workflow has never run.
- The Help page is `docs/LANGUAGE.md`, built into the program. It handles headings,
  paragraphs, lists, code blocks and tables only.
- In the rule editor, pasting text with non-ASCII characters leaves the cursor too far
  along (a Nuklear limit).
- Licence: GPL-3.0-or-later, as the rest of the repository.
