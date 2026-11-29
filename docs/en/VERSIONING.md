# Versioning

Document version: 0.1.2 (16.11.2026). *[Versión en español](../VERSIONADO.md)*

---

## 1. Numbering

`MAJOR.MINOR.PATCH`. The first one is 0.1; then 0.1.1, 0.1.2, 0.1.3...

- **Every change is a new version**, even if it is a one-line fix or only documentation. A version that has been delivered is not touched up.
- The **patch** goes up one at a time with every change.
- The **minor** goes up when a stage of the plan is closed, and the user decides it. The previous series stays frozen.
- The **major** becomes 1 when the program does a complete, stable flow.

## 2. One folder per version

```
Moonlight-Amiga/
  doc/        third-party material: not touched
  0.1/        this version, complete
  0.1.1/      the next one, complete
  ...
```

- The folder of a version is the **complete tree of sources and documentation**, not only what changed.
- A new version is created by copying the previous one **without binaries**: no executables, libraries, `.o`, `build/`, `release/` or build logs. That way an old binary is not tested by mistake.
- A delivered folder is not modified. What the build generates inside it (`build/`, `release/`, `build.log`) does not count: it can be deleted and redone with `make -f Makefile.mk clean` and `release`.

## 3. What has to be touched in every version

The three must say the same:

1. `VERSION`: one line with the number.
2. `include/moonlight/version.h`: `ML_VERSION_MAJOR`, `ML_VERSION_MINOR`, `ML_VERSION_PATCH`, `ML_VERSION_STRING` and `ML_VERSION_DATE`. **All five**: from 0.1.198 to 0.1.304 `ML_VERSION_PATCH` stayed at 197 and the logs said "Moonlight 0.1.197" (fixed in 0.1.305).
3. `CHANGELOG.md`: a new entry at the very top.

In addition, when it applies:

4. The document in `docs/` that describes what changed, with its "Document version" line up to date.

## 4. Changelog format

```
## 0.1.1 (dd.mm.yyyy)

One sentence saying what the version brings.

### Added
### Changed
### Fixed
### Pending testing
```

Only the sections that have content. "Pending testing" lists what has been written and nobody has run yet on the Amiga; an entry leaves it when the user confirms the test.

## 5. Version of the libraries and plugins

AmigaOS has only two numbers per library:

| Project | `lib_Version` | `lib_Revision` |
|---|---|---|
| 0.1 | 1 | 0 |
| 0.1.2 | 1 | 2 |
| 0.2.0 | 2 | 0 |
| 1.0.0 | 100 | 0 |

`lib_Version = MAJOR x 100 + MINOR`, `lib_Revision = PATCH`. The macros `ML_LIB_VERSION` and `ML_LIB_REVISION` compute it. All the binaries of a version carry the same number.

The `$VER:` string of each binary is built with `ML_VERSTAG("name")`.

## 6. Version of the interfaces

It is separate from the project's:

- `ML_API_MAJOR` and `ML_API_MINOR` (in `moonlight/types.h`) are the version of the API between the program and its plugins. **They have nothing to do with the project version**: releasing a new version does not touch the API. `MINOR` goes up only when the API *adds* something; `MAJOR` only if something were to break, and that is not expected. The rules and the history are in [PLUGIN_API.md](PLUGIN_API.md).
- The format of the preferences file carries no number: it is forward and backward compatible by construction (see PREFERENCES.md).

## 7. Git

The folders per version are the history that counts. Whoever also wants a repository can create it in `Moonlight-Amiga/` and tag every version (`v0.1`, `v0.1.1`); each version's `.gitignore` already excludes the binaries.
