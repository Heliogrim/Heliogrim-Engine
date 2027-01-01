
# Setup
make_test_project(
		TEST_NAME Engine.DiagnosticCodes.Test
		LIBRARIES
		${PROJECT_NAME}::Editor.Action
		${PROJECT_NAME}::Editor.Agent.Protocol
		${PROJECT_NAME}::Editor.Import
		${PROJECT_NAME}::Engine.Cli
		${PROJECT_NAME}::Engine.Diagnostics
		${PROJECT_NAME}::Engine.Observability
		${PROJECT_NAME}::Engine.Cell
		${PROJECT_NAME}::Engine.Level
		${PROJECT_NAME}::Engine.Storage.Package
		${PROJECT_NAME}::Engine.Serialization
		${PROJECT_NAME}::Engine.Accel.Lang
		${PROJECT_NAME}::Engine.Graphics.Material
		${PROJECT_NAME}::Engine.Graphics.RenderGraph
		${PROJECT_NAME}::Engine.Async
		${PROJECT_NAME}::Engine.Config
		${PROJECT_NAME}::Engine.Core
		${PROJECT_NAME}::Engine.Event
		${PROJECT_NAME}::Engine.Logging
		${PROJECT_NAME}::Engine.Scheduler
		${PROJECT_NAME}::Engine.ACS
		${PROJECT_NAME}::Heliogrim
		${PROJECT_NAME}::Engine.Asserts
		${PROJECT_NAME}::Engine.Common
		${PROJECT_NAME}::Engine.Pedantic
		${PROJECT_NAME}::Engine.Reflect
		${PROJECT_NAME}::Tool.Lint
)
