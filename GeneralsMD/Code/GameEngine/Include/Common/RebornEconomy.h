/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2026 TheSuperHackers and contributors
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

// FILE: RebornEconomy.h //////////////////////////////////////////////////////////////////////////
// GeneralsReborn @feature hajiabbasi 15/12/2026
// Days, oil, uranium and the market of the armies that the INI block RebornEconomy names.
// The logic owns all of this. The window only reads it and sends orders with the Send functions,
// which turn into network messages that every computer handles in the same logic frame.
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

#include "Common/GameCommon.h"
#include "Common/AsciiString.h"
#include "GameLogic/Damage.h"

class Player;
class ThingTemplate;

enum RebornRole
{
	REBORN_ROLE_NONE,			///< an ordinary army: uranium and the arms market only
	REBORN_ROLE_PRODUCER,	///< pumps oil and gets the share of the regulated market
	REBORN_ROLE_IMPORTER,	///< has to buy oil
};

enum RebornGoodsKind
{
	REBORN_GOODS_AIRCRAFT,
	REBORN_GOODS_HELICOPTER,
	REBORN_GOODS_TANK,
	REBORN_GOODS_DEFENSE,
	REBORN_GOODS_DRONE,

	REBORN_GOODS_KIND_COUNT
};

enum RebornHaulerKind
{
	REBORN_HAULER_TANK,
	REBORN_HAULER_PLANE,
	REBORN_HAULER_MODULE,

	REBORN_HAULER_COUNT
};

enum
{
	REBORN_MINE_COUNT = 4,
	REBORN_PRICE_HISTORY = 10,
	REBORN_BID_LOG = 4,
	REBORN_GAME_SELLER = -1,	///< player index of the game itself
};

/// an oil order: barrels for sale (the barrels are held back) or wanted (the money is held back)
struct RebornOilOrder
{
	Int id;
	Int playerIndex;
	Bool isWanted;
	Int barrels;
	Int centsPerBarrel;
};

/// goods for sale
struct RebornGoodsOrder
{
	Int id;
	Int playerIndex;	///< or REBORN_GAME_SELLER
	const ThingTemplate *thing;
	RebornGoodsKind kind;
	RebornHaulerKind hauler;
	Int price;
	Int healthPercent;
	Int deliverySeconds;
};

/// somebody wants goods of a kind and has put the money aside
struct RebornRequest
{
	Int id;
	Int playerIndex;
	RebornGoodsKind kind;
	Int price;
};

/// a truck on its way
struct RebornDelivery
{
	const ThingTemplate *thing;
	Int fromPlayer;	///< or REBORN_GAME_SELLER
	Int toPlayer;
	Int price;
	Int secondsLeft;
	Int percentDone;
	ObjectID truck;
};

/// what a player could put up for sale
struct RebornStockItem
{
	const ThingTemplate *thing;
	RebornGoodsKind kind;
	RebornHaulerKind hauler;
	Int count;
	Int basePrice;
};

struct RebornPlayerView
{
	RebornRole role;
	Int barrels, barrelCapacity;
	Int plants;						///< finished power plants
	Int plantsDry;				///< of them without oil
	Int tankers;					///< tankers on the way with oil
	Int dayGift, dayComplex, dayWells, dayAutoBuy, dayBurn;	///< barrels a day, dayBurn is positive
	Int workers, workersNeeded;															///< at the extraction complex
	Int quotaLeft;				///< barrels the game still sells today
	Bool autoBuy;
	Int sharedMoneyToday;	///< money from the share of the regulated market today
	Int uranium, uraniumCapacity;
	Int minesOwned;
	Int silosCounting;		///< silos whose countdown needs uranium
	Int silosStopped;			///< of them standing still
	Int siloDaysLeft;			///< days until the first one is ready, -1 without a silo
	Int haulers[REBORN_HAULER_COUNT], haulersFree[REBORN_HAULER_COUNT];
	Int derricksOwned, derricksTotal;								///< oil derricks of the map
	Bool canEmbargoOil, canEmbargoUranium;					///< owns all derricks, or all mines
	Int oilEmbargoBy, uraniumEmbargoBy;							///< player index of who has put this player under embargo, -1 nobody
	Int dayDerricks;																///< barrels a day from the derricks
};

struct RebornAuctionView
{
	Bool isOpen;
	Int secondsLeft;		///< to the end of the auction, or to the next one
	Int bid;
	Int bidder;					///< player index, -1 nobody yet
	Int minimumBid;			///< the next bid must be at least this
	Int logCount;
	Int logBidder[REBORN_BID_LOG], logBid[REBORN_BID_LOG];	///< newest first
	Int historyCount;
	Int history[REBORN_PRICE_HISTORY];											///< final prices, oldest first
};

// ---- logic, called by the game -----------------------------------------------------------------
void RebornEconomyReset();					///< new game or back to the menu
void RebornEconomyStart();					///< map and players are there: place the wells, give the start stock
void RebornEconomyUpdate();					///< once in every logic frame

// ---- reading for the window and for other rules ------------------------------------------------
Bool RebornEconomyIsActive();				///< one of the two special armies plays in this match
Int RebornDay();										///< from 1
Int RebornDayFrame();								///< logic frames since the start of the day
Int RebornDayFrames();							///< logic frames in a day
Int RebornOilPrice( Int day );			///< dollars for 500 barrels
Bool RebornGetPlayer( Int playerIndex, RebornPlayerView *view );
Int RebornGetOilOrders( const RebornOilOrder **first );					///< returns how many
Int RebornGetGoods( const RebornGoodsOrder **first );
Int RebornGetRequests( const RebornRequest **first );
Int RebornGetDeliveries( const RebornDelivery **first );
Int RebornGetStock( Int playerIndex, RebornStockItem *items, Int maxItems );
Int RebornRegulatedGoodsLeft( const ThingTemplate **thing, Int *price );	///< aircraft the game itself still sells
void RebornGetAuction( RebornAuctionView *view );
Int RebornMineOwner( Int mine );		///< player index or -1, order: north west, north east, south west, south east
Bool RebornMinePosition( Int mine, Coord3D *pos );
Bool RebornWellPosition( Coord3D *pos, Int *ownerIndex );
Bool RebornIsEmbargoOn( Int playerIndex, Bool uranium );	///< does this player's own embargo run

// ---- orders of the local player (network messages) ---------------------------------------------
void RebornSendBuyOil( Int barrels );												///< from the game, 100 to 500
void RebornSendSellOil( Int barrels );											///< to the game
void RebornSendAutoBuy( Bool on );
void RebornSendOilOrder( Bool isWanted, Int barrels, Int centsPerBarrel );
void RebornSendTakeOilOrder( Int id );											///< accept somebody's order, or take back an own one
void RebornSendSellGoods( const ThingTemplate *thing, Int price );
void RebornSendBuyGoods( Int id );													///< buy, or take back an own one
void RebornSendBuyRegulatedGoods();
void RebornSendRequest( RebornGoodsKind kind, Int price );
void RebornSendFillRequest( Int id, const ThingTemplate *thing );	///< deliver what is wanted, or take back an own one (thing null)
void RebornSendBid( Int amount );
void RebornSendEmbargo( Bool uranium, Bool on );

// ---- systems that the INI block switches on and off (added 15/12/2026 11:45) -------------------
// Every system has a key "<Name>Enabled = Yes/No" in the block RebornEconomy (missing key = Yes). With all of them
// off the economy is not active at all and the game behaves as without the block.
enum RebornSystem
{
	REBORN_SYSTEM_OIL,					///< OilEnabled: stores, power plants that need oil, tankers, gift, complex, well
	REBORN_SYSTEM_BITCOIN,			///< BitcoinEnabled: money of the DayIncome buildings
	REBORN_SYSTEM_OIL_MARKET,		///< OilMarketEnabled: oil from and to the game, offers between players, shares, auto-buy
	REBORN_SYSTEM_URANIUM,			///< UraniumEnabled: mines, silos that need uranium, the auction
	REBORN_SYSTEM_ARMS_MARKET,	///< ArmsMarketEnabled: goods, requests, regulated aircraft, transport trucks
	REBORN_SYSTEM_EMBARGO,			///< EmbargoEnabled: the maps' derricks give barrels to the new sides, embargoes
	REBORN_SYSTEM_PEOPLE,				///< PeopleEnabled: people round the palace (off: every complex counts as fully staffed)
	REBORN_SYSTEM_DAY_NIGHT,		///< DayNightEnabled: the look of the day (window only)
	REBORN_SYSTEM_PALACE,				///< PalaceRuleEnabled: palace lost = defeated
	REBORN_SYSTEM_HIDDEN,				///< HiddenEnabled: buildings that detectors do not find
	REBORN_SYSTEM_SILO_BLAST,		///< SiloBlastEnabled: a destroyed nuke silo blows up its base
	REBORN_SYSTEM_UNIT_RULES,		///< UnitRulesEnabled: ambush mode, leash of cheap drones, gather limit

	REBORN_SYSTEM_COUNT
};

Bool RebornIsSystemOn( Int system );	///< the economy is active in this match and this system is switched on
// GeneralsReborn @feature hajiabbasi 15/12/2026 parts of the interface that the INI block switches off. They change no rule, so they
// do not count as systems: keys MarketWindowEnabled and StatusStripEnabled (missing key = Yes).
enum RebornUiPart
{
	REBORN_UI_MARKET_WINDOW,		///< the market window, its key and its button in the strip
	REBORN_UI_STATUS_STRIP,			///< the line of barrels, power, uranium and day at the top of the screen

	REBORN_UI_PART_COUNT
};

Bool RebornIsUiPartOn( Int part );	///< the economy is active in this match and this part is switched on
