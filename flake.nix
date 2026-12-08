{
  description = "KMiller, a file manager for Linux with Finder-style Miller-columns & Quick Look.";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";

  outputs =
    { self, nixpkgs }:
    let
      systems = [ "x86_64-linux" "aarch64-linux" ];
      forAllSystems = f: nixpkgs.lib.genAttrs systems f;

      libsFor = pkgs: with pkgs; [
        qt6.qtbase
        qt6.qtmultimedia
        kdePackages.kio
        kdePackages.karchive
        kdePackages.kwidgetsaddons
        kdePackages.poppler
      ];

      toolsFor = pkgs: with pkgs; [
        cmake
        ninja
        pkg-config
        kdePackages.extra-cmake-modules
      ];

      mkKmiller =
        { pkgs, enableTests ? false }:
        pkgs.stdenv.mkDerivation (finalAttrs: {
          pname = "kmiller";
          version = "5.25.5";

          src = pkgs.lib.cleanSource self;

          nativeBuildInputs = (toolsFor pkgs) ++ [ pkgs.qt6.wrapQtAppsHook ];
          buildInputs = libsFor pkgs;

          cmakeFlags = [
            "-DKMILLER_VERSION=${finalAttrs.version}"
            "-DKMILLER_ENABLE_TESTS=${if enableTests then "ON" else "OFF"}"
          ];

          doCheck = enableTests;
          checkPhase = ''
            runHook preCheck
            ctest --output-on-failure
            runHook postCheck
          '';

          meta = with pkgs.lib; {
            description = "KMiller, a file manager for Linux with Finder-style Miller-columns & Quick Look.";
            homepage = "https://github.com/DiamondEyesFox/kmiller";
            mainProgram = "kmiller";
            platforms = systems;
            # Upstream has no settled license (PKGBUILD: LicenseRef-TBD).
          };
        });
    in
    {
      packages = forAllSystems (
        system: {
          default = mkKmiller { pkgs = nixpkgs.legacyPackages.${system}; };
        }
      );

      checks = forAllSystems (
        system: {
          default = mkKmiller {
            pkgs = nixpkgs.legacyPackages.${system};
            enableTests = true;
          };
        }
      );

      apps = forAllSystems (
        system: {
          default = {
            type = "app";
            program = "${self.packages.${system}.default}/bin/kmiller";
            meta = self.packages.${system}.default.meta;
          };
        }
      );

      devShells = forAllSystems (
        system:
        let
          pkgs = nixpkgs.legacyPackages.${system};
        in
        {
          default = pkgs.mkShell {
            packages = toolsFor pkgs ++ libsFor pkgs;
          };
        }
      );
    };
}

