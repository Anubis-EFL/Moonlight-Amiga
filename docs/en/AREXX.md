# ARexx port (0.1.257, not built or tested)

*[Versión en español](../AREXX.md)*

The port belongs to the program (`src/rexx.c`, `src/rexx.h`), not to the interface plugin: it is the same with MUI and with ReAction, and if `module.gui` changes the interface on the fly the port stays open, with the same name.

## Name

`MOONLIGHT.1`; if it already exists, `MOONLIGHT.2`, and so on up to `MOONLIGHT.99`. `MLRexx_Open()` does this with `FindPort()` and `AddPort()` under `Forbid()`, by hand and not with `CreateRexxHostPort()` (rexxsyslib V45, AmigaOS 3.2): the name that comes out is the same one that function would give, and it does not depend on the system version. With `PORT=NAME` (argument or tooltype) the name is that one, in capitals and without a number; if it is already in use, the port is not opened and the program carries on without it. The program does not check whether another instance's port answers: two instances of Moonlight do not stream at the same time, and a hung one only leaves its number taken.

`rexxsyslib.library` belongs to the system; RexxMast does not need to be running to open the port. Without the library the program carries on without a port.

## Who serves the port

- **Main window open.** `MLG_MainRunTagList()` used not to return until the user pressed something. Since API 1.25 the program passes `MLGA_ExtraSigMask` (the port's signal) and the plugins wait for it together with those of their window (`mui_main.c`, `ra_main.c`); when it fires, the call returns with `MLGX_Signal` without touching anything that was chosen. `gui_main.c` serves the port and calls again. A plugin older than API 1.25 ignores the tag: the program does not open the port with it (and closes it if the interface changes to one like that).
- **During the session.** `session_poll()` adds the port's signal to the mask it already returned and serves the commands every time it wakes up.
- **Not served** while the program is pairing, searching for servers, opening the connection or has the preferences editor open: these are jobs that do not give control back to the loop. A script that sends a command then waits.

## Commands

| Command | Result (RESULT) |
|---|---|
| `VERSION` | the version number |
| `STATE` | `IDLE` or `STREAMING` |
| `STATE MODE` / `SERVER` / `APP` | `WINDOW` or `FULLSCREEN`; the name of the chosen server or app |
| `LIST SERVERS` / `LIST APPS` | how many there are |
| `LIST SERVERS n` / `LIST APPS n` | the name number n (from 1); out of range, RC 5 |
| `STATS` | frames per second being shown (RC 5 without a session) |
| `STATS WIDTH\|HEIGHT\|FPS\|RECV\|DECODED\|SHOWN\|KBPS\|LOSS\|HOST\|RTT\|CPU` | that figure (RC 5 without a session) |
| `START [SERVER n] [APP n] [WIDTH n] [HEIGHT n] [FPS n] [DEPTH n] [WINDOW\|FULLSCREEN]` | nothing; it answers when it accepts |
| `STOP` | nothing |
| `QUIT` | nothing |

- `SERVER` and `APP` accept the name (case-insensitive) or the number in the list, from 1. `APP` is looked up in the list loaded from the server chosen at that moment.
- `START` does not wait for the session to end: it answers RC 0 when it accepts it and the loop does the same as the Connect button (`MLGX_Connect`). Its options are written into the in-memory preferences (`video.width`, `video.height`, `video.fps`, `video.depth`, `video.windowed`) and hold until they are changed, like the quick preferences area; they are not saved in ENV: or ENVARC:.
- `STOP` and `QUIT` during the session cut it (`QUIT` also ends the program). `QUIT` with the window open exits.
- Each command gives **a single figure** in RESULT, the same with any `rexxsyslib.library` (36 of AmigaOS 3.1 or 45 of 3.2). There is no `STEM` or `VAR` (0.1.296): setting them needs V45 functions and there is no other documented way that is valid in 36. For several figures, a script asks for one per command: `address 'MOONLIGHT.1' 'STATS RTT'; rtt = result`.
- `STATS` (0.1.278): `ML_StreamSnapshot()` in `session.c` gives the averages since the previous call (the first one, since the screen was opened; with less than 200 ms it repeats the last one): `WIDTH HEIGHT FPS` (requested), `RECV DECODED SHOWN` (fps), `KBPS`, `LOSS` (%), `HOST` (server ms), `RTT` (ms), `CPU` (free, %); a figure with no data comes out as -1. It is only computed when someone asks for it, so it costs nothing the rest of the time; RTT and free CPU come from the heartbeat of every second. Without a session, RC 5.
- Codes: 0 fine; 5 cannot be done now (STOP without a session, START with one running, a name that does not exist); 10 a command that is not understood; 20 out of memory.

## Pending

- Statistics with the main window (now `STATS` only works with a session) and the state of each server.
- Serve the port also in `STREAM` from the command line (no window).
- Make `START` wait (RC at the end of the session) with an argument like `WAIT`.
- Make the preferences editor serve the port.

## Where each thing comes from (0.1.288)

Only what is in the documentation available (NDK 3.2, the ARexx book and vbcc.pdf) is used. What is Moonlight's own (the names of the commands, `ALL`, the texts) is design, not system API.

| What `rexx.c` does | Where it is documented |
|---|---|
| Port: look for the name and add the port under `Forbid()`/`Permit()`, without overwriting an existing one | *Amiga Programmer's Guide to ARexx*, ch. 7, "Registering a unique ARexx port" (listing 6); NDK 3.2 `exec.doc`: `CreateMsgPort`, `AddPort`, `FindPort`, `RemPort` |
| Name `BASE.n` (MOONLIGHT.1, .2...) | `rexxsyslib.doc`, `CreateRexxHostPort` (V45: base name, dot and number); the book, ch. 7 (name in capitals, one port per copy). It is done by hand so that it works in 3.1 |
| Opening `rexxsyslib.library` | `rexx/rxslib.h` (`RXSNAME`) |
| Reading the command: `rm_Action & RXCODEMASK == RXCOMM`, command in `rm_Args[0]`, upper or lower case | the book, ch. 7, "Receiving ARexx Messages" and summary |
| `IsRexxMsg()` to know whether the message comes from ARexx | `rexxsyslib.doc` (`IsRexxMsg`) |
| RC 0, 5 (`RC_WARN`), 10 (`RC_ERROR`), 20 (`RC_FATAL`) in `rm_Result1` | NDK 3.2 `rexx/errors.h`; the book, ch. 7, "Sending Results" |
| RESULT: `CreateArgstring()` in `rm_Result2` only with `RXFF_RESULT` and RC 0; otherwise `rm_Result2` = 0 | the book, ch. 7, "Sending Results" (the two conditions); `rexxsyslib.doc` (`CreateArgstring`) |
| Answering with `ReplyMsg()` | the book, ch. 7, summary |
| One figure per command, no variables (the same in rexxsyslib 36 and 45) | the book, ch. 7, "Sending Results"; `SetRexxVarFromMsg()` is V45 only (`rexxsyslib.doc`) and the book's RVI (ch. 8) hung the machine in 0.1.286, which is why it is not used |
| MUI's own port switched off | `MUI_Application.doc`: `MUIA_Application_UseRexx` (V10), `MUIA_Application_Base` |
