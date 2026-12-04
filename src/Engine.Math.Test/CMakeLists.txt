
# Setup
make_test_project(
		TEST_NAME Engine.Math.Test
		LIBRARIES
		${PROJECT_NAME}::Engine.Asserts
		${PROJECT_NAME}::Engine.Common ${PROJECT_NAME}::Engine.Common.Math
)