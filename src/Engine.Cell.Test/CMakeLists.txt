
# Setup
make_test_project(
		TEST_NAME Engine.Cell.Test
		LIBRARIES
		${PROJECT_NAME}::Engine.ACS
		${PROJECT_NAME}::Engine.ACS.Schedule
		${PROJECT_NAME}::Engine.Asserts
		${PROJECT_NAME}::Engine.Cell
		${PROJECT_NAME}::Engine.Cell.Schedule
		${PROJECT_NAME}::Engine.Common
		${PROJECT_NAME}::Engine.Core
		${PROJECT_NAME}::Engine.Diagnostics
		${PROJECT_NAME}::Engine.Event
		${PROJECT_NAME}::Engine.Level
		${PROJECT_NAME}::Engine.Logging
		${PROJECT_NAME}::Engine.Reflect
		${PROJECT_NAME}::Engine.Scene
		${PROJECT_NAME}::Engine.Scene.Schedule
		${PROJECT_NAME}::Engine.Scheduler
		${PROJECT_NAME}::Heliogrim.Actors
		${PROJECT_NAME}::Heliogrim
)
