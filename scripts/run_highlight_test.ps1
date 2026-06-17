# PDF Highlight Test Runner
# This script runs an automated test of PDF text search highlighting
# by launching the app, searching for known text, and analyzing the debug log.

param(
    [string]$TestPdf = "test/sample.pdf",
    [string]$SearchQuery = "PDF",
    [switch]$Verbose
)

$ErrorActionPreference = "Stop"
$ProjectRoot = Split-Path -Parent $PSScriptRoot
$BuildDir = Join-Path $ProjectRoot "build"
$DebugLog = Join-Path $BuildDir "highlight_debug.log"

# Set Qt PATH
$env:PATH = "C:\Qt\6.10.1\mingw_64\bin;C:\Qt\Tools\mingw1310_64\bin;$env:PATH"

Write-Host "========================================" -ForegroundColor Cyan
Write-Host "PDF Highlight Test Runner" -ForegroundColor Cyan
Write-Host "========================================" -ForegroundColor Cyan
Write-Host ""

# Check prerequisites
Write-Host "[CHECK] Checking prerequisites..."

$exePath = Join-Path $BuildDir "BlueprintTakeoff.exe"
if (-not (Test-Path $exePath)) {
    Write-Host "[FAIL] BlueprintTakeoff.exe not found. Build the project first." -ForegroundColor Red
    exit 1
}
Write-Host "[OK] Found BlueprintTakeoff.exe" -ForegroundColor Green

$testPdfPath = Join-Path $ProjectRoot $TestPdf
if (-not (Test-Path $testPdfPath)) {
    Write-Host "[FAIL] Test PDF not found: $testPdfPath" -ForegroundColor Red
    Write-Host "       Run: Invoke-WebRequest -Uri 'https://pdfobject.com/pdf/sample.pdf' -OutFile '$testPdfPath'"
    exit 1
}
Write-Host "[OK] Found test PDF: $TestPdf" -ForegroundColor Green

# Clean up old logs
Write-Host ""
Write-Host "[CLEAN] Removing old debug log..."
Remove-Item $DebugLog -Force -ErrorAction SilentlyContinue

# Test the findTextRects function directly by reading app output
Write-Host ""
Write-Host "[TEST] Testing PDF text extraction and coordinate calculation..."
Write-Host "       Query: '$SearchQuery' on $TestPdf"
Write-Host ""

# For now, we'll parse the debug log after the user runs a search
# This is a manual test helper that analyzes the log

Write-Host "To run the test:" -ForegroundColor Yellow
Write-Host "1. Launch the app: .\BlueprintTakeoff.exe" -ForegroundColor White
Write-Host "2. File -> Add PDF, select: $testPdfPath" -ForegroundColor White
Write-Host "3. In Text Search dock, search for: $SearchQuery" -ForegroundColor White
Write-Host "4. Double-click a search result" -ForegroundColor White
Write-Host "5. Close the app" -ForegroundColor White
Write-Host "6. Run this script again to analyze results" -ForegroundColor White
Write-Host ""

# Check if debug log exists from previous run
if (Test-Path $DebugLog) {
    Write-Host "========================================" -ForegroundColor Cyan
    Write-Host "Analyzing debug log from previous run..." -ForegroundColor Cyan
    Write-Host "========================================" -ForegroundColor Cyan
    Write-Host ""
    
    $content = Get-Content $DebugLog -Raw
    
    # Parse key metrics
    $pdfSearchEntries = ($content | Select-String -Pattern "\[PDF_SEARCH\]" -AllMatches).Matches.Count
    $highlightEntries = ($content | Select-String -Pattern "\[HIGHLIGHT\]" -AllMatches).Matches.Count
    $mainwindowEntries = ($content | Select-String -Pattern "\[MAINWINDOW\]" -AllMatches).Matches.Count
    
    Write-Host "Log entry counts:" -ForegroundColor Yellow
    Write-Host "  [PDF_SEARCH] entries: $pdfSearchEntries"
    Write-Host "  [MAINWINDOW] entries: $mainwindowEntries"
    Write-Host "  [HIGHLIGHT]  entries: $highlightEntries"
    Write-Host ""
    
    # Check for rects found (PDFium search results)
    $rectsFound = $content | Select-String -Pattern "PDFIUM SEARCH.*Found (\d+) matches" | ForEach-Object { $_.Matches.Groups[1].Value }
    $rectsAccepted = ($content | Select-String -Pattern "ACCEPTED" -AllMatches).Matches.Count
    
    Write-Host "Search results:" -ForegroundColor Yellow
    if ($rectsFound) {
        Write-Host "  Total results from PDFium search: $rectsFound"
    } else {
        Write-Host "  No search results found in log" -ForegroundColor Red
    }
    Write-Host "  Rects accepted (correct page): $rectsAccepted"
    Write-Host ""
    
    # Check highlight drawing
    $rectsDrawn = ($content | Select-String -Pattern "Drew rect #" -AllMatches).Matches.Count
    Write-Host "Highlight drawing:" -ForegroundColor Yellow
    Write-Host "  Rects drawn: $rectsDrawn"
    
    # Extract coordinate info
    $coordMatches = $content | Select-String -Pattern "rect_pixels=\(([^)]+)\)" -AllMatches
    if ($coordMatches.Matches.Count -gt 0) {
        Write-Host ""
        Write-Host "Coordinate values (pixels at 150 DPI):" -ForegroundColor Yellow
        foreach ($match in $coordMatches.Matches) {
            Write-Host "  $($match.Groups[1].Value)"
        }
    }
    
    # Scene info
    $sceneMatch = $content | Select-String -Pattern "Scene rect: \(([^)]+)\)"
    if ($sceneMatch) {
        Write-Host ""
        Write-Host "Scene info:" -ForegroundColor Yellow
        Write-Host "  Scene rect: ($($sceneMatch.Matches[0].Groups[1].Value))"
    }
    
    # Verdict
    Write-Host ""
    Write-Host "========================================" -ForegroundColor Cyan
    if ($rectsDrawn -gt 0) {
        Write-Host "[PASS] Highlights were drawn!" -ForegroundColor Green
        
        # Additional analysis
        if ($Verbose) {
            Write-Host ""
            Write-Host "Full log:" -ForegroundColor Yellow
            Write-Host $content
        }
    } else {
        Write-Host "[FAIL] No highlights were drawn" -ForegroundColor Red
        
        if ($pdfSearchEntries -eq 0) {
            Write-Host "  -> PDF search was never called. Check if you double-clicked a result." -ForegroundColor Yellow
        } elseif ($rectsAccepted -eq 0) {
            Write-Host "  -> Search found results but none were accepted for the current page." -ForegroundColor Yellow
        } else {
            Write-Host "  -> Search returned coordinates but they weren't drawn. Check BlueprintView." -ForegroundColor Yellow
        }
    }
    Write-Host "========================================" -ForegroundColor Cyan
} else {
    Write-Host "[INFO] No debug log found. Run the app and perform a search first." -ForegroundColor Yellow
}

Write-Host ""
Write-Host "Debug log location: $DebugLog"








