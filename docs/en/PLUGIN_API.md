# Plugin API

Document version: 0.1.5 (16.11.2026) — **Plugin API 1.0**, proposal pending freeze (section 10). *[Versión en español](../API_PLUGINS.md)*

This document is the definition of how the program and its plugins talk to each other. It is the document the others hang from: the headers in `include/moonlight/` and the tables in `sfd/` comply with it, and [INTERFACES.md](INTERFACES.md) describes, function by function, what each class does. If two documents contradict each other, this one rules; if a header contradicts this one, the header has to be corrected.

The idea that orders everything: **the API has a life of its own**. Its number is not the program's version. Releasing a new version of Moonlight does not touch the API; touching the API is a separate decision, a rare one, and almost always it only *adds*.

---

## 1. What this API promises

1. A plugin built today with API 1.0 **works with any future version of the program that speaks generation 1**, without rebuilding.
2. A program built today **can still load any plugin of generation 1**, including those written much later.
3. What is published **is not moved, renumbered or given another meaning**: not a function, a register, a field, a tag or an error code. It is only added to, and always at the end of what is already there.
4. The four plugin classes (video, audio, input, interface) **share the same shape**. Whoever knows how to load and handle one knows how to load the others.

If it were ever necessary to break any of this, it is a new generation (`ML_API_MAJOR` 2), with plugins that are told apart when loaded and without touching generation 1 (section 4).

---

## 2. What a plugin is

A plugin is an **AmigaOS shared library** (`exec.library`), with its `Resident`, its function table and its base, like any `.library`. It is opened with `OpenLibrary()` and closed with `CloseLibrary()`. It is not an executable, it is not a data file, and it carries nothing statically linked of what the system or a third-party library already offers.

Three presentation rules, the same for all:

| Rule | Value |
|---|---|
| Where it is | `PROGDIR:Plugins/`, inside the program's drawer. It is the only place searched: they are not installed in `LIBS:`. |
| What the file is called | `<name>.mlplug`. **A single extension** for all the classes. |
| How to know which class it is | By its card (`MLPlugInfo.Kind`), never by the file name or the extension. |

The drawer is called `Plugins` because it is a name that on the Amiga is not confused with anything (neither music modules nor the system libraries).

### 2.1 How a plugin is built

Every plugin is made with the same three pieces, from `plugins/common/` and from its own folder (`plugins/<name>/`):

| Piece | What it is | Who writes it |
|---|---|---|
| `plugstart.s` | first code in the file: returns an error if someone runs it as a program | common, not touched |
| `plugcore.c` | the `Resident` card and the system functions (init, open, close, expunge, the reserved one) and positions 6 to 16 | common, not touched |
| the plugin's files | its functions, the `ml_functable` table and four symbols: `ml_libname`, `ml_libid`, `ml_functable`, `ml_plugdef` | each plugin |
| `plugend.s` | marks the end of the code (`rt_EndSkip`) | common, not touched |

They are linked in that order and without a C library (`-nostdlib`). What a plugin's author needs to know is in `include/moonlight/plugdef.h`. The program calls an already open plugin with the declarations of `include/moonlight/plugin_calls.h` (the five common ones are valid for the four classes because they occupy the same positions).

The classes of API 1.0:

| `Kind` | Constant | What for | Header | Table |
|---|---|---|---|---|
| 1 | `MLMK_Video` | decode and show the video | `video_plugin.h` | `sfd/mlvideo.sfd` |
| 2 | `MLMK_Audio` | decode and play the audio | `audio_plugin.h` | `sfd/mlaudio.sfd` |
| 3 | `MLMK_Input` | collect keyboard, mouse and pads | `input_plugin.h` | `sfd/mlinput.sfd` |
| 4 | `MLMK_Gui` | the graphical interface, in a flavour | `gui_plugin.h` | `sfd/mlgui.sfd` |
| 5 | `MLMK_Pad` | pads (0.1.109, API 1.13): same table and same tags as `MLMK_Input`, but a separate class | `input_plugin.h` | `sfd/mlinput.sfd` |

A plugin belongs to **one** class. What the program decides with it is our business (preferences, priorities); what the plugin does inside is its own.

---

## 3. How a plugin is discovered and loaded

Exact steps, in this order. A plugin that fails in any of them is simply discarded, and the program goes on with the others.

1. **List.** The program goes through `PROGDIR:Plugins` and takes the files ending in `.mlplug` (case-insensitive).
2. **Open.** `OpenLibrary("PROGDIR:Plugins/<file>", 0)`. No library version number: compatibility is not decided here.
3. **Ask for the card.** It calls function 1 of the table (`GetInfo`) with `MLPlugInfo.Size` already set.
4. **Check the card**, in this order:
   1. the returned `Size` covers up to `Kind` (if not, it is not a valid plugin);
   2. `Magic == ML_PLUG_MAGIC` (if not, it is some other library);
   3. `ApiMajor == ML_API_MAJOR` (if not, `MLERR_API`: another generation);
   4. `Kind` is a class the program knows.
5. **Measure the table.** The program checks that the library's `lib_NegSize` covers the functions it is going to call (section 4.3).
6. **Note.** It keeps the short name, the class and the priority. Up to here the plugin **has not touched hardware or opened any other library**.
7. **Choose.** If the preferences name a plugin (`MLPID_Module*`), that one is used; if not, the one with the highest `Priority` of that class that knows how to do what is asked (hardware ahead of software). The capability is asked by the class: `MLV_QueryCodec()`, `MLA_GetCaps()`.
8. **Use.** `Open…`, the class's calls, `Close`. When finished, the program closes the library with `CloseLibrary()`.

The plugins that are not chosen are closed at the end of the pass: they do not stay loaded unused.

---

## 4. Stability and versions

### 4.1 The two numbers

```
ML_API_MAJOR   generation of the API         now 1
ML_API_MINOR   extensions within it          now 6
```

They are in `moonlight/types.h`, and each plugin writes into its card the ones it used when it was built (`ApiMajor`, `ApiMinor`). **They have no relation to** the program's version (`VERSION`), nor to the plugin's own version as a library (`lib_Version`, which is up to whoever writes it).

- `MAJOR` only changes if something published is broken. A program and plugin of different `MAJOR` do not talk to each other. It is not foreseen.
- `MINOR` goes up every time the API *adds* something. Everything it adds is noted in this document as **"since 1.n"**.

### 4.2 What may and may not be done

**Never** (with the same `MAJOR`):

- change the order of the functions in the table or move one;
- change the registers or the meaning of the arguments or the result of a published function;
- remove a function, a field of a structure, a tag or an error code;
- change the size, order or type of an already published field;
- change the value or meaning of an already published constant (`MLERR_*`, `MLMK_*`, `MLCODEC_*`, tags…);
- reuse a number that was ever published, even if the thing has stopped being used.

**Yes** (and `MINOR` goes up):

- add a class function **at the end** of that class's table;
- use one of the reserved positions of the common table (section 5);
- add a field **at the end** of a structure that starts with `Size`;
- add a tag with a new number within its class's range;
- add an error code with the next number;
- add a new class (new `MLMK_*`, its header and its table).

A published thing that is no longer wanted is **marked obsolete** in this document and keeps working.

### 4.3 How program and plugin of different `MINOR` understand each other

The plugin and the program may have different `MINOR`, in either direction:

- **The program only uses what the plugin has.** Before calling a function "since 1.n", it checks that `info.ApiMinor >= n` **and** that the library's `lib_NegSize` reaches that position. A table shorter than expected is not called: it would be jumping to where there is nothing.
- **The program only reads what the structure contains.** With `ML_HAS_FIELD()` on the `Size` the plugin returned.
- **The plugin behaves well with an older program.** A tag or an attribute it does not know it ignores or rejects with `MLERR_UNSUPPORTED` (section 6); it never fails for not understanding something a future program passes to it.
- **What a new version adds is optional.** A program that does not use it works as before; a plugin that does not give it is still valid.

### 4.4 Shape of the structures (so that they are read the same with any compiler)

- Each field is 8, 16 or 32 bits, or a set of them, aligned to its size. No 64 bits, no floating point, no bit fields.
- No `#pragma pack` or packing attributes.
- Character arrays measure a multiple of 4 bytes.
- Every structure that crosses the API and may grow **starts with `ULONG Size`**. Whoever fills it in leaves it with the size he knows; whoever reads it checks with `ML_HAS_FIELD()` before touching a field.
- Pointers and 32-bit numbers are the 68k's: *big endian* byte order.

---

## 5. The function table

Every plugin library has the same structure, whatever class it is:

```
 position   offset            contents
 --------   ----------------  ---------------------------------------------
   (1)        _LVO  -30      GetInfo        } the five common functions:
   (2)        _LVO  -36      OpenTagList    } the same in position name,
   (3)        _LVO  -42      Close          } registers and meaning
   (4)        _LVO  -48      GetAttr        } in all classes
   (5)        _LVO  -54      SetAttrsTagList}
  (6-16)      _LVO  -60 to -120  reserved for the common table (11)
  (17...)     _LVO -126 onwards: the class's own functions
```

That is: **what is common always occupies positions 1 to 16** and each class's own always starts at 17. The six new positions of the common table that might be wanted in the future fit in the eleven reserved without moving any function of any class.

The **reserved positions** (6 to 16) must exist in every plugin and **return `MLERR_UNSUPPORTED`** in API 1.0 without doing anything else. That way, calling them by mistake spoils nothing, and a new common function "since 1.n" that uses one of them is already a valid position for old plugins (which answer `MLERR_UNSUPPORTED`).

In each class the names carry their prefix (`MLV_`, `MLA_`, `MLI_`, `MLG_`) so that a program can have plugins of several classes loaded at once without symbol clashes. The position, registers and meaning are the same.

### Each class's own functions in API 1.0

| Position | Video (`MLV_`) | Audio (`MLA_`) | Input (`MLI_`) | Interface (`MLG_`) |
|---|---|---|---|---|
| 17 | `QueryCodec` | `GetCaps` | `Poll` | `EditPrefsTagList` |
| 18 | `Submit` | `Play` | `Rumble` | `MessageTagList` |
| 19 | `GetStats` | `GetStats` | | `MainRunTagList` (since 1.5) |
| 20 | `Service` (since 1.4) | | | `MainStatusTagList` (since 1.5) |
| 21 | | | | `MainClose` (since 1.5) |

Detail and registers in `sfd/ml<class>.sfd`; behaviour, in [INTERFACES.md](INTERFACES.md).

---

## 6. The five common functions

In the text, `ML?_` is the class prefix (`MLV_`, `MLA_`, `MLI_`, `MLG_`) and `HANDLE` the structure type of that class (`struct MLVideo`, `struct MLAudio`, `struct MLInput`, `struct MLGui`).

### (1) `LONG ML?_GetInfo(struct MLPlugInfo *info)`  — A0

Fills in the card. **It is the only function that can be called right after opening the library, and the only one that needs nothing more than itself.**

- `info->Size` is set by the program. The plugin fills in the fields that fit in that size and leaves in `Size` the size it has filled in (never more than came).
- It fills in: `Magic`, `ApiMajor`, `ApiMinor`, `Kind`, `Name`, `Description`, `Priority`.
- It returns `ML_OK`, or `MLERR_BADPARAM` if `info` is `NULL` or `Size` does not even reach the `Kind` field.
- **It does not open hardware or other libraries.** It has to give the same answer on a machine that lacks everything the plugin needs.
- It is quick and allocates no memory.

### (2) `HANDLE *ML?_OpenTagList(struct TagItem *tags)`  — A0

Opens the plugin for a use. **Here, and only here, the plugin opens the libraries, devices and hardware it needs.**

- The mandatory and optional tags are defined by each class.
- A tag the plugin does not know **is ignored** (it is `utility.library`'s custom): it is what lets a new program talk to an old plugin.
- A tag it knows but whose value is not valid makes the open fail with `MLERR_BADPARAM`.
- It returns the handler, or `NULL` if it fails. The reason is left in `MLPA_ErrorPtr` (`LONG *`) if the program gave it.
- **If it fails, it leaves nothing open or reserved.**
- **Several** handlers of the same plugin can be open at once; each one is independent. If a plugin cannot (unique hardware), the second `Open` fails with `MLERR_NODEVICE` and says so in its documentation.

### (3) `VOID ML?_Close(HANDLE *h)`  — A0

Releases everything `Open` did, in reverse order, and waits as long as needed to leave it clean. It accepts `NULL`. After `Close`, the handler and every pointer the plugin gave with `GetAttr` cease to be valid.

### (4) `LONG ML?_GetAttr(HANDLE *h, ULONG attr, ULONG *storage)`  — A0, D0, A1

Reads an attribute.

- `h` is the handler, or `NULL` for an attribute of the plugin itself (none defined in API 1.0).
- The value is left in `*storage`: if it is a pointer, a `ULONG` with the pointer.
- It returns `ML_OK`, or `MLERR_UNSUPPORTED` if the plugin does not know `attr`. **An unknown attribute is not a usage error**: it is the way of asking "do you know how to do it?" without knowing the answer beforehand.
- Attribute numbers are tags of the class (`MLVA_Window`, `MLVA_Screen`…) and follow the tag rules (section 7.3).

### (5) `LONG ML?_SetAttrsTagList(HANDLE *h, struct TagItem *tags)`  — A0, A1

Changes attributes with the handler open.

- Tags it does not know: ignored. Tags it knows but that cannot be changed while open, or with a value that is not valid: **none is applied** and it returns `MLERR_BADPARAM` or `MLERR_UNSUPPORTED`. That is, all or nothing.
- It returns `ML_OK` if it has applied all of them.
- A class may not have changeable attributes yet: the function exists and returns `MLERR_UNSUPPORTED` to everything until there are.

---

## 7. Common conventions

### 7.1 Registers and calls

The functions receive the arguments in the registers their SFD says and return the result in `D0`. `A6` is the library base; `D0-D1` and `A0-A1` may be destroyed; the rest is preserved by the function. Each plugin library has its own base. The call headers for vbcc are generated from the SFDs (see BUILDING.md); nobody writes them by hand.

### 7.2 Errors

`0` is correct and what fails is negative (`MLERR_*` in `types.h`). Functions that return a pointer return `NULL` on failure and leave the reason in `MLPA_ErrorPtr`. A function **never** returns a positive code unless its description says so (today, only `MLI_Poll()`, which returns 1 or 0).

### 7.3 Tags

They are `TagItem`s of `utility.library`.

- Each class has its base: common `MLPA_Base` (`TAG_USER | 0x4D4C0000`, "ML"), video `MLVA_` ("MV"), audio `MLAA_` ("MA"), input `MLIA_` ("MI"), interface `MLGA_` ("MG").
- Within each one, **1 to 19** are for `Open`, **20 to 99** for `GetAttr`/`SetAttrs`, the rest is reserved.
- A common tag (`MLPA_*`) means the same in all classes; those of a class may be repeated in another class with the same name and number only if they mean exactly the same.
- A published number is not reused, even if the tag is withdrawn.

### 7.4 Memory and pointers

- Everything is reserved by the plugin with `AllocVec()` and released with `FreeVec()`, and it releases everything itself in `Close`. No pointer the plugin receives is released or kept: **it is only valid during the call**, unless its documentation says otherwise. What it needs afterwards, it copies.
- The pointers `GetAttr` gives are owned by the plugin and valid until `Close`.
- Strings are ASCII or ISO-8859-1 terminated with 0, as in AmigaOS.

### 7.5 Tasks, signals and callbacks

- **There are no callbacks.** The plugin's code only runs inside the calls made to it and, if it needs a thread of its own, inside processes that it creates and ends before returning from `Close`.
- When a plugin has something to deliver (for example input events) it **signals a task of the program** (`Signal()`) and the program collects it with a call (`MLI_Poll()`).
- **Signals:** the signal mask that the program gives a plugin (`MLIA_SigMask`, `MLVA_SigMask`: a single bit) may be **shared** with other plugins and with the video queue. The plugin only does `Signal()` on it: it does not wait for it, does not release it and does not count on being the only one using it; the program collects all the queues on every round. The signals a plugin reserves for itself come out of the task that calls it (there are only 16 user ones per task): whatever reserves signals heavily must live in a process of the plugin's own.
- A call is made from the task that opened the handler, unless the class says otherwise (today: video, `Submit` may be called from another task as long as it is always the same one).
- No call waits indefinitely, except the blocking ones of the interface class, which say so.

### 7.6 Dependencies

A plugin depends on other libraries (`videocodec.library`, `ahi.device`, `muimaster.library`…) and opens them with `OpenLibrary()` inside its `Open`, not before. It declares them in its documentation, and the program sees them through the failure of `Open` (`MLERR_NODEVICE`). A plugin **never** carries inside it a copy of another library.

### 7.5 When a plugin carries a process of its own, and how it exits (27.11.2026)

It is an implementation convention, not a change of the API: the function table is the same whether or not the plugin carries a process of its own. The reason and the measurements are in PLUGIN_SYSTEM.md.

**When.** Only if the plugin meets one of these: it blocks waiting for something external, it has asynchronous work of its own or it spends many signals. Never if it would need one wake-up per element on a latency-sensitive path. Today no plugin carries one (decided 27.11.2026: `gip` stays as a library, like `lowlevel`; the recipe stays validated for when it is needed).

**Who creates it.** The plugin, inside its `Open`, with `CreateNewProc` and `NP_Entry` pointing to its own code. It declares it with `MLPA_Threading`/`MLPA_SigUsed`; the program creates nothing for it. The process is stopped and waited for **inside `Close`**: when `Close` returns, the child no longer executes plugin code.

**Exit recipe for the child (validated on 27.11.2026, exec 47.115 on Emu68):**

1. The child keeps in local variables everything it needs after the final notice (parent's task, mask) and **does not touch plugin data or the parent's structure** after it.
2. `Forbid()` **without `Permit()`**, `Signal(parent, finalMask)` and `return`. The parent does not run until the child leaves our code.
3. The parent waits only for that mask (`Wait`), releases its signal and the structure, and only then closes the library.
4. The process name (`NP_Name`) identifies the plugin and the mode, so that a guru says whose it is.
5. `Init` does nothing that waits (it runs in the `ramlib` process); everything else goes in `Open`.

**What was tested.** 6000 cycles with the parent closing the library and doing a flush **without waiting for the child**, with the freed memory filled with `0xFFFF` and the child executing milliseconds of code after the notice: no failures, at child priorities -5, 0 and +5. The same case **without** `Forbid` (control) gave a guru (`8100 0005`, memory corruption) in the first cell: the test is sensitive. Also: the avail flush unloads and reloads the library in 100 % of the cycles and there is no signal leak.

**What was not tested.** Other versions of AmigaOS (only 3.2 with Emu68), other priorities, other load. It is an idiom that depends on dos.library breaking the `Forbid` with its own code when closing the process: if a version did not, the parent would wait more, it would not fail.

### 7.6 Dependencies between plugins

| No. | Rule |
|---|---|
| R1 | A plugin **never opens another plugin** or calls the program's code. Everything shared is in the table and in the public headers. |
| R2 | Code shared between plugins of a class is **source compiled into each one**. Correcting it requires rebuilding those plugins, not the program. |
| R3 | Every structure that crosses the border **starts with its `Size`** or travels as a tag list, and only grows at the end. |
| R4 | If two or more plugins need **the same code at run time**, a versioned `.library` is made and opened with `OpenLibrary`. Today there is no case. |

There is no inheritance between plugins (BOOPSI does it with superclasses; here it would force one plugin to open another).

---

## 8. Checklist for a plugin

A plugin complies with the API if:

1. It is an AmigaOS library that is opened with `OpenLibrary()` from a `.mlplug` file and carries nothing statically linked beyond what is needed.
2. Its table has the five common functions in positions 1 to 5, the eleven reserved ones in 6 to 16 returning `MLERR_UNSUPPORTED`, and those of its class from 17, as its SFD defines them.
3. `GetInfo` works without hardware, fills in the full card and `Magic == ML_PLUG_MAGIC`.
4. `OpenTagList` ignores unknown tags and, if it fails, leaves nothing open.
5. `Close` releases everything and accepts `NULL`.
6. It uses no callbacks, nor leaves threads alive after `Close`.
7. Its public structures start with `Size` and comply with section 4.4.
8. It carries `$VER:` with `ML_VERSTAG("name")` and the file name matches that of its `Resident`.

The program has to check these conditions **only in what affects it** (the card, the `MAJOR`, the table size); the plugin answers for the rest.

---

## 9. How something is added to the API

| I want… | What is done | `MINOR` |
|---|---|---|
| a new function in a class | it is added **at the end** of its SFD and documented "since 1.n" | goes up |
| a function common to all classes | it uses the first free reserved position (6…16) in the **four** SFDs | goes up |
| a new field in a structure | at the end, with a larger `Size` | goes up |
| a tag or an attribute | new number in its class's range | goes up |
| an error code | the next negative number | goes up |
| a new class | new `MLMK_*`, header, SFD with the five common ones, reserved ones and its own | goes up |
| change something already published | **it cannot be done.** The new thing is added and the old one is marked obsolete | — |

Each change is noted in the history (section 10) with its API version, the project version in which it appeared and the reason.

---

## 10. Freezing and history

### 10.1 Current state

**API 1.0 is proposed and not yet frozen.** It is frozen when there exists, for each class, a real plugin that complies with it and a program that exercises it without having needed to touch anything (stages C, D, E1 and F of the roadmap). While it is not frozen:

- a change is only made in a new version of the project and noted here as a "correction before freezing";
- **the whole** API is reviewed at once and not piece by piece, so that no remains of an earlier design are left;
- no version of the program changes them in passing.

When it is frozen, this sentence is replaced by the date and the project version, and from then on sections 1 and 4 fully apply.

### 10.2 History

| API | Project | What changes |
|---|---|---|
| ABI 0 (draft) | 0.1 to 0.1.4 | First idea: four extensions (`.mlvideo`, `.mlaudio`, `.mlinput`, `.mlgui`), drawer `PROGDIR:libs/Moonlight` or `LIBS:Moonlight`, each class's tables different from one another. Abandoned. |
| **1.0** | 0.1.5 | **First formal definition.** One extension (`.mlplug`) and one drawer (`PROGDIR:Plugins`). Card with signature and API version (`MLPlugInfo`). Common table of five functions in positions 1 to 5, eleven reserved and the class from 17. `GetAttr`/`SetAttrsTagList` in the four classes, `Open`/`Close` also in the interface one. Tag ranges, common tag `MLPA_ErrorPtr`. Code `MLERR_ABI` renamed `MLERR_API`. Stability rules (section 4). |
| **1.16** | 0.1.131 (not built with vbcc or tested) | GUI class: `MLGuiMain` gains, **at the end**, `ThumbPath[300]` (path of the PNG cover of the chosen application; empty = none); actions `MLGX_AppSel` (8) and `MLGX_Art` (9). No new table positions. A `mui.mlplug` 1.5 to 1.15 ignores what is new; a 1.16 with an earlier program (smaller `Size`) does not create the area or the button. |
| **1.17** | 0.1.137 (not built with vbcc or tested) | GUI class: `MLGuiMain` gains, **at the end**, `AppThumb[32][300]` (path of the PNG or `default.png` of each application) and `AppId[32]` (id of each application; the plugin compares it with `ServerGame[]` to mark "RUNNING" and label Start/Resume). `MLGX_AppSel` is no longer returned (the chosen application is read from `AppSel` on return). A `mui.mlplug` 1.17 with an earlier program (smaller `Size`) shows the cards without cover or mark. |
| **1.15** | 0.1.121 (not built with vbcc or tested) | GUI class: `MLGuiMain` gains, **at the end**, `ServerState[]`, `ServerPaired[]` and `ServerGame[]` (state of each server for drawing the list); actions `MLGX_Find` (6) and `MLGX_Select` (7); tag `MLGA_StartAction` of `MLG_MainRunTagList` (action the plugin returns as soon as the window is open). The plugin accepts `Size >= offsetof(struct MLGuiMain, ServerState)`; a plugin 1.5 to 1.14 ignores what is new and the program does not ask for Find. |
| **1.14** | 0.1.110 (not built with vbcc or tested) | Interface class: `MLPrefDesc` gains, **at the end**, `Flags` (`MLPF_PluginList`, `MLPF_AllowOff`) and `PluginKind` (class `MLMK_*`) for the `module.*` preferences: the interface draws them as a selector with the plugins found (`Suggestions`, now filled in by the program) and not as free text. The values `auto` and `off` replace the empty text. An earlier interface plugin is still valid: it sees normal text. See `PREFERENCIAS.md` 4b. |
| **1.13** | 0.1.109 (not built with vbcc or tested) | New class **`MLMK_Pad` = 5** for pad plugins (`gip`, `lowlevel`): same 18-position table, same functions and tags as the input class (`input_plugin.h`), but a **separate class**. Reason: with an empty `module.input` the program chooses "the one with the highest priority" of its class, and a pad plugin could come out chosen as keyboard and mouse. `intuition` stays in `MLMK_Input`. A pad plugin made with 1.12 (class 3) is no longer found by the program as a pad plugin: it has to be rebuilt. |
| **1.12** | 0.1.101 (not built with vbcc or tested) | Input class: new queryable tag `MLIA_Diag` (`MLIA_Base + 7`, `ULONG` = pointer to ASCII diagnostic text, for tests only; `MLERR_UNSUPPORTED` if the plugin does not have it). Nothing is renumbered. |
| **1.11** | 0.1.97 (not built with vbcc or tested) | Input class, for **pad** plugins: `MLIA_Window` stops being mandatory if the plugin only delivers pads; new tags queryable with `MLI_GetAttr`: `MLIA_PadCount` (`MLIA_Base + 5`, `ULONG`, pads present when opening) and `MLIA_PollMs` (`MLIA_Base + 6`, `ULONG`, every how many ms `Poll` must be called; 0 = the plugin warns by signal). A plugin that does not know them returns `MLERR_UNSUPPORTED` and the program treats it as "0 pads / by signal". A pad plugin delivers `MLIT_PadArrival` for each pad present in the first `Poll`s and `MLIT_Pad` only when the state changes. |
| **1.10** | 0.1.94 (not built with vbcc or tested) | Video class: function `MLV_Pulse(video)` (position 21, LVO -150): the program calls it once per screen refresh; tag `MLVA_Pacing` (`MLVA_Base + 11`, `BOOL`, `FALSE` by default) in `MLV_OpenTagList`, queryable with `MLV_GetAttr` and switchable off with `MLV_SetAttrsTagList` (the only extension of `SetAttrs`). With it the plugin presents at most one picture per refresh. `MLVideoStats` gains `PacedDeferred`, `PacedWaitSumUs`, `PacedWaitMaxUs`, `PacedDropped`. An earlier plugin has no `Pulse`: the program does not ask for it. |
| **1.9** | 0.1.89 (not built with vbcc or tested) | Video class: tag `MLVA_LowLatency` (`MLVA_Base + 10`, `BOOL`, `FALSE` by default) in `MLV_OpenTagList`: the program guarantees a stream without B-frames and the plugin reduces the decoder's queue to the minimum (`videocodec.mlplug`: `VCA_Framed` with frame marks and SPS rewritten with `max_num_reorder_frames 0`). An earlier plugin ignores it and carries on as always, so the program **does not require** `ApiMinor >= 9`: it warns and goes on. It changes no table or structure. |
| **1.8** | 0.1.85 (not built with vbcc or tested) | Video class: `struct MLVideoStats` grows at the end with `InflightSum` and `InflightMax` (frames entered into the decoder and not yet out, noted every time a picture comes out; average = `InflightSum / DecodeCount`). Same rule as 1.7: copy up to the requested `Size`, the program zeroes the structure and requires `ApiMinor >= 8`. It changes no table or tag. `MLPLUGOPT` (test options of `videocodec.mlplug`) **is not API**: |
| **1.7** | 0.1.84 (not built with vbcc or tested) | Video class: `struct MLVideoStats` grows at the end with `DecodeCount`, `DecodeSumUs`, `DecodeMaxUs`, `PresentSumUs` and `PresentMaxUs` (times in µs: from the frame entering `MLV_Submit` to leaving the decoder, and from showing the part). `MLV_GetStats` already copied up to the requested `Size`: an old program with a new plugin (or the other way round) is still valid. The program zeroes the structure and requires `ApiMinor >= 7` to trust the fields. It changes no table. |
| **1.6** | 0.1.73 (not built with vbcc or tested) | Video class: tag `MLVA_Depth` (`MLVA_Base + 9`, `ULONG`, 16 or 32, 16 by default) in `MLV_OpenTagList`: bits per pixel of the own screen. With 32, `videocodec.mlplug` looks for a 32-bit mode, reads its format (`RGBFB_R8G8B8A8` → `VCF_RGBA32`, which comes out of the decoder in one pass; `RGBFB_B8G8R8A8` → `VCF_BGRA32`, which goes through the converter) and rejects ARGB and ABGR with `MLERR_UNSUPPORTED`. Another value: `MLERR_BADPARAM`. A plugin 1.5 ignores the tag and would open 16 bits without warning, so the program **requires `ApiMinor >= 6`** when 32 is asked for. It changes no table. |
| **1.27** | 0.1.298 (not built with vbcc or tested) | Interface class: tag `MLGA_NoticeLine` (`MLGA_Base + 12`, `STRPTR`) in `MLG_MainStatusTagList`: a second line that changes (the pairing counter) in the `MLGA_Notice` window, which now carries a Cancel button. New action `MLGX_Cancel` (15): `MLG_MainStatusTagList` returns it if Cancel was pressed or that window was closed. A plugin 1.26 has neither line nor button (the program checks `ApiMinor >= 27`). |
| **1.28** | 0.1.300 (not built with vbcc or tested) | Interface class: new action `MLGX_Deps` (16), which `MLG_MainStatusTagList` / `MLG_MainRun` return when the user chooses *Find dependencies…* in the Project menu, and tag `MLGA_Deps` (`MLGA_Base + 13`, `const struct MLGuiDeps *`) in `MLG_MainStatusTagList`: the report that the plugin draws in a window of its own with frames, scroll bar and a Close button. The plugin COPIES the report (the program reuses it). Structures `MLGuiDep` / `MLGuiDeps` and constants `MLG_DEP_*` in `gui_plugin.h`. A plugin 1.27 does not have the menu (the program checks `ApiMinor >= 28`). |
| **1.34** | 0.5 | Interface class: new return code `MLGX_ScreenChanged` (18) of `MLG_MainStatusTagList` in session mode, once: the main window was (re)opened (MUI: `MUIM_Notify` on `MUIA_Window_Open` with `MUIM_Application_ReturnID`) and may be on another screen; the program checks it with `MLGA_ScreenName` (1.33). Disconnect takes priority. ReAction does not return it. Video class: `MLVA_PubScreen` also in `MLV_SetAttrsTagList`: moves the window to that public screen without stopping the decoder session (the new window is opened and the old one closed; only if the inner size, and so OutW x OutH, stays the same; otherwise, or if the screen does not exist, it does not move and returns an `MLERR_*`). The program checks `ApiMinor >= 34`, closes the input plugin first and reopens it with `MLVA_Window`. An earlier plugin changes nothing: the window stays where it is. No table or structure changes. |
| **1.33** | 0.5 | Interface class: tag `MLGA_ScreenName` (`MLGA_Base + 16`, `UBYTE *`, output) in `MLG_MainStatusTagList`, with `MLG_SCREENNAME` (140) bytes: the plugin writes the name of the public screen the main window is on now, or `""` if it is not open or its screen is not public (MUI: `MUIA_Window_Screen`; ReAction: `Window.WScreen`; the name through `NextPubScreen()` + `LockPubScreen()`, not `LockPubScreenList()`, which the autodoc reserves to the Public Screen Manager). The program asks for it when it opens the preferences editor (it passes it as `MLGA_PubScreen`) and when a windowed video session starts (`MLVA_PubScreen`, which already existed). An earlier plugin ignores it. No table or structure changes. New parameter `ML_StreamParams.PubScreen`. |
| **1.32** | 0.5 | Audio class: tag `MLAA_SwapChannels` (`MLAA_Base + 12`, `BOOL`, default `FALSE`) in `MLA_OpenTagList`: only `ahi.mlplug` reads it and swaps the left and right channels when it copies each packet into the block (`AHI_Write`); the other audio plugins ignore it, like any tag that is not for them. Preference `audio.ahiswap`. No table or structure changes. |
| **1.31** | 0.3.10 (not built with vbcc or tested) | Input/pad class: **optional** function `MLI_RumbleTriggers` at position 19 (-138; `A0,D0,D1,D2`: pad, left and right trigger, 0 to 65535). A plugin with the 18-position table does not have it: the program checks `ApiMinor >= 31` and `lib_NegSize >= (4 + 19) * 6` before calling, and declares `LI_CCAP_TRIGGER_RUMBLE` when the pad arrives only if it has it. Today only `gip.mlplug`. |
| **1.30** | 0.3.2 (not built with vbcc or tested) | **Common contract of all the classes** (`docs/SISTEMA_PLUGINS.md`): optional common tags `MLPA_SigUsed` (`MLPA_Base + 2`, queryable, signals the plugin reserves in the task that calls `Open`), `MLPA_Threading` (`+ 3`, queryable, `MLPT_OPENER`/`FIXED`/`PER_TASK`/`ANY`), `MLPA_TaskPri` (`+ 4`) and `MLPA_TaskStack` (`+ 5`) when opening (the priority and stack that the program proposes for the plugin's processes), `MLPA_TaskInfo` (`+ 6`, queryable, text for the log), `MLPA_Health` (`+ 7`, queryable, `MLPH_OK`/`DEGRADED`/`DOWN`) and `MLPA_HealthText` (`+ 8`). A plugin that does not know them ignores them or answers `MLERR_UNSUPPORTED`; the program checks `ApiMinor >= 30`. It changes no table or structure. Loader: `PLG_OpenAll` (opens all the valid ones of a class in priority order so that `OpenTagList` decides which one stays); `PLG_Open` does not change. |
| **1.29** | 0.3.1 (not built with vbcc or tested) | Video class: tag `MLVA_WarnText` (`MLVA_Base + 26`, `STRPTR`) in `MLV_SetAttrsTagList`: the "bad connection" notice that the plugin paints in red, one line, at the bottom left of each picture (even if the statistics are off); `NULL` or `""` removes it; it is only sent from the task that opened the stream. Interface class: tag `MLGA_NoticeButton` (`MLGA_Base + 14`, `STRPTR`) in `MLG_MainStatusTagList`, alongside `MLGA_Notice`: the window is an informative notice with only that button, without counter, which closes by itself and does not return `MLGX_Cancel`. An earlier plugin ignores them (the program checks `ApiMinor >= 29`). |
| **1.26** | 0.1.297 (not built with vbcc or tested) | Interface class: tag `MLGA_Notice` (`MLGA_Base + 11`, `STRPTR`) in `MLG_MainStatusTagList`: a text opens a window of its own that does not block (or changes its text) and `""` closes it. Pairing uses it to leave the PIN in view while waiting for Sunshine. An earlier plugin ignores it (the program checks `ApiMinor >= 26`). |
| **1.24** | 0.1.243 (not built with vbcc or tested) | Video class: tag `MLVA_StatusRefText` (`MLVA_Base + 25`, `STRPTR`) in `MLV_SetAttrsTagList`: the longest texts of the status box (lines separated by `\n`), which the plugin copies (up to 1000 bytes) to fix the size of the box; it is sent once, before the first `MLVA_StatusText`. An earlier plugin ignores it and uses its reference texts in Spanish. |
| **1.23** | 0.1.227 (not built with vbcc or tested) | Video class: tag `MLVA_OverlayText` (`MLVA_Base + 24`, `STRPTR`) in `MLV_SetAttrsTagList`: statistics text that the plugin paints on each picture shown; `struct MLVideoStats` grows at the end with `OverlayCount`, `OverlaySumUs` and `OverlayMaxUs`. An earlier plugin ignores it. |
| **1.22** | 0.1.226 (not built with vbcc or tested) | Video class: tag `MLVA_StatusText` (`MLVA_Base + 23`, `STRPTR`) in `MLV_SetAttrsTagList`: status text (lines separated by `\n`) that the plugin draws in a centred box of its screen or window while the first frame arrives. An earlier plugin ignores it. 1.21: no changes in the video plugin API (`MLGM_Ask` and the Mode selector belong to the interface class). |
| **1.20** | 0.1.182 (not built with vbcc or tested) | Input class: tag `MLIA_ClickToGrab` (`MLIA_Base + 5`, `BOOL`) in `MLI_OpenTagList`: the mouse is captured when pressing inside the window and released with Ctrl+Alt+Shift+R or on losing the active state. No new positions. A plugin 1.5 to 1.19 ignores it (it stays captured from the start). |
| **1.19** | 0.1.165 (not built with vbcc or tested) | Interface class: `MLGuiMain` gains, **at the end**, `QuickOn`, `QuickCount[5]`, `QuickSel[5]` and `QuickLabel[5][12][32]` (the quick preferences area); actions `MLGX_QuickUse` (11) and `MLGX_QuickSave` (12). No new positions. A plugin 1.5 to 1.18 ignores it; a 1.19 with an old program (smaller `Size`) does not draw the area. |
| **1.18** | 0.1.162 (not built with vbcc or tested) | Interface class: `MLG_MainStatusTagList` gains the tags `MLGA_Session` and `MLGA_SigMaskPtr` and, in session mode, returns `MLGX_Stop` (10) when "Disconnect" is pressed. It changes no table. The program uses it only with `ApiMinor >= 18`. |
| **1.5** | 0.1.70 (not built with vbcc or tested) | Interface class: `MLG_MainRunTagList` (19), `MLG_MainStatusTagList` (20) and `MLG_MainClose` (21): the main window. New structure `MLGuiMain` (with `MLGuiServer`), actions `MLGX_*`, state `MLGP_*`, tags `MLGA_Status` and `MLGA_Busy`. The class's `min_positions` stays at 18: a 1.4 flavour is valid for the preferences editor, and the program only offers the main window if `ApiMinor >= 5` and the table reaches position 21. |
| **1.4** | 0.1.59 (built and tested since 0.1.60) | `MLV_Service` (video, position 20): the program calls it when the plugin's signal fires or the deadline it returned expires, so that it collects and shows at once what the decoder has finished; attribute `MLVA_SigMask` (the video plugin's signal mask). A plugin 1.3 does not have them: the program detects it with `ApiMinor` and works as before. |
| 1.3 (no changes) | 0.1.23 | No changes (paula.mlplug with blocks of 60 ms). |
| 1.3 (no changes) | 0.1.22 | No changes (paula.mlplug uses BeginIO instead of SendIO). |
| 1.3 (no changes) | 0.1.24 | No changes. Clarifications of the input class: `MLIA_SigMask` carries a single bit, `MLInputKey.Code` is the Windows VK without the `0x80` prefix, `MLIA_Window` may no longer have a `UserPort`; an input plugin has at least 18 positions. First input plugin: `intuition.mlplug`. |
| **1.3** | 0.1.14 | `MLAA_TestTone` (audio, diagnostics): replaces the sound with a 440 Hz tone; it is given with `SetAttrsTagList`. An earlier plugin ignores it. |
| **1.2** | 0.1.13 | `MLAudioStats` grows at the end with five diagnostic counters (`PeakLevel`, `BlocksSent`, `BlocksDone`, `BlocksFailed`, `LastIoError`). As the structure carries `Size`, whoever has 1.0 or 1.1 is still valid: the plugin only fills in what fits. |
| **1.1** | 0.1.11 | **First extension.** `MLVFT_Flush` (value 2 of `MLVideoUnit.FrameType`): the program announces the end of the stream so that the video plugin outputs what the decoder retains. Nothing is renumbered or changes meaning: a plugin 1.0 is still valid, and if it receives a `FrameType` it does not know it treats it as a delta frame without chunks (serve only). Also first plugins of the audio class: `ahi.mlplug` and `paula.mlplug`. |
| 1.0 (no changes) | 0.1.9 | No changes. Phase-by-phase measurement inside videocodec.mlplug. |
| 1.0 (no changes) | 0.1.8 | The API is not touched. First real plugin of the video class: `videocodec.mlplug`. |
| 1.0 (no changes) | 0.1.7 | The API is not touched. Build tools are added: `plugdef.h` (writing a plugin), `plugin_calls.h` (calling it) and `plugins/common/`. First real plugin of the interface class: `mui.mlplug`. |

## Documented exception to rule 12 (accepted by the user on 18.11.2026)

Plugins do not touch hardware or create tasks or callbacks. The only exception: `gip.mlplug` must give `neptune.library` a `struct Hook` (`ABA_ReleaseHook`, mandatory in `psdClaimAppBindingA`) that Neptune's own task calls when the pad is unplugged. That hook **only writes a flag** (`Gone = 1`); aborting pipes, releasing them and announcing the removal is done by `Poll`, in the program's task. No other plugin has permission for this.
