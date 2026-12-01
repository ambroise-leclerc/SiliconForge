# Makes the project directory of UI-CircuitEditorFiles (tests/ui/circuit-editor-files.spec.js): a copy of
# circuits/arduino-demo.json, which the test checks it never writes. Run before each execution of the test (a fixture),
# since the test saves circuits there.
#   cmake -DSOURCE=<source directory> -DPROJECT=<directory> -P CircuitFilesProject.cmake
file(REMOVE_RECURSE ${PROJECT})
file(READ ${SOURCE}/circuits/arduino-demo.json demo)
file(CONFIGURE OUTPUT ${PROJECT}/circuits/arduino-demo.json CONTENT "${demo}" @ONLY NEWLINE_STYLE UNIX)
