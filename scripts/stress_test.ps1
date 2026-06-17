# Comprehensive Stress Test & Performance Analysis Script
# Usage: .\scripts\stress_test.ps1 [-pdfPath "path\to\pdf.pdf"] [-duration 60]

param(
    [Parameter(Mandatory=$false)]
    [string]$pdfPath = "",
    
    [Parameter(Mandatory=$false)]
    [int]$duration = 60,
    
    [Parameter(Mandatory=$false)]
    [switch]$skipBenchmark = $false,
    
    [Parameter(Mandatory=$false)]
    [switch]$fullSuite = $false
)

$exePath = ".\build\BlueprintTakeoff.exe"

if (-not (Test-Path $exePath)) {
    Write-Host "ERROR: Executable not found at $exePath" -ForegroundColor Red
    Write-Host "Run: cmake --build build --config Release" -ForegroundColor Yellow
    exit 1
}

# Find a test PDF if not specified
if ([string]::IsNullOrEmpty($pdfPath)) {
    $testPdfs = Get-ChildItem -Path "." -Filter "*.pdf" -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($testPdfs) {
        $pdfPath = $testPdfs.FullName
        Write-Host "Using PDF: $pdfPath" -ForegroundColor Cyan
    } else {
        Write-Host "ERROR: No PDF files found. Specify -pdfPath" -ForegroundColor Red
        exit 1
    }
}

if (-not (Test-Path $pdfPath)) {
    Write-Host "ERROR: PDF not found at $pdfPath" -ForegroundColor Red
    exit 1
}

$timestamp = Get-Date -Format "yyyy-MM-dd_HH-mm-ss"
$reportDir = "test_reports"
if (-not (Test-Path $reportDir)) {
    New-Item -ItemType Directory -Path $reportDir | Out-Null
}

Write-Host ""
Write-Host "=================================================================" -ForegroundColor Cyan
Write-Host "         BLUEPRINT TAKEOFF STRESS TEST SUITE                    " -ForegroundColor Cyan
Write-Host "=================================================================" -ForegroundColor Cyan
Write-Host ""
Write-Host "  PDF:       $pdfPath"
Write-Host "  Duration:  $duration seconds"
Write-Host "  Timestamp: $timestamp"
Write-Host ""

$results = @{
    timestamp = $timestamp
    pdfPath = $pdfPath
    tests = @()
}

# ===========================================================================
# TEST 1: Performance Benchmark
# ===========================================================================
if (-not $skipBenchmark) {
    Write-Host "=================================================================" -ForegroundColor Yellow
    Write-Host "  TEST 1: Performance Benchmark - 5 iterations" -ForegroundColor Yellow
    Write-Host "=================================================================" -ForegroundColor Yellow
    
    $benchStart = Get-Date
    & $exePath --benchmark "$pdfPath" --benchmark-iterations 5 2>&1 | Out-Null
    $benchDuration = (Get-Date) - $benchStart
    
    if (Test-Path "benchmark_report.json") {
        $benchReport = Get-Content "benchmark_report.json" | ConvertFrom-Json
        
        Write-Host ""
        Write-Host "  Results:" -ForegroundColor Green
        foreach ($result in $benchReport.results) {
            $status = "[OK]"
            $color = "Yellow"
            if ($result.avgMs -lt 100) { 
                $status = "[FAST]"
                $color = "Green"
            } elseif ($result.avgMs -gt 300) { 
                $status = "[SLOW]"
                $color = "Red"
            }
            $opName = $result.operation.PadRight(30)
            Write-Host "    $opName avg: $([math]::Round($result.avgMs, 1)) ms  $status" -ForegroundColor $color
        }
        Write-Host ""
        Write-Host "  Overall Score: $([math]::Round($benchReport.overallScore, 1)) / 100"
        
        # Copy report
        Copy-Item "benchmark_report.json" "$reportDir\benchmark_$timestamp.json"
        
        $testStatus = "NEEDS_OPTIMIZATION"
        if ($benchReport.overallScore -ge 70) {
            $testStatus = "PASS"
        }
        
        $results.tests += @{
            name = "Performance Benchmark"
            score = $benchReport.overallScore
            duration = $benchDuration.TotalSeconds
            status = $testStatus
        }
    }
    Write-Host ""
}

# ===========================================================================
# TEST 2: Rotation Handling Test
# ===========================================================================
Write-Host "=================================================================" -ForegroundColor Yellow
Write-Host "  TEST 2: PDF Rotation Handling Test" -ForegroundColor Yellow
Write-Host "=================================================================" -ForegroundColor Yellow

$rotStart = Get-Date
$process = Start-Process -FilePath $exePath -ArgumentList "--test-rotation `"$pdfPath`"" -PassThru -NoNewWindow -Wait
$rotDuration = (Get-Date) - $rotStart
$rotStatus = "FAIL"
$rotColor = "Red"
if ($process.ExitCode -eq 0) {
    $rotStatus = "PASS"
    $rotColor = "Green"
}

Write-Host "  Status: $rotStatus (completed in $([math]::Round($rotDuration.TotalSeconds, 1))s)" -ForegroundColor $rotColor

$results.tests += @{
    name = "PDF Rotation Handling"
    duration = $rotDuration.TotalSeconds
    status = $rotStatus
    exitCode = $process.ExitCode
}
Write-Host ""

# ===========================================================================
# TEST 3: Chaos/Stress Tests (optional)
# ===========================================================================
if ($fullSuite) {
    Write-Host "=================================================================" -ForegroundColor Yellow
    Write-Host "  TEST 3: Chaos/Stress Tests - duration: $duration seconds" -ForegroundColor Yellow
    Write-Host "=================================================================" -ForegroundColor Yellow
    
    $chaosStart = Get-Date
    $process = Start-Process -FilePath $exePath -ArgumentList "--super-debug `"$pdfPath`" --focus stress --duration $duration" -PassThru -NoNewWindow -Wait
    $chaosDuration = (Get-Date) - $chaosStart
    $chaosStatus = "FAIL"
    $chaosColor = "Red"
    if ($process.ExitCode -eq 0) {
        $chaosStatus = "PASS"
        $chaosColor = "Green"
    }
    
    Write-Host "  Status: $chaosStatus (completed in $([math]::Round($chaosDuration.TotalSeconds, 1))s)" -ForegroundColor $chaosColor
    
    $results.tests += @{
        name = "Chaos/Stress Tests"
        duration = $chaosDuration.TotalSeconds
        status = $chaosStatus
        exitCode = $process.ExitCode
    }
    Write-Host ""
}

# ===========================================================================
# SUMMARY
# ===========================================================================
Write-Host ""
Write-Host "=================================================================" -ForegroundColor Cyan
Write-Host "                       TEST SUMMARY                             " -ForegroundColor Cyan
Write-Host "=================================================================" -ForegroundColor Cyan
Write-Host ""

$passCount = 0
$totalTests = $results.tests.Count

foreach ($test in $results.tests) {
    $icon = "X"
    $color = "Red"
    if ($test.status -eq "PASS") {
        $icon = "+"
        $color = "Green"
        $passCount++
    } elseif ($test.status -eq "NEEDS_OPTIMIZATION") {
        $icon = "!"
        $color = "Yellow"
        $passCount++
    }
    
    $scoreStr = ""
    if ($test.score) {
        $scoreStr = " (Score: $($test.score))"
    }
    Write-Host "  [$icon] $($test.name): $($test.status)$scoreStr" -ForegroundColor $color
}

Write-Host ""
$totalColor = "Yellow"
if ($passCount -eq $totalTests) {
    $totalColor = "Green"
}
Write-Host "  Total: $passCount / $totalTests tests passed" -ForegroundColor $totalColor

# Save summary
$results | ConvertTo-Json -Depth 10 | Out-File "$reportDir\summary_$timestamp.json"
Write-Host ""
Write-Host "  Reports saved to: $reportDir\" -ForegroundColor Gray
Write-Host ""

# Return exit code
$exitCode = 0
if ($passCount -ne $totalTests) {
    $exitCode = 1
}
exit $exitCode
