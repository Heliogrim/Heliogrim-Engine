# Setup
make_test_project(
		TEST_NAME Engine.Platform.Test
		LIBRARIES
		${PROJECT_NAME}::Engine.Platform
		${PROJECT_NAME}::Engine.Asserts
		${PROJECT_NAME}::Engine.Common
)
