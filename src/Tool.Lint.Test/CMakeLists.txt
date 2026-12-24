# Setup
make_test_project(
		TEST_NAME Tool.Lint.Test
		LIBRARIES
		${PROJECT_NAME}::Tool.Lint
		${PROJECT_NAME}::Engine.Diagnostics
		${PROJECT_NAME}::Engine.Asserts
		${PROJECT_NAME}::Engine.Common
		${PROJECT_NAME}::Engine.Pedantic
)
