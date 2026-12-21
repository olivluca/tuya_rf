#!/usr/bin/env bash
# Host tests for the framework-free parts of tuya_rf. Run from the repo root.
# Every tests/test_*.cpp is built and run on its own; a new test needs no edit here.
set -euo pipefail
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT
for src in tests/test_*.cpp; do
  bin="$out/$(basename "$src" .cpp)"
  g++ -std=c++17 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all \
    -I components/tuya_rf "$src" -o "$bin"
  "$bin"
done
