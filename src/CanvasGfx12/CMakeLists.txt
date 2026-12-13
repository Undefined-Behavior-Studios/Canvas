# CanvasGfx12 - DirectX 12 Graphics implementation for Canvas 3D Graphics Engine
cmake_minimum_required(VERSION 3.24)

project(CanvasGfx12 VERSION 1.0.0)

option(USE_D3D12_AGILITY "Download + use Direct3D 12 Agility SDK instead of Windows SDK d3d12" ON)

# ---------------------------------------------------------------------------
# Agility SDK (Microsoft.Direct3D.D3D12 NuGet package)
# ---------------------------------------------------------------------------
if(WIN32 AND USE_D3D12_AGILITY)
    set(AGILITY_SDK_RELEASE "1.621.0")
    # The runtime's SDK version is the release's minor number (1.621.0 -> 621).
    string(REGEX REPLACE "^[0-9]+\\.([0-9]+)\\.[0-9]+$" "\\1" AGILITY_SDK_VERSION "${AGILITY_SDK_RELEASE}")
    message(STATUS "[AgilitySDK] Configuring Agility SDK ${AGILITY_SDK_RELEASE}...")
    set(AGILITY_NUGET_PACKAGE "Microsoft.Direct3D.D3D12")
    set(AGILITY_BASE_DIR "${CMAKE_BINARY_DIR}/_deps/AgilityD3D12.${AGILITY_SDK_RELEASE}")
    set(AGILITY_NUPKG "${AGILITY_BASE_DIR}/${AGILITY_NUGET_PACKAGE}.${AGILITY_SDK_RELEASE}.nupkg")
    set(AGILITY_EXTRACT_DIR "${AGILITY_BASE_DIR}/extracted")
    set(AGILITY_INCLUDE_DIR "${AGILITY_EXTRACT_DIR}/build/native/include")
    set(AGILITY_BIN_DIR     "${AGILITY_EXTRACT_DIR}/build/native/bin/x64")

    file(MAKE_DIRECTORY "${AGILITY_BASE_DIR}")

    if(NOT EXISTS "${AGILITY_NUPKG}")
        message(STATUS "[AgilitySDK] Downloading ${AGILITY_NUGET_PACKAGE} ${AGILITY_SDK_RELEASE} ...")
        file(DOWNLOAD "https://www.nuget.org/api/v2/package/${AGILITY_NUGET_PACKAGE}/${AGILITY_SDK_RELEASE}" "${AGILITY_NUPKG}" SHOW_PROGRESS STATUS dl_status)
        list(GET dl_status 0 dl_status_code)
        if(NOT dl_status_code EQUAL 0)
            message(WARNING "[AgilitySDK] Download failed (status=${dl_status}); falling back to Windows SDK d3d12.")
            set(USE_D3D12_AGILITY OFF CACHE BOOL "" FORCE)
        endif()
    endif()

    if(USE_D3D12_AGILITY)
        if(NOT EXISTS "${AGILITY_EXTRACT_DIR}/build/native/include/d3d12.h")
            message(STATUS "[AgilitySDK] Extracting package ...")
            file(MAKE_DIRECTORY "${AGILITY_EXTRACT_DIR}")
            file(ARCHIVE_EXTRACT INPUT "${AGILITY_NUPKG}" DESTINATION "${AGILITY_EXTRACT_DIR}")
        endif()

        if(EXISTS "${AGILITY_INCLUDE_DIR}/d3d12.h")
            message(STATUS "[AgilitySDK] Creating D3D12Agility interface library")
            add_library(D3D12Agility INTERFACE)
            target_include_directories(D3D12Agility INTERFACE "${AGILITY_INCLUDE_DIR}" "${AGILITY_INCLUDE_DIR}/d3dx12")
            # Link against Windows SDK d3d12.lib (Agility SDK is runtime-only, no import libs)
            target_link_libraries(D3D12Agility INTERFACE d3d12 dxgi d3dcompiler)
            message(STATUS "[AgilitySDK] D3D12Agility target created - newer headers with Windows SDK import libraries")

            # D3DX12's format table (D3D12_PROPERTY_LAYOUT_FORMAT_TABLE) is defined in a source
            # file rather than its header.  One library compiles it: CanvasGfx12 (see Lib).
            set(AGILITY_D3DX12_FORMAT_TABLE_SRC "${AGILITY_EXTRACT_DIR}/build/native/src/d3dx12/d3dx12_property_format_table.cpp")
        else()
            message(WARNING "[AgilitySDK] Header not found after extraction; disabling Agility SDK usage.")
            set(USE_D3D12_AGILITY OFF CACHE BOOL "" FORCE)
        endif()
    endif()
endif()

# Defines CANVAS_D3D12_SDK_VERSION, the Agility SDK version, for an executable that links this
# target. The executable exports it as D3D12SDKVersion so the D3D12 runtime loads the Agility SDK
# D3D12Core.dll staged beside it. Without the Agility SDK the macro is undefined.
add_library(CanvasD3D12AgilityVersion INTERFACE)
if(USE_D3D12_AGILITY AND TARGET D3D12Agility)
    target_compile_definitions(CanvasD3D12AgilityVersion INTERFACE CANVAS_D3D12_SDK_VERSION=${AGILITY_SDK_VERSION})
endif()

# Add subdirectories (after defining interface library so it can be consumed)
add_subdirectory(D3D12ResourceUtils)
add_subdirectory(Lib)



