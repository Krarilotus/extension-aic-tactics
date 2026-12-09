# 1.0.2

- The launcher page says what AIC Tactics adds and how to use it, in every launcher language: the tactics by area, the Recommended and Vanilla presets, the launcher options and the per-AI fields.
- Storage maximums: an AI's AIC can set its own maximum of hops, iron and pitch (`AICTactics_MaxHops`, `AICTactics_MaxIron`, `AICTactics_MaxPitch`, else `MaxResourceOther`) and of each weapon and armour (`AICTactics_MaxBows`, `AICTactics_MaxCrossbows`, `AICTactics_MaxSpears`, `AICTactics_MaxPikes`, `AICTactics_MaxMaces`, `AICTactics_MaxSwords`, `AICTactics_MaxLeatherArmor`, `AICTactics_MaxMetalArmor`, else `MaxEquipment`). The AI sells above it; ally goods respect it.

# 1.0.1

- Attack patrols in `Routes`: two groups no longer ride to the same point. A group whose point another group holds moves on to its next one, as in `Spread`.
- Siege defence escort (`EngineApproach`): while the siege tents build the engines, the siege-defence groups guard the tents, melee in front of them and ranged at their entrances. The game's own walk only covers built catapults, trebuchets and fire ballistas and leaves the groups at the rally until then.
- Siege tower crew: the launcher names the switch "Siege defence troops board siege towers". An AI without siege-defence groups keeps Improved Siegeengines' own boarding, and without Improved Siegeengines the switch stays off with a warning instead of an error.
- AIC Tactics Recommended also switches on patrol routes, the siege defence escort, siege defence troops on siege towers, coordinated siege harassment, following a hiding human lord and ally troop relief.
- Attack patrols with `AICTactics_DefenceDistances`, in `Spread` and `Routes`: each stop weighs the target's ranged troops on walls, gatehouses and towers within `PatrolRadius` + 6 tiles, counted four times. A stop moves outward along its direction until the group outmatches the defenders in reach or none reaches it. In `Routes` a group first visits the stops facing defenders it outmatches, then the stops no defender reaches, then the rest, each in its route order.
- Building share in the wall assault (`attackWave`): a unit whose tower, gatehouse or building search finds no target attacks a wall instead of standing idle until the next siege round.

# 0.0.36

- Lord hunt with `lordHuntBreachBuildings`: after a breach, a ram or siege tower whose target falls takes the next one, as in the game. The building troops' list refresh no longer empties the engines' target lists.

# 0.0.35

- Siege tents short of crew no longer take engineers that are on their way to man an engine.
- Main attack rally: with the module switch `crossFords` the game's distance measurement crosses fords, and with `defenceDistances` an AI measures its rally distance also from the target's manned outer walls, gates and towers whose ranged troops outmatch a quarter of its own. Both default off; `AICTactics_CrossFords` and `AICTactics_DefenceDistances` switch them per AI.
- An AI loaded during a rally or assault on another opponent than the ally's accepted attack order plans it again for the ordered one, also when the game's monthly target choice already took the ordered player.
- Coordinated siege harassment: an AI's only harassment engine advances after the one-month wait instead of waiting for a second one. With `SiegeHarassMinEngines` of 2 or more, two or more engines still advance as a pair.

# 0.0.34

- Raids whose target cannot be reached take another reachable building and go home when there is none. Split raid groups search all their candidates over their next decisions; native raids do it with the hidden module switch `raidRetarget` (default off).
- Lord hunt stays on when a balance module, such as Rebalancer loaded before AIC Tactics, changes which unit types climb walls and towers (up to eight types). The hunt uses the changed flags.

# 0.0.33

- Attack patrols have one mode, `AICTactics_PatrolMode` and the launcher option `patrolMode`: `Vanilla` (the game's order, the first group only), `Spread` (every group evenly spaced round the target castle, all circling it the same way) and `Routes` (Smarter Patrols' routes). `Wing`, `Mirror` and `PatrolSpacing` are gone. Earlier order and formation fields and settings load as a mode; `PatrolSpacing` is accepted and has no effect.
- A patrol group whose leader stands still for one game month (was two) moves on to its next point.
- Building share in the wall assault, the launcher option `attackWave` (off, N = 1) and the per-AI `AICTactics_BuildingParts` (0–100): of every 6 + N picks, 4 attack walls, 2 towers or gatehouses and N buildings, before and after the breach. With it every attack group but the backup goes for the lord after a breach. Each player's step is saved. It replaces UCP2-Legacy's `ai_attackwave`, which AIC Tactics requires off; Legacy's value V is N = V − 6.
- `lordHuntShare` is a launcher option; `AICTactics_LordHuntShare` overrides it.
- Lord hunt: a keep, his own or another castle's, or a place no troop can reach pauses the hunt; when troops can reach him again, a new hunt starts with its first wave. Only a second wave that dies while it reaches him ends the hunt, until he is out of reach again.
- Lord hunt: with `AICTactics_LordHuntRetarget` off, an attack on an emptied castle whose lord is out of reach ends instead of turning to an ally's castle.
- `AllyReliefMinMonths`, `AllyReliefMaxMonths` and `AllyReliefPauseMonths` go up to 120, `AllyRecruitGoldBuffer` up to 100000.
