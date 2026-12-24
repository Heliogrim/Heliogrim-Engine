# Setup
make_tool_project(
		TOOL_NAME Trace
		LIBRARIES
		${PROJECT_NAME}::Engine.Observability
		${PROJECT_NAME}::Engine.Observability.Tool
		${PROJECT_NAME}::Engine.Pedantic
)
