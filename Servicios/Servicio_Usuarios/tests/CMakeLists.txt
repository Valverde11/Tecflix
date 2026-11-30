add_executable(user_service_tests
    api_error_test.cpp
    api_server_test.cpp
    auth_service_test.cpp
    base64_url_test.cpp
    binary_file_test.cpp
    btree_key_test.cpp
    btree_test.cpp
    btree_node_test.cpp
    btree_remove_test.cpp
    byte_codec_test.cpp
    config_test.cpp
    crypto_primitives_test.cpp
    page_file_test.cpp
    quota_operation_journal_test.cpp
    quota_idempotency_test.cpp
    password_hasher_test.cpp
    service_token_verifier_test.cpp
    user_controller_test.cpp
    user_data_file_test.cpp
    user_record_test.cpp
    user_repository_test.cpp
    user_service_test.cpp
    user_validator_test.cpp
    username_index_test.cpp
    "${CMAKE_CURRENT_SOURCE_DIR}/../../../shared/observability/tests/http_metrics_tracker_test.cpp"
)
target_link_libraries(user_service_tests PRIVATE
    user_service_core GTest::gtest_main user_service_warnings
)

include(GoogleTest)
gtest_discover_tests(user_service_tests)

if(USER_SERVICE_ENABLE_POSTGRES)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_executable(postgres_repository_tests postgres_repository_test.cpp)
    target_link_libraries(postgres_repository_tests PRIVATE
        user_service_core GTest::gtest_main user_service_warnings PostgreSQL::PostgreSQL)
    target_include_directories(postgres_repository_tests PRIVATE "${PQXX_INCLUDE_DIR}")
    set_property(TARGET postgres_repository_tests PROPERTY CXX_STANDARD 20)
    add_test(NAME PostgresRepository COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/../../../scripts/tecflix_v2_repository_fixture.py"
        postgres $<TARGET_FILE:postgres_repository_tests>)
    set_tests_properties(PostgresRepository PROPERTIES TIMEOUT 90)
endif()

if(UNIX)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_test(NAME UsersStartup COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/../../../scripts/tecflix_v2_startup_test.py"
        $<TARGET_FILE:user-service>)
endif()

if(CMAKE_CXX_FLAGS MATCHES "-fprofile-instr-generate")
    # GoogleTest's launcher is not production code. Its main otherwise shares
    # the counter name of the instrumented service entry point.
    target_compile_options(gtest_main PRIVATE -fno-profile-instr-generate -fno-coverage-mapping)
endif()
