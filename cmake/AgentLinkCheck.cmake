include_guard(GLOBAL)

# Design section 12: only the editor and the tests of Editor.* may reach the agent bundles.

function(_agent_targets __dir __out)
    get_property(__targets DIRECTORY "${__dir}" PROPERTY BUILDSYSTEM_TARGETS)
    get_property(__subdirs DIRECTORY "${__dir}" PROPERTY SUBDIRECTORIES)
    foreach (__sub IN LISTS __subdirs)
        _agent_targets("${__sub}" __nested)
        list(APPEND __targets ${__nested})
    endforeach ()
    set(${__out} ${__targets} PARENT_SCOPE)
endfunction()

# Every target reachable over the link properties of __root.
function(_agent_closure __root __out)
    set(__pending ${__root})
    set(__seen "")
    while (__pending)
        list(POP_BACK __pending __target)
        foreach (__property LINK_LIBRARIES INTERFACE_LINK_LIBRARIES)
            get_target_property(__entries ${__target} ${__property})
            if (NOT __entries)
                continue()
            endif ()
            string(REGEX REPLACE "\\$<[A-Z_]+:" ";" __entries "${__entries}")
            string(REGEX MATCHALL "[A-Za-z_][A-Za-z0-9_.+:-]*" __names "${__entries}")
            foreach (__name IN LISTS __names)
                if (NOT TARGET ${__name})
                    continue()
                endif ()
                get_target_property(__aliased ${__name} ALIASED_TARGET)
                if (__aliased)
                    set(__name ${__aliased})
                endif ()
                if (NOT __name IN_LIST __seen)
                    list(APPEND __seen ${__name})
                    list(APPEND __pending ${__name})
                endif ()
            endforeach ()
        endforeach ()
    endwhile ()
    set(${__out} ${__seen} PARENT_SCOPE)
endfunction()

function(_agent_link_check)
    _agent_targets("${CMAKE_SOURCE_DIR}" __targets)
    set(__binaries "")
    set(__editorReaches "")
    foreach (__target IN LISTS __targets)
        get_target_property(__type ${__target} TYPE)
        set(__exempt FALSE)
        if (__target MATCHES "^${PROJECT_NAME}-(Editor\\.|Editor$|Tool\\.Agent\\.Test)")
            set(__exempt TRUE)
        endif ()

        _agent_closure(${__target} __closure)
        set(__agent ${__closure})
        list(FILTER __agent INCLUDE REGEX "(^|-)Editor\\.Agent(\\.Commands)?(\\.Module)?$")

        if (__target STREQUAL "${PROJECT_NAME}-Editor")
            set(__editorReaches ${__agent})
            string(APPEND __binaries "editor|$<TARGET_FILE:${__target}>\n")
        elseif (NOT __exempt)
            if (__agent)
                message(SEND_ERROR
                        "Agent link check: target '${__target}' links '${__agent}'. "
                        "Only the editor and the tests of Editor.* may reach the agent bundles.")
            endif ()
            if (__type MATCHES "^(EXECUTABLE|SHARED_LIBRARY|MODULE_LIBRARY)$")
                string(APPEND __binaries "other|$<TARGET_FILE:${__target}>\n")
            endif ()
        endif ()
    endforeach ()

    foreach (__bundle Editor.Agent Editor.Agent.Commands)
        if (NOT "${PROJECT_NAME}-${__bundle}" IN_LIST __editorReaches)
            message(SEND_ERROR
                    "Agent link check: the walk does not find '${__bundle}' in '${PROJECT_NAME}-Editor', "
                    "so it proves nothing about the other targets.")
        endif ()
    endforeach ()

    file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/AgentMarkerBinaries-$<CONFIG>.txt" CONTENT "${__binaries}")
    message(STATUS "Agent link check done")
endfunction()

# Deferred: targets and their module providers are complete only at the end of the top directory.
function(add_agent_checks)
    cmake_language(DEFER DIRECTORY "${CMAKE_SOURCE_DIR}" CALL _agent_link_check)
    add_test(
            NAME Editor.Agent.Marker
            COMMAND ${CMAKE_COMMAND}
            "-DLIST=${CMAKE_BINARY_DIR}/AgentMarkerBinaries-$<CONFIG>.txt"
            -P "${CMAKE_SOURCE_DIR}/cmake/AgentMarkerTest.cmake")

    add_test(
            NAME Editor.Agent.LinkCheck
            COMMAND ${CMAKE_COMMAND} --fresh -G "${CMAKE_GENERATOR}" "-DCMAKE_MAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}"
            -S "${CMAKE_SOURCE_DIR}/cmake/AgentLinkCheckFixture" -B "${CMAKE_BINARY_DIR}/AgentLinkCheckFixture"
    )
    set_tests_properties(Editor.Agent.LinkCheck PROPERTIES PASS_REGULAR_EXPRESSION
            "target 'Fixture-Engine\\.Bad' links")
endfunction()
