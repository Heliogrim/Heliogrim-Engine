function(library_cgltf_init)

	cmake_minimum_required(VERSION 3.25.1)
	include(FetchContent)

	name_to_external_alias(alias "cgltf")

	get_external_source_path(vendor_src_path "cgltf")

	# v1.15 is commit 360db1a95480fe102ae9c69b27c5d101167ff5ba. The MIT notice stays in the fetched `cgltf.h`.
	CachedFetchContent_Declare(
			cgltf
			GIT_REPOSITORY https://github.com/jkuhlmann/cgltf.git
			GIT_TAG 360db1a95480fe102ae9c69b27c5d101167ff5ba
			GIT_SHALLOW FALSE
			SOURCE_DIR "${vendor_src_path}"
			EXCLUDE_FROM_ALL
	)
	FetchContent_MakeAvailable(
			cgltf
	)

	# Single-header library: one translation unit holds the implementation.
	set(cgltf_impl "${PROJECT_BINARY_DIR}/cgltf/cgltf_impl.c")
	file(GENERATE OUTPUT "${cgltf_impl}" CONTENT "#define CGLTF_IMPLEMENTATION\n#include \"cgltf.h\"\n")

	# Setup Library
	add_library(cgltf STATIC "${cgltf_impl}")
	target_include_directories(cgltf SYSTEM PUBLIC "${vendor_src_path}")
	add_library(${PROJECT_NAME}::${alias} ALIAS cgltf)

	export(TARGETS cgltf NAMESPACE External:: FILE ${PROJECT_BINARY_DIR}/cmake/${alias}/${alias}-export.cmake)

	# Deployment
	get_external_lib_path(vendor_dist_path "cgltf")
	set_batch_target_properties(cgltf ${vendor_dist_path})

endfunction()

# Push to setup
add_managed_library(NAME cgltf CALL library_cgltf_init ORDER_INDEPENDENT ON)
