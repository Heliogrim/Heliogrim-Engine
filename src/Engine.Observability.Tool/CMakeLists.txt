# Setup
make_library_project(
		LIB_NAME Engine.Observability.Tool
		LIB_FOLDER "${IDE_FOLDER}/Engine/Utils"
		LIBRARIES
		${PROJECT_NAME}::Engine.Asserts
		${PROJECT_NAME}::Engine.Common
		${PROJECT_NAME}::Engine.Diagnostics
		${PROJECT_NAME}::Engine.Observability
)
