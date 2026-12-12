# Attack patrol, siege-defence and wall assault configuration

The native game recruits up to two attack patrol groups (`AttUnitPatrolGroupsCount` 2) but orders only the first; the second waits at its staging point for the whole assault. Its siege-defence groups (`AttUnitSiegeDef`) walk together from one siege engine to the next. AIC Tactics can send every patrol group in, split a patrol into more groups during an attack, station siege-defence groups on the engines' approach, split into more groups if wanted, and give each AI its own building share in the wall assault. Per-character AIC fields change this for one AI; module settings in Customizations are the default for every AI and keep the game's behaviour unless changed.

## Fields

| AIC field | Module setting | Values | Default | Effect |
| --- | --- | --- | --- | --- |
| `AICTactics_PatrolMode` | `patrolMode` | `Vanilla`, `Spread`, `Routes` | `Vanilla` | How the patrol groups move during assaults (attack states 3–5). See [Patrol modes](#patrol-modes). `Vanilla` keeps the game's single-group order; the patrol fields below then have no effect. |
| `AICTactics_PatrolExtraGroups` | `patrolExtraGroups` | 0–6 | 0 | Extra groups split off the native patrol groups while the army attacks, in `Spread` and `Routes`. No troops are added. 0 keeps the AI's own groups. |
| `AICTactics_PatrolMinSize` | `patrolMinSize` | 1 or more units | 4 | A patrol or the siege defence is only split as far as every group keeps this many units. |
| `AICTactics_PatrolRadius` | `patrolRadius` | 4–100 tiles | 12 | Walking distance of the ring that `Spread` and `Routes` follow from the target castle's walls, towers and gatehouses (from its castle area when it has none). |
| `AICTactics_SiegeScreen` | `siegeScreen` | `EngineApproach`, `Native` | `Native` | `EngineApproach` stations the siege-defence groups at the siege tents while they build, then in front of the engines while they work. `Native` keeps the game's rally. |
| `AICTactics_SiegeScreenForward` | `siegeScreenForward` | 0–10 tiles | 4 | How far in front of the engines, toward the target castle, melee siege-defence groups stand. Ranged groups stay at the engines. |
| `AICTactics_SiegeScreenExtraGroups` | `siegeScreenExtraGroups` | 0–6 | 0 | Extra groups split off the two native siege-defence groups while the engines work (states 3–4), with `EngineApproach`. 0 keeps the AI's own groups. See [Extra siege-defence groups](#extra-siege-defence-groups). |
| `AICTactics_BuildingParts` | `attackWave` | 0–100 | off, 1 when on | This AI's building share in the wall assault. See [Building share](#building-share). |
| `AICTactics_CrossFords` | `crossFords` (hidden) | `true`, `false` | `false` | The AI's distances cross fords. See [Main attack rally](#main-attack-rally). |
| `AICTactics_DefenceDistances` | `defenceDistances` (hidden) | `true`, `false` | `false` | The AI's main attack rally keeps its distance also from the target's manned outer defences, and its patrol groups weigh the defenders in reach of each stop. See [Main attack rally](#main-attack-rally) and [Stops and defenders](#stops-and-defenders). |

An absent field uses the module setting; an explicit value changes it for that character only. The numeric defaults are those Smarter Patrols was tested with.

Earlier fields still load. While `AICTactics_PatrolMode` is absent, `AICTactics_PatrolOrders` `Native` reads as `Vanilla`, `AllGroups` with `AICTactics_PatrolFormation` `Routes` as `Routes`, and `AllGroups` with any other or no formation as `Spread`. `AICTactics_PatrolSpacing` is accepted and has no effect. The earlier module settings `patrolOrders` and `patrolFormation` map the same way while `patrolMode` is absent or `Vanilla`.

## Patrol modes

- **`Vanilla`**: the game's order. Only the first patrol group (slot 15) patrols.
- **`Spread`**: every patrol group goes in. Each group goes straight to its own evenly spaced point of the ring below, then all circle the castle clockwise together (see [Spread spacing](#spread-spacing)).
- **`Routes`** (Smarter Patrols' routes): group 1 circles the castle one way, group 2 the other way, and group 3 walks back and forth along the five points across the front. Groups 4–6 do the same a quarter circle behind, and so on. A circling group starts at the point nearest to it.

In `Spread` and `Routes` the groups are ordered in a fixed order: native slot 15, native slot 16, then the extra groups. The first group always patrols; the game's own search takes it only while it has no valid group and leader, or when its route falls back (below).

**The ring.** It has 16 points round the target castle. In each of 16 directions from the keep, a point is the first tile past the target's outermost wall, tower or gatehouse that troops can stand on and whose walking distance from the nearest of them lies between `PatrolRadius` and 6 more. AIC Tactics computes that distance from the castle as it stands, by the rules of the game's own distance fill: along the map axes, not on from sea, river or the map border. Where a direction or the whole castle has no defences, the game's own castle area (the area its distance map floods from the keep) takes their place.

Every route point must lie on the playable map and be reachable for that group (the game's own tribe path check), and the game must accept the move.

- **The next point.** A group gets its next point when it arrives within five tiles of the current one, or when another group holds its point: two groups never share a point. Until then it is not re-ordered, so a valid march is never restarted. In `Spread` a group is re-ordered only when its place changes (below). If the next point is rejected, the one after it is tried. A direction without a ring point (for example behind mountains) is passed over, up to one full ring; each direction is tried once, the point just left is not tried again, and at most two points are tried.
- **No progress.** If a group's leader stays on one tile for 800 ticks (one game month), the group moves on to the next point. Every step counts as progress, also one away from the point on a way round terrain. Time spent fighting does not count: an enemy within the range the native siege-defence rally treats as a fight. After a second such stall, or when both tried points are rejected or no direction has a ring point, the native search takes over for 800 ticks. The route then resumes from the point nearest the group.

Each AI update issues at most six path checks and three move orders for these groups together.

### Stops and defenders

With `AICTactics_DefenceDistances` each ring point is weighed against the target's ranged troops standing up on its walls, gatehouses and towers, valued by the game's own combat value as for the [main attack rally](#main-attack-rally).

- **In reach.** The defenders in reach of a tile stand within `PatrolRadius` + 6 tiles of it. Troops on structures count four times: a group outmatches them when its ranged combat value is more than four times theirs.
- **The stop.** In each direction the stop is the first tile from the ring point outward, up to `PatrolRadius` + 6 tiles further, whose defenders in reach the group outmatches or that no defender reaches. Otherwise it is the ring point.
- **Order.** In `Routes` a group goes first to the stops facing defenders it outmatches, then to the stops no defender reaches, then to the rest, each kind in the group's own route order round the castle. `Spread` keeps its places and uses these stops.

The stops are weighed when a group gets its next point, from the castle as it stands then, so a stop changes kind as defenders fall or arrive.

### Spread spacing

At every patrol order, with N groups in the order above:

- **Places.** Group i has its place i × 16 / N directions on from the first group's leader direction (of the 16), rounded down. Three groups stand 5, 5 and 6 directions apart, the closest the 16 directions allow.
- **Spreading.** While any group's leader stands more than one direction off the way from its place to its point, every group is sent to its place: by the shortest way, in either direction, and it stays there on arrival. This happens when the groups first come to the castle, when a group joins or leaves, and when a group falls behind or gets ahead (losses, a fight, a blocked path).
- **Circling.** Once every group is in place, each is sent to the point one direction past its place. The first group moves on as it walks, so its place and all the others move on together: every group circles clockwise at the first group's pace, and a group ahead of its point waits there.
- **Points.** A group is ordered again only when the direction it is sent to changes. Its point is the first ring point from that direction on that no other group's point holds, so two groups never share a point. A direction without a ring point is passed over, and a group standing at a point past such directions counts as in place.

## Extra groups

In `Spread` and `Routes`, while the AI attacks (states 3–5), at its native patrol order:

- **New groups.** At most one new group is opened per update, with the game's own group allocator. The patrol is split into at most the native groups plus `PatrolExtraGroups`, and only as far as every group keeps `PatrolMinSize` units.
- **Balancing.** Up to 16 units per update move from the largest group into the smallest extra group. While an extra group is below the minimum size, groups are balanced to within one unit; afterwards only when they drift apart by more than the minimum size. The groups' leaders are never moved.
- **Refilling.** Units move only into extra groups. The native groups refill from the game's own recruitment.
- **Surplus groups.** When there are more extra groups than fit (losses, or a changed setting), the smallest goes back first.

**Handing back.**

- **Retreat.** When the AI retreats, its extra groups rejoin the native patrol groups before the game orders those home, up to 64 units at once. Any rest walk home as a group and rejoin at later updates.
- **Other ends.** When the attack leaves states 3–5 any other way (a breach, the lord's death), up to 16 units per update rejoin.
- **How.** Units rejoin through the game's own choice of the smallest patrol group. Nothing else is swept: troops in groups AIC Tactics did not record are left alone.

Extra groups use AIC Tactics' shared detached-group records, at most eight per AI across every duty, extra patrol and siege-defence groups included. The count is capped at 6 so that other duties still find room.

## Siege-defence screen

The game walks both siege-defence groups (slots 190 and 191) round its list of the team's built catapults, trebuchets and fire ballistas, in attack states 3 and 4. A group moves on once every member has reached its point and its leader is not fighting. While the list is empty, as while the tents still build the engines, the game gives the groups no order.

With `EngineApproach`:

- **Second group.** It takes the engine half a lap further round the same list, so the two groups cover different engines. With extra groups, all groups spread evenly round the list instead.
- **Melee groups.** A group whose leader is a melee unit stands `SiegeScreenForward` tiles in front of the engine, toward the target keep, and never more than half way there. Ranged groups stay at the engine.
- **Checks and fallback.** Each station is checked like a patrol station; if it is rejected, the game's own rally point is used.
- **Siege tents.** While the game's list is empty, the groups guard the AI's standing siege tents of the current wave instead, spread evenly over them in the same order. At the start of each AI attack update, a group whose members all stand at their point and whose leader is not fighting goes to its tent's entrance, melee groups `SiegeScreenForward` tiles in front of it. Once the list holds an engine, the game's walk takes over.
- **Wall assault.** In state 5 the native wall assault orders both groups as before.

## Extra siege-defence groups

The game has two siege-defence slots (190 and 191, `AttUnitSiegeDefGroupsCount` at most 2); a third group would recruit into the main army's slot. With `SiegeScreenExtraGroups` above 0 and `EngineApproach`, more groups are split off those two while the engines work:

- **Splitting.** At the start of each AI attack update in states 3 and 4, by the rules of [extra patrol groups](#extra-groups): one new group per update, at most the two native groups plus `SiegeScreenExtraGroups`, only as far as every group keeps `PatrolMinSize` units, up to 16 units moved per update.
- **Orders.** Whenever the game moves slot 190 on to its next engine, every extra group that is not fighting moves too, each to its own engine of slot 190's list, spread evenly with the two native groups. Melee groups stand `SiegeScreenForward` tiles in front of the engine, ranged groups at it; each station is checked like a patrol station.
- **Handing back.** At the start of the first update outside states 3 and 4 every member rejoins the native slots at once, so the native wall assault in state 5 orders all of them. A retreat hands them back like extra patrol groups.

## Building share

In the native wall assault each attacking unit searches walls. With a building share, AIC Tactics picks the target in a cycle instead: of every 6 + N picks, 4 attack walls, 2 towers or gatehouses and N buildings. N decides the building share: 0 = 0 %, 1 = 14 %, 2 = 25 %, 3 = 33 %, 6 = 50 %, 10 = 63 %, 18 = 75 %, 24 = 80 %. A unit whose tower, gatehouse or building search finds no target searches walls. The module setting `attackWave` (a switch with the value N, default off and 1) gives every AI that cycle; `AICTactics_BuildingParts` sets N for one AI, also while the setting is off. An AI with neither keeps the game's wall assault.

- **Each AI player** keeps its own step in the cycle, in AIC Tactics' saved state: steps 0 to 3 pick walls, 4 and 5 towers or gatehouses, the rest buildings. A step at or above a lowered cycle starts the cycle again.
- **After a breach** every attack group but the backup goes for the lord. The game sends only the first group and lets the others raid buildings. `AICTactics_LordHuntBreachBuildings` splits troops off to buildings by the same cycle (see [lord hunt](configuration-lord-hunt.md)).
- **Wall targets.** The AI's wall target list also keeps a wall tile one of its units already targets, and a wall tile whose only neighbours of the right height are walls, gatehouses or a keep. The game leaves both out.

## Main attack rally

The main army gathers on a contour of the game's distance measurement round the target castle. With `AICTactics_CrossFords` the AI's measurement crosses the fords units walk over, so it can gather on its own bank. With `AICTactics_DefenceDistances` it also measures from the target's walls, gates and towers whose ranged troops outmatch a quarter of the AI's own ranged troops. The details are in [combat integration](combat-integration.md#main-attack-approach-distances).

To have an AI gather as the game does, also while the module settings are on:

```json
"AICTactics_CrossFords": false,
"AICTactics_DefenceDistances": false
```

## Example

To send every patrol group of one AI into assaults, evenly spread round the target castle:

```json
"AICTactics_PatrolMode": "Spread"
```

To split one patrol of up to 24 units into four groups on routes round the target castle:

```json
"AttUnitPatrolMax": 24,
"AICTactics_PatrolMode": "Routes",
"AICTactics_PatrolExtraGroups": 3,
"AICTactics_PatrolMinSize": 5
```

To have an AI send two of every eight wall assault picks to buildings:

```json
"AICTactics_BuildingParts": 2
```

More fragments are in `examples/attack-behaviour/`. They are examples and test fixtures, not presets.

## Saves, replays and multiplayer

- **Native slots.** The native patrol and siege-defence slots are in every save; after a reload the next native order finds them again.
- **Extra groups and routes.** Extra groups and route progress (point, direction, last progress tick, the leader's last tile, stalls) are saved in AIC Tactics' state and validated against the game's groups on load. A reload continues the same routes with the same troops; ring points come from the castle and map as saved, so a reload, a replay and every multiplayer peer pick the same points.
- **Older saves.** AIC Tactics state in save format 16 is upgraded on load: its routes continue, and slot 15 starts its route at the point nearest it. Saves without attack wave steps (format 19 and older, and UCP2-Legacy `ai_attackwave` saves) start every player's cycle at step 0.
- **Changed settings.** A save loads with changed settings and follows them from the next order. Surplus extra groups then rejoin the native groups. Route records of any earlier mode or formation continue; `Spread` sends each group to its place from where it stands.
- **Without AIC Tactics.** While these features are on, AIC Tactics marks its saved state as required, so Map Extensions refuses the save without AIC Tactics.
- **Replays and multiplayer.** Decisions use only synchronized game state at the native order, integer geometry and a fixed group order, without random numbers. Route records are part of the replay check. All peers must use the same values: they are part of AIC Tactics' multiplayer admission check.

## Compatibility

- **Smarter Patrols.** AIC Tactics provides what Smarter Patrols did; using both at once is not supported.
- **Native sites.** AIC Tactics redirects the three native calls to the attack patrol dispatcher and the move order inside the native siege-defence rally. Each is verified unchanged before it is redirected; if another module already changed one, AIC Tactics refuses with a message instead of patching over it.
- **Recruitment untouched.** AIC Tactics does not change how many patrol groups the game recruits into.
- **UCP2-Legacy.** The building share replaces UCP2-Legacy's improved attack waves (`ai_attackwave`), which AIC Tactics requires off. Legacy's slider value V is `attackWave` N = V − 6. Its other attack options touch different code and remain compatible.
- **Wall assault sites.** AIC Tactics patches the wall search call of the wall assault, the breached castle's test whether a group already went to the lord, and the two tests of the wall target list. Each is verified unchanged before it is patched; if another module already changed one, the building share stays off with an error.
- **Diagnostics.** With the module setting `diagnostics` on (default off), every extra patrol group that opens or returns to the AI's troops is written to the UCP log as an `[aic-tactics]` line.

Smarter Patrols by Monsterfish, under GPL-3.0; see [CREDITS.md](../CREDITS.md).

`AICTactics_SiegeTowerCrew` is a boolean; an absent field uses the module setting
`siegeTowerCrew` (default off). With compatible
Improved Siegeengines climbing active, the AI assigns its siege-defence troops
(`AttUnitSiegeDef`) to wall-bound towers every 32 ticks. `false` keeps standard boarding
for this character, as does an AI without siege-defence groups.
