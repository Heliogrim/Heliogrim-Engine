# Setup
make_test_project(
		TEST_NAME Engine.Physics.Test
		LIBRARIES
		${PROJECT_NAME}::Engine.Physics
		${PROJECT_NAME}::Engine.Physics.Jolt
		${PROJECT_NAME}::Engine.Physics.Schedule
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
