
# Setup
make_library_project(
        LIB_NAME Editor.UI
        MODULE
        LIB_FOLDER "${IDE_FOLDER}/Editor"
        LIBRARIES ${PROJECT_NAME}::Editor.Core ${PROJECT_NAME}::Engine.Graphics ${PROJECT_NAME}::Editor.Assets.Default ${PROJECT_NAME}::Engine.Assets.System ${PROJECT_NAME}::Engine.Resource ${PROJECT_NAME}::Engine.Filesystem ${PROJECT_NAME}::Heliogrim ${PROJECT_NAME}::Engine.Asserts ${PROJECT_NAME}::Engine.Assets.Database ${PROJECT_NAME}::Engine.Common ${PROJECT_NAME}::Engine.Common.Math ${PROJECT_NAME}::Engine.Async ${PROJECT_NAME}::Engine.Event ${PROJECT_NAME}::Engine.Reflect ${PROJECT_NAME}::Editor.UI.Rx ${PROJECT_NAME}::Engine.Core ${PROJECT_NAME}::Engine.Logging ${PROJECT_NAME}::Heliogrim.Actors ${PROJECT_NAME}::Engine.ACS ${PROJECT_NAME}::Engine.Scene ${PROJECT_NAME}::Engine.Render.Scene ${PROJECT_NAME}::Engine.Render.Scene.Model ${PROJECT_NAME}::Engine.Assets ${PROJECT_NAME}::Engine.Assets.Type
        ${PROJECT_NAME}::Engine.Graphics.Core ${PROJECT_NAME}::Engine.Graphics.Render ${PROJECT_NAME}::Engine.Reflow ${PROJECT_NAME}::Engine.Reflow.Uikit ${PROJECT_NAME}::Engine.Graphics.Loader ${PROJECT_NAME}::Editor.Action ${PROJECT_NAME}::Editor.UI.Service ${PROJECT_NAME}::Engine.Diagnostics
)
# shortcut: ContextMenuProvider.cpp, InputBindingProvider.cpp and EditorSceneViewport.cpp import Editor.UI.Main (editor UI services) and Editor.UI.Main links Editor.UI, drop when the widgets get their services injected
target_link_libraries(${PROJECT_NAME}-Editor.UI PRIVATE ${PROJECT_NAME}::Editor.UI.Main.Module)
