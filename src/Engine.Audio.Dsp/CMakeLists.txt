# Setup
make_library_project(
		LIB_NAME Engine.Audio.Dsp
		LIB_FOLDER "${IDE_FOLDER}/Engine/Audio"
		LIBRARIES
		${PROJECT_NAME}::Engine.Asserts
		${PROJECT_NAME}::Engine.Common
		${PROJECT_NAME}::Engine.Memory
)
