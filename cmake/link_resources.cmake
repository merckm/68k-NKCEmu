# Links the resources directory into the binary directory (called as POST_BUILD step).
# An existing real directory is kept (it may contain modified disk images).
# No return() here: older CMake versions (3.10) fail on return() in a -P script.
if(IS_SYMLINK "${DST}")
    # already linked
elseif(EXISTS "${DST}")
    message(WARNING "${DST} is a directory, not linked to ${SRC}. Delete it to use the link.")
else()
    execute_process(COMMAND "${CMAKE_COMMAND}" -E create_symlink "${SRC}" "${DST}" RESULT_VARIABLE result)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "Unable to link ${DST} to ${SRC}")
    endif()
endif()
