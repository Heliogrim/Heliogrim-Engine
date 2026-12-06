
# Setup
make_test_project(
		TEST_NAME Engine.Crypto.Test
		LIBRARIES
		${PROJECT_NAME}::Engine.Common
		${PROJECT_NAME}::Engine.Crypto
		${PROJECT_NAME}::Engine.Asserts
)
