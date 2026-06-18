# BlueprintTakeoff

A Windows desktop takeoff & estimating tool for steel fabrication. Load PDF
blueprints, measure linear / area / count items at scale, organize them into
assemblies, and roll the quantities up into a priced quote.

## Download & install

**Grab the latest build from the [Releases page](https://github.com/tomcat955/blueprint-takeoff/releases/latest).**

- **`BlueprintTakeoff-vX.Y-setup.exe`** — installer (Start Menu shortcut +
  uninstaller). Recommended for most people.
- **`BlueprintTakeoff-vX.Y-windows-x64.zip`** — portable; extract and run
  `BlueprintTakeoff.exe`, no admin needed.

Everything is bundled (Qt 6, PDFium, SQLite) — **no other software to install**.
Windows 10/11 64-bit. The build isn't code-signed, so SmartScreen may warn on
first run (More info → Run anyway).

## Building from source

See [SETUP.md](SETUP.md) for the full toolchain (Qt 6.10.1 + MinGW 13.1.0 +
CMake). In short:

```bash
git clone https://github.com/tomcat955/blueprint-takeoff.git quoting
cd quoting
# copy external/pdfium/ from the binary bundle (not committed — see SETUP.md)
powershell -File build_blueprint.ps1
```

To repackage installers/zips after a build, run `powershell -File
package_release.ps1`, then compile `installer\BlueprintTakeoff.iss` with Inno
Setup.

## Tech

C++ / Qt6 (Widgets, Sql, Concurrent, Svg), PDFium for PDF rendering, SQLite for
self-contained `*.takeoff.db` project files, CMake + MinGW.
