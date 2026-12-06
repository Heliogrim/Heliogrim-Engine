# Setup
make_test_project(
		TEST_NAME Editor.Import.Gltf.Test
		LIBRARIES
		${PROJECT_NAME}::Editor.Import
		${PROJECT_NAME}::Editor.Import.Gltf
		${PROJECT_NAME}::Engine.Asserts
		${PROJECT_NAME}::Engine.Common
		${PROJECT_NAME}::Engine.Diagnostics
		${PROJECT_NAME}::Engine.Filesystem
		${PROJECT_NAME}::External-cgltf
		${PROJECT_NAME}::External-meshoptimizer
)
