# Setup
make_test_project(
		TEST_NAME Engine.Memory.Test
		LIBRARIES
		${PROJECT_NAME}::Engine.Memory
		${PROJECT_NAME}::Engine.Asserts
		${PROJECT_NAME}::Engine.Common
)
