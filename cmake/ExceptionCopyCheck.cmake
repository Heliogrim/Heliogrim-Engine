include_guard(GLOBAL)

# Function to register the test that every thrown type can be copied
# clang-cl only, see `Engine.ExceptionAnchor`. It scans the objects that are built, so build the tests first.
function(add_exception_copy_test)
	if (NOT MSVC OR NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
		return()
	endif ()

	find_package(Python3 REQUIRED COMPONENTS Interpreter)
	add_test(
			NAME ExceptionCopy
			COMMAND Python3::Interpreter ${CMAKE_SOURCE_DIR}/tools/check-exception-copy.py
			--nm ${CMAKE_NM} ${CMAKE_BINARY_DIR}
	)
endfunction()
