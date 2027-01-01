# Setup
make_test_project(
		TEST_NAME Tool.Agent.Test
		LIBRARIES
		${PROJECT_NAME}::Editor.Agent
		${PROJECT_NAME}::Editor.Agent.Protocol
		${PROJECT_NAME}::Engine.Cli
		${PROJECT_NAME}::Engine.Common
		${PROJECT_NAME}::Engine.Logging
		${PROJECT_NAME}::Engine.Asserts
		${PROJECT_NAME}::Engine.Async
		${PROJECT_NAME}::Engine.Scheduler
		${PROJECT_NAME}::Heliogrim
		${PROJECT_NAME}::Engine.Diagnostics
		${PROJECT_NAME}::Engine.Pedantic
)

cache_per_checkout(${PROJECT_NAME}-Tool.Agent.Test)

# `ClientTest` starts the built client
target_compile_definitions(${PROJECT_NAME}-Tool.Agent.Test PRIVATE
		HG_AGENT_TOOL="$<TARGET_FILE:${PROJECT_NAME}-Tool.Agent>"
		HG_AGENT_WORK="${CMAKE_CURRENT_BINARY_DIR}/work"
)
add_dependencies(${PROJECT_NAME}-Tool.Agent.Test ${PROJECT_NAME}-Tool.Agent)
