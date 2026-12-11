cmake_minimum_required(VERSION 3.19)

project(gps_viewer_qt VERSION 1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Network Concurrent)

# Données utilisateur (traces, photos) partagées avec la version Python :
# gps_viewer/tracks/ à la racine du dépôt. Modifiable à la configuration :
#   cmake -B build -DGPSV_TRACKS_DIR=/chemin/vers/tracks
set(GPSV_TRACKS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../gps_viewer/tracks"
    CACHE PATH "Répertoire des données utilisateur (traces GPS, photos, parcours JSON)")
get_filename_component(GPSV_TRACKS_DIR_ABS "${GPSV_TRACKS_DIR}" ABSOLUTE)

# Bibliothèque commune (tout sauf main), réutilisée par les tests
add_library(gpsviewer_core STATIC
    src/gpsdata.cpp        src/gpsdata.h
    src/appconfig.cpp      src/appconfig.h
    src/loracommon.cpp     src/loracommon.h
    src/tileloader.cpp     src/tileloader.h
    src/elevation.cpp      src/elevation.h
    src/colormap.h
    src/mapwidget.cpp      src/mapwidget.h
    src/chartwidget.cpp    src/chartwidget.h
    src/statspanel.cpp     src/statspanel.h
    src/dialogs.cpp        src/dialogs.h
    src/exif.cpp           src/exif.h
    src/lorathread.cpp     src/lorathread.h
    src/loramonitor.cpp    src/loramonitor.h
    src/view3d.cpp         src/view3d.h
    src/mainwindow.cpp     src/mainwindow.h
)
target_include_directories(gpsviewer_core PUBLIC src)
target_compile_definitions(gpsviewer_core PUBLIC
    GPSV_TRACKS_DIR="${GPSV_TRACKS_DIR_ABS}"
    GPSV_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(gpsviewer_core PUBLIC
    Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network Qt6::Concurrent)

add_executable(gps_viewer_qt src/main.cpp)
target_link_libraries(gps_viewer_qt PRIVATE gpsviewer_core)

# ── Tests (QtTest) ──────────────────────────────────────────────────
option(GPSV_BUILD_TESTS "Compiler les tests unitaires" ON)
if(GPSV_BUILD_TESTS)
    find_package(Qt6 COMPONENTS Test)
    if(Qt6Test_FOUND)
        enable_testing()
        add_executable(test_gpsdata tests/test_gpsdata.cpp)
        target_link_libraries(test_gpsdata PRIVATE gpsviewer_core Qt6::Test)
        add_test(NAME test_gpsdata COMMAND test_gpsdata)
        add_executable(test_loracommon tests/test_loracommon.cpp)
        target_link_libraries(test_loracommon PRIVATE gpsviewer_core Qt6::Test)
        add_test(NAME test_loracommon COMMAND test_loracommon)
    endif()
endif()
