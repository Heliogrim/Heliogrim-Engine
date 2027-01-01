
# The counting operator-new hook exists only in the gate tree
set(__gate_libs)
if (HELIOGRIM_ALLOC_GATE)
	set(__gate_libs ${PROJECT_NAME}::Engine.Memory.Gate ${PROJECT_NAME}::Engine.Scheduler
			${PROJECT_NAME}::Engine.Config ${PROJECT_NAME}::Engine.Logging
			${PROJECT_NAME}::Engine.Diagnostics)
endif ()

# Setup
make_test_project(
		TEST_NAME Editor.UI.Test
		LIBRARIES
		${PROJECT_NAME}::Editor.Action
		${PROJECT_NAME}::Editor.Assets.Actions
		${PROJECT_NAME}::Editor.Assets.Default
		${PROJECT_NAME}::Editor.Boot
		${PROJECT_NAME}::Editor.Core
		${PROJECT_NAME}::Editor.Graphics.Event
		${PROJECT_NAME}::Editor.Graphics.Graphs
		${PROJECT_NAME}::Editor.Graphics.IO
		${PROJECT_NAME}::Editor.Graphics.Loader
		${PROJECT_NAME}::Editor.Scene
		${PROJECT_NAME}::Editor.Scene.Actions
		${PROJECT_NAME}::Editor.UI
		${PROJECT_NAME}::Editor.UI.Init
		${PROJECT_NAME}::Editor.UI.Main
		${PROJECT_NAME}::Editor.UI.Panel
		${PROJECT_NAME}::Editor.UI.Service
		${PROJECT_NAME}::Editor.UI.Theme
		${PROJECT_NAME}::Editor.UI.View
		${PROJECT_NAME}::Engine.ACS
		${PROJECT_NAME}::Engine.Assets
		${PROJECT_NAME}::Engine.Assets.Database
		${PROJECT_NAME}::Engine.Assets.System
		${PROJECT_NAME}::Engine.Assets.Type
		${PROJECT_NAME}::Engine.Async
		${PROJECT_NAME}::Engine.Cell
		${PROJECT_NAME}::Engine.Common
		${PROJECT_NAME}::Engine.Config
		${PROJECT_NAME}::Engine.Config.Providers
		${PROJECT_NAME}::Engine.Core
		${PROJECT_NAME}::Engine.Event
		${PROJECT_NAME}::Engine.Graphics.Components
		${PROJECT_NAME}::Engine.Graphics.Render.Passes
		${PROJECT_NAME}::Engine.Graphics.Scene
		${PROJECT_NAME}::Engine.Level
		${PROJECT_NAME}::Engine.Physics.Components
		${PROJECT_NAME}::Engine.Graphics.RenderGraph
		${PROJECT_NAME}::Engine.Graphics.RenderGraph.Device
		${PROJECT_NAME}::Engine.Graphics.RenderGraph.Renderer
		${PROJECT_NAME}::Engine.Reflow
		${PROJECT_NAME}::Engine.Reflow.Uikit
		${PROJECT_NAME}::Engine.Scene
		${PROJECT_NAME}::Engine.Scheduler
		${PROJECT_NAME}::Engine.Serialization
		${PROJECT_NAME}::Heliogrim
		${PROJECT_NAME}::Heliogrim.Actors
		${__gate_libs}
)
