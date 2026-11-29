# Plugin system: a single contract for all classes (proposal 0.3, 25.11.2026)

*[Versión en español](../SISTEMA_PLUGINS.md)*

Goal: that Video, Audio, Input, Pads, Interface and Network (new) behave the same towards the program. What changes between classes is **only their function table**; everything else (discovering, choosing, opening, measuring signals, processes, warning, closing, going back) is common.
State (25.11.2026, 0.3.2 step 1): **implemented, not built or tested**, only the contract's tags (`MLPA_*`, API 1.30, `include/moonlight/types.h`) and `PLG_OpenAll` (C3); no plugin uses them yet. The rest is a proposal: nothing else is implemented. What is marked [UNVERIFIED] I have not been able to check in the code or in the sources.

## 1. What is already common today (API_PLUGINS.md, checked)

- Common card `MLPlugInfo` (Size, Magic, ApiMajor/Minor, Kind, Name, Description, Priority) and the 5 common functions (GetInfo, OpenTagList, Close, GetAttr, SetAttrsTagList), 11 reserved positions, class starting at position 17.
- Discovery in 8 steps (section 3 of API_PLUGINS): list, open, card, check, measure table, note, choose, use. Until noting, the plugin does not touch hardware.
- **A single library skeleton** (`plugins/common/plugcore.c`, linked as it is by all the plugins): `Resident` card, `LibInit/Open/Close/Expunge` and jump table. Neptune does the same with its `classes/class_main.c` (section 6), so this is already at the level of what is documented.
- Common tag `MLPA_ErrorPtr`; open error `MLERR_NODEVICE` when a dependency is missing.
- Rule 7.5: no callbacks; the plugin does `Signal()` on a shared bit and the program collects with a call (`MLI_Poll`, video queue); whatever reserves signals heavily lives in a process of its own.
- Only added at the end; a plugin with a lower `MINOR` is still valid (section 4).

## 2. What is NOT common today (the gaps that make the system incoherent)

| Gap | Today | Consequence |
|---|---|---|
| Cost in signals | only measured from outside (`SigProbe`) | nobody knows who spends the main task's 16 |
| From which task it is called | each class says it separately (video: `Submit` from another task, always the same) | there is no uniform way to know |
| Choosing the plugin | prefs `MLPID_Module*` per class; the capability is asked by each class (`MLV_QueryCodec`, `MLA_GetCaps`) | the network would be a third different case |
| Priority of own processes | `PriorityFor` only gives explicit priority to `Audio*` and `Video*` threads; the rest inherit the creator's | a plugin with a process of its own inherits what it has not chosen |
| Warning about a problem | there is no channel; the program learns by call failures | the network needs to warn about loss (part B) |
| Going back | only `ML_SPLITRECV` in the network | no rule per class |

**Checked in `src/plugin.c` (`PLG_Open`, 25.11.2026):** today the program goes through `PROGDIR:Plugins`, calls only each one's `GetInfo`, keeps **one** (the named one, or the one with the highest `Priority`, and on a tie the one with the earlier name) and returns that. **It does not call `OpenTagList` to choose, nor try the next one if it fails.** The words `auto`, `off` and `none` are already reserved as names.
Consequence: C3's choice (try in order and let `OpenTagList` decide) is a **new change** in `PLG_Open`, not something that already exists; it has to be said so in 0.3.2.

## 3. The common contract (what 0.3 adds)

Six rules, the same for all classes. Each is added at the end (API 1.x).

**C1. Declared cost in signals.** Common attribute `MLPA_SigUsed` (signals reserved in the task that calls `Open`). The program keeps the budget (at least 2 free) and **warns before** starting (0.3.5: it warns and starts; it is not prevented, because with 1 free it still works). What the plugin declares is **only what its own code reserves**; what the libraries it opens spend is measured in the program (`SigProbe`/`SigFree`). A plugin that does not know it answers `MLERR_UNSUPPORTED` and is measured as today.

**C2. From which tasks it is called (decided 25.11.2026: defined by what the system documents).**
The system **has no general rule** about "which task may call a library"; what it documents are resources **tied to a task**:
- a signal reserved with `AllocSignal` "is only valid for the task that reserved it" and is released from that same task (`exec.doc`, AllocSignal and FreeSignal);
- `bsdsocket.library` ties its base **to the process that opens it** (`bsdsocket.doc`, OpenLibrary): "each client will have to reopen the library" and get its own base; sharing a base between processes is an **extension** (`SBTC_CAN_SHARE_LIBRARY_BASES`) with documented limits: `errno` becomes difficult and signal delivery only works for the process that configured it.

That is why the common attribute `MLPA_Threading` **does not invent categories: it says which of those ties the plugin has**. Four values:
- `OPENER`: the handler keeps something tied to the task that did `Open` (a signal, a message port, a library base). It is only called from that task. (Today: interface, input, pads; audio [UNVERIFIED].)
- `FIXED`: it is used by a single task, which may not be the one that opened, and always the same (today: video's `Submit`, its own rule says so).
- `PER_TASK`: any task may call it, but **each one registers** with an enter call and an exit call (in the network, `ThreadEnter`/`ThreadLeave`), because the plugin ties a base to each task, as `bsdsocket.library` asks by default. (New: `bsdsocket_unshared`.)
- `ANY`: any task at the same time, without registering; the plugin protects its state with semaphores and keeps nothing tied to a task. (New: `bsdsocket_shared`, with `errno` delivered by hook as `SBTC_ERROR_HOOK` documents.)

The program checks the rule before calling (in debugging) and does not have to guess it. If the attribute is missing, it is `OPENER` (the strictest). **What is mine and not the system's** is the list of four names; what is documented is the tie of each resource to its task.

**C3. Uniform choice.** Preference `module.<class>` = `auto` | name | `off`.
- `auto`: sorted by `Priority` (as today); the program calls `OpenTagList` in that order, **the first one that opens wins**, and `MLERR_NODEVICE` means "it is not for this machine or this stack: go on to the next". It is what Poseidon does with its classes (section 6). For the classes that today choose only with the card (video, audio, input, pads, interface) nothing visible changes: they still have a valid candidate; the change in `PLG_Open` is backward compatible.
- Rule of the classes: **a plugin only opens if it is SURE** that it is useful (Poseidon: "only claim what is understood"); if in doubt, `MLERR_NODEVICE`.
- `off` only exists in classes that keep their old path (network); it is not offered where there is none.
- The capability question (`MLV_QueryCodec`, `MLA_GetCaps`) stays with the class.

**C4. Own processes.** A plugin may have the processes it wants, but:
- it creates them in `Open` and ends them before returning from `Close` (already in force);
- **the program proposes the base and the plugin uses it or adjusts it**: common open tag `MLPA_TaskPri` (base priority of the plugin's processes) and `MLPA_TaskStack` (minimum stack). It is Poseidon's model (section 6): a global default value for the sub-processes and each one is raised or lowered if it needs. That way the stack profile (A.7) is decided in one place and not in each plugin. The recipe for starting, warning and stopping, with documented calls only, is in **5b**. A plugin may impose a documented **floor** of its own (Neptune: 10 for whatever feeds `input.device`); it is a minimum, never a cap. It is never inherited by accident (today `PriorityFor` only sets those of `Audio*`/`Video*`);
- a read-only common attribute `MLPA_TaskInfo` to record in the session log the name, priority and stack of each process of its own;
- the path of each element (packet, frame, sample) does not send **one message per element**: shared queue + `Signal()`, or a direct call from the thread that receives;
- it does not wait on or release the shared signal.

**C5. Problem warnings.** No callbacks (7.5): the plugin exposes its state with `GetAttr` and the program queries it on its round. Common attribute `MLPA_Health` (0 = fine, 1 = degraded, 2 = down) and, optionally, `MLPA_HealthText`. Warnings to the user keep coming out through the interface (`MLGA_Notice`, part B); the plugin never opens windows of its own.
The network will use it first (packet loss); the other classes adopt it if it is useful to them.
**Documented basis (decided 25.11.2026):** querying the state with a `GetAttr` is the way of the sources read: `AHIsub_GetAttr` returns driver data (`ahi_sub.doc`), `usbGetAttrs` allows "querying the classes and their state" (`neptune_class.doc`) and `intuition.library` has `GetAttr` (`intuition.doc`). The NDK also has the opposite way (BOOPSI warns with `OM_NOTIFY`), but it forces callbacks, which our rule 7.5 rules out. The only thing that is mine is the 0/1/2 values of `MLPA_Health`.

**C6. Safe life cycle.** Two rules, taken from AHI (section 6):
- An `OpenTagList` that fails **leaves nothing to release**: no processes, signals or open libraries; and the program does not call `Close` with a handler that was not opened.
- `Close` is safe if the plugin was already stopped or half-way. The own processes are ended before returning (already in force).

**Extension without growing the table (optional, to be decided).** Poseidon reduces its classes' interface to three vectors (`GetAttrs`, `SetAttrs`, `DoMethod`) and adds new methods without touching the table. Ours already has 11 reserved positions; one could be used as a common `ML?_DoMethod(handle, method, args)`. I do not propose it for 0.3 (there is no case that asks for it), I only leave it noted.

## 4. State of each class against the contract

| Class | C1 | C2 | C3 | C4 | C5 | C6 |
|---|---|---|---|---|---|---|
| Network (new) | from day one | `ANY` (shared) / `PER_TASK` (unshared) | `auto`/name/`off` | the receive threads call directly | yes | yes |
| Pads | declares | `OPENER` | already by name | own process planned | no | review |
| Video | declares | `OPENER` (corrected 27.11.2026: reading the code, `videocodec.library`'s signal belongs to the task that opens and the plugin's rule is to open, send and close from the same one) | already by name and codec | last to move | optional | review |
| Audio | declares | `OPENER` [UNVERIFIED: it has to be checked whether it keeps signals or ports] | already by name | measure first | no | review |
| Input | declares | `OPENER` | already by name | measure first | no | review |
| Interface | declares | `OPENER` | already by name | stays in the main task | no | review |

C6 "review" = check that `Open` leaves nothing half-done if it fails (not measured). "Declares" = the plugin answers `MLPA_SigUsed` and `MLPA_Threading`; it is a small change per plugin and does not change its behaviour.

## 5. How it is introduced (decided 25.11.2026: the same contract in ALL the plugins)

The user's criterion: **coherence with all the plugins**. It is applied like this:
1. **0.3.2** carries the common contract (C1–C6 in the headers and in the program) and the network as the first user.
2. **0.3.4 (new): all the existing plugins adopt the contract** in a single version: they declare `MLPA_SigUsed` and `MLPA_Threading` (with the value that fits, checked by reading their code), `Open` that fails leaves nothing (C6), and those that have processes of their own use the priority/stack proposed by the program (C4, recipe 5b). **Without changing their behaviour**: it is declaring and ordering, not moving work. Rollback: the attributes are optional; a plugin that does not declare is still valid.
3. **Where each job runs** (in the calling task or in a plugin process) follows **one same rule for all classes** (heavy signals or blocking, hand-over without one message per element, a measurement that does not get worse). That the rule is common does not mean all classes end up with processes of their own: **the latency per element is what decides**, and that is measured with the same script for all.

Going back on the contract: the new attributes are optional, so the new program with old plugins and the other way round is the normal case (API_PLUGINS.md section 4.3).

## 5b. Documented way to start, warn and stop a plugin process (only what the NDK 3.2 says)

Recipe for C4, using only calls with their autodoc on your disk (`NDK3.2\Autodocs`). What is not documented is said separately.

| Step | What is done | Where the NDK says it |
|---|---|---|
| Create the process | `CreateNewProc` with `NP_Entry`, `NP_Name`, `NP_Priority`, `NP_StackSize`. Default values: priority = the parent's, **stack 4000 bytes**, name "New Process". Priority and stack must always be set. | `dos.doc` CreateNewProc |
| Warn "I am ready" | The parent (the task that calls `Open`) does `AllocSignal(-1)`; the child does `Signal(parentTask, 1<<bit)`; the parent does `Wait(1<<bit)`. If the child warns before the parent waits, **the signal is remembered** and `Wait` returns at once: `Forbid` is not needed. | `exec.doc` AllocSignal, Signal ("if it is not waiting, the signals are remembered"), Wait |
| Not spending a signal permanently | The parent does `FreeSignal` **right on returning from `Wait`**, in the same task that reserved it. The signal costs 1 only during `Open`; in steady state it does not count in C1's budget. | `exec.doc` FreeSignal (it must be released from the task that reserved it) |
| Stop | `Signal(child, SIGBREAKF_CTRL_C)`; the child checks it with `SetSignal`/`Wait` and leaves. It is the convention the NDK itself uses in its examples and that datatypes require. | `exec.doc` (example of `SetSignal` with `SIGBREAKF_CTRL_C`), `datatypes.doc` |
| Know that it ended | What the program already uses (`PltJoinThread`, with a semaphore) is valid; also `NP_ExitCode`/`NP_ExitData` give a function that runs when the process dies. | `exec.doc` ObtainSemaphore, `dos.doc` CreateNewProc |
| Signal to a process from an interrupt | `Signal` is safe from interrupts. | `exec.doc` Signal |

**What is not documented, and therefore not used:**
- `SIGB_SINGLE` as a warning signal without reserving it (Neptune does it): the NDK does not describe it, it only says it is the same bit as `BLIT` (`exec/tasks.h`).
- **Passing a datum to the entry point** of `NP_Entry`: I have not found in `dos.doc` any parameter for that (`NP_Arguments` is a string and the documentation itself warns that in V36 it was broken). It has to be decided how the start-up structure is delivered to the child (for example, a pointer in the plugin's base protected by a semaphore, which the child copies as soon as it starts). **It is a design decision, not something the NDK prescribes; it is closed in D-14 reusing what already works in the program.**
- How long a process takes to be "ready" and how much stack is needed: the NDK does not say; it is measured.

**Licences of what was read.** Neptune is distributed under the AROS Public License 1.1 (its `LEGAL` file), DOpus 4 under GPL v2 or later, DOpus 5 under APL, and the NDK is development documentation. From Neptune, DOpus and AHI I only take design ideas: I do not copy code or text. The recipe above uses only system calls and is written from scratch.

## 6. How other Amiga programs do it (what their sources and documentation say)

Only what the text read says is collected; the reading is mine and may be incomplete. None of this copies code: they are design ideas.

| Source (where I read it) | What it documents | What I take |
|---|---|---|
| **AHI**, `Developer/docs/ahi_sub.doc` (your disk, `temp\AHI`) | An audio driver is a library with `AHIsub_*` functions. It states capability with **flags returned** in `AllocAudio` (mixing, timing, recording...). If it does not understand an attribute, it returns the **default value** that AHI passes to it. It sets its driver version equal to that of the newest function it uses. `FreeAudio` must be safe even if `AllocAudio` failed or was not called. For heavy work it creates its own task or interrupt and warns it with a signal: "do not mix inside a hardware interrupt". The mode numbers carry the hardware identifier handed out by the author. | C6 (life cycle); unknown attribute = a defined answer, never a failure; version = that of what is used; capability by flags (we already use it with `MLV_QueryCodec`) |
| **Poseidon / Neptune**, `docs/neptune_class.doc` and `neptune.library-architecture.md` (your disk, `temp\neptune-usb-stack`) | The classes are libraries. The stack **offers each device to the classes in priority order** (`UCCA_Priority`) and the class decides whether to claim it; it must only claim what it understands. The structures are private and accessed through `GetAttrs`/`SetAttrs`. Three-vector interface (`GetAttrs`, `SetAttrs`, `DoMethod`) to add methods without breaking. "A class should create **one sub-process per instance**." The sub-processes are born at a global default priority with a 32 KB stack and each one is adjusted (the relay one goes up to 21, others down to 0). Class version: "use 1; if the interface changes, the stack will ask for 2". | C3 (try in order, the plugin decides), C4 (priority and stack proposed by the program), the extension through `DoMethod` |
| **Neptune, the classes' code**, `classes/class_main.c`, `common.h`, `bootmouse/bootmouse.class.c` (your disk) | All the classes share **one skeleton** (`Resident` card with its own priority, `Open/Close/Expunge`, three vectors) parametrised at build time; `Expunge` may **refuse** ("not now") and it is asked again. The start of a sub-process is a **handshake**: the parent launches, waits for a signal from the child, and the child warns when it is ready; to stop, `CTRL_C` is sent to the child and its notice is waited for. The classes that feed `input.device` raise their task to **at least 10** because the DOS handlers are at 5 and `input.device` at 20; it is **a floor, not an imposition**: if the global value is higher, that one wins. The handshake uses `SIGB_SINGLE` and **reserves no signal with `AllocSignal`** (the code has the reservation commented out). | C4 with a floor of its own per plugin; start and stop handshake (see note). **Note:** neither `exec.doc` nor `dos.doc` of the NDK mention `SIGB_SINGLE`; the `exec/tasks.h` header only says it is the same bit as `BLIT` (bit 4). That it works for this on our machines **is not verified**; I do not adopt it until it is tested |
| **BOOPSI**, `NDK3.2/Autodocs/intuition.doc` (`MakeClass`) | Public classes need a name and attribute numbers **registered** before they are published. | Our `MLMK_*`, `MLPA_*` and those of each class stay in a single register (API_PLUGINS.md section 9 already says so); a range is reserved for third parties |
| **BOOPSI / datatypes**, `datatypes.doc` ("a subclass **must** pass the methods it does not know to its superclass") and `utility.doc` (`NextTagItem`: `TAG_IGNORE`/`TAG_SKIP` are skipped, `TAG_MORE` is chained) | What is unknown is ignored or passed on; not rejected. | We already comply with the tags; I leave it written as a rule for new attributes and calls |
| **Directory Opus 5**, `External Module Definition` and the SDK's `ipc.doc` (**only fragments from the web search**: the site did not let me open the whole pages) | The modules are `.module` libraries in `DOpus5:Modules`, with two mandatory entry points (one that runs and one that **identifies** the module and its functions). Opus goes through the drawer at start-up and calls each one's identification. The modules are launched as **IPC processes** and receive a pointer to the main IPC and a **return function** towards the program. There is a flag for the program to wait for the module to finish its start-up. | It confirms the scheme library + identification + own processes. It differs from us in **callbacks** (Opus uses them; we do not, API_PLUGINS.md 7.5); I leave it as it is and note that it exists |
| **Directory Opus 4**, GPL source (SourceForge SVN, r632, `diropus4-code-r632-dopus4-os3`; read `include/dopus/dopusmessage.h` and `DOpus_Disk/diskop.c` and `data.c`) | Its modules **are not libraries but separate programs** (`DOpus_Disk`, `DOpus_Print`, `ConfigOpus`...). The program launches them with an operation letter and, optionally, `&portname`: the name of the main one's public message port. They open `dopus.library` asking for a minimum version (18) and, if it is missing, they simply end. They ask the main one for data with **one message per request** (`DOpusMessage`: command number + pointer to data): they create a temporary reply port, send (with `FindPort` and `PutMsg` inside `Forbid`/`Permit`) and wait for the reply. There are only five commands (`GETVIS`, `UPDATEDRIVE`, `GETNEXTFILE`, `UNSELECTFILE`, `GETPRINTDIR`) and five for the configuration. **Without a main one** (no port) the module carries on with default values and takes them from the public screen. | C6 (what fails, fails without hanging the rest) and the idea of **default values when the main one does not answer**; it confirms that messages between processes are used for **rare commands, not per element**, which is our A.6 rule. It does not change the contract |

**Licences.** DOpus 4: the header of its files says GPL version 2 "or any later version"; DOpus 5 was published with the Amiga APL (BlitterStudio's web calls it "APL 1.1"), which **is not GPL**. Here only design ideas are taken, not code. The project still has its licence pending (D-5 of NOTAS) and `moonlight-common-c` is GPL-3.0; I do not mix text or code from those sources.

**What I have NOT read on your disk** (in case you want me to look): the AmigaOS 3.1 source code (`3.1src\os-source`), Picasso96 (`Picasso96Develop`, `.card` drivers), MUI/MCC (classes with their own life cycle), `AmiSSL` and the rest of Neptune's classes (of the code I only read the skeleton, `common.h` and `bootmouse`).

### What changes in the proposal because of having read it
1. C3: goes from "assumption" to "change of `PLG_Open`", with Poseidon's model as backing.
2. C4: the priority and the stack are **proposed by the program** (`MLPA_TaskPri`, `MLPA_TaskStack`), like Poseidon, so that A.7's stack profile lives in one place.
3. C6 new: AHI's life cycle.
4. Unknown attribute = a defined answer (AHI returns the default value): today we return `MLERR_UNSUPPORTED`, which is equivalent as long as the program treats it as "no data", not as a failure.

## 7. Decisions (25.11.2026)

| No. | Decision | State |
|---|---|---|
| D-10 | C2: four values (`OPENER`, `FIXED`, `PER_TASK`, `ANY`) defined by the tie of resources to tasks that the system documents | **closed** (at the user's request: faithful to the system) |
| D-11 | C4: the program proposes priority and stack; the plugin uses them or imposes a documented floor of its own | **closed** (yes) |
| D-12 | C5: state by `GetAttr` (`MLPA_Health`) | **closed** (with a documented basis in AHI, Poseidon and Intuition) |
| D-13 | Coherence with all the plugins: same contract in all (0.3.4); where each job runs, same rule and measurement | **closed** |
| D-14 | How the start-up structure is delivered to a process (5b): **the same mechanism the program already uses in `PltCreateThread` (`src/plat/plat_thread.c`)**: start-up semaphore, "pending" structure in a variable that the child copies on starting, notice with the signal the parent reserved and releases on returning from `Wait`. That mechanism has been in use on the Amiga in all the versions with threads. In the plugins **a single copy** is put in `plugins/common` (next to `plugcore.c`), the same for all | **closed** (25.11.2026), with the conditions below |

Conditions of D-14 (what is not safe by itself):
1. **The child warns on every path**, also if it fails to start; if not, the parent waits forever. A child that hangs before warning cannot be avoided; all that can be done is to reduce what it does before warning to copying and warning.
2. **The child never takes the start-up semaphore** (the parent holds it until the notice): if it took it, mutual deadlock.
3. **If the parent's `AllocSignal` gives -1** (the task has no free signals), `Open` fails with a clear error and leaves nothing.
4. **What is not tested here:** it has to be built and tested on the Amiga; it is not built in the sandbox.
5. `NP_NotifyOnDeath` and `NP_Synchronous` are not used: the NDK 3.2's `dostags.h` says they **do not work yet**. Nor is there a tag for delivering data to the entry point (there is no equivalent of `NP_EntryData`); I looked in `dostags.h`.

## 0.3.5 (27.11.2026): state of the contract in the existing plugins

All the plugins answer `MLPA_Threading` (`OPENER`). They also answer `MLPA_SigUsed`: audio 1 (the device's port), `gip` **1 per open pad**, `lowlevel` 0, input 0 or 1 (1 with the mouse captured), video (`videocodec` and `videocodecwin`) 2 of their own. The interface plugins do not declare `MLPA_SigUsed` (not measured).
