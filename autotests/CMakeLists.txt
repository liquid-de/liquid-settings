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
    fontconfigtest.cpp
    regiontest.cpp
    smoothscrolltest.cpp
    LINK_LIBRARIES liquidsettings_app Qt6::Test
)
foreach(t registrytest bindingtest pagesmoketest searchtest navigationtest updaterunnertest arrangementtest helperstest fontconfigtest regiontest smoothscrolltest)
    set_tests_properties(${t} PROPERTIES ENVIRONMENT "${TEST_ENV}")
endforeach()
target_compile_definitions(registrytest PRIVATE EXAMPLE_PLUGIN_DIR="${CMAKE_BINARY_DIR}/plugins/example/liquidsettings")
add_dependencies(registrytest liquidsettings_hello)
target_compile_definitions(fontconfigtest PRIVATE FIXTURE="${CMAKE_CURRENT_SOURCE_DIR}/data/fonts.conf")
target_compile_definitions(regiontest PRIVATE HELPER="${CMAKE_SOURCE_DIR}/data/liquid-settings-localegen")
