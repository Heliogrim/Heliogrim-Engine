if ("${CMAKE_SYSTEM_NAME}" MATCHES "Windows")

	# Setup
	make_test_project(
			TEST_NAME Support.Audio.Win32.Test
			LIBRARIES
			${PROJECT_NAME}::Support.Audio.Win32
			${PROJECT_NAME}::Engine.Asserts
			${PROJECT_NAME}::Engine.Async
			${PROJECT_NAME}::Engine.Audio.Dsp
			${PROJECT_NAME}::Engine.Audio.Runtime
			${PROJECT_NAME}::Engine.Common
			${PROJECT_NAME}::Engine.Config
			${PROJECT_NAME}::Engine.Config.Providers
			${PROJECT_NAME}::Engine.Logging
			${PROJECT_NAME}::Engine.Memory
			${PROJECT_NAME}::Engine.Observability
	)

endif ()
