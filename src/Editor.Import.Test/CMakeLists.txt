# Setup
make_test_project(
		TEST_NAME Editor.Import.Test
		LIBRARIES
		${PROJECT_NAME}::Editor.Import
		${PROJECT_NAME}::Engine.Asserts
		${PROJECT_NAME}::Engine.Common
		${PROJECT_NAME}::Engine.Diagnostics
		${PROJECT_NAME}::Engine.Filesystem
		${PROJECT_NAME}::Engine.Crypto
		${PROJECT_NAME}::Engine.Resource.Archive
		${PROJECT_NAME}::Engine.Serialization
		${PROJECT_NAME}::Engine.Logging
)
