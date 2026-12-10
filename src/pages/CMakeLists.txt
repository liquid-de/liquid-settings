# In-tree sections. To add one: create pages/<id>/<id>.cpp ending in
# LIQUID_SETTINGS_PAGE(MyPage, [] { PageInfo i; ...; return i; }) and list it here.
set(PAGES
    general/general.cpp
    general/about.cpp
    general/storage.cpp
    general/softwareupdate.cpp
    general/updaterunner.cpp
    general/loginitems.cpp
    general/defaultapps.cpp
    general/bootsplash.cpp
    general/datetime.cpp
    general/languageregion.cpp
    energy/energy.cpp
    lockscreen/lockscreen.cpp
    appearance/appearance.cpp
    appearance/fontconfigfile.cpp
    accessibility/accessibility.cpp
    liquidshell/dock.cpp
    liquidshell/glass.cpp
    liquidshell/tray.cpp
    displays/arrangement.cpp
    displays/displays.cpp
    displays/nightlight.cpp
    wallpaper/wallpaper.cpp
    network/netcommon.cpp
    network/connectioneditor.cpp
    network/wifi.cpp
    network/network.cpp
    bluetooth/bluetooth.cpp
    tidedrop/tidedrop.cpp
    beacon/beacon.cpp
    sound/sound.cpp
    notifications/notifications.cpp
    windows/windows.cpp
    input/keyboard.cpp
    input/shortcuts.cpp
    input/mouse.cpp
    users/users.cpp
)
list(TRANSFORM PAGES PREPEND ${CMAKE_CURRENT_SOURCE_DIR}/)
target_sources(liquidsettings_app PRIVATE ${PAGES})
