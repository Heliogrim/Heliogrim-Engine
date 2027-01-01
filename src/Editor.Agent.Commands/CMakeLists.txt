# Setup
make_library_project(
		LIB_NAME "Editor.Agent.Commands"
		MODULE
		LIB_FOLDER "${IDE_FOLDER}/Editor/Agent"
		LIBRARIES
		${PROJECT_NAME}::Editor.Action
		${PROJECT_NAME}::Editor.Agent
		${PROJECT_NAME}::Editor.Agent.Protocol
		${PROJECT_NAME}::Editor.UI.Main
		${PROJECT_NAME}::Engine.Async
		${PROJECT_NAME}::Engine.Cli
		${PROJECT_NAME}::Engine.Common
		${PROJECT_NAME}::Engine.Config
		${PROJECT_NAME}::Engine.Core
		${PROJECT_NAME}::Engine.Diagnostics
		${PROJECT_NAME}::Engine.Logging
		${PROJECT_NAME}::Engine.Reflow
		${PROJECT_NAME}::Engine.Reflow.Uikit
		${PROJECT_NAME}::Engine.Scheduler
)
