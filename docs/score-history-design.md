# Score History Feature Design

## User Goal
Track top scores to compare human play vs. autoplay AI training runs. Each entry needs:
- Score value
- Level achieved
- Timestamp (when played)
- Player type: **human** or **autoplay** (with optional training dataset identifier)

## Storage Options
1. **JSON file** (`scores.json`): simple, human-readable, easy to edit/analyze
2. **TSV file** (`scores.tsv`): tab-separated, easy to pipe to analysis tools
3. **SQLite** (`scores.db`): queryable, but overkill for a simple list

**Recommendation**: JSON file — simple, portable, fits the project's no-deps philosophy.

## When to Save
- On game-over (auto-save every session)
- Manual command (e.g., `save-score` in menu)
- Environment variable to disable (e.g., `AITETRIS_NO_SAVE=1` for testing)

## Player Type Detection
- **Human**: default when played interactively
- **Autoplay**: if AI is driving (WP5 future feature)
- **Training dataset**: env var `AITETRIS_DATASET=name` or CLI flag

## UI Integration
- View history from startup menu or play-mode menu
- Display: rank | score | level | date | player type | dataset (if any)
- Filter/sort options (future)

## File Format (`scores.json`)
```json
{
  "scores": [
    {
      "score": 12345,
      "level": 5,
      "timestamp": "2026-12-25T12:00:00Z",
      "player_type": "human",
      "dataset": null
    },
    {
      "score": 54321,
      "level": 8,
      "timestamp": "2026-12-24T15:30:00Z",
      "player_type": "autoplay",
      "dataset": "baseline-v1"
    }
  ]
}
```

## Implementation Steps
1. Add `score_history.{h,cpp}` — load/save JSON, append score
2. Integrate into game-over path (save after each session)
3. Add menu option to view history
4. Document in SPEC.md