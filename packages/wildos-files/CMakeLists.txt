cmake_minimum_required(VERSION 3.25)
project(wildos-files VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
include(GNUInstallDirs)

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Widgets DBus Qml Quick QuickControls2 Svg Concurrent)
find_package(KF6KIO REQUIRED)
find_package(KF6I18n REQUIRED)
find_package(KF6Solid REQUIRED)
find_package(KF6Config REQUIRED)
find_package(KF6CoreAddons REQUIRED)
find_package(KF6Service REQUIRED)
find_package(KF6WindowSystem REQUIRED)
find_package(KF6Purpose REQUIRED)
find_package(KF6Archive REQUIRED)
find_package(KF6FileMetaData REQUIRED)
find_package(LibArchive REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(SECCOMP REQUIRED IMPORTED_TARGET libseccomp)

qt_standard_project_setup(REQUIRES 6.8)

qt_add_executable(wildos-files src/main.cpp)
target_compile_definitions(wildos-files PRIVATE WILDOS_FILES_VERSION="${PROJECT_VERSION}")

file(GLOB_RECURSE QML_SOURCES RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} qml/*.qml qml/*.js)
set_source_files_properties(qml/Metrics.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

qt_add_qml_module(wildos-files
    URI WildOS.Files
    QML_FILES ${QML_SOURCES}
    SOURCES
        src/app.cpp src/app.h
        src/format.cpp src/format.h
        src/settings.cpp src/settings.h
        src/drives.cpp src/drives.h
        src/driveformat.cpp src/driveformat.h
        src/formatsafety.cpp src/formatsafety.h
        src/foldermodel.cpp src/foldermodel.h
        src/placesmodel.cpp src/placesmodel.h
        src/foldertree.cpp src/foldertree.h
        src/home.cpp src/home.h
        src/gallery.cpp src/gallery.h src/foldermodelgallery.cpp
        src/fileops.cpp src/fileops.h src/desktopexec.h src/weblinks.h
        src/safetransfer.cpp src/safetransfer.h
        src/newitems.cpp
        src/iteminfo.cpp src/iteminfo.h
        src/sharemodel.cpp src/sharemodel.h
        src/fileextras.cpp
        src/rewind.cpp src/rewind.h
        src/linkeddevices.cpp src/linkeddevices.h
        src/clouddrives.cpp src/clouddrives.h
        src/zipjob.cpp src/zipjob.h
        src/extractjob.cpp src/extractjob.h
        src/filemeta.cpp src/filemeta.h
        src/usermeta.cpp src/usermeta.h
        src/permissions.cpp src/permissions.h
        src/folderlook.cpp src/folderlook.h
        src/signatures.cpp src/signatures.h
        src/imageproviders.cpp src/imageproviders.h
        src/previewsource.cpp src/previewsource.h
        src/officepreview.cpp src/officepreview.h
        src/appactions.cpp src/appactions.h
        src/programs.cpp src/programs.h
        src/protection.cpp src/protection.h
        src/protectionops.cpp
        src/safeboxplan.cpp src/safeboxplan.h
        src/tabdrag.cpp src/tabdrag.h
        src/searchquery.cpp src/searchquery.h
        src/searchengine.cpp src/searchengine.h
)

target_include_directories(wildos-files PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)

target_link_libraries(wildos-files PRIVATE
    Qt6::Widgets Qt6::DBus Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::Svg Qt6::Concurrent
    KF6::KIOCore KF6::KIOGui KF6::KIOWidgets KF6::Solid KF6::ConfigCore KF6::I18n
    KF6::CoreAddons KF6::Service KF6::WindowSystem KF6::Purpose
    KF6::Archive KF6::FileMetaData LibArchive::LibArchive
)

# The safe box: a small program of its own, so the box outlives the Files
# window it was opened from.
add_executable(wildos-safebox src/safebox/main.cpp src/safeboxplan.cpp src/programs.cpp)
target_include_directories(wildos-safebox PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(wildos-safebox PRIVATE Qt6::Core Qt6::DBus KF6::KIOCore KF6::Service PkgConfig::SECCOMP)

if(WILDOS_FILES_TESTS)
    find_package(Qt6 REQUIRED COMPONENTS Test)
    enable_testing()
    qt_add_executable(formatsafety-test tests/formatsafety_test.cpp src/formatsafety.cpp)
    target_include_directories(formatsafety-test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(formatsafety-test PRIVATE Qt6::Core Qt6::Test)
    add_test(NAME formatsafety COMMAND formatsafety-test)
    qt_add_executable(safetransfer-test tests/safetransfer_test.cpp src/safetransfer.cpp)
    target_include_directories(safetransfer-test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(safetransfer-test PRIVATE Qt6::Core Qt6::Test KF6::KIOCore KF6::I18n)
    add_test(NAME safetransfer COMMAND safetransfer-test)
    qt_add_executable(searchquery-test tests/searchquery_test.cpp src/searchquery.cpp)
    target_include_directories(searchquery-test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(searchquery-test PRIVATE Qt6::Core Qt6::Test)
    add_test(NAME searchquery COMMAND searchquery-test)
    qt_add_executable(extractjob-test tests/extractjob_test.cpp src/extractjob.cpp)
    target_include_directories(extractjob-test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(extractjob-test PRIVATE Qt6::Core Qt6::Concurrent Qt6::Test KF6::CoreAddons KF6::Archive LibArchive::LibArchive)
    add_test(NAME extractjob COMMAND extractjob-test)
    qt_add_executable(sharer-test tests/sharer_test.cpp src/sharemodel.cpp)
    target_include_directories(sharer-test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(sharer-test PRIVATE Qt6::Widgets Qt6::Test KF6::Purpose KF6::CoreAddons)
    add_test(NAME sharer COMMAND sharer-test)
endif()

install(TARGETS wildos-files wildos-safebox RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(PROGRAMS data/remove-details data/files-drop-dev-tools DESTINATION ${CMAKE_INSTALL_PREFIX}/libexec/wildos)
install(FILES data/wildos-files-dev-tools.service data/wildos-files-dev-tools.timer DESTINATION lib/systemd/system)
# Mapped network drives as real folders: the helper Files runs through
# pkexec, and the service NetworkManager starts to bring them back.
install(PROGRAMS data/network-drive DESTINATION ${CMAKE_INSTALL_PREFIX}/libexec/wildos)
install(FILES data/org.wildos.files.network-drive.policy DESTINATION ${CMAKE_INSTALL_DATADIR}/polkit-1/actions)
install(FILES data/wildos-network-drives.service DESTINATION lib/systemd/system)
install(PROGRAMS data/network-drives-dispatcher DESTINATION lib/NetworkManager/dispatcher.d RENAME 90-wildos-network-drives)
# Cloud drives (OneDrive, Google Drive, Dropbox) as folders in Home: the
# helper Files runs as the person, and their per-person rclone mounts.
install(PROGRAMS data/cloud-drive DESTINATION ${CMAKE_INSTALL_PREFIX}/libexec/wildos)
install(FILES data/wildos-cloud@.service data/wildos-cloud-keep@.service data/wildos-cloud-keep@.timer data/wildos-cloud-online.target
        DESTINATION lib/systemd/user)
# Advanced protection's rows for these two appear when their hooks exist;
# Files itself reads the switches (src/protection.cpp).
install(PROGRAMS data/advanced-protection/scrub_files data/advanced-protection/safebox DESTINATION lib/wildos/advanced-protection.d)
install(FILES data/org.wildos.files.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES data/org.wildos.Files.service data/org.wildos.files.FileManager1.service DESTINATION ${CMAKE_INSTALL_DATADIR}/dbus-1/services)
install(FILES data/fm-shim-wildos-files.conf DESTINATION lib/systemd/user/fm-shim.service.d RENAME 50-wildos-files.conf)

# Translations: i18n/<package>_<lang>.ts, compiled to .qm and loaded by
# WildOS.UI for the language chosen in Settings.
find_package(Qt6 REQUIRED COMPONENTS LinguistTools)
file(GLOB TS_FILES ${CMAKE_CURRENT_SOURCE_DIR}/i18n/*.ts)
set(QM_FILES)
foreach(ts ${TS_FILES})
    get_filename_component(name ${ts} NAME_WE)
    set(qm ${CMAKE_CURRENT_BINARY_DIR}/i18n/${name}.qm)
    add_custom_command(OUTPUT ${qm}
        COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/i18n
        COMMAND Qt6::lrelease -silent ${ts} -qm ${qm}
        DEPENDS ${ts} VERBATIM)
    list(APPEND QM_FILES ${qm})
endforeach()
add_custom_target(translations ALL DEPENDS ${QM_FILES})
install(FILES ${QM_FILES} DESTINATION ${CMAKE_INSTALL_DATADIR}/wildos/translations)
