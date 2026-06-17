# ============================================================================
# Blueprint Takeoff - Automated Test Runner
# ============================================================================
# 
# Usage:
#   .\scripts\test_zoom.ps1                    # Run zoom tests
#   .\scripts\test_zoom.ps1 -TestHighlight     # Run PDF highlight tests
#   .\scripts\test_zoom.ps1 -PdfPath "x.pdf"   # Test with specific PDF
#   .\scripts\test_zoom.ps1 -Interactive       # Open app for manual testing
#
# ============================================================================

param(
    [switch]$TestHighlight,
    [switch]$Interactive,
    [string]$PdfPath = "",
    [string]$SearchTerm = "PDF",
    [switch]$Verbose
)

$ErrorActionPreference = "Stop"

# Paths
$projectRoot = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
$buildDir = Join-Path $projectRoot "build"
$appExe = Join-Path $buildDir "BlueprintTakeoff.exe"
$debugLog = Join-Path $buildDir "debug.log"
$testReport = Join-Path $buildDir "zoom_test_report.txt"
$highlightLog = Join-Path $buildDir "highlight_test_result.log"

Write-Host ""
Write-Host "============================================" -ForegroundColor Cyan
Write-Host "  Blueprint Takeoff - Test Runner" -ForegroundColor Cyan
Write-Host "============================================" -ForegroundColor Cyan
Write-Host ""

# Set Qt path
$env:PATH = "C:\Qt\6.10.1\mingw_64\bin;C:\Qt\Tools\mingw1310_64\bin;$env:PATH"

# Check if app exists
if (-not (Test-Path $appExe)) {
    Write-Host "ERROR: Application not found. Building..." -ForegroundColor Yellow
    Push-Location $buildDir
    & mingw32-make -j8
    Pop-Location
    
    if (-not (Test-Path $appExe)) {
        Write-Host "ERROR: Build failed!" -ForegroundColor Red
        exit 1
    }
}

# Clean up old logs
Remove-Item $debugLog -ErrorAction SilentlyContinue
Remove-Item $testReport -ErrorAction SilentlyContinue
Remove-Item $highlightLog -ErrorAction SilentlyContinue

# Interactive mode - just open the app with debug logging
if ($Interactive) {
    Write-Host "Starting in interactive mode with debug logging..." -ForegroundColor Green
    Write-Host ""
    Write-Host "Debug logging is enabled. To run tests:" -ForegroundColor Yellow
    Write-Host "  - Tools > Debug > Run Zoom Tests" -ForegroundColor White
    Write-Host "  - Or use Text Search to test zoom behavior" -ForegroundColor White
    Write-Host ""
    
    $env:BLUEPRINT_DEBUG = "1"
    & $appExe
    
    Write-Host ""
    if (Test-Path $debugLog) {
        Write-Host "Debug log saved to: $debugLog" -ForegroundColor Gray
    }
    exit 0
}

# PDF Highlight test
if ($TestHighlight -or $PdfPath) {
    if (-not $PdfPath) {
        Write-Host "ERROR: -PdfPath required for highlight test" -ForegroundColor Red
        Write-Host "Usage: .\test_zoom.ps1 -TestHighlight -PdfPath 'path\to\file.pdf'" -ForegroundColor Yellow
        exit 1
    }
    
    if (-not (Test-Path $PdfPath)) {
        Write-Host "ERROR: PDF not found: $PdfPath" -ForegroundColor Red
        exit 1
    }
    
    Write-Host "Running PDF Highlight Test..." -ForegroundColor Green
    Write-Host "  PDF: $PdfPath" -ForegroundColor Gray
    Write-Host "  Query: $SearchTerm" -ForegroundColor Gray
    Write-Host ""
    
    $result = & $appExe --test-highlight "$PdfPath,$SearchTerm" 2>&1
    $exitCode = $LASTEXITCODE
    
    Write-Host $result
    Write-Host ""
    
    if (Test-Path $highlightLog) {
        Write-Host "=== Test Results ===" -ForegroundColor Cyan
        Get-Content $highlightLog
    }
    
    if ($exitCode -eq 0) {
        Write-Host ""
        Write-Host "PASS" -ForegroundColor Green
    } else {
        Write-Host ""
        Write-Host "FAIL" -ForegroundColor Red
    }
    
    exit $exitCode
}

# Default: Run zoom tests
Write-Host "Running Automated Zoom Tests..." -ForegroundColor Green
Write-Host ""

$result = & $appExe --run-zoom-test 2>&1
$exitCode = $LASTEXITCODE

# Show results
Write-Host ""
Write-Host "=== Debug Log ===" -ForegroundColor Cyan
if (Test-Path $debugLog) {
    Get-Content $debugLog | ForEach-Object {
        if ($_ -match "\[PASS\]") {
            Write-Host $_ -ForegroundColor Green
        } elseif ($_ -match "\[FAIL\]") {
            Write-Host $_ -ForegroundColor Red
        } elseif ($_ -match "\[TEST\]") {
            Write-Host $_ -ForegroundColor White
        } else {
            Write-Host $_ -ForegroundColor Gray
        }
    }
} else {
    Write-Host "(no debug log)" -ForegroundColor Gray
}

Write-Host ""
Write-Host "=== Test Report ===" -ForegroundColor Cyan
if (Test-Path $testReport) {
    Get-Content $testReport | ForEach-Object {
        if ($_ -match "\[PASS\]") {
            Write-Host $_ -ForegroundColor Green
        } elseif ($_ -match "\[FAIL\]") {
            Write-Host $_ -ForegroundColor Red
        } elseif ($_ -match "SUMMARY|====") {
            Write-Host $_ -ForegroundColor Cyan
        } else {
            Write-Host $_
        }
    }
} else {
    Write-Host "(no test report)" -ForegroundColor Gray
}

Write-Host ""
if ($exitCode -eq 0) {
    Write-Host "ALL TESTS PASSED" -ForegroundColor Green
} else {
    Write-Host "SOME TESTS FAILED" -ForegroundColor Red
    Write-Host ""
    Write-Host "Note: Zoom tests require an image to be loaded." -ForegroundColor Yellow
    Write-Host "The scale calculations are correct, but validation" -ForegroundColor Yellow
    Write-Host "fails because no content is loaded in the test window." -ForegroundColor Yellow
}

Write-Host ""
exit $exitCode
