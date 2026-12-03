# An example pane loaded as a plugin. Built with the tests (registrytest loads it) and never
# installed, so it doesn't show up in the real app.
# A real plugin outside this repository uses find_package(LiquidSettings), links
# LiquidSettings::Core instead of the in-tree target, and is installed with
#   kcoreaddons_add_plugin(myplugin SOURCES mypage.cpp INSTALL_NAMESPACE "liquidsettings")
# A plain module rather than kcoreaddons_add_plugin(), which always adds an install rule.
add_library(liquidsettings_hello MODULE hello.cpp)
set_target_properties(liquidsettings_hello PROPERTIES PREFIX "")
target_link_libraries(liquidsettings_hello PRIVATE LiquidSettings::Core KF6::CoreAddons KF6::I18n KF6::ConfigCore)
# Dev builds: LIQUID_SETTINGS_PLUGIN_PATH=build/plugins/example/liquidsettings
set_target_properties(liquidsettings_hello PROPERTIES LIBRARY_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/liquidsettings)
