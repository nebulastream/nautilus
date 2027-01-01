#!/usr/bin/env bash
# Drops what the build of this job did not use from its ccache: entries of old sources, which no later build needs
# either. Without it the caches grow to their limits, and the 10 GB that GitHub gives a repository hold only a few runs.
# Only after a build of everything that the cache is for: after a part of it, the rest would be lost.
# .github/actions/setup-build sets NAUTILUS_CCACHE_SINCE.
set -euo pipefail

# (one second more, as the age of an entry is rounded)
ccache --evict-older-than "$(($(date +%s) - NAUTILUS_CCACHE_SINCE + 1))s"
ccache --show-stats
