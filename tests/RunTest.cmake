# Runs one QtTest executable, writing plain-text and JUnit reports next to the
# binary, then echoes the text report so CTest shows it (QtTest's stdout is not
# always forwarded through pipes on Windows CI shells).
#   cmake -DEXE=<path> -DNAME=<name> -DOUT=<dir> -P RunTest.cmake
file(MAKE_DIRECTORY "${OUT}")
execute_process(
    COMMAND "${EXE}" -o "${OUT}/${NAME}.txt,txt" -o "${OUT}/${NAME}.xml,junitxml"
    RESULT_VARIABLE rc)
if(EXISTS "${OUT}/${NAME}.txt")
    file(READ "${OUT}/${NAME}.txt" report)
    message("${report}")
endif()
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "${NAME} failed (exit ${rc})")
endif()
