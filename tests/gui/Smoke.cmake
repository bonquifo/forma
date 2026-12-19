# Runs FORMA in screenshot mode and fails unless it exits cleanly with a
# plausible PNG and no QML errors on stderr.
#   cmake -DEXE=<FORMA.exe> -DSCENE=<key> -DOUT=<png> -P Smoke.cmake
file(REMOVE "${OUT}")
string(TIMESTAMP t0 "%s")
# Up to 180 s to settle: Windows' software rasterizer on a 2-core CI machine needs about a minute for
# the orbital volume; a scene that never settles is still caught.
execute_process(COMMAND "${EXE}" --screenshot "${OUT}" --scene "${SCENE}" --size 1280x800 --no-recovery --settle-timeout 180
                RESULT_VARIABLE rc ERROR_VARIABLE err OUTPUT_VARIABLE out TIMEOUT 270)
string(TIMESTAMP t1 "%s")
math(EXPR secs "${t1} - ${t0}")
message("${err}elapsed ${secs} s")
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "FORMA exited with ${rc}")
endif()
if(NOT EXISTS "${OUT}")
    message(FATAL_ERROR "no screenshot written")
endif()
file(SIZE "${OUT}" sz)
if(sz LESS 50000)
    message(FATAL_ERROR "screenshot suspiciously small (${sz} bytes)")
endif()
string(REGEX MATCH "qrc:/[^ ]+\\.qml:[0-9]+" qmlerr "${err}")
if(qmlerr)
    message(FATAL_ERROR "QML warning/error reported: ${qmlerr}")
endif()
# The app grabs the window at --settle-timeout even if the scene never settles; it reports which it was.
if(NOT err MATCHES ": ok, settled after")
    message(FATAL_ERROR "scene did not settle (took ${secs} s)")
endif()
