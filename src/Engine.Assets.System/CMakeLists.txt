
# Setup
make_library_project(
        LIB_NAME Engine.Assets.System
        MODULE
        LIBRARIES ${PROJECT_NAME}::Engine.Filesystem ${PROJECT_NAME}::Engine.Serialization ${PROJECT_NAME}::Engine.Common ${PROJECT_NAME}::Engine.Asserts ${PROJECT_NAME}::Engine.Reflect ${PROJECT_NAME}::Engine.Resource.Archive ${PROJECT_NAME}::Engine.Storage.Registry ${PROJECT_NAME}::Engine.Assets.Module ${PROJECT_NAME}::Engine.Assets.Type.Module
)
# shortcut: Engine.Assets links this bundle back (Assets.cpp and Utils.cpp own the registry) and Engine.Assets.Type links Engine.Assets, so both are linked through their interface-only .Module providers; drop when the registry ownership moves out of Engine.Assets
