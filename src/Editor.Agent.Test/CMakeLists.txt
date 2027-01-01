# Setup
make_test_project(
		TEST_NAME Editor.Agent.Test
		LIBRARIES
		${PROJECT_NAME}::Editor.Agent
		${PROJECT_NAME}::Editor.Agent.Protocol
		${PROJECT_NAME}::Engine.Cli
		${PROJECT_NAME}::Engine.Common
		${PROJECT_NAME}::Engine.Logging
		${PROJECT_NAME}::Engine.Asserts
		${PROJECT_NAME}::Engine.Async
		${PROJECT_NAME}::Engine.Scheduler
		${PROJECT_NAME}::Heliogrim
		${PROJECT_NAME}::Engine.Diagnostics
		${PROJECT_NAME}::Engine.Pedantic
)
