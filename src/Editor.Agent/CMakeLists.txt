# Setup
make_library_project(
		LIB_NAME "Editor.Agent"
		MODULE
		LIB_FOLDER "${IDE_FOLDER}/Editor/Agent"
		LIBRARIES
		${PROJECT_NAME}::Editor.Agent.Protocol
		${PROJECT_NAME}::Engine.Async
		${PROJECT_NAME}::Engine.Cli
		${PROJECT_NAME}::Engine.Common
		${PROJECT_NAME}::Engine.Diagnostics
		${PROJECT_NAME}::Engine.Logging
)
