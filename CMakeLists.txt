cmake_minimum_required(VERSION 3.16)
project(BlueprintTakeoff VERSION 2.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# =============================================================================
# Sanitizer Configuration (for debug builds)
# =============================================================================
# Enable with: cmake -DENABLE_SANITIZERS=ON ..
# NOTE: ASAN/UBSAN require GCC or Clang. MinGW support is limited.
option(ENABLE_SANITIZERS "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)

if(ENABLE_SANITIZERS)
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        message(STATUS "Enabling ASAN/UBSAN for debug builds")
        set(SANITIZER_FLAGS "-fsanitize=address,undefined -fno-omit-frame-pointer -g")
        set(CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG} ${SANITIZER_FLAGS}")
        set(CMAKE_EXE_LINKER_FLAGS_DEBUG "${CMAKE_EXE_LINKER_FLAGS_DEBUG} ${SANITIZER_FLAGS}")
    else()
        message(WARNING "Sanitizers not supported on this compiler")
    endif()
endif()

# Qt6 settings
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

# FetchContent for dependencies
include(FetchContent)

# nlohmann/json for Trade Lens JSON serialization
FetchContent_Declare(json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG v3.11.3
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(json)

# PDFium pre-built binaries for Windows x64
# Using bblanchon/pdfium-binaries which provides proper CMake support
set(PDFIUM_VERSION "6721")
if(WIN32)
    if(CMAKE_SIZEOF_VOID_P EQUAL 8)
        set(PDFIUM_PLATFORM "win-x64")
    else()
        set(PDFIUM_PLATFORM "win-x86")
    endif()
    set(PDFIUM_URL "https://github.com/nicepng/nicegui/releases/download/pdfium-binaries/pdfium-${PDFIUM_PLATFORM}.zip")
    
    # Alternative: Use bblanchon's more reliable builds
    set(PDFIUM_URL "https://github.com/nicepng/nicegui/releases/download/pdfium-binaries/pdfium-${PDFIUM_PLATFORM}.zip")
endif()

# Download and extract PDFium
FetchContent_Declare(
    pdfium
    URL https://github.com/nicepng/nicegui/releases/download/pdfium-binaries/pdfium-win-x64.zip
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)

# Check if PDFium is available - manual setup fallback
set(PDFIUM_FOUND FALSE)
set(PDFIUM_DIR "${CMAKE_SOURCE_DIR}/external/pdfium" CACHE PATH "Path to PDFium installation")

if(EXISTS "${PDFIUM_DIR}/include/fpdfview.h")
    set(PDFIUM_FOUND TRUE)
    message(STATUS "PDFium found at ${PDFIUM_DIR}")
    add_compile_definitions(HAS_PDFIUM)
    
    # Create imported library for PDFium
    add_library(pdfium SHARED IMPORTED)
    set_target_properties(pdfium PROPERTIES
        IMPORTED_LOCATION "${PDFIUM_DIR}/bin/pdfium.dll"
        IMPORTED_IMPLIB "${PDFIUM_DIR}/lib/pdfium.dll.lib"
        INTERFACE_INCLUDE_DIRECTORIES "${PDFIUM_DIR}/include"
    )
else()
    message(STATUS "PDFium not found - install to ${PDFIUM_DIR} or set PDFIUM_DIR")
    message(STATUS "  Download from: https://github.com/nicepng/nicegui/releases/download/pdfium-binaries/pdfium-win-x64.zip")
    message(STATUS "  Extract to: ${PDFIUM_DIR}")
endif()

# Find Qt6 Widgets, Sql, Concurrent, and Svg (required)
find_package(Qt6 REQUIRED COMPONENTS Widgets Sql Concurrent Svg)

# =============================================================================
# OpenCASCADE (OCCT) Configuration
# =============================================================================
# OpenCASCADE is an open-source CAD kernel for 3D geometry modeling
# Set OpenCASCADE installation directory (using original extracted structure)
set(OCCT_INSTALL_DIR "${CMAKE_SOURCE_DIR}/external/opencascade/opencascade-7.9.3-vc14-64")

# Manual setup (bypass CMake config to avoid path issues)
# OpenCASCADE 7.9.3 shipped here is built with Visual C++ (vc14). MinGW cannot
# link against MSVC-format static libraries, so we disable OCCT here to keep
# the build green. Re-enable by rebuilding OCCT with MinGW or by switching the
# toolchain to MSVC.
if(FALSE AND EXISTS "${OCCT_INSTALL_DIR}/inc" AND EXISTS "${OCCT_INSTALL_DIR}/win64/vc14/lib")
    message(STATUS "OpenCASCADE found at ${OCCT_INSTALL_DIR}")
    message(WARNING "  NOTE: This is a Visual C++ build - may have compatibility issues with MinGW")
    message(WARNING "  For full MinGW support, consider building OpenCASCADE from source")
    
    set(OpenCASCADE_FOUND TRUE)
    set(OpenCASCADE_INCLUDE_DIR "${OCCT_INSTALL_DIR}/inc")
    set(OpenCASCADE_LIBRARY_DIR "${OCCT_INSTALL_DIR}/win64/vc14/lib")
    set(OpenCASCADE_BINARY_DIR "${OCCT_INSTALL_DIR}/win64/vc14/bin")
    
    # Essential OCCT libraries for handrail modeling
    set(OCCT_LIB_NAMES
        TKernel TKG2d TKG3d TKMath TKGeomBase TKGeomAlgo TKTopAlgo
        TKBRep TKPrim TKBO TKHLR TKMesh TKShHealing
        TKBool TKFeat TKFillet TKOffset TKSTEP TKIGES
        TKV3d TKService TKMeshVS TKOpenGl
    )
    
    set(OpenCASCADE_LIBRARIES "")
    foreach(LIB_NAME ${OCCT_LIB_NAMES})
        if(EXISTS "${OpenCASCADE_LIBRARY_DIR}/${LIB_NAME}.lib")
            list(APPEND OpenCASCADE_LIBRARIES "${OpenCASCADE_LIBRARY_DIR}/${LIB_NAME}.lib")
        endif()
    endforeach()
    
    # Add all remaining .lib files if specific ones not found
    if(OpenCASCADE_LIBRARIES STREQUAL "")
        file(GLOB OCCT_ALL_LIBS "${OpenCASCADE_LIBRARY_DIR}/*.lib")
        set(OpenCASCADE_LIBRARIES ${OCCT_ALL_LIBS})
    endif()
    
    add_compile_definitions(HAS_OPENCASCADE)
    message(STATUS "  Include: ${OpenCASCADE_INCLUDE_DIR}")
    message(STATUS "  Libraries: ${OpenCASCADE_LIBRARY_DIR} (${OCCT_LIB_NAMES} libraries)")
else()
    message(STATUS "OpenCASCADE not found")
    message(STATUS "  Expected at: ${OCCT_INSTALL_DIR}")
    message(STATUS "  Install from: https://dev.opencascade.org/release")
    set(OpenCASCADE_FOUND FALSE)
endif()

# NOTE: Qt PDF module is NO LONGER USED - all PDF operations use PDFium
# This keeps the codebase simpler with a single PDF backend

# Source files
set(CORE_SOURCES
    src/core/MathUtils.cpp
    src/core/CoordinateTransform.cpp
    src/core/ProjectDatabase.cpp
    src/core/PdfTextExtractionManager.cpp
    src/core/TextValidator.cpp
    src/core/PdfTextPipeline.cpp
    src/core/DebugLogger.cpp
    src/core/CrashHandler.cpp
    src/core/SnapEngine.cpp
    src/core/DimensionSuggester.cpp
    src/core/DimensionCandidates.cpp
    src/core/DimensionLinkerScorer.cpp
    src/core/PdfLineDetector.cpp
    src/core/PdfVectorPathExtractor.cpp
    src/core/DimensionDetector.cpp
    src/core/PdfiumTextExtractor.cpp
    src/core/PageOrientationNormalizer.cpp
    src/core/TradeLensEngine.cpp
    src/core/VectorDimensionDetector.cpp
    src/core/RailRunConstructor.cpp
    src/core/PdfBackend.cpp
)

set(CORE_HEADERS
    src/core/MathUtils.h
    src/core/CoordinateTransform.h
    src/core/ProjectDatabase.h
    src/core/PdfTextExtractionManager.h
    src/core/TextValidator.h
    src/core/PdfTextPipeline.h
    src/core/DebugLogger.h
    src/core/CrashHandler.h
    src/core/SnapEngine.h
    src/core/DimensionSuggester.h
    src/core/PdfLineDetector.h
    src/core/PdfVectorPathExtractor.h
    src/core/DimensionDetector.h
    src/core/PdfiumTextExtractor.h
    src/core/PageOrientationNormalizer.h
    src/core/TradeLensModels.h
    src/core/TradeLensEngine.h
    src/core/VectorDimensionDetector.h
    src/core/RailRunConstructor.h
    src/core/PdfBackend.h
)

set(TEST_SOURCES
    src/test/ZoomTestHarness.cpp
    src/test/UITestController.cpp
    src/test/TestReporter.cpp
    src/test/RaceConditionTester.cpp
    src/test/ChaosStressTester.cpp
    src/test/StaticAnalysisRunner.cpp
    src/test/SuperDebugOrchestrator.cpp
    src/test/PerformanceBenchmark.cpp
)

set(TEST_HEADERS
    src/test/ZoomTestHarness.h
    src/test/UITestController.h
    src/test/TestReporter.h
    src/test/RaceConditionTester.h
    src/test/ChaosStressTester.h
    src/test/StaticAnalysisRunner.h
    src/test/SuperDebugOrchestrator.h
    src/test/PerformanceBenchmark.h
)

set(MODEL_SOURCES
    src/models/Measurement.cpp
    src/models/TakeoffItem.cpp
    src/models/Calibration.cpp
    src/models/Project.cpp
    src/models/Page.cpp
    src/models/TextAnnotation.cpp
    src/models/PriceBookItem.cpp
    src/models/PriceBook.cpp
    src/models/Assembly.cpp
    src/model/CopeSpec.cpp
    src/model/CopeSolver.cpp
    src/model/TubeMiter.cpp
)

set(MODEL_HEADERS
    src/models/Measurement.h
    src/models/TakeoffItem.h
    src/models/Calibration.h
    src/models/Project.h
    src/models/Page.h
    src/models/TextAnnotation.h
    src/models/PriceBookItem.h
    src/models/PriceBook.h
    src/models/Assembly.h
    src/model/CopeSpec.h
    src/model/CopeSolver.h
    src/model/TubeMiter.h
)

set(EXPORT_SOURCES
    src/export/DxfWriter.cpp
    src/export/PdfQuoteExporter.cpp
)

set(EXPORT_HEADERS
    src/export/DxfWriter.h
    src/export/PdfQuoteExporter.h
)

set(CAD_SOURCES
    src/cad/HandrailCAD.cpp
    src/cad/OCCTViewerWidget.cpp
)

set(CAD_HEADERS
    src/cad/HandrailCAD.h
    src/cad/OCCTViewerWidget.h
)

set(MODELER_INTEGRATION_SOURCES
    src/ModelerIntegration/BuildSpec.cpp
    src/ModelerIntegration/ModelerRunner.cpp
    src/ModelerIntegration/ModelerArtifacts.cpp
    src/ModelerIntegration/CopeTests.cpp
)

set(MODELER_INTEGRATION_HEADERS
    src/ModelerIntegration/BuildSpec.h
    src/ModelerIntegration/ModelerRunner.h
    src/ModelerIntegration/ModelerArtifacts.h
)

set(UI_SOURCES
    src/ui/MainWindow.cpp
    src/ui/BlueprintView.cpp
    src/ui/MeasurementPanel.cpp
    src/ui/PagesPanel.cpp
    src/ui/UndoCommands.cpp
    src/ui/PropertiesDock.cpp
    src/ui/OcrCorrectionDialog.cpp
    src/ui/QuoteDock.cpp
    src/ui/PriceBookEditDialog.cpp
    src/ui/PdfImportDialog.cpp
    src/ui/ShapePickerDialog.cpp
    src/ui/TextSearchDock.cpp
    src/ui/BookmarksPanel.cpp
    src/ui/SaveHighlightDialog.cpp
    src/ui/TradeLensDock.cpp
    src/ui/KeywordListManager.cpp
    src/ui/TextAnnotationItem.cpp
    src/ui/TextStyleBar.cpp
    src/ui/TokenInspectorDock.cpp
    src/ui/ParametricModelingWindow.cpp
    src/ui/HandrailPreviewWidget.cpp
    src/ui/Handrail3DWidget.cpp
    src/ui/HandrailPresets.cpp
    src/ui/ComplianceValidator.cpp
)

set(UI_HEADERS
    src/ui/MainWindow.h
    src/ui/BlueprintView.h
    src/ui/MeasurementPanel.h
    src/ui/PagesPanel.h
    src/ui/UndoCommands.h
    src/ui/PropertiesDock.h
    src/ui/QuoteDock.h
    src/ui/PriceBookEditDialog.h
    src/ui/PdfImportDialog.h
    src/ui/ShapePickerDialog.h
    src/ui/TextSearchDock.h
    src/ui/BookmarksPanel.h
    src/ui/SaveHighlightDialog.h
    src/ui/TradeLensDock.h
    src/ui/KeywordListManager.h
    src/ui/TextAnnotationItem.h
    src/ui/TextStyleBar.h
    src/ui/ParametricModelingWindow.h
    src/ui/HandrailPreviewWidget.h
    src/ui/Handrail3DWidget.h
    src/ui/HandrailPresets.h
    src/ui/ComplianceValidator.h
)

# Qt resources
set(RESOURCES
    resources/resources.qrc
)

# Create executable
add_executable(BlueprintTakeoff
    src/main.cpp
    ${CORE_SOURCES}
    ${CORE_HEADERS}
    ${MODEL_SOURCES}
    ${MODEL_HEADERS}
    ${EXPORT_SOURCES}
    ${EXPORT_HEADERS}
    ${CAD_SOURCES}
    ${CAD_HEADERS}
    ${MODELER_INTEGRATION_SOURCES}
    ${MODELER_INTEGRATION_HEADERS}
    ${UI_SOURCES}
    ${UI_HEADERS}
    ${TEST_SOURCES}
    ${TEST_HEADERS}
    ${RESOURCES}
)

# Include directories
target_include_directories(BlueprintTakeoff PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/core
    ${CMAKE_SOURCE_DIR}/src/models
    ${CMAKE_SOURCE_DIR}/src/model
    ${CMAKE_SOURCE_DIR}/src/export
    ${CMAKE_SOURCE_DIR}/src/cad
    ${CMAKE_SOURCE_DIR}/src/ui
    ${CMAKE_SOURCE_DIR}/src/test
    ${CMAKE_SOURCE_DIR}/src/ModelerIntegration
)

# Add PDFium include directory if available
if(PDFIUM_FOUND)
    target_include_directories(BlueprintTakeoff PRIVATE ${PDFIUM_DIR}/include)
endif()

# Link Qt6 Widgets, Sql, and Concurrent
# NOTE: Qt6::Pdf is NOT used - all PDF operations use PDFium
target_link_libraries(BlueprintTakeoff PRIVATE Qt6::Widgets Qt6::Sql Qt6::Concurrent Qt6::Svg nlohmann_json::nlohmann_json)

# Link OpenCASCADE if available
if(OpenCASCADE_FOUND)
    target_include_directories(BlueprintTakeoff PRIVATE ${OpenCASCADE_INCLUDE_DIR})
    target_link_libraries(BlueprintTakeoff PRIVATE ${OpenCASCADE_LIBRARIES})
    
    # Copy OCCT DLLs to output directory on Windows
    if(WIN32 AND EXISTS "${OpenCASCADE_BINARY_DIR}")
        file(GLOB OCCT_DLLS "${OpenCASCADE_BINARY_DIR}/*.dll")
        foreach(DLL ${OCCT_DLLS})
            add_custom_command(TARGET BlueprintTakeoff POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "${DLL}"
                    $<TARGET_FILE_DIR:BlueprintTakeoff>
                COMMENT "Copying OpenCASCADE DLL: ${DLL}"
            )
        endforeach()
        message(STATUS "  Binaries: ${OpenCASCADE_BINARY_DIR}")
    endif()
    
    message(STATUS "OpenCASCADE successfully configured")
endif()

# Link PDFium if available
if(PDFIUM_FOUND)
    target_link_libraries(BlueprintTakeoff PRIVATE pdfium)
    
    # Copy PDFium DLL to output directory on Windows
    if(WIN32)
        add_custom_command(TARGET BlueprintTakeoff POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${PDFIUM_DIR}/bin/pdfium.dll"
                $<TARGET_FILE_DIR:BlueprintTakeoff>
        )
    endif()
endif()

# =============================================================================
# Test Targets
# =============================================================================
find_package(Qt6 COMPONENTS Test QUIET)

if(Qt6Test_FOUND)
    # TubeMiter Unit Tests
    add_executable(TubeMiterTests
        src/ModelerIntegration/TubeMiterTests.cpp
        src/model/TubeMiter.cpp
    )
    
    target_include_directories(TubeMiterTests PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/src/model
    )
    
    target_link_libraries(TubeMiterTests PRIVATE Qt6::Core Qt6::Test)
    
    enable_testing()
    add_test(NAME TubeMiterTests COMMAND TubeMiterTests)
    
    message(STATUS "Test target TubeMiterTests configured")
else()
    message(STATUS "Qt6::Test not found - skipping test targets")
endif()

# Windows-specific: Set as GUI application (no console window)
# NOTE: Set to FALSE for testing with --super-debug-test to see console output
if(WIN32)
    set_target_properties(BlueprintTakeoff PROPERTIES
        WIN32_EXECUTABLE FALSE
    )

    # For MiniDumpWriteDump
    target_link_libraries(BlueprintTakeoff PRIVATE dbghelp)
    
    # Deploy Qt runtime dependencies (DLLs and plugins)
    # This automatically copies Qt6Core.dll, Qt6Gui.dll, Qt6Widgets.dll, Qt6Sql.dll,
    # Qt6Concurrent.dll, and the platforms/qwindows.dll plugin to the build directory
    # Try multiple locations where windeployqt might be found
    find_program(WINDEPLOYQT_EXECUTABLE 
        NAMES windeployqt windeployqt.exe
        PATHS 
            ${Qt6_DIR}/../../../bin
            ${Qt6_DIR}/../../../../bin
            $ENV{Qt6_DIR}/bin
            $ENV{QTDIR}/bin
        NO_DEFAULT_PATH
    )
    if(WINDEPLOYQT_EXECUTABLE)
        add_custom_command(TARGET BlueprintTakeoff POST_BUILD
            COMMAND ${WINDEPLOYQT_EXECUTABLE} $<TARGET_FILE:BlueprintTakeoff>
            COMMENT "Deploying Qt runtime dependencies..."
        )
        message(STATUS "Qt deployment configured: ${WINDEPLOYQT_EXECUTABLE}")
    else()
        message(WARNING "windeployqt not found - Qt DLLs must be manually deployed")
        message(WARNING "  Run: windeployqt.exe $<TARGET_FILE:BlueprintTakeoff>")
    endif()
endif()
