# CanvasUnitTest - Unit tests for Canvas 3D Graphics Engine (GoogleTest)
cmake_minimum_required(VERSION 3.24)

include(FetchContent)

# Fetch GoogleTest (same version used by sibling deps to avoid duplicate fetches). Its options
# are normal variables so they stay out of a parent project's cache: keep the shared CRT, and
# keep GoogleTest out of the install directory.
set(gtest_force_shared_crt ON)
set(INSTALL_GTEST OFF)
FetchContent_Declare(
    googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.14.0.zip
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(googletest)

# Define the test executable (GoogleTest)
add_executable(CanvasUnitTest
    CanvasEventsTest.cpp
    CanvasInterfacesTest.cpp
    CanvasMathTest.cpp
    CanvasPkgTest.cpp
    CanvasPkgFileTest.cpp
    CanvasPlatformTest.cpp
    CanvasProjectTest.cpp
    CanvasTextTest.cpp
    CanvasUtf8Test.cpp
    CpkgBuildTest.cpp
    CpkgSourceTest.cpp
    CpkgToolTest.cpp
    CpkgFormatTest.cpp
    CpkgImageTest.cpp
    CpkgProjectTest.cpp
    CpkgUnpackTest.cpp
    CpkgVertexOrderTest.cpp
    D3D12ResourceUtilsTest.cpp
    FrameRecorder.h
    GpuTaskGraphTest.cpp
    JsonTextTest.cpp
    LightBinningTest.cpp
    RendererTest.cpp
    SchemaCheck.cpp
    SchemaCheck.h
    BVHTest.cpp
    DynamicAABBTreeTest.cpp
    SceneChangeTrackerTest.cpp
    WorldCullerTest.cpp
    pch.h
    targetver.h
)

# Set target properties
set_target_properties(CanvasUnitTest PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    OUTPUT_NAME "CanvasUnitTest"
)

# Include directories
target_include_directories(CanvasUnitTest PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/../Inc
    ${CMAKE_CURRENT_SOURCE_DIR}/../CanvasText
    ${CMAKE_CURRENT_SOURCE_DIR}/../CanvasCore
    ${CMAKE_CURRENT_SOURCE_DIR}/../RectanglePacker
    ${CMAKE_CURRENT_SOURCE_DIR}/../CanvasGfx12/Lib
    ${CMAKE_CURRENT_SOURCE_DIR}/../CanvasGfx12/D3D12ResourceUtils
)

# Preprocessor definitions
target_compile_definitions(CanvasUnitTest PRIVATE
    $<$<CONFIG:Debug>:_DEBUG>
    $<$<CONFIG:Release>:NDEBUG>
    NOMINMAX
)

# Windows-specific settings
if(WIN32)
    target_compile_definitions(CanvasUnitTest PRIVATE
        WIN32
        _CONSOLE
    )

    # Link with Windows libraries (excluding d3d12/dxgi/d3dcompiler - inherited from D3D12ResourceUtils)
    target_link_libraries(CanvasUnitTest PRIVATE
        kernel32
        user32
        gdi32
        winspool
        comdlg32
        advapi32
        shell32
        ole32
        oleaut32
        uuid
        odbc32
        odbccp32
    )
endif()

# Link with Canvas libraries
target_link_libraries(CanvasUnitTest PRIVATE
    CanvasUtf8Manifest
    CanvasD3D12AgilityVersion
    CanvasCore
    CanvasPkg
    CanvasProject
    CanvasJsonText
    CanvasPlatform
    CpkgTool
    CanvasText
    RectanglePacker
    D3D12ResourceUtils
    LightBinning
    GTest::gtest
    GTest::gtest_main
)

# Loads the graphics plugin and its shaders at runtime
canvas_target_runtime(CanvasUnitTest)

# The FBX files cpkg's import tests and the CanvasFbx tests read.
target_compile_definitions(CanvasUnitTest PRIVATE
    CANVAS_FBX_ASSET_DIR="${Canvas_SOURCE_DIR}/deps/FbxAssets"
)

# The open source font the font tests read.
include(${Canvas_SOURCE_DIR}/cmake/FetchFonts.cmake)
target_compile_definitions(CanvasUnitTest PRIVATE
    CANVAS_FONT_INTER="${CANVAS_FONT_INTER}"
)

# FBX import checks need the importer and ufbx (for its reference evaluation).
if(TARGET CanvasFbx AND TARGET ufbx)
    target_sources(CanvasUnitTest PRIVATE CanvasFbxTest.cpp)
    target_link_libraries(CanvasUnitTest PRIVATE CanvasFbx ufbx)
    target_compile_definitions(CanvasUnitTest PRIVATE
        CANVAS_UFBX_DATA_DIR="${UFBX_ROOT}/data"
        CANVAS_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Data"
    )
endif()

# Schema checks run jsonschema-cli on the JSON files the tests write, against these schemas.
include(${Canvas_SOURCE_DIR}/cmake/FetchJsonSchemaCli.cmake)
target_compile_definitions(CanvasUnitTest PRIVATE
    CANVAS_JSONSCHEMA_CLI_EXE="${CANVAS_JSONSCHEMA_CLI_EXE}"
    CANVAS_PACKAGE_SOURCE_SCHEMA="${Canvas_SOURCE_DIR}/src/cpkg/package-source.schema.json"
    CANVAS_PROJECT_SCHEMA="${Canvas_SOURCE_DIR}/src/CanvasProject/project.schema.json"
    CPKG_TEST_VERSION="${Canvas_VERSION}"
)

# Use precompiled headers
target_precompile_headers(CanvasUnitTest PRIVATE pch.h)

# Register tests with CTest via GoogleTest discovery.
enable_testing()
include(GoogleTest)
gtest_discover_tests(CanvasUnitTest
    WORKING_DIRECTORY "${CANVAS_RUNTIME_DIR}"
    PROPERTIES
        TIMEOUT 300
        LABELS "UnitTest"
)

# Installation
install(TARGETS CanvasUnitTest
    RUNTIME DESTINATION ${CANVAS_INSTALL_DEST}/bin
)

# Install PDB files for debugging
install(FILES $<TARGET_PDB_FILE:CanvasUnitTest> DESTINATION ${CANVAS_INSTALL_DEST}/bin OPTIONAL)
