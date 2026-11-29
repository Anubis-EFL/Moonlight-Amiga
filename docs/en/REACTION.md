# REACTION: the `reaction.mlplug` interface flavour

Document version: 0.2 (21.11.2026). *[Versión en español](../REACTION.md)* Version 0.1 was only a specification; since **0.1.194** there is code: `plugins/reaction/` (`ra_plugin.c`, `ra_main.c`, `ra_glue.c`) with the **main window** (section 9). **Not built with vbcc and not tested on the Amiga.**

Sources read (the user's NDK 3.2): `Autodocs/window_cl.doc`, `layout_gc.doc`, `button_gc.doc`, `bitmap_ic.doc`, and the headers in `Include_H/classes`, `gadgets`, `images`, `reaction`, `proto`, `inline` and the `FD/*_lib.fd` of each class. What has not been read in depth is marked **(unread)**.

## 1. What it is and which rules it keeps

One more plugin of the GUI class (`gui_plugin.h`, API 1.19): same contract as `mui.mlplug`, the same five functions (`MLG_OpenTagList`, `Close`, `EditPrefsTagList`, `MessageTagList`, `MainRunTagList`/`MainStatusTagList`/`MainClose`). The program does not change: the user chooses the flavour with `module.gui` (Interface page). Project rules that are kept: the plugin only draws and says which button was pressed; it does not touch disk or network; no callbacks into the program; no tasks of its own; interfaces that only grow at the end.

ReAction is BOOPSI classes (in the NDK: `window.class`, `layout.gadget`, `button.gadget`...). They are opened as libraries and created with `NewObjectA`. No class of our own is written.

## 2. Which class for each thing

| Need | Class (NDK 3.2) | Key attributes (from the headers) |
|---|---|---|
| Window | `window.class` | `WA_Title`, `WA_DragBar`, `WA_DepthGadget`, `WA_CloseGadget`, `WA_Activate`, `WA_PubScreen`; `WINDOW_Layout`, `WINDOW_Position` (`WPOS_CENTERSCREEN`), `WINDOW_NewMenu`, `WINDOW_SigMask`, `WINDOW_Window`, `WINDOW_GadgetHelp`+`WINDOW_HintInfo`; `WA_BusyPointer` |
| Layout | `layout.gadget` | `LAYOUT_Orientation`, `LAYOUT_AddChild`, `LAYOUT_BevelStyle`, `LAYOUT_Label`, `LAYOUT_SpaceOuter/Inner`, `LAYOUT_EvenSize`, `LAYOUT_WeightBar`, `CHILD_Label`, `CHILD_WeightedWidth/Height`, `CHILD_MinWidth/MinHeight`, `CHILD_NominalSize`, `CHILD_CacheDomain`, `LAYOUT_ModifyChild`, `LAYOUT_RemoveChild`, `RethinkLayout()` |
| Button | `button.gadget` | `GA_Text`, `GA_ID`, `GA_RelVerify`, `GA_Disabled`, `GA_Selected`+`GA_ToggleSelect`, `BUTTON_Justification`, `BUTTON_BevelStyle` |
| Check box (boolean) | `checkbox.gadget` | `GA_Text`, `CHECKBOX_Checked` (= `GA_Selected`), `CHECKBOX_TextPlace` |
| Number | `integer.gadget` | `INTEGER_Number`, `INTEGER_Minimum`, `INTEGER_Maximum`, `INTEGER_MaxChars`, `INTEGER_Arrows` |
| Text | `string.gadget` | `STRINGA_TextVal`, `STRINGA_MaxChars`, `STRINGA_MinVisible` |
| Options (choice and plugin lists) | `chooser.gadget` | `CHOOSER_DropDown` or `CHOOSER_PopUp`, `CHOOSER_LabelArray`, `CHOOSER_Active` |
| Editor pages | `clicktab.gadget` + page `layout` | `CLICKTAB_Labels`, `CLICKTAB_Current`, `CLICKTAB_PageGroup` **(page handling with `page.gadget` is unread)** |
| Labels | `label.image` | `LABEL_Text`, `LABEL_Justification` |
| PNG covers | `bitmap.image` | `BITMAP_SourceFile` (uses datatypes, so `png.datatype`) and **mandatory** `BITMAP_Screen`; `BITMAP_Width/Height` to read the size |
| Spacing | `space.gadget` | `SPACE_MinWidth/MinHeight` |
| Slider (volume, dead zone) | `slider.gadget` | `SLIDER_Min/Max/Level`, `SLIDER_Orientation` |
| List of servers / applications | **to be decided** (see 5) | `listbrowser.gadget` (columns) or a group of buttons |

The NDK marks several attributes of `window.h` as `OS4ONLY` (`WINDOW_PopupGadget`, `WINDOW_JumpScreensMenu`, `WMHI_GADGETDOWN`...): **they are not used**. Only what does not carry that mark.

## 3. How a window is served

- It is opened with `WM_OPEN` (macro `RA_OpenWindow`) and closed with `WM_CLOSE`; the window object carries the root group inside, and when the window is destroyed the whole tree is destroyed (there is no need to free each gadget).
- The signals: `WINDOW_SigMask`. The program already waits for them with `Wait()` (as with MUI in session mode: `MLGA_SigMaskPtr`).
- The events: `WM_HANDLEINPUT` (macro `RA_HandleInput`) in a loop until `WMHI_LASTMSG`; each result brings a class (`WMHI_CLASSMASK`) and the gadget's `GA_ID` (`WMHI_GADGETMASK`): `WMHI_GADGETUP`, `WMHI_MENUPICK`, `WMHI_CLOSEWINDOW`, `WMHI_NEWSIZE`.
- Each gadget carries a `GA_ID` from our table; the plugin translates it to `MLGX_*`.
- Changing a gadget with the window open: `SetGadgetAttrsA` (with a window), never plain `SetAttrsA`.

## 4. Preferences editor (`MLG_EditPrefsTagList`)

The same split as MUI (`mui_editor.c`): one page per `MLPG_*` group (Server is not shown), one control per description:

| `MLPT_*` | Control | Notes |
|---|---|---|
| Number | `integer.gadget` with `INTEGER_Minimum/Maximum` | the limits are in the description; check when reading, as MUI does |
| Bool | `checkbox.gadget` | |
| Choice | `chooser.gadget` (drop-down) | labels from `Choices` |
| String | `string.gadget` with `STRINGA_MaxChars` = `MaxLength` | with `MLPF_PluginList`, `chooser.gadget` with `Suggestions` + `auto` (+ `off`) |

Helps (range, suggestions): `WINDOW_HintInfo` with `WINDOW_GadgetHelp` **(the format of `struct HintInfo` is unread)**. Use / Save / Cancel buttons and the marking of the rejected preference (`MLGA_BadPref`) as in MUI. Result: `MLGR_Cancel/Use/Save`.

## 5. Main window (`MLG_MainRunTagList`)

The same window is reproduced: servers on the left, applications on the right with a split bar, quick preferences on top, status line at the bottom, Project menu (About, Quit), Disconnect button in a session.

Correspondences and **open decisions** (marked):
- Split bar: `LAYOUT_WeightBar` / `CHILD_WeightBar` (headers `layout.h`).
- Menu: `WINDOW_NewMenu` with a persistent `struct NewMenu`.
- Busy state: `GA_Disabled` of the buttons and `WA_BusyPointer`; in a session, only Disconnect enabled.
- Quick preferences: five `chooser.gadget` (`MLGQ_*`) with the `QuickLabel` labels, plus Use/Save.
- **Covers**: `bitmap.image` with `BITMAP_SourceFile` (datatypes) on each card. **Advantage: `Guigfx.mcc` is not needed** (the MUI flavour does use it). Not read in depth: how to shrink the image (MUI uses Guigfx to scale); `bitmap.image` may not scale, and the reduction to 96x128 is already done by the program when downloading, so it would be enough.
- **Cards in blocks of three lines (name; IP and port; state)**: `listbrowser.gadget` does not make multi-line rows **(unread)**; options: (a) one button per server with the three-line text **(not checked that `button.gadget` admits line breaks)**, (b) three columns of the `listbrowser`. **Question for the user.**
- **Application grid that adapts to the width** (MUI's `grid_layout`): ReAction has no layout hook. The group can be rebuilt on receiving `WMHI_NEWSIZE` (`LAYOUT_RemoveChild`/`AddChild` + `RethinkLayout`). No guarantee that it ends up as fluid; it would be done in a second phase.
- A window that is not closed and reopened with every action: the same as MUI (`MLG_MainStatusTagList`).

## 6. Building with vbcc

- NDK 3.2 does bring for vbcc the `proto/*.h` and `inline/*_protos.h` of each class (`proto/layout.h` has a `__VBCC__` branch), so **the stubs would not have to be written by hand** as in MUI. To be checked by building.
- The macros of `reaction_macros.h` (`LayoutObject`, `ButtonObject`, `End`...) expand to `NewObject(...)` with variable arguments: the plugin needs `NewObject` from `amiga.lib` or, better, a `NewObjectA` of its own with the trick of `mui_glue.c` (FD of `NewObjectA(classPtr,classID,tagList)(a0/a1/a2)` in `intuition_lib.fd`).
- Each class library has to be opened before creating objects: `window.class` needs `layout.gadget`. The exact file names (`gadgets/layout.gadget`, etc.) and the minimum version **(not confirmed: I look in the NDK examples or in your `SYS:Classes`)**. If any is missing, `MLG_OpenTagList` fails with a clear message and the program falls back to the MUI flavour.
- No tasks or callbacks of its own: the only functions called by the system would be the help `Hook`s, which are not needed in the first version.

## 7. Plan by steps (each one a version, not built or tested until the user does it)

1. **R1**: skeleton `reaction.mlplug` (`GetInfo`, `Open`/`Close`, `Message`) and Makefile rule. Tested by opening a notice.
2. **R2**: preferences editor.
3. **R3**: main window without covers (servers, applications as buttons, state, menu, Disconnect).
4. **R4**: covers (`bitmap.image`), quick preferences and adaptive grid.
5. GadTools afterwards, separately (no layout engine; a document of its own).

## 8. What I need you to decide

1. Do I start with R1 (notice) and R2 (editor), which are the safest, or directly with the main window?
2. Server cards with three lines: a multi-line button, or a three-column list if the button does not admit line breaks?
3. Must the ReAction flavour be **the same** as the MUI one from the start, or is a simpler first version admitted (a fixed list instead of a grid that adapts)?
4. Does the ReAction flavour replace MUI as the default when it is ready, or does MUI remain `auto` and ReAction is chosen by hand? (For now MUI.)

## 9. State in 0.1.194: main window

Decisions taken (the user asked for "the main one, with the same functions and as similar as possible to the MUI one; MUI stays the default"):

- **Priority -10** in `GetInfo` (MUI = 0): with `module.gui = auto` MUI wins. To try this flavour, set `module.gui = reaction` (it already shows in the suggestions of the Interface page).
- **No preferences editor yet**: `MLG_EditPrefsTagList` returns `MLERR_UNSUPPORTED`; the Preferences button of the ReAction flavour reaches the program, which reports it on the status line ("The preferences editor reported an error"). Until step R2, preferences are changed by going back to `module.gui = mui` or with `Moonlight SET`. `MLG_MessageTagList` is there (since 0.1.222 with ReAction's `requester.class`; without the class, Intuition's `EasyRequest`).
- **Libraries** (`OpenLibrary`, minimum version 44): `window.class`, `gadgets/layout.gadget` (with `page.gadget`), `gadgets/button.gadget`, `string.gadget`, `integer.gadget`, `chooser.gadget`, `virtual.gadget` and `images/label.image`. If any is missing, `MLG_OpenTagList` gives `MLERR_NODEVICE`. **The names with a folder (`gadgets/`, `images/`) have to be confirmed in the user's `SYS:Classes`.**
- **No `reaction_macros.h` or `<proto/button.h>` and company**: `ra_glue.c` opens each class and calls its `_GetClass()` (always at `-30`; `PAGE_GetClass` at `-60` and `RethinkLayout` at `-48` of `layout.gadget`, according to `inline/layout_protos.h`). The objects are created with `NewObjectA` and the variable-arguments trick of `mui_glue.c`.
- **Multi-line cards**: each card is a `button.gadget` with `GA_ToggleSelect` and, as an image (`GA_Image`), a `label.image` with several lines (`\n` separates lines; the first text is in bold with `LABEL_SoftStyle`). Answer to decision 2 of section 8.
- **List and grid with bars**: inside a `virtual.gadget`. They are rebuilt without closing the window with `LAYOUT_ModifyChild` + `CHILD_ReplaceObject` (the old child is released and the new one inherits the minimum sizes) and `RethinkLayout()` of the root; the views are a `page.gadget`.
- **Several windows, a single port** (`WINDOW_SharedPort`): main, "Server" and "About"; `next_event()` calls `WM_HANDLEINPUT` on each one that is open and translates to the same `ID_*` numbers as `mui_main.c`, so the loop of `ra_main_run` is MUI's.

Differences with the MUI window (for now):

| MUI | ReAction 0.1.194 |
|---|---|
| cover of each application (Guigfx.mcc, scaled) | since 0.1.197 `bitmap.image` with `IA_Scalable` 72x96 (it is stretched, it does not keep the proportion); without a PNG, only the name |
| chosen application card in bold | only pressed in (changing an image's text forces the card to be rebuilt) |
| grid that adapts to the width (minimum 3 per row) | **3 per row, fixed** |
| Balance bar between servers and applications | `CHILD_WeightBar` (the weight bar of the group itself) |
| window reopened in its position | the same (`WA_Left`/`WA_Top`) |

Doubts that are only solved by testing: (1) whether `button.gadget` releases the `label.image` of `GA_Image` when it is released (if it does not, each refresh loses a few hundred bytes per card); (2) whether `LABEL_Text` copies the text (the plugin keeps the texts in buffers of its own in case it does not); (3) the look and minimum size of the grid (`SRV_MIN_*`/`APP_MIN_*` of `ra_main.c`); (4) `WA_IDCMP` and the buttons' keyboard shortcuts; (5) that `layout.gadget` 47 admits `CHILD_ReplaceObject` with `LAYOUT_ModifyChild` in `OM_SET`.

**0.1.197:** cards of a fixed minimum size (`CARD_W`, `CARD_H`, `SRV_CARD_H` in `ra_main.c`) and covers. New class: `images/bitmap.image`.

## 0.1.208: editor tabs and fixed grid

- **Tabs** (`clicktab.gadget` with the `page.gadget` inside): they are made like the official example `NDK3.2/Examples/Page.c`: `CLICKTAB_Labels` with a list of nodes, `CLICKTAB_PageGroup`, `GA_RelVerify` and `LAYOUT_DeferLayout`. The nodes are requested with `AllocClickTabNodeA` and released with `FreeClickTabNode`; the positions come from `NDK3.2/FD/clicktab_lib.fd` (bias 30: `CLICKTAB_GetClass` -30, `AllocClickTabNodeA` -36, `FreeClickTabNode` -42, `SetClickTabNodeAttrsA` -48, `GetClickTabNodeAttrsA` -54). It had been said before that the order "is not in the NDK": it is, in `FD/` and `SFD/`; also `clib/clicktab_protos.h` and the examples `ClickTab.c`, `Page.c` and `Tabs.c`.
- **Application grid**: fixed again, 3 cards per row, like the minimum of MUI's; the fit to the width (`regrid`, `WMHI_NEWSIZE`) was removed, having been tried in 0.1.198 to 0.1.204.
- **Servers / applications split**: servers starts at the minimum (weights 1 and 99, with `CHILD_MinWidth`), as in MUI; the weight bar is still `CHILD_WeightBar`.
