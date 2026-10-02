cmake_minimum_required(VERSION 3.16)
# Standalone harness, also usable via add_subdirectory(tests/duplicate_operations).
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(KMillerDuplicateOperationsTests LANGUAGES CXX)
    enable_testing()
    find_package(ECM REQUIRED NO_MODULE)
    list(APPEND CMAKE_MODULE_PATH ${ECM_MODULE_PATH})
endif()
find_package(Qt6 REQUIRED COMPONENTS Test Widgets)
find_package(KF6KIO REQUIRED)
find_package(KF6WidgetsAddons REQUIRED)
add_executable(kmiller_dialog_stacking_test dialog_stacking_test.cpp ../../src/FileOpsService.cpp)
set_target_properties(kmiller_dialog_stacking_test PROPERTIES
    AUTOMOC ON CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
target_include_directories(kmiller_dialog_stacking_test PRIVATE ../../src)
target_link_libraries(kmiller_dialog_stacking_test PRIVATE
    Qt6::Test Qt6::Widgets KF6::KIOCore KF6::KIOWidgets KF6::WidgetsAddons)
# Run inside qa_isolated_session.py AND qa_filesystem_sandbox.py; it enables
# real job UI and writes only its QTemporaryDir fixture. Not a bare CTest.
add_executable(kmiller_duplicate_operations_test
    duplicate_operations_test.cpp
    ../../src/PaneFileOperationCoordinator.cpp
    ../../src/FileOpsService.cpp)
set_target_properties(kmiller_duplicate_operations_test PROPERTIES
    AUTOMOC ON CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
target_include_directories(kmiller_duplicate_operations_test PRIVATE ../../src)
target_link_libraries(kmiller_duplicate_operations_test PRIVATE
    Qt6::Test Qt6::Widgets KF6::KIOCore KF6::KIOWidgets KF6::WidgetsAddons)
add_test(NAME kmiller_duplicate_operations COMMAND kmiller_duplicate_operations_test)
set_tests_properties(kmiller_duplicate_operations PROPERTIES TIMEOUT 30)
