<!-- SPDX-FileCopyrightText: 2026 Phosphor Works Team -->
<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Facet

Settings application for the phosphor-works suite.

## Features

- Hosts control module plugins over `phosphor-control` in one window with sidebar navigation and global search.
- Supports deep links (`--module`, `--page`, `--setting`, `--section`) and single-instance activation over a Unix socket.
- Aggregates module release notes, keyboard shortcut references, and staged Apply and Discard controls.
- Builds and ships the shared `placement.so` control module for window placement settings.

## Install

Build and install Facet from source:

```sh
cmake --workflow --preset release
cmake --install build-release
```

## Build

```sh
cmake --workflow --preset dev
```

This command configures into `build/`, builds, and runs the tests. The build needs a C++23 compiler, CMake 3.25, Ninja,
and Extra CMake Modules 6.26. It also needs Qt 6.11 with private Gui, ShaderTools, and WaylandClient headers and
LinguistTools. Other required packages are Wayland with `wayland-protocols` and `wayland-scanner`, Vulkan headers,
PipeWire, and `dbus` for the tests. Kirigami is needed at run time for legacy `placement.so` pages and
`test_settings_page_check`. The first configure downloads the pinned `phosphor-libs`, `phosphor-engine-libs`,
`phosphor-components`, and `branding` archives.

## Contributing

[CONTRIBUTING.md](CONTRIBUTING.md) explains how to propose a change, which licenses apply, and how to sign off your
commits.

## License

GPL-3.0-or-later. The license texts are in `LICENSES/`.
