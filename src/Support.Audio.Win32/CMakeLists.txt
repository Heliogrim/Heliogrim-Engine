if ("${CMAKE_SYSTEM_NAME}" MATCHES "Windows")

	# Setup
	make_library_project(
			LIB_NAME Support.Audio.Win32
			LIB_FOLDER "${IDE_FOLDER}/Support"
			LIBRARIES
			${PROJECT_NAME}::Engine.Asserts
			${PROJECT_NAME}::Engine.Audio.Dsp
			${PROJECT_NAME}::Engine.Audio.Runtime
			${PROJECT_NAME}::Engine.Common
			${PROJECT_NAME}::Engine.Logging
	)

	target_link_libraries(${PROJECT_NAME}-Support.Audio.Win32 PUBLIC avrt ole32)

endif ()
