
# Setup
make_test_project(
		TEST_NAME Engine.ACS.Reactor.Test
		LIBRARIES
		${PROJECT_NAME}::Engine.ACS
		${PROJECT_NAME}::Engine.ACS.Reactor
		${PROJECT_NAME}::Engine.Asserts
		${PROJECT_NAME}::Engine.Common
		${PROJECT_NAME}::Heliogrim
)
