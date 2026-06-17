# Test script for PDFium embedded text extraction
# This script documents how to verify the dimension parsing fix

Write-Host "=== PDFium Embedded Text Extraction Test ===" -ForegroundColor Cyan
Write-Host ""

# Check if PDFium is installed
$pdfiumDir = Join-Path $PSScriptRoot "..\external\pdfium"
$pdfiumHeader = Join-Path $pdfiumDir "include\fpdfview.h"

if (Test-Path $pdfiumHeader) {
    Write-Host "✓ PDFium headers found at $pdfiumDir" -ForegroundColor Green
} else {
    Write-Host "✗ PDFium not installed!" -ForegroundColor Red
    Write-Host ""
    Write-Host "To install PDFium:" -ForegroundColor Yellow
    Write-Host "1. Download from: https://github.com/nicepng/nicegui/releases/download/pdfium-binaries/pdfium-win-x64.zip"
    Write-Host "2. Extract to: $pdfiumDir"
    Write-Host "   Expected structure:"
    Write-Host "   - external/pdfium/include/fpdfview.h"
    Write-Host "   - external/pdfium/lib/pdfium.dll.lib"
    Write-Host "   - external/pdfium/bin/pdfium.dll"
    Write-Host ""
    exit 1
}

Write-Host ""
Write-Host "=== Test Cases for Dimension Parsing ===" -ForegroundColor Cyan
Write-Host ""
Write-Host "Once the application is built with PDFium support, test these cases:"
Write-Host ""
Write-Host "1. Open a PDF with dimension text like: 11' - 2`"" -ForegroundColor Yellow
Write-Host "   Expected: Should detect 134 inches (11*12 + 2)"
Write-Host ""
Write-Host "2. Open a PDF with dimension text like: 19'-2`"" -ForegroundColor Yellow  
Write-Host "   Expected: Should detect 230 inches (19*12 + 2)"
Write-Host "   NOT 192 inches (which would be wrong parsing)"
Write-Host ""
Write-Host "3. Toggle Debug Overlay:" -ForegroundColor Yellow
Write-Host "   Menu: Tools > Debug > Show Embedded Text Overlay"
Write-Host "   - Should show blue boxes around each text run"
Write-Host "   - Green dots indicate runs with punctuation (', `", -)"
Write-Host ""
Write-Host "4. Draw a measurement near dimension text:" -ForegroundColor Yellow
Write-Host "   - Check the Properties panel for detected dimension"
Write-Host "   - Should show the correct feet + inches value"
Write-Host ""
Write-Host "5. Search still works:" -ForegroundColor Yellow
Write-Host "   - Use the search panel to find text"
Write-Host "   - Highlights should appear on the correct locations"
Write-Host ""

Write-Host "=== Build Instructions ===" -ForegroundColor Cyan
Write-Host ""
Write-Host "After installing PDFium:"
Write-Host "  cd build"
Write-Host "  cmake -DPDFIUM_DIR=..\external\pdfium .."
Write-Host "  cmake --build . --config Release"
Write-Host ""
Write-Host "The build should show: 'PDFium found at ...'" -ForegroundColor Green
Write-Host ""











