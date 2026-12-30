# Makes a project directory that holds nothing but a .gitignore, for UI-StartDesign (tests/ui/start-design.spec.js): the test starts a design in it.
# It is a Git repository of its own when `git` is installed: the build tree is ignored by the repository of the
# sources, which would list none of the files the test creates. Run before each execution of the test (a fixture).
#   cmake -DPROJECT=<directory> -P EmptyProject.cmake
file(REMOVE_RECURSE ${PROJECT})
file(MAKE_DIRECTORY ${PROJECT})
# A file of the project that a started design also names: it is kept as it is.
file(CONFIGURE OUTPUT ${PROJECT}/.gitignore CONTENT "*.log\n" @ONLY NEWLINE_STYLE UNIX)
find_program(GIT git)
if(GIT)
    execute_process(COMMAND ${GIT} init -q WORKING_DIRECTORY ${PROJECT} RESULT_VARIABLE result)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "git init failed in ${PROJECT}")
    endif()
endif()
