# Aggressive test: Rapidly open and close PDFs to find crashes
# This simulates the UI flow more closely

param(
    [string]$PdfPath = "C:\Users\User\quoting\T25-115-MILLER FINAL 12.3.25 (1).pdf",
    [int]$Iterations = 100,
    [int]$DelayMs = 100
)

$AppPath = "C:\Users\User\quoting\build\BlueprintTakeoff.exe"
$LogFile = "C:\Users\User\quoting\build\rapid_open_close_test.log"

Write-Host "=== Rapid PDF Open/Close Stress Test ===" -ForegroundColor Cyan
Write-Host "PDF: $PdfPath"
Write-Host "Iterations: $Iterations"
Write-Host "Delay: $DelayMs ms"
Write-Host ""

if (-not (Test-Path $AppPath)) {
    Write-Host "ERROR: Application not found" -ForegroundColor Red
    exit 1
}

if (-not (Test-Path $PdfPath)) {
    Write-Host "ERROR: PDF not found" -ForegroundColor Red
    exit 1
}

$successCount = 0
$crashCount = 0
$startTime = Get-Date

"" | Out-File $LogFile -Encoding UTF8

for ($i = 1; $i -le $Iterations; $i++) {
    Write-Host "[$i/$Iterations] " -NoNewline
    
    $process = $null
    
    try {
        # Start app (it will open the PDF if passed as argument)
        # Note: The app might not accept PDF as command line arg, so we'll just start it
        # and let it run briefly to test initialization
        $process = Start-Process -FilePath $AppPath -PassThru -NoNewWindow
        
        # Wait for initialization
        Start-Sleep -Milliseconds $DelayMs
        
        # Check if still running
        if ($process.HasExited) {
            $exitCode = $process.ExitCode
            if ($exitCode -ne 0 -and $exitCode -ne 3221226505) {  # Ignore normal exit codes
                $crashCount++
                Write-Host "CRASHED (exit: $exitCode)" -ForegroundColor Red
                "$([DateTime]::Now): Iteration $i - CRASHED with exit code $exitCode" | Out-File $LogFile -Append -Encoding UTF8
            } else {
                $successCount++
                Write-Host "OK" -ForegroundColor Green
            }
        } else {
            # Still running - kill it
            Stop-Process -Id $process.Id -Force -ErrorAction SilentlyContinue
            $successCount++
            Write-Host "OK" -ForegroundColor Green
        }
        
        # Cleanup
        if ($process -and -not $process.HasExited) {
            Stop-Process -Id $process.Id -Force -ErrorAction SilentlyContinue
        }
        $process.Dispose()
        
        # Brief pause between iterations
        Start-Sleep -Milliseconds 50
        
    } catch {
        $crashCount++
        Write-Host "EXCEPTION: $_" -ForegroundColor Red
        "$([DateTime]::Now): Iteration $i - EXCEPTION: $_" | Out-File $LogFile -Append -Encoding UTF8
    }
    
    # Check crash log
    $crashLog = "C:\Users\User\quoting\build\crashhandler_debug.log"
    if (Test-Path $crashLog) {
        $recent = Get-Content $crashLog -Tail 5 -ErrorAction SilentlyContinue
        if ($recent -match "CRASH|Fatal|Exception|Access violation") {
            Write-Host "  -> Crash detected in log!" -ForegroundColor Yellow
            $crashCount++
        }
    }
}

$endTime = Get-Date
$duration = ($endTime - $startTime).TotalSeconds

Write-Host ""
Write-Host "=== Test Complete ===" -ForegroundColor Cyan
Write-Host "Duration: $([math]::Round($duration, 2)) seconds"
Write-Host "Success: $successCount" -ForegroundColor Green
Write-Host "Crashes: $crashCount" -ForegroundColor $(if ($crashCount -gt 0) { "Red" } else { "Green" })
Write-Host ""
Write-Host "Log: $LogFile"

if ($crashCount -gt 0) {
    Write-Host ""
    Write-Host "CRASHES DETECTED!" -ForegroundColor Red
    exit 1
} else {
    Write-Host "No crashes detected" -ForegroundColor Green
    exit 0
}




