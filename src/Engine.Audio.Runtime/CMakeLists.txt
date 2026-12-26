# Setup
make_library_project(
		LIB_NAME Engine.Audio.Runtime
		LIB_FOLDER "${IDE_FOLDER}/Engine/Audio"
		LIBRARIES
		${PROJECT_NAME}::Engine.Asserts
		${PROJECT_NAME}::Engine.Async
		${PROJECT_NAME}::Engine.Audio.Dsp
		${PROJECT_NAME}::Engine.Common
		${PROJECT_NAME}::Engine.Config
		${PROJECT_NAME}::Engine.Logging
		${PROJECT_NAME}::Engine.Memory
		${PROJECT_NAME}::Engine.Observability
		${PROJECT_NAME}::Engine.Scheduler
)
