# Setup
make_test_project(
		TEST_NAME Engine.Cli.Test
		LIBRARIES
		${PROJECT_NAME}::Engine.Cli
		${PROJECT_NAME}::Engine.Diagnostics
		${PROJECT_NAME}::Engine.Asserts
		${PROJECT_NAME}::Engine.Common
		${PROJECT_NAME}::Engine.Pedantic
)

# Every bad declaration must not compile; each passes on the diagnostic naming its reason, not on any build failure.
# The targets are numbered: a reason in a target name would show up in every build log and satisfy the expression.
# The n-th entry is the reason of `HG_CASE == n`.
set(rejections
		malformedName
		duplicateName
		duplicateField
		undeclaredField
		contradictoryConditions
		requiredAfterOptional
		afterRepeated
		invertedLimits
		ruleTypeMismatch
		unsupportedFieldType
		ruleTypeMismatch
		duplicateName
		malformedName
		ruleTypeMismatch
		ruleTypeMismatch
		invertedLimits
		ruleTypeMismatch
		ruleTypeMismatch
		contradictoryConditions
		invertedLimits
		ruleTypeMismatch
		ruleTypeMismatch
		invertedLimits
		invertedLimits
		unsupportedFieldType
		ruleTypeMismatch
		emptyHelp
		emptyHelp
		malformedName
		duplicateCommandName
		emptyCommandName
		handlerSignature
)

set(case 0)
foreach (reason IN LISTS rejections)
	math(EXPR case "${case} + 1")
	set(rejection ${PROJECT_NAME}-Engine.Cli.Rejects.${case})

	add_library(${rejection} OBJECT EXCLUDE_FROM_ALL Declaration.CompileFail.cxx)
	apply_default_compile_settings(${rejection})
	set_target_properties(${rejection} PROPERTIES FOLDER "${IDE_FOLDER}/Tests")
	target_compile_definitions(${rejection} PRIVATE HG_CASE=${case})
	# DEFAULT_LIBRARIES carries the usage requirements (e.g. `-mavx2`) the module BMIs were built with.
	target_link_libraries(
		${rejection} PRIVATE
		${PROJECT_NAME}::Engine.Cli
		${PROJECT_NAME}::Engine.Common
		${PROJECT_NAME}::Engine.Diagnostics
		${DEFAULT_LIBRARIES}
		${DEFAULT_MODULE_LIBRARIES}
	)
	add_test(
			NAME Engine.Cli.Rejects.${reason}.${case}
			COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --config $<CONFIG> --target ${rejection}
	)
	# The lock keeps `ctest -j` from running several builds in the one build directory at once.
	set_tests_properties(
			Engine.Cli.Rejects.${reason}.${case} PROPERTIES
			PASS_REGULAR_EXPRESSION "${reason}"
			RESOURCE_LOCK Engine.Cli.Rejects
	)
endforeach ()
