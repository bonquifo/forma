function(forma_add_test name)
    qt_add_executable(${name} ${name}.cpp TestUtil.h)
    target_link_libraries(${name} PRIVATE forma_core Qt6::Test ${ARGN})
    target_compile_definitions(${name} PRIVATE FORMA_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")
    set_target_properties(${name} PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/tests)
    add_test(NAME ${name} COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:${name}> -DNAME=${name}
             -DOUT=${PROJECT_BINARY_DIR}/test-reports -P ${CMAKE_CURRENT_SOURCE_DIR}/RunTest.cmake)
    set_tests_properties(${name} PROPERTIES ENVIRONMENT "PATH=${QT6_INSTALL_PREFIX}/${QT6_INSTALL_BINS}\;$ENV{PATH}" TIMEOUT 600)
endfunction()

forma_add_test(tst_crystal)
forma_add_test(tst_chemistry)
forma_add_test(tst_orbital)
forma_add_test(tst_io)
forma_add_test(tst_jobs)
# GPU detection, tiers, limits and CUDA/CPU path-tracer parity (CUDA cases skip without a device)
forma_add_test(tst_gpu forma_render)

if(TARGET forma AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/gui/CMakeLists.txt)
    add_subdirectory(gui)
endif()

# Offline compute benchmark (orbital grids, path tracer); built with the tests, not run by CTest.
qt_add_executable(bench_pathtracer bench/bench_pathtracer.cpp)
target_link_libraries(bench_pathtracer PRIVATE forma_render forma_core)
set_target_properties(bench_pathtracer PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/tests)
