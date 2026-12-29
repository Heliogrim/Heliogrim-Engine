
# Setup
make_library_project(
        LIB_NAME "Editor.Action"
        MODULE
        LIB_FOLDER "${IDE_FOLDER}/Editor"
        LIBRARIES
        	${PROJECT_NAME}::Engine.Graphics ${PROJECT_NAME}::Engine.Serialization ${PROJECT_NAME}::Engine.Storage ${PROJECT_NAME}::Heliogrim ${PROJECT_NAME}::Engine.Asserts ${PROJECT_NAME}::Engine.Common ${PROJECT_NAME}::Engine.Pedantic.Resource ${PROJECT_NAME}::Engine.Async ${PROJECT_NAME}::Engine.Reflect ${PROJECT_NAME}::Engine.Core ${PROJECT_NAME}::Engine.Core.Schedule ${PROJECT_NAME}::Engine.Input.Schedule ${PROJECT_NAME}::Engine.Observability ${PROJECT_NAME}::Engine.Logging ${PROJECT_NAME}::Engine.Resource.Archive ${PROJECT_NAME}::Engine.Storage.Registry ${PROJECT_NAME}::Engine.Assets ${PROJECT_NAME}::Engine.Storage.Action ${PROJECT_NAME}::Engine.Assets.Type ${PROJECT_NAME}::Engine.Storage.System ${PROJECT_NAME}::Engine.Assets.System ${PROJECT_NAME}::Engine.Resource ${PROJECT_NAME}::Engine.Scheduler ${PROJECT_NAME}::Engine.Diagnostics
)
