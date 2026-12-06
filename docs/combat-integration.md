# Combat policy integration

Source implementation on `feat/combat-integration`; built with MSVC2005 SP1
with warnings treated as errors. Component and native-layout checks pass; this
integration has not yet been accepted in a running game.

## Ownership and activation

The native 1.41 AI scheduler, recruitment/acquisition functions, unit/group pools,
wave writer, commands, path-area graph and RNG remain the execution owners.
The module stores additional configuration outside the fixed 676-byte native AIC
record. Runtime state belongs to player slots, so repeated Wolf/Saladin characters
have independent targets, reserves, incidents and raid groups.

Omitted fields retain their authored values during partial updates. Whole-AI reset
restores defaults. New policies can change only before the first simulation tick
in a fresh process; live conversion of deployed groups is unsupported. Original
fields remain readable and writable through AIC Loader, without altering their
meaning or disabling an opted-in policy.

| Control | Default | Effective behavior / precedence |
| --- | --- | --- |
| `AttackTargetPolicy` | `Inherit` | Reuse `TargetChoice`; explicit policies choose one opponent per attack. `{Choice: ..., UntilDefeated: true}` keeps it across attacks. `LastAggressor` falls back to `TargetChoice` without a valid incident. |
| `AttackTargetCommitment` | `Default` | Compatibility field for earlier packs. `DuringAttack` still keeps the deployed target fixed. New packs put duration in `AttackTargetPolicy`. |
| `AttackPreparation` | `Native` | `DuringAttack` permits one reserve using the existing next-wave requirement; it also keeps the deployed target fixed. It does not change opponent ranking, raid policy or recruitment weights. |
| `AttackActivation` | `Immediate` | `AfterProvocation` blocks offensive armies and raids until a qualifying incident; awakening lasts for the match. Defense and protective sorties continue. |
| `RaidTargetPolicy` | `Native` | New policies use the existing total raid budget, roster and retarget interval. `RandomNearby` draws a reachable building, then clears nearby buildings. `RaidFocus` works with `Opportunistic` or `RandomNearby`. |

The defaults are the game's own behaviour. With `RaidTargetPolicy: Native` the
other raid fields have no effect and accept only their defaults (`RaidGroupCount` 1,
`RaidMinGroupSize` 4, `RaidFocus` `Any`, `RaidRiskTolerance` `Medium`,
`RaidEnemyScope` `PrimeTarget`). Unused `ProvocationRules` accept only their
defaults (`ThreatPower` 100, `CombatTicks` 200, `LossPower` 100, `WindowTicks` 800),
also beside `AttackTargetPolicy.Provocation`. `AttackTargetCommitment: Default` is
accepted beside a combined `AttackTargetPolicy`.

An attack order from an ally that the AI accepted (the game's own request
and its tests) comes before the policy, a commitment and Lord Hunt's castle
choice while it stands: the game's selection applies it, the next attack is
committed to the ordered opponent, and a rally or assault on another castle is
planned again for the ordered one. A cancelled order, or one whose asker
died, lets the attack under way finish; a dead opponent ends it through the
native cleanup. With `UntilDefeated` the ordered opponent becomes the
commitment. Help requests keep their own path.

`Default` remains the authored commitment when preparation resolves it to
`PerAttack`. Switching preparation back to `Native` therefore restores the old
commitment unless another new target policy or explicit commitment is present.

## Main army and reserve

```mermaid
stateDiagram-v2
    [*] --> Assembly
    Assembly --> Deployed: native readiness and committed target
    Deployed --> Deployed: recruit one separate reserve
    Deployed --> Returning: native cleanup issues return orders
    Returning --> Assembly: native state 9 completes
```

The original wave writer at `0x4CDE60` increments the wave once, at launch, and
computes the next size adjustment. Reserve size is `AttForceBase` plus that
adjustment, bounded by the resolved native unit pool (2,500 in Crusader;
10,000 in Extreme). Engineers retain their separate
native quota. Native/Legacy growth and caps are not reimplemented or applied twice.
The original weak-opponent discount is retained except for `Random + PerAttack`:
that combination waits for the full computed requirement and draws its opponent
only after readiness, so a provisional native opponent cannot discount a random wave.

Reserve recruitment temporarily supplies its own 22 group references, counts and
roster cursor to the original recruitment call, then restores the deployed values.
The recruitment call keeps the native caller's registers: EDI holds the player.
When no open attack subrole can be hired for the reserve, it hires from the main
roster within the same role and total limits; missing equipment is still requested.
Both sets of groups are ordinary native tribes allocated within the player's
existing partition. Native membership operations maintain unit IDs/UIDs, group
sizes, bitsets and movement speeds. The reserve is excluded from active-army
counters and protected from the native tunneler reassignment helper; the native
engineer helpers already exclude grouped engineers.

At handover, transfer at most 16 units and inspect at most 64 membership words per
AI update. Survivors keep their groups; the reserve fills available role/size
capacity. Surplus troops remain in the reserve. No unit is despawned for bookkeeping.
With a siege placement policy, the current wave's siege comes first: its
assault batch and its tents short of their crew take reserve engineers
([siege placement](configuration-siege.md)); the reserve keeps the rest.
Group limits are the existing slot capacities: patrol 2, backup 3, siege defense 2,
main 8. Allocation failure leaves recruitment/transfer waiting.

Native phase 6 can write phase 0 and still issue attack commands. That transition
does not finish an extended attack. Failed rally uses native cleanup. If its return
destination is missing, existing campfire movement handles the bounded active group
list; without a return destination, cleanup remains pending. A timeout alone cannot
release a still-deployed target.

## Opponents and incidents

Population uses the native civilian counter. Military headcount includes tunnelers,
engineers, laddermen, monks, European and Arabian soldiers; it excludes the lord,
workers and siege engines. Combat power uses the existing native estimate, refreshed
on its normal 64-tick schedule, with no distance term. Equal scores use player ID.
Eligibility validates diplomacy, a live lord and its UID, including human enemies.
The existing unit census supplies the lord/headcount cache; no per-opponent unit scan.

Random uses the native synchronized RNG and the existing unbiased bounded draw.
`PerAttack` draws only at admitted launch. `UntilDefeated` initializes after the first
complete unit census and only redraws when its opponent becomes invalid. Save/load
restores the selection and pending lifecycle event.

Confirmed native unit, projectile/entity and fire damage supplies attribution.
Unknown, environmental, self and allied damage cannot qualify. The shared rules are:

| Field | Default | Range / meaning |
| --- | --- | --- |
| `ThreatPower` | 100 | 1–100000 native combat-value points near the defending keep. |
| `CombatTicks` | 200 | 1–`WindowTicks`; qualifying home combat duration. |
| `LossPower` | 100 | 1–100000 native combat-value points in military deaths caused by that opponent. |
| `WindowTicks` | 800 | 32–9600, multiple of 32. One game month is 800 ticks. |

The defended home area is a 32-tile radius around the native keep entry. Actual
hostile damage must continue there with gaps no longer than one quarter of
`CombatTicks` (minimum one tick). Building loss and peaceful presence do not count.
Hostile lord damage is an immediate emergency trigger. Military losses anywhere
can qualify, using 32 fixed time buckets. The oldest partial bucket is discarded:
losses are never admitted beyond the window, but up to `WindowTicks / 32 - 1` ticks
at its oldest edge can be omitted. Continuing incidents keep their original
qualification time; a gap longer than the window starts a new incident.
`HomeUnderThreat` remains true for one window after qualifying home combat.

These numerical defaults require the outstanding balance fixtures; they are not
claimed as calibrated from completed live matches.

## Split raids

`RaidGroupCount` is 1–4 (default 1); `RaidMinGroupSize` is 1–256 (default 4).
Groups take native role-2 troops from the six existing raid staging groups.
They never borrow defenders, assault troops or reserve troops. A new group
forms around a combatant; utility units join groups that already have one.

The native raid update runs on every AI update and keeps its timer, countdown,
slot checks, gathering and target bookkeeping. The native raid census keeps
counting every raider, those in split groups included, and native recruiting
stops at the raid maximum against it; recruitment and the strength class read
it unchanged. A lowered maximum only stops native recruiting until losses bring
the census under it; existing raiders keep their roles. At the idle check
before a raid slot group's target choice (or, for the two moving slots, before
their raid move), a busy slot keeps its native order. An idle slot is released when the census is at the
raid maximum, the raid troops at home (the census without the split groups)
reach two thirds of it, and the idle slots at their release check can form at
least one new group: up to `RaidGroupCount` groups together with the groups
still out, while free group records last, each with a combatant and
`RaidMinGroupSize` troops (or the raid maximum, if smaller).
Otherwise the slots keep gathering at home. A released slot gets no native
target, order, move or countdown; all its troops form the new groups, also
above a lowered maximum, the combatants of every released slot first, then the
other troops, the smallest group first. Troops without a group stay in their slot at home. New groups
wait for the next native census before they select their first targets.
Groups that are out are never refilled. A slot that was raiding natively when
the policy took over is taken over at its next release check once its activity
check is clear, even while its troops still fight; a held slot finishes its
fight at the gathering point.

A group raids until it is destroyed. A lost target is replaced at the group's
next decision. When its target cannot be reached, the group searches all its
candidates over its next decisions and keeps its current order meanwhile; the
first reachable candidate becomes its target. After two searches in a row
without one, the group goes home and searches again at its next decision. When every
candidate is too exposed or taken by another group, the group keeps its current
order and decides again later. When its scope has no raidable building left, a
group goes home and its troops join the native raid slots, at most 16 per AI
update.

Each group reserves one building ID/UID. Other groups skip it; excess groups wait
when no distinct safe target is available. Invalid/reused buildings, allies and
retiring groups release reservations.

Selection reads at most seven native 100-building lists and ranks up to 800 candidates.
One group receives at most two native area-path checks per AI update; within one
decision a candidate in an area that already failed fails without another check. Round-robin
decisions and saved pending flags service every group after `RaidRetargetDelay`;
no competing clock is added. Group state 3 is pending deletion and cannot receive troops.

Candidates are economic/service buildings in these explicit categories:

| Focus | Native building types |
| --- | --- |
| Food | Hunter, bakery, granary, wheat farm, apple orchard, dairy farm, mill (7,17,19,30,32,33,34). |
| Industry | Woodcutter, ox tether, iron mine, pitch rig, fletcher, blacksmith, poleturner, armourer, tanner, brewery, quarry, quarry stockpile, hops farm (3–6,12–16,18,20,21,31). |
| Other / Any | Hovel, mercenary post, barracks, stockpile, armoury, inn, apothecary, engineers/tunnelers guilds, marketplace, well, oil smelter, stable, chapel, church, cathedral (1,8–11,22–28,35–38). |

`NearestReachable` ranks by Chebyshev distance × 16 after eligibility/risk filters.
`Opportunistic` subtracts 128 for the selected Food/Industry category, or at most
128 for HighValue, then adds an exposure penalty of 0–128. Thus focus can offset
at most eight tiles of distance before exposure, rather than dominating distance.
HighValue is native static building wood/stone/iron/pitch cost converted using the
native one-unit buy prices, plus its gold cost, clamped to 512 and divided by four.
No current stocks, income forecasts or new price engine are involved.

Risk uses the surrounding 3×3 cells of a 16-tile grid, filled during the game's
existing censuses. Danger is hostile mobile combat power plus 25 per nearby static
defense. Static defenses deal damage: killing pits, pitch ditches, tower engines
and each dog in a war dog cage. Gatehouses and towers do not count by themselves;
troops standing up on an intact one count twice. The game gives cage dogs no combat value,
so each caged dog uses the static-defense weight; a full cage counts 100.
Low permits danger up to one quarter of group power and excludes static defenses;
Medium permits one half; High permits twice its power. High still requires native
path access. Distance or economic value alone cannot admit an inaccessible castle
interior. Prices and cell risk are cached within one decision, not across changing
simulation state. Preset weights and maximum group count still need measured fixtures.

## Native raid retargeting

The hidden module switch `raidRetarget` (default off) acts on AIs that raid
natively, at the ordinary raid slots' building choice (180, 183 to 185). The
game's choice stays when the group can walk to it, using the native area test
of the moving raid slots. Otherwise the raid opponent's other raidable buildings
(the categories above) are tested in list order, two per decision, and the
search continues at the slot's next decision; the game's choice keeps its order
meanwhile. After two searches in a row without a reachable building the group
goes to its campfire and the raid has no building, as when the game finds none.
Fighting groups and groups that keep their target are not touched.

## Main attack approach distances

Attack state 1 rallies the main army at the first reachable tile on a contour
of the game's distance fill round the target castle (50, 70 or 98 tiles). Two
hidden module switches (default off) and the per-character fields
`AICTactics_CrossFords` and `AICTactics_DefenceDistances` change what that fill
measures; the game's contour, scoring, formation and later phases stay as they
are.

- `crossFords`: the fill steps over a river tile where a walking link of the
  path map (`PathLinkageLayer`) crosses the tile's corner with a ford at one
  end, as units cross diagonal fords. Sea, map edge and other river tiles still
  stop it. This applies to every caller of the fill: the approach plan and the
  later attack states, each castle's distance extent and the attack lists.
  Each fill follows the player it measures for: the AI for its approach and
  attack lists, the owner for a castle's extent. The game's shared zone layer
  is measured for player 1. A player without an AIC character uses the module
  switch.
- `defenceDistances`: in the approach plan of the attacking AI only, the fill
  also starts from the target's dangerous defence patterns. A pattern is the
  walls, gatehouses, gates and towers connected to a tile where the target's
  ranged troops stand up on them, with those troops' native combat value
  summed. Troops up on defences count four times their ground value in a
  ranged fight, so a pattern is dangerous unless a quarter of the ranged combat
  value of the AI's attack troops (roles 10 to 20) exceeds its sum. Tower
  engines and ground troops do not count. The castle zone gets its values back
  after the fill.

Per plan this is one pass over the unit records, a flood over the defence
tiles connected to the troops found (at most 8,192) and up to four link tests
for each river tile the fill reaches. Nothing is saved.

## Save, replay and performance gates

Configuration ABI is 352 bytes per character. State format 19 includes native AIC
configuration, census snapshots, incidents, commitments,
reserve/raid identities and scheduler cursors. Map Extensions has every field
checked before any module restores; a save that fails the check is refused.

Formats 14 to 17 (AIC Tactics up to 0.0.31) are upgraded on load, one format at a
time: format 14 gains each ally record's relief size, format 15 each lord hunt's
shelter tick and host (an attack that had turned back from a hiding castle checks
the hiding again), format 16 an empty patrol route for native slot 15 and the
leader position in place of the best distance, and format 17 (AIC Tactics 0.0.29
to 0.0.31) loads as it is; the spare word of each raid record is restored as 0.
Format 18 is refused; this holds only if no released build wrote it, which is still
being checked. The 64-character package
fingerprint after the header of earlier saves is dropped. The reader takes the
identity's size from the format, not from the current settings.

A save made with other AIC settings loads with all its records; each owner applies
the current settings at its next decision. The reserve of an AI that no longer
uses `DuringAttack` returns: while the army is idle, its members join the native
attack groups, at most 16 per AI update, and it keeps its groups until they are
empty. The split raid groups of an AI whose raid policy is now native return home
and join the native raid groups, one group and at most 16 troops per update. Both also return while
`AfterProvocation` holds the AI's offensive. Where the save's AIC gave a unit
type to one of the single-type attack roles (`AttUnit2`, `AttUnitPatrol`,
`AttUnitBackup`, `AttUnitEngage`, `AttUnitSiegeDef`) and the current AIC gives
it to another, the live members of that type in the old role's native groups
move at load into the new role's group that the native group selector picks,
while the new role's limit and groups have room. Without the native bindings
for this move the save still loads, with an ERROR in the log. An attack target
commitment with the target policy now off ends at the next native launch. While
AIC Tactics owns troops or a commitment, a save requires it, and loading the save
installs the combat hooks, also with every feature off. A save whose hooks fail
their check is refused before any module restores; one whose hooks fail to
install, before AIC Tactics restores its records.

Map Extensions 1.1.0 adds required-provider admission and read-only
capture; the dependent recorder change carries those entries through its existing
custom ZIP and native restore path. Recordings require their exact original
artifacts and are not upgraded.

No hashes, logging, files or dynamic allocation run in native policy callbacks.
Fixed memory/work bounds are implementation properties, **not measured speed or
replay acceptance**. Native/default equivalence, gameplay handovers, two physical
MP peers, saved continuation, offline replay/restore and controlled/full-match
performance remain required before release.
