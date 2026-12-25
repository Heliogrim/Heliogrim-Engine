
# Setup
# shortcut: CellStreamingStage.cpp imports Engine.ACS.Schedule and Engine.Scene.Schedule as stage-ordering anchors, drop when pipeline ordering no longer names the other pipelines (gate 8b)
make_library_project(
		LIB_NAME Engine.Cell.Schedule
		LIBRARIES
		${PROJECT_NAME}::Engine.Cell
		${PROJECT_NAME}::Engine.ACS.Schedule
		${PROJECT_NAME}::Engine.Scene.Schedule
		${PROJECT_NAME}::Engine.Scheduler
		${PROJECT_NAME}::Engine.Observability
		${PROJECT_NAME}::Engine.Common
		${PROJECT_NAME}::Engine.Core
)
