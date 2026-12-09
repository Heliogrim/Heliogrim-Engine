# Setup
make_test_project(
		TEST_NAME Engine.Observability.Test
		LIBRARIES
		${PROJECT_NAME}::Engine.Observability
		${PROJECT_NAME}::Engine.Asserts
		${PROJECT_NAME}::Engine.Common
		${PROJECT_NAME}::Engine.Pedantic
)
