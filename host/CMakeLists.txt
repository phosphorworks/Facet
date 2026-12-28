# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# The host tier of the settings app (src/settingshost.h): the window's
# navigation, the ModuleHost, the deep links, the single-instance claim, the
# translations and the setup of the QML engine. It builds on phosphor-libs and
# Qt only, and its firewall (cmake/SettingsHostFirewall.cmake) fails the
# configure when it links or includes anything of the app. The pages are not
# here: the app links them beside the host.

# A project of its own, so that the firewall sees every other directory of the
# build as the app.
project(FacetHost LANGUAGES CXX)

# No include directory of the app reaches the host. The directories above set
# some for every target.
set_property(DIRECTORY PROPERTY INCLUDE_DIRECTORIES "")

add_library(facet_host STATIC
    src/hostcommandline.cpp
    src/hostcommandline.h
    src/hosti18n.h
    src/hostidentity.h
    src/hostlaunchcontroller.cpp
    src/hostlaunchcontroller.h
    src/hostlogging.cpp
    src/hostlogging.h
    src/settingshost.cpp
    src/settingshost.h
)
target_include_directories(facet_host PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(facet_host
    PUBLIC
        PhosphorControl::PhosphorControl  # ApplicationController, ModuleHost
        PhosphorIpc::PhosphorIpcCore  # SingleInstanceSocket, IpcRouter::displaySocketPathForApp
        Qt6::Core
        Qt6::Gui
        Qt6::Qml
    PRIVATE
        PhosphorPaths::PhosphorPaths  # loadTranslations
        Qt6::QuickControls2  # QQuickStyle
)

include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/SettingsHostFirewall.cmake)
include(${PHOSPHOR_LIBS_CMAKE_DIR}/PhosphorLinkFirewall.cmake)
if(PHOSPHOR_LIBS_INSTALLED)
    set(_facet_host_libraries LIBRARY_PACKAGES ${FACET_PHOSPHOR_PACKAGES})
else()
    set(_facet_host_libraries LIBRARY_DIRS ${PHOSPHOR_LIBS_SOURCE_DIR})
endif()
# The host loads the shared QML modules from the app's import directory and
# links none of them, so the firewall allows no QML module.
facet_settings_host_firewall(TARGETS facet_host ${_facet_host_libraries})
