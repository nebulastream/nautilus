# Nautilus plugin for Claude Code

Skills for people who *use* Nautilus. The skills for working on Nautilus itself are in `.claude/skills/`.

| Skill | Use it to |
|---|---|
| `write-kernel` | write a function with `val<T>` |
| `nautilus-review` | review such a function for tracing and code quality |
| `debug-trace` | find out why tracing is slow or fails |
| `choose-backend` | choose backend, tiers, caches and artifacts |
| `migrate-0.3-to-0.4` | move code from Nautilus 0.3 to 0.4 |

```
/plugin install nautilus --marketplace nebulastream/nautilus
```

Or try it from a checkout:

```bash
claude --plugin-dir tools/claude-plugin
```

`nautilus-review` and `debug-trace` are the project skills of the same name; edit them in `.claude/skills/` and run
`tools/claude-plugin/sync.sh`. The doc-check job fails if the copies differ.
