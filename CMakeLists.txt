cmake_minimum_required(VERSION 3.24)
project(simple_ate LANGUAGES CXX)
find_package(libsimple CONFIG REQUIRED COMPONENTS native_gui test_engine
                                                  test_results)
find_package(nlohmann_json 3.12 CONFIG REQUIRED)
set(ATE_RUNTIME_DIRS
    ""
    CACHE STRING "Extra runtime DLL directories")
if(MSVC)
  add_compile_options(/utf-8 /Zc:preprocessor)
endif()

add_library(ate_core STATIC src/sequence.cpp src/project.cpp)
target_compile_features(ate_core PUBLIC cxx_std_23)
target_include_directories(ate_core PUBLIC src)
target_link_libraries(ate_core PUBLIC libsimple::test_results
                                      nlohmann_json::nlohmann_json)

add_executable(simple-ate src/studio.cpp)
target_link_libraries(simple-ate PRIVATE ate_core libsimple::native_gui)
libsimple_deploy_runtime(TARGET simple-ate SEARCH_DIRECTORIES
                         ${ATE_RUNTIME_DIRS})

include(CTest)
if(BUILD_TESTING)
  add_executable(ate-tests tests/core.cpp)
  target_link_libraries(ate-tests PRIVATE ate_core)
  set_target_properties(ate-tests PROPERTIES RUNTIME_OUTPUT_DIRECTORY
                                             "${CMAKE_BINARY_DIR}/tests")
  libsimple_deploy_runtime(TARGET ate-tests SEARCH_DIRECTORIES
                           ${ATE_RUNTIME_DIRS})
  foreach(
    case IN
    ITEMS project
          normal
          fail
          limit
          timeout
          debug
          cancel)
    add_test(NAME ate_${case} COMMAND ate-tests ${case})
    set_tests_properties(ate_${case} PROPERTIES TIMEOUT 20)
  endforeach()
endif()
