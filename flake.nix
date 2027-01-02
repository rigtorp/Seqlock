# SPDX-License-Identifier: MIT
# Copyright Erik Rigtorp <erik@rigtorp.se>

{
  description = "Development and formal verification environments for Seqlock";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-26.11";

  outputs = { self, nixpkgs }:
    let
      systems = [ "x86_64-linux" "aarch64-linux" ];
      forAllSystems = nixpkgs.lib.genAttrs systems;

      mkGenmc = pkgs:
        let llvm = pkgs.llvmPackages_20;
        in pkgs.stdenv.mkDerivation {
          pname = "genmc";
          version = "0.20.0";
          src = pkgs.fetchFromGitHub {
            owner = "MPI-SWS";
            repo = "genmc";
            rev = "v0.20.0";
            hash = "sha256-kVuz+L2NbKSPsrJXGjmkC5fs/MM42S32uYUSkEp1yW0=";
          };
          nativeBuildInputs = [ pkgs.cmake pkgs.ninja ];
          buildInputs = [ llvm.llvm.dev pkgs.libffi pkgs.zlib pkgs.libedit ];
          # LLVM and Clang live in separate Nix store paths. Use the wrapped
          # compiler so it also finds the matching C++ standard-library headers.
          postPatch = ''
            substituteInPlace CMakeLists.txt \
              --replace-fail 'find_program(CLANGPATH clang PATHS ''${LLVM_TOOLS_BINARY_DIR} NO_CACHE NO_DEFAULT_PATH REQUIRED)' \
              'set(CLANGPATH "${llvm.clang}/bin/clang")'
            substituteInPlace CMakeLists.txt \
              --replace-fail 'find_program(LLVM_CONFIG_PATH llvm-config PATHS ''${LLVM_TOOLS_BINARY_DIR} NO_CACHE NO_DEFAULT_PATH REQUIRED)' \
              'set(LLVM_CONFIG_PATH "${llvm.llvm.dev}/bin/llvm-config")'
          '';
          cmakeFlags = [
            "-DBUILD_TESTS=OFF"
            "-DBUILD_DOC=OFF"
            # GenMC prefixes this directory with CMAKE_INSTALL_PREFIX itself.
            "-DCMAKE_INSTALL_INCLUDEDIR=include"
          ];
        };

      mkDartagnan = pkgs:
        let maven = pkgs.maven.override { jdk_headless = pkgs.jdk25; };
        in maven.buildMavenPackage {
          pname = "dartagnan";
          version = "4.5.0";
          src = pkgs.fetchFromGitHub {
            owner = "hernanponcedeleon";
            repo = "Dat3M";
            rev = "4.5.0";
            hash = "sha256-DggQ0l/RCE3BAt1Z07XynQ5jl3Zmqh8td2dQhxDsFrg=";
          };
          mvnHash = "sha256-HpFlm6nikq832hqMC8HPkBlImjjXr2MKTTl+OYXJ24s=";
          mvnParameters = "-DskipTests -Dmaven.gitcommitid.skip=true";
          nativeBuildInputs = [ pkgs.makeWrapper ];
          installPhase = ''
            runHook preInstall
            mkdir -p $out/share/dat3m/dartagnan/target $out/bin
            cp -r cat compilation.yml $out/share/dat3m/
            cp dartagnan/target/dartagnan.jar $out/share/dat3m/dartagnan/target/
            if [ -d dartagnan/target/libs ]; then
              cp -r dartagnan/target/libs $out/share/dat3m/dartagnan/target/
            fi
            makeWrapper ${pkgs.jdk25}/bin/java $out/bin/dartagnan \
              --set DAT3M_HOME "$out/share/dat3m" \
              --prefix LD_LIBRARY_PATH : "$out/share/dat3m/dartagnan/target/libs:${pkgs.lib.makeLibraryPath [ pkgs.z3.lib pkgs.gmp pkgs.stdenv.cc.cc.lib ]}" \
              --add-flags "-jar $out/share/dat3m/dartagnan/target/dartagnan.jar"
            runHook postInstall
          '';
        };
    in {
      packages = forAllSystems (system:
        let pkgs = import nixpkgs { inherit system; };
        in {
          genmc = mkGenmc pkgs;
          dartagnan = mkDartagnan pkgs;
        });

      devShells = forAllSystems (system:
        let pkgs = import nixpkgs { inherit system; };
        in {
          default = pkgs.mkShell {
            packages = [
              pkgs.cmake
              pkgs.ninja
              pkgs.clang-tools
              pkgs.pre-commit
              pkgs.python3
            ];
          };
          genmc = pkgs.mkShell {
            packages = [ self.packages.${system}.genmc pkgs.llvmPackages_20.clang pkgs.python3 ];
          };
          klee = pkgs.mkShell {
            packages = [ pkgs.klee pkgs.llvmPackages_19.clang pkgs.python3 ];
          };
          dartagnan = pkgs.mkShell {
            packages = [ self.packages.${system}.dartagnan pkgs.llvmPackages_20.clang pkgs.python3 ];
            DAT3M_HOME = "${self.packages.${system}.dartagnan}/share/dat3m";
          };
        });

      apps = forAllSystems (system:
        let
          pkgs = import nixpkgs { inherit system; };
          genmcApp = pkgs.writeShellApplication {
            name = "verify-genmc";
            runtimeInputs = [ self.packages.${system}.genmc pkgs.llvmPackages_20.clang pkgs.python3 ];
            text = ''exec python3 verification/genmc/run.py "$@"'';
          };
          kleeApp = pkgs.writeShellApplication {
            name = "verify-klee";
            runtimeInputs = [ pkgs.klee pkgs.llvmPackages_19.clang pkgs.python3 ];
            runtimeEnv = {
              CPLUS_INCLUDE_PATH = "${pkgs.klee}/include";
            };
            text = ''exec python3 verification/klee/run.py "$@"'';
          };
          dartagnanApp = pkgs.writeShellApplication {
            name = "verify-dartagnan";
            runtimeInputs = [ self.packages.${system}.dartagnan pkgs.llvmPackages_20.clang pkgs.python3 ];
            runtimeEnv = {
              DAT3M_HOME = "${self.packages.${system}.dartagnan}/share/dat3m";
            };
            text = ''exec python3 verification/dartagnan/run.py "$@"'';
          };
          verifyAllApp = pkgs.writeShellApplication {
            name = "verify-all";
            text = ''
              ${genmcApp}/bin/verify-genmc
              ${kleeApp}/bin/verify-klee
              ${dartagnanApp}/bin/verify-dartagnan
            '';
          };
        in {
          genmc = { type = "app"; program = "${genmcApp}/bin/verify-genmc"; };
          klee = { type = "app"; program = "${kleeApp}/bin/verify-klee"; };
          dartagnan = { type = "app"; program = "${dartagnanApp}/bin/verify-dartagnan"; };
          verify = { type = "app"; program = "${verifyAllApp}/bin/verify-all"; };
        });
    };
}
