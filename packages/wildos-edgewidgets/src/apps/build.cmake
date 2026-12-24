# What the app widgets' C++ needs beyond the core's libraries (included from
# the top CMakeLists.txt). The sources themselves are in the core's glob of
# src/apps.

# Calendar's events, read from evolution-data-server as Loomra OS Mail reads
# them.
find_package(PkgConfig REQUIRED)
pkg_check_modules(EDGE_ECAL REQUIRED IMPORTED_TARGET libecal-2.0)
pkg_check_modules(EDGE_EDS REQUIRED IMPORTED_TARGET libedataserver-1.2)

target_link_libraries(wildos-edgewidgets PRIVATE
    PkgConfig::EDGE_ECAL
    PkgConfig::EDGE_EDS
    KF6::ConfigCore
)
