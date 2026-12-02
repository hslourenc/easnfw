#!/usr/bin/env bash
set -euo pipefail

make -C docs/sphinx clean
make -C docs/sphinx html
