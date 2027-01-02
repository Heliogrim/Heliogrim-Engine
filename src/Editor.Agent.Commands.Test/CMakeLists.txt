
# Setup
make_test_project(
		TEST_NAME Editor.Agent.Commands.Test
		LIBRARIES
		${PROJECT_NAME}::Editor.Agent
		${PROJECT_NAME}::Editor.Agent.Commands
		${PROJECT_NAME}::Editor.Agent.Protocol
		${PROJECT_NAME}::Engine.Cli
		${PROJECT_NAME}::Engine.Logging
		${PROJECT_NAME}::Engine.Asserts
		${PROJECT_NAME}::Engine.Reflow.Uikit
		${PROJECT_NAME}::Engine.Pedantic
		${PROJECT_NAME}::Editor.Action
		${PROJECT_NAME}::Editor.Assets.Actions
		${PROJECT_NAME}::Editor.Assets.Default
		${PROJECT_NAME}::Editor.Boot
		${PROJECT_NAME}::Engine.Graphics.RenderGraph
		${PROJECT_NAME}::Engine.Graphics.RenderGraph.Device
		${PROJECT_NAME}::Engine.Graphics.RenderGraph.Renderer
		${PROJECT_NAME}::Engine.Graphics.Render.Passes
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
		${PROJECT_NAME}::Engine.Assets.Type
		${PROJECT_NAME}::Engine.Async
		${PROJECT_NAME}::Engine.Common
		${PROJECT_NAME}::Engine.Config
		${PROJECT_NAME}::Engine.Config.Providers
		${PROJECT_NAME}::Engine.Core
		${PROJECT_NAME}::Engine.Core.Schedule
		${PROJECT_NAME}::Engine.Diagnostics
		${PROJECT_NAME}::Engine.Event
		${PROJECT_NAME}::Engine.Input.Schedule
		${PROJECT_NAME}::Engine.Level
		${PROJECT_NAME}::Engine.Scene
		${PROJECT_NAME}::Engine.Scheduler
		${PROJECT_NAME}::Engine.Serialization
		${PROJECT_NAME}::Engine.Storage
		${PROJECT_NAME}::Heliogrim
)

# the committed command sheet and skill, compared against the registry
target_compile_definitions(${PROJECT_NAME}-Editor.Agent.Commands.Test PRIVATE HG_AGENT_SHEET_DIR="${CMAKE_SOURCE_DIR}/tools/agent")
