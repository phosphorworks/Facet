# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# The test suite of Facet: host tier, host firewall, window shell, What is new
# dialog, translation catalogs, and full offscreen page check with placement.so.

find_package(Qt6 ${QT_MIN_VERSION} REQUIRED COMPONENTS Test)

include(PhosphorTestIsolation)

include_directories(
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${PROJECT_SOURCE_DIR}/src"
)

set(FACET_MODULE_STAGING_DIR "${CMAKE_CURRENT_BINARY_DIR}/module-staging")
file(MAKE_DIRECTORY "${FACET_MODULE_STAGING_DIR}")

# Self-contained test control module registering a legacy page alias for
# test_settings_host alias-resolution and cross-module isolation tests.
add_library(test_alias_module MODULE fixtures/testaliasmodule.cpp)
set_target_properties(test_alias_module PROPERTIES
    PREFIX ""
    OUTPUT_NAME aliastest
    AUTOMOC ON
)
target_link_libraries(test_alias_module PRIVATE
    PhosphorControl::PhosphorControl
    Qt6::Core
)
phosphor_add_control_module_metadata(test_alias_module
    METADATA "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/alias-module.json"
)
phosphor_stamp_seam_plugin(test_alias_module)

# Self-contained test control module with one section and no page, for
# test_about_page.
add_library(test_section_module MODULE fixtures/testsectionmodule.cpp)
set_target_properties(test_section_module PROPERTIES
    PREFIX ""
    OUTPUT_NAME sectiontest
    AUTOMOC ON
)
target_link_libraries(test_section_module PRIVATE
    PhosphorControl::PhosphorControl
    Qt6::Core
)
phosphor_add_control_module_metadata(test_section_module
    METADATA "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/section-module.json"
)
phosphor_stamp_seam_plugin(test_section_module)

# ── Host tier tests ──────────────────────────────────────────────────────────
# Links only facet_host, phosphor-control, phosphor-ipc, and Qt (matching the
# host firewall), plus Qt6::DBus to assert that the host claims no D-Bus name.
add_executable(test_settings_host host/test_settings_host.cpp)
target_link_libraries(test_settings_host PRIVATE
    Qt6::Test
    Qt6::Core
    Qt6::DBus
    Qt6::QuickControls2
    facet_host
    PhosphorControl::PhosphorControl
    PhosphorIpc::PhosphorIpcCore
)
add_dependencies(test_settings_host test_alias_module)
target_compile_definitions(test_settings_host PRIVATE
    "P_ALIAS_MODULE_PLUGIN=\"$<TARGET_FILE:test_alias_module>\""
    "P_MODULE_STAGING_DIR=\"${FACET_MODULE_STAGING_DIR}\""
)
add_test(NAME test_settings_host COMMAND test_settings_host)

# ── Host firewall tests (9 cases) ────────────────────────────────────────────
set(_facet_host_firewall_cases
    # case                 expected output
    clean                  ""
    packages_clean         ""
    qml_module_link        "Firewall facet-settings-host: fixture_host reaches FakeQmlShared, which matches none of the allowed patterns"
    packages_other_link    "Firewall facet-settings-host: fixture_host reaches OtherPkg::Lib, which matches none of the allowed patterns"
    app_link               "Firewall facet-settings-host: fixture_host reaches app_core, which matches none of the allowed patterns"
    page_link              "Firewall facet-settings-host: fixture_host reaches app_pages, which matches none of the allowed patterns.*fixture_host -> app_pages"
    library_link           "Firewall facet-settings-host: fixture_host reaches PhosphorFakeEngine, which matches none of the allowed patterns"
    app_include            "Firewall facet-settings-host: fixture_host compiles with the include directory .*/app-include, which is a directory of the app"
    app_include_inherited  "Firewall facet-settings-host: fixture_host compiles with the include directory .*/app-include, which is a directory of the app"
)
while(_facet_host_firewall_cases)
    list(POP_FRONT _facet_host_firewall_cases _facet_case _facet_expected)
    set(_facet_test test_settings_host_firewall_${_facet_case})
    add_test(NAME ${_facet_test}
        COMMAND ${CMAKE_COMMAND} -E env --unset=CMAKE_PREFIX_PATH
            ${CMAKE_COMMAND} --fresh -S "${CMAKE_CURRENT_SOURCE_DIR}/host/firewall-fixture"
                -B "${CMAKE_CURRENT_BINARY_DIR}/host-firewall/${_facet_case}" -G "${CMAKE_GENERATOR}"
                "-DCMAKE_MAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}" "-DCMAKE_CXX_COMPILER=${CMAKE_CXX_COMPILER}"
                "-DPHOSPHOR_LIBS_CMAKE_DIR=${PHOSPHOR_LIBS_CMAKE_DIR}"
                "-DSETTINGS_HOST_CMAKE_DIR=${PROJECT_SOURCE_DIR}/host/cmake"
                "-DFIXTURE_CASE=${_facet_case}")
    if(_facet_expected)
        # CMake wraps error messages at spaces.
        string(REPLACE " " "[ \n]+" _facet_expected "${_facet_expected}")
        set_tests_properties(${_facet_test} PROPERTIES PASS_REGULAR_EXPRESSION "${_facet_expected}")
    else()
        set_tests_properties(${_facet_test} PROPERTIES FAIL_REGULAR_EXPRESSION "Firewall")
    endif()
    set_tests_properties(${_facet_test} PROPERTIES LABELS firewall)
    phosphor_apply_command_test_isolation(${_facet_test})
endwhile()

# ── Shell unit tests ─────────────────────────────────────────────────────────
add_executable(test_settings_shell
    test_settings_shell.cpp
    "${PROJECT_SOURCE_DIR}/src/app/shellsearch.cpp"
    "${PROJECT_SOURCE_DIR}/src/appstate/legacystatecopy.cpp"
    "${PROJECT_SOURCE_DIR}/src/appstate/uimode.cpp"
    "${PROJECT_SOURCE_DIR}/src/appstate/whatsnewhistory.cpp"
    "${PROJECT_SOURCE_DIR}/src/appstate/windowgeometry.cpp"
)
target_link_libraries(test_settings_shell PRIVATE
    Qt6::Test
    Qt6::Core
    Qt6::Gui
    Qt6::Qml
    facet_host
    PhosphorFsLoader::PhosphorFsLoader
    PhosphorPaths::PhosphorPaths
    PhosphorControl::PhosphorControl
)
if(TARGET PhosphorPlacementSettingsModule_module_metadata)
    add_dependencies(test_settings_shell PhosphorPlacementSettingsModule_module_metadata)
endif()
target_compile_definitions(test_settings_shell PRIVATE
    "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\""
    "P_PLACEMENT_MODULE_METADATA_JSON=\"$<TARGET_PROPERTY:PhosphorPlacementSettingsModule,MODULE_METADATA_FILE>\""
)
add_test(NAME test_settings_shell COMMAND test_settings_shell)

# ── What is new dialog QML test (self-contained control module fixture) ──────
add_library(test_whatsnew_module MODULE fixtures/testwhatsnewmodule.cpp)
set_target_properties(test_whatsnew_module PROPERTIES
    PREFIX ""
    OUTPUT_NAME testapp
    AUTOMOC ON
)
target_link_libraries(test_whatsnew_module PRIVATE
    PhosphorControl::PhosphorControl
    Qt6::Core
)
phosphor_add_control_module_metadata(test_whatsnew_module
    METADATA "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/whatsnew-module.json"
)
phosphor_stamp_seam_plugin(test_whatsnew_module)

add_executable(test_whatsnew_dialog
    test_whatsnew_dialog.cpp
    "${PROJECT_SOURCE_DIR}/src/app/shellqmli18n.cpp"
    "${PROJECT_SOURCE_DIR}/src/appstate/whatsnewhistory.cpp"
)
target_link_libraries(test_whatsnew_dialog PRIVATE
    Qt6::Test
    Qt6::Core
    Qt6::Gui
    Qt6::Qml
    Qt6::Quick
    Qt6::QuickControls2
    facet_host
    PhosphorControl::PhosphorControl
    PhosphorFsLoader::PhosphorFsLoader
    PhosphorPaths::PhosphorPaths
    PhosphorRegistry::PhosphorRegistry
)
add_dependencies(test_whatsnew_dialog test_whatsnew_module)
if(TARGET PhosphorDesignQmlSharedplugin)
    add_dependencies(test_whatsnew_dialog PhosphorDesignQmlSharedplugin)
endif()
target_compile_definitions(test_whatsnew_dialog PRIVATE
    "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\""
    "P_TEST_MODULE_PLUGIN=\"$<TARGET_FILE:test_whatsnew_module>\""
    "P_MODULE_STAGING_DIR=\"${FACET_MODULE_STAGING_DIR}\""
    "P_QML_IMPORT_DIR=\"${CMAKE_BINARY_DIR}/qml_install\""
)
add_test(NAME test_whatsnew_dialog COMMAND test_whatsnew_dialog)

# ── Sidebar About titles QML test (Main.qml in Simple & Advanced modes) ──────
add_executable(test_sidebar_titles
    test_sidebar_titles.cpp
    "${PROJECT_SOURCE_DIR}/src/app/shellqmli18n.cpp"
    "${PROJECT_SOURCE_DIR}/src/appstate/whatsnewhistory.cpp"
)
target_include_directories(test_sidebar_titles PRIVATE
    "${PROJECT_SOURCE_DIR}/src/appstate"
)
set(_facet_sidebar_test_qml_dir "${PROJECT_SOURCE_DIR}/qml")
set(_facet_sidebar_test_qml_files
    Main.qml
    components/GlobalSearchField.qml
    dialogs/ConfirmDialogs.qml
    dialogs/CreditsDialog.qml
    dialogs/KeyboardShortcutOverlay.qml
    dialogs/WhatsNewDialog.qml
    pages/AboutPage.qml
)
set(_facet_sidebar_test_qml_paths)
foreach(_facet_qml_rel IN LISTS _facet_sidebar_test_qml_files)
    set(_facet_qml_abs "${_facet_sidebar_test_qml_dir}/${_facet_qml_rel}")
    set_source_files_properties("${_facet_qml_abs}"
        PROPERTIES QT_RESOURCE_ALIAS "qml/${_facet_qml_rel}")
    list(APPEND _facet_sidebar_test_qml_paths "${_facet_qml_abs}")
endforeach()
qt_add_qml_module(test_sidebar_titles
    URI org.phosphor.facet
    VERSION 1.0
    IMPORT_PATH ${_facet_qml_import_paths}
    RESOURCE_PREFIX /qt/qml
    SOURCES
        "${PROJECT_SOURCE_DIR}/src/appstate/windowgeometry.h"
        "${PROJECT_SOURCE_DIR}/src/appstate/windowgeometry.cpp"
    QML_FILES ${_facet_sidebar_test_qml_paths}
    NO_PLUGIN
)
target_link_libraries(test_sidebar_titles PRIVATE
    Qt6::Test
    Qt6::Core
    Qt6::Gui
    Qt6::Qml
    Qt6::Quick
    Qt6::QuickControls2
    facet_host
    PhosphorControl::PhosphorControl
    PhosphorFsLoader::PhosphorFsLoader
    PhosphorPaths::PhosphorPaths
    PhosphorRegistry::PhosphorRegistry
)
add_dependencies(test_sidebar_titles test_whatsnew_module)
foreach(_facet_qml_shared IN ITEMS PhosphorComponentsQmlShared PhosphorDesignQmlShared
                                   PhosphorStyleQmlShared PhosphorSettingsQmlShared
                                   PhosphorControlQmlShared PhosphorAnimationQmlShared)
    if(TARGET ${_facet_qml_shared})
        add_dependencies(test_sidebar_titles ${_facet_qml_shared}plugin)
    endif()
endforeach()
target_compile_definitions(test_sidebar_titles PRIVATE
    "P_TEST_MODULE_PLUGIN=\"$<TARGET_FILE:test_whatsnew_module>\""
    "P_MODULE_STAGING_DIR=\"${FACET_MODULE_STAGING_DIR}\""
    "P_QML_IMPORT_DIR=\"${CMAKE_BINARY_DIR}/qml_install\""
)
add_test(NAME test_sidebar_titles COMMAND test_sidebar_titles)

# ── Page About QML test (Main.qml) ───────────────────────────────────────────
add_executable(test_about_page
    test_about_page.cpp
    "${PROJECT_SOURCE_DIR}/src/app/aboutpage.cpp"
    "${PROJECT_SOURCE_DIR}/src/app/shellqmli18n.cpp"
    "${PROJECT_SOURCE_DIR}/src/appstate/whatsnewhistory.cpp"
)
target_include_directories(test_about_page PRIVATE
    "${PROJECT_SOURCE_DIR}/src/appstate"
)
set(_facet_about_test_qml_dir "${PROJECT_SOURCE_DIR}/qml")
set(_facet_about_test_qml_files
    Main.qml
    components/GlobalSearchField.qml
    dialogs/ConfirmDialogs.qml
    dialogs/CreditsDialog.qml
    dialogs/KeyboardShortcutOverlay.qml
    dialogs/WhatsNewDialog.qml
    pages/AboutPage.qml
)
set(_facet_about_test_qml_paths)
foreach(_facet_qml_rel IN LISTS _facet_about_test_qml_files)
    set(_facet_qml_abs "${_facet_about_test_qml_dir}/${_facet_qml_rel}")
    set_source_files_properties("${_facet_qml_abs}"
        PROPERTIES QT_RESOURCE_ALIAS "qml/${_facet_qml_rel}")
    list(APPEND _facet_about_test_qml_paths "${_facet_qml_abs}")
endforeach()
qt_add_qml_module(test_about_page
    URI org.phosphor.facet
    VERSION 1.0
    IMPORT_PATH ${_facet_qml_import_paths}
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/about-page-qml"
    SOURCES
        "${PROJECT_SOURCE_DIR}/src/appstate/windowgeometry.h"
        "${PROJECT_SOURCE_DIR}/src/appstate/windowgeometry.cpp"
    QML_FILES ${_facet_about_test_qml_paths}
    NO_PLUGIN
)
target_link_libraries(test_about_page PRIVATE
    Qt6::Test
    Qt6::Core
    Qt6::Gui
    Qt6::Qml
    Qt6::Quick
    Qt6::QuickControls2
    facet_host
    PhosphorControl::PhosphorControl
    PhosphorFsLoader::PhosphorFsLoader
    PhosphorPaths::PhosphorPaths
    PhosphorRegistry::PhosphorRegistry
)
add_dependencies(test_about_page test_whatsnew_module test_alias_module test_monocle_module test_section_module)
foreach(_facet_qml_shared IN ITEMS PhosphorComponentsQmlShared PhosphorDesignQmlShared
                                   PhosphorStyleQmlShared PhosphorSettingsQmlShared
                                   PhosphorControlQmlShared PhosphorAnimationQmlShared)
    if(TARGET ${_facet_qml_shared})
        add_dependencies(test_about_page ${_facet_qml_shared}plugin)
    endif()
endforeach()
target_compile_definitions(test_about_page PRIVATE
    "P_MONOCLE_MODULE_PLUGIN=\"$<TARGET_FILE:test_monocle_module>\""
    "P_SECTION_MODULE_PLUGIN=\"$<TARGET_FILE:test_section_module>\""
    "P_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\""
    "P_ALIAS_MODULE_PLUGIN=\"$<TARGET_FILE:test_alias_module>\""
    "P_TEST_MODULE_PLUGIN=\"$<TARGET_FILE:test_whatsnew_module>\""
    "P_MODULE_STAGING_DIR=\"${FACET_MODULE_STAGING_DIR}\""
    "P_QML_IMPORT_DIR=\"${CMAKE_BINARY_DIR}/qml_install\""
)
add_test(NAME test_about_page COMMAND test_about_page)

# ── Translation catalogs test ────────────────────────────────────────────────
if(TARGET facet_translations)
    add_executable(test_settings_catalogs test_settings_catalogs.cpp)
    target_compile_definitions(test_settings_catalogs PRIVATE
        "P_QM_DIR=\"${PROJECT_BINARY_DIR}\""
    )
    target_link_libraries(test_settings_catalogs PRIVATE Qt6::Test Qt6::Core)
    add_dependencies(test_settings_catalogs facet_translations)
    add_test(NAME test_settings_catalogs COMMAND test_settings_catalogs)
endif()

# ── Offscreen page check (facet --check-pages with staged placement modules) ─
# Writes a temporary placement host descriptor into the isolated test XDG data
# dir so the placement modules resolve a host and exercise all of their QML
# pages in both simple and advanced modes alongside Facet's own shell QML files.
set(_facet_page_check_data "${CMAKE_CURRENT_BINARY_DIR}/page-check-data")
file(MAKE_DIRECTORY "${_facet_page_check_data}/phosphor-works/placement-hosts")
file(WRITE "${_facet_page_check_data}/phosphor-works/placement-hosts/facet-page-check.json" [=[
{
    "Id": "facet-page-check",
    "Name": "Facet Page Check",
    "SocketRole": "phosphor-placement",
    "Backend": "json",
    "ConfigPath": "$XDG_CONFIG_HOME/phosphor-works/facet-page-check/config.json",
    "ConfigVersion": 1,
    "Desktops": ["FacetTest"]
}
]=])

# ── Placement module coexistence & isolation tests ───────────────────────────
if(TARGET PhosphorPlacementSnappingModule AND TARGET PhosphorPlacementTilingModule
   AND TARGET PhosphorPlacementScrollingModule)
    add_executable(test_placement_modules test_placement_modules.cpp)
    target_link_libraries(test_placement_modules PRIVATE
        Qt6::Test
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
        facet_host
        PhosphorControl::PhosphorControl
        PhosphorRegistry::PhosphorRegistry
    )
    add_dependencies(test_placement_modules facet_modules)
    foreach(_facet_meta_target IN ITEMS
            PhosphorPlacementSettingsModule_module_metadata
            PhosphorPlacementSnappingModule_module_metadata
            PhosphorPlacementTilingModule_module_metadata
            PhosphorPlacementScrollingModule_module_metadata)
        if(TARGET ${_facet_meta_target})
            add_dependencies(test_placement_modules ${_facet_meta_target})
        endif()
    endforeach()
    target_compile_definitions(test_placement_modules PRIVATE
        "P_PLACEMENT_MODULE_PLUGIN=\"$<TARGET_FILE:PhosphorPlacementSettingsModule>\""
        "P_SNAPPING_MODULE_PLUGIN=\"$<TARGET_FILE:PhosphorPlacementSnappingModule>\""
        "P_TILING_MODULE_PLUGIN=\"$<TARGET_FILE:PhosphorPlacementTilingModule>\""
        "P_SCROLLING_MODULE_PLUGIN=\"$<TARGET_FILE:PhosphorPlacementScrollingModule>\""
        "P_PLACEMENT_METADATA_JSON=\"$<TARGET_PROPERTY:PhosphorPlacementSettingsModule,MODULE_METADATA_FILE>\""
        "P_SNAPPING_METADATA_JSON=\"$<TARGET_PROPERTY:PhosphorPlacementSnappingModule,MODULE_METADATA_FILE>\""
        "P_TILING_METADATA_JSON=\"$<TARGET_PROPERTY:PhosphorPlacementTilingModule,MODULE_METADATA_FILE>\""
        "P_SCROLLING_METADATA_JSON=\"$<TARGET_PROPERTY:PhosphorPlacementScrollingModule,MODULE_METADATA_FILE>\""
        "P_MODULE_STAGING_DIR=\"${FACET_MODULE_STAGING_DIR}\""
    )
    add_test(NAME test_placement_modules COMMAND test_placement_modules)
    phosphor_add_test_data_dirs(test_placement_modules "${_facet_page_check_data}")
endif()

# ── Placement mode plugin integration tests ──────────────────────────────────
# Test-only fourth placement mode control module (not installed). It carries
# the real control seam ABI stamp so PluginCatalog vets it like shipped plugins.
add_library(test_monocle_module MODULE fixtures/testmonoclemodule.cpp)
set_target_properties(test_monocle_module PROPERTIES
    PREFIX ""
    OUTPUT_NAME placement-monocle
    AUTOMOC ON
)
qt_add_resources(test_monocle_module "monocle_qml"
    PREFIX "/phosphor/test/monocle"
    BASE "${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
    FILES
        fixtures/MonoclePage.qml
        fixtures/MonocleExtension.qml
)
target_link_libraries(test_monocle_module PRIVATE
    PhosphorControl::PhosphorControl
    Qt6::Core
)
phosphor_add_control_module_metadata(test_monocle_module
    METADATA "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/monocle-module.json"
)
phosphor_stamp_seam_plugin(test_monocle_module)

add_executable(test_placement_mode_plugins
    test_placement_mode_plugins.cpp
    "${PROJECT_SOURCE_DIR}/src/app/shellqmli18n.cpp"
    "${PROJECT_SOURCE_DIR}/src/appstate/whatsnewhistory.cpp"
)
target_include_directories(test_placement_mode_plugins PRIVATE
    "${PROJECT_SOURCE_DIR}/src/appstate"
)
qt_add_qml_module(test_placement_mode_plugins
    URI org.phosphor.facet
    VERSION 1.0
    IMPORT_PATH ${_facet_qml_import_paths}
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/placement-mode-plugins-qml"
    SOURCES
        "${PROJECT_SOURCE_DIR}/src/appstate/windowgeometry.h"
        "${PROJECT_SOURCE_DIR}/src/appstate/windowgeometry.cpp"
    QML_FILES ${_facet_sidebar_test_qml_paths}
    NO_PLUGIN
)
target_link_libraries(test_placement_mode_plugins PRIVATE
    Qt6::Test
    Qt6::Core
    Qt6::Gui
    Qt6::Qml
    Qt6::Quick
    Qt6::QuickControls2
    Qt6::Widgets
    facet_host
    PhosphorAnimation::PhosphorAnimation
    PhosphorAnimation::PhosphorAnimationQmlShared
    PhosphorControl::PhosphorControl
    PhosphorPaths::PhosphorPaths
    PhosphorRegistry::PhosphorRegistry
)
add_dependencies(test_placement_mode_plugins facet_modules test_monocle_module)
foreach(_facet_qml_shared IN ITEMS PhosphorComponentsQmlShared PhosphorDesignQmlShared
                                   PhosphorStyleQmlShared PhosphorSettingsQmlShared
                                   PhosphorZoneRenderingQmlShared
                                   PhosphorControlQmlShared PhosphorAnimationQmlShared
                                   PhosphorSurfaceQuickQmlShared)
    if(TARGET ${_facet_qml_shared})
        add_dependencies(test_placement_mode_plugins ${_facet_qml_shared}plugin)
    endif()
endforeach()
target_compile_definitions(test_placement_mode_plugins PRIVATE
    "P_PLACEMENT_MODULE_PLUGIN=\"$<TARGET_FILE:PhosphorPlacementSettingsModule>\""
    "P_MONOCLE_MODULE_PLUGIN=\"$<TARGET_FILE:test_monocle_module>\""
    "P_MODULE_STAGING_DIR=\"${FACET_MODULE_STAGING_DIR}\""
    "P_QML_IMPORT_DIR=\"${CMAKE_BINARY_DIR}/qml_install\""
)
if(TARGET PhosphorPlacementSnappingModule)
    add_dependencies(test_placement_mode_plugins PhosphorPlacementSnappingModule)
    target_compile_definitions(test_placement_mode_plugins PRIVATE
        "P_SNAPPING_MODULE_PLUGIN=\"$<TARGET_FILE:PhosphorPlacementSnappingModule>\""
    )
endif()
if(TARGET PhosphorPlacementTilingModule)
    add_dependencies(test_placement_mode_plugins PhosphorPlacementTilingModule)
    target_compile_definitions(test_placement_mode_plugins PRIVATE
        "P_TILING_MODULE_PLUGIN=\"$<TARGET_FILE:PhosphorPlacementTilingModule>\""
    )
endif()
if(TARGET PhosphorPlacementScrollingModule)
    add_dependencies(test_placement_mode_plugins PhosphorPlacementScrollingModule)
    target_compile_definitions(test_placement_mode_plugins PRIVATE
        "P_SCROLLING_MODULE_PLUGIN=\"$<TARGET_FILE:PhosphorPlacementScrollingModule>\""
    )
endif()
add_test(NAME test_placement_mode_plugins COMMAND test_placement_mode_plugins)
phosphor_add_test_data_dirs(test_placement_mode_plugins "${_facet_page_check_data}")

add_test(NAME test_settings_page_check COMMAND facet --check-pages)
set_tests_properties(test_settings_page_check PROPERTIES TIMEOUT 900)
phosphor_apply_test_isolation(facet test_settings_page_check)
phosphor_add_test_data_dirs(test_settings_page_check "${_facet_page_check_data}")
phosphor_append_test_environment(test_settings_page_check
    "QT_QPA_PLATFORM=offscreen"
    "QT_QUICK_CONTROLS_STYLE="
    "QT_FORCE_STDERR_LOGGING=1"
    "QML_DISABLE_DISK_CACHE=1"
    "XDG_CURRENT_DESKTOP=FacetTest"
    "PHOSPHOR_PLACEMENT_SOCKET=/nonexistent/phosphor-placement-page-check.sock"
    "PHOSPHOR_WORKS_PLUGIN_PATH=${FACET_PLUGIN_PATH}"
)

# ─── ABOVE THIS LINE: ADD NEW TESTS ───
phosphor_apply_directory_test_isolation()

if(TEST test_placement_modules)
    phosphor_append_test_environment(test_placement_modules
        "XDG_CURRENT_DESKTOP=FacetTest"
        "PHOSPHOR_PLACEMENT_SOCKET=/nonexistent/phosphor-placement-modules-test.sock"
    )
endif()
phosphor_append_test_environment(test_placement_mode_plugins
    "QSG_RHI_BACKEND=software"
    "QT_QUICK_CONTROLS_STYLE="
    "QML_DISABLE_DISK_CACHE=1"
    "XDG_CURRENT_DESKTOP=FacetTest"
    "PHOSPHOR_PLACEMENT_SOCKET=/nonexistent/phosphor-placement-mode-plugins-test.sock"
)
