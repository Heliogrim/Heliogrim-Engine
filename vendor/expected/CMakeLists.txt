function(library_expected_init)

    cmake_minimum_required(VERSION 3.25.1)
    include(FetchContent)

    name_to_external_alias(alias "expected")

    # Include Sub-Project
    get_external_include_path(vendor_inc_path "expected")
    get_external_source_path(vendor_src_path "expected")

    CachedFetchContent_Declare(
            expected
            GIT_REPOSITORY https://github.com/TartanLlama/expected.git
            GIT_TAG v1.1.0
            GIT_SUBMODULES_RECURSE FALSE
            GIT_SHALLOW TRUE
            SOURCE_DIR "${vendor_src_path}"
            # `static constexpr` tags have internal linkage, which MSVC refuses to export from the `tl.expected` module.
            PATCH_COMMAND git restore include/tl/expected.hpp
            COMMAND git apply ../expected.patch --ignore-space-change
            COMMAND ${CMAKE_COMMAND} -E rm -f -- "${vendor_src_path}/CMakeLists.txt"
            EXCLUDE_FROM_ALL
            OVERRIDE_FIND_PACKAGE
    )
    FetchContent_MakeAvailable(
            expected
    )

    # Setup Library
    install_includes(
            DIRECTORY "${vendor_src_path}/include/"
            DESTINATION "${vendor_inc_path}/"
    )

    make_vendor_module(MODULE_NAME tl.expected HEADERS tl/expected.hpp SCAN_DIR "${vendor_inc_path}")

endfunction()

# Push to setup
add_managed_library(NAME expected CALL library_expected_init ORDER_INDEPENDENT ON)