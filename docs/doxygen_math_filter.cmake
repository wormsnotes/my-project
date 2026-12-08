# Doxygen keeps the original file path for links, while source Markdown uses $$.
file(READ "${CMAKE_ARGV3}" MATH_SOURCE)
string(REGEX REPLACE "\\$\\$\n([^$]*)\n\\$\\$" "\\\\f[\n\\1\n\\\\f]" MATH_DOXYGEN "${MATH_SOURCE}")
execute_process(COMMAND "${CMAKE_COMMAND}" -E echo_append "${MATH_DOXYGEN}"
    COMMAND_ERROR_IS_FATAL ANY)
