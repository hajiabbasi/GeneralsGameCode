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

Everyone in a LAN game needs the same build with the same AI files. The host refuses other players with
the message about different versions (the retail check is off in Zero Hour builds of the original project).

## Market window, strip and day look (branch `reborn/commanders-ui`)
- **Market** (`GameClient/MarketWindow.cpp`, key F10, `TOGGLE_MARKET_WINDOW`): oil, war gear and uranium of the economy in
  `Common/RebornEconomy.h`, drawn in code, Persian (right to left) or English, chosen in the window and kept in
  Options.ini as `MarketLanguage`. Escape closes it. Orders go out only through the `RebornSend*` functions.
- **Strip** at the top right: barrels, days of power, uranium, the day and the market button; warnings when the oil is
  out or a superweapon stands still.
- **Day look** (`GameClient/DayLook.cpp`): morning, noon, evening and night as one color that the picture of the world
  is multiplied with, and rain (snow on snowy maps) on some days; only drawn, never in the logic. `DayAndRain` in Options.ini.
- **Smooth drawing** (`W3DDisplaySmooth.cpp`): shapes with soft edges and text that Windows draws as a whole line,
  so Persian letters join and mixed directions are right with any font. A mod can add fonts as `Data\Fonts\MarketFont1-4.ttf`.
- **Switches** in the block `RebornEconomy`: `MarketWindowEnabled` and `StatusStripEnabled` (interface only, missing = Yes);
  the day look follows `DayNightEnabled`. Tabs, strip items and warnings show only for systems that are on. Without the
  block, or in a match without the two sides, nothing of this is drawn.
