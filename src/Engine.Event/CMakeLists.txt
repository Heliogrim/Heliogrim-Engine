
# Setup
make_library_project(
        LIB_NAME Engine.Event
        MODULE
        LIB_FOLDER "${IDE_FOLDER}/Engine/Event"
        LIBRARIES
		${PROJECT_NAME}::Engine.Common
		${PROJECT_NAME}::Engine.Asserts
		${PROJECT_NAME}::Engine.Async
		${PROJECT_NAME}::Engine.Scheduler
)