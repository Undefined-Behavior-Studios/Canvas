# CanvasHandBuiltWorld - a world built entirely from public API calls
cmake_minimum_required(VERSION 3.24)

add_executable(CanvasHandBuiltWorld WIN32
    CanvasHandBuiltWorld.cpp
    pch.h
    targetver.h
    ../Common/MeshBuilder.h
    ../Common/QLogAdapter.h
    ../Common/TextureBuilder.h
)

set_target_properties(CanvasHandBuiltWorld PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    OUTPUT_NAME "CanvasHandBuiltWorld"
)

target_include_directories(CanvasHandBuiltWorld PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/../Common
    ${Canvas_SOURCE_DIR}/src/Inc
    ${Canvas_SOURCE_DIR}/src/Common
    ${Canvas_SOURCE_DIR}/deps/InCommand/inc
)

target_compile_definitions(CanvasHandBuiltWorld PRIVATE
    $<$<CONFIG:Debug>:_DEBUG>
    $<$<CONFIG:Release>:NDEBUG>
    NOMINMAX
)

if(WIN32)
    target_compile_definitions(CanvasHandBuiltWorld PRIVATE WIN32 _WINDOWS)

    target_link_libraries(CanvasHandBuiltWorld PRIVATE
        kernel32 user32 gdi32 winspool comdlg32 advapi32
        shell32 ole32 oleaut32 uuid odbc32 odbccp32 comctl32
    )

    set_target_properties(CanvasHandBuiltWorld PROPERTIES
        LINK_FLAGS "/SUBSYSTEM:WINDOWS"
    )
endif()

target_link_libraries(CanvasHandBuiltWorld PRIVATE
    CanvasUtf8Manifest
    CanvasD3D12AgilityVersion
    CanvasCore
    CanvasPlatform
    InCommandLib
    InCommandHeaders
)

# Loads the graphics plugin and its shaders at runtime
canvas_target_runtime(CanvasHandBuiltWorld)

target_precompile_headers(CanvasHandBuiltWorld PRIVATE pch.h)

install(TARGETS CanvasHandBuiltWorld
    RUNTIME DESTINATION ${CANVAS_INSTALL_DEST}/bin
)
install(FILES $<TARGET_PDB_FILE:CanvasHandBuiltWorld> DESTINATION ${CANVAS_INSTALL_DEST}/bin OPTIONAL)
