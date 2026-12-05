# 0.0.33

- Attack patrols have one mode, `AICTactics_PatrolMode` and the launcher option `patrolMode`: `Vanilla` (the game's order, the first group only), `Spread` (every group evenly spaced round the target castle, all circling it the same way) and `Routes` (Smarter Patrols' routes). `Wing`, `Mirror` and `PatrolSpacing` are gone. Earlier order and formation fields and settings load as a mode; `PatrolSpacing` is accepted and has no effect.
- `AICTactics_BuildingParts` (0–100) gives one AI its own building share in the wall assault, before and after the breach: of every 6 + N picks, 4 attack walls, 2 towers or gatehouses and N buildings. Absent, the AI uses UCP2-Legacy's `ai_attackwave` value. Needs UCP2-Legacy 2.16.0.
- Lord hunt: a keep, his own or another castle's, or a place no troop can reach pauses the hunt; when troops can reach him again, a new hunt starts with its first wave. Only a second wave that dies while it reaches him ends the hunt, until he is out of reach again.
- Lord hunt: with `AICTactics_LordHuntRetarget` off, an attack on an emptied castle whose lord is out of reach ends instead of turning to an ally's castle.
- `AllyReliefMinMonths`, `AllyReliefMaxMonths` and `AllyReliefPauseMonths` go up to 120, `AllyRecruitGoldBuffer` up to 100000.
