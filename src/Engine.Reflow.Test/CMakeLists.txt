
# The counting operator-new hook exists only in the gate tree
set(__gate_libs)
if (HELIOGRIM_ALLOC_GATE)
	set(__gate_libs ${PROJECT_NAME}::Engine.Memory.Gate ${PROJECT_NAME}::Engine.Scheduler
			${PROJECT_NAME}::Engine.Config ${PROJECT_NAME}::Engine.Logging
			${PROJECT_NAME}::Engine.Diagnostics)
endif ()

# Setup
make_test_project(
		TEST_NAME Engine.Reflow.Test
		LIBRARIES
		${PROJECT_NAME}::Engine.Asserts
		${PROJECT_NAME}::Engine.Common
		${PROJECT_NAME}::Engine.Reflow ${PROJECT_NAME}::Engine.Reflow.Uikit
		${PROJECT_NAME}::Heliogrim
		${PROJECT_NAME}::Engine.Assets
		${__gate_libs}
)