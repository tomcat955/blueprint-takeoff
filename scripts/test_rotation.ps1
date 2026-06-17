# Rotation Test Script
# Tests PDF page rotation detection and manual rotation controls

param(
    [Parameter(Mandatory=$true)]
    [string]$PdfPath
)

if (-not (Test-Path $PdfPath)) {
    Write-Host "ERROR: PDF file not found: $PdfPath" -ForegroundColor Red
    exit 1
}

Write-Host "=== Rotation Test ===" -ForegroundColor Cyan
Write-Host "PDF: $PdfPath" -ForegroundColor Cyan
Write-Host ""

# Build the application first
Write-Host "Building application..." -ForegroundColor Yellow
Set-Location "$PSScriptRoot\..\build"
$buildResult = cmake --build . --config Release 2>&1
if ($LASTEXITCODE -ne 0) {
    Write-Host "Build failed!" -ForegroundColor Red
    $buildResult | Select-String -Pattern "error|Error" | Select-Object -First 10
    exit 1
}

Write-Host "Build successful!" -ForegroundColor Green
Write-Host ""

# Run the rotation test
Write-Host "Running rotation test..." -ForegroundColor Yellow
Write-Host ""

$exePath = ".\BlueprintTakeoff.exe"
$testArgs = "--test-rotation", "`"$PdfPath`""

$process = Start-Process -FilePath $exePath -ArgumentList $testArgs -Wait -NoNewWindow -PassThru

Write-Host ""
Write-Host "Test completed with exit code: $($process.ExitCode)" -ForegroundColor $(if ($process.ExitCode -eq 0) { "Green" } else { "Red" })

exit $process.ExitCode




