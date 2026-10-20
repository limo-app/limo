#!/bin/bash

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
LD_LIBRARY_PATH=~/local/lib "$SCRIPT_DIR/build/Limo" "$@"
