find_package(Qt6 ${QT_MIN_VERSION} CONFIG REQUIRED COMPONENTS Test)
include(ECMAddTests)

# Tests run offscreen with QStandardPaths test mode, so they never touch your real config.
set(TEST_ENV "QT_QPA_PLATFORM=offscreen")

ecm_add_tests(
    registrytest.cpp
    bindingtest.cpp
    pagesmoketest.cpp
    searchtest.cpp
    navigationtest.cpp
    updaterunnertest.cpp
    arrangementtest.cpp
    helperstest.cpp
    LINK_LIBRARIES liquidsettings_app Qt6::Test
)
foreach(t registrytest bindingtest pagesmoketest searchtest navigationtest updaterunnertest arrangementtest helperstest)
    set_tests_properties(${t} PROPERTIES ENVIRONMENT "${TEST_ENV}")
endforeach()
target_compile_definitions(registrytest PRIVATE EXAMPLE_PLUGIN_DIR="${CMAKE_BINARY_DIR}/plugins/example/liquidsettings")
add_dependencies(registrytest liquidsettings_hello)
