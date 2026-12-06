# Siege placement in an individual AIC

`SafeSiegePlacement` is an optional boolean. `true` skips occupied attack-angle
sites, tries another point in the game's search, and prevents construction on
friendly units. A rejected harassment tent keeps the game's grid mark so the
next search can try another site, and waits before retrying. If final assault
placement fails, it restores the old reservation. The selected assault
engineers can then crew the batch's later engines; those no later engine takes
return to their attack group. A selected assault crew smaller than its
engine's native crew, or with a member the game's area test cannot connect to
the lead engineer, places no tent and goes the same way. When the game places
an assault tent but gives none of its crew the order into it, the tent is
deleted as the player's delete command deletes a building. What placement took
from stock goes back; a good with no room left in the stockpiles is lost, as
with the player's own delete. In Siege That, the game's refund restores its
siege account. The game's search then places the tent again elsewhere, at most
three times. When the game gives some of the crew that order, the tent stays.
An engineer it could not send keeps that tent's crew group; the tent is its
target only when the game set that target before turning down the walk, and
Improved Siege Engines' retry can then send it again. An assault batch takes
no more engines than free native tribe slots; when it can take every free
attack engineer, one slot stays free to rebuild their group. Before each
assault batch, idle attack engineers in another group, such as a crew group
kept from an earlier wave or a save, rejoin their group. When the group then
holds fewer engineers than the crews of the authored `SiegeEngine1..8` list
once, the next wave's reserve (`AttackPreparation: DuringAttack`) gives the
rest; the reserve keeps what is left.

While the assault runs (attack states 3–5), every tent of the current wave
short of its native crew gets engineers. Its workers and the engineers on
their way into it count. The engineers come from the attack engineer group
first, which the game uses only in the assault batch, then from the next
wave's reserve, then from attack engineers in no group. They form a crew group
as the batch's do and get the game's tent order. One group slot stays free.
Rams and siege towers need no crew after their tent; their engineers stay in
the engine. Spare attack engineers stay in their group and the game's next
assault batch takes them, as it does natively.
`false` retains
native placement. If absent, the
AI inherits the module's **Protect units at siege sites** switch
(`safeSiegePlacement`, default OFF).
Advanced siege features enable safe placement automatically. An AIC cannot
set it to `false` while enabling one of them.
Improved Siegeengines' tent spot options choose which attack-angle spots the
search offers; the occupied-site check still decides on each offered spot.

`ActualSiegeResourcePayment` is also an optional boolean. `true` checks the
configured material and gold costs after the game's site check and before
siege construction, including directly spawned defensive equipment. Missing
goods enter the game's existing
AI trade queue; construction retries at a later opportunity. The module keeps
the native debit and skips the defensive path's extra gold subtraction when
this policy is enabled. `false` retains native admission. Its module
fallback, `actualSiegeResourcePayment`, is OFF.

`CoordinatedSiegeHarassment` is an optional boolean. `true` makes mobile
catapults and fire ballistas attack a castle together from one side. Its module
fallback is OFF. `SiegeHarassMinEngines` is an optional integer from 0 to 20; it
defaults to the module fallback of 3.

- **One side per castle.** The engines attack from the compass direction
  nearest to the AI's own keep. They try the next side only when they cannot
  reach their firing places there, or when no engine has fired from it for one
  game month (800 ticks).
- **Firing engines stay.** An engine that aims or fires gets no new order, also
  when other engines are built or lost. This includes an engine that fires from
  where it was built.
- **New engines join.** While an engine fires or a group advances, new engines
  go straight to a free firing place on that side.
- **A new group waits behind the line.** Otherwise the engines wait 10
  tiles behind their firing places. When `SiegeHarassMinEngines` engines wait
  there, they all advance at once; engines already firing from that side's
  firing places count toward them.
  If the game accepts fewer advance orders, they wait again. After one game month a waiting pair may advance, or a single
  engine when it is the only one; zero or one lets a single engine go.

Firing places stand at three quarters of the shorter engine range from the
target keep, using the current native target ranges. The existing
`HarassingSiegeEnginesMax` remains the total limit; it can already exceed eight
without enlarging the eight-entry AIC composition array. These two fields are
independent of payment.
With Rebalancer's ranges applied, the catapult range is Rebalancer's. Otherwise
catapults join only while the game's own range code is unchanged.

`LargerSiegeForces` is an optional boolean, OFF by default. When true, the AI
goes through its authored main-assault `SiegeEngine1..8` list again and again
until its free attack engineers cannot crew the next engine. Each round is the
game's own batch and starts at the engine where the last round stopped.
Dying engineers and engineers already on their way into a tent do not count.
The list stops when the free attack engineers cannot crew the next engine,
when a whole round of the list gets no full crew into a tent, or when native
tribe slots run out, as in every assault batch above. This policy is separate from harassment and resource
payment. The existing `AttMaxEngineers` limits the attack engineers.

```json
{
  "SafeSiegePlacement": true,
  "ActualSiegeResourcePayment": true,
  "CoordinatedSiegeHarassment": true,
  "SiegeHarassMinEngines": 4,
  "LargerSiegeForces": true,
  "HarassingSiegeEnginesMax": 10
}
```

These fields control only an installed and enabled AIC Tactics module. Existing
`HarassingSiegeEnginesMax` and the eight siege composition entries keep their
native meanings; these fields do not add AIC slots.
