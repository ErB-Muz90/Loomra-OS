cmake_minimum_required(VERSION 3.25)
project(wildos-helpers VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
include(GNUInstallDirs)

find_package(Qt6 6.8 REQUIRED COMPONENTS Core DBus)
qt_standard_project_setup(REQUIRES 6.8)

# Small background programs that used to be Python scripts. Each is its
# own executable at the path the script had, so the units and the callers
# stay as they were; a resident C++ process costs a few MB where Python
# cost about 12.
foreach(helper IN ITEMS usb-lock advanced-session shutdown-guard camera-mic game-launchers)
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/src/${helper}/CMakeLists.txt)
        add_subdirectory(src/${helper})
    endif()
endforeach()

# Started when an app is installed and once at sign-in, never left running.
install(FILES data/wildos-game-launchers.path data/wildos-game-launchers.service DESTINATION ${CMAKE_INSTALL_PREFIX}/lib/systemd/user)
