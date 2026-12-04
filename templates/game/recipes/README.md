# AI Recipes

These JSONL snippets are starting points for `hobi_cli batch`. Copy a recipe
into `plans/`, edit the entity names/contents, then validate it with:

```powershell
hobi_cli batch plans/my-recipe.jsonl --project . --dry-run --json
hobi_cli batch plans/my-recipe.jsonl --project . --json
```

Always inspect `scene describe --json` after applying a recipe.
