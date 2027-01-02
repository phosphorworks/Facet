# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Translation catalogs for Facet (facet_<lang>.ts) and the placement control
# module (control-module-placement_<lang>.ts).
#
# Compiles every non-English .ts file into a .qm file via Qt6::lrelease and
# installs them into ${KDE_INSTALL_DATADIR}/${PHOSPHOR_SUITE_DIRECTORY_NAME}/translations
# when building standalone. Also provides the update-ts target to refresh .ts
# files from C++, QML (via tools/qml-i18n-stubs.py), and placement module
# metadata strings.

find_package(Qt6 ${QT_MIN_VERSION} QUIET COMPONENTS LinguistTools)
find_package(Python3 COMPONENTS Interpreter QUIET)

set(_facet_ts_dir "${CMAKE_CURRENT_SOURCE_DIR}/data/translations")

file(GLOB FACET_TRANSLATION_TS_FILES CONFIGURE_DEPENDS
    "${_facet_ts_dir}/facet_*.ts"
    "${_facet_ts_dir}/control-module-placement_*.ts"
)
list(FILTER FACET_TRANSLATION_TS_FILES EXCLUDE REGEX "_en\\.ts$")

if(Qt6LinguistTools_FOUND AND FACET_TRANSLATION_TS_FILES)
    qt_add_lrelease(
        LRELEASE_TARGET facet_translations
        TS_FILES ${FACET_TRANSLATION_TS_FILES}
        QM_FILES_OUTPUT_VARIABLE FACET_QM_FILES
    )
    if(FACET_TOP_LEVEL)
        install(FILES ${FACET_QM_FILES}
            DESTINATION "${KDE_INSTALL_DATADIR}/${PHOSPHOR_SUITE_DIRECTORY_NAME}/translations"
        )
    endif()
endif()

# phosphor-design does not install its catalogs into an app that embeds it. Facet owns the shared folder of the
# catalogs, so Facet installs them for all programs of the suite.
if(FACET_TOP_LEVEL AND TARGET phosphor_design_translations)
    add_dependencies(facet phosphor_design_translations)
    get_property(_facet_design_qm_files GLOBAL PROPERTY PHOSPHOR_DESIGN_QM_FILES)
    install(FILES ${_facet_design_qm_files}
        DESTINATION "${KDE_INSTALL_DATADIR}/${PHOSPHOR_SUITE_DIRECTORY_NAME}/translations"
    )
endif()

if(FACET_TOP_LEVEL)
    if(Qt6LinguistTools_FOUND AND Python3_Interpreter_FOUND)
        set(_facet_stub_dir "${_facet_ts_dir}/.qml-stubs")
        set(_facet_placement_dir "${phosphor-engine-libs_SOURCE_DIR}/libs/phosphor-placement-settings")

        file(GLOB_RECURSE _facet_host_cpp CONFIGURE_DEPENDS
            "${CMAKE_CURRENT_SOURCE_DIR}/host/src/*.cpp"
            "${CMAKE_CURRENT_SOURCE_DIR}/host/src/*.h"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/*.h"
        )
        file(GLOB_RECURSE _facet_host_qml CONFIGURE_DEPENDS
            "${CMAKE_CURRENT_SOURCE_DIR}/qml/*.qml"
        )
        file(GLOB_RECURSE _facet_control_sources CONFIGURE_DEPENDS
            "${PHOSPHOR_LIBS_SOURCE_DIR}/libs/phosphor-control/src/*.cpp"
            "${PHOSPHOR_LIBS_SOURCE_DIR}/libs/phosphor-control/qml/*.qml"
        )
        file(GLOB _facet_shell_ts CONFIGURE_DEPENDS "${_facet_ts_dir}/facet_*.ts")

        file(GLOB_RECURSE _facet_placement_cpp CONFIGURE_DEPENDS
            "${_facet_placement_dir}/src/*.cpp"
            "${_facet_placement_dir}/src/*.h"
            "${_facet_placement_dir}/module/*.cpp"
            "${_facet_placement_dir}/module/*.h"
        )
        file(GLOB_RECURSE _facet_placement_qml CONFIGURE_DEPENDS
            "${_facet_placement_dir}/qml/*.qml"
        )
        get_target_property(_facet_placement_metadata_strings PhosphorPlacementSettingsModule MODULE_STRINGS_FILE)
        file(GLOB _facet_placement_ts CONFIGURE_DEPENDS "${_facet_ts_dir}/control-module-placement_*.ts")

        set(_facet_host_stub_list "${_facet_stub_dir}/facet-host.txt")
        set(_facet_placement_stub_list "${_facet_stub_dir}/facet-placement.txt")

        add_custom_target(update-ts
            COMMAND ${CMAKE_COMMAND} -E rm -rf "${_facet_stub_dir}"
            COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/tools/qml-i18n-stubs.py"
                --source-root "${CMAKE_CURRENT_SOURCE_DIR}"
                --out-dir "${_facet_stub_dir}/host"
                --list "${_facet_host_stub_list}"
                --context plasmazones
                ${_facet_host_qml}
            COMMAND Qt6::lupdate -no-obsolete
                -I "${CMAKE_CURRENT_SOURCE_DIR}/src"
                -I "${CMAKE_CURRENT_SOURCE_DIR}/host/src"
                -I "${PHOSPHOR_LIBS_SOURCE_DIR}/libs/phosphor-control/include"
                ${_facet_host_cpp} ${_facet_control_sources} "@${_facet_host_stub_list}"
                -ts ${_facet_shell_ts}
            COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/tools/qml-i18n-stubs.py"
                --source-root "${phosphor-engine-libs_SOURCE_DIR}"
                --out-dir "${_facet_stub_dir}/placement"
                --list "${_facet_placement_stub_list}"
                --context PhosphorPlacementSettings
                ${_facet_placement_qml}
            COMMAND Qt6::lupdate -no-obsolete
                -I "${PHOSPHOR_LIBS_SOURCE_DIR}/libs/phosphor-control/include"
                -I "${_facet_placement_dir}/src"
                ${_facet_placement_cpp} ${_facet_placement_metadata_strings} "@${_facet_placement_stub_list}"
                -ts ${_facet_placement_ts}
            COMMENT "Updating Facet and placement translation catalogs (lupdate)"
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            VERBATIM
        )
        if(TARGET PhosphorPlacementSettingsModule_module_metadata)
            add_dependencies(update-ts PhosphorPlacementSettingsModule_module_metadata)
        endif()
    elseif(Qt6LinguistTools_FOUND)
        add_custom_target(update-ts
            COMMAND ${CMAKE_COMMAND} -E echo "Python3 not found. It is needed to extract i18n() from QML."
        )
    else()
        add_custom_target(update-ts
            COMMAND ${CMAKE_COMMAND} -E echo "Qt6LinguistTools not found. Install qt6-tools."
        )
    endif()
endif()
