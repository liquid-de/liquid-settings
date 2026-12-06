add_subdirectory(core)

# Window + in-tree pages. An OBJECT library, so every page's static registration is
# linked into the executable (and into the autotests that need the pages).
add_library(liquidsettings_app OBJECT
    window/framelesshelper.cpp
    window/windowbuttons.cpp
    window/chrome.cpp
    window/toolbararea.cpp
    window/glasslayer.cpp
    window/sidebar.cpp
    window/mainwindow.cpp
)
add_subdirectory(pages)

target_compile_definitions(liquidsettings_app PRIVATE LOCALEGEN_HELPER="${LOCALEGEN_HELPER}")
target_include_directories(liquidsettings_app PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/window)

qt6_add_shaders(liquidsettings_app "glass_shaders"
    PREFIX "/shaders"
    BASE window
    FILES
        window/glass.vert
        window/glass.frag
)

target_link_libraries(liquidsettings_app PUBLIC
    LiquidSettingsCore
    Qt6::Widgets Qt6::GuiPrivate Qt6::Svg Qt6::DBus Qt6::Concurrent Qt6::Xml
    KF6::CoreAddons KF6::I18n KF6::ConfigCore KF6::ConfigGui KF6::ConfigWidgets KF6::ColorScheme
    KF6::IconThemes KF6::WindowSystem KF6::DBusAddons KF6::Service KF6::KIOCore KF6::KIOGui KF6::KIOWidgets
    KF6::KCMUtils KF6::Solid KF6::NetworkManagerQt KF6::BluezQt KF6::PulseAudioQt KF6::Screen KF6::Prison
    KF6::GlobalAccel KF6::XmlGui
)

add_executable(liquid-settings main.cpp)
target_compile_definitions(liquid-settings PRIVATE LIQUID_SETTINGS_VERSION="${PROJECT_VERSION}")
target_link_libraries(liquid-settings PRIVATE liquidsettings_app)
install(TARGETS liquid-settings ${KDE_INSTALL_TARGETS_DEFAULT_ARGS})
