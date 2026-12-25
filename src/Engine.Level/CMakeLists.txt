
# Setup
# shortcut: each `.Module` entry links back to Engine.Level, and a hand-written module is its own provider, so linking the bundle cycles, drop when Engine.Core, Engine.ACS and Engine.Assets no longer import Level
make_library_project(
		LIB_NAME Engine.Level
		LIB_FOLDER "${IDE_FOLDER}/Engine/Level"
		LIBRARIES ${PROJECT_NAME}::Engine.Filesystem.Module ${PROJECT_NAME}::Engine.Serialization.Structures.Module ${PROJECT_NAME}::Engine.Serialization.Module ${PROJECT_NAME}::Engine.Async ${PROJECT_NAME}::Engine.Scheduler ${PROJECT_NAME}::Engine.Common ${PROJECT_NAME}::Engine.Reflect ${PROJECT_NAME}::Engine.Core.Module ${PROJECT_NAME}::Engine.Resource.Archive ${PROJECT_NAME}::Engine.ACS.Module ${PROJECT_NAME}::Engine.Scene.Module ${PROJECT_NAME}::Engine.Storage.Registry.Module ${PROJECT_NAME}::Engine.Assets.Module ${PROJECT_NAME}::Engine.Resource.Package.Module ${PROJECT_NAME}::Engine.Storage.Package.Module ${PROJECT_NAME}::Engine.IO.Dispatcher ${PROJECT_NAME}::Engine.Resource.Blob.Module
)
# shortcut: Level.cpp imports Engine.Assets.Type (LevelAsset) and Engine.Assets.Type links Engine.Level, drop when the level loader moves out of Engine.Level
target_link_libraries(${PROJECT_NAME}-Engine.Level PRIVATE ${PROJECT_NAME}::Engine.Assets.Type.Module)
