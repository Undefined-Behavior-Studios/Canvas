# CanvasModelViewer - Model viewing application for Canvas 3D Graphics Engine
cmake_minimum_required(VERSION 3.24)

# Fetch open-source fonts (Inter, JetBrains Mono) at configure time
include(${Canvas_SOURCE_DIR}/cmake/FetchFonts.cmake)

# Define the executable
add_executable(CanvasModelViewer WIN32
    CanvasModelViewer.cpp
    CanvasModelViewer.h
    Resource.h
    pch.h
    targetver.h
    CanvasModelViewer.rc
)

# Set target properties
set_target_properties(CanvasModelViewer PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    OUTPUT_NAME "CanvasModelViewer"
)

# Include directories
target_include_directories(CanvasModelViewer PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/../Inc
    ${CMAKE_CURRENT_SOURCE_DIR}/../CanvasFbx/Inc
    ${CMAKE_CURRENT_SOURCE_DIR}/../Common
    ${CMAKE_CURRENT_SOURCE_DIR}/../../deps/InCommand/inc
)

# Preprocessor definitions
target_compile_definitions(CanvasModelViewer PRIVATE
    $<$<CONFIG:Debug>:_DEBUG>
    $<$<CONFIG:Release>:NDEBUG>
    NOMINMAX
)

# Windows-specific settings
if(WIN32)
    target_compile_definitions(CanvasModelViewer PRIVATE
        WIN32
        _WINDOWS
    )
    
    # Link with Windows libraries
    target_link_libraries(CanvasModelViewer PRIVATE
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
        comctl32
    )
    
    # Set subsystem to Windows GUI
    set_target_properties(CanvasModelViewer PROPERTIES
        LINK_FLAGS "/SUBSYSTEM:WINDOWS"
    )
endif()

# Link with Canvas libraries
target_link_libraries(CanvasModelViewer PRIVATE
    CanvasUtf8Manifest
    CanvasD3D12AgilityVersion
    CanvasCore
    CanvasFbx
    CanvasPlatform
    InCommandLib
    InCommandHeaders
)

# Loads the graphics plugin and its shaders at runtime
canvas_target_runtime(CanvasModelViewer)

# Use precompiled headers
target_precompile_headers(CanvasModelViewer PRIVATE pch.h)

# Installation
install(TARGETS CanvasModelViewer
    RUNTIME DESTINATION ${CANVAS_INSTALL_DEST}/bin
)

# Install PDB files for debugging
install(FILES $<TARGET_PDB_FILE:CanvasModelViewer> DESTINATION ${CANVAS_INSTALL_DEST}/bin OPTIONAL)

# Install bundled fonts to bin/fonts/ alongside the executable
install(FILES
    "${CANVAS_FONT_INTER}"
    "${CANVAS_FONT_JETBRAINSMONO}"
    DESTINATION ${CANVAS_INSTALL_DEST}/bin/fonts
)

# Stage fonts into the shared runtime image directory
add_custom_command(TARGET CanvasModelViewer POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CANVAS_RUNTIME_DIR}/fonts"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CANVAS_FONT_INTER}" "${CANVAS_RUNTIME_DIR}/fonts/"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CANVAS_FONT_JETBRAINSMONO}" "${CANVAS_RUNTIME_DIR}/fonts/"
    COMMENT "Staging fonts to runtime directory"
    VERBATIM
)