
# Setup
make_library_project(
		LIB_NAME Engine.Module
		LIB_FOLDER "${IDE_FOLDER}/Engine/Core"
		LIBRARIES ${PROJECT_NAME}::Engine.Common ${PROJECT_NAME}::Engine.Asserts ${PROJECT_NAME}::Engine.Reflect
)
