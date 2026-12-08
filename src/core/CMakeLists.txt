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
# Bundled macOS-style tile glyphs (white on transparent, 24x24), looked up by icon name.
qt_add_resources(LiquidSettingsCore "glyphs"
    PREFIX "/liquidsettings/glyphs"
    BASE theme/glyphs
    FILES
        theme/glyphs/accessories-text-editor.svg
        theme/glyphs/applications-all.svg
        theme/glyphs/applications-internet.svg
        theme/glyphs/audio-headphones.svg
        theme/glyphs/audio-speakers.svg
        theme/glyphs/audio-volume-high.svg
        theme/glyphs/battery-full-charging.svg
        theme/glyphs/camera-video.svg
        theme/glyphs/chronometer.svg
        theme/glyphs/computer.svg
        theme/glyphs/contrast.svg
        theme/glyphs/dialog-warning.svg
        theme/glyphs/document-open.svg
        theme/glyphs/drive-harddisk.svg
        theme/glyphs/face-smile.svg
        theme/glyphs/games-config-theme.svg
        theme/glyphs/globe.svg
        theme/glyphs/help-about.svg
        theme/glyphs/input-keyboard.svg
        theme/glyphs/input-mouse.svg
        theme/glyphs/input-touchpad.svg
        theme/glyphs/list-add.svg
        theme/glyphs/mail-message.svg
        theme/glyphs/monitor.svg
        theme/glyphs/music-note-16th.svg
        theme/glyphs/network-bluetooth.svg
        theme/glyphs/network-vpn.svg
        theme/glyphs/network-wired.svg
        theme/glyphs/network-wireless.svg
        theme/glyphs/notifications.svg
        theme/glyphs/package.svg
        theme/glyphs/preferences-desktop-accessibility.svg
        theme/glyphs/preferences-desktop-keyboard-shortcut.svg
        theme/glyphs/preferences-desktop-locale.svg
        theme/glyphs/preferences-desktop-theme-global.svg
        theme/glyphs/preferences-desktop-wallpaper.svg
        theme/glyphs/preferences-system-time.svg
        theme/glyphs/raindrop.svg
        theme/glyphs/redshift-status-on.svg
        theme/glyphs/search.svg
        theme/glyphs/settings-configure.svg
        theme/glyphs/smartphone.svg
        theme/glyphs/system-file-manager.svg
        theme/glyphs/system-lock-screen.svg
        theme/glyphs/system-reboot.svg
        theme/glyphs/system-run.svg
        theme/glyphs/tidedrop.svg
        theme/glyphs/update-high.svg
        theme/glyphs/update-medium.svg
        theme/glyphs/update-none.svg
        theme/glyphs/user-identity.svg
        theme/glyphs/user-trash.svg
        theme/glyphs/utilities-terminal.svg
        theme/glyphs/view-calendar.svg
        theme/glyphs/view-grid.svg
        theme/glyphs/view-list-details.svg
        theme/glyphs/view-list-icons.svg
        theme/glyphs/view-more.svg
        theme/glyphs/viewimage.svg
        theme/glyphs/weather-few-clouds.svg
        theme/glyphs/window.svg
)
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
