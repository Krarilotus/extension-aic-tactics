# Lord hunt configuration

The native AI plans every attack against one player's keep. A human lord standing in an ally's castle is not at that keep, so the AI wrecks his empty home and never gets near him. With lord hunt on, an AI attacking a human player does two things:

1. **Siege the castle where the lord hides.** The lord is inside an allied player's walls (the game's walled-in area of that player's keep), and no troop of the attacking main army can walk or climb there. The AI then turns its attack to that castle and runs its full native siege there: it plans again, with siege camp, engineers, ladders and moat filling. An army that already marches or assaults (attack states 3 to 6) goes there from where it stands: the game's rally by the AI's own castle is skipped, and so is the game's wait until most attack groups stand still once, so the game marches them to the new castle at once.
   - **His own castle still has people and buildings:** the army splits. By default the full siege goes to the castle he hides in, and half of the army attacks his own castle on its own. The castle choice and the share are settings.
   - **His own castle is empty:** the whole army goes to the castle he hides in.
   - **He leaves the castle into the open:** the siege stays where it is, and the hunters chase him (below).
   - **He shelters in another castle for 200 ticks** (another ally's, or his own walled-in keep area while the game's walking keep test finds his castle shut; a breached castle shares its area with the field around it, which is the open) and no main army troop can reach him there: the siege follows him there with a new plan. The split troops keep attacking his own castle; with `HomeCastle` they turn to the new castle instead. When the shelter is his own castle, the split troops rejoin the army. The hunt can run again there. Moving on before the 200 ticks are over starts them again. Lord movement never ends an attack; native retreats from losses stay native.
   - **The attack ends** (retreat, target defeated, or the AI's own selection changes the opponent): the target is put back and every split or hunting troop returns to the AI's own groups.
2. **Hunt the lord.** The hunt runs only after the attack has started: while the army marches or assaults (the game's attack states 3 to 6: march, approach, wall assault and inside the castle), never at the rally. While the lord stands on his keep there is no hunt, and the attack follows the native attack orders. Otherwise only troops that can reach him join, each checked with the game's own area test, with and without ladders and siege towers (the same test the AI uses to call a castle breached). Troops that the game does not let climb onto towers and walls (knights and horse archers) count only walking routes and never join while he stands on a building. A share of the troops that can reach him is moved into a group of its own and ordered to attack him; all other troops keep their orders, siege duties and patrols included. Main army troops go first (then siege defence, the other attack roles and patrols), closest to the lord first, equal distances by unit ID. Engineers, moat diggers, laddermen, tunnellers, siege engines and their crews stay on their jobs.
   - **All hunters dead:** the rest of the troops that can reach him go, once.
   - **A hunter can no longer reach him:** it leaves the hunt, stops and returns to the AI's own groups if it cannot climb and he stands on a building, or if other hunters still reach him; the others keep hunting in the same wave. With no free group record it leaves at a later update; until then it keeps its order and the hunt gets no new order. If every hunter returns because it cannot climb, that wave ends without sending the rest.
   - **He stands on his keep:** the hunters stop and return, and this attack does not hunt him again.
   - **The way closes for 200 ticks** (no hunter reaches him, e.g. a wall repaired), **the attack plans again**, **the lord dies** or **the attack ends:** the hunters stop and return to the AI's own groups, at most 32 troops per AI update. They join their role's attack group the way the game adds its own reinforcements, without an order, and take that role's next order.
3. **Take the castle when the lord is out of reach.** The native AI calls a castle breached when one of its keep tests, walking or climbing, joins its own keep's path area with the target keep's. It then sends its first attack group to the target's lord and the other groups to raid buildings; when that group cannot walk to him, the game stops all breach orders and the army waits until the attack times out. With lord hunt on, in an attack it follows (on a human player, or on the castle where his lord hides; also with `AICTactics_LordHuntShare` 0), the castle counts as breached only once a unit of the attack can walk or climb to the lord, or he stands on a keep. Until then the game's keep tests in attack states 4 to 6 find the castle shut and the orders of state 6 end before they start, so the native wall assault (attack state 5) goes on with target lists rebuilt from the castle as it stands. While it goes on and the lord stands on a gate, tower or wall, the first attack group of the breach orders (main army first, then siege defence, vanguard, assassins, engage and patrols) leaves the assault and attacks that building if it can stand next to it; it follows him to the next such building and rejoins once he is on none or a unit reaches him. Every other unit gets the native assault. Once a unit reaches him, the native breach orders run; a group that cannot walk to him does not stop the orders of the groups after it. The lord may move in and out of reach any number of times; each change is decided again at the next AI update. When his own castle has no building left to attack, no hunters are out, no split troops attack a wall there and no attacking troop has a walking or climbing route to him, the army sieges the castle he hides in, also with Retarget off; if he hides in no castle, the attack ends through the native retreat and the AI plans a new one. Attacks on AI players keep the native orders.

   With `AICTactics_LordHuntBreachBuildings` on and UCP2-Legacy `ai_attackwave`, the wall assault's building share carries on after the breach. In each stay in attack state 6, each unit of the main army, siege defence, vanguard and assassins takes one step of `ai_attackwave`'s own target cycle and counter. The units whose step picks buildings stop their wall orders and, from the next AI update and every 80 ticks after, get the nearest building of that castle they can reach from the game's own wall assault assignment, on target lists the game refreshes as in its wall assault; the others go to the lord as `ai_attackwave` sends them. The building troops rejoin when state 6 ends, the setting or `ai_attackwave`'s cycle is off, or the castle has no building left. Without `ai_attackwave` the setting has no effect.

The split troops have no siege plan of their own. Their melee troops form one group per 5 troops, at most 3, dealt in turn from the closest to that castle's keep. Until one of the game's own keep tests, walking or climbing, finds that castle open, every group attacks the nearest wall, gatehouse or tower it can stand next to, each a target of its own at least 6 tiles from the others'. After that the first group keeps to walls, gatehouses and towers, and the others attack the nearest buildings of the castle's own target list (the list the game's AI picks from after a breach) that they can reach, each a building of its own. A group without either target falls back to the other kind, else walks to the keep. When a target falls, its group takes the next. Archers, crossbowmen, slingers and horse archers walk with the first group and shoot the troops they meet.

Only attacks on human players change (`PlayerData` AI type 0, a fact every peer shares). AI attacks on AI players are left alone.

| AIC field | Module setting | Values | Default | Effect |
| --- | --- | --- | --- | --- |
| `AICTactics_LordHuntRetarget` | `lordHuntRetarget` | `true`, `false` | `false` | Siege the castle where the lord hides, as above. `false` keeps the attack on his own castle while it has buildings left (the hunt still works there). |
| `AICTactics_LordHuntSiege` | `lordHuntSiege` | `HidingCastle`, `HomeCastle` | `HidingCastle` | Which castle gets the full siege when the army splits. The other castle gets the split troops. |
| `AICTactics_LordHuntSplitShare` | `lordHuntSplitShare` | 0–100 | 50 | Percent of the main army sent to the castle without the full siege. 0 sends no split troops; with `HidingCastle` the whole army then goes there. |
| `AICTactics_LordHuntShare` | `lordHuntShare` | 0–100 | 0 | Percent of the troops that can reach the lord that go for him, rounded up. 0 turns the hunt off. |
| `AICTactics_LordHuntBreachBuildings` | `lordHuntBreachBuildings` | `true`, `false` | `false` | After a breach, keep `ai_attackwave`'s building share of the wall assault, as above. |

An absent field uses the module setting from Customizations; an explicit value changes it for that character only. `AICTactics_LordHuntSwitchPercent` is accepted and has no effect.

## Examples

Turn the lord hunt on for one AI:

```json
"AICTactics_LordHuntRetarget": true,
"AICTactics_LordHuntShare": 50
```

Keep the full siege at the human's home and send a third of the army after the hiding lord's host:

```json
"AICTactics_LordHuntSiege": "HomeCastle",
"AICTactics_LordHuntSplitShare": 33
```

## Limits

- At most 32 area pairs are tested per AI update for the hunt, 32 for the split troops' target search and 32 for the breach test and the first attack group's target; a troop or target beyond that count is out of reach in that update. One split group searches per AI update.
- Re-orders go out at most every 80 ticks, when the hunting group's leader no longer attacks the lord.
- Census candidates are limited to 384 troops per AI, in unit ID order.
- While a split group only walks to the keep, it looks for a target at most every 80 ticks.

## Saves, replays and multiplayer

- **Saves.** AIC Tactics state in save formats 14 to 16 (AIC Tactics up to 0.0.28) is upgraded on load to format 19. An attack saved after it turned back from a hiding castle follows the lord's next shelter at once. A save of an unknown format is refused. A save with other AIC settings keeps its lord hunt records ([save gates](combat-integration.md#save-replay-and-performance-gates)). The attack record (opponent and lord, castle, split, hunt wave and timers) and the census it decides from are saved in AIC Tactics' state, and the hunting and split troops, the first attack group at the lord's building and the building troops after a breach are saved as detached groups (`include/aic_tactics/groups.hpp`). A reload continues the same attack with the same troops; nothing is guessed from the map and no troops are swept. Every saved group is checked against its native tribe before use. The breach is decided again at each AI update, so a reload in the middle of a change of reach continues from the troops' positions. Changing these settings does not invalidate a save; the next decision follows the new values. With `AICTactics_LordHuntRetarget` off the attack turns back to the lord's own castle while it has buildings left (a new plan), and the split troops rejoin; with `AICTactics_LordHuntShare` 0 the hunters rejoin.
- **Replays and multiplayer.** Decisions use only synchronized game state at the AI's native update, in fixed order, with integer math and no random numbers. The settings are part of AIC Tactics' multiplayer admission check; the saved records are part of its replay digest.
- **Without AIC Tactics.** While these features are on, AIC Tactics marks its saved state as required, so Map Extensions refuses the save without AIC Tactics.

## Compatibility

- **UCP2-Legacy `ai_attacktarget` and `ai_assaultswitch`** change bytes inside the game's monthly target selection (the choice of opponent, and keeping the current target during an assault). AIC Tactics replaces only the scheduler's call to that selection, runs it unchanged, and applies the hiding castle afterwards, and only while the selection keeps the same opponent. Both options can stay on.
- **AIC Tactics target policies** (`AttackTargetPolicy` and its commitment) choose the opponent; lord hunt only chooses which of that opponent's shelters is sieged. The committed opponent and its lord stay the policy's target, so commitment, cleanup and `LastAggressor` work unchanged.
- **Ally attack orders.** While an AI follows an accepted attack order, it sieges the ordered player's own castle; the hunt does not move the siege.
- **UCP2-Legacy `ai_attackwave`** replaces the wall search of the wall assault with a cycle of length V, its slider value: per unit search, steps 0 to 3 pick walls, 4 and 5 towers and gatehouses, 6 and up buildings; one counter serves every AI and is saved by UCP2. The building share is (V−6)/V: 0 at V = 6, 1 in 7 at V = 7, 1 in 4 at V = 8. Before a breach, the native AI sends none of these troops to buildings. After a breach it sends every attack group but the backup to the lord. Lord hunt reads the cycle from the jump `ai_attackwave` writes and turns the breach building share off with an error if the jump's target is not that cycle.
- **Native sites.** Lord hunt patches the result of the first attack group's move to the lord after a breach, the call of those orders in attack state 6, the five calls of the game's keep tests that move an attack from states 4 and 5 into state 6 and back to state 5, the call of the rally move in attack state 1, and the call of the readiness test in attack state 2. It skips the rally move and passes the readiness test once, only for its own change of castles during a march or assault. Each is verified unchanged before it is patched; if another module already changed one, AIC Tactics refuses with a message instead of patching over it.
- **Monsterfish's Lord Hunt module** is part of AIC Tactics now; installing both is not supported.
- **Diagnostics.** With the module setting `diagnostics` on (default off), each lord hunt decision is written to the UCP log as an `[aic-tactics]` line: the hiding castle and split, every hunt wave, hunters that cannot reach the lord, an attack that takes the castle because the lord is out of reach (once per attack and target), and the end of the attack.

Lord Hunt by Monsterfish, under GPL-3.0; see [CREDITS.md](../CREDITS.md).
