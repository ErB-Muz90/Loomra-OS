# The screen saver itself: a KWin effect built against the exact KWin it
# runs in, like the other effects here. The savers come from
# WildOS.ScreenSavers (../module).
find_package(ECM 6.0 REQUIRED NO_MODULE)
list(APPEND CMAKE_MODULE_PATH ${ECM_MODULE_PATH} ${ECM_FIND_MODULE_DIR})
find_package(Qt6 6.8 REQUIRED COMPONENTS DBus Quick Widgets)
find_package(KWin 6.3 REQUIRED)
find_package(KF6 6.10 REQUIRED COMPONENTS Config GlobalAccel)

add_library(wildos_screensaver MODULE screensaver.cpp screensaver.h screensaver.qrc)
set_target_properties(wildos_screensaver PROPERTIES AUTOMOC ON AUTORCC ON PREFIX "")
# The factory macro declares the Q_OBJECT plugin class, so moc has to see it.
set_property(TARGET wildos_screensaver APPEND PROPERTY AUTOMOC_MACRO_NAMES KWIN_EFFECT_FACTORY)
target_link_libraries(wildos_screensaver PRIVATE KWin::kwin KF6::ConfigCore KF6::GlobalAccel Qt6::Core Qt6::DBus Qt6::Quick)

install(TARGETS wildos_screensaver LIBRARY DESTINATION ${QT6_INSTALL_PLUGINS}/kwin/effects/plugins)
