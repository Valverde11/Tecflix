add_executable(metadata_service_tests
    api_server_test.cpp
    catalog_service_test.cpp
    config_test.cpp
    in_memory_video_repository_test.cpp
    time_util_test.cpp
    video_json_test.cpp
    video_validation_test.cpp
    "${CMAKE_CURRENT_SOURCE_DIR}/../../../../shared/observability/tests/http_metrics_tracker_test.cpp"
)
target_link_libraries(metadata_service_tests PRIVATE
    metadata_core GTest::gtest_main metadata_warnings
)

include(GoogleTest)
gtest_discover_tests(metadata_service_tests)

if(METADATA_ENABLE_MONGO)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_executable(mongo_repository_tests mongo_repository_test.cpp)
    target_link_libraries(mongo_repository_tests PRIVATE metadata_mongo GTest::gtest_main metadata_warnings)
    add_test(NAME MongoRepository COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/../../../../scripts/tecflix_v2_repository_fixture.py"
        mongo $<TARGET_FILE:mongo_repository_tests>)
    set_tests_properties(MongoRepository PROPERTIES TIMEOUT 90)
endif()

if(METADATA_ENABLE_MONGO AND UNIX)
    add_test(NAME MetadataStartup COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/../../../../scripts/tecflix_v2_repository_fixture.py"
        mongo "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/../../../../scripts/tecflix_v2_startup_test.py"
        $<TARGET_FILE:metadata-service>)
    set_tests_properties(MetadataStartup PROPERTIES TIMEOUT 90)
endif()

if(CMAKE_CXX_FLAGS MATCHES "-fprofile-instr-generate")
    # GoogleTest's launcher is not production code. Its main otherwise shares
    # the counter name of the instrumented service entry point.
    target_compile_options(gtest_main PRIVATE -fno-profile-instr-generate -fno-coverage-mapping)
endif()
