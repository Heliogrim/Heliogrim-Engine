# Setup
make_library_project(
		LIB_NAME Engine.Common.Math
		MODULE
		LIB_FOLDER "${IDE_FOLDER}/Engine/Utils"
		LIBRARIES ${PROJECT_NAME}::Engine.Common ${PROJECT_NAME}::Engine.Asserts ${PROJECT_NAME}::glm.Module
		MODULE_EXCLUDE
		# Includes Engine.Serialization, which sits above Engine.Common.
		Engine.Common.Math/Transform.hpp
)
