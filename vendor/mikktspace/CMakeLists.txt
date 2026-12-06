function(library_mikktspace_init)

	cmake_minimum_required(VERSION 3.25.1)
	include(FetchContent)

	name_to_external_alias(alias "mikktspace")

	get_external_source_path(vendor_src_path "mikktspace")

	# Upstream has no CMake and no tags, so the commit is pinned. The zlib notice stays in the fetched header/source.
	CachedFetchContent_Declare(
			mikktspace
			GIT_REPOSITORY https://github.com/mmikk/MikkTSpace.git
			GIT_TAG 3e895b49d05ea07e4c2133156cfa94369e19e409
			GIT_SHALLOW FALSE
			SOURCE_DIR "${vendor_src_path}"
			PATCH_COMMAND git restore mikktspace.c
			COMMAND git apply ../mikktspace.patch --ignore-space-change
			EXCLUDE_FROM_ALL
	)
	FetchContent_MakeAvailable(
			mikktspace
	)

	# Setup Library
	add_library(mikktspace STATIC "${vendor_src_path}/mikktspace.c")
	target_include_directories(mikktspace SYSTEM PUBLIC "${vendor_src_path}")
	add_library(${PROJECT_NAME}::${alias} ALIAS mikktspace)

	export(TARGETS mikktspace NAMESPACE External:: FILE ${PROJECT_BINARY_DIR}/cmake/${alias}/${alias}-export.cmake)

	# Deployment
	get_external_lib_path(vendor_dist_path "mikktspace")
	set_batch_target_properties(mikktspace ${vendor_dist_path})

endfunction()

# Push to setup
add_managed_library(NAME mikktspace CALL library_mikktspace_init ORDER_INDEPENDENT ON)
