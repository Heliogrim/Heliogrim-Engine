# Setup
make_test_project(
		TEST_NAME Engine.Memory.Test
		LIBRARIES
		${PROJECT_NAME}::Engine.Memory
		${PROJECT_NAME}::Engine.Asserts
		${PROJECT_NAME}::Engine.Async
		${PROJECT_NAME}::Engine.Common
		${PROJECT_NAME}::Engine.Config
		${PROJECT_NAME}::Engine.Core
		${PROJECT_NAME}::Engine.Event
		${PROJECT_NAME}::Engine.Logging
		${PROJECT_NAME}::Engine.Scheduler
		${PROJECT_NAME}::Heliogrim
)
target_include_directories(Heliogrim-Engine.Memory.Test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../Engine.Scheduler.Test)
