# BlueprintTakeoff — Home / New Machine Setup

This is what to install (and what to copy from USB) to get the project
building and running on a fresh Windows machine, identical to the original
dev box.

## What you need installed

| Tool | Version | Where | Notes |
|---|---|---|---|
| **Qt** | **6.10.1** (mingw_64) | `E:\Qt\6.10.1\mingw_64\` | Use the Qt online installer from https://www.qt.io/download-qt-installer. During install, pick Qt 6.10.1 → **MinGW 13.1.0 64-bit** under that version. The path can be anywhere but `E:\Qt\6.10.1\mingw_64` matches the original. |
| **MinGW** | **13.1.0 64-bit** | `E:\Qt\Tools\mingw1310_64\` | Bundled with the Qt installer — tick the "Developer and Designer Tools → MinGW 13.1.0 64-bit" component. |
| **CMake** | 3.16+ | any | Either tick `CMake` in the Qt installer's tools section, OR install from https://cmake.org/download/. The current dev box has it at `E:\Program Files\CMake\bin\cmake.exe`. |
| **Git** | latest | any | https://git-scm.com/download/win |

That's the full toolchain. No Visual Studio needed. No Python needed for the
build (the `analyze_*.py` scripts are optional analysis utilities, not
required for the app).

## Step 1 — Clone the repo

```bash
git clone https://github.com/xxhalflifexx-source/blueprint-takeoff.git quoting
cd quoting
```

## Step 2 — Drop the USB bits into the source tree

The repo intentionally **excludes** large binary externals so it stays under
GitHub's size limits. From the USB stick, copy these into the cloned repo:

| Copy from USB | Into |
|---|---|
| `external/pdfium/` | `quoting/external/pdfium/` |
| `aisc-shapes-v15-US.csv` (if missing in repo) | repo root |

After this, the repo has the same content as a fresh build environment on
the original PC.

## Step 3 — Build

Open **Command Prompt** (NOT PowerShell — PowerShell has historically broken
the MinGW CMake build for this project, per `BUILD_STATUS.md`):

```cmd
cd C:\path\to\quoting
"E:\Program Files\CMake\bin\cmake.exe" -S . -B build -G "MinGW Makefiles"
"E:\Program Files\CMake\bin\cmake.exe" --build build
```

(Or open `CMakeLists.txt` in Qt Creator and use Build → Build All — that's
the path of least resistance for ongoing dev.)

Output goes to `build/BlueprintTakeoff.exe` (~5 MB) with all the Qt DLLs
automatically copied next to it by Qt's `windeployqt`. Double-click the EXE
to run.

## Step 4 — Bring your work over

These are NOT in the repo (deliberately) and need to come via USB:

- **`*.takeoff.db` project files** — copy them anywhere (e.g.,
  `Documents\quoting-projects\`) and use File → Open Project inside the app
  to load them. Each DB is a self-contained SQLite job file.
- **`%APPDATA%\BlueprintTakeoff\`** — only exists if you've used Tools →
  Edit Price Book to override rates. Drop it into the same
  `%APPDATA%` location on the home PC and your customized rates are back.
  If the folder doesn't exist yet on the source machine, the app will
  re-seed industry defaults on first launch — no data loss.

## Troubleshooting

**"PDFium not found" during cmake configure** — `external/pdfium/` is empty.
You forgot to copy that folder from the USB.

**Build succeeds but `BlueprintTakeoff.exe` won't launch** — missing Qt DLLs
next to the EXE. Run `windeployqt build\BlueprintTakeoff.exe` from a Qt
prompt to copy them.

**"Permission denied" linking BlueprintTakeoff.exe** — the EXE is still
running from a previous launch. Close it (Task Manager → BlueprintTakeoff.exe)
and rebuild.

**OCCT linker errors** — OpenCASCADE is intentionally disabled in
`CMakeLists.txt` (the `if(FALSE AND ...)` block). The handrail 3D viewer is
`#ifdef HAS_OPENCASCADE`-guarded, so disabling it just no-ops those
features. To re-enable later, you need an OCCT build compiled with MinGW
(the bundled vc14 binaries are MSVC-only).

## Quick reference for current dev paths

The original dev box uses:
- Source: `E:\Users\User\quoting\`
- Qt: `E:\Qt\6.10.1\mingw_64\`
- MinGW: `E:\Qt\Tools\mingw1310_64\`
- CMake: `E:\Program Files\CMake\bin\cmake.exe`
- AppData: `C:\Users\<user>\AppData\Roaming\BlueprintTakeoff\`

Paths on the home PC don't have to match — only the **versions** do.
