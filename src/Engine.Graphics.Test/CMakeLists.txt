
# Setup
make_test_project(
		TEST_NAME Engine.Graphics.Test
		LIBRARIES
		${PROJECT_NAME}::Engine.Accel.Effect
		${PROJECT_NAME}::Engine.Accel.Lang
		${PROJECT_NAME}::Engine.Assets.Type
		${PROJECT_NAME}::Engine.Asserts
		${PROJECT_NAME}::Engine.Cell
		${PROJECT_NAME}::Engine.Common
		${PROJECT_NAME}::Engine.Config
		${PROJECT_NAME}::Engine.Config.Providers
		${PROJECT_NAME}::Engine.Diagnostics
		${PROJECT_NAME}::Engine.Event
		${PROJECT_NAME}::Engine.Graphics
		${PROJECT_NAME}::Engine.Graphics.Loader
		${PROJECT_NAME}::Engine.Graphics.Material
		${PROJECT_NAME}::Engine.Graphics.Render.Passes
		${PROJECT_NAME}::Engine.Graphics.RenderGraph
		${PROJECT_NAME}::Engine.Graphics.RenderGraph.Device
		${PROJECT_NAME}::Engine.Graphics.RenderGraph.Renderer
		${PROJECT_NAME}::Engine.Graphics.Scene
		${PROJECT_NAME}::Engine.Graphics.Scene.Gpu
		${PROJECT_NAME}::Engine.Graphics.Types
		${PROJECT_NAME}::Engine.Logging
		${PROJECT_NAME}::Engine.Render.Scene.Model
		${PROJECT_NAME}::Heliogrim
)