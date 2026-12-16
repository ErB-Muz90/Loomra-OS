# Arranged windows run inside KWin, so like hot corners they are built
# against the exact KWin that loads them.
find_package(ECM 6.0 REQUIRED NO_MODULE)
list(APPEND CMAKE_MODULE_PATH ${ECM_MODULE_PATH} ${ECM_FIND_MODULE_DIR})
find_package(Qt6 6.8 REQUIRED COMPONENTS DBus Widgets)
find_package(KWin 6.3 REQUIRED)
find_package(KF6 6.10 REQUIRED COMPONENTS Config GlobalAccel)

add_library(wildos_tiling MODULE main.cpp tiling.cpp tiling.h tilingbus.h arrange.cpp arrange.h loadingwindows.cpp loadingwindows.h)
set_target_properties(wildos_tiling PROPERTIES AUTOMOC ON PREFIX "")
target_link_libraries(wildos_tiling PRIVATE KWin::kwin KF6::ConfigCore KF6::GlobalAccel Qt6::Core Qt6::Gui Qt6::DBus Qt6::Widgets)

install(TARGETS wildos_tiling LIBRARY DESTINATION ${QT6_INSTALL_PLUGINS}/kwin/plugins)
