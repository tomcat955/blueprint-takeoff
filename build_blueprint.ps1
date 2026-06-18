# Build BlueprintTakeoff with the aqt-installed Qt 6.10.1 + MinGW 13.1.0 toolchain,
# using the Ninja generator (avoids the MinGW-Makefiles / sh.exe-in-PATH breakage).
$ErrorActionPreference = 'Stop'

$qt    = 'C:\Qt\6.10.1\mingw_64'
$mingw = 'C:\Qt\Tools\mingw1310_64'
$cmake = 'C:\Users\thirt\AppData\Local\Programs\Python\Python312\Lib\site-packages\cmake\data\bin\cmake.exe'
$ninja = 'C:\Users\thirt\AppData\Local\Programs\Python\Python312\Scripts\ninja.exe'
$src   = 'C:\Users\thirt\quoting'
$build = "$src\build"
$deploy = 'C:\Users\thirt\BlueprintTakeoff'

# mingw + Qt on PATH (compilers, windeployqt, runtime DLLs)
$env:PATH = "$mingw\bin;$qt\bin;" + $env:PATH

Write-Output "=== CONFIGURE ==="
& $cmake -S $src -B $build -G Ninja `
    -D CMAKE_MAKE_PROGRAM="$ninja" `
    -D CMAKE_BUILD_TYPE=Release `
    -D CMAKE_C_COMPILER="$mingw\bin\gcc.exe" `
    -D CMAKE_CXX_COMPILER="$mingw\bin\g++.exe" `
    -D CMAKE_PREFIX_PATH="$qt"
if ($LASTEXITCODE -ne 0) { throw "CONFIGURE FAILED ($LASTEXITCODE)" }

Write-Output "=== BUILD ==="
& $cmake --build $build --target BlueprintTakeoff -j
if ($LASTEXITCODE -ne 0) { throw "BUILD FAILED ($LASTEXITCODE)" }

Write-Output "=== DEPLOY ==="
$exe = "$build\BlueprintTakeoff.exe"
if (!(Test-Path $exe)) { throw "exe not produced at $exe" }
Copy-Item $exe "$deploy\BlueprintTakeoff.exe" -Force
Write-Output ("Copied new exe -> $deploy\BlueprintTakeoff.exe  (" + [int]((Get-Item $exe).Length/1MB) + " MB)")
Write-Output "BUILD OK"
