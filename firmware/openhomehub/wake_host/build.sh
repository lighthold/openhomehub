#!/usr/bin/env bash
# Exercise model transactions and USB turn timing with no board or relay.
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")"
mkdir -p out
"${CXX:-clang++}" -std=c++17 -O1 -Wall -Wextra -Werror -I.. test_wake.cpp -o out/test_wake
out/test_wake
