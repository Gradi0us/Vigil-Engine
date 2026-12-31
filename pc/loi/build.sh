#!/bin/sh
set -eu
cd "$(dirname "$0")"
case "${1:-all}" in
android|all)
 ndk=${ANDROID_NDK_HOME:-${ANDROID_NDK_ROOT:?set ANDROID_NDK_HOME}}
 grep -Eq '^Pkg.Revision *= *27\.' "$ndk/source.properties"
 export CARGO_TARGET_AARCH64_LINUX_ANDROID_LINKER="$ndk/toolchains/llvm/prebuilt/${NDK_HOST:-linux-x86_64}/bin/aarch64-linux-android24-clang"
 RUSTFLAGS="-C link-arg=-Wl,-z,max-page-size=16384" cargo build --offline --release --lib --target aarch64-linux-android
 ;;
musl) ;;
*) exit 2;;
esac
if [ "${1:-all}" != android ]; then
 export CARGO_TARGET_X86_64_UNKNOWN_LINUX_MUSL_LINKER=${MUSL_LINKER:-rust-lld}
 cargo test --offline --target x86_64-unknown-linux-musl --lib
 cargo build --offline --release --target x86_64-unknown-linux-musl --bin loi_thu
fi
