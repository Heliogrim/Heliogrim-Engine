# Setup
make_tool_project(
		TOOL_NAME Agent
		LIBRARIES
		${PROJECT_NAME}::Editor.Agent.Protocol
		${PROJECT_NAME}::Engine.Pedantic
)
