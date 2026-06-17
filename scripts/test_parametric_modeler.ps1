# Test script for parametric modeler crash fixes
# Tests the scenarios that previously caused crashes

Write-Host "=== Parametric Modeler Crash Fix Test ===" -ForegroundColor Cyan
Write-Host ""

$exePath = ".\build\BlueprintTakeoff.exe"
if (-not (Test-Path $exePath)) {
    Write-Host "ERROR: BlueprintTakeoff.exe not found at $exePath" -ForegroundColor Red
    exit 1
}

Write-Host "Found executable: $exePath" -ForegroundColor Green
Write-Host ""
Write-Host "Test Scenarios:" -ForegroundColor Yellow
Write-Host "1. Open the application" -ForegroundColor White
Write-Host "2. Go to Tools → Parametric Modeling..." -ForegroundColor White
Write-Host "3. Try clicking 'Generate' button multiple times quickly" -ForegroundColor White
Write-Host "4. Try closing the window while generation is running" -ForegroundColor White
Write-Host "5. Try starting a new generation while one is already running" -ForegroundColor White
Write-Host ""
Write-Host "Expected behavior:" -ForegroundColor Yellow
Write-Host "- No crashes when clicking Generate multiple times" -ForegroundColor Green
Write-Host "- No crashes when closing window during generation" -ForegroundColor Green
Write-Host "- Old processes are properly cleaned up" -ForegroundColor Green
Write-Host "- Error messages shown if modeler.exe is missing" -ForegroundColor Green
Write-Host ""
Write-Host "Starting application..." -ForegroundColor Cyan
Write-Host ""

# Start the application
Start-Process -FilePath $exePath -WorkingDirectory (Split-Path $exePath -Parent)

Write-Host "Application started. Please perform the test scenarios above." -ForegroundColor Green
Write-Host "Press any key to exit this script (the application will continue running)..." -ForegroundColor Yellow
$null = $Host.UI.RawUI.ReadKey("NoEcho,IncludeKeyDown")

