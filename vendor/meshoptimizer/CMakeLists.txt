function(library_meshoptimizer_init)

	cmake_minimum_required(VERSION 3.25.1)
	include(FetchContent)

	name_to_external_alias(alias "meshoptimizer")

	#
	set(BUILD_SHARED_LIBS OFF CACHE INTERNAL "" FORCE)
	set(MESHOPT_BUILD_DEMO OFF CACHE INTERNAL "" FORCE)
	set(MESHOPT_BUILD_GLTFPACK OFF CACHE INTERNAL "" FORCE)
	set(MESHOPT_BUILD_SHARED_LIBS OFF CACHE INTERNAL "" FORCE)
	set(MESHOPT_INSTALL OFF CACHE INTERNAL "" FORCE)

	get_external_source_path(vendor_src_path "meshoptimizer")

	CachedFetchContent_Declare(
			meshoptimizer
			GIT_REPOSITORY https://github.com/zeux/meshoptimizer.git
			GIT_TAG 9e1f07b159d3cb777f1c67ed31fc11fd117986f4 # v1.3
			GIT_SHALLOW FALSE
			SOURCE_DIR "${vendor_src_path}"
			EXCLUDE_FROM_ALL
	)
	FetchContent_MakeAvailable(
			meshoptimizer
	)

	# Setup Library
	add_library(${PROJECT_NAME}::${alias} ALIAS meshoptimizer)

	# keeps the header warnings out of the consumers' build
	set_target_properties(meshoptimizer PROPERTIES SYSTEM ON)

	export(TARGETS meshoptimizer NAMESPACE External:: FILE ${PROJECT_BINARY_DIR}/cmake/${alias}/${alias}-export.cmake)

	# Deployment
	get_external_lib_path(vendor_dist_path "meshoptimizer")
	set_batch_target_properties(meshoptimizer ${vendor_dist_path})

endfunction()

# Push to setup
add_managed_library(NAME meshoptimizer CALL library_meshoptimizer_init ORDER_INDEPENDENT ON)
