# LiquidSettingsCore: the page API, control kit and theme. Shared and installed, so
# plugins built outside this repository can link against it.
add_library(LiquidSettingsCore SHARED
    page.cpp
    registry.cpp
    controls.cpp
    binding.cpp
    system.cpp
    theme/theme.cpp
    theme/icons.cpp
)
add_library(LiquidSettings::Core ALIAS LiquidSettingsCore)
generate_export_header(LiquidSettingsCore BASE_NAME liquidsettings EXPORT_FILE_NAME liquidsettings_export.h)
set_target_properties(LiquidSettingsCore PROPERTIES
    VERSION ${PROJECT_VERSION}
    SOVERSION 0
    OUTPUT_NAME liquidsettingscore
    EXPORT_NAME Core
)
target_include_directories(LiquidSettingsCore PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
    $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}>
    $<INSTALL_INTERFACE:${KDE_INSTALL_INCLUDEDIR}/LiquidSettings>
)
target_link_libraries(LiquidSettingsCore
    PUBLIC Qt6::Widgets Qt6::DBus KF6::CoreAddons
    PRIVATE KF6::I18n KF6::ConfigCore KF6::KIOGui
)

install(TARGETS LiquidSettingsCore EXPORT LiquidSettingsTargets ${KDE_INSTALL_TARGETS_DEFAULT_ARGS})
install(FILES
    page.h registry.h controls.h binding.h system.h
    ${CMAKE_CURRENT_BINARY_DIR}/liquidsettings_export.h
    DESTINATION ${KDE_INSTALL_INCLUDEDIR}/LiquidSettings)
install(FILES theme/theme.h theme/icons.h DESTINATION ${KDE_INSTALL_INCLUDEDIR}/LiquidSettings/theme)

set(CMAKECONFIG_INSTALL_DIR ${KDE_INSTALL_CMAKEPACKAGEDIR}/LiquidSettings)
configure_package_config_file(LiquidSettingsConfig.cmake.in ${CMAKE_CURRENT_BINARY_DIR}/LiquidSettingsConfig.cmake
    INSTALL_DESTINATION ${CMAKECONFIG_INSTALL_DIR})
write_basic_package_version_file(${CMAKE_CURRENT_BINARY_DIR}/LiquidSettingsConfigVersion.cmake
    VERSION ${PROJECT_VERSION} COMPATIBILITY SameMinorVersion)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/LiquidSettingsConfig.cmake ${CMAKE_CURRENT_BINARY_DIR}/LiquidSettingsConfigVersion.cmake
    DESTINATION ${CMAKECONFIG_INSTALL_DIR})
install(EXPORT LiquidSettingsTargets NAMESPACE LiquidSettings:: DESTINATION ${CMAKECONFIG_INSTALL_DIR})
