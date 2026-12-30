# Setup
make_library_project(
		LIB_NAME Engine.Physics.Jolt
		MODULE
		MODULE_EXCLUDE
		# Jolt-facing internals: textual only, importers of the module must stay free of `JPH::`.
		Engine.Physics.Jolt/ContactBuffers.hpp
		Engine.Physics.Jolt/LayerHooks.hpp
		Engine.Physics.Jolt/Listeners.hpp
		Engine.Physics.Jolt/JoltConvert.hpp
		Engine.Physics.Jolt/FiberJobSystem.hpp
		Engine.Physics.Jolt/PhysicsTempAllocator.hpp
		Engine.Physics.Jolt/ShapeFactoryState.hpp
		Engine.Physics.Jolt/SleepMark.hpp
		LIB_FOLDER "${IDE_FOLDER}/Engine/Physics"
		LIBRARIES ${PROJECT_NAME}::Engine.Common ${PROJECT_NAME}::Engine.Asserts ${PROJECT_NAME}::Engine.Async ${PROJECT_NAME}::Engine.Logging ${PROJECT_NAME}::Engine.Scheduler ${PROJECT_NAME}::Engine.Physics
)
