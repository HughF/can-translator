# The GUI: plan

`cantr-gui` is the desktop program for configuring the module. It is C99 with SDL2 and
Nuklear, runs on Linux, Windows and macOS, and is built and packaged the same way as
rapidgen, pipegen, magview and svpview. rapidgen (`../rapidgen`) is the template: copy its
structure, theme, widgets, packaging scripts and CI, and change only what this program
needs.

The command-line tool `cantr` stays. The GUI uses the same compiler, the same link code
and the same interpreter, so the two cannot disagree.

## What it does

A bar across the top, always visible: serial port list (refreshed while disconnected),
Connect / Disconnect, a state lamp, the firmware version, whether a configuration is
running, the bit rate and error state of each bus, and the supply voltage.

Five pages:

1. **Rules.** A text editor for the `.ctr` file with New, Open, Save, Save As and Reload.
   The text is compiled about 300 ms after the last keystroke. Below the editor: either
   the first error with its line number (and a button that moves the cursor to that
   line), or the number of rules and variables and how much of the 16 KB limit is used.
   A side panel inserts snippets at the cursor: bridge everything, drop an ID, change a
   byte, move a message to another ID, rescale a signal, counter and checksum, send a
   message on a timer, drive an output from a signal. Buttons: Upload to module,
   Download from module (into the editor, after asking if there are unsaved changes),
   Compare with module. If the file changes on disk and the editor has no unsaved
   changes, it is reloaded, so an external editor can be used instead.
2. **Monitor.** Start / Stop, with a switch for showing sent frames as well as received
   ones. A table with one row per bus and ID: count, period, length, last data with
   recently changed bytes highlighted, and the name of any rule in the editor that
   matches that ID. A trace of the most recent frames with Pause and Clear. Filter by
   bus and by ID. Save the trace as a log in `candump -L` form. A row's "Add rule"
   button appends a rule skeleton for that bus and ID to the editor. A box for sending
   one frame.
3. **Simulate.** Runs a log file (the form Monitor saves, the form `cantr sim` reads)
   through the rules in the editor, on the PC, with no module connected. Shows each
   input frame beside what the rules sent, with the frames that were changed or dropped
   marked, and the totals. IN1, IN2 and supply voltage can be set for the run.
4. **Device.** Counters per bus (received, sent, receive lost, send lost, bus-off count,
   errors, error state; frames flushed after 50 ms count as send lost), the totals
   forwarded / rewritten / dropped / generated, the live
   value of every variable by name (names come from the rules in the editor when they
   match what is in the module), IN1 / IN2 / supply readings, output states, and Erase
   configuration and Reboot, each behind a confirmation.
5. **Help.** The language reference, from `docs/LANGUAGE.md`, built into the program.

Not in this version: firmware update, DBC import, graphs of signals, a form-based rule
builder beyond the snippets. **(Claude)** decided the scope; the text language stays the
one way a configuration is expressed.

## Rules for the code

- C99, warnings on (`-Wall -Wextra -Wshadow -Wpointer-arith -Wstrict-prototypes`), no
  warnings in our own code. SDL2 is the only dependency; Nuklear is vendored.
- **The UI thread never blocks.** One worker thread owns the serial port. The UI posts
  requests to it and reads results and a status snapshot under a mutex. Opening a port,
  uploading, a module that stops answering, a cable pulled out: none of these may
  freeze a frame.
- No native file dialogs and no external helper programs: use rapidgen's own file
  browser.
- Everything that is not drawing lives in files with no SDL video and no Nuklear in
  them, and has unit tests (ASan + UBSan) run by `make test`.
- The window shows where its data really comes from. Never "no port" while frames are
  arriving, never stale values shown as live: grey them and say how old they are.
- Nuklear vertex budget: size buffers from the real number of primitives a page can
  draw, and cap the rows drawn (clip to the visible rows) instead of drawing thousands.
- Same look as the other four programs: rapidgen's theme, checkboxes, radio buttons,
  combo arrows, fonts, logical size handling.
- Source files are prefixed `cg_`. Licence header as in rapidgen (GPL-3.0-or-later);
  the owner has not yet chosen the licence for the rest of this repository.

## Layout of the code

```
gui/
  Makefile            targets as in rapidgen: all, test, debug, run, windows,
                      windows-dist, appimage, release, clean
  core.mk             the list of non-UI sources (owned by the back end)
  src/
    cg_link.[ch]      worker thread, request queue, snapshot, events        back end
    cg_ports.[ch]     list serial ports on Linux, macOS, Windows             back end
    cg_doc.[ch]       the rule text: load, save, compile, errors, snippets   back end
    cg_mon.[ch]       ID table and trace from monitor records, log save/load back end
    cg_sim.[ch]       run a log through the rules                            back end
    plat.h, plat_posix.c, plat_win32.c, nk.h, cg_theme, cg_config,
    cg_main.c         window, loop, top bar, page tabs                       shell
    cg_ui_*.c         the pages                                              pages
    cg_version.h
  tests/              unit tests, and a link test against cantr-simdev
  third_party/        nuklear.h, nuklear_sdl_renderer.h
  tools/              win/, mac/, linux/, icon/   (from rapidgen)
.github/workflows/build.yml
```

Shared with the command-line tool, not copied: `core/` and `host/ctr_compile.c`. Code
now private to `host/link.c` and `host/sim.c` that the GUI needs (packet framing,
transactions, upload, download, the simulation run) is moved into functions both
programs call. `make test` at the top of the repository must still pass afterwards.

## Testing

- Unit tests for the back end under ASan + UBSan.
- A link test that starts `host/cantr-simdev` (the fake module on a pseudo-terminal,
  running the firmware's own core) and drives `cg_link` against it: connect, upload,
  download and compare, monitor, variables, send, erase, and the port vanishing in the
  middle of an upload. Linux and macOS only; simdev needs a pseudo-terminal.
- `cantr-gui --shot FILE [--page NAME] [--port PATH] [--open FILE.ctr]` draws the named
  page for a second and writes a picture, then exits. CI keeps these as artifacts and
  they are how each page is checked by eye.
- Before it is called done: the real program driven by hand-style input (xdotool)
  against simdev, with screenshots looked at.

## CI

`.github/workflows/build.yml`, the same four jobs as the other programs: Linux build and
test; Windows build in an Arch container with mingw-w64 (UCRT), zip as the artifact,
import-table check; Windows smoke run on a real Windows runner; macOS universal `.app`
in a `.dmg` with both slices started. The Linux job also builds `host/` and runs the
top-level `make test`. Nothing publishes a release.

The repository has no remote yet, so the workflow cannot run until the owner creates
one. Until then the Linux and Windows steps are run by hand on this machine; the macOS
steps are untested.

## Work split

1. **Back end** and **shell + packaging + CI**, at the same time (they own different
   files; `gui/core.mk` is the only join).
2. **Pages**, on top of both.
3. Review: build, tests, the program driven against simdev, screenshots read.
