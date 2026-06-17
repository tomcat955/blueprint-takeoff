# Test script to repeatedly open PDFs to find crashes
# Usage: .\test_repeated_pdf_open.ps1 [pdf-path] [iterations] [delay-ms]

param(
    [string]$PdfPath = "C:\Users\User\quoting\T25-115-MILLER FINAL 12.3.25 (1).pdf",
    [int]$Iterations = 50,
    [int]$DelayMs = 500
)

$AppPath = "C:\Users\User\quoting\build\BlueprintTakeoff.exe"
$LogFile = "C:\Users\User\quoting\build\repeated_open_test.log"

Write-Host "=== Repeated PDF Open Stress Test ===" -ForegroundColor Cyan
Write-Host "PDF: $PdfPath"
Write-Host "Iterations: $Iterations"
Write-Host "Delay: $DelayMs ms"
Write-Host "App: $AppPath"
Write-Host ""

if (-not (Test-Path $AppPath)) {
    Write-Host "ERROR: Application not found at $AppPath" -ForegroundColor Red
    exit 1
}

if (-not (Test-Path $PdfPath)) {
    Write-Host "ERROR: PDF not found at $PdfPath" -ForegroundColor Red
    exit 1
}

$successCount = 0
$crashCount = 0
$errorCount = 0
$startTime = Get-Date

# Clear log file
"" | Out-File $LogFile -Encoding UTF8

for ($i = 1; $i -le $Iterations; $i++) {
    Write-Host "[$i/$Iterations] Opening PDF..." -NoNewline
    
    $process = $null
    $crashed = $false
    
    try {
        # Start the application with the PDF as argument
        $process = Start-Process -FilePath $AppPath -ArgumentList "`"$PdfPath`"" -PassThru -NoNewWindow
        
        # Wait a bit for it to load
        Start-Sleep -Milliseconds $DelayMs
        
        # Check if process is still running
        if ($process.HasExited) {
            $exitCode = $process.ExitCode
            if ($exitCode -ne 0) {
                $crashCount++
                $crashed = $true
                Write-Host " CRASHED (exit code: $exitCode)" -ForegroundColor Red
                "$([DateTime]::Now): Iteration $i - CRASHED with exit code $exitCode" | Out-File $LogFile -Append -Encoding UTF8
            } else {
                $errorCount++
                Write-Host " EXITED (exit code: $exitCode)" -ForegroundColor Yellow
                "$([DateTime]::Now): Iteration $i - Exited with code $exitCode" | Out-File $LogFile -Append -Encoding UTF8
            }
        } else {
            # Process is still running, kill it and count as success
            Stop-Process -Id $process.Id -Force -ErrorAction SilentlyContinue
            $successCount++
            Write-Host " OK" -ForegroundColor Green
        }
        
        # Clean up
        if ($process -and -not $process.HasExited) {
            Stop-Process -Id $process.Id -Force -ErrorAction SilentlyContinue
        }
        $process.Dispose()
        
    } catch {
        $crashCount++
        $crashed = $true
        Write-Host " EXCEPTION: $_" -ForegroundColor Red
        "$([DateTime]::Now): Iteration $i - EXCEPTION: $_" | Out-File $LogFile -Append -Encoding UTF8
    }
    
    # If we crashed, wait a bit longer before next attempt
    if ($crashed) {
        Start-Sleep -Milliseconds ($DelayMs * 2)
    } else {
        Start-Sleep -Milliseconds 100
    }
    
    # Check crash handler log for details
    $crashLog = "C:\Users\User\quoting\build\crashhandler_debug.log"
    if (Test-Path $crashLog) {
        $lastCrash = Get-Content $crashLog -Tail 20 -ErrorAction SilentlyContinue
        if ($lastCrash -match "CRASH|ERROR|Exception") {
            Write-Host "  -> Crash detected in log" -ForegroundColor Yellow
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
Write-Host "Errors: $errorCount" -ForegroundColor $(if ($errorCount -gt 0) { "Yellow" } else { "Green" })
Write-Host ""
Write-Host "Log file: $LogFile"

if ($crashCount -gt 0) {
    Write-Host ""
    Write-Host "CRASHES DETECTED! Check the log file for details." -ForegroundColor Red
    Write-Host "Also check: C:\Users\User\quoting\build\crashhandler_debug.log" -ForegroundColor Yellow
    exit 1
} else {
    Write-Host "No crashes detected!" -ForegroundColor Green
    exit 0
}




