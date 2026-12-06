cmake_minimum_required(VERSION 3.22)
project(liquid-settings VERSION 0.1.0 LANGUAGES CXX)

set(QT_MIN_VERSION 6.7.0)
set(KF_MIN_VERSION 6.10.0)

find_package(ECM ${KF_MIN_VERSION} REQUIRED NO_MODULE)
set(CMAKE_MODULE_PATH ${ECM_MODULE_PATH})

include(KDEInstallDirs)
include(KDECMakeSettings)
include(KDECompilerSettings NO_POLICY_SCOPE)
include(ECMInstallIcons)
include(FeatureSummary)
include(CMakePackageConfigHelpers)
include(GenerateExportHeader)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)

find_package(Qt6 ${QT_MIN_VERSION} REQUIRED COMPONENTS Core Gui GuiPrivate Widgets Svg DBus Concurrent ShaderTools Xml)
find_package(KF6 ${KF_MIN_VERSION} REQUIRED COMPONENTS
    CoreAddons I18n Config ConfigWidgets ColorScheme IconThemes WindowSystem DBusAddons
    Service KIO Solid NetworkManagerQt BluezQt Prison KCMUtils GlobalAccel XmlGui)
find_package(KF6PulseAudioQt REQUIRED)
find_package(KF6Screen REQUIRED)

add_compile_definitions(QT_NO_KEYWORDS TRANSLATION_DOMAIN="liquid-settings")
remove_definitions(-DQT_NO_CAST_FROM_ASCII -DQT_NO_CAST_TO_ASCII -DQT_NO_CAST_FROM_BYTEARRAY)

set(LOCALEGEN_HELPER "${CMAKE_INSTALL_PREFIX}/lib/liquid-settings/liquid-settings-localegen")
add_subdirectory(src)
if(BUILD_TESTING)
    # The example plugin only exists for registrytest and the README; it is never installed.
    add_subdirectory(plugins)
    add_subdirectory(autotests)
endif()

install(FILES data/org.kde.liquidsettings.desktop DESTINATION ${KDE_INSTALL_APPDIR})
# Root helper for Language & Region: enables locales in /etc/locale.gen and runs locale-gen,
# through pkexec with its own polkit action.
install(PROGRAMS data/liquid-settings-localegen DESTINATION ${CMAKE_INSTALL_PREFIX}/lib/liquid-settings)
configure_file(data/org.kde.liquidsettings.localegen.policy.in ${CMAKE_CURRENT_BINARY_DIR}/org.kde.liquidsettings.localegen.policy @ONLY)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/org.kde.liquidsettings.localegen.policy DESTINATION ${KDE_INSTALL_DATADIR}/polkit-1/actions)


feature_summary(WHAT ALL FATAL_ON_MISSING_REQUIRED_PACKAGES)
