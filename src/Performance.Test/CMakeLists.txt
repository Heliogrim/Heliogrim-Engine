
# Setup
make_test_project(
		TEST_NAME Performance.Test
		LIBRARIES
		${PROJECT_NAME}::Engine.ACS
		${PROJECT_NAME}::Engine.ACS.Reactor
		${PROJECT_NAME}::Engine.Async
		${PROJECT_NAME}::Engine.Scheduler
		${PROJECT_NAME}::Engine.Serialization
		${PROJECT_NAME}::Engine.Common
		${PROJECT_NAME}::Engine.Resource.Archive
		${PROJECT_NAME}::Heliogrim
		${PROJECT_NAME}::Engine.Assets ${PROJECT_NAME}::Engine.Assets.Type
)