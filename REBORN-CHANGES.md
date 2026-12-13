# Changes in this fork

This branch is [TheSuperHackers/GeneralsGameCode](https://github.com/TheSuperHackers/GeneralsGameCode)
at commit `4a9f7065` (13 December 2026) with three additions for Zero Hour. The license is the one of
the original project (GPL v3, see `LICENSE.md`). Every change in the source is marked with `GeneralsReborn`.

- **AI Builds Nukes**: an option in the Skirmish and LAN game screens, next to "Limit Superweapons". It is
  sent to the other players as superweapon restriction 99. The scripts of the computer players read it
  from the flag `NukeModeOption`. Without a script file that uses this flag the option does nothing.
- **Cash for allies**: the message `MSG_GIVE_CASH_TO_ALLY` moves money from the sender to an allied player
  on all computers in the same logic frame.
- **Commander board**: a small window at the top of a running game. It names the player with the highest
  score and opens to a ranking of all players with the buttons to send cash (key F11,
  `TOGGLE_COMMANDER_BOARD` in CommandMap.ini).

Everyone in a LAN game needs the same build with the same script files. The host refuses other players with
the message about different versions (the retail check is off in Zero Hour builds of the original project).
