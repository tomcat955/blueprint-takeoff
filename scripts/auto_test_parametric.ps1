# Automated test for parametric modeler crash fix
# This script builds, runs, and monitors for crashes

param(
    [switch]$SkipBuild,
    [int]$TimeoutSeconds = 30
)

$ErrorActionPreference = "Stop"

Write-Host "=== Parametric Modeler Automated Crash Test ===" -ForegroundColor Cyan
Write-Host ""

$ProjectRoot = Split-Path $PSScriptRoot -Parent
$BuildDir = Join-Path $ProjectRoot "build"
$ExePath = Join-Path $BuildDir "BlueprintTakeoff.exe"
$CrashLogDir = "C:\Users\User\AppData\Roaming\Blueprint Tools\Blueprint Takeoff\logs"
$CrashLog = Join-Path $CrashLogDir "crash.log"
$DumpsDir = "C:\Users\User\AppData\Roaming\Blueprint Tools\Blueprint Takeoff\dumps"

# Step 1: Build
if (-not $SkipBuild) {
    Write-Host "[1/4] Building project..." -ForegroundColor Yellow
    Push-Location $BuildDir
    try {
        $buildOutput = cmake --build . --config Release 2>&1
        if ($LASTEXITCODE -ne 0) {
            Write-Host "BUILD FAILED!" -ForegroundColor Red
            Write-Host $buildOutput
            exit 1
        }
        Write-Host "Build successful!" -ForegroundColor Green
    } finally {
        Pop-Location
    }
} else {
    Write-Host "[1/4] Skipping build (--SkipBuild specified)" -ForegroundColor Gray
}

# Step 2: Record pre-test state
Write-Host ""
Write-Host "[2/4] Recording pre-test crash log state..." -ForegroundColor Yellow

$preDumpCount = 0
if (Test-Path $DumpsDir) {
    $preDumpCount = (Get-ChildItem $DumpsDir -Filter "*.dmp" -ErrorAction SilentlyContinue).Count
}

$preCrashLogSize = 0
if (Test-Path $CrashLog) {
    $preCrashLogSize = (Get-Item $CrashLog).Length
}

Write-Host "  Pre-test dump count: $preDumpCount" -ForegroundColor Gray
Write-Host "  Pre-test crash log size: $preCrashLogSize bytes" -ForegroundColor Gray

# Step 3: Run the application
Write-Host ""
Write-Host "[3/4] Starting application (will monitor for $TimeoutSeconds seconds)..." -ForegroundColor Yellow

$process = Start-Process -FilePath $ExePath -WorkingDirectory $BuildDir -PassThru

$startTime = Get-Date
$crashed = $false
$exitCode = $null

# Monitor loop
while ((Get-Date) -lt $startTime.AddSeconds($TimeoutSeconds)) {
    Start-Sleep -Milliseconds 500
    
    # Check if process is still running
    if ($process.HasExited) {
        $exitCode = $process.ExitCode
        
        # Check for crash exit code (0xC0000005 = 3221225477)
        if ($exitCode -eq 3221225477 -or $exitCode -eq -1073741819) {
            $crashed = $true
            Write-Host ""
            Write-Host "*** CRASH DETECTED! ***" -ForegroundColor Red
            Write-Host "Exit code: $exitCode (0x$("{0:X8}" -f $exitCode))" -ForegroundColor Red
        } elseif ($exitCode -ne 0) {
            Write-Host ""
            Write-Host "*** Process exited with code $exitCode ***" -ForegroundColor Yellow
        }
        break
    }
    
    # Show heartbeat
    $elapsed = [int]((Get-Date) - $startTime).TotalSeconds
    Write-Host "`r  Running... $elapsed/$TimeoutSeconds seconds" -NoNewline -ForegroundColor Gray
}

Write-Host ""

# Step 4: Analyze results
Write-Host ""
Write-Host "[4/4] Analyzing results..." -ForegroundColor Yellow

# Check for new dumps
$postDumpCount = 0
if (Test-Path $DumpsDir) {
    $postDumpCount = (Get-ChildItem $DumpsDir -Filter "*.dmp" -ErrorAction SilentlyContinue).Count
}

$newDumps = $postDumpCount - $preDumpCount

# Check for new crash log entries
$postCrashLogSize = 0
if (Test-Path $CrashLog) {
    $postCrashLogSize = (Get-Item $CrashLog).Length
}

$newCrashLogBytes = $postCrashLogSize - $preCrashLogSize

# Kill process if still running
if (-not $process.HasExited) {
    Write-Host "  Stopping application..." -ForegroundColor Gray
    Stop-Process -Id $process.Id -Force -ErrorAction SilentlyContinue
    Start-Sleep -Seconds 1
}

# Report results
Write-Host ""
Write-Host "=== TEST RESULTS ===" -ForegroundColor Cyan

if ($crashed) {
    Write-Host "FAILED: Application crashed!" -ForegroundColor Red
    Write-Host ""
    
    # Show crash log tail
    if ($newCrashLogBytes -gt 0) {
        Write-Host "Recent crash log entries:" -ForegroundColor Yellow
        Get-Content $CrashLog -Tail 30
    }
    
    # Show new dump file
    if ($newDumps -gt 0) {
        $latestDump = Get-ChildItem $DumpsDir -Filter "*.dmp" | Sort-Object LastWriteTime -Descending | Select-Object -First 1
        Write-Host ""
        Write-Host "New crash dump: $($latestDump.FullName)" -ForegroundColor Yellow
        Write-Host "Use WinDbg or Visual Studio to analyze this dump file" -ForegroundColor Gray
    }
    
    exit 1
} else {
    Write-Host "PASSED: Application ran without crashing for $TimeoutSeconds seconds" -ForegroundColor Green
    
    if ($newDumps -gt 0) {
        Write-Host "  WARNING: $newDumps new dump file(s) found (may be from previous runs)" -ForegroundColor Yellow
    }
    
    exit 0
}

