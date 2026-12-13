# Changes

[Español](CHANGELOG.md)

## 0.5 (13.12.2026)

Audio and video run in their own task, a new option swaps the AHI channels, and the windowed video follows the main window with MUI. Sums up everything done since 0.4 (0.4.1 to 0.4.11).

### What is new

- **Audio and video run in their own task** instead of the main one: the stalls of the main task (dragging screens, resizing the Moonlight window) no longer leave Paula, AHI or the video unfed. `SetEnv ML_AUDIOTASK 0` and `SetEnv ML_VIDEOTASK 0` put them back in the main task. The video task takes its priority from `stream.pri.video`.
- **New option `audio.ahiswap`** (off by default): swaps the left and right channels in AHI. It does not change the sound through Paula.
- **With the MUI interface, the windowed video follows the main window** if it moves to another screen, without stopping the decoding (ReAction does not move its main window by itself). With both interfaces, the windowed video and the preferences editor open on the screen the main window is on. Interface API 1.34.

### Minor changes

- Find gives the server entry that was called "Servidor" the name the server reports.
- Close application asks first, as it does when starting another application while one is running.
- During Find, Refresh, the cover art and Select, and during a session, the selectors of the quick preferences row and the Use and Save buttons are ghosted.
- The guides in the five languages have a "Known problems" section with Sunshine's known pairing bug.
- The catalogs do not change since 0.4.

## 0.4 (03.12.2026)

H.265 support, the log off by default and a more consistent bad-connection warning. Sums up everything done since 0.3.38 (the first public version).

### What is new

- **Full H.265.** The program now really asks for H.265 (before, `h265` was accepted but H.264 was requested). It needs `rpivid.codec` (emu68-driver-stack) and a server that offers HEVC. Tested on the Amiga in full screen and in a window, with the same perceived latency as H.264.
- **`video.codec=auto` really chooses.** It asks for H.265 if the server offers HEVC and the decoder supports it at that size; otherwise it uses H.264 without bothering you. `h264` always asks for H.264. If you ask for `h265` and it cannot be done, it uses H.264 and says so: in the console, in the log and for a few seconds over the video.
- **Careful when updating:** anyone with `rpivid.codec` and a Sunshine with HEVC will move to H.265 without touching anything. To go back to H.264, `video.codec=h264`.
- **Statistics with the active codec.** The box over the video (Ctrl+Alt+Shift+S) shows `H.264` or `H.265`, and the final summary says which codec the decoder was opened with.
- **Log off by default.** `MLStream.log` is no longer written unless asked. New preference `misc.log` with three levels: `off` (default), `events` (events and errors) and `all` (everything, with one status line per second). To investigate a failure, set `misc.log=all` before repeating it.
- **Bad-connection warning without a window.** In window mode the MUI/ReAction warning window no longer opens (it stole the focus): only the red line over the video appears, as in full screen, and it goes away when the connection returns.
- **"Find dependencies..." checks `rpivid.codec`.** It appears in the video group; if it is missing, the note says that without it there is no H.265 (it is optional).
- **Catalogs.** Four new texts (306 in total) in Spanish, English, German, French and Italian.

### Minor changes

- The hardware requirement now says "PI4/CM4" (Pi 4 or CM4) throughout the documentation.
- The README "Licence" section is expanded (GPLv3 and third-party components).
- Documentation up to date: README, guides (with a "What is new in 0.4" chapter) and readme files in the five languages, and technical documents.
- Plugin API unchanged (0.31): the 0.3.38 plugins stay compatible apart from H.265, but you need to install the new ones to use H.265.

## 0.3.38 (29.11.2026)

First published version.
