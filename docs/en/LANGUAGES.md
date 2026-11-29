# Languages (locale.library, 0.1.243)

*[Versión en español](../IDIOMAS.md)*

NOT built with vbcc and not tested on the Amiga.

## How it works
- The texts are in `catalogs/Moonlight.cd`: it is the **built-in Spanish**. `tools/mkstrings.py` turns it into `src/stream/mlstrings.h` (the `MSG_xxx` numbers and the string table). `make -f Makefile.mk strings` generates it again and also checks the translations (`.ct`): that the formats (`%d`, `%lu`, `%s`) are the same and in the same order as in the Spanish.
- `src/stream/mlloc.c` opens `locale.library` (V38) and the `Moonlight.catalog` catalog with `OpenCatalogA` (`OC_BuiltInLanguage` = "español", `OC_BuiltInCodeSet` = 0). It looks in `PROGDIR:Catalogs/<language>/` and in `LOCALE:Catalogs/<language>/` (locale.doc). With `pr_WindowPtr` = -1 during the call so that DOS does not ask for volumes. If the library or the catalog is missing, `GetCatalogStr` returns the Spanish string.
- The task that uses the texts opens and closes the catalog (`ML_StreamRun`: `MLLoc_Open` at the start, `MLLoc_Close` at the end).

## Translating
1. Copy `catalogs/english.ct` under the name of the language and translate every entry (the line after the name). Do not change names or numbers.
2. Test with `python3 tools/mkstrings.py catalogs/Moonlight.cd src/stream/mlstrings.h catalogs/<language>.ct` (it changes nothing if everything is right).
3. Compile the `.catalog` on the Amiga with CatComp (`tools/MakeCatalogs` does it for the four languages that come with the program) and leave it in `Catalogs/<language>/Moonlight.catalog`.

## Phases
- **1 (0.1.243):** the "connecting" box (`session.c`, `vc_status.c`).
- **2a (0.1.244):** the program's main window (`src/gui_main.c`): quick preferences area (names and labels of the selectors), status line, the question about closing the application and the console warnings the user must read (no interface plugin, different API, could not open). The diagnostic messages (free memory, interface change on the console...) stay in Spanish, in the log or with `VERBOSE`. The ids of this phase go from 100 to 175. Limits of the labels: 32 bytes (`MLG_QUICK_LABEL`) and 12 for the selector names (`MLG_QUICK_NAME`); what does not fit is cut.

- **2b (0.1.245):** actions (`src/stream/actions.c`: pair, list, cover art, close, check servers): 48 strings, ids 200 to 247. They are the lines `gui_main.c` copies to the status line (`LastSay`). The diagnostic data stay in Spanish (server version, size and type of the PNG, times, steps, AmiSSL error). The window's "no network" warning (id 144) no longer names Roadshow: "Could not open bsdsocket.library (is a TCP/IP stack running?)".

- **Text review (0.1.246):** "Preferences saved / in use" without the ENV: detail; the "plugin not found" warning carries the name of the plugin that was asked for (or the mui/reaction list if none was asked for); the /unpair warning says the server version; when the session ends the status line carries the code and, if the last line is a verdict, only its word: "Session ended (code 0): PASS" (0.1.247).

- **2c (0.1.248):** the 4 reasons why preferences are rejected (width multiple of 32, even height, bit rate, output rate), ids 260 to 263. `prefs.c` still has no AmigaOS (the PC tests use it) and gives the reason in Spanish; `GUIP_ReasonText()` (`gui_prefs.c`) replaces it with the catalog's according to the preference at fault. `prefs_table.c` and the rest of `gui_prefs.c` have no user text: the published names of the preferences (`video.width`...) are not translated. The label of each preference in the editor belongs to phase 3.

- **3 (0.1.251):** interface plugins `mui.mlplug` and `reaction.mlplug`: 55 shared texts, ids 300 to 360 (buttons, Project menu, frame titles, server states, tabs, Server window, preferences editor tabs, "Automatic (the one with highest priority)", "None", "(not found)", Use/Save/Cancel). The underscores mark the shortcut letter (in the English catalog they have been chosen so that they do not repeat within a window). **The "About" window, its title and its button are NOT in the catalog** (the menu item name is, since 0.3.35), by the user's decision, nor are the names of the preferences (`video.width`...) or the title of the editor window. Each plugin links its copy of `mlloc.c` (`plugloc.o`), opens the catalog in `GUI_OpenTagList` and closes it in `GUI_Close`. In ReAction the menu table is static and can no longer carry the text: `ra_menu_init()` puts it in before creating the window.

- **4 (decided, 0.1.251):** the statistics overlay and the diagnostic texts of the video plugins stay as they are (the overlay, until it is moved to Topaz).
- **5 (0.1.252):** console messages for the user: `main.c` (ids 700 to 711) and `session.c` (ids 400 to 439): errors and warnings (no audio/video/input/pad plugin, no identity, no certificate, CPU calibration...) and the informative ones (exit requested, disconnected from the window, application cancelled on the server). The interface plugin warnings of `main.c` use the same texts as the window (ids 170 to 176). `main()` and `ML_StreamRun()` keep the catalog open for as long as the program or the session lasts. **They stay in Spanish, as diagnostics:** the statistics blocks at the end (`audio:`, `entrada:`, `Cola:`, `Pacing:`, `Temporizador:`...), the `/launch` times, the texts of the internal stages of LiStartConnection (the `PASA` / `FALLA` verdicts were translated in 0.1.253, see below).

- **Verdict (0.1.253):** `session.c` keeps the result in `Verdict` (`ML_StreamVerdict()`: `ML_VERDICT_NONE/PASS/FAIL`); it is no longer recognised by the text. The four console lines (ids 442 to 445) and the two short words of the status line (440 PASS, 441 FAIL) come from the catalog; `window_stream()` (main.c) puts the word in `summary` and the window shows it: "Session ended (code 0): PASS".

- **0.3.35:** the "About..." menu item (id 720) and the title of the video window in windowed mode (id 721; `videocodecwin.mlplug` links its copy of `mlloc.c`). A default server saved as "Servidor" is shown in the current language.

## Pending
- The review of the 3 groups with the user is done; what remains is adjusting specific texts in the `.cd`.
- The name of the built-in language ("español") and the `## language` line of the `.cd`/`.ct` still have to be checked with FlexCat.
