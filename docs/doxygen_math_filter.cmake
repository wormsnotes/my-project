# Preserve the Markdown source path for links and translate GitHub math syntax.
file(READ "${CMAKE_ARGV3}" MATH_SOURCE)
string(REGEX REPLACE "```math\n([^`]*)\n```" "\\\\f[\n\\1\n\\\\f]" MATH_SOURCE "${MATH_SOURCE}")
string(REGEX REPLACE "\\$`([^`]+)`\\$" "\\\\f$\\1\\\\f$" MATH_SOURCE "${MATH_SOURCE}")
# Keep support for existing display expressions delimited by $$.
string(REGEX REPLACE "\\$\\$\n([^$]*)\n\\$\\$" "\\\\f[\n\\1\n\\\\f]" MATH_DOXYGEN "${MATH_SOURCE}")
execute_process(COMMAND "${CMAKE_COMMAND}" -E echo_append "${MATH_DOXYGEN}"
    COMMAND_ERROR_IS_FATAL ANY)
