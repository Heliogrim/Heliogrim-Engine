cmake_minimum_required(VERSION 3.25)
# A non-editor target that links an agent bundle; configuring this has to fail.
project(Fixture LANGUAGES NONE)

include("${CMAKE_CURRENT_LIST_DIR}/../AgentLinkCheck.cmake")

foreach (__name IN ITEMS Editor.Agent Editor.Agent.Commands Editor Engine.Bad)
	add_library(Fixture-${__name} INTERFACE CMakeLists.txt)
endforeach ()
target_link_libraries(Fixture-Editor INTERFACE Fixture-Editor.Agent Fixture-Editor.Agent.Commands)
target_link_libraries(Fixture-Engine.Bad INTERFACE Fixture-Editor.Agent)

_agent_link_check()
