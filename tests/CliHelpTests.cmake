# Help does not hide invalid options, in either order.
foreach(first IN ITEMS --help --option-invalide)
    if(first STREQUAL "--help")
        set(second --option-invalide)
    else()
        set(second --help)
    endif()
    execute_process(COMMAND "${APP}" "${first}" "${second}"
        RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error)
    if(NOT result EQUAL 1 OR NOT output MATCHES "Usage: siliconforge" OR NOT error MATCHES "Unknown argument: --option-invalide")
        message(FATAL_ERROR "Unexpected help/error contract: ${result}\n${output}\n${error}")
    endif()
endforeach()

# --saas (ADR 0012): listed in the help, and refused where it makes no sense.
execute_process(COMMAND "${APP}" --help RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT result EQUAL 0 OR NOT output MATCHES "--saas" OR NOT output MATCHES "--workspace <dir>" OR NOT output MATCHES "--max-speed")
    message(FATAL_ERROR "The help does not describe --saas, --workspace and --max-speed: ${result}\n${output}\n${error}")
endif()
execute_process(COMMAND "${APP}" --saas --headless RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT result EQUAL 1 OR NOT error MATCHES "--saas serves the interface: it cannot be --headless")
    message(FATAL_ERROR "--saas --headless was not refused: ${result}\n${output}\n${error}")
endif()
foreach(arguments IN ITEMS "--max-speed;2" "--saas;--max-speed;0" "--saas;--max-speed;max" "--saas;--max-speed;nan" "--saas;--max-speed;inf")
    execute_process(COMMAND "${APP}" ${arguments} RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error)
    if(NOT result EQUAL 1 OR NOT error MATCHES "--max-speed")
        message(FATAL_ERROR "${arguments} was not refused: ${result}\n${output}\n${error}")
    endif()
endforeach()
# The sessions of the service (#93): their options are described, belong to --saas, and take sensible values.
foreach(option IN ITEMS "--data <dir>" "--max-sessions <n>" "--grace <seconds>" "--max-pending <n>" "--max-stored-sessions <n>" "--session-days <d>")
    execute_process(COMMAND "${APP}" --help RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error)
    string(FIND "${output}" "${option}" found)
    if(found EQUAL -1)
        message(FATAL_ERROR "The help does not describe ${option}:\n${output}")
    endif()
endforeach()
foreach(arguments IN ITEMS "--data;sessions" "--max-sessions;2" "--grace;5" "--saas;--workspace;w" "--saas;--max-sessions;0"
                           "--saas;--max-sessions;-1" "--saas;--max-sessions;2x" "--saas;--max-pending;0" "--saas;--max-stored-sessions;x"
                           "--saas;--grace;0" "--saas;--grace;nan" "--saas;--grace;inf" "--saas;--grace;max" "--saas;--session-days;-3"
                           "--saas;--session-days;40000" "--saas;--data;")
    execute_process(COMMAND "${APP}" ${arguments} RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error)
    if(NOT result EQUAL 1)
        message(FATAL_ERROR "${arguments} was not refused: ${result}\n${output}\n${error}")
    endif()
endforeach()

# The deployment of the service (#95): the public origin, and the options the environment gives to --saas only.
execute_process(COMMAND "${APP}" --help RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error)
foreach(text IN ITEMS "--origin <url>" "--ui <directory>" "SILICONFORGE_DATA" "SILICONFORGE_ORIGIN" "SILICONFORGE_MAX_SESSIONS")
    string(FIND "${output}" "${text}" found)
    if(found EQUAL -1)
        message(FATAL_ERROR "The help does not describe ${text}:\n${output}")
    endif()
endforeach()
foreach(arguments IN ITEMS "--origin;https://forge.example.org" "--saas;--origin;")
    execute_process(COMMAND "${APP}" ${arguments} RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error)
    if(NOT result EQUAL 1)
        message(FATAL_ERROR "${arguments} was not refused: ${result}\n${output}\n${error}")
    endif()
endforeach()
# An invalid origin is refused before the service listens.
execute_process(COMMAND "${APP}" --saas --port 0 --data "${CMAKE_CURRENT_BINARY_DIR}/cli-origin-data" --origin "not an origin"
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 10)
if(NOT result EQUAL 1)
    message(FATAL_ERROR "An invalid --origin was not refused: ${result}\n${output}\n${error}")
endif()
# A refused variable is named; the workstation does not read the variables of the service.
foreach(variable IN ITEMS "SILICONFORGE_GRACE=abc" "SILICONFORGE_MAX_SESSIONS=0" "SILICONFORGE_SESSION_DAYS=-1" "SILICONFORGE_MAX_SPEED=max")
    execute_process(COMMAND "${CMAKE_COMMAND}" -E env "${variable}" "${APP}" --saas
        RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 10)
    string(REGEX REPLACE "=.*" "" name "${variable}")
    if(NOT result EQUAL 1 OR NOT error MATCHES "${name}=")
        message(FATAL_ERROR "${variable} was not refused by name: ${result}\n${output}\n${error}")
    endif()
    execute_process(COMMAND "${CMAKE_COMMAND}" -E env "${variable}" "${APP}" --help
        RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 10)
    if(NOT result EQUAL 0 OR error MATCHES "refused")
        message(FATAL_ERROR "The workstation read ${variable}: ${result}\n${output}\n${error}")
    endif()
endforeach()
# An option of the command line replaces its variable, which is then not read.
execute_process(COMMAND "${CMAKE_COMMAND}" -E env SILICONFORGE_GRACE=abc "${APP}" --saas --grace 5 --help
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 10)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "--grace did not replace SILICONFORGE_GRACE: ${result}\n${output}\n${error}")
endif()
# The port of the MCP of the application (#245): described, and a port or nothing.
execute_process(COMMAND "${APP}" --help RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT output MATCHES "--mcp-port <port>")
    message(FATAL_ERROR "The help does not describe --mcp-port:\n${output}")
endif()
foreach(arguments IN ITEMS "--mcp-port;x" "--mcp-port;70000" "--mcp-port;-1" "--mcp-port;")
    execute_process(COMMAND "${APP}" ${arguments} RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 10)
    if(NOT result EQUAL 1)
        message(FATAL_ERROR "${arguments} was not refused: ${result}\n${output}\n${error}")
    endif()
endforeach()
# A token the person chooses for the agent is at least 32 characters long (#246): a shorter one is refused at start.
execute_process(COMMAND "${CMAKE_COMMAND}" -E env --unset=SILICONFORGE_MCP_URL SILICONFORGE_MCP_TOKEN=0123456789abcdef
                        "${APP}" --no-browser --port 0
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 10)
if(NOT result EQUAL 1 OR NOT error MATCHES "SILICONFORGE_MCP_TOKEN must be 32")
    message(FATAL_ERROR "A short token was not refused: ${result}\n${output}\n${error}")
endif()
