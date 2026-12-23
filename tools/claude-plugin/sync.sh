#!/usr/bin/env bash
# Copies the project skills that users need too into the plugin; with --check only compares them.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
status=0
for skill in nautilus-review debug-trace; do
	from="$root/.claude/skills/$skill" to="$root/tools/claude-plugin/skills/$skill"
	if [ "${1:-}" = "--check" ]; then
		diff -r "$from" "$to" || status=1
	else
		rm -rf "$to"
		cp -r "$from" "$to"
	fi
done
exit $status
