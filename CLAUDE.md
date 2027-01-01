<!-- SPDX-FileCopyrightText: 2026 Phosphor Works Team -->
<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

<!-- BEGIN shared: tools/sync writes this block from workspace/sync/claude-header.md. Change it there. -->
# Facet

This file has two parts. The rules that every phosphor-works repository follows come first, from the conventions of
the workspace repository, imported below. The sections after them belong to this repository only: what it is, its
layout, how to build and test it, and its own rules, code, skills and agents, and links to the other repositories.
A section here does not repeat a convention. When a section and the conventions disagree, change one of them so
that they agree.

The Claude Code tooling comes from the plugins that `.claude/settings.json` enables and `workspace/tools/setup`
installs. The `phosphor-works` plugin has the command guard, the shared skills (`phosphor-works:build`, `debug`,
`code-audit`, `record-lesson`, `new-repo`), the shared reviewers, and the lesson index, which adds the lessons that
fit each prompt.

@../workspace/claude/conventions.md
<!-- END shared -->

## Overview

Facet is the settings application of the phosphor-works suite (`org.phosphor_works.Facet`, binary `facet`). Each app
plugs its settings into Facet as a `phosphor-control` module plugin. Facet owns the window shell, sidebar navigation,
global search, and staged Apply and Discard controls. It also owns single-instance Unix socket activation and deep
links (`--module`, `--page`, `--setting`, `--section`).

The Facet build also compiles and installs the shared `placement.so` control module from `phosphor-engine-libs`
(shipped as a separate package, `phosphor-placement-settings`, by packaging recipes). The `facet` executable itself
links zero engine or app libraries, enforced by `phosphor_link_firewall`.

## Layout

| Path | What |
| --- | --- |
| `CMakeLists.txt` | Root build for `facet`, `facet_host`, `placement.so`, shared QML modules, ABI manifests, icons, and tests |
| `cmake/FacetDependencies.cmake` | Pinned archives (`phosphor-libs`, `phosphor-engine-libs`, `phosphor-components`, `branding`) and offline fetch script |
| `cmake/FacetCatalogs.cmake` | Qt Linguist catalog compilation (`facet_*.qm`, `control-module-placement_*.qm`) and `update-ts` target |
| `host/` | App-neutral host tier (`facet_host`): CLI parsing, `SettingsHost`, `HostLaunchController`, and `SettingsHostFirewall.cmake` |
| `src/` | Application entry point (`main.cpp`), shell helpers (`src/app/`), and persisted window/mode/migration/release-notes state (`src/appstate/`) |
| `qml/` | Window shell (`Main.qml`), global search (`components/GlobalSearchField.qml`), shell dialogs (`dialogs/`), and the page About (`pages/`) |
| `data/` | Desktop entry (`org.phosphor_works.Facet.desktop`), AppStream metainfo, and `.ts` translation catalogs |
| `tests/` | Unit and integration tests for the host tier, host firewall (9 cases), shell state, dialogs, sidebar, placement mode plugins, catalogs, and `--check-pages` |
| `tools/` | `qml-i18n-stubs.py` for extracting QML `i18n()` calls with `lupdate` |
| `flake.nix`, `nix/` | Nix flake and derivations (`nix/package.nix`, `nix/phosphor-libs.nix`) |

## Build and test

- Standalone build and full test suite: `../workspace/tools/run-slot cmake --workflow --preset dev`
- Build with non-unity and no PCH gate:
  `cmake --preset dev -B build-nounity -DCMAKE_UNITY_BUILD=OFF && ../workspace/tools/run-slot cmake --build build-nounity -j12`
- Build `facet_modules` to stage `placement.so` into `build/plugins/control/placement.so`. Then run
  `PHOSPHOR_WORKS_PLUGIN_PATH=$PWD/build/plugins build/bin/facet` or `test_settings_page_check`.
- Update translation `.ts` files: `cmake --build build --target update-ts`

## Rules

- Keep `facet_host` (`host/`) free of app and engine dependencies. `SettingsHostFirewall.cmake` enforces this at
  configure time.
- Keep `facet` free of app and engine libraries. `phosphor_link_firewall(facet ...)` enforces this at configure time.
- Facet is an app. Its code and tests use `GPL-3.0-or-later`. Its AppStream metainfo and config files use `CC0-1.0`.
- Install both ABI capability manifests (`facet-abi.txt` and `placement-abi.txt`) under
  `${KDE_INSTALL_DATADIR}/phosphor-works/facet/` so packaging recipes read exact digests.
