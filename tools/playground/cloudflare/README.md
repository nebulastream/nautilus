# Nautilus Playground on Cloudflare (Workers + Containers)

Scale-to-zero deployment of the playground. Billing only runs while a
container instance is awake; with no traffic it is just the Workers Paid plan
(5 USD/month).

```
browser ──> Worker (src/index.ts)          static web app via Workers Assets (free)
               │  validate, cache (Cache API), rate limit (ratelimits binding)
               ▼
        RunnerContainer Durable Object ──> Container instance (micro-VM, no internet)
                                             runner/cf_agent.py  (HTTP, one job at a time)
                                               └─ runner/entrypoint.sh  (unchanged)
```

Differences to the docker deployment (`../docker-compose.yml`):

| | docker | Cloudflare |
|---|---|---|
| sandbox | `docker run --network=none --read-only …` per job | the instance is a micro-VM started with `enableInternet: false`; the agent runs each job as the `runner` user and wipes state between jobs |
| queue | in-memory queue in the API server | one job at a time per instance, requests spread over `POOL_SIZE` instances |
| API | `POST /api/compile` → job id → SSE/polling | `POST /api/compile` returns the result in the same response (the web app accepts both) |
| cache / rate limit | in-process | Cache API / `ratelimits` binding (both per Cloudflare location) |

## Deploy

Needs Docker (wrangler builds `runner/Dockerfile.cloudflare` locally; a full
nautilus + MLIR build) and `wrangler login` or `CLOUDFLARE_API_TOKEN`.

```bash
npm run deploy      # examples + web build + wrangler deploy
npm run dev         # local: wrangler dev (also needs Docker)
```

## Cost knobs (`wrangler.jsonc`)

- `containers[0].instance_type`: `standard-3` = 2 vCPU / 8 GiB, matching the
  docker limits (2 CPU / 2 GB) with headroom for the MLIR backend. Memory and
  disk are billed for the provisioned size while the instance runs, CPU only
  for actual use.
- `vars.IDLE_TIMEOUT_S`: seconds an instance stays warm after its last
  request. Lower = cheaper, more cold starts.
- `containers[0].max_instances` / `vars.POOL_SIZE`: parallel compiles, and
  with that the upper bound on spend.

## Not verified yet

This prototype was typechecked and bundled (`wrangler deploy --dry-run
--containers-rollout=none`), but **not** run end to end: the image was not
built and nothing was deployed. Check on first deploy:

1. Image size vs. the instance disk (image must fit into the disk of the
   instance type).
2. Cold start time of the first request after idle.
3. That a running `/api/compile` request keeps the instance from being put to
   sleep by `IDLE_TIMEOUT_S` (jobs can run up to 120 s).
4. `cf_agent.py` itself (user switch via `subprocess(user=…)`, `pkill`,
   timeouts) — it needs root and a `runner` user, so test it inside the image.
5. Cost per compile on the Cloudflare billing page after a few real requests.
