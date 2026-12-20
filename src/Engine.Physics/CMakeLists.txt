
# Setup
make_library_project(
        LIB_NAME Engine.Physics
        MODULE
        LIB_FOLDER "${IDE_FOLDER}/Engine/Physics"
        LIBRARIES ${PROJECT_NAME}::Engine.Physics.Schedule.Module ${PROJECT_NAME}::Engine.Scheduler ${PROJECT_NAME}::Engine.Config ${PROJECT_NAME}::Engine.Logging ${PROJECT_NAME}::Engine.Common ${PROJECT_NAME}::Engine.Asserts ${PROJECT_NAME}::Engine.Reflect ${PROJECT_NAME}::Engine.Core ${PROJECT_NAME}::Engine.Physics.Jolt.Module
)
# shortcut: Physics.cpp imports Engine.Physics.Schedule and Engine.Physics.Schedule links Engine.Physics, drop when Physics no longer names its schedule
# shortcut: Physics owns the backend (P4) and Engine.Physics.Jolt links Engine.Physics for the seam types, drop when the module moves into the backend bundle