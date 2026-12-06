# Setup
make_library_project(
		LIB_NAME Editor.Import.Gltf
		MODULE
		LIB_FOLDER "${IDE_FOLDER}/Editor/Import"
		# Pulls the C `cgltf.h` into its includers; only the .cpp files use it.
		MODULE_EXCLUDE
		Editor.Import.Gltf/GltfAccessors.hpp
		LIBRARIES
		${PROJECT_NAME}::Editor.Import
		${PROJECT_NAME}::Engine.Common
		${PROJECT_NAME}::Engine.Diagnostics
		${PROJECT_NAME}::Engine.Filesystem
		${PROJECT_NAME}::Engine.Asserts
		${PROJECT_NAME}::External-cgltf
		${PROJECT_NAME}::External-meshoptimizer
)
