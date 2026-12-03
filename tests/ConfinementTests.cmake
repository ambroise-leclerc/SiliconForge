# The writes of a program of the agent terminal (#173): through a shell, as the terminal runs it. Inside the project they
# succeed; outside it, by a relative path, an absolute one, a symbolic link, a hard link or a child process, they fail.
# Where the platform does not confine, the launcher refuses to run the program at all.
#
# cmake -DCONFINE=<siliconforge_confine> -DWORK=<directory outside the temporary directories> -P ConfinementTests.cmake

file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}/project" "${WORK}/state-parent")
file(WRITE "${WORK}/outside.txt" "kept\n")

if(WIN32)
    execute_process(COMMAND "${CONFINE}" --write "${WORK}/project" -- cmd.exe /c "echo ran> ${WORK}/project/ran.txt"
        RESULT_VARIABLE result ERROR_VARIABLE errors)
    if(NOT result EQUAL 126 OR EXISTS "${WORK}/project/ran.txt")
        message(FATAL_ERROR "Windows does not confine: the program must not run (exit ${result}) ${errors}")
    endif()
    return()
endif()

function(confined script expected)
    execute_process(COMMAND "${CONFINE}" --write "${WORK}/project" --state "${WORK}/state-parent/state"
            --file "${WORK}/listed.txt" -- /bin/sh -c "${script}"
        WORKING_DIRECTORY "${WORK}/project" RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
    if(expected STREQUAL "allowed" AND NOT result EQUAL 0)
        message(FATAL_ERROR "should succeed: ${script}\nexit ${result}: ${output}${errors}")
    endif()
    if(expected STREQUAL "refused" AND (result EQUAL 0 OR result EQUAL 126))
        message(FATAL_ERROR "should be refused: ${script}\nexit ${result}: ${output}${errors}")
    endif()
endfunction()

file(WRITE "${WORK}/listed.txt" "")
confined("echo a > inside.txt && mkdir d && mv inside.txt d/ && rm d/inside.txt && rmdir d" allowed)
confined("echo a > '${WORK}/state-parent/state/s' && echo a > '${WORK}/listed.txt' && echo a > /dev/null" allowed)
confined("echo no > ../escaped.txt" refused)
confined("echo no > '${WORK}/absolute.txt'" refused)
confined("echo no >> '${WORK}/outside.txt'" refused)
confined(": > '${WORK}/outside.txt'" refused)
confined("rm -f '${WORK}/outside.txt'" refused)
confined("mv '${WORK}/outside.txt' taken.txt" refused)
confined("ln -s ../outside.txt link && echo no >> link" refused)
confined("ln -s .. up && echo no > up/through-link.txt" refused)
confined("ln ../outside.txt hard && echo no >> hard" refused)
confined("/bin/sh -c 'cd .. && /bin/sh -c \"echo no > child.txt\"'" refused)
confined("echo no > '${WORK}/state-parent/beside.txt'" refused)

file(READ "${WORK}/outside.txt" outside)
if(NOT outside STREQUAL "kept\n")
    message(FATAL_ERROR "outside.txt was changed: ${outside}")
endif()
foreach(name escaped.txt absolute.txt through-link.txt child.txt state-parent/beside.txt)
    if(EXISTS "${WORK}/${name}")
        message(FATAL_ERROR "${name} was written outside the project")
    endif()
endforeach()
