cmake_minimum_required(VERSION 3.28)
project(FORMA VERSION 1.1.0 DESCRIPTION "FORMA atomic-structure CAD" LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreadedDLL")
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(FORMA_WITH_RDKIT "Link RDKit for SMILES, sanitization and force fields" ON)
option(FORMA_BUILD_TESTS "Build unit/integration/GUI tests" ON)
set(FORMA_WITH_CUDA "AUTO" CACHE STRING "CUDA path tracer for NVIDIA GPUs: AUTO (when the CUDA toolkit is found), ON or OFF")
set_property(CACHE FORMA_WITH_CUDA PROPERTY STRINGS AUTO ON OFF)

# ---------------------------------------------------------------- CUDA (build time only)
# The CUDA runtime is linked statically and uses the NVIDIA display driver at run time, so the
# installed application needs no CUDA toolkit; without an NVIDIA driver it traces on the CPU.
set(FORMA_HAVE_CUDA OFF)
if(NOT FORMA_WITH_CUDA STREQUAL "OFF")
    find_program(FORMA_NVCC nvcc HINTS "$ENV{CUDA_PATH}/bin")
    if(FORMA_NVCC)
        set(CMAKE_CUDA_COMPILER "${FORMA_NVCC}")
        # nvcc's host-compiler version gate lags behind MSVC releases; FORMA's CUDA code is plain C++17.
        if(MSVC AND NOT CMAKE_CUDA_FLAGS MATCHES "allow-unsupported-compiler")
            set(CMAKE_CUDA_FLAGS "${CMAKE_CUDA_FLAGS} -allow-unsupported-compiler" CACHE STRING "Flags used by the CUDA compiler" FORCE)
        endif()
        enable_language(CUDA)
        find_package(CUDAToolkit REQUIRED)
        set(FORMA_HAVE_CUDA ON)
        message(STATUS "FORMA: CUDA path tracer enabled (nvcc ${CMAKE_CUDA_COMPILER_VERSION})")
    elseif(FORMA_WITH_CUDA STREQUAL "ON")
        message(FATAL_ERROR "FORMA_WITH_CUDA=ON but nvcc was not found (set CUDA_PATH)")
    else()
        message(STATUS "FORMA: CUDA toolkit not found; the path tracer will run on the CPU only")
    endif()
endif()

set(QT_NO_PRIVATE_MODULE_WARNING ON)
if(POLICY CMP0167)
    cmake_policy(SET CMP0167 NEW)
endif()
find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Quick QuickControls2 ShaderTools Svg Test Concurrent Network)
find_package(Qt6 REQUIRED COMPONENTS CorePrivate GuiPrivate)
# Qt declares its QVulkan* classes only where <vulkan/vulkan.h> is found at build time; without the
# headers FORMA would lose Vulkan adapter selection and GPU measurement, so stop here instead.
if(QT_FEATURE_vulkan AND NOT TARGET WrapVulkanHeaders::WrapVulkanHeaders)
    message(FATAL_ERROR "Vulkan headers not found: install the Vulkan SDK, or run "
        "tools/bootstrap_vulkan_headers.ps1 and configure from a shell set up by tools/env.ps1")
endif()
qt_standard_project_setup(REQUIRES 6.8)
qt_policy(SET QTP0004 NEW)

# Where FORMA looks for newer releases (Help > Check for updates, automatic check at start).
# A fork sets its own releases page; an empty value builds FORMA without the update check.
set(FORMA_UPDATE_URL "https://github.com/bonquifo/forma/releases" CACHE STRING
    "GitHub releases page that FORMA checks for updates (empty: no update check)")

find_package(gemmi CONFIG REQUIRED)

if(FORMA_WITH_RDKIT)
    find_package(Threads REQUIRED)
    find_package(Boost 1.81 CONFIG REQUIRED)
    find_package(rdkit CONFIG QUIET)
    if(NOT rdkit_FOUND)
        message(WARNING "RDKit not found: chemistry services fall back to built-in implementations")
        set(FORMA_WITH_RDKIT OFF)
    endif()
endif()

if(MSVC)
    add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX>:/W3;/permissive-;/Zc:__cplusplus;/utf-8;/MP;/bigobj;/wd4251;/wd4275>"
                        "$<$<COMPILE_LANGUAGE:CUDA>:-Xcompiler=/utf-8>")
    add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN _USE_MATH_DEFINES)
endif()

add_subdirectory(src)
if(FORMA_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
if(EXISTS ${PROJECT_SOURCE_DIR}/packaging/CMakeLists.txt)
    add_subdirectory(packaging)
endif()
