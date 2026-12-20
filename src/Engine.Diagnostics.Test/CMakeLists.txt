# Setup
make_test_project(
		TEST_NAME Engine.Diagnostics.Test
		LIBRARIES
		${PROJECT_NAME}::Engine.Diagnostics
		${PROJECT_NAME}::Engine.Logging
		${PROJECT_NAME}::Engine.Asserts
		${PROJECT_NAME}::Engine.Common
		${PROJECT_NAME}::Engine.Pedantic
)

# A misspelled code key must not compile; passes on the diagnostic naming the cause, not on any build failure.
add_library(${PROJECT_NAME}-Engine.Diagnostics.MisspelledKey OBJECT EXCLUDE_FROM_ALL MisspelledKey.CompileFail.cxx)
apply_default_compile_settings(${PROJECT_NAME}-Engine.Diagnostics.MisspelledKey)
set_target_properties(${PROJECT_NAME}-Engine.Diagnostics.MisspelledKey PROPERTIES FOLDER "${IDE_FOLDER}/Tests")
# DEFAULT_LIBRARIES carries the usage requirements (e.g. `-mavx2`) the module BMIs were built with.
target_link_libraries(
		${PROJECT_NAME}-Engine.Diagnostics.MisspelledKey PRIVATE
		${PROJECT_NAME}::Engine.Diagnostics
		${PROJECT_NAME}::Engine.Common
		${DEFAULT_LIBRARIES}
		${DEFAULT_MODULE_LIBRARIES}
)
add_test(
		NAME Engine.Diagnostics.MisspelledKeyFails
		COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --config $<CONFIG> --target ${PROJECT_NAME}-Engine.Diagnostics.MisspelledKey
)
set_tests_properties(Engine.Diagnostics.MisspelledKeyFails PROPERTIES PASS_REGULAR_EXPRESSION "unregisteredDiagnosticCode")
