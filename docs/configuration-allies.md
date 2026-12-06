# Ally help configuration

In the native game an AI helps only a human ally: it sends its whole attack army when you ask for help, gives goods you ask for, never gold, and asks only you when it is short. With ally relief and goods on, AI allies help each other and you. Per-character AIC fields change this for one AI; module settings in Customizations are the default for every AI.

| AIC field | Module setting | Values | Default | Effect |
| --- | --- | --- | --- | --- |
| `AICTactics_AllyRelief` | `allyRelief` | `true`, `false` | `false` | `true`: relief troops for an AI ally whose castle is under attack, and for you when you ask. `false`: the native help (every attack troop when you ask, nothing for AI allies). |
| `AICTactics_AllyArmySharePercent` | `allyArmySharePercent` | 0–100 | 75 | Share of the idle attack army sent, rounded up. `0` sends no troops, also when you ask: an accepted request is dropped. `100` sends the whole idle attack army. |
| `AICTactics_AllyReliefMinMonths` | `allyReliefMinMonths` | 0–120 | 0 | Months the relief stays at least while the ally's home is calm again. `0`: home after one calm month. |
| `AICTactics_AllyReliefTopUp` | `allyReliefTopUp` | `true`, `false` | `true` | `true`: recruits that join while the relief is out keep it at its share. `false`: the relief size is fixed at departure; later recruits fill it only while it is still leaving. |
| `AICTactics_AllyReliefEnds` | `allyReliefEnds` | list of `Threatened`, `WaveReady`, `AllyCalm` | all three | What brings the relief home; see Relief. The module setting lists the names separated by commas. |
| `AICTactics_AllyReliefMaxMonths` | `allyReliefMaxMonths` | 1–120 | 12 | Months the relief stays at most. |
| `AICTactics_AllyReliefPauseMonths` | `allyReliefPauseMonths` | 0–120 | 3 | Months after a relief before this AI helps unasked again. |
| `AICTactics_AllyReliefGates` | `allyReliefGates` | `true`, `false` | `false` | `true`: when the ally's gates are shut, the relief walks to a gate and the gate opens for it, and again when it leaves. |
| `AICTactics_AllyReliefKeep` | `allyReliefKeep` | `true`, `false` | `false` | `true`: the relief stands on the ally's keep, as the native help sends it. `false`: at the keep's entrance. |
| `AICTactics_AllyGoods` | `allyGoods` | `true`, `false` | `false` | `true`: the AI asks its AI allies for goods it cannot buy and for its recruit gold, gives to them, and sends you gold when you ask. `false`: native trade only. |
| `AICTactics_AllyGoldKeep` | `allyGoldKeep` | 0–100000 | 1000 | Gold this AI keeps for its own recruiting before it gives any away. The same floor applies to your gold requests. |
| `AICTactics_AllyRecruitGoldBuffer` | `allyRecruitGoldBuffer` | 0–100000 | 300 | When this AI is weak or threatened, it asks its allies for gold up to its `RecruitGoldThreshold` plus this much. This is the only gold an AI asks for. |
| `AICTactics_AllyGoldSharePercent` | `allyGoldSharePercent` | 0–100 | 25 | Share of the gold above `AllyGoldKeep` this AI adds unasked to a goods gift, to a poorer ally. `0` adds none; gold asked for is still sent. |
| `AICTactics_AllyMonthlyGivePercent` | `allyMonthlyGivePercent` | 0–100 | 30 | Share of each good, gold included, this AI gives away per month. `0` gives nothing; `100` limits gifts only by the stock. |

Booleans, numbers and trigger lists are validated when the AIC is loaded; an invalid value or unknown trigger rejects the whole update. Allies are players on the same non-zero team.

## Relief

- **When.** An AI helps unasked when an AI ally's home is threatened: hostile units worth at least 100 native combat-value points within 32 tiles of the ally's keep (the combat census AIC Tactics already keeps, the scale of `ProvocationRules.ThreatPower`). The most threatened ally goes first. The helper must be idle (not attacking, its next wave not ready), not threatened itself, and hold at least its `AttForceSupportAllyThreshold` attack troops. When you ask an AI for help and the game accepts (the native rules: calm and enough troops), that request is served the same way, without needing a threat.
- **Who goes.** The share of the idle attack army: troops in the AI's own attack groups. Fighters go first; tunnellers, engineers, laddermen and siege engines stay home first. With `AllyReliefTopUp` (default), recruits that join while the relief is out keep the share; without it, the relief takes only as many troops as the share at departure. Troops attacking with the AI are never added. At most 32 troops move per AI update.
- **Where.** To the ally's keep entrance, or onto the keep with `AllyReliefKeep` (the native help's order), or its camp when the keep cannot be reached (closed gates). A relief that reaches none of them goes home.
- **Gates.** With `AllyReliefGates`, a relief shut out walks to the outside door of the ally's gatehouse nearest its leader and waits there. While one of its troops stands within 5 tiles of the gatehouse on the outside, the gate opens and is held open, also with enemies near; the next update orders the relief in. When the relief ends, troops still inside the walls leave through the inside door the same way, for at most one month, before they rejoin their groups.
- **Home again.** Always when the ally is no longer an ally or its lord died, when the relief cannot reach the ally, after `AllyReliefMaxMonths`, or when you withdraw a served request. `AllyReliefEnds` adds, all by default:
  - `Threatened`: the helper's own home is threatened.
  - `WaveReady`: its own attack begins or its next wave is ready.
  - `AllyCalm`: no threat at the ally's home for one month and the relief has stayed `AllyReliefMinMonths`.

  A served request ends when you withdraw it or the relief ends; then it is cleared. The troops are ordered home and rejoin their native groups. After a relief the AI waits `AllyReliefPauseMonths` before it helps unasked again; with `WaveReady`, not after its own attack.
- **Own attacks while helping.** Without `WaveReady` the relief stays out while the AI attacks: its troops leave the native attack army count, so the AI recruits and launches its attacks with the troops at home.
- **The native help.** While relief is on, the game's own help (every attack troop, every update, with the rest of the AI's update skipped) never runs for that AI.

## Goods and gold

- **Asking.** An AI that wants goods it cannot buy asks its AI allies directly, by the native request rules: never hops, wheat or ale; food only when nearly out of it; just the amount it wants. Weapons and food are asked first; wood, stone and other materials only while it is not threatened. A lord that has lost a mercenary post, barracks, armoury, granary or market gets wood and stone first, threatened or not. Goods it cannot afford stay goods asks: from AI allies here, from you through the game's own purchase routine. Gold is asked only by a weak or threatened AI short of its recruit line (`AllyRecruitGoldBuffer`): from AI allies, else from you through the game's own request.
- **Giving.** A giver must be calm, not weak and better off than the asker (native strength score); the best off is asked first. It sends a good only while it keeps its AIC `MinimumGoodsRequiredAfterTrade` (a weak asker gets up to half, the giver going down to half that minimum), never a good it wants or got from an ally within 3 months, never more than the asker can store before selling, and within `AllyMonthlyGivePercent`. Gold is sent only from above `AllyGoldKeep`.
- **Delays.** A filled request crosses the good off the asker's purchase list and sets the native `AIRequestDelay`; a refused ask or a gold ask to you waits one month.
- **Your gold requests.** An AI ally now answers your gold request on the ally screen: yes while it keeps `AllyGoldKeep` and stays within `AllyMonthlyGivePercent`, and it sends the gold with its goods-sent message. An AI still building its castle plan gives no gold.

## Saves, replays and multiplayer

- **Saves.** Monthly gifts, recently received goods, the most key buildings seen, the next ask, relief pause and calm timers, which relief serves a request and the size of a relief without top-up are part of AIC Tactics' saved state. Relief troops are a recorded detached group (the shared group owner), with the tick their leaving began. Gate decisions read only that record and the units' positions. A cold load continues the same month's allowance and the same relief with the same troops; nothing is given twice, lost or swept back.
- **Replays and multiplayer.** Decisions use synchronized game state at each AI's native update, in fixed player and slot order, without random numbers; the recorded state is part of the replay digest. All peers must use the same values: they are part of AIC Tactics' multiplayer admission check, not of save admission.

## Compatibility

- AIC Tactics provides what Ally Support did; using both is not supported.
- Gate opening hooks the start of the open/close part of the game's gate logic (`updateGateDrawBridgeOpenCloseLogic`, after the capture part). Smarter Gatehouses changes that logic's enemy distance test and Gatehouse Capture Fix its occupancy check, both at other sites; while a relief holds a gate open, neither runs for that gatehouse. With `AllyReliefGates` off, the gate logic is unchanged.
- AI target policies keep their existing deferral of the native help request; relief serves it instead.
- With the module setting `diagnostics` on (default off), every relief sent and ended (with its reason) and every goods and gold gift is written to the UCP log as an `[aic-tactics]` line.

Ally help is Ally Support by Monsterfish, under GPL-3.0; see [CREDITS.md](../CREDITS.md).
