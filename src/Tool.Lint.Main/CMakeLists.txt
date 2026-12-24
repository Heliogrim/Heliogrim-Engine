# Setup
# not `make_tool_project(TOOL_NAME Lint)`: its program target would be the name of the Tool.Lint library
make_app_project(
		APP_NAME "Tool.Linter"
		APP_FOLDER "${IDE_FOLDER}/Tools"
		LIB_NAME "Tool.Lint.Main"
		LIB_FOLDER "${IDE_FOLDER}/Tool"
		SOURCE "Tool.Lint.Main"
		LIBRARIES
		${PROJECT_NAME}::Engine.Asserts
		${PROJECT_NAME}::Engine.Cli
		${PROJECT_NAME}::Engine.Common
		${PROJECT_NAME}::Engine.Diagnostics
		${PROJECT_NAME}::Engine.Pedantic
		${PROJECT_NAME}::Tool.Lint
)

if (WIN32)
	name_to_target(app_target "Tool.Linter")
	target_sources(${app_target} PRIVATE "${PROJECT_SOURCE_DIR}/cmake/tool.manifest")
endif ()
