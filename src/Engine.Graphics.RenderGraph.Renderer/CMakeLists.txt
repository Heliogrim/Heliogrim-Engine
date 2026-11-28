# Setup
make_library_project(
        LIB_NAME Engine.Graphics.RenderGraph.Renderer
        MODULE
        LIB_FOLDER "${IDE_FOLDER}/Engine/Render"
        LIBRARIES ${PROJECT_NAME}::Engine.Graphics ${PROJECT_NAME}::Engine.Graphics.Render ${PROJECT_NAME}::Engine.Graphics.RenderGraph ${PROJECT_NAME}::Engine.Graphics.RenderGraph.Device ${PROJECT_NAME}::Engine.Driver.Vulkan ${PROJECT_NAME}::Engine.Scheduler ${PROJECT_NAME}::Engine.Common ${PROJECT_NAME}::Engine.Asserts ${PROJECT_NAME}::vulkan.Module ${PROJECT_NAME}::Engine.Logging ${PROJECT_NAME}::Engine.Diagnostics ${PROJECT_NAME}::Engine.Accel.Effect ${PROJECT_NAME}::Engine.Accel.Pipeline ${PROJECT_NAME}::Engine.Accel.Lang ${PROJECT_NAME}::Engine.Accel.Storage ${PROJECT_NAME}::Engine.Accel.Compile
)
