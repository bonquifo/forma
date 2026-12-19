# Integration tests: drive the real AppController (same code as the app) and
# smoke-test the packaged executable in screenshot mode. Label: gui.
qt_add_executable(tst_app tst_app.cpp ../TestUtil.h)
target_link_libraries(tst_app PRIVATE forma_appcore Qt6::Test)
target_compile_definitions(tst_app PRIVATE FORMA_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../data"
    FORMA_TEST_OUT_DIR="${PROJECT_BINARY_DIR}/test-reports")
set_target_properties(tst_app PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/tests)
add_test(NAME tst_app COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:tst_app> -DNAME=tst_app
         -DOUT=${PROJECT_BINARY_DIR}/test-reports -P ${CMAKE_CURRENT_SOURCE_DIR}/../RunTest.cmake)
set_tests_properties(tst_app PROPERTIES LABELS "gui" TIMEOUT 900
    ENVIRONMENT "PATH=${QT6_INSTALL_PREFIX}/${QT6_INSTALL_BINS}\;$ENV{PATH};FORMA_TEST_MODE=1")

# Render the same scenes with every available graphics API and compare against Direct3D 12.
qt_add_executable(tst_backends tst_backends.cpp)
target_link_libraries(tst_backends PRIVATE Qt6::Gui Qt6::Test)
target_compile_definitions(tst_backends PRIVATE FORMA_EXE="$<TARGET_FILE:forma>"
    FORMA_TEST_OUT_DIR="${PROJECT_BINARY_DIR}/test-reports")
set_target_properties(tst_backends PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/tests)
add_dependencies(tst_backends forma)
add_test(NAME tst_backends COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:tst_backends> -DNAME=tst_backends
         -DOUT=${PROJECT_BINARY_DIR}/test-reports -P ${CMAKE_CURRENT_SOURCE_DIR}/../RunTest.cmake)
set_tests_properties(tst_backends PROPERTIES LABELS "gui" TIMEOUT 900
    ENVIRONMENT "PATH=${QT6_INSTALL_PREFIX}/${QT6_INSTALL_BINS}\;$ENV{PATH}")

# Launch the real executable for each approved launch scene and check the rendered UI image.
foreach(scene silicon conformer orbital)
    add_test(NAME smoke_${scene}
             COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:forma> -DSCENE=${scene}
                     -DOUT=${PROJECT_BINARY_DIR}/test-reports/smoke_${scene}.png -P ${CMAKE_CURRENT_SOURCE_DIR}/Smoke.cmake)
    set_tests_properties(smoke_${scene} PROPERTIES LABELS "gui" TIMEOUT 300
        ENVIRONMENT "PATH=${QT6_INSTALL_PREFIX}/${QT6_INSTALL_BINS}\;$ENV{PATH}")
endforeach()
