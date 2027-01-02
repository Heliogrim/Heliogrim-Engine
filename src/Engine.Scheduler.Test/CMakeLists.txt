
# Setup
make_test_project(
		TEST_NAME Engine.Scheduler.Test
		LIBRARIES
		${PROJECT_NAME}::Engine.Reflow.Schedule
		${PROJECT_NAME}::Engine.Physics.Schedule
		${PROJECT_NAME}::Engine.Input.Schedule
		${PROJECT_NAME}::Engine.Graphics.Schedule
		${PROJECT_NAME}::Engine.Core.Schedule
		${PROJECT_NAME}::Engine.ACS.Schedule
		${PROJECT_NAME}::Engine.Scene.Schedule
		${PROJECT_NAME}::Engine.Cell.Schedule
		${PROJECT_NAME}::Engine.Audio.Schedule
		${PROJECT_NAME}::Engine.Asserts
		${PROJECT_NAME}::Engine.Async
		${PROJECT_NAME}::Engine.Cell
		${PROJECT_NAME}::Engine.Common
		${PROJECT_NAME}::Engine.Config
		${PROJECT_NAME}::Engine.Config.Providers
		${PROJECT_NAME}::Engine.Core
		${PROJECT_NAME}::Engine.Event
		${PROJECT_NAME}::Engine.Logging
		${PROJECT_NAME}::Engine.Scheduler
		${PROJECT_NAME}::Engine.Observability
		${PROJECT_NAME}::Heliogrim
)
