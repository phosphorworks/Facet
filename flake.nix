# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later

{
  description = "Facet, the settings application of the phosphor-works suite";

  # Shared nixpkgs input with PlasmaZones, Lambent, Afterglow, Mullion, and
  # Phosphor so all suite apps build against one Qt release.
  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
  };

  outputs =
    { self, nixpkgs }:
    let
      inherit (nixpkgs) lib;
      supportedSystems = [
        "x86_64-linux"
        "aarch64-linux"
      ];
      forAllSystems = f: lib.genAttrs supportedSystems (system: f nixpkgs.legacyPackages.${system});

      # project(Facet VERSION x.y.z) in CMakeLists.txt is the single source
      # of the version.
      version =
        let
          m = builtins.match ".*project\\(Facet VERSION ([0-9.]+).*" (builtins.readFile ./CMakeLists.txt);
        in
        if m == null then throw "no project(Facet VERSION ...) in CMakeLists.txt" else builtins.head m;

      package =
        pkgs:
        pkgs.callPackage ./nix/package.nix {
          inherit version;
          src = self;
        };
    in
    {
      packages = forAllSystems (pkgs: {
        facet = package pkgs;
        default = package pkgs;
      });

      # `nix flake check` builds Facet and runs its test suite in the sandbox.
      # `nix build` reuses the same derivation so CI builds it once.
      checks = forAllSystems (pkgs: {
        tests = package pkgs;
      });

      devShells = forAllSystems (pkgs: {
        default = pkgs.mkShell {
          inputsFrom = [
            (package pkgs)
            (package pkgs).passthru.phosphorLibs
          ];
          packages = [
            pkgs.ccache
            pkgs.clang-tools
          ];
        };
      });

      formatter = forAllSystems (pkgs: pkgs.nixfmt);
    };
}
