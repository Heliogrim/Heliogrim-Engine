
# Setup
make_library_project(
		LIB_NAME Engine.Cell.Package
		LIB_FOLDER "${IDE_FOLDER}/Engine/Cell"
		LIBRARIES
		${PROJECT_NAME}::Engine.Cell.Module
		${PROJECT_NAME}::Engine.Level.Module
		${PROJECT_NAME}::Engine.Common
		${PROJECT_NAME}::Engine.Diagnostics
		${PROJECT_NAME}::Engine.ACS.Module
		${PROJECT_NAME}::Engine.Assets.Module
		${PROJECT_NAME}::Engine.Resource.Archive
		${PROJECT_NAME}::Engine.Resource.Package.Module
		${PROJECT_NAME}::Engine.Storage.Package.Module
		${PROJECT_NAME}::Engine.IO.Dispatcher
		${PROJECT_NAME}::Engine.Resource.Blob.Module
		${PROJECT_NAME}::Engine.Serialization.Module
		${PROJECT_NAME}::Engine.Serialization.Structures.Module
		${PROJECT_NAME}::Engine.Scheduler
		${PROJECT_NAME}::Engine.Async
		${PROJECT_NAME}::Engine.Storage.Registry.Module
)
