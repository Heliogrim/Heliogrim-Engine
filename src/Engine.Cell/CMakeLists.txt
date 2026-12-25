
# Setup
# shortcut: each `.Module` entry links back to Engine.Cell through Engine.Core, and a hand-written module is its own provider, so linking the bundle cycles, drop when Engine.Core no longer imports Cell
make_library_project(
		LIB_NAME Engine.Cell
		LIB_FOLDER "${IDE_FOLDER}/Engine/Cell"
		LIBRARIES
		${PROJECT_NAME}::Engine.Filesystem.Module
		${PROJECT_NAME}::Engine.Serialization.Structures.Module
		${PROJECT_NAME}::Engine.Serialization.Module
		${PROJECT_NAME}::Engine.Async
		${PROJECT_NAME}::Engine.Scheduler
		${PROJECT_NAME}::Engine.Common
		${PROJECT_NAME}::Engine.Logging
		${PROJECT_NAME}::Engine.Reflect
		${PROJECT_NAME}::Engine.Core.Module
		${PROJECT_NAME}::Engine.Resource.Archive
		${PROJECT_NAME}::Engine.ACS.Module
		${PROJECT_NAME}::Engine.Scene.Module
		${PROJECT_NAME}::Engine.Storage.Registry.Module
		${PROJECT_NAME}::Engine.Assets.Module
		${PROJECT_NAME}::Engine.Level.Module
)
