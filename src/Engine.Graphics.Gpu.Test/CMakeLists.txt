
# Setup
# The counting operator-new hook exists only in the gate tree
set(__gate_libs)
if (HELIOGRIM_ALLOC_GATE)
	set(__gate_libs ${PROJECT_NAME}::Engine.Memory.Gate)
endif ()

# Headless GPU function harness; excluded from AllTests as it needs a device
make_test_project(
		TEST_NAME Engine.Graphics.Gpu.Test
		EXCLUDE_FROM_ALL_TESTS
		# CI on machines without a GPU skips these with `ctest -LE gpu`
		LABELS gpu
		LIBRARIES
		${PROJECT_NAME}::Engine.Accel.Compile
		${PROJECT_NAME}::Engine.Accel.Lang
		${PROJECT_NAME}::Engine.Accel.Effect
		${PROJECT_NAME}::Engine.Accel.Pass
		${PROJECT_NAME}::Engine.Accel.Pipeline
		${PROJECT_NAME}::Engine.Accel.Storage
		${PROJECT_NAME}::Engine.Asserts
		${PROJECT_NAME}::Engine.Common
		${PROJECT_NAME}::Engine.Config
		${PROJECT_NAME}::Engine.Core
		${PROJECT_NAME}::Engine.Diagnostics
		${PROJECT_NAME}::Engine.Driver.Vulkan
		${PROJECT_NAME}::Engine.Event
		${PROJECT_NAME}::Engine.Graphics
		${PROJECT_NAME}::Engine.Graphics.Core
		${PROJECT_NAME}::Engine.Graphics.RenderGraph.Renderer
		${PROJECT_NAME}::Engine.Graphics.Render
		${PROJECT_NAME}::Engine.Graphics.RenderGraph
		${PROJECT_NAME}::Engine.Graphics.RenderGraph.Device
		${PROJECT_NAME}::Engine.Graphics.Render.Command
		${PROJECT_NAME}::Engine.Graphics.Render.Passes
		${PROJECT_NAME}::Engine.Graphics.Render.Predefined
		${PROJECT_NAME}::Engine.Graphics.Scene.Gpu
		${PROJECT_NAME}::Engine.Logging
		${PROJECT_NAME}::Engine.Memory
		${PROJECT_NAME}::Engine.Observability
		${__gate_libs}
		${PROJECT_NAME}::Engine.Scheduler
		${PROJECT_NAME}::External-c4core
		${PROJECT_NAME}::External-ryml
		${PROJECT_NAME}::Heliogrim
		${PROJECT_NAME}::Engine.Storage.Package
		# shortcut: temporary editor-scene test (owner ruling 2026-12-03), moves to the S61 scene-fixture suite (#141)
		# the editor exe set: Editor.Boot needs all of it at link
		${PROJECT_NAME}::Editor.Action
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
		${PROJECT_NAME}::Editor.UI.Rx
		${PROJECT_NAME}::Editor.UI.Service
		${PROJECT_NAME}::Editor.UI.Theme
		${PROJECT_NAME}::Editor.UI.View
		${PROJECT_NAME}::Engine.ACS
		${PROJECT_NAME}::Engine.Accel
		${PROJECT_NAME}::Engine.Assets
		${PROJECT_NAME}::Engine.Assets.Database
		${PROJECT_NAME}::Engine.Assets.Type
		${PROJECT_NAME}::Engine.Config.Providers
		${PROJECT_NAME}::Engine.Graphics.IO
		${PROJECT_NAME}::Engine.Graphics.Loader
		${PROJECT_NAME}::Engine.Resource
		${PROJECT_NAME}::Engine.Storage
)

name_to_target(__gpu_test_target "Engine.Graphics.Gpu.Test")
target_compile_definitions(${__gpu_test_target} PRIVATE HG_TEST_SHADER_ROOT="${CMAKE_SOURCE_DIR}/assets/shader")
cache_per_checkout(${__gpu_test_target})
# shortcut: temporary editor-scene test (owner ruling 2026-12-03), moves to the S61 scene-fixture suite (#141)
# the dist copy beside the exe, as the editor reads it: those packages carry the checksum headers
target_compile_definitions(${__gpu_test_target} PRIVATE HG_TEST_ASSET_ROOT="$<TARGET_FILE_DIR:${__gpu_test_target}>/assets")
