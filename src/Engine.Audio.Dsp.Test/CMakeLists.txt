# Setup
make_test_project(
		TEST_NAME Engine.Audio.Dsp.Test
		LIBRARIES
		${PROJECT_NAME}::Engine.Audio.Dsp
		${PROJECT_NAME}::Engine.Asserts
		${PROJECT_NAME}::Engine.Common
		${PROJECT_NAME}::Engine.Memory
)
