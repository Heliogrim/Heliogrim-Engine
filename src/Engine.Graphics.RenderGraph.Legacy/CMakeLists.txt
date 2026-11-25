
# Setup
make_library_project(
        LIB_NAME Engine.Graphics.RenderGraph.Legacy
        MODULE
        MODULE_EXCLUDE
        # Unused and stale: includes a missing ../Component.hpp and names a Component from another namespace.
        Engine.Graphics.RenderGraph.Legacy/Component/CompileComponent.hpp
        LIB_FOLDER "${IDE_FOLDER}/Engine/Render"
        LIBRARIES ${PROJECT_NAME}::Engine.Graphics ${PROJECT_NAME}::Engine.Resource ${PROJECT_NAME}::Engine.Filesystem ${PROJECT_NAME}::Engine.Serialization ${PROJECT_NAME}::Engine.Async ${PROJECT_NAME}::Engine.Scheduler ${PROJECT_NAME}::Engine.Common ${PROJECT_NAME}::Engine.Asserts ${PROJECT_NAME}::vulkan.Module ${PROJECT_NAME}::Engine.Reflect ${PROJECT_NAME}::Engine.Diagnostics ${PROJECT_NAME}::Engine.Graphics.Scene ${PROJECT_NAME}::Engine.Logging ${PROJECT_NAME}::Engine.Resource.Archive ${PROJECT_NAME}::Engine.Graphics.Types ${PROJECT_NAME}::Engine.Storage.Registry ${PROJECT_NAME}::Engine.Assets ${PROJECT_NAME}::Engine.Assets.Type ${PROJECT_NAME}::Engine.Accel.Lang ${PROJECT_NAME}::Engine.Accel.Effect ${PROJECT_NAME}::Engine.Graphics.RenderGraph ${PROJECT_NAME}::Engine.Accel.Compile.Module ${PROJECT_NAME}::Engine.Accel.Pass.Module ${PROJECT_NAME}::Engine.Accel.Pipeline.Module ${PROJECT_NAME}::Engine.Accel.Command.Module ${PROJECT_NAME}::Engine.Graphics.Render.Command.Module ${PROJECT_NAME}::Engine.Graphics.Render.Predefined.Module ${PROJECT_NAME}::Engine.Graphics.Material.Module ${PROJECT_NAME}::Engine.Graphics.Loader.Module
)
# shortcut: Engine.Graphics.RenderGraph.Legacy/test.cpp imports Engine.Accel.Pipeline (StageModule) and reaches Engine.Accel.Command via Engine.Graphics.Render.Command/Commands/Structs.hpp, linked as .Module targets because Engine.Accel.Pipeline (and Engine.Accel.Command through it) transitively links Engine.Graphics.RenderGraph, drop when test.cpp moves into a test project
# shortcut: Engine.Graphics.RenderGraph.Legacy/test.cpp imports Engine.Graphics.Render.Command and Engine.Graphics.Render.Predefined, linked as .Module targets because both link Engine.Graphics.RenderGraph, drop when test.cpp moves into a test project
# shortcut: Engine.Graphics.RenderGraph.Legacy/test.cpp imports Engine.Graphics.RenderGraph.Legacy.Compile and reaches Engine.Accel.Pass via Engine.Graphics.Render.Command/Commands/Structs.hpp, drop when test.cpp moves into a test project
# shortcut: Engine.Graphics.RenderGraph.Legacy/test.cpp imports Engine.Graphics.Material, linked as Engine.Graphics.Material.Module because Engine.Graphics.Material links Engine.Graphics.RenderGraph, drop when test.cpp moves into a test project
# shortcut: Engine.Graphics.RenderGraph.Legacy/test.cpp imports Engine.Graphics.Loader (MaterialResource), linked as Engine.Graphics.Loader.Module because Engine.Graphics.Loader links Engine.Graphics.RenderGraph, drop when test.cpp moves into a test project
# shortcut: Compile/CompileVisitor.cpp imports Engine.Accel.Compile, linked as Engine.Accel.Compile.Module because Engine.Accel.Compile transitively links Engine.Graphics.RenderGraph.Legacy via Engine.Graphics.Core and Engine.Graphics.Render, drop when Engine.Accel.Compile stops linking Engine.Graphics.Core
