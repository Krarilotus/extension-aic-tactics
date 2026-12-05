# Attack behaviour examples

These fragments are documentation and test fixtures, not presets. Merge one into
the `aic` object of a copied personality whose `AttUnitPatrol` names a troop
type and whose `AttUnitPatrolMax` is at least 16. Fields you leave out use the
module settings in Customizations.

| File | What a player should see |
| --- | --- |
| `two-patrols.json` | Both attack patrol groups circle the target castle the same way, on opposite sides. |
| `route-patrols.json` | One patrol circles the target castle one way, the other the other way. |
| `native-patrol.json` | The game's own order: the second group waits at its staging point. |

Named combinations for an AI pack belong in that pack's own files.
