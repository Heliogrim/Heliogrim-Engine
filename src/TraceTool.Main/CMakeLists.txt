# Setup
make_app_project(
		APP_NAME "TraceTool"
		APP_FOLDER "${IDE_FOLDER}/Tools"
		LIB_NAME "TraceTool.Main"
		LIB_FOLDER "${IDE_FOLDER}/Tools"
		SOURCE "TraceTool.Main"
		LIBRARIES
		${PROJECT_NAME}::Engine.Asserts
		${PROJECT_NAME}::Engine.Common
		${PROJECT_NAME}::Engine.Diagnostics
		${PROJECT_NAME}::Engine.Logging
		${PROJECT_NAME}::Engine.Observability
		${PROJECT_NAME}::Engine.Observability.Tool
		${PROJECT_NAME}::Engine.Scheduler
		${PROJECT_NAME}::Engine.Config
		${PROJECT_NAME}::Engine.Pedantic
)
