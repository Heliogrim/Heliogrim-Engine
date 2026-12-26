
# Setup
make_library_project(
	LIB_NAME
		Engine.Audio.Schedule
	LIBRARIES
		${PROJECT_NAME}::Engine.Audio
		${PROJECT_NAME}::Engine.Audio.Runtime
		${PROJECT_NAME}::Engine.Scene.Schedule
		${PROJECT_NAME}::Engine.Scheduler
		${PROJECT_NAME}::Engine.Observability
		${PROJECT_NAME}::Engine.Common
		${PROJECT_NAME}::Engine.Core
)
