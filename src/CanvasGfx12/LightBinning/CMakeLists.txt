# LightBinning - Z-bins and tile masks of a view's point and spot lights, with no D3D12 types
cmake_minimum_required(VERSION 3.24)

add_library(LightBinning STATIC
    LightBinning.cpp
    LightBinning.h
)

set_target_properties(LightBinning PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    OUTPUT_NAME "LightBinning"
)

# CanvasMath.hpp, and HlslTypes.h for the light table and the tile and z-bin constants
target_include_directories(LightBinning
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/../../Inc
        ${CMAKE_CURRENT_SOURCE_DIR}/../../HLSL
)

target_compile_definitions(LightBinning PRIVATE
    $<$<CONFIG:Debug>:_DEBUG>
    $<$<CONFIG:Release>:NDEBUG>
    NOMINMAX
)
