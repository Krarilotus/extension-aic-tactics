# AIC Tactics

AIC Tactics gives the AI lords of Stronghold Crusader and Crusader Extreme optional tactics on top of their AI personalities:

- **Recruitment:** shares for defence, raids, sorties and the main army, and a defender mix that follows the personality's roster.
- **Opponents and raids:** how an AI picks whom to attack, when it strikes back, and which buildings its raids go for.
- **Lord hunt:** an AI attacks the castle where a human lord hides, not only the lord's empty home.
- **Attack patrols:** every patrol group joins the assault, on its own route or split into more groups.
- **Ally support:** AI allies send troops to an ally under attack and share supplies and gold.
- **Sieges:** escorts for siege engines, crews for siege towers, larger siege forces and catapults and fire ballistas that harass together.
- **Fixes:** correct engineer counting, safe siege placement and paying the real cost of siege engines.

Each tactic keeps the game's behaviour until an AI file or a preset turns it on.

## Who it is for

Players get AIC Tactics through AI packs and presets that use it. The main choices are in the launcher under **Customisations → AI → Improvements**, in the groups *Attacks and raids*, *Siege crews and equipment* and *Allies and outposts*. They set the default for every AI; an AI personality can set its own values.

AI authors add the tactic fields to a personality's AIC. These guides explain the fields and their defaults:

- [Recruitment](docs/recruitment-configuration.md) and [example fragments](examples/README.md)
- [Attack patrols and siege defence](docs/configuration-attacks.md)
- [Siege](docs/configuration-siege.md) and [siege tower crews](docs/siege-tower-crew.md)
- [Engineer counting](docs/configuration-engineers.md)
- [Lord hunt](docs/configuration-lord-hunt.md)
- [Ally help](docs/configuration-allies.md)
- [Storage maximums](docs/configuration-economy.md)
- [JSON schema](schema/aic-tactics.schema.json) for editors and validation

## Vanilla and Recommended

Two plugins in this repository form the AIC Tactics family in the launcher:
`aic-tactics-recommended` (offered first) switches on safe siege placement, real siege
engine costs, raid retargeting, ford crossing, defence distances, patrol routes, the siege
defence escort, siege defence troops on siege towers, coordinated siege harassment,
following a hiding human lord and ally troop relief.
`aic-tactics-vanilla` keeps every tactic at the game's behaviour.

## Requirements

- Stronghold Crusader or Crusader Extreme 1.41 with UCP 3.0.8 or newer
- AIC Loader 1.1.10, Map Extensions 1.2.2, UCP2 Legacy 2.15.1, Protocol 1.1.10 and Chat 1.0.0, or newer compatible versions

## License

AIC Tactics is licensed under [GPL-3.0-only](LICENSE). Required modules keep their own licenses.
