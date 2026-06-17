# Test: Create new project and add PDF to reproduce crash
# Uses the loadPdfForTest method which simulates the exact workflow

param(
    [string]$PdfPath = "C:\Users\User\quoting\T25-115-MILLER FINAL 12.3.25 (1).pdf",
    [int]$Iterations = 20
)

$AppPath = "C:\Users\User\quoting\build\BlueprintTakeoff.exe"
$LogFile = "C:\Users\User\quoting\build\new_project_pdf_test.log"
$TestDbPath = "C:\Users\User\quoting\build\test_crash_project.takeoff.db"

Write-Host "=== New Project + PDF Crash Test ===" -ForegroundColor Cyan
Write-Host "PDF: $PdfPath"
Write-Host "Iterations: $Iterations"
Write-Host ""

if (-not (Test-Path $AppPath)) {
    Write-Host "ERROR: Application not found" -ForegroundColor Red
    exit 1
}

if (-not (Test-Path $PdfPath)) {
    Write-Host "ERROR: PDF not found: $PdfPath" -ForegroundColor Red
    exit 1
}

# Clear any existing test database
if (Test-Path $TestDbPath) {
    Remove-Item $TestDbPath -Force -ErrorAction SilentlyContinue
}

$successCount = 0
$crashCount = 0
$startTime = Get-Date

"" | Out-File $LogFile -Encoding UTF8
"=== Test started at $(Get-Date) ===" | Out-File $LogFile -Append -Encoding UTF8
"PDF: $PdfPath" | Out-File $LogFile -Append -Encoding UTF8
"Iterations: $Iterations" | Out-File $LogFile -Append -Encoding UTF8
"" | Out-File $LogFile -Append -Encoding UTF8

for ($i = 1; $i -le $Iterations; $i++) {
    Write-Host "[$i/$Iterations] Creating project and adding PDF..." -NoNewline
    
    # Clear test database for clean start each iteration
    if (Test-Path $TestDbPath) {
        Remove-Item $TestDbPath -Force -ErrorAction SilentlyContinue
    }
    
    # Also clear any related files
    $dbDir = Split-Path $TestDbPath -Parent
    Get-ChildItem "$dbDir\test_crash_project*" -ErrorAction SilentlyContinue | Remove-Item -Force -ErrorAction SilentlyContinue
    
    $process = $null
    $crashed = $false
    $exitCode = 0
    
    try {
        # Start the application with a test that loads PDF
        # We'll use a custom test mode that creates project + loads PDF
        # For now, we'll just start it and monitor for crashes
        
        # Create a temporary script that will interact with the app
        # Actually, let's use the loadPdfForTest method via a custom test
        
        # Start app with test option that creates project and loads PDF
        $process = Start-Process -FilePath $AppPath -ArgumentList "--test-new-project-pdf", "`"$PdfPath`"" -PassThru -NoNewWindow -Wait
        
        $exitCode = $process.ExitCode
        
        if ($exitCode -ne 0) {
            $crashCount++
            $crashed = $true
            Write-Host " CRASHED (exit: $exitCode)" -ForegroundColor Red
            "$([DateTime]::Now): Iteration $i - CRASHED with exit code $exitCode" | Out-File $LogFile -Append -Encoding UTF8
        } else {
            $successCount++
            Write-Host " OK" -ForegroundColor Green
            "$([DateTime]::Now): Iteration $i - SUCCESS" | Out-File $LogFile -Append -Encoding UTF8
        }
        
        $process.Dispose()
        
    } catch {
        $crashCount++
        $crashed = $true
        Write-Host " EXCEPTION: $_" -ForegroundColor Red
        "$([DateTime]::Now): Iteration $i - EXCEPTION: $_" | Out-File $LogFile -Append -Encoding UTF8
    }
    
    # Check crash handler log for any crash indicators
    $crashLog = "C:\Users\User\quoting\build\crashhandler_debug.log"
    if (Test-Path $crashLog) {
        $recent = Get-Content $crashLog -Tail 20 -ErrorAction SilentlyContinue
        if ($recent -match "CRASH|Fatal|Exception|Access violation|SIGSEGV|Segmentation fault") {
            if (-not $crashed) {
                Write-Host "  -> Crash indicator in log!" -ForegroundColor Yellow
                $crashCount++
            }
            "Crash log excerpt:" | Out-File $LogFile -Append -Encoding UTF8
            $recent | Out-File $LogFile -Append -Encoding UTF8
        }
    }
    
    # Check runtime debug log
    $runtimeLog = "C:\Users\User\quoting\build\runtime_debug.log"
    if (Test-Path $runtimeLog) {
        $recent = Get-Content $runtimeLog -Tail 10 -ErrorAction SilentlyContinue
        if ($recent -match "FATAL|CRITICAL|ASSERT|Segmentation|Access violation") {
            if (-not $crashed) {
                Write-Host "  -> Error in runtime log!" -ForegroundColor Yellow
            }
            "Runtime log excerpt:" | Out-File $LogFile -Append -Encoding UTF8
            $recent | Out-File $LogFile -Append -Encoding UTF8
        }
    }
    
    # Brief pause between iterations
    Start-Sleep -Milliseconds 500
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
    Write-Host "CRASHES DETECTED! Check the log file for details." -ForegroundColor Red
    exit 1
} else {
    exit 0
}
