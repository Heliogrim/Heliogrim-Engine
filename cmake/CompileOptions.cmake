#
# Platform and architecture setup
#

# Get upper case system name
string(TOUPPER ${CMAKE_SYSTEM_NAME} SYSTEM_NAME_UPPER)

# Determine architecture (32/64 bit)
if (CMAKE_SIZEOF_VOID_P EQUAL 8)
	set(X64 ON)
else ()
	message(FATAL_ERROR "System with x64 is required to use this project.")
endif ()

#
# Project options
#

set(DEFAULT_PROJECT_OPTIONS
		C_STANDARD 17
		CXX_STANDARD 23
		LINKER_LANGUAGE "CXX"
		POSITION_INDEPENDENT_CODE ON
		CXX_VISIBILITY_PRESET "hidden"
		CXX_EXTENSIONS OFF
)


#
# Include directories
#
get_vendor_path(vendor)
set(DEFAULT_INCLUDE_DIRECTORIES
		"${vendor}/ankerl/include"
		"${vendor}/assimp/include"
		"${vendor}/dr_libs/include"
		"${vendor}/expected/include"
		"${vendor}/freetype2/include"
		"${vendor}/gli/include"
		"${vendor}/glm/include"
		"${vendor}/jolt/include"
		"${vendor}/spirv-headers/include"
		"${vendor}/spirv-tools/include"
		"${vendor}/nontype_fn/include"
		"${vendor}/ogg/include"
		"${vendor}/optional/include"
		"${vendor}/ryml/include"
		"${vendor}/sdl/include"
		"${vendor}/spdlog/include"
		"${vendor}/spng/include"
		"${vendor}/stb/include"
		"${vendor}/tinyexr/include"
		"${vendor}/vorbis/include"
		"${vendor}/vulkan-headers/include"
		"${vendor}/zlib/include"
)

set(TEST_INCLUDE_DIRECTORIES
		"${vendor}/gtest/include"
)

#
# Libraries
#
set(DEFAULT_LIBRARIES
		# External Targets
		${PROJECT_NAME}::External-assimp
		${PROJECT_NAME}::External-freetype
		${PROJECT_NAME}::External-ogg
		${PROJECT_NAME}::External-sdl
		${PROJECT_NAME}::External-spdlog
		${PROJECT_NAME}::External-spng
		${PROJECT_NAME}::External-vorbis
		${PROJECT_NAME}::External-vorbisenc
		${PROJECT_NAME}::External-vorbisfile
		${PROJECT_NAME}::External-zlib
		${PROJECT_NAME}::External-vulkan-loader
		${PROJECT_NAME}::External-jolt
)

if ("${CMAKE_CXX_COMPILER_ID}" MATCHES "GNU" OR "${CMAKE_SYSTEM_NAME}" MATCHES "Linux")
	set(DEFAULT_LIBRARIES
			${DEFAULT_LIBRARIES}
			${PROJECT_NAME}::External-libuuid
	)
endif ()

# Append Sanitizer Options
if (SANITIZER_LINK_LIBS)
	list(APPEND DEFAULT_LIBRARIES ${SANITIZER_LINK_LIBS})
endif ()

set(TEST_LIBRARIES
		# External Targets
		${PROJECT_NAME}::External-gtest
		${PROJECT_NAME}::External-gtest_main
		${PROJECT_NAME}::External-gmock
		${PROJECT_NAME}::External-gmock_main
)

if (${CMAKE_BUILD_TYPE} MATCHES "Debug")
	set(DEFAULT_LIBRARIES ${DEFAULT_LIBRARIES})
else ()
	set(DEFAULT_LIBRARIES ${DEFAULT_LIBRARIES})
endif ()

#
# Modules
#

# Modules every bundle, test and app may import without declaring them: std and the header-only vocabulary types.
#  Any other module is a dependency in `LIBRARIES`: a bundle module by its bundle (`${PROJECT_NAME}::Engine.Common`),
#  a vendor module by its provider (`${PROJECT_NAME}::glm.Module`). Providers reach dependents transitively.
set(DEFAULT_MODULES
		std
		std.compat
		tl.optional
		tl.expected
		ankerl.unordered_dense
		std23.function_ref
)

set(DEFAULT_MODULE_LIBRARIES ${DEFAULT_MODULES})
list(TRANSFORM DEFAULT_MODULE_LIBRARIES PREPEND "${PROJECT_NAME}::")
list(TRANSFORM DEFAULT_MODULE_LIBRARIES APPEND ".Module")

#
# Compile definitions
#
set(DEFAULT_COMPILE_DEFINITIONS
		SYSTEM_${SYSTEM_NAME_UPPER}
)

if (HELIOGRIM_ALLOC_GATE)
	if (NOT "${CMAKE_BUILD_TYPE}" STREQUAL "RelWithDebInfo")
		message(FATAL_ERROR "HELIOGRIM_ALLOC_GATE requires CMAKE_BUILD_TYPE=RelWithDebInfo (iterator debugging off, matches the vendor binaries).")
	endif ()
	list(APPEND DEFAULT_COMPILE_DEFINITIONS HG_ALLOC_GATE)
endif ()

if (${CMAKE_BUILD_TYPE} MATCHES "Debug")
	set(DEFAULT_COMPILE_DEFINITIONS ${DEFAULT_COMPILE_DEFINITIONS}
			_DEBUG # Custom Debug Preprocessor Flag
	)
endif ()
if (${CMAKE_BUILD_TYPE} MATCHES "Profile")
	set(DEFAULT_COMPILE_DEFINITIONS ${DEFAULT_COMPILE_DEFINITIONS}
			_PROFILING # Custom Debug Preprocessor Flag
	)
endif ()

# Observability tier: Coarse (0), Labeled (1), Full (2); `Auto` resolves from the build type on every configure.
set(HELIOGRIM_TRACE_TIER "Auto" CACHE STRING "Observability tier (Auto, Coarse, Labeled, Full)")
set_property(CACHE HELIOGRIM_TRACE_TIER PROPERTY STRINGS "Auto" "Coarse" "Labeled" "Full")

function(__heliogrim_trace_tier_value out_ tier_ config_)
	if (tier_ STREQUAL "Auto")
		if (config_ STREQUAL "Release" OR config_ STREQUAL "MinSizeRel")
			set(tier_ "Coarse")
		elseif (config_ STREQUAL "RelWithDebInfo")
			set(tier_ "Labeled")
		else ()
			set(tier_ "Full")
		endif ()
	endif ()

	if (tier_ STREQUAL "Coarse")
		set(${out_} 0 PARENT_SCOPE)
	elseif (tier_ STREQUAL "Labeled")
		set(${out_} 1 PARENT_SCOPE)
	elseif (tier_ STREQUAL "Full")
		set(${out_} 2 PARENT_SCOPE)
	else ()
		message(FATAL_ERROR "Unknown HELIOGRIM_TRACE_TIER '${tier_}'.")
	endif ()
endfunction()

get_property(__is_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if (__is_multi_config)
	set(__trace_tier_define "")
	foreach (__config IN ITEMS Debug Release RelWithDebInfo Profile MinSizeRel)
		__heliogrim_trace_tier_value(__value "${HELIOGRIM_TRACE_TIER}" "${__config}")
		string(APPEND __trace_tier_define "$<$<CONFIG:${__config}>:HELIOGRIM_TRACE_TIER=${__value}>")
	endforeach ()
	set(DEFAULT_COMPILE_DEFINITIONS ${DEFAULT_COMPILE_DEFINITIONS} "${__trace_tier_define}")
else ()
	__heliogrim_trace_tier_value(__value "${HELIOGRIM_TRACE_TIER}" "${CMAKE_BUILD_TYPE}")
	set(DEFAULT_COMPILE_DEFINITIONS ${DEFAULT_COMPILE_DEFINITIONS} HELIOGRIM_TRACE_TIER=${__value})
endif ()

# MSVC compiler options
if ("${CMAKE_CXX_COMPILER_ID}" MATCHES "MSVC")
	set(DEFAULT_COMPILE_DEFINITIONS ${DEFAULT_COMPILE_DEFINITIONS}
			_SCL_SECURE_NO_WARNINGS  # Calling any one of the potentially unsafe methods in the Standard C++ Library
			_CRT_SECURE_NO_WARNINGS  # Calling any one of the potentially unsafe methods in the CRT Library
	)
endif ()

# Append Sanitizer Options
if (SANITIZER_COMPILE_DEFINITIONS)
	list(APPEND DEFAULT_COMPILE_DEFINITIONS ${SANITIZER_COMPILE_DEFINITIONS})
endif ()

# Append Heliogrim Build Options
if (HELIOGRIM_USE_MAIN_THREAD_INJECTION)
	list(APPEND DEFAULT_COMPILE_DEFINITIONS "USE_MAIN_THREAD_INJECTION=TRUE")
endif ()

if (HELIOGRIM_PREVENT_MAIN_AUTO_SLEEP)
	list(APPEND DEFAULT_COMPILE_DEFINITIONS "PREVENT_MAIN_AUTO_SLEEP=TRUE")
endif ()

if (HELIOGRIM_DEBUG_EXT)
	list(APPEND DEFAULT_COMPILE_DEFINITIONS "DEBUG_EXT=TRUE")
endif ()

#
# Compile launch options
#

option(HELIOGRIM_USE_COMPILER_CACHE "Launch the C compiler, and C++ under clang-cl, through sccache (switches debug info to embedded /Z7)." ON)

if (HELIOGRIM_USE_COMPILER_CACHE)
	find_program(SCCACHE_PROGRAM sccache)
	if (SCCACHE_PROGRAM)
		set(CMAKE_C_COMPILER_LAUNCHER "${SCCACHE_PROGRAM}")
		# The launcher is for compiling only; linking stays uncached

		# sccache cannot cache objects sharing a PDB (/Zi); embed debug info (/Z7) instead (CMP0141)
		if ("${CMAKE_CXX_COMPILER_FRONTEND_VARIANT}" STREQUAL "MSVC" OR MSVC)
			set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "$<$<CONFIG:Debug,RelWithDebInfo,Profile>:Embedded>")
		endif ()
		# C++ only through clang-cl: verified to cache module compiles. sccache passes cl module compiles (-interface, -reference)
		#  through uncached; clang with the GNU frontend is unverified.
		if ("${CMAKE_CXX_COMPILER_ID}" STREQUAL "Clang" AND "${CMAKE_CXX_COMPILER_FRONTEND_VARIANT}" STREQUAL "MSVC")
			# shortcut: stock sccache inlines @*.modmap into one command line, which exceeds the Windows 32767 limit (os error 206) for large module targets;
			#  this needs an sccache that hands long command lines to the compiler as a response file (not in a release yet).
			# Hash without the checkout root, so worktrees share entries. The root is set per compile: the server is shared too and would keep
			#  the root of whoever started it. Direct mode is off, it returns a stale object when a new header shadows an included one.
			set(CMAKE_CXX_COMPILER_LAUNCHER "${CMAKE_COMMAND}" -E env "SCCACHE_BASEDIRS=${CMAKE_SOURCE_DIR}" SCCACHE_DIRECT=false "${SCCACHE_PROGRAM}")
			set(CMAKE_C_COMPILER_LAUNCHER "${CMAKE_CXX_COMPILER_LAUNCHER}")
			# See `cache_per_checkout`: stripping only the build directory keeps the checkout root in the hash.
			set(CHECKOUT_BOUND_LAUNCHER "${CMAKE_COMMAND}" -E env "SCCACHE_BASEDIRS=${CMAKE_BINARY_DIR}" SCCACHE_BASEDIRS_GIT_ROOT=false SCCACHE_DIRECT=false "${SCCACHE_PROGRAM}")

			# `__FILE__` and the source files in debug info must not name the worktree that built the object; lld-link puts the current root back
			#  into the PDB. The compiler command line recorded in the object still names it. The trailing slash keeps sibling checkouts
			#  (`<root>-wt`) out of the map.
			# shortcut: the map does not reach paths stored in a BMI, so a file compiled against a BMI from another worktree names that worktree's
			#  sources for inline module code; needs relative source paths from CMake, together with -fmodule-file-home-is-cwd.
			add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX>:/clang:-ffile-prefix-map=${CMAKE_SOURCE_DIR}/=./>")
			add_link_options("LINKER:/pdbsourcepath:${CMAKE_SOURCE_DIR}")

			# clang-cl takes the MSVC version from the installed cl.exe and bakes it into every BMI, but sccache does not hash it;
			#  pin it on the command line, or a toolset update serves stale BMIs that importers reject.
			execute_process(COMMAND "${CMAKE_CXX_COMPILER}" "-###" -c -TP -- NUL ERROR_VARIABLE __driver_jobs OUTPUT_QUIET)
			if (NOT __driver_jobs MATCHES "-fms-compatibility-version=([0-9.]+)")
				message(FATAL_ERROR "Could not read the MSVC compatibility version from `${CMAKE_CXX_COMPILER} -###`.")
			endif ()
			add_compile_options($<$<COMPILE_LANGUAGE:C,CXX>:-fms-compatibility-version=${CMAKE_MATCH_1}>)

			# The cache is shared by every checkout, and a BMI records its source by absolute path, which importers reopen for
			#  debug info; embed the sources, or a BMI cached from a deleted worktree fails with "cannot open file".
			add_compile_options($<$<COMPILE_LANGUAGE:CXX>:/clang:-fmodules-embed-all-files>)
		endif ()
		message(STATUS "Using sccache: ${SCCACHE_PROGRAM}")
	else ()
		message(WARNING "HELIOGRIM_USE_COMPILER_CACHE is ON, but sccache was not found.")
	endif ()
endif ()

# Required for a target that compiles an absolute checkout path into its objects (e.g. a fixture directory as definition):
#  the shared cache ignores the checkout root, so another worktree would get the object with this checkout's path in it.
function(cache_per_checkout target)
	if (CHECKOUT_BOUND_LAUNCHER)
		set_target_properties(${target} PROPERTIES
				C_COMPILER_LAUNCHER "${CHECKOUT_BOUND_LAUNCHER}"
				CXX_COMPILER_LAUNCHER "${CHECKOUT_BOUND_LAUNCHER}"
		)
	endif ()
endfunction()


#
# Compile options
#

set(DEFAULT_COMPILE_OPTIONS)

# MSVC compiler options
if ("${CMAKE_CXX_COMPILER_ID}" MATCHES "MSVC")
	set(DEFAULT_COMPILE_OPTIONS ${DEFAULT_COMPILE_OPTIONS}
			PRIVATE
			/MP           # -> build with multiple processes
			# Warning: /W4 will currently crash the msvc compiler with ICE 1001
			/W4           # -> warning level 4
			# /WX         # -> treat warnings as errors

			# Compiler Shared Options
			/Oi
			/Gy
			/Qpar
			/GR-
			/Gd
			/GT         # -> Fiber safe thread local storage

			/Zc:wchar_t
			/Zc:inline
			/Zc:forScope
			/Zc:__cplusplus
			/permissive-


			#$<$<CONFIG:Debug>:
			#/RTCc         # -> value is assigned to a smaller data type and results in a data loss
			#>
			$<$<CONFIG:Debug>:
			/RTC1
			/sdl
			/Oy-
			/Od
			/GS
			/JMC-
			/Zf
			/Zo
			>

			$<$<CONFIG:Release,RelWithDebInfo>:
			/O2
			/Ob3
			/Oty
			/Gw           # -> whole program global optimization
			/GS-          # -> buffer security check: no
			/GL           # -> whole program optimization: enable link-time code generation (disables Zi)
			/GF           # -> enable string pooling
			>

			# No manual c++11 enable for MSVC as all supported MSVC versions for cmake-init have C++11 implicitly enabled (MSVC >=2013)

			PUBLIC
			/wd4251       # -> disable warning: 'identifier': class 'type' needs to have dll-interface to be used by clients of class 'type2'
			/wd4592       # -> disable warning: 'identifier': symbol will be dynamically initialized (implementation limitation)
			# /wd4201     # -> disable warning: nonstandard extension used: nameless struct/union (caused by GLM)
			# /wd4127     # -> disable warning: conditional expression is constant (caused by Qt)
			/wd4996       # -> disable warning: 'deprecated'

			/wd4464
			/wd4514
			/volatile:iso
	)
endif ()

# GCC and Clang compiler options
if ("${CMAKE_CXX_COMPILER_ID}" MATCHES "GNU" OR "${CMAKE_CXX_COMPILER_ID}" MATCHES "Clang")
	set(DEFAULT_COMPILE_OPTIONS ${DEFAULT_COMPILE_OPTIONS}
			PRIVATE

			-Wall
			-Wextra
			-Wthread-safety-analysis
			-Wunused

			-Wreorder
			-Wmissing-braces
			-Wreturn-type
			-Wswitch
			-Wswitch-default
			-Wuninitialized
			-Wmissing-field-initializers

			# No RTTI: type queries go through the engine meta or virtual hooks.
			$<IF:$<STREQUAL:${CMAKE_CXX_COMPILER_FRONTEND_VARIANT},MSVC>,/GR-,-fno-rtti>

			-Wno-c++11-compat
			-Wno-c++14-compat
			-Wno-c++17-compat
			-Wno-c++20-compat

			-Wno-ignored-qualifiers
			-Wno-float-equal
			-Wno-padded

			# clang-cl reports ID Clang, so the MSVC-only /Ob3 never applies; follow CMake's /Ob1
			$<$<AND:$<STREQUAL:${CMAKE_CXX_COMPILER_FRONTEND_VARIANT},MSVC>,$<CONFIG:Release,RelWithDebInfo,Profile>>:/Ob2>

			$<$<CXX_COMPILER_ID:GNU>:
			-Wmaybe-uninitialized

			$<$<VERSION_GREATER:$<CXX_COMPILER_VERSION>,4.8>:
			-Wreturn-local-addr
			>
			>

			$<$<CXX_COMPILER_ID:Clang>:
			-Weffc++
			-Wpedantic
			-Wpedantic-macros
			-Wpedantic-core-features

			-Wno-c++98-compat

			-Wno-reserved-identifier
			-Wno-reserved-macro-identifier
			-Wno-documentation-unknown-command

			# TODO: Suppress for test cases, cause gtest will use this excessively
			-Wno-global-constructors

			-Wno-c++98-compat-pedantic
			-Wno-c++11-compat-pedantic
			-Wno-c++14-compat-pedantic
			-Wno-c++17-compat-pedantic

			# -Wreturn-stack-address # gives false positives
			-Wno-gnu-anonymous-struct
			-Wno-nested-anon-types
			>

			$<$<BOOL:${OPTION_COVERAGE_ENABLED}>:
			-fprofile-arcs
			-ftest-coverage
			>

			PUBLIC
			$<$<PLATFORM_ID:Darwin>:
			-pthread
			>

			# Required for CMake < 3.1; should be removed if minimum required CMake version is raised.
			$<$<VERSION_LESS:${CMAKE_VERSION},3.1>:
			-std=c++23
			>
	)
endif ()

# Append Sanitizer Options
if (SANITIZER_COMPILE_OPTIONS)
	list(APPEND DEFAULT_COMPILE_OPTIONS ${SANITIZER_COMPILE_OPTIONS})
endif ()


#
# Linker options
#

set(DEFAULT_LINKER_OPTIONS)

# Use pthreads on mingw and linux
if ("${CMAKE_CXX_COMPILER_ID}" MATCHES "GNU" OR "${CMAKE_SYSTEM_NAME}" MATCHES "Linux")
	set(DEFAULT_LINKER_OPTIONS
			PUBLIC
			${DEFAULT_LINKER_OPTIONS}
			-pthread
	)

	if (${OPTION_COVERAGE_ENABLED})
		set(DEFAULT_LINKER_OPTIONS
				PUBLIC
				${DEFAULT_LINKER_OPTIONS}
				-fprofile-arcs
				-ftest-coverage
		)
	endif ()
endif ()
