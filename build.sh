#!/bin/bash
# Build the payload (bash: Linux, WSL or Git Bash on Windows).
#
#   PS5_PAYLOAD_SDK=/path/to/ps5-payload-sdk ./build.sh        -> build/true1440p.elf
#
# Needs the ps5-payload-sdk (v0.50 tested) and clang + lld (LLVM 23 tested; set LLVM_BIN if they are not on PATH).
# On Windows the SDK's win/ folder supplies prospero-lld.exe for the PS5 link.
#   VERSION=...   version string in the notification and log (default: git describe)
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
S="${PS5_PAYLOAD_SDK:?set PS5_PAYLOAD_SDK to your ps5-payload-sdk folder}"
S="$(cd "$S" && pwd)"
NP() { if command -v cygpath >/dev/null; then cygpath -m "$1"; else echo "$1"; fi; }
[ -d "$S/win" ] && export PATH="$PATH:$S/win"
S="$(NP "$S")"; export PS5_PAYLOAD_SDK="$S"
[ -n "${LLVM_BIN:-}" ] && export PATH="$LLVM_BIN:$PATH"
VERSION="${VERSION:-$(git -C "$ROOT" describe --tags --always --dirty 2>/dev/null || echo dev)}"
mkdir -p "$ROOT/build"
clang --sysroot="$S" -target x86_64-sie-ps5 -isysroot "$S" -isystem "$S/target/include" \
      -L "$S/target/lib" -L "$S/target/user/homebrew/lib" -fno-stack-protector -fno-plt -femulated-tls -Wall -O2 \
      -DT1440_VERSION="\"$VERSION\"" -o "$ROOT/build/true1440p.elf" "$ROOT/source/main.c" \
      -lc -lkernel_web -lSceLibcInternal -lSceNet -lSceNotification
ls -l "$ROOT/build/true1440p.elf"
sha256sum "$ROOT/build/true1440p.elf" 2>/dev/null || true
