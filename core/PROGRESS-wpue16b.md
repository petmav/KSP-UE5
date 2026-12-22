# PROGRESS WP-UE-16b (engine plumes and sound: host, ABI, Unreal shell)

Worktree .worktrees/wpue16b, branch wpue16b.

## Plan
1. Core: emitter values from .mu; FxHost (seams + Part calls); kspcore_fx.h ABI; C gate + Python reference; cost measure.
2. Shell: particle view + audio view from the FX view; loaders from the game data; automation tests; screenshots.
3. Docs, verification, PR.

## Done
## Notes
- Core host has no pause handling (PlayerLoop ignores FlightDriver.Pause): physics steps while paused. wpue02b territory; FX get the pause events only.
