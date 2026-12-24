# CanvasCore - Core library for Canvas 3D Graphics Engine
cmake_minimum_required(VERSION 3.24)

# Define the library
add_library(CanvasCore SHARED
    # Source files
    Animation.cpp
    AssetLibrary.cpp
    Camera.cpp
    CanvasCore.cpp
    Events.cpp
    dllmain.cpp
    World.cpp
    GameSession.cpp
    WorldObject.cpp
    WorldObjectTemplate.cpp
    Timer.cpp
    SceneElement.cpp
    SceneGraph.cpp
    SceneChangeTracker.cpp
    Skeleton.cpp
    UIElement.cpp
    FontImpl.cpp
    TextLayout.cpp
    UIGraph.cpp
    UITextElement.cpp
    BVH.cpp
    DynamicAABBTree.cpp
    WorldCuller.cpp
    Renderer.cpp

    # Header files (for IDE organization)
    ../Inc/CanvasCore.h
    ../Inc/CanvasGfx.h
    ../Inc/CanvasEnumFlags.h
    ../Inc/CanvasMath.hpp
    Animation.h
    AssetLibrary.h
    Camera.h
    Engine.h
    Events.h
    EventSource.h
    UIDrawList.h
    UIElement.h
    FontImpl.h
    TextLayout.h
    UIGraph.h
    UITextElement.h
    DataSource.h
    Light.h
    Mesh.h
    World.h
    GameSession.h
    WorldObject.h
    WorldObjectTemplate.h
    SceneElement.h
    SceneGraph.h
    SceneChangeTracker.h
    Skeleton.h
    ScopedUtils.h
    Timeline.h
    Timer.h
    BVH.h
    DynamicAABBTree.h
    WorldCuller.h
    Renderer.h
    pch.h
    targetver.h
)

# Set target properties
set_target_properties(CanvasCore PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    OUTPUT_NAME "CanvasCore"
)

# Include directories
target_include_directories(CanvasCore 
    PUBLIC 
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../Inc>
        $<INSTALL_INTERFACE:include>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
)

# Preprocessor definitions
target_compile_definitions(CanvasCore
    PRIVATE
        $<$<CONFIG:Debug>:_DEBUG>
        $<$<CONFIG:Release>:NDEBUG>
        CANVASCORE_EXPORTS
        NOMINMAX
)

# Link with header-only libraries and dependencies
target_link_libraries(CanvasCore PUBLIC
    WIL
    GEM
    QLog
)

# Link CanvasText static lib (Font, SDFGenerator, GlyphAtlas)
target_link_libraries(CanvasCore PRIVATE
    CanvasText
)

# Windows-specific settings
if(WIN32)
    target_compile_definitions(CanvasCore PRIVATE
        _WINDOWS
        _USRDLL
    )
    
    # Link with Windows libraries
    target_link_libraries(CanvasCore PRIVATE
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

# Use precompiled headers
target_precompile_headers(CanvasCore PRIVATE pch.h)

# Installation
install(TARGETS CanvasCore
    RUNTIME DESTINATION ${CANVAS_INSTALL_DEST}/bin
    LIBRARY DESTINATION ${CANVAS_INSTALL_DEST}/lib
)

# Install PDB files for debugging
install(FILES $<TARGET_PDB_FILE:CanvasCore> DESTINATION ${CANVAS_INSTALL_DEST}/bin OPTIONAL)





