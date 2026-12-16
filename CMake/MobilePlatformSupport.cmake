# Keep mobile builds on the same portable menu, input and Apple engine support.
if(ANDROID OR SOH_APPLE_MOBILE)
    find_package(Git REQUIRED)
    set(mobile_platform_patch "${CMAKE_CURRENT_LIST_DIR}/patches/libultraship-apple.patch")
    set(mobile_platform_root "${CMAKE_SOURCE_DIR}/libultraship")
    execute_process(COMMAND "${GIT_EXECUTABLE}" apply --reverse --check "${mobile_platform_patch}"
        WORKING_DIRECTORY "${mobile_platform_root}" RESULT_VARIABLE mobile_platform_applied
        OUTPUT_QUIET ERROR_QUIET)
    if(NOT mobile_platform_applied EQUAL 0)
        execute_process(COMMAND "${GIT_EXECUTABLE}" apply --check "${mobile_platform_patch}"
            WORKING_DIRECTORY "${mobile_platform_root}" RESULT_VARIABLE mobile_platform_clean
            OUTPUT_QUIET ERROR_QUIET)
        if(NOT mobile_platform_clean EQUAL 0)
            # Existing mobile checkouts already have the original Apple platform patch.
            set(viewport_update "${CMAKE_CURRENT_LIST_DIR}/patches/libultraship-duo-viewport.patch")
            execute_process(COMMAND "${GIT_EXECUTABLE}" apply "${viewport_update}"
                WORKING_DIRECTORY "${mobile_platform_root}" RESULT_VARIABLE viewport_result OUTPUT_QUIET ERROR_QUIET)
            if(viewport_result EQUAL 0)
                execute_process(COMMAND "${GIT_EXECUTABLE}" apply --reverse --check "${mobile_platform_patch}"
                    WORKING_DIRECTORY "${mobile_platform_root}" RESULT_VARIABLE combined_result OUTPUT_QUIET ERROR_QUIET)
                if(combined_result EQUAL 0)
                    return()
                endif()
                execute_process(COMMAND "${GIT_EXECUTABLE}" apply --reverse "${viewport_update}"
                    WORKING_DIRECTORY "${mobile_platform_root}" COMMAND_ERROR_IS_FATAL ANY)
            endif()
            message(FATAL_ERROR "Mobile engine support does not match libultraship; preserve local changes and review the dependency.")
        endif()
        execute_process(COMMAND "${GIT_EXECUTABLE}" apply "${mobile_platform_patch}"
            WORKING_DIRECTORY "${mobile_platform_root}" RESULT_VARIABLE mobile_platform_result)
        if(NOT mobile_platform_result EQUAL 0)
            message(FATAL_ERROR "Could not apply mobile engine support")
        endif()
    endif()
endif()
