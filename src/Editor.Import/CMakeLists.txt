# Setup
make_library_project(
		LIB_NAME Editor.Import
		MODULE
		LIB_FOLDER "${IDE_FOLDER}/Editor/Import"
		LIBRARIES
		${PROJECT_NAME}::Engine.Common
		${PROJECT_NAME}::Engine.Diagnostics
		${PROJECT_NAME}::Engine.Assets
		${PROJECT_NAME}::Engine.Assets.System
		${PROJECT_NAME}::Engine.Assets.Type
		${PROJECT_NAME}::Engine.Storage.System
		${PROJECT_NAME}::Engine.Serialization
		${PROJECT_NAME}::Engine.Graphics.Loader
		${PROJECT_NAME}::Editor.Graphics.Loader
		${PROJECT_NAME}::Engine.Scheduler
		${PROJECT_NAME}::Engine.Filesystem
		${PROJECT_NAME}::Engine.Crypto
		${PROJECT_NAME}::Engine.Resource.Archive
		${PROJECT_NAME}::Engine.Asserts
		${PROJECT_NAME}::External-meshoptimizer
		${PROJECT_NAME}::External-mikktspace
)
