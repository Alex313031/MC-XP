#!/bin/bash

# Copyright (c) 2026 Alex313031

# Abort on errors, unset variables, and failed pipes so a broken build can
# never silently fall through to zipping/cleanup and exit 0.
set -euo pipefail

YEL='\033[1;33m' # Yellow
CYA='\033[1;96m' # Cyan
RED='\033[1;31m' # Red
GRE='\033[1;32m' # Green
c0='\033[0;00m'  # Reset Text
bold='\033[1;37m' # Bold Text
underline='\033[4m' # Underline Text

# Error handling
yell() { echo -e "$0: $*" >&2; }
die()  { yell "${RED}$* ${c0}"; exit 1; }
try() { "$@" || die "${RED}Failed $*"; }

SCRIPTNAME=$(basename "$0")
SCRIPTVER="1.2.0"

export HERE=$( cd -- "$( dirname -- "${BASH_SOURCE[0]}" )" &> /dev/null && pwd )

# All paths below are relative to the repo root, so run from there regardless
# of where the script was invoked from.
cd "$HERE" || die "Failed to cd into $HERE"

# JOB_COUNT can be set in the environment to use fewer cores (the game's
# sources are heavy: about 1 GB of RAM per compile job).
JOB_COUNT=${JOB_COUNT:-$(getconf _NPROCESSORS_ONLN)}

# Intermediates go in build/<target>/, the finished game in dist/<target>/ and
# the zips in out/. All three are git-ignored. The fetched dependencies are
# shared by every target (build/_deps), so they are only downloaded once.
BUILD_ROOT="${HERE}/build"
DIST_ROOT="${HERE}/dist"
OUT_ROOT="${HERE}/out"
DEPS_DIR="${BUILD_ROOT}/_deps"

WANT_DEBUG=0
WANT_X64=0
WANT_TEST=0
WANT_VULKAN=0
WANT_CONSOLE=0
WANT_NO_ZIP=0
WANT_LAUNCHER=0
WANT_TARGET=""
VFLAG=""

show_help() {
  cat <<EOF
Usage:
  $SCRIPTNAME [options]

A script to build Falcon on Linux for Linux or Windows (XP and later).

Options:
  -h, --help    Show this help
  --version     Show script version
  -c, --clean   Remove build artifacts (build/, dist/ and out/). The fetched
                dependencies in build/_deps are removed too
  --deps        Install build dependencies
  --x64         Make a 64 bit Windows build (XP x64 / Server 2003 and later).
                Without it the Windows build is 32 bit (Windows XP and later)
  -l, --linux   Build Falcon for Linux (x64, native)
  -w, --win     Build Falcon for Windows using MinGW
  -t, --test    Build and run the unit tests (native Linux build only)
  -d, --debug   Make a debug build (big exe with symbols, not stripped)
  --vulkan      Build the Vulkan renderer into a Windows build (off by
                default there; the Linux build always has it)
  --console     Keep a console window next to the game window (Windows)
  --launcher    Build the Falcon Launcher too and put it next to the game
                (FalconLauncher, which also carries a client of its own
                inside it). It does not replace itself with upstream's
                published release. On Linux it needs npm and the GTK 3 and
                WebKitGTK development packages (--deps installs those)
  --no-zip      Do not zip up the finished build
  -v, --verbose Verbose build output

Environment:
  JOB_COUNT     Number of parallel compile jobs (default: all cores)
  CMAKE_ARGS    Extra arguments passed to the CMake configure step, e.g.
                CMAKE_ARGS="-DFALCON_WASM_MODS=OFF"

EOF

  exit 0
}

show_version() {
  printf "\n ${bold} %s Version %s \n\n" "$SCRIPTNAME" "$SCRIPTVER"
  exit 0
}

install_deps() {
  if ! command -v apt-get >/dev/null; then
    die "--deps only supports apt-based systems (Ubuntu/Debian); install the prerequisites manually"
  fi
  # use sudo only when not already root (e.g. plain CI containers lack sudo).
  # An if-block (not `&& sudo=...`) so the root case doesn't trip `set -e`.
  local sudo=""
  if [ "$(id -u)" -ne 0 ]; then sudo="sudo"; fi

  printf "${GRE}Installing dependencies for %s...${c0}\n" "$SCRIPTNAME"
  # build-essential + cmake + ninja drive every build (g++ is also what a
  # Windows cross build compiles its own build tools with); git is needed by
  # CMake to fetch GLFW and wasm3. The rest are the Linux build's libraries
  # (OpenSSL, OpenGL, X11 and Wayland for GLFW), as listed in README.md, and
  # GTK 3 and WebKitGTK for the Linux launcher (--launcher), which also needs
  # npm (not installed here: use your Node installation).
  # The MinGW cross toolchain is NOT installed here: the distro's mingw-w64
  # does not target Windows XP. Use the mingw-build release zips instead.
  $sudo apt-get update || die "apt-get update failed"
  $sudo apt-get install build-essential cmake ninja-build git ccache zip unzip pkg-config \
        libssl-dev libgl1-mesa-dev \
        libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev \
        libxkbcommon-dev libwayland-dev wayland-protocols extra-cmake-modules \
        libgtk-3-dev libwebkit2gtk-4.1-dev \
      || die "Failed to install dependencies"
  printf "${GRE}Done installing dependencies!${c0}\n"
  printf "${YEL}For Windows builds, unzip a MinGW toolchain from\n  https://github.com/Alex313031/mingw-build/releases\nand add its bin/ to PATH.${c0}\n"
}

clean_out() {
  printf "${YEL}Cleaning build artifacts...${c0}\n"
  rm -rf "${BUILD_ROOT}" "${DIST_ROOT}" "${OUT_ROOT}"
  printf "${GRE}Removed build/, dist/ and out/${c0}\n"
}

# Configure and build one target.
#   run_cmake <label> <ninja target> <extra cmake args...>
# <label> names the build and dist directories (win32, win64, linux_x64);
# a debug build gets its own so switching back and forth does not rebuild.
run_cmake() {
  local label="$1" target="$2"
  shift 2
  local build_type="Release"
  if [ "$WANT_DEBUG" == "1" ]; then
    build_type="Debug"
    label+="_debug"
  fi
  BUILD_DIR="${BUILD_ROOT}/${label}"
  DIST_DIR="${DIST_ROOT}/${label}"
  # CMake places the launcher in a folder of its own inside the build
  # directory (the game's dist folder is emptied by every game build); it is
  # copied next to the game below, so one folder and one zip hold both.
  local launcher_dir="${BUILD_DIR}/launcher_dist"
  local launcher="OFF"
  if [ "$WANT_LAUNCHER" == "1" ]; then launcher="ON"; fi

  # The dependencies' sources are shared by every target, and so is the place
  # their libraries are built in (build/_deps/<name>-build). A library built
  # for another target would be linked as it is (it looks up to date), so the
  # built libraries are thrown away when the target changes; the downloaded
  # sources stay.
  local last_target_file="${DEPS_DIR}/.last_target"
  if [ -d "$DEPS_DIR" ] && [ "$(cat "$last_target_file" 2>/dev/null || true)" != "$label" ]; then
    rm -rf "${DEPS_DIR}"/*-build
  fi
  mkdir -p "$DEPS_DIR"
  echo "$label" > "$last_target_file"

  # CMAKE_ARGS is split on spaces on purpose (it is a list of -D arguments).
  # shellcheck disable=SC2086
  try cmake -S "$HERE" -B "$BUILD_DIR" -G Ninja \
      -DCMAKE_BUILD_TYPE="$build_type" \
      -DFETCHCONTENT_BASE_DIR="$DEPS_DIR" \
      -DFALCON_DIST_DIR="$DIST_DIR" \
      -DFALCON_BUILD_LAUNCHER="$launcher" \
      -DFALCON_LAUNCHER_DIST="$launcher_dir" \
      -DFALCON_LAUNCHER_SELF_UPDATE=OFF \
      "$@" ${CMAKE_ARGS:-}
  # shellcheck disable=SC2086
  try cmake --build "$BUILD_DIR" --target "$target" -j "$JOB_COUNT" $VFLAG
  # The launcher carries a client of its own inside it (the one that only
  # starts for an account that owns the game), which is built here too.
  if [ "$WANT_LAUNCHER" == "1" ] && [ "$target" != "check" ]; then
    # shellcheck disable=SC2086
    try cmake --build "$BUILD_DIR" --target falcon_launcher -j "$JOB_COUNT" $VFLAG
    try cp -a "$launcher_dir"/. "$DIST_DIR"/
  fi
}

# Zip up dist/<label>/ as out/<zipname>.zip (the files at the top of the zip:
# the game and, with --launcher, the launcher beside it).
zip_dist() {
  local dir="$DIST_DIR" zipname="$1"
  if [ "$WANT_DEBUG" == "1" ]; then zipname+="_debug"; fi
  if [ "$WANT_NO_ZIP" == "1" ]; then
    printf "${GRE}Done! Build at ${CYA}${dir}${c0}\n"
    return
  fi
  mkdir -p "$OUT_ROOT"
  rm -f "${OUT_ROOT}/${zipname}.zip"
  printf "${GRE}Zipping up ${dir}... ${c0}\n"
  ( cd "$dir" && try zip -r "${OUT_ROOT}/${zipname}.zip" . )
  printf "${GRE}Done! Build at ${CYA}${dir}${GRE}, zip at ${CYA}${OUT_ROOT}/${zipname}.zip ${c0}\n"
}

build_linux() {
  local debug_label=""
  if [ "$WANT_DEBUG" == "1" ]; then debug_label=" (Debug)"; fi
  printf "${GRE}Building Falcon for Linux x64 using GCC${debug_label}...${c0}\n"
  # OpenSSL goes inside the program, like the released Linux build, so the
  # result needs nothing but glibc.
  run_cmake linux_x64 falcon_client \
      -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++ \
      -DFALCON_STATIC_OPENSSL=ON \
      -DFALCON_BUILD_TESTS=OFF
  zip_dist falcon_linux_x64
}

# Build a host-native Falcon with its unit tests and run them. Native only:
# the tests have to run on the build host, so there is no Windows variant.
run_tests() {
  printf "${GRE}Building native Falcon and its unit tests using GCC...${c0}\n"
  run_cmake linux_x64_test check \
      -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++ \
      -DFALCON_BUILD_TESTS=ON
  printf "${GRE}All tests passed!${c0}\n"
}

build_windows() {
  local cross="" label="" arch_label="" processor=""
  # Pick the cross toolchain prefix and artifact name by target arch. The
  # oldest Windows the exe runs on follows from it in CMakeLists.txt
  # (FALCON_WIN32_WINNT): Windows XP for 32 bit, XP x64 for 64 bit.
  # 32 bit is the default: it is the build that runs on Windows XP itself.
  if [ "$WANT_X64" == "1" ]; then
    cross="x86_64-w64-mingw32"
    label="win64"
    arch_label="x64"
    processor="AMD64"
  else
    cross="i686-w64-mingw32"
    label="win32"
    arch_label="x86"
    processor="x86"
  fi
  command -v "$cross-g++" >/dev/null || \
    die "$cross-g++ not found. Unzip a MinGW toolchain from\n       https://github.com/Alex313031/mingw-build/releases and add its bin/ to PATH"

  local vulkan="OFF" console="OFF" debug_label=""
  if [ "$WANT_VULKAN" == "1" ]; then vulkan="ON"; fi
  if [ "$WANT_CONSOLE" == "1" ]; then console="ON"; fi
  if [ "$WANT_DEBUG" == "1" ]; then debug_label=" (Debug)"; fi

  printf "${GRE}Building Falcon for Windows ${arch_label} using MinGW${debug_label}...${c0}\n"
  # Cross-compile for Windows. Setting CMAKE_SYSTEM_NAME is what tells CMake
  # this is a cross build; the two small programs the build itself runs
  # (make_blob, make_ico) are then compiled with the host g++ by
  # CMakeLists.txt, so no Wine is needed. The FIND_ROOT_PATH modes keep CMake
  # from picking up the host's Linux libraries and headers.
  run_cmake "$label" falcon_client \
      -DCMAKE_SYSTEM_NAME=Windows \
      -DCMAKE_SYSTEM_PROCESSOR="$processor" \
      -DCMAKE_C_COMPILER="$cross-gcc" \
      -DCMAKE_CXX_COMPILER="$cross-g++" \
      -DCMAKE_RC_COMPILER="$cross-windres" \
      -DCMAKE_FIND_ROOT_PATH_MODE_PROGRAM=NEVER \
      -DCMAKE_FIND_ROOT_PATH_MODE_LIBRARY=ONLY \
      -DCMAKE_FIND_ROOT_PATH_MODE_INCLUDE=ONLY \
      -DCMAKE_FIND_ROOT_PATH_MODE_PACKAGE=ONLY \
      -DFALCON_HOST_CXX="$(command -v g++)" \
      -DFALCON_VULKAN="$vulkan" \
      -DFALCON_CONSOLE="$console" \
      -DFALCON_BUILD_TESTS=OFF
  zip_dist "falcon_${label}"
}

while :; do
  case ${1:-} in
    -h|--help)
        show_help
        ;;
    --version)
        show_version
        ;;
    --deps)
        install_deps
        exit 0
        ;;
    -v|--verbose)
        VFLAG="--verbose"
        ;;
    -c|--clean)
        clean_out
        exit 0
        ;;
    --x64)
        WANT_X64=1
        ;;
    -t|--test)
        WANT_TEST=1
        ;;
    -d|--debug)
        WANT_DEBUG=1
        ;;
    --vulkan)
        WANT_VULKAN=1
        ;;
    --console)
        WANT_CONSOLE=1
        ;;
    --launcher)
        WANT_LAUNCHER=1
        ;;
    --no-zip)
        WANT_NO_ZIP=1
        ;;
    -l|--linux)
        [ -n "$WANT_TARGET" ] && [ "$WANT_TARGET" != "linux" ] && die "Cannot specify both linux and win"
        WANT_TARGET="linux"
        ;;
    -w|--win)
        [ -n "$WANT_TARGET" ] && [ "$WANT_TARGET" != "windows" ] && die "Cannot specify both linux and win"
        WANT_TARGET="windows"
        ;;
    --)
        shift
        break
        ;;
    -?*)
        die "Unknown option '$1'"
        ;;
    *)
        break
  esac
  shift
done

# --test is its own mode: always a native build, so it takes no target/arch.
if [ "$WANT_TEST" == "1" ]; then
  if [ -n "$WANT_TARGET" ] || [ "$WANT_X64" != "0" ] || [ "$WANT_LAUNCHER" != "0" ]; then
    die "--test builds and tests a native Falcon; drop the target/arch flags"
  fi
  run_tests
  exit 0
fi

case "$WANT_TARGET" in
  linux)
      build_linux
      ;;
  windows)
      build_windows
      ;;
  *)
      yell "${YEL}No build target specified (use -l/--linux or -w/--win).${c0}\n"
      show_help
      ;;
esac

exit 0
