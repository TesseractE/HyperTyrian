#!/usr/bin/env bash
set -euo pipefail

PREFIX="${SCORE_TOOLCHAIN_PREFIX:-/home/antigravity/opt/score-elf}"
PATCH_DIR="${SCORE_PATCH_DIR:-/home/antigravity/hypertyrian/tools/score-toolchain-src/tools}"
WITH_CXX=0
FORCE=0

for arg in "$@"; do
  case "$arg" in
    --with-cxx) WITH_CXX=1 ;;
    --force) FORCE=1 ;;
    -h|--help)
      echo "Usage: $0 [--with-cxx] [--force]"
      echo "Builds the S+Core 7 (score-elf, little-endian) GCC 14.3.0 + binutils 2.35.2 + newlib toolchain into $PREFIX."
      exit 0
      ;;
    *)
      echo "Unknown option: $arg" >&2
      exit 1
      ;;
  esac
done

if [ "$FORCE" -eq 0 ] && [ -x "$PREFIX/bin/score-elf-gcc" ] && [ -f "$PREFIX/score-elf/lib/libc.a" ]; then
  if [ "$WITH_CXX" -eq 0 ] || [ -x "$PREFIX/bin/score-elf-g++" ]; then
    echo "score-elf toolchain already installed at $PREFIX"
    "$PREFIX/bin/score-elf-gcc" --version | head -n 1
    exit 0
  fi
fi

TARGET="score-elf"
THREADS="$(nproc)"
BINUTILS_VERSION="2.35.2"
GCC_VERSION="14.3.0"
NEWLIB_VERSION="4.6.0.20260123"
WORK_DIR="/tmp/score-toolchain-build"

mkdir -p "$WORK_DIR" "$PREFIX"
export PATH="$PREFIX/bin:$PATH"

cd "$WORK_DIR"

echo "==> Downloading sources..."
[ -f "binutils-$BINUTILS_VERSION.tar.bz2" ] || \
  curl -fLsS "https://ftp.gnu.org/gnu/binutils/binutils-$BINUTILS_VERSION.tar.bz2" -o "binutils-$BINUTILS_VERSION.tar.bz2"
[ -f "gcc-$GCC_VERSION.tar.xz" ] || \
  curl -fLsS "https://ftp.gnu.org/gnu/gcc/gcc-$GCC_VERSION/gcc-$GCC_VERSION.tar.xz" -o "gcc-$GCC_VERSION.tar.xz"
[ -f "newlib-$NEWLIB_VERSION.tar.gz" ] || \
  curl -fLsS "https://sourceware.org/pub/newlib/newlib-$NEWLIB_VERSION.tar.gz" -o "newlib-$NEWLIB_VERSION.tar.gz"

echo "==> Unpacking and patching..."
if [ ! -d "binutils-$BINUTILS_VERSION" ]; then
  tar xf "binutils-$BINUTILS_VERSION.tar.bz2"
  (cd "binutils-$BINUTILS_VERSION" && patch -l -p0 < "$PATCH_DIR/binutils-patch.diff")
fi

if [ ! -d "gcc-$GCC_VERSION" ]; then
  tar xf "gcc-$GCC_VERSION.tar.xz"
  (cd "gcc-$GCC_VERSION" && patch -l -p0 < "$PATCH_DIR/gcc-patch.diff")
fi

if [ ! -d "newlib-$NEWLIB_VERSION" ]; then
  tar xf "newlib-$NEWLIB_VERSION.tar.gz"
  (cd "newlib-$NEWLIB_VERSION" && patch -l -p0 < "$PATCH_DIR/newlib-patch.diff")
fi

echo "==> Building binutils $BINUTILS_VERSION..."
if [ "$FORCE" -eq 1 ] || [ ! -x "$PREFIX/bin/${TARGET}-ld" ]; then
  [ "$FORCE" -eq 1 ] && rm -rf "$WORK_DIR/build-binutils"
  mkdir -p "$WORK_DIR/build-binutils"
  cd "$WORK_DIR/build-binutils"
  if [ ! -f Makefile ]; then
    CFLAGS="-O1" CXXFLAGS="-O1" "$WORK_DIR/binutils-$BINUTILS_VERSION/configure" \
      --target="$TARGET" \
      --prefix="$PREFIX" \
      --disable-nls \
      --disable-multilib \
      --disable-werror \
      --disable-gdb \
      --disable-sim
  fi
  make -j"$THREADS" all
  make install
fi

echo "==> Building GCC $GCC_VERSION (stage 1, C)..."
if [ "$FORCE" -eq 1 ] || [ ! -x "$PREFIX/bin/${TARGET}-gcc" ]; then
  [ "$FORCE" -eq 1 ] && rm -rf "$WORK_DIR/build-gcc-stage1"
  mkdir -p "$WORK_DIR/build-gcc-stage1"
  cd "$WORK_DIR/build-gcc-stage1"
  if [ ! -f Makefile ]; then
    CFLAGS="-O1" CXXFLAGS="-O1" "$WORK_DIR/gcc-$GCC_VERSION/configure" \
      --target="$TARGET" \
      --prefix="$PREFIX" \
      --without-headers \
      --with-newlib \
      --enable-obsolete \
      --disable-libgomp \
      --disable-libmudflap \
      --disable-libssp \
      --disable-libatomic \
      --disable-libitm \
      --disable-libsanitizer \
      --disable-libquadmath \
      --disable-threads \
      --disable-multilib \
      --disable-target-zlib \
      --with-system-zlib \
      --disable-shared \
      --disable-nls \
      --disable-lto \
      --disable-libstdcxx \
      --enable-languages=c \
      --with-gnu-as \
      --with-gnu-ld
  fi
  make -j"$THREADS" all-gcc all-target-libgcc
  make install-gcc install-target-libgcc
fi

echo "==> Building newlib $NEWLIB_VERSION..."
if [ "$FORCE" -eq 1 ] || [ ! -f "$PREFIX/${TARGET}/lib/libc.a" ]; then
  [ "$FORCE" -eq 1 ] && rm -rf "$WORK_DIR/build-newlib"
  mkdir -p "$WORK_DIR/build-newlib"
  cd "$WORK_DIR/build-newlib"
  if [ ! -f Makefile ]; then
    "$WORK_DIR/newlib-$NEWLIB_VERSION/configure" \
      --target="$TARGET" \
      --prefix="$PREFIX" \
      --with-gnu-as \
      --with-gnu-ld \
      --disable-nls \
      --disable-multilib \
      --disable-newlib-supplied-syscalls
  fi
  make -j"$THREADS" all
  make install
fi

if [ "$WITH_CXX" -eq 1 ]; then
  echo "==> Building GCC $GCC_VERSION (stage 2, C/C++)..."
  [ "$FORCE" -eq 1 ] && rm -rf "$WORK_DIR/build-gcc-stage2"
  mkdir -p "$WORK_DIR/build-gcc-stage2"
  cd "$WORK_DIR/build-gcc-stage2"
  if [ ! -f Makefile ]; then
    CFLAGS="-O1" CXXFLAGS="-O1" "$WORK_DIR/gcc-$GCC_VERSION/configure" \
      --target="$TARGET" \
      --prefix="$PREFIX" \
      --with-newlib \
      --enable-obsolete \
      --disable-libgomp \
      --disable-libmudflap \
      --disable-libssp \
      --disable-libatomic \
      --disable-libitm \
      --disable-libsanitizer \
      --disable-libquadmath \
      --disable-threads \
      --disable-multilib \
      --disable-target-zlib \
      --with-system-zlib \
      --disable-shared \
      --disable-nls \
      --disable-lto \
      --enable-languages=c,c++ \
      --with-gnu-as \
      --with-gnu-ld
  fi
  make -j"$THREADS" all
  make install
fi

cd /home/antigravity
rm -rf "$WORK_DIR"
echo "==> Done! Installed score-elf toolchain to $PREFIX"
"$PREFIX/bin/score-elf-gcc" --version | head -n 1
