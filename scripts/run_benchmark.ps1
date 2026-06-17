# Performance Benchmark Script
# Usage: .\scripts\run_benchmark.ps1 -pdfPath "path\to\pdf.pdf" [-iterations 10]

param(
    [Parameter(Mandatory=$true)]
    [string]$pdfPath,
    
    [Parameter(Mandatory=$false)]
    [int]$iterations = 10
)

$exePath = ".\build\BlueprintTakeoff.exe"

if (-not (Test-Path $exePath)) {
    Write-Host "ERROR: Executable not found at $exePath" -ForegroundColor Red
    Write-Host "Run cmake --build build --config Release first" -ForegroundColor Yellow
    exit 1
}

if (-not (Test-Path $pdfPath)) {
    Write-Host "ERROR: PDF not found at $pdfPath" -ForegroundColor Red
    exit 1
}

Write-Host "===============================================" -ForegroundColor Cyan
Write-Host "Performance Benchmark" -ForegroundColor Cyan
Write-Host "===============================================" -ForegroundColor Cyan
Write-Host "PDF: $pdfPath"
Write-Host "Iterations: $iterations"
Write-Host ""

# Run benchmark
& $exePath --benchmark "$pdfPath" --benchmark-iterations $iterations

$reportPath = "benchmark_report.json"
if (Test-Path $reportPath) {
    Write-Host ""
    Write-Host "===============================================" -ForegroundColor Green
    Write-Host "Report saved to: $reportPath" -ForegroundColor Green
    Write-Host "===============================================" -ForegroundColor Green
    
    # Parse and display summary
    $report = Get-Content $reportPath | ConvertFrom-Json
    
    Write-Host ""
    Write-Host "SUMMARY:" -ForegroundColor Yellow
    Write-Host "  Overall Score: $($report.overallScore) / 100"
    Write-Host ""
    
    Write-Host "RESULTS:" -ForegroundColor Yellow
    foreach ($result in $report.results) {
        $op = $result.operation.PadRight(30)
        Write-Host ("  {0} avg: {1,8:N1} ms  min: {2,8:N1} ms  max: {3,8:N1} ms" -f $op, $result.avgMs, $result.minMs, $result.maxMs)
    }
    
    Write-Host ""
    Write-Host "SUGGESTIONS:" -ForegroundColor Yellow
    foreach ($suggestion in $report.suggestions) {
        Write-Host "  - $suggestion"
    }
}

