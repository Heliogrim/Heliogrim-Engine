# Setup
make_test_project(
		TEST_NAME Engine.Observability.Test
		LIBRARIES
		${PROJECT_NAME}::Engine.Observability
		${PROJECT_NAME}::Engine.Observability.Tool
		${PROJECT_NAME}::Engine.Observability.Schedule
		${PROJECT_NAME}::Engine.Asserts
		${PROJECT_NAME}::Engine.Common
		${PROJECT_NAME}::Engine.Pedantic
		${PROJECT_NAME}::Engine.Async
		${PROJECT_NAME}::Engine.Config
		${PROJECT_NAME}::Engine.Core
		${PROJECT_NAME}::Engine.Event
		${PROJECT_NAME}::Engine.Diagnostics
		${PROJECT_NAME}::Engine.Logging
		${PROJECT_NAME}::Engine.Memory
		${PROJECT_NAME}::Engine.Scheduler
		${PROJECT_NAME}::Heliogrim
)

# The process tests run the built tool
target_compile_definitions(${PROJECT_NAME}-Engine.Observability.Test PRIVATE
		HG_TRACE_TOOL="$<TARGET_FILE:${PROJECT_NAME}-Tool.Trace>"
)
add_dependencies(${PROJECT_NAME}-Engine.Observability.Test ${PROJECT_NAME}-Tool.Trace)
cache_per_checkout(${PROJECT_NAME}-Engine.Observability.Test)
