
# Setup
make_library_project(
		LIB_NAME Engine.Scheduler.Runtime
		MODULE
		LIB_FOLDER "${IDE_FOLDER}/Engine/Schedule"
		LIBRARIES
		${PROJECT_NAME}::Engine.Asserts
		${PROJECT_NAME}::Engine.Common
		${PROJECT_NAME}::Engine.Config
		${PROJECT_NAME}::Engine.Core
		${PROJECT_NAME}::Engine.Logging
		${PROJECT_NAME}::Engine.Reflect
		${PROJECT_NAME}::Engine.Scheduler
		$<$<PLATFORM_ID:Windows>:Synchronization.lib>
)
