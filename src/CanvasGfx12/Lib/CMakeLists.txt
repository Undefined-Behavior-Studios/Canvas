# CanvasGfx12 Library - DirectX 12 Graphics implementation
cmake_minimum_required(VERSION 3.24)

# Define the library
add_library(CanvasGfx12 SHARED
    CanvasGfx12.cpp
    CopyQueue.cpp
    DescriptorHeapAllocator.cpp
    DescriptorRing.cpp
    Device12.cpp
    RenderQueue12.cpp
    Buffer12.cpp
    Surface12.cpp
    SwapChain12.cpp
    MeshData12.cpp
    Material12.cpp
    ResourceAllocator.cpp
    ResourceManager.cpp
    UploadRing.cpp
    dllmain.cpp
    pch.h
    targetver.h
)

# Set target properties
set_target_properties(CanvasGfx12 PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    OUTPUT_NAME "CanvasGfx12"
)

# Include directories
target_include_directories(CanvasGfx12 
    PUBLIC 
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../../Inc>
        $<INSTALL_INTERFACE:include>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/../../HLSL
)

# Preprocessor definitions
target_compile_definitions(CanvasGfx12 PRIVATE
    $<$<CONFIG:Debug>:_DEBUG>
    $<$<CONFIG:Release>:NDEBUG>
    CANVASGFX12_EXPORTS
    NOMINMAX
)

# Windows-specific settings
if(WIN32)
    target_compile_definitions(CanvasGfx12 PRIVATE
        _WINDOWS
        _USRDLL
    )

    target_sources(CanvasGfx12 PRIVATE "${AGILITY_D3DX12_FORMAT_TABLE_SRC}")
    set_source_files_properties("${AGILITY_D3DX12_FORMAT_TABLE_SRC}" PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_link_libraries(CanvasGfx12 PRIVATE
        D3D12Agility dxguid
        kernel32 user32 gdi32 winspool comdlg32 advapi32 shell32 ole32 oleaut32 uuid odbc32 odbccp32
    )
endif()

# Link with other Canvas libraries
target_link_libraries(CanvasGfx12 PRIVATE
    CanvasCore
    D3D12ResourceUtils
    LightBinning
    GEM
    Allocators
)

# Use precompiled headers
target_precompile_headers(CanvasGfx12 PRIVATE pch.h)

# Installation
install(TARGETS CanvasGfx12
    RUNTIME DESTINATION ${CANVAS_INSTALL_DEST}/bin
    LIBRARY DESTINATION ${CANVAS_INSTALL_DEST}/lib
)

# Install PDB files for debugging
install(FILES $<TARGET_PDB_FILE:CanvasGfx12> DESTINATION ${CANVAS_INSTALL_DEST}/bin OPTIONAL)


if(WIN32)
    # Stage Agility SDK DLLs into the shared runtime image directory
    set(AGILITY_RUNTIME_DIR ${CANVAS_RUNTIME_DIR}/D3D12)
    add_custom_command(TARGET CanvasGfx12 POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${AGILITY_RUNTIME_DIR}"
        COMMAND ${CMAKE_COMMAND} -E echo "[AgilitySDK] Copying runtime DLLs to ${AGILITY_RUNTIME_DIR}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${AGILITY_BIN_DIR}/D3D12Core.dll" "${AGILITY_RUNTIME_DIR}/D3D12Core.dll"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${AGILITY_BIN_DIR}/d3d12SDKLayers.dll" "${AGILITY_RUNTIME_DIR}/d3d12SDKLayers.dll"
        VERBATIM
    )

    # Install the Agility SDK runtime DLLs
    install(FILES
        "${AGILITY_BIN_DIR}/D3D12Core.dll"
        "${AGILITY_BIN_DIR}/d3d12SDKLayers.dll"
        DESTINATION ${CANVAS_INSTALL_DEST}/bin/D3D12
    )
endif()
