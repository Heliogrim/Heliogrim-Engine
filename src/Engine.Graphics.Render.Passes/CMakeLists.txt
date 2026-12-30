# Setup
make_library_project(
		LIB_NAME Engine.Graphics.Render.Passes
		MODULE
		# Internal to the bundle: not exported.
		MODULE_EXCLUDE
		Engine.Graphics.Render.Passes/ShaderStage.hpp
		LIB_FOLDER "${IDE_FOLDER}/Engine/Render"
		LIBRARIES ${PROJECT_NAME}::Engine.Graphics ${PROJECT_NAME}::Engine.Graphics.Scene.Gpu ${PROJECT_NAME}::Engine.Graphics.Render.Command ${PROJECT_NAME}::Engine.Graphics.Render.Predefined ${PROJECT_NAME}::Engine.Graphics.RenderGraph ${PROJECT_NAME}::Engine.Graphics.RenderGraph.Device ${PROJECT_NAME}::Engine.Common ${PROJECT_NAME}::Engine.Config ${PROJECT_NAME}::Engine.Asserts ${PROJECT_NAME}::vulkan.Module ${PROJECT_NAME}::Engine.Logging ${PROJECT_NAME}::Engine.Diagnostics ${PROJECT_NAME}::Engine.Accel.Effect ${PROJECT_NAME}::Engine.Accel.Pipeline ${PROJECT_NAME}::Engine.Accel.Lang ${PROJECT_NAME}::Engine.Accel.Command ${PROJECT_NAME}::Engine.Graphics.Scene ${PROJECT_NAME}::Engine.Graphics.Scene.Model ${PROJECT_NAME}::Engine.Render.Scene ${PROJECT_NAME}::Engine.Graphics.Loader ${PROJECT_NAME}::Engine.Resource ${PROJECT_NAME}::Engine.Graphics.RenderGraph.Renderer ${PROJECT_NAME}::Engine.Reflow ${PROJECT_NAME}::Engine.Reflect
)
