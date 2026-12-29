#!/usr/bin/env bash
# Checks that a Switch ELF file does not read tpidr_el0. That register is zero on the Switch.
# The compiler uses it for thread_local variables when the -mtp=soft flag is not set.
#
# Usage: scripts/check-switch-tls.sh build_switch/twinlead.elf
set -euo pipefail

elf=$1
objdump="${DEVKITPRO:-/opt/devkitpro}/devkitA64/bin/aarch64-none-elf-objdump"
found=$("$objdump" -d -C "$elf" | awk '/^[0-9a-f]+ </ { name = $0 } /tpidr_el0/ { print name }' | sort -u)
if [ -n "$found" ]; then
    echo "These functions read tpidr_el0. Build them with -mtp=soft:" >&2
    echo "$found" >&2
    exit 1
fi
echo "No function reads tpidr_el0."
