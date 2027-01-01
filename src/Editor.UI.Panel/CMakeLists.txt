
# Setup
make_library_project(
		LIB_NAME Editor.UI.Panel
		MODULE
		MODULE_EXCLUDE
		# Shared by the hierarchy and the viewport, kept out of the exported interface.
		Editor.UI.Panel/Scene/Hierarchy/SceneLevels.hpp
		LIB_FOLDER "${IDE_FOLDER}/Editor"
		LIBRARIES
		${PROJECT_NAME}::Engine.Graphics
		${PROJECT_NAME}::Editor.Assets.Default
		${PROJECT_NAME}::Engine.Assets.System
		${PROJECT_NAME}::Engine.Resource
		${PROJECT_NAME}::Engine.ACS
		${PROJECT_NAME}::Engine.Filesystem
		${PROJECT_NAME}::Engine.Async
		${PROJECT_NAME}::Engine.Scheduler
		${PROJECT_NAME}::Heliogrim
		${PROJECT_NAME}::Engine.Common
		${PROJECT_NAME}::Engine.Core
		${PROJECT_NAME}::Engine.Graphics.Scene
		${PROJECT_NAME}::Engine.Logging
		${PROJECT_NAME}::Engine.Physics.Components
		${PROJECT_NAME}::Engine.Assets
		${PROJECT_NAME}::Engine.Assets.Type
		${PROJECT_NAME}::Engine.Graphics.Core
		${PROJECT_NAME}::Engine.Graphics.Render
		${PROJECT_NAME}::Editor.UI.Theme
		${PROJECT_NAME}::Engine.Reflow.Uikit
		${PROJECT_NAME}::Engine.Graphics.Loader
		${PROJECT_NAME}::Editor.Action
		${PROJECT_NAME}::Editor.Core
		${PROJECT_NAME}::Editor.Assets.Actions
		${PROJECT_NAME}::Editor.Scene.Actions
		${PROJECT_NAME}::Editor.UI.Service
		${PROJECT_NAME}::Editor.UI.Main
		${PROJECT_NAME}::Editor.UI
		${PROJECT_NAME}::Engine.Cell
		${PROJECT_NAME}::Engine.Level
)
