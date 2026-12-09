# Storage maximums

In the native game an AI sells a good once its stock passes the AIC maximum for its kind: `MaxWood`, `MaxStone`, `MaxFood`, `MaxBeer`, `MaxEquipment` for every weapon and armour, and `MaxResourceOther` for hops, iron, pitch and flour. These per-character AIC fields give one AI its own maximum for single goods. There is no module setting.

| AIC field | Values | Absent | Effect |
| --- | --- | --- | --- |
| `MaxHops` | 0–2147483647 | `MaxResourceOther` | Most hops this AI keeps before it sells the rest. |
| `MaxIron` | 0–2147483647 | `MaxResourceOther` | Most iron this AI keeps before it sells the rest. |
| `MaxPitch` | 0–2147483647 | `MaxResourceOther` | Most pitch this AI keeps before it sells the rest. |
| `MaxBows` | 0–2147483647 | `MaxEquipment` | Most bows this AI keeps before it sells the rest. |
| `MaxCrossbows` | 0–2147483647 | `MaxEquipment` | Most crossbows this AI keeps before it sells the rest. |
| `MaxSpears` | 0–2147483647 | `MaxEquipment` | Most spears this AI keeps before it sells the rest. |
| `MaxPikes` | 0–2147483647 | `MaxEquipment` | Most pikes this AI keeps before it sells the rest. |
| `MaxMaces` | 0–2147483647 | `MaxEquipment` | Most maces this AI keeps before it sells the rest. |
| `MaxSwords` | 0–2147483647 | `MaxEquipment` | Most swords this AI keeps before it sells the rest. |
| `MaxLeatherArmor` | 0–2147483647 | `MaxEquipment` | Most leather armour this AI keeps before it sells the rest. |
| `MaxMetalArmor` | 0–2147483647 | `MaxEquipment` | Most metal armour this AI keeps before it sells the rest. |

An absent field keeps the native AIC field for that good, so an AI without these fields sells as in the game. Flour always uses `MaxResourceOther`. Values are validated when the AIC is loaded; an invalid value rejects the whole update.

Only the maximum changes; the rest of the game's selling stays. Normally `MaxResourceVariance` and what the AI still wants to acquire are added to it. A nervous AI short of gold sells all its hops, iron and pitch and keeps up to 10000 of each weapon and armour. Below `CriticalPopularity` it keeps a quarter of the maximum and `MaxResourceVariance` of hops, iron and pitch and sells all its weapons and armour. Goods in its `SellResource` list are always sold.

With ally goods on, an ally gives this AI no more of a good than it can store before selling, by the same maximums.

## Example

An AI that sells bows above 40 and armour above 10:

```json
"MaxBows": 40,
"MaxLeatherArmor": 10,
"MaxMetalArmor": 10
```

## Saves, replays and multiplayer

- **Saves.** The values come from the AIC and keep no saved state. A save loads with changed, added or removed values, and the next sale follows them. These fields never make a save require AIC Tactics.
- **Replays and multiplayer.** All peers must use the same values: they are part of AIC Tactics' multiplayer admission check.

## Compatibility

- **Native site.** AIC Tactics patches `sellExcessGoods` where the AIC maximum of a good has been picked. The site is verified unchanged before it is patched; if another module already changed it, the storage maximums stay off with an error.
