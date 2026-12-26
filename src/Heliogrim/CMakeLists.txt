# Configure support libraries
set(__support_libraries "")
if ("${CMAKE_SYSTEM_NAME}" MATCHES "Windows")
	list(
			APPEND __support_libraries
			${PROJECT_NAME}::Support.Audio.Win32
			${PROJECT_NAME}::Support.Input.Win32
			${PROJECT_NAME}::Support.Platform.Win32
	)
endif ()


# Setup
make_library_project(
		LIB_NAME Heliogrim
		MODULE
		LIB_FOLDER "${IDE_FOLDER}"
		FORCE_TYPE_STATIC ON
		LIBRARIES
		${PROJECT_NAME}::Engine.ACS
		${PROJECT_NAME}::Engine.ACS.Schedule
		${PROJECT_NAME}::Engine.Accel
		${PROJECT_NAME}::Engine.Accel.Command
		${PROJECT_NAME}::Engine.Accel.Compile
		${PROJECT_NAME}::Engine.Accel.Effect
		${PROJECT_NAME}::Engine.Accel.Lang
		${PROJECT_NAME}::Engine.Accel.Loader
		${PROJECT_NAME}::Engine.Accel.Pass
		${PROJECT_NAME}::Engine.Accel.Pipeline
		${PROJECT_NAME}::Engine.Accel.Storage
		${PROJECT_NAME}::Engine.Asserts
		${PROJECT_NAME}::Engine.Assets
		${PROJECT_NAME}::Engine.Assets.Database
		${PROJECT_NAME}::Engine.Assets.System
		${PROJECT_NAME}::Engine.Assets.Type
		${PROJECT_NAME}::Engine.Async
		${PROJECT_NAME}::Engine.Audio
		${PROJECT_NAME}::Engine.Audio.Dsp
		${PROJECT_NAME}::Engine.Audio.Runtime
		${PROJECT_NAME}::Engine.Audio.Schedule
		${PROJECT_NAME}::Engine.Cell
		${PROJECT_NAME}::Engine.Cell.Package
		${PROJECT_NAME}::Engine.Cell.Schedule
		${PROJECT_NAME}::Engine.Common
		${PROJECT_NAME}::Engine.Config
		${PROJECT_NAME}::Engine.Config.Providers
		${PROJECT_NAME}::Engine.Core
		${PROJECT_NAME}::Engine.Core.Schedule
		${PROJECT_NAME}::Engine.Crypto
		${PROJECT_NAME}::Engine.Diagnostics
		${PROJECT_NAME}::Engine.Driver.Vulkan
		${PROJECT_NAME}::Engine.Env
		${PROJECT_NAME}::Engine.Event
		${PROJECT_NAME}::Engine.Filesystem
		${PROJECT_NAME}::Engine.Graphics
		${PROJECT_NAME}::Engine.Graphics.Components
		${PROJECT_NAME}::Engine.Graphics.Core
		${PROJECT_NAME}::Engine.Graphics.Geometry
		${PROJECT_NAME}::Engine.Graphics.Glow
		${PROJECT_NAME}::Engine.Graphics.IO
		${PROJECT_NAME}::Engine.Graphics.Loader
		${PROJECT_NAME}::Engine.Graphics.Material
		${PROJECT_NAME}::Engine.Graphics.Render
		${PROJECT_NAME}::Engine.Graphics.Render.Command
		${PROJECT_NAME}::Engine.Graphics.Render.Predefined
		${PROJECT_NAME}::Engine.Graphics.RenderGraph
		${PROJECT_NAME}::Engine.Graphics.Scene
		${PROJECT_NAME}::Engine.Graphics.Scene.Gpu
		${PROJECT_NAME}::Engine.Graphics.Scene.Model
		${PROJECT_NAME}::Engine.Graphics.Schedule
		${PROJECT_NAME}::Engine.Graphics.Types
		${PROJECT_NAME}::Engine.Input
		${PROJECT_NAME}::Engine.Input.Schedule
		${PROJECT_NAME}::Engine.IO.Dispatcher
		${PROJECT_NAME}::Engine.Level
		${PROJECT_NAME}::Engine.Logging
		${PROJECT_NAME}::Engine.Memory
		${PROJECT_NAME}::Engine.Network
		${PROJECT_NAME}::Engine.Pedantic
		${PROJECT_NAME}::Engine.Pedantic.Resource
		${PROJECT_NAME}::Engine.Physics
		${PROJECT_NAME}::Engine.Physics.Components
		# shortcut: facade links backend, Engine.Physics links only its module (object files not carried), drop when module moves into backend bundle
		${PROJECT_NAME}::Engine.Physics.Jolt
		${PROJECT_NAME}::Engine.Physics.Scene
		${PROJECT_NAME}::Engine.Physics.Scene.Model
		${PROJECT_NAME}::Engine.Physics.Schedule
		${PROJECT_NAME}::Engine.Platform
		${PROJECT_NAME}::Engine.Reflect
		${PROJECT_NAME}::Engine.Reflow
		${PROJECT_NAME}::Engine.Reflow.Attributes
		${PROJECT_NAME}::Engine.Reflow.Components
		${PROJECT_NAME}::Engine.Reflow.Schedule
		${PROJECT_NAME}::Engine.Reflow.Theming
		${PROJECT_NAME}::Engine.Reflow.Uikit
		${PROJECT_NAME}::Engine.Render.Scene
		${PROJECT_NAME}::Engine.Render.Scene.Model
		${PROJECT_NAME}::Engine.Resource
		${PROJECT_NAME}::Engine.Resource.Archive
		${PROJECT_NAME}::Engine.Resource.Blob
		${PROJECT_NAME}::Engine.Resource.Load
		${PROJECT_NAME}::Engine.Resource.Package
		${PROJECT_NAME}::Engine.Scene
		${PROJECT_NAME}::Engine.Scene.Game
		${PROJECT_NAME}::Engine.Scene.Preview
		${PROJECT_NAME}::Engine.Scene.Schedule
		${PROJECT_NAME}::Engine.Scheduler
		${PROJECT_NAME}::Engine.Serialization
		${PROJECT_NAME}::Engine.Serialization.Layouts
		${PROJECT_NAME}::Engine.Serialization.Structures
		${PROJECT_NAME}::Engine.Storage
		${PROJECT_NAME}::Engine.Storage.Action
		${PROJECT_NAME}::Engine.Storage.Boot
		${PROJECT_NAME}::Engine.Storage.Package
		${PROJECT_NAME}::Engine.Storage.Registry
		${PROJECT_NAME}::Engine.Storage.System
		${PROJECT_NAME}::Engine.Utils
		${PROJECT_NAME}::Heliogrim.Actors
		${__support_libraries}
)
