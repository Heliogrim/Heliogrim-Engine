cmake_minimum_required(VERSION 4.3.1)

message(STATUS "------------------------------------------------------------------")
message(STATUS "                                                                  ")
message(STATUS "              __  __     ___                  _                   ")
message(STATUS "             / / / /__  / (_)___  ____ ______(_)___ ___           ")
message(STATUS "            / /_/ / _ \\/ / / __ \\/ __ `/ ___/ / __ `__ \\          ")
message(STATUS "           / __  /  __/ / / /_/ / /_/ / /  / / / / / / /          ")
message(STATUS "          /_/ /_/\\___/_/_/\\____/\\__, /_/  /_/_/ /_/ /_/           ")
message(STATUS "                               /____/                             ")
message(STATUS "                                                                  ")
message(STATUS "------------------------------------------------------------------")
message(STATUS "| License: Private                                               |")
message(STATUS "| Url: https://git.neogc.net/heliogrim-workgroup/engine          |")
message(STATUS "------------------------------------------------------------------")

# Project Declaration
set_property(GLOBAL PROPERTY USE_FOLDERS ON)
set_property(GLOBAL PROPERTY CMAKE_FOLDER "External")
set(CMAKE_FOLDER "External")
set(IDE_FOLDER "Heliogrim")

project("Heliogrim" VERSION 1.0 LANGUAGES C CXX)

# CMake Tools
include(cmake/GlobalSettings.cmake)
include(cmake/Architecture.cmake)
include(cmake/BuildType.cmake)
include(cmake/Tools.cmake)
include(cmake/Options.cmake)
include(cmake/Managed.cmake)
include(cmake/HealthCheck.cmake)
include(cmake/AgentLinkCheck.cmake)
include(cmake/ExceptionCopyCheck.cmake)
include(cmake/LinkTimeOpt.cmake)
include(cmake/Sanitizers.cmake)
include(cmake/MakeExecutableProject.cmake)
include(cmake/MakeToolProject.cmake)
include(cmake/MakeLibraryProject.cmake)
include(cmake/MakeModuleInterface.cmake)
include(cmake/MakeTestProject.cmake)
include(cmake/DeployDynLibs.cmake)

set(CMAKE_C_STANDARD 17)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED True)

#
set(CMAKE_CONFIGURATION_TYPES "Debug;Release;Profile")

# Project Options

include(cmake/Dependencies.cmake)
include(cmake/Discover.cmake)
include(Options.cmake)

# Project Directories
## Deployment / Distribution directories will be configured within make library/test functions

# Tools
enable_cppcheck(OFF)
enable_clang_tidy(OFF)
enable_deploy(ON)

# Compile Options
include(cmake/PreprocDefinitions.cmake)
include(cmake/CompileOptions.cmake)

# Modules
make_std_module()
discover_and_hydrate_vendor()
discover_and_hydrate_targets()
discover_and_hydrate_tests()
enable_testing()
add_test(NAME CMake.MakeModuleInterface COMMAND ${CMAKE_COMMAND} -P ${CMAKE_SOURCE_DIR}/cmake/test/MakeModuleInterface.Test.cmake)
add_test(NAME CMake.MakeLibraryProject COMMAND ${CMAKE_COMMAND} -P ${CMAKE_SOURCE_DIR}/cmake/test/MakeLibraryProject.Test.cmake)
add_exception_copy_test()
add_agent_checks()
