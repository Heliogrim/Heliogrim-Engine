
# Setup
# shortcut: bundles that link back to Engine.ACS are linked as `.Module`,
# drop when Engine.Core and Engine.Serialization no longer link it
make_library_project(
		LIB_NAME Engine.ACS
		LIBRARIES
		${PROJECT_NAME}::Engine.Async
		${PROJECT_NAME}::Engine.Scheduler
		${PROJECT_NAME}::Engine.Common
		${PROJECT_NAME}::Engine.Asserts
		${PROJECT_NAME}::Engine.Logging
		${PROJECT_NAME}::Engine.Reflect
		${PROJECT_NAME}::Engine.Assets.Module
		${PROJECT_NAME}::Engine.Core.Module
		${PROJECT_NAME}::Engine.Resource.Archive
		${PROJECT_NAME}::Engine.Serialization.Module
		${PROJECT_NAME}::Engine.Serialization.Structures.Module
)
# shortcut: Actor/Actor.cpp imports Engine.Scene, which links Engine.ACS,
# drop when component registration moves above ACS
target_link_libraries(${PROJECT_NAME}-Engine.ACS PRIVATE ${PROJECT_NAME}::Engine.Scene.Module)
