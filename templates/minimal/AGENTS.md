# Project Agent Contract

- This project is driven by `hobi_cli`.
- Run `hobi_cli project validate --json` before large changes.
- Use `plans/main.jsonl` as the starting batch plan; run
  `hobi_cli batch plans/main.jsonl --dry-run --json` before applying edits.
- Add components and scripts from `recipes/` when a task needs them.
- Verify runtime changes with `hobi_cli run --frames=3 --json`.
- Do not commit `build/`, `cooked/`, or `import.db`.
