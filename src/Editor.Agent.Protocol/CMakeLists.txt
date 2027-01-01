# Setup
make_library_project(
		LIB_NAME "Editor.Agent.Protocol"
		MODULE
		LIB_FOLDER "${IDE_FOLDER}/Editor/Agent"
		LIBRARIES
		${PROJECT_NAME}::Engine.Common
		${PROJECT_NAME}::Engine.Diagnostics
		${PROJECT_NAME}::External-ryml
)
