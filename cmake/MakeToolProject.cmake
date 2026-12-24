include_guard(GLOBAL)

# A command line tool `Tool.<TOOL_NAME>` from the sources in `src/Tool.<TOOL_NAME>.Main`
function(make_tool_project)
	cmake_parse_arguments(args "" "TOOL_NAME" "LIBRARIES" ${ARGN})

	make_app_project(
			APP_NAME "Tool.${args_TOOL_NAME}"
			APP_FOLDER "${IDE_FOLDER}/Tools"
			LIB_NAME "Tool.${args_TOOL_NAME}.Main"
			LIB_FOLDER "${IDE_FOLDER}/Tools"
			SOURCE "Tool.${args_TOOL_NAME}.Main"
			LIBRARIES
			${PROJECT_NAME}::Engine.Asserts
			${PROJECT_NAME}::Engine.Cli
			${PROJECT_NAME}::Engine.Common
			${PROJECT_NAME}::Engine.Diagnostics
			${args_LIBRARIES}
	)

	# Arguments and file names are UTF-8, whatever the ANSI code page of the machine is
	if (WIN32)
		name_to_target(app_target "Tool.${args_TOOL_NAME}")
		target_sources(${app_target} PRIVATE "${PROJECT_SOURCE_DIR}/cmake/tool.manifest")
	endif ()
endfunction()
