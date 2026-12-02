# An example pane loaded as a plugin. Built (so the tests can load it) but not installed.
# Outside this repository the same file works after find_package(LiquidSettings), linking
# LiquidSettings::Core instead of the in-tree target, and adding
#   install(TARGETS liquidsettings_hello DESTINATION ${KDE_INSTALL_PLUGINDIR}/liquidsettings)
kcoreaddons_add_plugin(liquidsettings_hello SOURCES hello.cpp INSTALL_NAMESPACE "liquidsettings")
target_link_libraries(liquidsettings_hello PRIVATE LiquidSettings::Core KF6::I18n KF6::ConfigCore)
# Dev builds: LIQUID_SETTINGS_PLUGIN_PATH=build/plugins/example/liquidsettings
set_target_properties(liquidsettings_hello PROPERTIES LIBRARY_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/liquidsettings)
