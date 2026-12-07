add_library(CanvasPlatform STATIC
    AppWindow.cpp
    AppWindow.h
    ImageDecoder.h
    ImageLoader.cpp
    RawInput.cpp
    RawInput.h
    pch.h
    ../Inc/CanvasPlatform.h)

set_target_properties(CanvasPlatform PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON)

target_include_directories(CanvasPlatform
    PUBLIC  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../Inc>
            $<INSTALL_INTERFACE:include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

target_compile_definitions(CanvasPlatform PRIVATE
    $<$<CONFIG:Debug>:_DEBUG>
    $<$<CONFIG:Release>:NDEBUG>)

target_link_libraries(CanvasPlatform
    PUBLIC  GEM
    PRIVATE Casement::Casement)

# The image decoder for the platform.
if(WIN32)
    target_sources(CanvasPlatform PRIVATE Win32/ImageDecoderWic.cpp)
    target_link_libraries(CanvasPlatform PRIVATE windowscodecs ole32)
else()
    message(FATAL_ERROR "CanvasPlatform has no image decoder for this platform")
endif()

target_precompile_headers(CanvasPlatform PRIVATE pch.h)

install(TARGETS CanvasPlatform
    ARCHIVE DESTINATION ${CANVAS_INSTALL_DEST}/lib)
