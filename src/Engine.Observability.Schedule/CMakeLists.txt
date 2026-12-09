# Setup
make_library_project(
		LIB_NAME Engine.Observability.Schedule
		LIB_FOLDER "${IDE_FOLDER}/Engine"
		# Static: OBJECT consumers (Editor.Core, Core.Game) do not propagate objects to the test executables linking them.
		FORCE_TYPE_STATIC ON
		LIBRARIES
		${PROJECT_NAME}::Engine.Common
		${PROJECT_NAME}::Engine.Core
		${PROJECT_NAME}::Engine.Diagnostics
		${PROJECT_NAME}::Engine.Logging
		${PROJECT_NAME}::Engine.Observability
)
