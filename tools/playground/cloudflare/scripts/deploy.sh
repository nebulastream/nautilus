#!/usr/bin/env bash
# Builds the web app + example bundle and deploys Worker and container image.
# Needs Docker (wrangler builds the runner image locally and pushes it to
# Cloudflare's registry) and `wrangler login` / CLOUDFLARE_API_TOKEN.
set -euo pipefail
cd "$(dirname "$0")/.."

npm install
npm run examples
npm run web
npx wrangler deploy \
	--var "GIT_COMMIT:$(git rev-parse --short HEAD)" \
	--var "DEPLOYED_AT:$(date -u +%Y-%m-%dT%H:%M:%SZ)"
