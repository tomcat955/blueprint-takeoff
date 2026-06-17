# Test script for parametric modeler window
# Opens the app and tests the parametric modeler feature

param(
    [int]$TimeoutSeconds = 20
)

Write-Host "=== Parametric Modeler Window Test ===" -ForegroundColor Cyan
Write-Host ""
Write-Host "This test will:" -ForegroundColor Yellow
Write-Host "  1. Start the application"
Write-Host "  2. Wait for you to open Tools > Parametric Modeling"
Write-Host "  3. Monitor for crashes"
Write-Host ""

$ProjectRoot = "C:\Users\User\quoting"
$BuildDir = Join-Path $ProjectRoot "build"
$ExePath = Join-Path $BuildDir "BlueprintTakeoff.exe"
$DumpsDir = "C:\Users\User\AppData\Roaming\Blueprint Tools\Blueprint Takeoff\dumps"
$CrashLog = "C:\Users\User\AppData\Roaming\Blueprint Tools\Blueprint Takeoff\logs\crash.log"

# Record pre-test state
$preDumpCount = 0
if (Test-Path $DumpsDir) {
    $preDumpCount = (Get-ChildItem $DumpsDir -Filter "*.dmp" -ErrorAction SilentlyContinue).Count
}

# Start the app
Write-Host "Starting application..." -ForegroundColor Green
$process = Start-Process -FilePath $ExePath -WorkingDirectory $BuildDir -PassThru

Write-Host ""
Write-Host "Application started (PID: $($process.Id))" -ForegroundColor Green
Write-Host ""
Write-Host ">>> NOW: Go to Tools > Parametric Modeling... <<<" -ForegroundColor Yellow -BackgroundColor DarkBlue
Write-Host ""

$crashed = $false
$startTime = Get-Date

# Monitor for crashes
while ((Get-Date) -lt $startTime.AddSeconds($TimeoutSeconds)) {
    if ($process.HasExited) {
        $exitCode = $process.ExitCode
        if ($exitCode -eq 3221225477 -or $exitCode -eq -1073741819) {
            $crashed = $true
            Write-Host ""
            Write-Host "*** CRASH DETECTED! ***" -ForegroundColor Red
            Write-Host "Exit code: $exitCode (0x$("{0:X8}" -f $exitCode))" -ForegroundColor Red
            
            # Show crash log
            Write-Host ""
            Write-Host "Last 20 lines of crash log:" -ForegroundColor Yellow
            Get-Content $CrashLog -Tail 20
        }
        break
    }
    
    $elapsed = [int]((Get-Date) - $startTime).TotalSeconds
    $remaining = $TimeoutSeconds - $elapsed
    Write-Host "`r  Monitoring... $remaining seconds remaining. Press Ctrl+C to stop early." -NoNewline -ForegroundColor Gray
    Start-Sleep -Milliseconds 500
}

Write-Host ""
Write-Host ""

# Check for new dumps
$postDumpCount = 0
if (Test-Path $DumpsDir) {
    $postDumpCount = (Get-ChildItem $DumpsDir -Filter "*.dmp" -ErrorAction SilentlyContinue).Count
}
$newDumps = $postDumpCount - $preDumpCount

# Results
if ($crashed) {
    Write-Host "=== TEST FAILED ===" -ForegroundColor Red
    Write-Host "The parametric modeler crashed!" -ForegroundColor Red
    
    if ($newDumps -gt 0) {
        $latestDump = Get-ChildItem $DumpsDir -Filter "*.dmp" | Sort-Object LastWriteTime -Descending | Select-Object -First 1
        Write-Host ""
        Write-Host "Crash dump: $($latestDump.FullName)" -ForegroundColor Yellow
    }
    exit 1
} else {
    if (-not $process.HasExited) {
        Write-Host "=== TEST PASSED ===" -ForegroundColor Green
        Write-Host "No crashes detected during monitoring period." -ForegroundColor Green
        Write-Host ""
        Write-Host "The application is still running. You can continue testing manually." -ForegroundColor Gray
        Write-Host "Close the application when done." -ForegroundColor Gray
    } else {
        Write-Host "Application closed normally (exit code: $($process.ExitCode))" -ForegroundColor Green
    }
    exit 0
}

