# ---------------------------------------------------------------- shaders
# qsb has no #include support, so shared GLSL is inlined at build time:
# a line `//#include "file.glsl"` is replaced by the file's contents.
set(FORMA_SHADER_SRC ${CMAKE_CURRENT_SOURCE_DIR}/shaders)
set(FORMA_SHADER_GEN ${CMAKE_CURRENT_BINARY_DIR}/shaders)
set(FORMA_SHADERS
    sphere.vert sphere_main.frag sphere_pre.frag sphere_shadow.frag
    tube.vert tube_main.frag tube_pre.frag tube_shadow.frag
    mesh.vert mesh_main.frag mesh_pre.frag mesh_shadow.frag
    line.vert line.frag point.vert point.frag
    quad.vert background.frag ssao.frag blur.frag accum.frag post.frag
    ground.vert ground.frag volume.vert volume.frag)
file(GLOB FORMA_SHADER_INCLUDES ${FORMA_SHADER_SRC}/*.glsl)
set(FORMA_GENERATED_SHADERS)
foreach(s ${FORMA_SHADERS})
    add_custom_command(
        OUTPUT ${FORMA_SHADER_GEN}/${s}
        COMMAND ${CMAKE_COMMAND} -DIN=${FORMA_SHADER_SRC}/${s} -DOUT=${FORMA_SHADER_GEN}/${s} -DINC=${FORMA_SHADER_SRC}
                -P ${CMAKE_CURRENT_SOURCE_DIR}/InlineShader.cmake
        DEPENDS ${FORMA_SHADER_SRC}/${s} ${FORMA_SHADER_INCLUDES} ${CMAKE_CURRENT_SOURCE_DIR}/InlineShader.cmake
        COMMENT "Inlining shader ${s}")
    list(APPEND FORMA_GENERATED_SHADERS ${FORMA_SHADER_GEN}/${s})
endforeach()

add_library(forma_render STATIC
    GeometryCache.h GeometryCache.cpp
    SceneSnapshot.h SceneSnapshot.cpp
    Picking.h Picking.cpp
    Renderer.h Renderer.cpp
    ViewportItem.h ViewportItem.cpp
    PathTracer.h PathTracer.cpp
    GpuInfo.h GpuInfo.cpp
    GpuCalibration.h GpuCalibration.cpp
)
target_link_libraries(forma_render PUBLIC forma_core Qt6::Gui Qt6::GuiPrivate Qt6::Quick Qt6::Concurrent)
if(WIN32)
    target_link_libraries(forma_render PRIVATE dxgi)
endif()
if(FORMA_HAVE_CUDA)
    # Native code for Turing, Ampere, Ada and Blackwell, plus PTX that newer GPUs compile at first use.
    target_sources(forma_render PRIVATE PtCuda.h PtCuda.cu PtKernel.h)
    set_target_properties(forma_render PROPERTIES
        CUDA_ARCHITECTURES "75-real;80-real;86-real;89-real;120-real;75-virtual;120-virtual"
        CUDA_STANDARD 17
        CUDA_RUNTIME_LIBRARY Static)
    # approximate division for shading only; see the precision policy in PtKernel.h
    target_compile_options(forma_render PRIVATE "$<$<COMPILE_LANGUAGE:CUDA>:-prec-div=false;-lineinfo>")
    target_compile_definitions(forma_render PUBLIC FORMA_HAVE_CUDA=1)
    target_link_libraries(forma_render PUBLIC CUDA::cudart_static)
else()
    target_sources(forma_render PRIVATE PtCuda.h PtCudaStub.cpp PtKernel.h)
endif()
target_include_directories(forma_render PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)

qt_add_shaders(forma_render "forma_shaders"
    PREFIX "/shaders"
    BASE ${FORMA_SHADER_GEN}
    GLSL "330,300es"
    HLSL 50
    MSL 12
    FILES ${FORMA_GENERATED_SHADERS})
