#!/usr/bin/env bash
# release_static.sh -- build a relocatable bezelc and package it as a release
# tarball: bezelc-<version>-linux-x86_64.tar.gz plus a .sha256 file.
#
# WHY. The normal build/ tree links the shared libLLVM and bakes the build
# tree's ABSOLUTE path to libbezel_runtime.a into the driver, so its bezelc only
# works on the machine that built it. The release build configures a SEPARATE
# build dir with -DBEZEL_STATIC_RELEASE=ON (see CMakeLists.txt): static LLVM,
# static libgcc (and libstdc++ when libstdc++-static is installed), and a
# runtime archive found relative to the executable (../lib/bezel/). It never
# touches build/.
#
# The self-contained toolchain (#6654). The tarball also ships
# lib/bezel/x86_64-linux-musl/: a static ld.lld, musl, libc++/libc++abi/
# libunwind, compiler-rt builtins and a libbezel_runtime.a built against them
# (scripts/release_musl_stage.sh builds it in a pinned Alpine container, via
# podman). When it is present, bezelc's default link (--link=self-contained,
# Driver::selfContainedLinkArgs) produces FULLY STATIC executables with nothing
# installed: no clang, no -dev packages, nothing on the target either.
#
# The hosted link stays available as --link=system (and is required for
# --sanitize=address). It needs, at run time (Driver::linkCommandLine):
#   * `clang` on PATH -- bezelc emits an object with its built-in LLVM, then
#     shells out to `clang <obj> -o <exe> -lm -lpthread <runtime.a> -lstdc++`;
#   * libstdc++ development files (libstdc++.so for -lstdc++) and the C
#     runtime/crt files clang uses, i.e. a working `clang hello.c` setup;
#   * lib/bezel/libbezel_runtime.a from this tarball, next to bin/.
# The generated programs link clang's DEFAULT linker (-DBEZEL_PROGRAM_LINKER=
# default), so lld is not required.
#
# Version: an exact `v<semver>` tag on HEAD gives <semver>; otherwise
# <project VERSION from CMakeLists.txt>-<short sha>. It is passed to CMake as
# BEZEL_VERSION_OVERRIDE so `bezelc --version` matches the tarball name.
#
# The fully static bezelc (--full, #6715). bin/bezelc itself is then built in
# a second pinned Alpine container (3.23, LLVM 21; scripts/release_musl_bezelc.sh),
# linked fully static against musl: no glibc is linked into it (glibc is
# LGPL-2.1). The host build then only provides lib/bezel/libbezel_runtime.a,
# which --link=system links against the USER's glibc.
#
# Usage: scripts/release_static.sh [--full] [--allow-dirty] [--no-bundle]
#                                  [--dl-dir DIR] [--build-dir DIR] [--out DIR]
#                                  [-j N]
#   --full         ship a fully static musl bezelc built in the pinned
#                  Alpine 3.23 container (needs podman, even with --no-bundle).
#                  Only a --full bezelc runs in the bare-container smoke test
#                  (a glibc-linked one needs this machine's glibc floor)
#   --no-bundle    leave out the self-contained toolchain (no podman needed;
#                  the tarball then needs clang, as before #6654)
#   --dl-dir       cache for the sha256-pinned LLVM source tarballs and licence
#                  texts the container stages download, and for the Alpine 3.23
#                  apks (apk-alpine-3.23/) (default: <repo>/scratch/release-dl)
#   --allow-dirty  package a tree with uncommitted changes (version gets
#                  a "-dirty" suffix)
#   --build-dir    default: <repo>/scratch/build-static (build-static-full with --full)
#   --out          default: <repo>/scratch/release (release-full with --full); the
#                  two variants share a tarball name, so they get separate dirs
#   -j N           build parallelism (default 8; builds go through
#                  scripts/dev_heavy.sh and the machine's build-token pool)
set -euo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
BUILD_DIR=""
OUT_DIR=""
JOBS=8
FULL=OFF
ALLOW_DIRTY=0
BUNDLE=1
DL_DIR=""

while [ $# -gt 0 ]; do
  case "$1" in
    --full) FULL=ON ;;
    --allow-dirty) ALLOW_DIRTY=1 ;;
    --no-bundle) BUNDLE=0 ;;
    --dl-dir) DL_DIR="$2"; shift ;;
    --build-dir) BUILD_DIR="$2"; shift ;;
    --out) OUT_DIR="$2"; shift ;;
    -j) JOBS="$2"; shift ;;
    -h|--help) sed -n '2,/^set -e/{/^set -e/d;p}' "$0"; exit 0 ;;
    *) echo "release_static: unknown argument '$1'" >&2; exit 2 ;;
  esac
  shift
done

die() { echo "release_static: $*" >&2; exit 1; }

SUFFIX=""; [ "$FULL" = ON ] && SUFFIX="-full"
[ -n "$BUILD_DIR" ] || BUILD_DIR="$ROOT/scratch/build-static$SUFFIX"
[ -n "$OUT_DIR" ] || OUT_DIR="$ROOT/scratch/release$SUFFIX"
[ -n "$DL_DIR" ] || DL_DIR="$ROOT/scratch/release-dl"

[ "$(uname -s)-$(uname -m)" = "Linux-x86_64" ] || die "only Linux x86_64 is supported"
# Every tool a check below relies on must be present here: a missing nm, ldd or
# strings would otherwise let its guard pass silently, and a missing objdump
# would make the README claim "fully static".
for tool in clang clang++ cmake tar gzip sha256sum nm objdump strings ldd; do
  command -v "$tool" >/dev/null || die "'$tool' not found on PATH"
done
if [ "$BUNDLE" = 1 ]; then
  for tool in podman curl file; do
    command -v "$tool" >/dev/null || die "'$tool' not found on PATH (needed for the self-contained toolchain; --no-bundle skips it)"
  done
fi
if [ "$FULL" = ON ]; then
  for tool in podman curl file readelf; do
    command -v "$tool" >/dev/null || die "'$tool' not found on PATH (needed for the --full musl bezelc)"
  done
fi

# ---- pinned inputs of the self-contained toolchain (#6654) -----------------
# Images by digest (alpine:3.20 and ubuntu:22.04 as of 2026-10-21); the Alpine
# package versions are pinned in release_musl_stage.sh.
ALPINE_IMAGE=docker.io/library/alpine@sha256:c64c687cbea9300178b30c95835354e34c4e4febc4badfe27102879de0483b5e
# The --full bezelc stage (#6715): alpine:3.23 (3.23.6) as of 2026-10-21, used
# ONLY to build bin/bezelc (3.20 has no LLVM >= 20); the package versions are
# pinned in release_musl_bezelc.sh. Its LLVM is 21.1.2, the gate's 21.1.8.
ALPINE_BEZELC_IMAGE=docker.io/library/alpine@sha256:85fe1e81d6758c208f3e1eed4338a1997e19d4be002d4dd32d3100c9a8c010a0
SMOKE_IMAGE=docker.io/library/ubuntu@sha256:0a9887931b0e38af2e3487ed39e29436b0535c4f3f52e57745baaf79d1898956
LLVM_RELEASE_URL=https://github.com/llvm/llvm-project/releases/download/llvmorg-17.0.6
# name sha256 url
BUNDLE_SOURCES="
lld-17.0.6.src.tar.xz 4ac13125616dc44905b85820aa403d27ec1226329b7f674daeb5f5584c6f0b22 $LLVM_RELEASE_URL/lld-17.0.6.src.tar.xz
cmake-17.0.6.src.tar.xz 807f069c54dc20cb47b21c1f6acafdd9c649f3ae015609040d6182cab01140f4 $LLVM_RELEASE_URL/cmake-17.0.6.src.tar.xz
libunwind-17.0.6.src.tar.xz 9e7535a353aa862730b4ba38df42e06f6856b40c4cc51b57f27b5046dc21d70d $LLVM_RELEASE_URL/libunwind-17.0.6.src.tar.xz
zlib-1.3.2-LICENSE e32ff4e00d9d94930537635291da39e7e612703334bf6fde8c7f1686fe8a45a2 https://raw.githubusercontent.com/madler/zlib/v1.3.2/LICENSE
zstd-1.5.6-LICENSE 7055266497633c9025b777c78eb7235af13922117480ed5c674677adc381c9d8 https://raw.githubusercontent.com/facebook/zstd/v1.5.6/LICENSE
musl-1.2.5-COPYRIGHT f9bc4423732350eb0b3f7ed7e91d530298476f8fec0c6c427a1c04ade22655af https://git.musl-libc.org/cgit/musl/plain/COPYRIGHT?h=v1.2.5
"
# The licence texts of what the --full musl bezelc links (#6715): LLVM 21.1.2,
# zlib 1.4, zstd 1.6.0 and musl 1.2.5, the versions of the pinned Alpine 3.23
# packages. (The zstd 1.6.0 text is byte-identical to 1.5.6's, and the zlib 1.4 text to 1.3.2's.)
FULL_SOURCES="
llvm-21.1.2-LICENSE.TXT 8d85c1057d742e597985c7d4e6320b015a9139385cff4cbae06ffc0ebe89afee https://raw.githubusercontent.com/llvm/llvm-project/llvmorg-21.1.2/llvm/LICENSE.TXT
zlib-1.4-LICENSE e32ff4e00d9d94930537635291da39e7e612703334bf6fde8c7f1686fe8a45a2 https://raw.githubusercontent.com/madler/zlib/v1.4/LICENSE
zstd-1.6.0-LICENSE 7055266497633c9025b777c78eb7235af13922117480ed5c674677adc381c9d8 https://raw.githubusercontent.com/facebook/zstd/v1.6.0/LICENSE
musl-1.2.5-COPYRIGHT f9bc4423732350eb0b3f7ed7e91d530298476f8fec0c6c427a1c04ade22655af https://git.musl-libc.org/cgit/musl/plain/COPYRIGHT?h=v1.2.5
"
# Containers are named <prefix>-<role>-<pid> and removed on exit, however the
# script ends.
CPREFIX=${BEZEL_RELEASE_CONTAINER_PREFIX:-bezel-release}
CONTAINERS=()
cleanup_containers() {
  local c
  for c in "${CONTAINERS[@]}"; do podman rm -f "$c" >/dev/null 2>&1 || true; done
}
trap cleanup_containers EXIT

# ---- version ---------------------------------------------------------------
cd "$ROOT"
DIRTY=""
if [ -n "$(git status --porcelain --untracked-files=no)" ]; then
  [ "$ALLOW_DIRTY" = 1 ] || die "working tree has uncommitted changes (use --allow-dirty)"
  DIRTY="-dirty"
fi
SHORT=$(git rev-parse --short=8 HEAD)
TAG=$(git tag --points-at HEAD --list 'v[0-9]*' | sort -V | tail -1)
if [ -n "$TAG" ]; then
  VERSION="${TAG#v}$DIRTY"
else
  PROJ_VERSION=$(sed -n '/^project(bezel/,/)/s/^ *VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt | head -1)
  [ -n "$PROJ_VERSION" ] || die "could not read project VERSION from CMakeLists.txt"
  VERSION="$PROJ_VERSION-$SHORT$DIRTY"
fi
NAME="bezelc-$VERSION-linux-x86_64"
echo "release_static: version $VERSION -> $NAME.tar.gz"

# ---- pinned downloads -------------------------------------------------------
# fetch_pinned LIST: download each "name sha256 url" row into $DL_DIR once,
# sha256-checked; a cached file whose sha256 differs is downloaded again.
fetch_pinned() {
  local f sha url
  mkdir -p "$DL_DIR"
  while read -r f sha url; do
    [ -n "$f" ] || continue
    if ! { [ -f "$DL_DIR/$f" ] && echo "$sha  $DL_DIR/$f" | sha256sum -c --status; }; then
      echo "release_static: downloading $f"
      curl -sSfL --retry 3 -o "$DL_DIR/$f.part" "$url" || die "download failed: $url"
      echo "$sha  $DL_DIR/$f.part" | sha256sum -c --status \
        || die "sha256 mismatch for $f (expected $sha)"
      mv "$DL_DIR/$f.part" "$DL_DIR/$f"
    fi
  done <<<"$1"
}

# ---- configure + build -----------------------------------------------------
mkdir -p "$BUILD_DIR" "$OUT_DIR"
# Release (no -g): nothing in the tarball needs debug info, and it keeps the
# runtime archive the user links small. The host build is never fully static
# any more: with --full, bin/bezelc comes from the musl stage below and this
# build provides only the runtime archive for --link=system (#6715).
HOST_TARGET=bezelc; [ "$FULL" = ON ] && HOST_TARGET=bezel_runtime
cmake -S "$ROOT" -B "$BUILD_DIR" \
  -DCMAKE_BUILD_TYPE=Release \
  -DBEZEL_STATIC_RELEASE=ON \
  -DBEZEL_STATIC_RELEASE_FULL=OFF \
  -DBEZEL_PROGRAM_LINKER=default \
  -DBEZEL_VERSION_OVERRIDE="$VERSION" >"$BUILD_DIR/release-configure.log" 2>&1 \
  || { tail -30 "$BUILD_DIR/release-configure.log" >&2; die "configure failed (log: $BUILD_DIR/release-configure.log)"; }
grep -E "static release|WARNING" -A2 "$BUILD_DIR/release-configure.log" || true

"$ROOT/scripts/dev_heavy.sh" build cmake --build "$BUILD_DIR" -j"$JOBS" --target "$HOST_TARGET" \
  || die "build failed"

RT="$BUILD_DIR/libbezel_runtime.a"
[ -f "$RT" ] || die "build produced no libbezel_runtime.a"

# --- the embedded-build-path check (FAIL CLOSED) ------------------------------
# The release binary must not embed the path of the tree it was built in: the
# tarball is relocatable, and an embedded build path names a directory that
# does not exist on the user's machine.
#
# The check must FAIL CLOSED, and the old shape did not.  Two ways it failed
# OPEN, and both read as "no match":
#   - a `strings` that FAILED left the captured text EMPTY, and "the needle is
#     not in an empty text" is not "the needle is not in the binary";
#   - the HERE-STRING was written to a temp file by bash, and when that write
#     failed (a full /tmp, a file-size limit) the here-string was EMPTY, grep
#     found nothing, and the check passed SILENTLY.  MEASURED (2026-12-23,
#     bash 5.3, BIN_STRINGS of a real bezelc = 3.9 MB):
#         ( ulimit -f 0; grep -qF /bezel-musl-build <<<"$BIN_STRINGS" )
#         -> "File size limit exceeded", and the `if` was FALSE: no match.
# So the text is captured WITH its own status (a failed `strings` stops the
# release), and the search runs inside bash: no temp file and no pipe between
# the two steps, so nothing can be lost between them.
# BEGIN build-path check -- scripts/gate/tests/test_release_static_build_path.py
#                                runs this block on its own.
check_no_embedded_path() {
  local bin="$1" needle="$2" msg="$3" text rc=0
  text="$(strings "$bin")" || rc=$?
  if [ "$rc" -ne 0 ]; then
    die "strings failed on $bin (exit $rc) — the build-path check cannot be made, so the release stops here"
  fi
  case "$text" in
    *"$needle"*) die "$msg" ;;
  esac
}
# END build-path check

# ---- the fully static musl bezelc (--full, #6715) --------------------------
if [ "$FULL" = ON ]; then
  fetch_pinned "$FULL_SOURCES"
  MB_BUILD="$BUILD_DIR/musl-bezelc-build"   # CMake build dir, kept between runs
  MB_OUT="$BUILD_DIR/musl-bezelc"
  APK_DIR="$DL_DIR/apk-alpine-3.23"           # the apk cache, kept between runs
  rm -rf "$MB_OUT"; mkdir -p "$MB_BUILD" "$MB_OUT" "$APK_DIR"
  C="$CPREFIX-musl-bezelc-$$"; CONTAINERS+=("$C")
  # Bounded exactly as the toolchain stage below: dev_heavy.sh plus
  # --cgroup-parent for the slice, and -j"$JOBS" inside the container (see
  # release_musl_bezelc.sh on the build-token pool). The build dir is mounted
  # at a distinctive path so the embedded-path check below can look for it.
  echo "release_static: building the musl bezelc in $ALPINE_BEZELC_IMAGE"
  "$ROOT/scripts/dev_heavy.sh" build podman run --rm --name "$C" \
    --cgroup-parent=bezel-heavy.slice --security-opt label=disable \
    -v "$ROOT:/src:ro" -v "$MB_BUILD:/bezel-musl-build" -v "$MB_OUT:/out" \
    -v "$APK_DIR:/apkcache" \
    -e SRC=/src -e BUILD=/bezel-musl-build -e OUT=/out -e APKCACHE=/apkcache \
    -e JOBS="$JOBS" -e VERSION="$VERSION" \
    "$ALPINE_BEZELC_IMAGE" sh /src/scripts/release_musl_bezelc.sh >"$BUILD_DIR/musl-bezelc.log" 2>&1 \
    || { tail -30 "$BUILD_DIR/musl-bezelc.log" >&2; die "musl bezelc build failed (log: $BUILD_DIR/musl-bezelc.log)"; }
  grep '^musl_bezelc:\|^Alpine clang\|Bezel: ' "$BUILD_DIR/musl-bezelc.log" || true
  BIN="$MB_OUT/bezelc"
  [ -x "$BIN" ] && [ -s "$MB_OUT/pins.txt" ] || die "the musl stage produced no bezelc / pins.txt"
  # Fully static: no program interpreter, no dynamic section at all.
  #
  # Every check below matches with a HERE-STRING over a CAPTURED output, never
  # with a pipe: `grep -q` exits at the FIRST match and closes the read end,
  # so the producer -- which still has bytes to write -- dies of SIGPIPE, and
  # `set -o pipefail` then hands the PIPELINE's status (141) to the caller,
  # which reads "no match" for a match that is there.  A false miss in a
  # release check is a SILENT GREEN: the binary that was to be caught is
  # released.  The file already says it of nm: "grep -q on a live pipe can
  # SIGPIPE nm into a false pass".
  #
  # A producer that FAILS is treated exactly as it was: the old pipeline
  # failed too, so its `if` was false and the check did not fire.  (That a
  # failing producer passes the check is a hole of its own -- the same one
  # this file calls out for nm -- but it is not this lane's to change here.)
  FILE_OUT="$(file "$BIN" 2>/dev/null)" || FILE_OUT=""
  grep -q 'statically linked' <<<"$FILE_OUT" \
    || { printf '%s\n' "$FILE_OUT" >&2; die "the musl bezelc is not statically linked"; }
  RELF=$(readelf -lW "$BIN") || die "readelf -l failed on $BIN"
  ! grep -q 'INTERP' <<<"$RELF" || die "the musl bezelc has a PT_INTERP"
  ! grep -q 'DYNAMIC' <<<"$RELF" || die "the musl bezelc has a dynamic section"
  check_no_embedded_path "$BIN" /bezel-musl-build \
    "bezelc embeds the container build-dir path /bezel-musl-build"
else
  BIN="$BUILD_DIR/bezelc"
  [ -x "$BIN" ] || die "build produced no bezelc"
  check_no_embedded_path "$BIN" "$BUILD_DIR" \
    "bezelc embeds the build-dir path $BUILD_DIR"
fi

# The release binary must not depend on the shared libLLVM or name the build
# tree's runtime archive.
LDD_OUT="$(ldd "$BIN" 2>/dev/null)" || LDD_OUT=""
if grep -q 'libLLVM' <<<"$LDD_OUT"; then
  die "bezelc links libLLVM dynamically -- BEZEL_STATIC_RELEASE did not take effect"
fi
# Users link the runtime against THEIR glibc: it must not reference the
# glibc 2.38 C23 strto* entry points (see the BEZEL_STATIC_RELEASE block).
# nm's output is captured first: a failing nm must stop the run, not pass the
# check, and grep -q on a live pipe can SIGPIPE nm into a false pass.
NM_UNDEF=$(nm -u "$RT") || die "nm -u failed on $RT, so the __isoc23_ check cannot run"
if grep -q '__isoc23_' <<<"$NM_UNDEF"; then
  die "libbezel_runtime.a references __isoc23_* (glibc 2.38+ only)"
fi

# ---- the self-contained toolchain (#6654) ----------------------------------
BUNDLE_OUT="$BUILD_DIR/musl-bundle"
if [ "$BUNDLE" = 1 ]; then
  fetch_pinned "$BUNDLE_SOURCES"
  rm -rf "$BUNDLE_OUT"; mkdir -p "$BUNDLE_OUT"
  C="$CPREFIX-musl-$$"; CONTAINERS+=("$C")
  # The container's processes are not children of this shell, so dev_heavy.sh's
  # scope cannot hold them: --cgroup-parent puts them in the same capped slice.
  # The repo is mounted read-only; label=disable avoids relabelling it.
  "$ROOT/scripts/dev_heavy.sh" build podman run --rm --name "$C" \
    --cgroup-parent=bezel-heavy.slice --security-opt label=disable \
    -v "$ROOT:/src:ro" -v "$DL_DIR:/dl:ro" -v "$BUNDLE_OUT:/out" \
    -e SRC=/src -e DL=/dl -e OUT=/out -e JOBS="$JOBS" \
    "$ALPINE_IMAGE" sh /src/scripts/release_musl_stage.sh >"$BUILD_DIR/musl-bundle.log" 2>&1 \
    || { tail -30 "$BUILD_DIR/musl-bundle.log" >&2; die "self-contained toolchain build failed (log: $BUILD_DIR/musl-bundle.log)"; }
  grep '^musl_stage:\|^LLD ' "$BUILD_DIR/musl-bundle.log" || true
  for f in bin/ld.lld crt1.o crti.o crtn.o libc.a libc++.a libc++abi.a libunwind.a \
           libclang_rt.builtins-x86_64.a libpthread.a librt.a libdl.a libm.a \
           libbezel_runtime.a LICENSES/README; do
    [ -e "$BUNDLE_OUT/x86_64-linux-musl/$f" ] || die "the toolchain bundle has no $f"
  done
  # Captured, then matched with a here-string: `grep -q` on a live pipe exits
  # at the first match and SIGPIPEs the producer, and `pipefail` then turns
  # that into "no match" -- a silent green for a binary that is not static.
  LLD_FILE_OUT="$(file "$BUNDLE_OUT/x86_64-linux-musl/bin/ld.lld" 2>/dev/null)" || LLD_FILE_OUT=""
  grep -q 'statically linked' <<<"$LLD_FILE_OUT" \
    || die "the bundled ld.lld is not statically linked"
fi

# ---- assemble --------------------------------------------------------------
STAGE="$OUT_DIR/stage"
rm -rf "$STAGE"
mkdir -p "$STAGE/$NAME/bin" "$STAGE/$NAME/lib/bezel"
STRIP=$(command -v llvm-strip || command -v strip || true)
cp "$BIN" "$STAGE/$NAME/bin/bezelc"
cp "$RT" "$STAGE/$NAME/lib/bezel/libbezel_runtime.a"
if [ -n "$STRIP" ]; then
  "$STRIP" --strip-all "$STAGE/$NAME/bin/bezelc"
  "$STRIP" --strip-debug "$STAGE/$NAME/lib/bezel/libbezel_runtime.a"
fi
cp "$ROOT/LICENSE" "$STAGE/$NAME/LICENSE"

# ---- licences of what bin/bezelc statically links (#6713, #6715) -----------
# Measured from the link line and `strings` of the build (see
# release_check_licenses.sh): LLVM and libstdc++/libgcc in every build; the
# --full musl bezelc also links zlib, zstd and musl. No glibc is linked into a
# shipped bezelc any more: the --full one is musl, the other links glibc
# dynamically.
# Hosted build: the texts are the build machine's packages' %license files.
# --full: the texts are the pinned upstream files of the Alpine 3.23 package
# versions (sha256-checked above); the GPL-3 and Runtime Library Exception texts
# are version-independent, so the build machine's copies serve. The package
# versions go into LICENSES/README.
LICDIR="$STAGE/$NAME/LICENSES"
mkdir -p "$LICDIR"
lic_copy() { # SRC DSTNAME
  [ -s "$1" ] || die "licence file $1 not found (is the package installed?)"
  cp "$1" "$LICDIR/$2"
}
rpm_of() { rpm -qf "$1" 2>/dev/null || die "no installed package owns $1, so its licence version cannot be recorded"; }
# pin_of APK: the pinned "name=version" the musl stage installed.
pin_of() { grep -m1 "^$1=" "$MB_OUT/pins.txt" || die "$MB_OUT/pins.txt pins no $1"; }
LIC=/usr/share/licenses
lic_copy "$LIC/gcc/COPYING3" gcc-COPYING3
lic_copy "$LIC/gcc/COPYING.RUNTIME" gcc-COPYING.RUNTIME
if [ "$FULL" = ON ]; then
  lic_copy "$DL_DIR/llvm-21.1.2-LICENSE.TXT" LLVM-LICENSE.TXT
  lic_copy "$DL_DIR/zlib-1.4-LICENSE" zlib-LICENSE
  lic_copy "$DL_DIR/zstd-1.6.0-LICENSE" zstd-LICENSE
  lic_copy "$DL_DIR/musl-1.2.5-COPYRIGHT" musl-COPYRIGHT
  LIC_ROWS="  LLVM-LICENSE.TXT        LLVM 21.1.2 (static): Apache License 2.0 with LLVM
                          Exceptions (Alpine $(pin_of llvm21-static))
  gcc-COPYING3,           libstdc++ and libgcc (static): GPL-3.0 with the GCC Runtime
  gcc-COPYING.RUNTIME     Library Exception (Alpine $(pin_of gcc), $(pin_of libstdc++-dev))
  zlib-LICENSE            zlib 1.4 (static): zlib License (Alpine $(pin_of zlib-static))
  zstd-LICENSE            zstd 1.6.0 (static): BSD-3-Clause; zstd is dual BSD / GPLv2
                          and the BSD terms are used (Alpine $(pin_of zstd-static))
  musl-COPYRIGHT          musl 1.2.5 (static): MIT (Alpine $(pin_of musl-dev))"
  LIC_SOURCE="Alpine 3.23 package"
else
  LIC_LLVM=$(rpm_of "$(llvm-config --libdir 2>/dev/null || echo /usr/lib64)/libLLVMSupport.a")
  LIC_GCC=$(rpm_of "$(clang++ -print-file-name=libstdc++.a)")
  lic_copy "$LIC/llvm-static/LICENSE.TXT" LLVM-LICENSE.TXT
  LIC_ROWS="  LLVM-LICENSE.TXT        LLVM (static): Apache License 2.0 with LLVM Exceptions ($LIC_LLVM)
  gcc-COPYING3,           libstdc++ and libgcc (static): GPL-3.0 with the GCC Runtime
  gcc-COPYING.RUNTIME     Library Exception ($LIC_GCC)"
  LIC_SOURCE="build-machine package"
fi
cat >"$LICDIR/README" <<LICEOF
Third-party components statically linked into bin/bezelc, and their licences.
(The self-contained toolchain in lib/bezel/x86_64-linux-musl/ has its own
LICENSES/ directory.)

  file                    component: licence ($LIC_SOURCE)
$LIC_ROWS

bin/bezelc itself is Apache License 2.0 (see ../LICENSE).
LICEOF
if [ "$BUNDLE" = 1 ]; then
  cp -a "$BUNDLE_OUT/x86_64-linux-musl" "$STAGE/$NAME/lib/bezel/x86_64-linux-musl"
  # The bundled ld.lld statically links the Alpine stage's libstdc++ and libgcc
  # (measured: .comment "GCC: (Alpine 13.2.1_git20240309)", __gxx_personality).
  # The GPL-3 and Runtime Library Exception texts are version-independent, so
  # the build machine's copies (staged above) serve; the bundle README names
  # the Alpine gcc version.
  cp "$LICDIR/gcc-COPYING3" "$LICDIR/gcc-COPYING.RUNTIME" \
    "$STAGE/$NAME/lib/bezel/x86_64-linux-musl/LICENSES/"
fi

"$ROOT/scripts/release_check_licenses.sh" "$STAGE/$NAME" \
  || die "a statically linked component has no licence file in the staged tree"

GLIBC_FLOOR=$(objdump -T "$STAGE/$NAME/bin/bezelc" 2>/dev/null \
  | grep -o 'GLIBC_[0-9][0-9.]*' | sort -uV | tail -1 || true)
GLIBCXX_FLOOR=$(objdump -T "$STAGE/$NAME/bin/bezelc" 2>/dev/null \
  | grep -o 'GLIBCXX_[0-9][0-9.]*' | sort -uV | tail -1 || true)
if [ -n "$GLIBC_FLOOR" ]; then
  LINKAGE="LLVM linked in statically and depends dynamically on glibc (needs ${GLIBC_FLOOR/_/ } or newer)"
  if [ -n "$GLIBCXX_FLOOR" ]; then
    LINKAGE="$LINKAGE and libstdc++.so.6 (needs $GLIBCXX_FLOOR or newer)"
  else
    LINKAGE="LLVM and libstdc++ linked in statically and depends dynamically on glibc (needs ${GLIBC_FLOOR/_/ } or newer)"
  fi
elif [ "$FULL" = ON ]; then
  LINKAGE="no shared-library dependencies (fully static, against musl 1.2.5)"
else
  LINKAGE="no shared-library dependencies (fully static)"
fi
# The GCC installation clang selected (its libstdc++ headers built the runtime).
GCC_MAJOR=$(clang++ -v 2>&1 | sed -n 's|^Selected GCC installation: .*/||p')
NEEDED=$(objdump -p "$STAGE/$NAME/bin/bezelc" 2>/dev/null | awk '/NEEDED/{print "    " $2}' || true)

# The floor a PROGRAM bezelc links needs. It is set by the runtime archive,
# which was compiled against this machine's glibc headers (e.g. glibc >= 2.38
# headers redirect strtol to __isoc23_strtol), not by how bezelc itself is
# linked: link one program with the staged tree and read its symbol versions.
PROBE="$OUT_DIR/probe"
rm -rf "$PROBE"; mkdir -p "$PROBE"
cat >"$PROBE/probe.bzl" <<'BZL'
module Probe;

public class Program
  public static method Main()
    Console.WriteLine("probe");
  end Main;
end Program;
BZL
(cd "$PROBE" && "$STAGE/$NAME/bin/bezelc" --link=system probe.bzl -o probe) \
  || die "the staged compiler could not link a program with --link=system"
PROBE_SYMS=$(objdump -T "$PROBE/probe") \
  || { rm -rf "$PROBE"; die "objdump -T failed on the probe program"; }
rm -rf "$PROBE"
PROG_GLIBC=$(grep -o 'GLIBC_[0-9][0-9.]*' <<<"$PROBE_SYMS" | sort -uV | tail -1 || true)
[ -n "$PROG_GLIBC" ] \
  || die "could not read the glibc floor of the probe program (objdump -T lists no GLIBC_ symbol versions)"
# Empty is a valid answer here (the probe may not reference libstdc++); the
# README below falls back to "libstdc++".
PROG_GLIBCXX=$(grep -o 'GLIBCXX_[0-9][0-9.]*' <<<"$PROBE_SYMS" | sort -uV | tail -1 || true)
if [ "$BUNDLE" = 1 ]; then
  # The default link of the staged tree is the self-contained one, and what it
  # links is fully static: no PT_INTERP, no NEEDED.
  mkdir -p "$PROBE"
  cp "$ROOT/scripts/release_smoke/hello.bzl" "$PROBE/probe.bzl"
  (cd "$PROBE" && "$STAGE/$NAME/bin/bezelc" probe.bzl -o probe) \
    || die "the staged compiler could not link a program with its bundled toolchain"
  # Captured, then matched with a here-string: `grep -q` on a live pipe exits
  # at the first match and SIGPIPEs the producer, and `pipefail` then turns
  # that into "no match" -- a silent green for an executable that is not
  # static, and for a NEEDED entry that is there.
  PROBE_FILE_OUT="$(file "$PROBE/probe" 2>/dev/null)" || PROBE_FILE_OUT=""
  grep -q 'statically linked' <<<"$PROBE_FILE_OUT" \
    || { printf '%s\n' "$PROBE_FILE_OUT" >&2; die "the self-contained link did not produce a static executable"; }
  PROBE_NEEDED_OUT="$(objdump -p "$PROBE/probe" 2>/dev/null)" || PROBE_NEEDED_OUT=""
  ! grep -q NEEDED <<<"$PROBE_NEEDED_OUT" \
    || die "the self-contained executable has NEEDED entries"
  rm -rf "$PROBE"
fi

# The README's requirements depend on whether the tarball ships the
# self-contained toolchain.
HOSTED_REQS="    clang <obj> -o <exe> -lm -lpthread <prefix>/lib/bezel/libbezel_runtime.a -lstdc++

So you need:

- \`clang\` on \`PATH\` (any recent version; built and tested with clang 21);
- the C and C++ development files clang links against: glibc (crt files,
  libm, libpthread) and libstdc++ (\`libstdc++.so\` for \`-lstdc++\`). The
  runtime archive was built against the libstdc++ headers of GCC $GCC_MAJOR
  and this build machine's glibc headers, so the programs it links need
  ${PROG_GLIBC/_/ } and ${PROG_GLIBCXX:-libstdc++} or newer, at link time and at
  run time, whatever the floor of \`bezelc\` itself.
  - Fedora: \`sudo dnf install clang libstdc++-devel\`
  - Debian/Ubuntu: \`sudo apt install clang\`. Its dependencies pull in
    \`libc6-dev\` and \`libstdc++-<N>-dev\`, which supplies the C++ library
    for \`-lstdc++\`. Do not name \`libstdc++-dev\`: on Ubuntu 22.04 and 24.04
    it is a virtual package with no installable candidate, so apt refuses
    the whole command."
if [ "$BUNDLE" = 1 ]; then
  REQS="By default it links with the toolchain bundled in
\`lib/bezel/x86_64-linux-musl/\` (\`--link=self-contained\`): a static
\`ld.lld\`, musl 1.2.5, LLVM 17's libc++/libc++abi/libunwind and compiler-rt
builtins. **Nothing needs to be installed**, neither to compile nor to run:
the executables it produces are fully static (no shared libraries, no
dynamic loader), so they run on any x86_64 Linux. Threads get an 8 MiB stack.

### \`--link=system\`

\`bezelc --link=system\` instead links with \`clang\` from \`PATH\` against the
host's glibc and libstdc++, which is also the only link that supports
\`--sanitize=address\` (AddressSanitizer has no musl runtime):

$HOSTED_REQS"
  LAYOUT_BUNDLE="
    lib/bezel/x86_64-linux-musl/  the self-contained toolchain (see its LICENSES/)"
  LAYOUT_RT="the Bezel runtime for --link=system"
else
  REQS="It links the executable by running \`clang\` from \`PATH\`:

$HOSTED_REQS"
  LAYOUT_BUNDLE=""
  LAYOUT_RT="the Bezel runtime, found relative to bin/"
fi

cat >"$STAGE/$NAME/README.md" <<EOF
# bezelc $VERSION (Linux x86_64)

The Bezel compiler. \`bin/bezelc\` has $LINKAGE.
${NEEDED:+Shared libraries it loads:
$NEEDED
}
## Requirements

\`bezelc\` compiles a \`.bzl\` file to a native object with its built-in LLVM
backend, then links the executable. $REQS

## Layout

    bin/bezelc                    the compiler
    lib/bezel/libbezel_runtime.a  $LAYOUT_RT$LAYOUT_BUNDLE
    LICENSE                       Apache License 2.0

Keep \`bin/\` and \`lib/\` together. Symlinking \`bin/bezelc\` into \`PATH\` is
fine (the runtime is located through the real path of the executable).

## Usage

    bezelc hello.bzl -o hello && ./hello
    bezelc --help

Built from commit $(git rev-parse HEAD).
EOF

mkdir -p "$OUT_DIR"
TARBALL="$OUT_DIR/$NAME.tar.gz"
# Reproducible-ish archive: fixed order, owner and mtime (the commit time).
MTIME=$(git log -1 --format=%ct HEAD)
tar --sort=name --owner=0 --group=0 --numeric-owner --mtime="@$MTIME" \
  -C "$STAGE" -cf - "$NAME" | gzip -9 -n >"$TARBALL"
(cd "$OUT_DIR" && sha256sum "$NAME.tar.gz" >"$NAME.tar.gz.sha256")
rm -rf "$STAGE"

# ---- smoke test: the extracted tarball builds and runs real programs -------
# scripts/release_smoke/: hello, a 20000-deep recursion on a Domain.Spawn
# worker, exceptions, Task.Delay, decimal/DateTime formatting -- each checked
# for its exact stdout and exit code 0 (release_smoke/run.sh).
SMOKE="$OUT_DIR/smoke"
rm -rf "$SMOKE"; mkdir -p "$SMOKE"
tar -C "$SMOKE" -xzf "$TARBALL"
cp -r "$ROOT/scripts/release_smoke" "$SMOKE/release_smoke"
STATIC_FLAG=""; [ "$BUNDLE" = 1 ] && STATIC_FLAG="--static"
echo "release_static: smoke test on this machine"
sh "$SMOKE/release_smoke/run.sh" $STATIC_FLAG "$SMOKE/$NAME/bin/bezelc" "$SMOKE/out-host" \
  || die "smoke test failed on this machine"
if [ "$BUNDLE" = 1 ]; then
  if [ "$FULL" = ON ]; then
    # The point of the bundle: a bare machine with no compiler, no -dev
    # packages and no network compiles and runs them.
    echo "release_static: smoke test in a bare $SMOKE_IMAGE container (no compiler)"
    C="$CPREFIX-smoke-$$"; CONTAINERS+=("$C")
    podman run --rm --name "$C" --network=none --security-opt label=disable \
      -v "$SMOKE:/w" "$SMOKE_IMAGE" \
      sh /w/release_smoke/run.sh --static --no-compiler "/w/$NAME/bin/bezelc" /w/out-container \
      || die "smoke test failed in the bare container"
  else
    echo "release_static: bare-container smoke test skipped: bezelc is linked against this machine's glibc (use --full)"
  fi
fi
rm -rf "$SMOKE"

echo "release_static: wrote $TARBALL ($(du -h "$TARBALL" | cut -f1))"
cat "$OUT_DIR/$NAME.tar.gz.sha256"
