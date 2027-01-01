
# Setup
make_app_project(
		APP_NAME "Editor"
		APP_FOLDER "${IDE_FOLDER}/Editor"
		LIB_NAME "Editor.Main"
		LIB_FOLDER "${IDE_FOLDER}/Editor"
		SOURCE "Editor.Main"
		LIBRARIES
		${PROJECT_NAME}::Editor.Action
		${PROJECT_NAME}::Editor.Agent
		${PROJECT_NAME}::Editor.Agent.Commands
		${PROJECT_NAME}::Editor.Agent.Protocol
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
		${PROJECT_NAME}::Engine.Cli
		${PROJECT_NAME}::Engine.Common
		${PROJECT_NAME}::Engine.Core
		${PROJECT_NAME}::Engine.Graphics.RenderGraph.Renderer
		${PROJECT_NAME}::Engine.Graphics.Render.Passes
		${PROJECT_NAME}::Engine.Graphics.RenderGraph
		${PROJECT_NAME}::Engine.Graphics.RenderGraph.Device
		${PROJECT_NAME}::Engine.Observability.Schedule
		${PROJECT_NAME}::Engine.Logging
		${PROJECT_NAME}::Engine.Diagnostics
		${PROJECT_NAME}::Engine.Event
		${PROJECT_NAME}::Heliogrim
)