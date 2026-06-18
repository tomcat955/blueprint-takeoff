# Package BlueprintTakeoff into a clean, self-contained bundle + portable zip.
# Ships exactly the known-good runtime folder the app runs from, minus personal
# job files (*.takeoff.db) and logs. windeployqt is re-run as a safety net to
# guarantee every Qt plugin dependency is present.
$ErrorActionPreference = 'Stop'

$qt      = 'C:\Qt\6.10.1\mingw_64'
$mingw   = 'C:\Qt\Tools\mingw1310_64'
$src     = 'C:\Users\thirt\quoting'
$runtime = 'C:\Users\thirt\BlueprintTakeoff'   # the live, working install
$version = '2.0'

$dist  = "$src\dist"
$stage = "$dist\BlueprintTakeoff"

$env:PATH = "$qt\bin;$mingw\bin;" + $env:PATH

Write-Output "=== STAGE (clean copy of runtime) ==="
if (Test-Path $stage) { Remove-Item $stage -Recurse -Force }
New-Item -ItemType Directory -Force -Path $stage | Out-Null
Copy-Item "$runtime\*" $stage -Recurse -Force

# Strip personal data + logs that live alongside the exe.
Get-ChildItem $stage -Recurse -Include *.takeoff.db,*.takeoff.json,*.log | Remove-Item -Force
Write-Output "Staged to $stage"

Write-Output "=== windeployqt safety pass ==="
& "$qt\bin\windeployqt.exe" --release --compiler-runtime "$stage\BlueprintTakeoff.exe" | Out-Null
if ($LASTEXITCODE -ne 0) { throw "windeployqt failed ($LASTEXITCODE)" }

# pdfium is NOT a Qt dll, so windeployqt won't touch it; make sure it's present.
if (!(Test-Path "$stage\pdfium.dll")) { Copy-Item "$runtime\pdfium.dll" "$stage\pdfium.dll" -Force }

Write-Output "=== contents ==="
$top = Get-ChildItem $stage | Select-Object -ExpandProperty Name
Write-Output ($top -join "`n")
$size = [int]((Get-ChildItem $stage -Recurse | Measure-Object Length -Sum).Sum/1MB)
Write-Output "Bundle size: $size MB"

Write-Output "=== ZIP ==="
$zip = "$dist\BlueprintTakeoff-v$version-windows-x64.zip"
if (Test-Path $zip) { Remove-Item $zip -Force }
Compress-Archive -Path $stage -DestinationPath $zip -Force
Write-Output ("ZIP -> $zip  (" + [int]((Get-Item $zip).Length/1MB) + " MB)")
Write-Output "PACKAGE OK"
