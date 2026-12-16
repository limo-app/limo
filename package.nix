{
  lib,
  stdenv,
  cmake,
  pkg-config,
  qt6,
  jsoncpp,
  libarchive,
  libcpr,
  lz4,
  openssl,
  pugixml,
  zlib,
  zstd,
  unrar,
  catch2_3,
  withUnrar ? false,
  doCheck ? false,
}:

stdenv.mkDerivation {
  pname = "limo";
  version = "1.2.2";
  src = lib.cleanSource ./.;
  strictDeps = true;

  nativeBuildInputs = [
    cmake
    pkg-config
    qt6.wrapQtAppsHook
  ];

  buildInputs = [
    qt6.qtbase
    qt6.qtsvg
    qt6.qtwayland
    jsoncpp
    libarchive
    libcpr
    lz4
    openssl
    pugixml
    zlib
    zstd
  ] ++ lib.optional withUnrar unrar;

  checkInputs = [ catch2_3 ];
  inherit doCheck;
  cmakeFlags = [
    (lib.cmakeBool "BUILD_TESTING" doCheck)
    (lib.cmakeBool "LIMO_WITH_UNRAR" withUnrar)
    (lib.cmakeBool "USE_SYSTEM_LIBUNRAR" withUnrar)
  ];

  checkPhase = ''
    runHook preCheck
    ctest --output-on-failure --no-tests=error
    runHook postCheck
  '';

  meta.mainProgram = "limo";
}
