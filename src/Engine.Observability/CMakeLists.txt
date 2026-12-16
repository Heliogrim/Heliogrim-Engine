# Setup
make_library_project(
		LIB_NAME Engine.Observability
		LIB_FOLDER "${IDE_FOLDER}/Engine/Utils"
		# Static: OBJECT consumers (e.g. RenderGraph) do not propagate objects; never also link Scheduler/Logging objects into a target pulling this archive's copies (LNK2005).
		FORCE_TYPE_STATIC ON
		LIBRARIES
		${PROJECT_NAME}::Engine.Asserts
		${PROJECT_NAME}::Engine.Common
		${PROJECT_NAME}::Engine.Diagnostics
		${PROJECT_NAME}::Engine.Logging
		${PROJECT_NAME}::Engine.Memory
		${PROJECT_NAME}::Engine.Scheduler
)
