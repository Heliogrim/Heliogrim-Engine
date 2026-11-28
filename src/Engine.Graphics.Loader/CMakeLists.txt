
# Setup
make_library_project(
        LIB_NAME Engine.Graphics.Loader
        MODULE
        LIB_FOLDER "${IDE_FOLDER}/Engine/IO"
        LIBRARIES ${PROJECT_NAME}::Engine.Graphics ${PROJECT_NAME}::Engine.Assets.System ${PROJECT_NAME}::Engine.Resource ${PROJECT_NAME}::Engine.Assets.Type ${PROJECT_NAME}::Engine.Async ${PROJECT_NAME}::Engine.Scheduler ${PROJECT_NAME}::Engine.Common ${PROJECT_NAME}::Engine.Asserts ${PROJECT_NAME}::vulkan.Module ${PROJECT_NAME}::Engine.Reflect ${PROJECT_NAME}::Engine.Diagnostics ${PROJECT_NAME}::Engine.Core ${PROJECT_NAME}::Engine.Logging ${PROJECT_NAME}::Engine.Resource.Archive ${PROJECT_NAME}::Engine.Reflect.Utils
        ${PROJECT_NAME}::Engine.Pedantic.Resource ${PROJECT_NAME}::Engine.Storage.Registry ${PROJECT_NAME}::Engine.Assets ${PROJECT_NAME}::Engine.Storage.Action ${PROJECT_NAME}::Engine.Storage.System ${PROJECT_NAME}::Engine.Accel.Lang ${PROJECT_NAME}::Engine.Reflow.Module ${PROJECT_NAME}::Engine.Graphics.RenderGraph ${PROJECT_NAME}::Engine.Accel.Pipeline ${PROJECT_NAME}::Engine.Graphics.Render.Predefined.Module ${PROJECT_NAME}::Engine.Graphics.Material.Module ${PROJECT_NAME}::Engine.Accel.Loader.Module
)
# shortcut: Material/MaterialPrototypeTransformer.cpp imports Engine.Graphics.Render.Predefined, linked as Engine.Graphics.Render.Predefined.Module because Engine.Graphics.Render.Predefined transitively links Engine.Graphics.Loader via Engine.Graphics.Render.Subpass, drop when the transformer no longer names the predefined render types
# shortcut: Font/FontResource.hpp imports Engine.Reflow (Font type), linked as Engine.Reflow.Module because Engine.Reflow links Engine.Graphics.Loader, drop when the font resource moves into Engine.Reflow
# shortcut: Material/MaterialPrototypeTransformer.cpp imports Engine.Accel.Loader (EffectResource), linked as Engine.Accel.Loader.Module because Engine.Accel.Loader links Engine.Graphics.Loader, drop when the effect resource traits move into Engine.Graphics.Loader
# shortcut: Material/Material{,Prototype}Resource.hpp and Material/Material{,Prototype}Transformer.cpp import Engine.Graphics.Material, linked as Engine.Graphics.Material.Module because Engine.Graphics.Material transitively links Engine.Graphics.Loader via Engine.Graphics.Render.Predefined and Engine.Graphics.Render.Subpass, drop when the material resources move out of Engine.Graphics.Loader