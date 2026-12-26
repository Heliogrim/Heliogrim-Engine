# The counting operator-new hook exists only in the gate tree
set(__gate_libs)
if (HELIOGRIM_ALLOC_GATE)
	set(__gate_libs ${PROJECT_NAME}::Engine.Memory.Gate ${PROJECT_NAME}::Engine.Scheduler
			${PROJECT_NAME}::Engine.Config ${PROJECT_NAME}::Engine.Logging
			${PROJECT_NAME}::Engine.Diagnostics)
endif ()

# Setup
make_test_project(
		TEST_NAME Engine.Audio.Runtime.Test
		LIBRARIES
		${PROJECT_NAME}::Engine.Audio.Runtime
		${PROJECT_NAME}::Engine.Asserts
		${PROJECT_NAME}::Engine.Async
		${PROJECT_NAME}::Engine.Audio.Dsp
		${PROJECT_NAME}::Engine.Common
		${PROJECT_NAME}::Engine.Config
		${PROJECT_NAME}::Engine.Config.Providers
		${PROJECT_NAME}::Engine.Logging
		${PROJECT_NAME}::Engine.Memory
		${PROJECT_NAME}::Engine.Observability
		${__gate_libs}
)
target_include_directories(Heliogrim-Engine.Audio.Runtime.Test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../Engine.Audio.Dsp.Test)
