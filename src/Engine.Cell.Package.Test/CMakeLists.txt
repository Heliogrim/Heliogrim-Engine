
# Setup
make_test_project(
		TEST_NAME Engine.Cell.Package.Test
		LIBRARIES
		${PROJECT_NAME}::Engine.ACS
		${PROJECT_NAME}::Engine.Asserts
		${PROJECT_NAME}::Engine.Cell
		${PROJECT_NAME}::Engine.Cell.Package
		${PROJECT_NAME}::Engine.Common
		${PROJECT_NAME}::Engine.Config
		${PROJECT_NAME}::Engine.Core
		${PROJECT_NAME}::Engine.Crypto
		${PROJECT_NAME}::Engine.Diagnostics
		${PROJECT_NAME}::Engine.Event
		${PROJECT_NAME}::Engine.IO.Dispatcher
		${PROJECT_NAME}::Engine.Level
		${PROJECT_NAME}::Engine.Logging
		${PROJECT_NAME}::Engine.Reflect
		${PROJECT_NAME}::Engine.Resource.Archive
		${PROJECT_NAME}::Engine.Resource.Blob
		${PROJECT_NAME}::Engine.Resource.Package
		${PROJECT_NAME}::Engine.Scene
		${PROJECT_NAME}::Engine.Scheduler
		${PROJECT_NAME}::Engine.Serialization
		${PROJECT_NAME}::Engine.Storage.Action
		${PROJECT_NAME}::Engine.Storage.Boot
		${PROJECT_NAME}::Engine.Storage.Package
		${PROJECT_NAME}::Engine.Storage.Registry
		${PROJECT_NAME}::Engine.Storage.System
		${PROJECT_NAME}::Heliogrim.Actors
		${PROJECT_NAME}::Heliogrim
)
