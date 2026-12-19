# Setup
make_test_project(
		TEST_NAME Engine.Module.Test
		LIBRARIES
		${PROJECT_NAME}::Engine.Asserts
		${PROJECT_NAME}::Engine.Common
		${PROJECT_NAME}::Engine.Module
		${PROJECT_NAME}::Engine.Reflect
)
