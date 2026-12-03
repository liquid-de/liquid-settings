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

find_package(Qt6 ${QT_MIN_VERSION} REQUIRED COMPONENTS Core Gui GuiPrivate Widgets Svg DBus Concurrent ShaderTools)
find_package(KF6 ${KF_MIN_VERSION} REQUIRED COMPONENTS
    CoreAddons I18n Config ConfigWidgets ColorScheme IconThemes WindowSystem DBusAddons
    Service KIO Solid NetworkManagerQt BluezQt Prison)
find_package(KF6PulseAudioQt REQUIRED)
find_package(KF6Screen REQUIRED)

add_compile_definitions(QT_NO_KEYWORDS TRANSLATION_DOMAIN="liquid-settings")
remove_definitions(-DQT_NO_CAST_FROM_ASCII -DQT_NO_CAST_TO_ASCII -DQT_NO_CAST_FROM_BYTEARRAY)

add_subdirectory(src)
if(BUILD_TESTING)
    # The example plugin only exists for registrytest and the README; it is never installed.
    add_subdirectory(plugins)
    add_subdirectory(autotests)
endif()

install(FILES data/org.kde.liquidsettings.desktop DESTINATION ${KDE_INSTALL_APPDIR})

feature_summary(WHAT ALL FATAL_ON_MISSING_REQUIRED_PACKAGES)
