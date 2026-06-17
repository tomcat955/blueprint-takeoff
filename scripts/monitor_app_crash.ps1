# Monitor application for crashes while user interacts with it
# This will watch the process and log any crashes

param(
    [string]$AppPath = "C:\Users\User\quoting\build\BlueprintTakeoff.exe",
    [int]$MonitorDurationSeconds = 300
)

$LogFile = "C:\Users\User\quoting\build\crash_monitor.log"
$CrashLog = "C:\Users\User\quoting\build\crashhandler_debug.log"

Write-Host "=== Application Crash Monitor ===" -ForegroundColor Cyan
Write-Host "Monitoring: $AppPath"
Write-Host "Duration: $MonitorDurationSeconds seconds"
Write-Host "Log: $LogFile"
Write-Host ""
Write-Host "Waiting for application to start..." -ForegroundColor Yellow
Write-Host ""

# Clear log
"" | Out-File $LogFile -Encoding UTF8
"=== Crash Monitor Started at $(Get-Date) ===" | Out-File $LogFile -Append -Encoding UTF8

$startTime = Get-Date
$endTime = $startTime.AddSeconds($MonitorDurationSeconds)
$process = $null
$lastAction = ""
$crashDetected = $false

# Wait for process to start
$waitStart = Get-Date
while ($null -eq $process -and (Get-Date) -lt $waitStart.AddSeconds(30)) {
    $process = Get-Process -Name "BlueprintTakeoff" -ErrorAction SilentlyContinue
    Start-Sleep -Milliseconds 500
}

if ($null -eq $process) {
    Write-Host "ERROR: Application not found. Make sure it's running." -ForegroundColor Red
    exit 1
}

Write-Host "Application detected! PID: $($process.Id)" -ForegroundColor Green
Write-Host "Monitoring for crashes..." -ForegroundColor Yellow
Write-Host ""

"Application started - PID: $($process.Id)" | Out-File $LogFile -Append -Encoding UTF8

# Monitor loop
while ((Get-Date) -lt $endTime -and -not $crashDetected) {
    # Check if process is still running
    $currentProcess = Get-Process -Id $process.Id -ErrorAction SilentlyContinue
    
    if ($null -eq $currentProcess) {
        # Process exited - check if it crashed
        $exitCode = $process.ExitCode
        $crashDetected = $true
        
        Write-Host ""
        Write-Host "*** PROCESS EXITED ***" -ForegroundColor Red
        Write-Host "Exit Code: $exitCode" -ForegroundColor $(if ($exitCode -ne 0) { "Red" } else { "Yellow" })
        
        $timestamp = Get-Date
        "=== CRASH DETECTED at $timestamp ===" | Out-File $LogFile -Append -Encoding UTF8
        "Exit Code: $exitCode" | Out-File $LogFile -Append -Encoding UTF8
        
        # Check crash handler log
        if (Test-Path $CrashLog) {
            Write-Host "Checking crash handler log..." -ForegroundColor Yellow
            $crashInfo = Get-Content $CrashLog -Tail 50 -ErrorAction SilentlyContinue
            if ($crashInfo) {
                $crashInfo | Out-File $LogFile -Append -Encoding UTF8
                Write-Host "Crash details written to log" -ForegroundColor Yellow
                
                # Look for last action
                $lastActionLine = $crashInfo | Select-String -Pattern "lastAction" | Select-Object -Last 1
                if ($lastActionLine) {
                    Write-Host "Last Action: $lastActionLine" -ForegroundColor Cyan
                }
            }
        }
        
        # Check for crash dump
        $dumps = Get-ChildItem "C:\Users\User\quoting\build" -Filter "*.dmp" -ErrorAction SilentlyContinue | 
                 Sort-Object LastWriteTime -Descending | Select-Object -First 1
        if ($dumps) {
            Write-Host "Crash dump found: $($dumps.Name)" -ForegroundColor Yellow
            "Crash dump: $($dumps.FullName)" | Out-File $LogFile -Append -Encoding UTF8
        }
        
        break
    }
    
    # Check crash handler log for new entries
    if (Test-Path $CrashLog) {
        $recent = Get-Content $CrashLog -Tail 5 -ErrorAction SilentlyContinue
        if ($recent -match "CRASH|Fatal|Exception|Access violation|SIGSEGV") {
            Write-Host "*** CRASH INDICATOR IN LOG ***" -ForegroundColor Red
            $recent | Out-File $LogFile -Append -Encoding UTF8
        }
    }
    
    # Update status every 5 seconds
    $elapsed = ((Get-Date) - $startTime).TotalSeconds
    if ([math]::Floor($elapsed) % 5 -eq 0) {
        Write-Host "Monitoring... ($([math]::Round($elapsed))s elapsed)" -NoNewline
        Write-Host "`r" -NoNewline
    }
    
    Start-Sleep -Milliseconds 1000
}

Write-Host ""
Write-Host ""

if ($crashDetected) {
    Write-Host "=== CRASH DETECTED ===" -ForegroundColor Red
    Write-Host "Check log file: $LogFile" -ForegroundColor Yellow
    Write-Host "Check crash handler: $CrashLog" -ForegroundColor Yellow
} else {
    Write-Host "=== Monitoring Complete ===" -ForegroundColor Green
    Write-Host "No crash detected during monitoring period" -ForegroundColor Green
    Write-Host "Log: $LogFile" -ForegroundColor Cyan
}

Write-Host ""




