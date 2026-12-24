# Setup
make_test_project(
		TEST_NAME Tool.Lint.Test
		LIBRARIES
		${PROJECT_NAME}::Tool.Lint
		${PROJECT_NAME}::Engine.Diagnostics
		${PROJECT_NAME}::Engine.Asserts
		${PROJECT_NAME}::Engine.Cli
		${PROJECT_NAME}::Engine.Common
		${PROJECT_NAME}::Engine.Pedantic
)

cache_per_checkout(${PROJECT_NAME}-Tool.Lint.Test)

target_compile_definitions(${PROJECT_NAME}-Tool.Lint.Test PRIVATE HG_LINT_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/..")

# `ProgramTest` starts the built program
target_compile_definitions(${PROJECT_NAME}-Tool.Lint.Test PRIVATE
		HG_LINT_TOOL="$<TARGET_FILE:${PROJECT_NAME}-Tool.Linter>"
)
add_dependencies(${PROJECT_NAME}-Tool.Lint.Test ${PROJECT_NAME}-Tool.Linter)
