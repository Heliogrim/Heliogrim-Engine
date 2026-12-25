# Setup
make_test_project(
		TEST_NAME Engine.Audio.Runtime.Test
		LIBRARIES
		${PROJECT_NAME}::Engine.Audio.Runtime
		${PROJECT_NAME}::Engine.Asserts
		${PROJECT_NAME}::Engine.Audio.Dsp
		${PROJECT_NAME}::Engine.Common
		${PROJECT_NAME}::Engine.Config
		${PROJECT_NAME}::Engine.Config.Providers
		${PROJECT_NAME}::Engine.Memory
)
target_include_directories(Heliogrim-Engine.Audio.Runtime.Test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../Engine.Audio.Dsp.Test)
