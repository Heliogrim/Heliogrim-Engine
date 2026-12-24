# Setup
make_library_project(
		LIB_NAME Tool.Lint
		LIB_FOLDER "${IDE_FOLDER}/Tool"
		LIBRARIES
		${PROJECT_NAME}::Engine.Asserts
		${PROJECT_NAME}::Engine.Cli
		${PROJECT_NAME}::Engine.Common
		${PROJECT_NAME}::Engine.Diagnostics
)
