# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Facet: the settings application of the phosphor-works suite. It hosts
# app-neutral navigation, search, single-instance activation, and control
# module plugins loaded over phosphor-control.
#
# Standalone (`cmake --workflow --preset dev`) this tree adds phosphor-libs,
# phosphor-components, and phosphor-engine-libs (for placement.so), and builds
# facet and placement.so. Inside the workspace superbuild (FACET_TOP_LEVEL OFF)
# it reuses the already-added library targets without re-adding subprojects.

# 3.24: phosphor-engine-libs and phosphor-components ask for it. The presets
# (CMakePresets.json) need 3.25.
cmake_minimum_required(VERSION 3.24)

project(Facet VERSION 0.1.0 LANGUAGES C CXX)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(FACET_TOP_LEVEL ON)
else()
    set(FACET_TOP_LEVEL OFF)
endif()

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOMOC_PARALLEL_ENABLED ON)

if(FACET_TOP_LEVEL)
    option(CMAKE_UNITY_BUILD "Enable unity builds for faster compilation" ON)
    set(CMAKE_UNITY_BUILD_BATCH_SIZE 16 CACHE STRING "Number of sources per unity batch")

    find_program(CCACHE_PROGRAM ccache)
    if(CCACHE_PROGRAM)
        set(CMAKE_CXX_COMPILER_LAUNCHER "${CCACHE_PROGRAM}")
        set(CMAKE_C_COMPILER_LAUNCHER "${CCACHE_PROGRAM}")
    endif()
endif()

if(NOT DEFINED QT_MIN_VERSION)
    set(QT_MIN_VERSION "6.11.0")
endif()
if(NOT DEFINED KF_MIN_VERSION)
    set(KF_MIN_VERSION "6.26.0")
endif()

find_package(ECM ${KF_MIN_VERSION} REQUIRED NO_MODULE)
list(APPEND CMAKE_MODULE_PATH ${ECM_MODULE_PATH})

# Before KDECMakeSettings, which includes CTest and locks BUILD_TESTING
# into the cache as ON.
option(BUILD_TESTING "Build the test suite" OFF)

include(KDEInstallDirs)
include(KDECMakeSettings)
include(KDECompilerSettings NO_POLICY_SCOPE)
include(FeatureSummary)

add_compile_definitions(QT_NO_CAST_FROM_ASCII QT_NO_KEYWORDS)

if(FACET_TOP_LEVEL)
    include(KDEClangFormat)
    file(GLOB_RECURSE FACET_CLANG_FORMAT_FILES
        "${CMAKE_CURRENT_SOURCE_DIR}/host/*.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/host/*.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/*.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/*.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/*.h"
    )
    kde_clang_format(${FACET_CLANG_FORMAT_FILES})
endif()

find_package(Qt6 ${QT_MIN_VERSION} REQUIRED COMPONENTS
    Concurrent
    Core
    DBus
    Gui
    Qml
    Quick
    QuickControls2
    ShaderTools
    Svg
    WaylandClient
    Widgets
)
foreach(_facet_private GuiPrivate ShaderToolsPrivate WaylandClientPrivate)
    if(NOT TARGET Qt6::${_facet_private})
        find_package(Qt6${_facet_private} CONFIG REQUIRED)
    endif()
endforeach()

if(QT_KNOWN_POLICY_QTP0001)
    qt_policy(SET QTP0001 NEW)
endif()
if(QT_KNOWN_POLICY_QTP0004)
    qt_policy(SET QTP0004 NEW)
endif()

if(FACET_TOP_LEVEL)
    set(PHOSPHOR_EMBED_APP "facet")
endif()

include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/FacetDependencies.cmake")

# Disable BUILD_TESTING around library subprojects so library tests are never
# built as part of Facet's build.
set(_facet_saved_build_testing "${BUILD_TESTING}")
set(BUILD_TESTING OFF)
facet_add_phosphor_libs()
include("${PHOSPHOR_LIBS_CMAKE_DIR}/PhosphorSuite.cmake")
facet_add_phosphor_components()
facet_add_phosphor_engine_libs()
set(BUILD_TESTING "${_facet_saved_build_testing}")

if(FACET_TOP_LEVEL)
    phosphor_embedded_dirs(LIBDIR FACET_PRIVATE_LIBDIR LICENSEDIR FACET_LICENSEDIR QMLDIR FACET_QMLDIR)
endif()

# Suppress -Wmissing-include-dirs for Qt-managed AUTOMOC scratch dirs created
# by qt_add_qml_module sub-targets.
set_property(DIRECTORY APPEND PROPERTY COMPILE_OPTIONS "-Wno-missing-include-dirs")

# The host tier: navigation, ModuleHost, deep links, single-instance socket,
# and translations, guarded by SettingsHostFirewall.cmake.
add_subdirectory(host)

# ── Facet application ────────────────────────────────────────────────────────
set(FACET_SRCS
    src/main.cpp
    src/app/aboutpage.h
    src/app/aboutpage.cpp
    src/app/interfacefont.h
    src/app/interfacefont.cpp
    src/app/pagecheck.h
    src/app/pagecheck.cpp
    src/app/shellqmli18n.h
    src/app/shellqmli18n.cpp
    src/app/shellsearch.h
    src/app/shellsearch.cpp
    src/appstate/legacystatecopy.h
    src/appstate/legacystatecopy.cpp
    src/appstate/uimode.h
    src/appstate/uimode.cpp
    src/appstate/whatsnewhistory.h
    src/appstate/whatsnewhistory.cpp
)

add_executable(facet ${FACET_SRCS})

target_compile_definitions(facet PRIVATE
    FACET_VERSION="${PROJECT_VERSION}"
)

target_include_directories(facet PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    # qt_add_qml_module's generated type registration includes QML_ELEMENT
    # headers by bare basename (__has_include(<windowgeometry.h>)).
    "${CMAKE_CURRENT_SOURCE_DIR}/src/appstate"
)

# Shared QML import paths for qmltyperegistrar / qmlcachegen.
set(_facet_qml_import_paths "${CMAKE_BINARY_DIR}/qml_install")
if(PHOSPHOR_LIBS_INSTALLED)
    list(APPEND _facet_qml_import_paths "${PhosphorControl_STATIC_QML_IMPORT_PATH}")
endif()

set(_facet_qml_dir "${CMAKE_CURRENT_SOURCE_DIR}/qml")
file(GLOB_RECURSE _facet_qml_files RELATIVE "${_facet_qml_dir}" CONFIGURE_DEPENDS
    "${_facet_qml_dir}/*.qml" "${_facet_qml_dir}/*.js")
foreach(_facet_qml_file IN LISTS _facet_qml_files)
    set_source_files_properties("${_facet_qml_dir}/${_facet_qml_file}"
        PROPERTIES QT_RESOURCE_ALIAS "qml/${_facet_qml_file}")
endforeach()

qt_add_qml_module(facet
    URI org.phosphor.facet
    VERSION 1.0
    IMPORT_PATH ${_facet_qml_import_paths}
    RESOURCE_PREFIX /qt/qml
    SOURCES
        src/appstate/windowgeometry.h
        src/appstate/windowgeometry.cpp
    QML_FILES
        "${_facet_qml_dir}/Main.qml"
        "${_facet_qml_dir}/components/GlobalSearchField.qml"
        "${_facet_qml_dir}/dialogs/ConfirmDialogs.qml"
        "${_facet_qml_dir}/dialogs/CreditsDialog.qml"
        "${_facet_qml_dir}/dialogs/KeyboardShortcutOverlay.qml"
        "${_facet_qml_dir}/dialogs/WhatsNewDialog.qml"
        "${_facet_qml_dir}/pages/AboutPage.qml"
    NO_PLUGIN
)

target_link_libraries(facet
    PRIVATE
        facet_host
        PhosphorShortcuts::PhosphorShortcuts
        PhosphorPaths::PhosphorPaths
        PhosphorAnimation::PhosphorAnimation
        PhosphorAnimation::PhosphorAnimationQmlShared
        PhosphorDesignQmlShared
        PhosphorControl::PhosphorControl
        Qt6::Quick
        Qt6::QuickControls2
        Qt6::Widgets
)

# Link firewall: keep facet 100% app- and engine-neutral.
include("${PHOSPHOR_LIBS_CMAKE_DIR}/PhosphorLinkFirewall.cmake")
phosphor_link_firewall(facet
    TARGETS facet
    FORBID
        "^PhosphorEngine"
        "^PhosphorPlacement"
        "^PhosphorSnapEngine"
        "^PhosphorTileEngine"
        "^PhosphorScrollEngine"
        "^PhosphorTiles"
        "^PhosphorZones"
        "^PhosphorZoneRendering"
        "^PhosphorWorkspaces"
        "^PhosphorContextResolver"
        "^PhosphorRules"
    REASON "Facet links only facet_host, phosphor-libs, PhosphorDesignQmlShared and Qt, with zero app or engine libraries."
)

# Shared QML modules loaded at run time from Facet's private QML import dir so
# the host and every loaded control module share one instance of each module.
set(_facet_shared_qml_modules
    Phosphor.Components
    Phosphor.Design
    Phosphor.Style
    Phosphor.Settings
    org.phosphor.zonerendering
)
if(NOT PHOSPHOR_LIBS_INSTALLED)
    list(APPEND _facet_shared_qml_modules org.phosphor.control org.phosphor.animation org.phosphor.surface)
endif()

foreach(_facet_qml_shared IN ITEMS PhosphorComponentsQmlShared PhosphorDesignQmlShared
                                   PhosphorStyleQmlShared PhosphorSettingsQmlShared
                                   PhosphorZoneRenderingQmlShared
                                   PhosphorControlQmlShared PhosphorAnimationQmlShared
                                   PhosphorSurfaceQuickQmlShared)
    if(TARGET ${_facet_qml_shared})
        add_dependencies(facet ${_facet_qml_shared}plugin)
    endif()
endforeach()

# Stage the placement control modules under <build>/plugins/control/ (or
# <superbuild>/Facet/plugins/control/) for build-tree and --check-pages runs
# (PluginCatalog requires non-symlink, go-w permissions).
set(FACET_PLUGIN_PATH "${CMAKE_CURRENT_BINARY_DIR}/plugins")
set(_facet_placement_modules PhosphorPlacementSettingsModule)
foreach(_facet_mod IN ITEMS
        PhosphorPlacementSnappingModule
        PhosphorPlacementTilingModule
        PhosphorPlacementScrollingModule)
    if(TARGET ${_facet_mod})
        list(APPEND _facet_placement_modules ${_facet_mod})
    endif()
endforeach()
set(_facet_placement_module_files)
set(_facet_placement_staged_files)
foreach(_facet_mod IN LISTS _facet_placement_modules)
    list(APPEND _facet_placement_module_files "$<TARGET_FILE:${_facet_mod}>")
    list(APPEND _facet_placement_staged_files "${FACET_PLUGIN_PATH}/control/$<TARGET_FILE_NAME:${_facet_mod}>")
endforeach()
add_custom_target(facet_modules ALL
    COMMAND ${CMAKE_COMMAND} -E make_directory "${FACET_PLUGIN_PATH}/control"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${_facet_placement_module_files}
        "${FACET_PLUGIN_PATH}/control/"
    COMMAND chmod go-w "${FACET_PLUGIN_PATH}" "${FACET_PLUGIN_PATH}/control"
        ${_facet_placement_staged_files}
    DEPENDS ${_facet_placement_modules}
    COMMENT "Copying placement settings modules to ${FACET_PLUGIN_PATH}/control"
    VERBATIM
)
add_dependencies(facet facet_modules)

# Relative QML import directory for main.cpp + build-tree symlink to qml_install/.
get_target_property(_facet_output_dir facet RUNTIME_OUTPUT_DIRECTORY)
if(NOT _facet_output_dir)
    set(_facet_output_dir "${CMAKE_CURRENT_BINARY_DIR}")
endif()

if(FACET_TOP_LEVEL)
    foreach(_facet_dir_var IN ITEMS KDE_INSTALL_BINDIR FACET_QMLDIR)
        if(IS_ABSOLUTE "${${_facet_dir_var}}")
            set(${_facet_dir_var}_full "${${_facet_dir_var}}")
        else()
            set(${_facet_dir_var}_full "${CMAKE_INSTALL_PREFIX}/${${_facet_dir_var}}")
        endif()
    endforeach()
    file(RELATIVE_PATH _facet_qmldir_relative "${KDE_INSTALL_BINDIR_full}" "${FACET_QMLDIR_full}")
else()
    file(RELATIVE_PATH _facet_qmldir_relative "${_facet_output_dir}" "${CMAKE_BINARY_DIR}/qml_install")
endif()

target_compile_definitions(facet PRIVATE
    FACET_QML_IMPORT_DIR="${_facet_qmldir_relative}"
)

if(FACET_TOP_LEVEL)
    set(_facet_build_qmldir "${_facet_output_dir}/${_facet_qmldir_relative}")
    cmake_path(NORMAL_PATH _facet_build_qmldir)
    cmake_path(IS_PREFIX CMAKE_BINARY_DIR "${_facet_build_qmldir}" NORMALIZE _facet_build_qmldir_inside)
    if(_facet_build_qmldir_inside)
        cmake_path(GET _facet_build_qmldir PARENT_PATH _facet_build_qmldir_parent)
        add_custom_command(TARGET facet POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory "${_facet_build_qmldir_parent}"
            COMMAND ${CMAKE_COMMAND} -E rm -rf "${_facet_build_qmldir}"
            COMMAND ${CMAKE_COMMAND} -E create_symlink "${CMAKE_BINARY_DIR}/qml_install" "${_facet_build_qmldir}"
            VERBATIM
        )
    else()
        message(STATUS "facet: no import directory in the build tree. "
                       "Set QML_IMPORT_PATH to ${CMAKE_BINARY_DIR}/qml_install to run it from there.")
    endif()
endif()

# Translations (facet_*.qm and control-module-placement_*.qm + update-ts).
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/FacetCatalogs.cmake")

# ── Installation ─────────────────────────────────────────────────────────────
if(FACET_TOP_LEVEL)
    if(IS_ABSOLUTE "${FACET_PRIVATE_LIBDIR}")
        set(_facet_private_libdir_full "${FACET_PRIVATE_LIBDIR}")
    else()
        set(_facet_private_libdir_full "${CMAKE_INSTALL_PREFIX}/${FACET_PRIVATE_LIBDIR}")
    endif()
    file(RELATIVE_PATH _facet_rpath "${KDE_INSTALL_FULL_BINDIR}" "${_facet_private_libdir_full}")
    set_target_properties(facet PROPERTIES
        INSTALL_RPATH "$ORIGIN/${_facet_rpath}"
    )

    phosphor_install_embedded(
        FOR facet ${_facet_placement_modules}
        QML_MODULES ${_facet_shared_qml_modules}
    )

    # ABI capability manifests for packaging recipes: one for Facet itself
    # (phosphor-libs + phosphor-components) and one for the placement control
    # modules (phosphor-libs + phosphor-engine-libs).
    phosphor_install_abi_manifest(
        DESTINATION "${KDE_INSTALL_DATADIR}/${PHOSPHOR_SUITE_DIRECTORY_NAME}/facet"
        FOR facet
        FILENAME facet-abi.txt
    )
    phosphor_install_abi_manifest(
        DESTINATION "${KDE_INSTALL_DATADIR}/${PHOSPHOR_SUITE_DIRECTORY_NAME}/facet"
        FOR ${_facet_placement_modules}
        FILENAME placement-abi.txt
    )

    set(_facet_license_texts GPL-3.0-or-later LGPL-2.1-or-later CC0-1.0)
    list(TRANSFORM _facet_license_texts PREPEND "${PROJECT_SOURCE_DIR}/LICENSES/")
    list(TRANSFORM _facet_license_texts APPEND ".txt")
    install(FILES ${_facet_license_texts} DESTINATION "${FACET_LICENSEDIR}")

    facet_fetch_dependency(branding)
    include("${branding_SOURCE_DIR}/cmake/PhosphorBranding.cmake")
    phosphor_install_brand_icons(org.phosphor_works.Facet facet)
    if(NOT EXISTS "${branding_SOURCE_DIR}/LICENSE")
        message(FATAL_ERROR
            "branding at ${branding_SOURCE_DIR} is missing LICENSE required for CC-BY-SA-4.0.txt.")
    endif()
    install(FILES "${branding_SOURCE_DIR}/LICENSE"
        DESTINATION "${FACET_LICENSEDIR}"
        RENAME CC-BY-SA-4.0.txt
    )
endif()

install(TARGETS facet RUNTIME DESTINATION "${KDE_INSTALL_BINDIR}")
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/data/org.phosphor_works.Facet.desktop"
        DESTINATION "${KDE_INSTALL_APPDIR}")
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/data/org.phosphor_works.Facet.metainfo.xml"
        DESTINATION "${KDE_INSTALL_METAINFODIR}")

# ── Tests ────────────────────────────────────────────────────────────────────
if(FACET_TOP_LEVEL AND BUILD_TESTING)
    enable_testing()
    add_subdirectory(tests)
    include(PhosphorTestIsolation)
    phosphor_check_test_isolation()
endif()

if(FACET_TOP_LEVEL)
    feature_summary(WHAT REQUIRED_PACKAGES_FOUND REQUIRED_PACKAGES_NOT_FOUND
                         OPTIONAL_PACKAGES_FOUND OPTIONAL_PACKAGES_NOT_FOUND
                    FATAL_ON_MISSING_REQUIRED_PACKAGES)
endif()
