if (NOT MSVC OR NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
	return()
endif ()

# Setup
make_library_project(
		LIB_NAME Engine.ExceptionAnchor
		LIB_FOLDER "${IDE_FOLDER}/Engine/Utils"
		LIBRARIES
		${PROJECT_NAME}::Engine.Async
		${PROJECT_NAME}::Engine.Common
		${PROJECT_NAME}::Engine.Diagnostics
		${PROJECT_NAME}::Engine.Reflect.Utils
		${PROJECT_NAME}::Engine.Storage.Action
		${PROJECT_NAME}::vulkan.Module
)
