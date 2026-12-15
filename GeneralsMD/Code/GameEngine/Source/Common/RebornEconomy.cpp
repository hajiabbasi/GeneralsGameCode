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

// FILE: RebornEconomy.cpp ////////////////////////////////////////////////////////////////////////
// GeneralsReborn @feature hajiabbasi 15/12/2026
// Days, oil, uranium, people and the market. See RebornEconomy.h for what it is and RebornRules.h for
// where the rest of the game asks it.
//
// - All names and numbers come from the INI block RebornEconomy. Without that block, or in a match
//   without one of its two sides, nothing in here does anything.
// - Everything runs in the logic, in steps of TICK_FRAMES, with whole numbers and the logic's random
//   numbers. Orders arrive as MSG_REBORN_ORDER on all computers in the same frame.
// - Amounts a day are spread evenly: a counter grows by (amount a day * TICK_FRAMES) and gives one
//   whenever it reaches the frames of a day.
///////////////////////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "Common/RebornEconomy.h"

#include "Common/AudioEventRTS.h"
#include "Common/BuildAssistant.h"
#include "Common/Energy.h"
#include "Common/FileSystem.h"
#include "Common/GameAudio.h"
#include "Common/GameEngine.h"
#include "Common/GameState.h"
#include "Common/INI.h"
#include "Common/MessageStream.h"
#include "Common/Money.h"
#include "Common/NameKeyGenerator.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/PlayerTemplate.h"
#include "Common/RandomValue.h"
#include "Common/ScoreKeeper.h"
#include "Common/SpecialPower.h"
#include "Common/Team.h"
#include "Common/ThingFactory.h"
#include "Common/ThingTemplate.h"
#include "Common/Xfer.h"

#include "GameClient/Color.h"
#include "GameClient/Drawable.h"
#include "GameClient/GameText.h"
#include "GameClient/InGameUI.h"
#include "GameClient/TerrainVisual.h"

#include "GameLogic/AI.h"
#include "GameLogic/AIPathfind.h"
#include "GameLogic/ExperienceTracker.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Locomotor.h"
#include "GameLogic/LogicRandomValue.h"
#include "GameLogic/Object.h"
#include "GameLogic/PartitionManager.h"
#include "GameLogic/RebornRules.h"
#include "GameLogic/TerrainLogic.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Module/BodyModule.h"
#include "GameLogic/Module/ContainModule.h"
#include "GameLogic/Module/CreateModule.h"
#include "GameLogic/Module/SpecialPowerModule.h"
#include "GameLogic/Module/StealthUpdate.h"
#include "GameLogic/Module/SupplyTruckAIUpdate.h"
#include "GameLogic/Module/UpdateModule.h"

#include <algorithm>
#include <map>
#include <vector>

//-------------------------------------------------------------------------------------------------
// Constants
//-------------------------------------------------------------------------------------------------

enum
{
	TICK_FRAMES = 5,
	SECOND_TICKS = LOGICFRAMES_PER_SECOND / TICK_FRAMES,
	PLACE_FRAME = 2 * TICK_FRAMES,						///< the zones of the pathfinder are ready by then

	EVERYBODY = -2,

	PRICE_BARRELS = 500,											///< the price of the INI block is for so many
	MAX_OFFERS = 8,														///< of a kind and player at the same time
	MAX_OFFER_BARRELS = 10000,
	MAX_CENTS = 100000,
	MAX_PRICE = 1000000,
	EMBARGO_PAUSE = 10 * LOGICFRAMES_PER_SECOND,	///< after an embargo ended, before its owner can start the next one

	PLANT_RESTART_BARRELS = 20,								///< a dry plant waits for so much, or it would flicker
	TANKER_MIN_ROOM = 60,											///< a tanker waits until a plant can take so much
	TANKER_MIN_LOAD = 20,
	OIL_LOW_BARRELS = 100,

	DELIVERY_TRIES = 12,											///< a truck that cannot get there unloads where it is
	LOG_FRAMES = 10 * LOGICFRAMES_PER_SECOND,
	AI_FRAMES = 5 * LOGICFRAMES_PER_SECOND,
};

static const Real NEAR_DISTANCE = 30.0f;		///< between the edges of a vehicle and a building that it serves

// What the economy knows an object template as
enum ThingFlag
{
	IS_PALACE				= 0x00000001,
	IS_STORE				= 0x00000002,
	IS_PLANT				= 0x00000004,
	IS_COMPLEX			= 0x00000008,
	IS_TANKER				= 0x00000010,
	IS_PERSON				= 0x00000020,
	IS_WELL					= 0x00000040,
	IS_MINE					= 0x00000080,
	IS_DERRICK			= 0x00000100,
	IS_HIDDEN				= 0x00000200,
	IS_SCAN_VISIBLE	= 0x00000400,
	IS_SCANNER			= 0x00000800,
	IS_AMBUSHER			= 0x00001000,
	IS_LEASHED			= 0x00002000,
	IS_GATHERER			= 0x00004000,
	IS_DAY_INCOME		= 0x00008000,
	IS_SILO					= 0x00010000,
	IS_GOODS				= 0x00020000,
	IS_LEASH_PLACE	= 0x00040000,
};

// Where money comes from and goes to, for the log
enum MoneySource
{
	MONEY_COMPLEX,
	MONEY_DAY_INCOME,
	MONEY_SHARE,						///< the producer's part of what others buy from the game
	MONEY_IMPORTER_SHARE,		///< the importer's part of what a producer sells to the game
	MONEY_OIL_SOLD,
	MONEY_OIL_BOUGHT,
	MONEY_TRADE_IN,
	MONEY_TRADE_OUT,
	MONEY_WELL,
	MONEY_GOODS_IN,
	MONEY_GOODS_OUT,
	MONEY_AUCTION,
	MONEY_SUPPLIES,
	MONEY_TANKER,						///< bought by a computer player

	MONEY_SOURCE_COUNT
};

static const char *const s_moneyNames[] =
{
	"complex",
	"bitcoin",
	"share60",
	"share40",
	"oilSold",
	"oilBought",
	"tradeIn",
	"tradeOut",
	"well",
	"goodsIn",
	"goodsOut",
	"auction",
	"supplies",
	"tanker",
};
static_assert(ARRAY_SIZE(s_moneyNames) == MONEY_SOURCE_COUNT, "Incorrect array size");

// What the owner hears and reads
enum EventType
{
	EVENT_DAY,
	EVENT_AUCTION_OPEN,
	EVENT_OUTBID,
	EVENT_AUCTION_WON,
	EVENT_OIL_LOW,
	EVENT_OIL_OUT,
	EVENT_URANIUM_OUT,
	EVENT_URANIUM_BACK,
	EVENT_STORE_LOST,
	EVENT_WELL_TAKEN,
	EVENT_WELL_LOST,
	EVENT_MINE_TAKEN,
	EVENT_MINE_LOST,
	EVENT_EMBARGO_OIL_ON,
	EVENT_EMBARGO_OIL_OFF,
	EVENT_EMBARGO_URANIUM_ON,
	EVENT_EMBARGO_URANIUM_OFF,
	EVENT_PALACE_ATTACKED,
	EVENT_PALACE_LOST,
	EVENT_OIL_SOLD,
	EVENT_OIL_BOUGHT,
	EVENT_GOODS_SOLD,
	EVENT_GOODS_PAID,
	EVENT_GOODS_COMING,
	EVENT_GOODS_ARRIVED,
	EVENT_GOODS_LOST,
	EVENT_REQUEST,
	EVENT_AMBUSH_ON,
	EVENT_AMBUSH_OFF,
	EVENT_GATHER_LIMIT,
	EVENT_REFUSED_MONEY,
	EVENT_REFUSED_ROOM,
	EVENT_REFUSED_STOCK,
	EVENT_REFUSED_QUOTA,
	EVENT_REFUSED_GONE,
	EVENT_REFUSED_TRUCK,
	EVENT_REFUSED_BID,
	EVENT_REFUSED_EMBARGO,

	EVENT_COUNT
};

enum EventArgs
{
	ARGS_NONE,
	ARGS_NUMBER,
	ARGS_NUMBERS,
	ARGS_NAME,
	ARGS_NAME_NUMBER,
};

struct EventInfo
{
	const char *name;
	EventArgs args;
	const WideChar *text;	///< when the label of the INI block does not exist
};

static const EventInfo s_events[] =
{
	{ "DAY",									ARGS_NUMBERS,			L"Day %d: 500 barrels cost $%d" },
	{ "AUCTION_OPEN",					ARGS_NUMBER,			L"Uranium auction, starting at $%d" },
	{ "OUTBID",								ARGS_NUMBER,			L"You were outbid: $%d" },
	{ "AUCTION_WON",					ARGS_NUMBER,			L"You won the uranium for $%d" },
	{ "OIL_LOW",							ARGS_NUMBER,			L"Oil is running low: %d barrels left" },
	{ "OIL_OUT",							ARGS_NONE,				L"A power plant has no oil: no power" },
	{ "URANIUM_OUT",					ARGS_NONE,				L"No uranium: the nuke stands still" },
	{ "URANIUM_BACK",					ARGS_NONE,				L"The nuke is being built again" },
	{ "STORE_LOST",						ARGS_NUMBER,			L"An oil store is lost with %d barrels" },
	{ "WELL_TAKEN",						ARGS_NONE,				L"The oil well is yours" },
	{ "WELL_LOST",						ARGS_NONE,				L"You lost the oil well" },
	{ "MINE_TAKEN",						ARGS_NONE,				L"A uranium mine is yours" },
	{ "MINE_LOST",						ARGS_NONE,				L"You lost a uranium mine" },
	{ "EMBARGO_OIL_ON",				ARGS_NAME,				L"%ls has put the oil market under embargo" },
	{ "EMBARGO_OIL_OFF",			ARGS_NONE,				L"The oil embargo is over" },
	{ "EMBARGO_URANIUM_ON",		ARGS_NAME,				L"%ls has put the uranium auction under embargo" },
	{ "EMBARGO_URANIUM_OFF",	ARGS_NONE,				L"The uranium embargo is over" },
	{ "PALACE_ATTACKED",			ARGS_NONE,				L"Your palace is under attack" },
	{ "PALACE_LOST",					ARGS_NAME,				L"The palace of %ls has fallen" },
	{ "OIL_SOLD",							ARGS_NUMBERS,			L"%d barrels sold for $%d" },
	{ "OIL_BOUGHT",						ARGS_NUMBERS,			L"%d barrels bought for $%d" },
	{ "GOODS_SOLD",						ARGS_NAME_NUMBER,	L"%ls sold: $%d on delivery" },
	{ "GOODS_PAID",						ARGS_NUMBER,			L"Delivered: you get $%d" },
	{ "GOODS_COMING",					ARGS_NAME,				L"%ls is on its way" },
	{ "GOODS_ARRIVED",				ARGS_NAME,				L"%ls has arrived" },
	{ "GOODS_LOST",						ARGS_NAME,				L"The transport with %ls was destroyed" },
	{ "REQUEST",							ARGS_NAME_NUMBER,	L"%ls wants arms for $%d" },
	{ "AMBUSH_ON",						ARGS_NONE,				L"Ambush mode on" },
	{ "AMBUSH_OFF",						ARGS_NONE,				L"Ambush mode off" },
	{ "GATHER_LIMIT",					ARGS_NUMBER,			L"Only %d workers can gather at once" },
	{ "REFUSED_MONEY",				ARGS_NONE,				L"Not enough money" },
	{ "REFUSED_ROOM",					ARGS_NONE,				L"No room left in the store" },
	{ "REFUSED_STOCK",				ARGS_NONE,				L"You do not have that much" },
	{ "REFUSED_QUOTA",				ARGS_NONE,				L"Nothing left for today" },
	{ "REFUSED_GONE",					ARGS_NONE,				L"This offer is no longer there" },
	{ "REFUSED_TRUCK",				ARGS_NONE,				L"The transport is on its way already" },
	{ "REFUSED_BID",					ARGS_NONE,				L"The bid is too low or the auction is closed" },
	{ "REFUSED_EMBARGO",			ARGS_NONE,				L"You are under embargo" },
};
static_assert(ARRAY_SIZE(s_events) == EVENT_COUNT, "Incorrect array size");

static const char *const s_goodsKindNames[] =
{
	"AIRCRAFT",
	"HELICOPTER",
	"TANK",
	"DEFENSE",
	"DRONE",

	nullptr
};
static_assert(ARRAY_SIZE(s_goodsKindNames) == REBORN_GOODS_KIND_COUNT + 1, "Incorrect array size");

static const char *const s_haulerNames[] =
{
	"TANK",
	"PLANE",
	"MODULE",

	nullptr
};
static_assert(ARRAY_SIZE(s_haulerNames) == REBORN_HAULER_COUNT + 1, "Incorrect array size");

static inline Int smaller( Int a, Int b ) { return a < b ? a : b; }
static inline Int larger( Int a, Int b ) { return a > b ? a : b; }

//-------------------------------------------------------------------------------------------------
// The INI block
//-------------------------------------------------------------------------------------------------

typedef std::vector<AsciiString> NameList;

struct SiloRule
{
	SiloRule() : damage(0), innerRadius(0.0f), radius(0.0f) {}

	AsciiString object;
	AsciiString power;
	AsciiString missile;
	Int damage;
	Real innerRadius, radius;
};

struct GoodsRule
{
	AsciiString object;
	RebornGoodsKind kind;
	RebornHaulerKind hauler;
	Int price;			///< 0 = what it costs to build
};

struct LeashRule
{
	AsciiString object;
	Real distance;
	NameList places;
};

struct GatherRule
{
	AsciiString object;
	Int limit;
	Int factor;
};

struct HitsRule
{
	AsciiString object;
	Int hits;			///< dies at this hit by another player's weapon, whatever its size
};

struct DayIncomeRule
{
	AsciiString object;
	Int money;			///< paid every period
	Int period;			///< seconds
	Int window;			///< seconds from the start of a day in which it pays, 0 = all day
};

struct EventRule
{
	AsciiString label;
	AsciiString sounds[3];	///< for everybody, the producer, the importer
};

struct EconomyRules
{
	EconomyRules();

	AsciiString producerSide, importerSide;
	Int daySeconds;

	NameList palaces, stores, plants, complexes, tankers, derricks, persons;
	AsciiString producerTanker, importerTanker;

	Int startBarrels, palaceBarrels, storeBarrels;
	Int giftBarrels, giftLateDay, giftLateBarrels;
	Int complexBarrels, complexMoney, complexWorkers;
	Int wellBarrels, derrickBarrels;
	Int plantBarrels, plantTank, tankerBarrels;

	Int priceFirstDay, priceLastDay, priceLastDayNumber;
	Int dailyQuota, quotaStep, sellBackPercent, producerShare, importerShare;
	Int embargoMinDerricks, embargoGiftPercent;

	Int personSeconds, personMax;
	AsciiString campObject;
	Real campDistance;

	std::vector<DayIncomeRule> dayIncomes;

	AsciiString wellObject, mineObject;
	Real startClearance;

	Int mineUranium, uraniumMax, siloUranium;
	Int auctionSeconds, auctionAmount, auctionStart, auctionStep, aiBidBase, aiBidCashPart;
	Int siloBlastFactor;
	std::vector<SiloRule> silos;

	NameList hiddenObjects, scanVisibles, scanObjects, ambushObjects;
	std::vector<LeashRule> leashes;
	std::vector<GatherRule> gatherers;
	std::vector<HitsRule> hitsToKill;

	std::vector<GoodsRule> goods;
	GoodsRule regulated;
	Int regulatedCount;
	AsciiString haulers[REBORN_HAULER_COUNT];
	AsciiString planePad;

	EventRule events[EVENT_COUNT];

	Bool enabled[REBORN_SYSTEM_COUNT];	///< the switches of the systems, see RebornSystem
};

EconomyRules::EconomyRules() :
	daySeconds(120),
	startBarrels(0), palaceBarrels(0), storeBarrels(0),
	giftBarrels(0), giftLateDay(0), giftLateBarrels(0),
	complexBarrels(0), complexMoney(0), complexWorkers(0),
	wellBarrels(0), derrickBarrels(0),
	plantBarrels(0), plantTank(1), tankerBarrels(1),
	priceFirstDay(0), priceLastDay(0), priceLastDayNumber(2),
	dailyQuota(0), quotaStep(100), sellBackPercent(50), producerShare(0), importerShare(0),
	embargoMinDerricks(2), embargoGiftPercent(0),
	personSeconds(10), personMax(0), campDistance(45.0f),
	startClearance(350.0f),
	mineUranium(0), uraniumMax(0), siloUranium(0),
	auctionSeconds(0), auctionAmount(0), auctionStart(0), auctionStep(1), aiBidBase(0), aiBidCashPart(1),
	siloBlastFactor(0),
	regulatedCount(0)
{
	for (Int i = 0; i < REBORN_SYSTEM_COUNT; ++i)
		enabled[i] = TRUE;

	regulated.kind = REBORN_GOODS_AIRCRAFT;
	regulated.hauler = REBORN_HAULER_PLANE;
	regulated.price = 0;
}

static EconomyRules *s_rules = nullptr;		///< null without the INI block. Lives as long as the program.

/// a system of the INI block is switched on (whether the match has the new sides is asked separately)
static inline Bool systemOn( RebornSystem system ) { return s_rules != nullptr && s_rules->enabled[system]; }

//-------------------------------------------------------------------------------------------------

static Bool isNone( const char *name ) { return stricmp(name, "NONE") == 0; }

/// names, added to the list
static void parseNames( INI *ini, void *, void *store, const void * )
{
	NameList *list = (NameList *)store;
	for (const char *token = ini->getNextTokenOrNull(); token; token = ini->getNextTokenOrNull())
	{
		if (!isNone(token))
			list->push_back(AsciiString(token));
	}
}

static void parseName( INI *ini, void *, void *store, const void * )
{
	const char *token = ini->getNextToken();
	((AsciiString *)store)->set(isNone(token) ? "" : token);
}

static void parseDayIncome( INI *ini, void *, void *store, const void * )
{
	DayIncomeRule rule;
	rule.object = ini->getNextToken();
	rule.money = INI::scanInt(ini->getNextToken());
	rule.period = larger(1, INI::scanInt(ini->getNextToken()));
	const char *window = ini->getNextTokenOrNull();
	rule.window = window ? larger(0, INI::scanInt(window)) : 0;
	((std::vector<DayIncomeRule> *)store)->push_back(rule);
}

static void parseLeash( INI *ini, void *, void *store, const void * )
{
	LeashRule rule;
	rule.object = ini->getNextToken();
	rule.distance = INI::scanReal(ini->getNextToken());
	parseNames(ini, nullptr, &rule.places, nullptr);
	((std::vector<LeashRule> *)store)->push_back(rule);
}

static void parseHits( INI *ini, void *, void *store, const void * )
{
	HitsRule rule;
	rule.object = ini->getNextToken();
	rule.hits = larger(1, INI::scanInt(ini->getNextToken()));
	((std::vector<HitsRule> *)store)->push_back(rule);
}

static void parseGather( INI *ini, void *, void *store, const void * )
{
	GatherRule rule;
	rule.object = ini->getNextToken();
	rule.limit = INI::scanInt(ini->getNextToken());
	const char *factor = ini->getNextTokenOrNull();
	rule.factor = factor ? INI::scanInt(factor) : 1;
	((std::vector<GatherRule> *)store)->push_back(rule);
}

static void parseGoodsRule( INI *ini, GoodsRule *rule )
{
	rule->object = ini->getNextToken();
	rule->kind = (RebornGoodsKind)INI::scanIndexList(ini->getNextToken(), s_goodsKindNames);
	rule->hauler = (RebornHaulerKind)INI::scanIndexList(ini->getNextToken(), s_haulerNames);
	const char *price = ini->getNextTokenOrNull();
	rule->price = price ? INI::scanInt(price) : 0;
}

static void parseGoods( INI *ini, void *, void *store, const void * )
{
	GoodsRule rule;
	parseGoodsRule(ini, &rule);
	((std::vector<GoodsRule> *)store)->push_back(rule);
}

static void parseRegulatedGoods( INI *ini, void *instance, void *, const void * )
{
	EconomyRules *rules = (EconomyRules *)instance;
	parseGoodsRule(ini, &rules->regulated);
	rules->regulatedCount = INI::scanInt(ini->getNextToken());
}

static void parseSilo( INI *ini, void *, void *store, const void * )
{
	static const FieldParse fields[] =
	{
		{ "SpecialPower",	parseName,			nullptr, offsetof( SiloRule, power ) },
		{ "Missile",			parseName,			nullptr, offsetof( SiloRule, missile ) },
		{ "Damage",				INI::parseInt,	nullptr, offsetof( SiloRule, damage ) },
		{ "InnerRadius",	INI::parseReal,	nullptr, offsetof( SiloRule, innerRadius ) },
		{ "Radius",				INI::parseReal,	nullptr, offsetof( SiloRule, radius ) },
		{ nullptr, nullptr, nullptr, 0 }
	};

	SiloRule rule;
	rule.object = ini->getNextToken();
	ini->initFromINI(&rule, fields);
	((std::vector<SiloRule> *)store)->push_back(rule);
}

static void parseEvent( INI *ini, void *, void *store, const void * )
{
	EventRule *events = (EventRule *)store;
	const char *name = ini->getNextToken();
	Int event = 0;
	while (event < EVENT_COUNT && stricmp(s_events[event].name, name) != 0)
		++event;
	if (event == EVENT_COUNT)
	{
		DEBUG_CRASH(("RebornEconomy: unknown event '%s'", name));
		throw INI_INVALID_DATA;
	}

	EventRule &rule = events[event];
	const char *token = ini->getNextToken();
	rule.label.set(isNone(token) ? "" : token);
	for (Int i = 0; i < ARRAY_SIZE(rule.sounds); ++i)
	{
		token = ini->getNextTokenOrNull();
		if (token == nullptr)
			break;
		rule.sounds[i].set(isNone(token) ? "" : token);
	}
}

#define RULE(name, parser, field) { name, parser, nullptr, offsetof( EconomyRules, field ) }

void parseRebornEconomyBlock( INI *ini )
{
	static const FieldParse fields[] =
	{
		RULE( "ProducerSide",				parseName,				producerSide ),
		RULE( "ImporterSide",				parseName,				importerSide ),
		RULE( "DaySeconds",					INI::parseInt,		daySeconds ),

		RULE( "Palace",							parseNames,				palaces ),
		RULE( "OilStore",						parseNames,				stores ),
		RULE( "PowerPlant",					parseNames,				plants ),
		RULE( "OilComplex",					parseNames,				complexes ),
		RULE( "Tanker",							parseNames,				tankers ),
		RULE( "ProducerTanker",			parseName,				producerTanker ),
		RULE( "ImporterTanker",			parseName,				importerTanker ),

		RULE( "StartBarrels",				INI::parseInt,		startBarrels ),
		RULE( "PalaceBarrels",			INI::parseInt,		palaceBarrels ),
		RULE( "StoreBarrels",				INI::parseInt,		storeBarrels ),
		RULE( "GiftBarrels",				INI::parseInt,		giftBarrels ),
		RULE( "GiftLateDay",				INI::parseInt,		giftLateDay ),
		RULE( "GiftLateBarrels",		INI::parseInt,		giftLateBarrels ),
		RULE( "ComplexBarrels",			INI::parseInt,		complexBarrels ),
		RULE( "ComplexMoney",				INI::parseInt,		complexMoney ),
		RULE( "ComplexWorkers",			INI::parseInt,		complexWorkers ),
		RULE( "WellBarrels",				INI::parseInt,		wellBarrels ),
		RULE( "Derrick",						parseNames,				derricks ),
		RULE( "DerrickBarrels",			INI::parseInt,		derrickBarrels ),
		RULE( "PlantBarrels",				INI::parseInt,		plantBarrels ),
		RULE( "PlantTank",					INI::parseInt,		plantTank ),
		RULE( "TankerBarrels",			INI::parseInt,		tankerBarrels ),

		RULE( "PriceFirstDay",			INI::parseInt,		priceFirstDay ),
		RULE( "PriceLastDay",				INI::parseInt,		priceLastDay ),
		RULE( "PriceLastDayNumber",	INI::parseInt,		priceLastDayNumber ),
		RULE( "DailyQuota",					INI::parseInt,		dailyQuota ),
		RULE( "QuotaStep",					INI::parseInt,		quotaStep ),
		RULE( "SellBackPercent",		INI::parseInt,		sellBackPercent ),
		RULE( "ProducerShare",			INI::parseInt,		producerShare ),
		RULE( "ImporterShare",			INI::parseInt,		importerShare ),
		RULE( "EmbargoMinDerricks",	INI::parseInt,		embargoMinDerricks ),
		RULE( "EmbargoGiftPercent",	INI::parseInt,		embargoGiftPercent ),

		RULE( "PersonObject",				parseNames,				persons ),
		RULE( "PersonSeconds",			INI::parseInt,		personSeconds ),
		RULE( "PersonMax",					INI::parseInt,		personMax ),
		RULE( "CampObject",					parseName,				campObject ),
		RULE( "CampDistance",				INI::parseReal,		campDistance ),

		RULE( "DayIncome",					parseDayIncome,		dayIncomes ),

		RULE( "WellObject",					parseName,				wellObject ),
		RULE( "MineObject",					parseName,				mineObject ),
		RULE( "StartClearance",			INI::parseReal,		startClearance ),

		RULE( "MineUranium",				INI::parseInt,		mineUranium ),
		RULE( "UraniumMax",					INI::parseInt,		uraniumMax ),
		RULE( "SiloUranium",				INI::parseInt,		siloUranium ),
		RULE( "AuctionSeconds",			INI::parseInt,		auctionSeconds ),
		RULE( "AuctionAmount",			INI::parseInt,		auctionAmount ),
		RULE( "AuctionStart",				INI::parseInt,		auctionStart ),
		RULE( "AuctionStep",				INI::parseInt,		auctionStep ),
		RULE( "AiBidBase",					INI::parseInt,		aiBidBase ),
		RULE( "AiBidCashPart",			INI::parseInt,		aiBidCashPart ),
		RULE( "SiloBlastFactor",		INI::parseInt,		siloBlastFactor ),
		RULE( "NukeSilo",						parseSilo,				silos ),

		RULE( "HiddenObject",				parseNames,				hiddenObjects ),
		RULE( "ScanVisible",				parseNames,				scanVisibles ),
		RULE( "ScanObject",					parseNames,				scanObjects ),
		RULE( "Leash",							parseLeash,				leashes ),
		RULE( "GatherLimit",				parseGather,			gatherers ),
		RULE( "HitsToKill",					parseHits,				hitsToKill ),
		RULE( "AmbushObject",				parseNames,				ambushObjects ),

		RULE( "Goods",							parseGoods,				goods ),
		RULE( "RegulatedGoods",			parseRegulatedGoods,	regulated ),
		RULE( "HaulerTank",					parseName,				haulers[REBORN_HAULER_TANK] ),
		RULE( "HaulerPlane",				parseName,				haulers[REBORN_HAULER_PLANE] ),
		RULE( "HaulerModule",				parseName,				haulers[REBORN_HAULER_MODULE] ),
		RULE( "PlanePad",						parseName,				planePad ),

		RULE( "Event",							parseEvent,				events ),

		RULE( "OilEnabled",					INI::parseBool,		enabled[REBORN_SYSTEM_OIL] ),
		RULE( "BitcoinEnabled",			INI::parseBool,		enabled[REBORN_SYSTEM_BITCOIN] ),
		RULE( "OilMarketEnabled",		INI::parseBool,		enabled[REBORN_SYSTEM_OIL_MARKET] ),
		RULE( "UraniumEnabled",			INI::parseBool,		enabled[REBORN_SYSTEM_URANIUM] ),
		RULE( "ArmsMarketEnabled",	INI::parseBool,		enabled[REBORN_SYSTEM_ARMS_MARKET] ),
		RULE( "EmbargoEnabled",			INI::parseBool,		enabled[REBORN_SYSTEM_EMBARGO] ),
		RULE( "PeopleEnabled",			INI::parseBool,		enabled[REBORN_SYSTEM_PEOPLE] ),
		RULE( "DayNightEnabled",		INI::parseBool,		enabled[REBORN_SYSTEM_DAY_NIGHT] ),
		RULE( "PalaceRuleEnabled",	INI::parseBool,		enabled[REBORN_SYSTEM_PALACE] ),
		RULE( "HiddenEnabled",			INI::parseBool,		enabled[REBORN_SYSTEM_HIDDEN] ),
		RULE( "SiloBlastEnabled",		INI::parseBool,		enabled[REBORN_SYSTEM_SILO_BLAST] ),
		RULE( "UnitRulesEnabled",		INI::parseBool,		enabled[REBORN_SYSTEM_UNIT_RULES] ),
		{ nullptr, nullptr, nullptr, 0 }
	};

	// The block is read once when the program starts. A second block replaces the first one.
	delete s_rules;
	s_rules = NEW EconomyRules;
	ini->initFromINI(s_rules, fields);

	// No day, tank or step of nothing: these are divided by.
	s_rules->daySeconds = larger(s_rules->daySeconds, 10);
	s_rules->plantTank = larger(s_rules->plantTank, 1);
	s_rules->tankerBarrels = larger(s_rules->tankerBarrels, 1);
	s_rules->complexWorkers = larger(s_rules->complexWorkers, 1);
	s_rules->quotaStep = larger(s_rules->quotaStep, 1);
	s_rules->auctionStep = larger(s_rules->auctionStep, 1);
	s_rules->aiBidCashPart = larger(s_rules->aiBidCashPart, 1);
	s_rules->priceLastDayNumber = larger(s_rules->priceLastDayNumber, 2);
	s_rules->personSeconds = larger(s_rules->personSeconds, 1);
}

#undef RULE

//-------------------------------------------------------------------------------------------------
// The state
//-------------------------------------------------------------------------------------------------

/// what the economy knows an object template as, with the index of its rule where it has one of its own
struct ThingClass
{
	UnsignedInt flags;
	Int leash, gather, dayIncome, silo, goods, hits;
};

struct PlayerState
{
	Bool inMatch;									///< a real player of this match, not a civilian or an observer
	RebornRole role;

	Int barrels;
	Int uranium;
	Bool autoBuy;
	Bool autoPending;							///< auto-buy has not bought today yet
	Int computerBoughtDay;				///< a computer player buys arms once a day at most
	Int boughtToday;							///< from the game
	Int autoBoughtToday;
	Int sharedMoneyToday;

	// parts of a day, see the top of the file
	Int giftPart, complexPart, complexMoneyPart, derrickPart;

	ObjectID palace;
	Bool hadPalace, palaceLost;
	UnsignedInt palaceAttackFrame;	///< of the last warning
	Bool gotTanker;									///< the free one
	Bool toldLow, toldOut;

	UnsignedInt nextPersonFrame;
	Int personCount;							///< all that ever came, for the look of the next one

	Bool embargoOil, embargoUranium;	///< his own one runs
	UnsignedInt embargoOilEnd, embargoUraniumEnd;
	UnsignedInt gatherToldFrame;

	// Counted in every tick, so not part of the saved state
	ObjectID home;								///< palace, or headquarters, or any building
	Int capacity;
	Int plants, plantsDry;
	Int tankers, tankersLoaded;
	Int stores, complexes;
	Int workers;									///< have arrived
	Int idlePeople;
	Int minesOwned, derricksOwned;
	Bool ownsWell;
	Int silos, silosCounting, silosStopped;
	Int siloDaysLeft;

	Int money[MONEY_SOURCE_COUNT];	///< today, only for the log
};

struct StoreState
{
	ObjectID id;
	Int player;
};

struct PlantState
{
	ObjectID id;
	Int oil;				///< barrels * frames of a day
	Bool isDry;
};

struct TankerState
{
	ObjectID id;
	Int load;				///< barrels
	ObjectID goal;
	Int wait;				///< ticks of loading or unloading that are left
	Int tries;
};

enum PersonDoing
{
	PERSON_IDLE,
	PERSON_WALKING,		///< to the complex
	PERSON_WORKING,
	PERSON_INSIDE,
};

struct PersonState
{
	ObjectID id;
	ObjectID complex;
	PersonDoing doing;
	Int camp;
	Int wait;					///< ticks until the next thing to do
};

struct CampState
{
	ObjectID palace;
	Coord3D places[2];
};

struct SiloState
{
	ObjectID id;
	Int fuel;					///< frames of the countdown that are paid
	Bool isStopped;
};

struct BlastState
{
	Coord3D position;
	UnsignedInt frame;
	Int damage;
	Real innerRadius, radius;
};

/// what RebornGoodsOrder does not show
struct GoodsDetail
{
	ObjectID object;
};

struct DeliveryDetail
{
	RebornGoodsKind kind;
	RebornHaulerKind hauler;
	Int healthPercent;
	Int veterancy;
	Real distance;			///< of the whole way
	Bool changedHands;	///< the truck belongs to the buyer from the middle of the way on
	Int tries;
};

/// the objects that matter in this tick, sorted by their ids
struct Survey
{
	std::vector<Object *> palaces, stores, plants, complexes, tankers, persons, derricks, silos, leashed, leashPlaces, gatherers, dayIncomes, goods;

	void clear()
	{
		palaces.clear();
		stores.clear();
		plants.clear();
		complexes.clear();
		tankers.clear();
		persons.clear();
		derricks.clear();
		silos.clear();
		leashed.clear();
		leashPlaces.clear();
		gatherers.clear();
		dayIncomes.clear();
		goods.clear();
	}
	void sort();
};

struct TestOrder
{
	UnsignedInt frame;
	Int slot;
	AsciiString action;
	std::vector<AsciiString> args;
};

class RebornEconomy : public Snapshot
{
public:
	RebornEconomy();

	void reset();
	void update();
	void handleOrder( Player *player, Int order, Int a, Int b, Int c, const VecObjectID *selection );

	const ThingClass &classify( const ThingTemplate *thing );
	UnsignedInt flagsOf( const Object *obj ) { return classify(obj->getTemplate()).flags; }

	// time
	Int day() const;
	Int dayFrame() const;
	Int dayFrames() const { return s_rules->daySeconds * LOGICFRAMES_PER_SECOND; }

	// players
	Player *playerOf( Int index ) const;				///< a living one, or null
	Bool isComputer( const Player *player ) const { return player->getPlayerType() == PLAYER_COMPUTER; }
	Bool areAllies( Int a, Int b ) const;
	Int embargoBy( Int index, Bool uranium ) const;
	Bool canEmbargo( Int index, Bool uranium ) const;
	Int giftToday( Int index ) const;
	Int room( Int index ) const { return larger(0, players[index].capacity - players[index].barrels); }
	Int quotaLeft( Int index ) const;
	Object *home( Int index ) const;
	void pay( Int index, Int money, MoneySource source, Bool loud );
	Bool charge( Int index, Int money, MoneySource source );			///< all of it, or nothing and false

	// market, also used by the window
	Int countOffers( Int index ) const;
	Bool isHaulerFree( Int index, RebornHaulerKind hauler ) const;

	void log( const char *format, ... );
	void tell( Int index, EventType event, Int a = 0, Int b = 0, const UnicodeString &name = UnicodeString::TheEmptyString );

	// ---- the state ------------------------------------------------------------------------------
	Bool checked;							///< looked at the players of this match
	Bool active;
	Bool placed;
	Int dayOffset;						///< only tests change it
	Int lastDay;
	Int nextId;

	PlayerState players[MAX_PLAYER_COUNT];
	std::vector<StoreState> stores;
	std::vector<PlantState> plants;
	std::vector<TankerState> tankers;
	std::vector<PersonState> people;
	std::vector<CampState> camps;
	std::vector<SiloState> silos;
	std::vector<BlastState> blasts;
	std::vector<ObjectID> ambushers;
	std::map<ObjectID, Int> hits;				///< hits so far of objects that die after a number of hits

	ObjectID well;
	Int wellOwner;
	Int wellPart;
	ObjectID mines[REBORN_MINE_COUNT];
	Int mineOwners[REBORN_MINE_COUNT];
	Int mineParts[REBORN_MINE_COUNT];

	std::vector<RebornOilOrder> oilOrders;
	std::vector<RebornGoodsOrder> goodsOrders;
	std::vector<GoodsDetail> goodsDetails;						///< one for every order above
	std::vector<RebornRequest> requests;
	std::vector<RebornDelivery> deliveries;
	std::vector<DeliveryDetail> deliveryDetails;			///< one for every delivery above
	Int regulatedLeft;

	Bool auctionOpen;
	Int auctionBid, auctionBidder;
	Int bidLogCount;
	Int bidLogPlayer[REBORN_BID_LOG], bidLogAmount[REBORN_BID_LOG];
	Int historyCount;
	Int history[REBORN_PRICE_HISTORY];

	Int derricksTotal;				///< counted in every tick

protected:
	// snapshot methods
	virtual void crc( Xfer *xfer ) override;
	virtual void xfer( Xfer *xfer ) override;
	virtual void loadPostProcess() override;

private:
	void start();
	void placeThings();
	Object *placeThing( const AsciiString &name, const Coord3D &wanted, const Object *walker, const std::vector<Coord3D> &taken );

	void makeSurvey();
	void updateOwners();
	void newDay();
	void updateIncome();
	void updateStores();
	void updatePlants();
	void updateTankers();
	void updatePeople();
	void updateSilos();
	void updateAuction();
	void updateDayIncome();
	void updateOffers();
	void updateDeliveries();
	void updateLeashes();
	void updateGatherers();
	void updateAmbushers();
	void updateBlasts();
	void updateComputers();
	void updateLog();
	void releaseDefeated( Int index );

	void addBarrels( Int index, Int barrels );
	void setPlantDry( Object *plant, PlantState *state, Bool isDry );
	PlantState *findPlant( ObjectID id );
	Object *neediestPlant( Int index, const Object *tanker, ObjectID *goal );
	Object *nearestStore( Int index, const Object *obj );
	Bool sendTo( Object *vehicle, const Object *building, Int tries );
	Object *createUnit( const ThingTemplate *thing, Player *player, const Object *beside );
	Object *createBuilding( const ThingTemplate *thing, Player *player );
	const CampState &findCamp( const Object *palace );
	void walkTo( Object *person, const Coord3D &center, Real minimum, Real maximum );
	void showPerson( Object *person, Bool visible );

	void buyOil( Int index, Int barrels, Bool isAuto );
	void sellOil( Int index, Int barrels );
	void offerOil( Int index, Bool isWanted, Int barrels, Int cents );
	void takeOil( Int index, Int id );
	void sellGoods( Int index, Int templateId, Int price );
	void buyGoods( Int index, Int id );
	void buyRegulated( Int index );
	void request( Int index, Int kind, Int price );
	void fillRequest( Int index, Int id, Int templateId );
	void bid( Int index, Int amount );
	void setEmbargo( Int index, Bool uranium, Bool on );
	void cutOffBidder();
	void toggleAmbush( Int index, const VecObjectID *selection );
	void setAmbush( Object *soldier, Bool on );

	Object *findGoods( Int index, const ThingTemplate *thing ) const;
	const GoodsRule *goodsRule( const ThingTemplate *thing ) { const Int i = classify(thing).goods; return i >= 0 ? &s_rules->goods[i] : nullptr; }
	Bool canSell( const Object *obj, Int index ) const;
	Bool sendGoods( Object *goods, Int seller, Int buyer, Int price );
	void startDelivery( const ThingTemplate *thing, const GoodsRule &rule, Int seller, Int buyer, Int price, Int health, Int veterancy );
	Bool unload( const RebornDelivery &delivery, const DeliveryDetail &detail );
	void removeGoodsOrder( Int i );
	void removeDelivery( Int i );

	void loadTest();
	void runTest();
	void doTest( const TestOrder &order, Player *player );

	Survey m_survey;
	std::map<const ThingTemplate *, ThingClass> m_classes;		///< only looked up, never walked through
	std::vector<TestOrder> m_test;
	UnsignedInt m_testNext;
	Bool m_testLoaded;
	FILE *m_log;
};

static RebornEconomy *s_economy = nullptr;	///< made at the first use, lives as long as the program
static char s_logPath[_MAX_PATH];
static char s_testPath[_MAX_PATH];

static RebornEconomy &getEconomy()
{
	if (s_economy == nullptr)
		s_economy = NEW RebornEconomy;
	return *s_economy;
}

static inline Bool isActive() { return s_economy != nullptr && s_rules != nullptr && s_economy->active; }

static UnsignedInt now() { return TheGameLogic->getFrame(); }

static Bool isFinished( const Object *obj )
{
	return !obj->testStatus(OBJECT_STATUS_UNDER_CONSTRUCTION) && !obj->testStatus(OBJECT_STATUS_SOLD);
}

static Bool isGone( const Object *obj )
{
	return obj == nullptr || obj->isDestroyed() || obj->isEffectivelyDead();
}

static Int ownerOf( const Object *obj )
{
	const Player *player = obj->getControllingPlayer();
	return player ? player->getPlayerIndex() : 0;
}

static Real distanceTo( const Object *a, const Coord3D *b )
{
	const Real dx = a->getPosition()->x - b->x;
	const Real dy = a->getPosition()->y - b->y;
	return WWMath::Sqrt(dx * dx + dy * dy);
}

static Real radiusOf( const Object *obj ) { return obj->getGeometryInfo().getBoundingCircleRadius(); }

/// is the vehicle close enough to serve the building
static Bool isNear( const Object *vehicle, const Object *building, Real extra )
{
	return distanceTo(vehicle, building->getPosition()) <= radiusOf(vehicle) + radiusOf(building) + extra;
}

static Object *findObject( ObjectID id )
{
	Object *obj = id != INVALID_ID ? TheGameLogic->findObjectByID(id) : nullptr;
	return isGone(obj) ? nullptr : obj;
}

static Bool isLowerId( const Object *a, const Object *b ) { return a->getID() < b->getID(); }

void Survey::sort()
{
	std::sort(palaces.begin(), palaces.end(), isLowerId);
	std::sort(stores.begin(), stores.end(), isLowerId);
	std::sort(plants.begin(), plants.end(), isLowerId);
	std::sort(complexes.begin(), complexes.end(), isLowerId);
	std::sort(tankers.begin(), tankers.end(), isLowerId);
	std::sort(persons.begin(), persons.end(), isLowerId);
	std::sort(derricks.begin(), derricks.end(), isLowerId);
	std::sort(silos.begin(), silos.end(), isLowerId);
	std::sort(leashed.begin(), leashed.end(), isLowerId);
	std::sort(leashPlaces.begin(), leashPlaces.end(), isLowerId);
	std::sort(gatherers.begin(), gatherers.end(), isLowerId);
	std::sort(dayIncomes.begin(), dayIncomes.end(), isLowerId);
	std::sort(goods.begin(), goods.end(), isLowerId);
}

static const ThingTemplate *findThing( const AsciiString &name )
{
	return name.isEmpty() ? nullptr : TheThingFactory->findTemplate(name, FALSE);
}

static Bool isNamed( const ThingTemplate *thing, const AsciiString &name )
{
	if (name.isEmpty())
		return FALSE;
	if (thing->getName() == name)
		return TRUE;
	const ThingTemplate *other = TheThingFactory->findTemplate(name, FALSE);
	return other != nullptr && thing->isEquivalentTo(other);
}

static Bool isNamed( const ThingTemplate *thing, const NameList &names )
{
	for (size_t i = 0; i < names.size(); ++i)
	{
		if (isNamed(thing, names[i]))
			return TRUE;
	}
	return FALSE;
}

static UnicodeString nameOf( const ThingTemplate *thing )
{
	return thing->getDisplayName();
}

/// dollars for an amount of oil, rounded up
static Int oilCost( Int barrels, Int priceOfMany )
{
	return (barrels * priceOfMany + PRICE_BARRELS - 1) / PRICE_BARRELS;
}

/// dollars for an offer between players. The limits of offers keep this below the largest number.
static Int offerCost( Int barrels, Int cents ) { return (barrels * cents + 99) / 100; }

/// what the game pays for oil
static Int oilRevenue( Int barrels, Int day )
{
	return barrels * RebornOilPrice(day) / PRICE_BARRELS * s_rules->sellBackPercent / 100;
}

/// counts up by an amount a day and returns the whole units that became full
static Int advance( Int *part, Int amountPerDay, Int unit )
{
	*part += amountPerDay * TICK_FRAMES;
	const Int whole = *part / unit;
	*part -= whole * unit;
	return whole;
}

//-------------------------------------------------------------------------------------------------

RebornEconomy::RebornEconomy() :
	m_testNext(0),
	m_testLoaded(FALSE),
	m_log(nullptr)
{
	reset();
}

void RebornEconomy::reset()
{
	if (m_log)
	{
		fclose(m_log);
		m_log = nullptr;
	}

	checked = FALSE;
	active = FALSE;
	placed = FALSE;
	dayOffset = 0;
	lastDay = 0;
	nextId = 1;

	memset(players, 0, sizeof(players));
	stores.clear();
	plants.clear();
	tankers.clear();
	people.clear();
	camps.clear();
	silos.clear();
	blasts.clear();
	ambushers.clear();
	hits.clear();

	well = INVALID_ID;
	wellOwner = -1;
	wellPart = 0;
	for (Int i = 0; i < REBORN_MINE_COUNT; ++i)
	{
		mines[i] = INVALID_ID;
		mineOwners[i] = -1;
		mineParts[i] = 0;
	}

	oilOrders.clear();
	goodsOrders.clear();
	goodsDetails.clear();
	requests.clear();
	deliveries.clear();
	deliveryDetails.clear();
	regulatedLeft = 0;

	auctionOpen = FALSE;
	auctionBid = 0;
	auctionBidder = -1;
	bidLogCount = 0;
	memset(bidLogPlayer, 0, sizeof(bidLogPlayer));
	memset(bidLogAmount, 0, sizeof(bidLogAmount));
	historyCount = 0;
	memset(history, 0, sizeof(history));

	derricksTotal = 0;

	m_survey.clear();
	m_classes.clear();
	m_test.clear();
	m_testNext = 0;
	m_testLoaded = FALSE;
}

//-------------------------------------------------------------------------------------------------

void RebornEconomy::log( const char *format, ... )
{
	if (s_logPath[0] == 0)
		return;

	if (m_log == nullptr)
	{
		m_log = fopen(s_logPath, "a");
		if (m_log == nullptr)
			return;
	}

	const Int seconds = now() / LOGICFRAMES_PER_SECOND;
	fprintf(m_log, "%d.%02d ", seconds, (Int)(now() % LOGICFRAMES_PER_SECOND));
	va_list args;
	va_start(args, format);
	vfprintf(m_log, format, args);
	va_end(args);
	fputc('\n', m_log);
	fflush(m_log);
}

/** Text and sound for one player, or for EVERYBODY. Only the computer of that player shows it. */
void RebornEconomy::tell( Int index, EventType event, Int a, Int b, const UnicodeString &name )
{
	const EventInfo &info = s_events[event];
	AsciiString shortName;
	shortName.translate(name);
	log("EVENT player=%d %s %d %d %s", index, info.name, a, b, shortName.str());

	const Player *local = ThePlayerList->getLocalPlayer();
	if (local == nullptr || (index != EVERYBODY && index != local->getPlayerIndex()) || TheInGameUI == nullptr || TheGameText == nullptr)
		return;

	const EventRule &rule = s_rules->events[event];
	if (rule.label.isNotEmpty())
	{
		const UnicodeString format = TheGameText->fetchOrSubstitute(rule.label.str(), info.text);
		UnicodeString text;
		switch (info.args)
		{
			case ARGS_NUMBER:				text.format(format, a); break;
			case ARGS_NUMBERS:			text.format(format, a, b); break;
			case ARGS_NAME:					text.format(format, name.str()); break;
			case ARGS_NAME_NUMBER:	text.format(format, name.str(), a); break;
			default:								text = format; break;
		}
		TheInGameUI->messageNoFormat(text);
	}

	const RebornRole role = players[local->getPlayerIndex()].role;
	const Int own = role == REBORN_ROLE_PRODUCER ? 1 : role == REBORN_ROLE_IMPORTER ? 2 : 0;
	const AsciiString &soundName = rule.sounds[own].isNotEmpty() ? rule.sounds[own] : rule.sounds[0];
	if (soundName.isNotEmpty() && TheAudio != nullptr)
	{
		AudioEventRTS sound(soundName);
		sound.setPlayerIndex(local->getPlayerIndex());
		TheAudio->addAudioEvent(&sound);
	}
}

//-------------------------------------------------------------------------------------------------

const ThingClass &RebornEconomy::classify( const ThingTemplate *thing )
{
	std::map<const ThingTemplate *, ThingClass>::iterator it = m_classes.find(thing);
	if (it != m_classes.end())
		return it->second;

	ThingClass found;
	found.flags = 0;
	found.leash = found.gather = found.dayIncome = found.silo = found.goods = found.hits = -1;

	if (s_rules != nullptr)
	{
		const EconomyRules &r = *s_rules;
		if (isNamed(thing, r.palaces))				found.flags |= IS_PALACE;
		if (isNamed(thing, r.stores))					found.flags |= IS_STORE;
		if (isNamed(thing, r.plants))					found.flags |= IS_PLANT;
		if (isNamed(thing, r.complexes))			found.flags |= IS_COMPLEX;
		if (isNamed(thing, r.tankers))				found.flags |= IS_TANKER;
		if (isNamed(thing, r.persons))				found.flags |= IS_PERSON;
		if (isNamed(thing, r.derricks))				found.flags |= IS_DERRICK;
		if (isNamed(thing, r.wellObject))			found.flags |= IS_WELL;
		if (isNamed(thing, r.mineObject))			found.flags |= IS_MINE;
		if (isNamed(thing, r.hiddenObjects))	found.flags |= IS_HIDDEN;
		if (isNamed(thing, r.scanVisibles))		found.flags |= IS_SCAN_VISIBLE;
		if (isNamed(thing, r.scanObjects))		found.flags |= IS_SCANNER;
		if (isNamed(thing, r.ambushObjects))	found.flags |= IS_AMBUSHER;

		size_t i;
		for (i = 0; i < r.leashes.size(); ++i)
		{
			if (isNamed(thing, r.leashes[i].object))
			{
				found.flags |= IS_LEASHED;
				found.leash = i;
			}
			if (isNamed(thing, r.leashes[i].places))
				found.flags |= IS_LEASH_PLACE;
		}
		for (i = 0; i < r.hitsToKill.size(); ++i)
		{
			if (isNamed(thing, r.hitsToKill[i].object))
				found.hits = i;
		}
		for (i = 0; i < r.gatherers.size(); ++i)
		{
			if (isNamed(thing, r.gatherers[i].object))
			{
				found.flags |= IS_GATHERER;
				found.gather = i;
			}
		}
		for (i = 0; i < r.dayIncomes.size(); ++i)
		{
			if (isNamed(thing, r.dayIncomes[i].object))
			{
				found.flags |= IS_DAY_INCOME;
				found.dayIncome = i;
			}
		}
		for (i = 0; i < r.silos.size(); ++i)
		{
			if (isNamed(thing, r.silos[i].object))
			{
				found.flags |= IS_SILO;
				found.silo = i;
			}
		}
		for (i = 0; i < r.goods.size(); ++i)
		{
			if (isNamed(thing, r.goods[i].object))
			{
				found.flags |= IS_GOODS;
				found.goods = i;
				break;
			}
		}
	}

	return m_classes[thing] = found;
}

//-------------------------------------------------------------------------------------------------

Int RebornEconomy::dayFrame() const { return now() % dayFrames(); }

Int RebornEconomy::day() const { return now() / dayFrames() + 1 + dayOffset; }

Player *RebornEconomy::playerOf( Int index ) const
{
	if (index < 0 || index >= MAX_PLAYER_COUNT || !players[index].inMatch)
		return nullptr;
	Player *player = ThePlayerList->getNthPlayer(index);
	return player && player->isPlayerActive() ? player : nullptr;
}

Bool RebornEconomy::areAllies( Int a, Int b ) const
{
	if (a == b)
		return TRUE;
	Player *first = ThePlayerList->getNthPlayer(a);
	Player *second = ThePlayerList->getNthPlayer(b);
	return first && second
		&& first->getRelationship(second->getDefaultTeam()) == ALLIES
		&& second->getRelationship(first->getDefaultTeam()) == ALLIES;
}

/// who keeps this player away from the game's market, or -1
Int RebornEconomy::embargoBy( Int index, Bool uranium ) const
{
	for (Int i = 0; i < MAX_PLAYER_COUNT; ++i)
	{
		if ((uranium ? players[i].embargoUranium : players[i].embargoOil) && !areAllies(i, index))
			return i;
	}
	return -1;
}

Bool RebornEconomy::canEmbargo( Int index, Bool uranium ) const
{
	if (playerOf(index) == nullptr || !systemOn(REBORN_SYSTEM_EMBARGO))
		return FALSE;
	if (uranium)
		return systemOn(REBORN_SYSTEM_URANIUM) && players[index].minesOwned == REBORN_MINE_COUNT;
	return derricksTotal >= s_rules->embargoMinDerricks && players[index].derricksOwned == derricksTotal;
}

Int RebornEconomy::giftToday( Int index ) const
{
	if (players[index].role != REBORN_ROLE_IMPORTER)
		return 0;
	Int gift = day() >= s_rules->giftLateDay ? s_rules->giftLateBarrels : s_rules->giftBarrels;
	if (embargoBy(index, FALSE) >= 0)
		gift -= gift * s_rules->embargoGiftPercent / 100;
	return gift;
}

Int RebornEconomy::quotaLeft( Int index ) const
{
	return players[index].role == REBORN_ROLE_NONE ? 0 : larger(0, s_rules->dailyQuota - players[index].boughtToday);
}

Object *RebornEconomy::home( Int index ) const { return findObject(players[index].home); }

void RebornEconomy::pay( Int index, Int money, MoneySource source, Bool loud )
{
	Player *player = playerOf(index);
	if (player == nullptr || money <= 0)
		return;
	player->getMoney()->deposit(money, loud);
	player->getScoreKeeper()->addMoneyEarned(money);
	players[index].money[source] += money;
}

Bool RebornEconomy::charge( Int index, Int money, MoneySource source )
{
	Player *player = playerOf(index);
	if (player == nullptr || money < 0)
		return FALSE;
	if (player->getMoney()->countMoney() < (UnsignedInt)money)
		return FALSE;
	player->getMoney()->withdraw(money);
	players[index].money[source] -= money;
	return TRUE;
}

void RebornEconomy::addBarrels( Int index, Int barrels )
{
	PlayerState &p = players[index];
	p.barrels = larger(p.barrels, smaller(p.barrels + barrels, p.capacity));	// more than fits is lost
}

//-------------------------------------------------------------------------------------------------
// The start of a match
//-------------------------------------------------------------------------------------------------

void RebornEconomy::start()
{
	// The logic also runs in the menus, outside of any game: look again once a game runs.
	if (!TheGameLogic->isInGame())
		return;
	checked = TRUE;

	if (s_rules == nullptr || TheGameLogic->isInShellGame())
		return;

	Int i;
	for (i = 0; i < MAX_PLAYER_COUNT; ++i)
	{
		const Player *player = ThePlayerList->getNthPlayer(i);
		if (player == nullptr || player->getPlayerTemplate() == nullptr || player->isPlayerObserver() || !player->getPlayerTemplate()->isPlayableSide())
			continue;

		PlayerState &p = players[i];
		p.inMatch = TRUE;
		const AsciiString side = player->getSide();
		if (side == s_rules->producerSide)
			p.role = REBORN_ROLE_PRODUCER;
		else if (side == s_rules->importerSide)
			p.role = REBORN_ROLE_IMPORTER;
		if (p.role != REBORN_ROLE_NONE)
			active = TRUE;
	}

	if (!active)
	{
		log("START not active: no player of the side '%s' or '%s'", s_rules->producerSide.str(), s_rules->importerSide.str());
		return;
	}

	// With every system switched off the match runs as without the INI block.
	Int systems = 0;
	for (i = 0; i < REBORN_SYSTEM_COUNT; ++i)
		systems += systemOn((RebornSystem)i) ? 1 : 0;
	if (systems == 0)
	{
		active = FALSE;
		memset(players, 0, sizeof(players));
		log("START not active: every system is switched off");
		return;
	}
	log("START systems oil=%d bitcoin=%d oilMarket=%d uranium=%d arms=%d embargo=%d people=%d dayNight=%d palace=%d hidden=%d siloBlast=%d units=%d",
		(Int)systemOn(REBORN_SYSTEM_OIL), (Int)systemOn(REBORN_SYSTEM_BITCOIN), (Int)systemOn(REBORN_SYSTEM_OIL_MARKET), (Int)systemOn(REBORN_SYSTEM_URANIUM),
		(Int)systemOn(REBORN_SYSTEM_ARMS_MARKET), (Int)systemOn(REBORN_SYSTEM_EMBARGO), (Int)systemOn(REBORN_SYSTEM_PEOPLE), (Int)systemOn(REBORN_SYSTEM_DAY_NIGHT),
		(Int)systemOn(REBORN_SYSTEM_PALACE), (Int)systemOn(REBORN_SYSTEM_HIDDEN), (Int)systemOn(REBORN_SYSTEM_SILO_BLAST), (Int)systemOn(REBORN_SYSTEM_UNIT_RULES));

	for (i = 0; i < MAX_PLAYER_COUNT; ++i)
	{
		PlayerState &p = players[i];
		if (!p.inMatch)
			continue;
		p.home = INVALID_ID;
		p.palace = INVALID_ID;
		if (p.role != REBORN_ROLE_NONE)
		{
			p.barrels = systemOn(REBORN_SYSTEM_OIL) ? s_rules->startBarrels : 0;
			p.autoBuy = systemOn(REBORN_SYSTEM_OIL_MARKET) && isComputer(ThePlayerList->getNthPlayer(i));
		}
		const Player *player = ThePlayerList->getNthPlayer(i);
		log("START player=%d side=%s role=%d computer=%d cash=%d", i, player->getSide().str(), (Int)p.role, (Int)isComputer(player),
			(Int)player->getMoney()->countMoney());
	}
	regulatedLeft = s_rules->regulatedCount;

	// Name what does not exist, because the rules just skip it.
	if (s_logPath[0] != 0)
	{
		NameList names;
		const NameList *const lists[] = { &s_rules->palaces, &s_rules->stores, &s_rules->plants, &s_rules->complexes, &s_rules->tankers,
			&s_rules->derricks, &s_rules->persons, &s_rules->hiddenObjects, &s_rules->scanVisibles, &s_rules->scanObjects, &s_rules->ambushObjects };
		for (i = 0; i < ARRAY_SIZE(lists); ++i)
			names.insert(names.end(), lists[i]->begin(), lists[i]->end());
		names.push_back(s_rules->producerTanker);
		names.push_back(s_rules->importerTanker);
		names.push_back(s_rules->campObject);
		names.push_back(s_rules->wellObject);
		names.push_back(s_rules->mineObject);
		names.push_back(s_rules->regulated.object);
		names.push_back(s_rules->planePad);
		for (i = 0; i < REBORN_HAULER_COUNT; ++i)
			names.push_back(s_rules->haulers[i]);
		size_t k;
		for (k = 0; k < s_rules->dayIncomes.size(); ++k)
			names.push_back(s_rules->dayIncomes[k].object);
		for (k = 0; k < s_rules->leashes.size(); ++k)
		{
			names.push_back(s_rules->leashes[k].object);
			names.insert(names.end(), s_rules->leashes[k].places.begin(), s_rules->leashes[k].places.end());
		}
		for (k = 0; k < s_rules->gatherers.size(); ++k)
			names.push_back(s_rules->gatherers[k].object);
		for (k = 0; k < s_rules->goods.size(); ++k)
			names.push_back(s_rules->goods[k].object);
		for (k = 0; k < s_rules->silos.size(); ++k)
		{
			names.push_back(s_rules->silos[k].object);
			names.push_back(s_rules->silos[k].missile);
			if (TheSpecialPowerStore->findSpecialPowerTemplate(s_rules->silos[k].power) == nullptr)
				log("UNKNOWN special power %s", s_rules->silos[k].power.str());
		}
		for (k = 0; k < names.size(); ++k)
		{
			if (names[k].isNotEmpty() && findThing(names[k]) == nullptr)
				log("UNKNOWN object %s", names[k].str());
		}
	}
}

//-------------------------------------------------------------------------------------------------

/** Puts one of the neutral things on legal, flat and reachable ground, as near as possible to a place. */
Object *RebornEconomy::placeThing( const AsciiString &name, const Coord3D &wanted, const Object *walker, const std::vector<Coord3D> &taken )
{
	const ThingTemplate *thing = findThing(name);
	if (thing == nullptr)
		return nullptr;

	Region3D extent;
	TheTerrainLogic->getMaximumPathfindExtent(&extent);
	const Real border = 60.0f + thing->getTemplateGeometryInfo().getBoundingCircleRadius();
	const Real ringStep = 30.0f;
	const Real farthest = larger(REAL_TO_INT(extent.hi.x - extent.lo.x), REAL_TO_INT(extent.hi.y - extent.lo.y)) * 0.5f;
	const AIUpdateInterface *walkerAi = walker ? walker->getAIUpdateInterface() : nullptr;

	// The second round gives up the distance to the start positions on a map that has no such place,
	// but never the ground itself.
	for (Int round = 0; round < 2; ++round)
	{
		const Real clearance = round == 0 ? s_rules->startClearance : s_rules->startClearance * 0.5f;
		for (Real ring = 0.0f; ring < farthest; ring += ringStep)
		{
			const Int samples = ring == 0.0f ? 1 : REAL_TO_INT(TWO_PI * ring / (ringStep * 1.5f)) + 1;
			for (Int s = 0; s < samples; ++s)
			{
				const Real angle = TWO_PI * s / samples;
				Coord3D pos;
				pos.x = wanted.x + ring * Cos(angle);
				pos.y = wanted.y + ring * Sin(angle);
				if (pos.x < extent.lo.x + border || pos.x > extent.hi.x - border || pos.y < extent.lo.y + border || pos.y > extent.hi.y - border)
					continue;
				pos.z = TheTerrainLogic->getGroundHeight(pos.x, pos.y);

				Bool isTaken = FALSE;
				for (size_t i = 0; i < taken.size() && !isTaken; ++i)
				{
					const Real dx = taken[i].x - pos.x;
					const Real dy = taken[i].y - pos.y;
					isTaken = dx * dx + dy * dy < clearance * clearance;
				}
				if (isTaken || TheTerrainLogic->isCliffCell(pos.x, pos.y) || TheTerrainLogic->isUnderwater(pos.x, pos.y))
					continue;

				if (TheBuildAssistant->isLocationLegalToBuild(&pos, thing, 0.0f,
						BuildAssistant::TERRAIN_RESTRICTIONS | BuildAssistant::NO_OBJECT_OVERLAP, nullptr, nullptr) != LBC_OK)
					continue;
				if (walkerAi && !TheAI->pathfinder()->clientSafeQuickDoesPathExist(walkerAi->getLocomotorSet(), walker->getPosition(), &pos))
					continue;

				Object *obj = TheBuildAssistant->buildObjectNow(nullptr, thing, &pos, 0.0f, ThePlayerList->getNeutralPlayer());
				if (obj)
					return obj;
			}
		}
	}
	return nullptr;
}

void RebornEconomy::placeThings()
{
	placed = TRUE;

	Region3D extent;
	TheTerrainLogic->getMaximumPathfindExtent(&extent);
	Coord3D middle;
	middle.x = (extent.lo.x + extent.hi.x) * 0.5f;
	middle.y = (extent.lo.y + extent.hi.y) * 0.5f;
	middle.z = 0.0f;

	std::vector<Coord3D> taken;
	Int i;
	for (i = 1; i <= MAX_SLOTS; ++i)
	{
		AsciiString name;
		name.format("Player_%d_Start", i);
		const Waypoint *waypoint = TheTerrainLogic->getWaypointByName(name);
		if (waypoint)
			taken.push_back(*waypoint->getLocation());
	}

	// Somebody who has to be able to walk there: the first unit of the first player that has one
	const Object *walker = nullptr;
	for (const Object *unit = TheGameLogic->getFirstObject(); unit; unit = unit->getNextObject())
	{
		if (players[ownerOf(unit)].inMatch && unit->getAIUpdateInterface() && !unit->isKindOf(KINDOF_IMMOBILE) && !unit->isKindOf(KINDOF_AIRCRAFT)
				&& (walker == nullptr || unit->getID() < walker->getID()))
			walker = unit;
	}

	Object *obj = systemOn(REBORN_SYSTEM_OIL) ? placeThing(s_rules->wellObject, middle, walker, taken) : nullptr;
	if (obj)
	{
		well = obj->getID();
		taken.push_back(*obj->getPosition());
		log("PLACED well at %d,%d, %d from the middle", REAL_TO_INT(obj->getPosition()->x), REAL_TO_INT(obj->getPosition()->y),
			REAL_TO_INT(distanceTo(obj, &middle)));
	}
	else if (s_rules->wellObject.isNotEmpty())
	{
		log("PLACED no well: no object or no place");
	}

	// north west, north east, south west, south east
	for (i = 0; i < REBORN_MINE_COUNT; ++i)
	{
		Coord3D wanted;
		wanted.x = (middle.x + (i % 2 == 0 ? extent.lo.x : extent.hi.x)) * 0.5f;
		wanted.y = (middle.y + (i < 2 ? extent.hi.y : extent.lo.y)) * 0.5f;
		wanted.z = 0.0f;
		obj = systemOn(REBORN_SYSTEM_URANIUM) ? placeThing(s_rules->mineObject, wanted, walker, taken) : nullptr;
		if (obj)
		{
			mines[i] = obj->getID();
			taken.push_back(*obj->getPosition());
			log("PLACED mine %d at %d,%d, %d from the wanted place", i, REAL_TO_INT(obj->getPosition()->x), REAL_TO_INT(obj->getPosition()->y),
				REAL_TO_INT(distanceTo(obj, &wanted)));
		}
		else if (s_rules->mineObject.isNotEmpty())
		{
			log("PLACED no mine %d: no object or no place", i);
		}
	}

	TheTerrainVisual->removeAllBibs();	// isLocationLegalToBuild marks what is in the way
}

//-------------------------------------------------------------------------------------------------
// What is on the map, in every tick
//-------------------------------------------------------------------------------------------------

void RebornEconomy::makeSurvey()
{
	m_survey.clear();
	derricksTotal = 0;

	Int i;
	Int homeRank[MAX_PLAYER_COUNT];
	for (i = 0; i < MAX_PLAYER_COUNT; ++i)
	{
		PlayerState &p = players[i];
		homeRank[i] = 0;
		p.home = INVALID_ID;
		p.palace = INVALID_ID;
		p.capacity = 0;
		p.plants = p.plantsDry = 0;
		p.tankers = p.tankersLoaded = 0;
		p.stores = p.complexes = 0;
		p.workers = p.idlePeople = 0;
		p.minesOwned = p.derricksOwned = 0;
		p.ownsWell = FALSE;
		p.silos = p.silosCounting = p.silosStopped = 0;
		p.siloDaysLeft = -1;
	}

	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (isGone(obj))
			continue;

		const Int owner = ownerOf(obj);
		const Bool finished = isFinished(obj);
		const UnsignedInt flags = flagsOf(obj);
		PlayerState &p = players[owner];

		if (p.inMatch && finished && obj->isKindOf(KINDOF_STRUCTURE))
		{
			const Int rank = (flags & IS_PALACE) ? 3 : obj->isKindOf(KINDOF_COMMANDCENTER) ? 2 : 1;
			if (rank > homeRank[owner] || (rank == homeRank[owner] && obj->getID() < p.home))
			{
				homeRank[owner] = rank;
				p.home = obj->getID();
			}
		}

		if (flags == 0)
			continue;

		if (flags & IS_DERRICK)
		{
			m_survey.derricks.push_back(obj);
			++derricksTotal;
			if (p.inMatch)
				++p.derricksOwned;
		}
		if (!p.inMatch)
			continue;

		if (finished)
		{
			if (flags & IS_PALACE)			m_survey.palaces.push_back(obj);
			if (flags & IS_STORE)				m_survey.stores.push_back(obj);
			if (flags & IS_PLANT)				m_survey.plants.push_back(obj);
			if (flags & IS_COMPLEX)			m_survey.complexes.push_back(obj);
			if (flags & IS_SILO)				m_survey.silos.push_back(obj);
			if (flags & IS_DAY_INCOME)	m_survey.dayIncomes.push_back(obj);
			if (flags & IS_LEASH_PLACE)	m_survey.leashPlaces.push_back(obj);
		}
		if (flags & IS_LEASH_PLACE && !obj->isKindOf(KINDOF_STRUCTURE) && !finished)
			m_survey.leashPlaces.push_back(obj);
		if (flags & IS_TANKER)		m_survey.tankers.push_back(obj);
		if (flags & IS_PERSON)		m_survey.persons.push_back(obj);
		if (flags & IS_LEASHED)		m_survey.leashed.push_back(obj);
		if (flags & IS_GATHERER)	m_survey.gatherers.push_back(obj);
	}
	m_survey.sort();

	size_t k;
	for (k = 0; k < m_survey.palaces.size(); ++k)
	{
		PlayerState &p = players[ownerOf(m_survey.palaces[k])];
		p.capacity += s_rules->palaceBarrels;
		if (p.palace == INVALID_ID)
			p.palace = m_survey.palaces[k]->getID();
	}
	for (k = 0; k < m_survey.stores.size(); ++k)
	{
		PlayerState &p = players[ownerOf(m_survey.stores[k])];
		p.capacity += s_rules->storeBarrels;
		++p.stores;
	}
	for (k = 0; k < m_survey.complexes.size(); ++k)
		++players[ownerOf(m_survey.complexes[k])].complexes;
}

static Int ownerInMatch( const RebornEconomy &economy, ObjectID id )
{
	const Object *obj = findObject(id);
	if (obj == nullptr)
		return -1;
	const Int owner = ownerOf(obj);
	return economy.players[owner].inMatch ? owner : -1;
}

/** The well, the mines, the palaces and the embargoes: who has them now. */
void RebornEconomy::updateOwners()
{
	Int owner = ownerInMatch(*this, well);
	if (owner != wellOwner)
	{
		if (wellOwner >= 0)
			tell(wellOwner, EVENT_WELL_LOST);
		if (owner >= 0)
			tell(owner, EVENT_WELL_TAKEN);
		wellOwner = owner;
	}
	if (owner >= 0)
		players[owner].ownsWell = TRUE;

	Int i;
	for (i = 0; i < REBORN_MINE_COUNT; ++i)
	{
		owner = ownerInMatch(*this, mines[i]);
		if (owner != mineOwners[i])
		{
			if (mineOwners[i] >= 0)
				tell(mineOwners[i], EVENT_MINE_LOST);
			if (owner >= 0)
				tell(owner, EVENT_MINE_TAKEN);
			mineOwners[i] = owner;
		}
		if (owner >= 0)
			++players[owner].minesOwned;
	}

	for (i = 0; i < MAX_PLAYER_COUNT; ++i)
	{
		PlayerState &p = players[i];
		if (!p.inMatch)
			continue;

		// Palace: once there was one, losing the last one is the end.
		if (!systemOn(REBORN_SYSTEM_PALACE))
		{
			// no palace rule
		}
		else if (p.palace != INVALID_ID)
		{
			p.hadPalace = TRUE;
			const Object *palace = findObject(p.palace);
			const UnsignedInt *hit = palace ? palace->getBodyModule()->getLastDamageTimestamp() : nullptr;
			if (hit && *hit != 0xffffffff && *hit + TICK_FRAMES >= now() && now() >= p.palaceAttackFrame + 30 * LOGICFRAMES_PER_SECOND)
			{
				const DamageInfo *damage = palace->getBodyModule()->getLastDamageInfo();
				const Object *source = damage ? findObject(damage->in.m_sourceID) : nullptr;
				if (source && source->getRelationship(palace) == ENEMIES)
				{
					p.palaceAttackFrame = now();
					tell(i, EVENT_PALACE_ATTACKED);
				}
			}
		}
		else if (p.hadPalace && !p.palaceLost && playerOf(i))
		{
			p.palaceLost = TRUE;
			tell(EVERYBODY, EVENT_PALACE_LOST, 0, 0, ThePlayerList->getNthPlayer(i)->getPlayerDisplayName());
		}

		// An embargo ends with the last derrick or mine, or with its owner.
		if (p.embargoOil && !canEmbargo(i, FALSE))
			setEmbargo(i, FALSE, FALSE);
		if (p.embargoUranium && !canEmbargo(i, TRUE))
			setEmbargo(i, TRUE, FALSE);

		if (playerOf(i) == nullptr)
			releaseDefeated(i);
	}
}

/** Lets go of everything a defeated player still had open in the market. His money is gone anyway. */
void RebornEconomy::releaseDefeated( Int index )
{
	Int i;
	for (i = (Int)oilOrders.size() - 1; i >= 0; --i)
	{
		if (oilOrders[i].playerIndex == index)
		{
			log("RELEASE oil order %d of defeated player %d", oilOrders[i].id, index);
			oilOrders.erase(oilOrders.begin() + i);
		}
	}
	for (i = (Int)goodsOrders.size() - 1; i >= 0; --i)
	{
		if (goodsOrders[i].playerIndex == index)
			removeGoodsOrder(i);
	}
	for (i = (Int)requests.size() - 1; i >= 0; --i)
	{
		if (requests[i].playerIndex == index)
			requests.erase(requests.begin() + i);
	}
	if (auctionBidder == index)
	{
		auctionBidder = -1;
		auctionBid = 0;
	}
}

//-------------------------------------------------------------------------------------------------
// The day and the money
//-------------------------------------------------------------------------------------------------

/** The money of a player by source for the log: what the day brought so far. "income" counts what the economy itself
	pays (complex, Bitcoin, the two shares, sales to the game, the well, supplies), not trades between players. */
static void logMoney( RebornEconomy &economy, const char *tag, Int day, Int index )
{
	const PlayerState &p = economy.players[index];
	Player *player = ThePlayerList->getNthPlayer(index);
	const Int income = p.money[MONEY_COMPLEX] + p.money[MONEY_DAY_INCOME] + p.money[MONEY_SHARE] + p.money[MONEY_IMPORTER_SHARE]
		+ p.money[MONEY_OIL_SOLD] + p.money[MONEY_WELL] + p.money[MONEY_SUPPLIES];
	char line[600];
	Int used = sprintf(line, "%s day=%d player=%d side=%s cash=%u income=%d", tag, day, index, player->getSide().str(),
		player->getMoney()->countMoney(), income);
	for (Int source = 0; source < MONEY_SOURCE_COUNT; ++source)
		used += sprintf(line + used, " %s=%d", s_moneyNames[source], p.money[source]);
	economy.log("%s", line);
}

void RebornEconomy::newDay()
{
	const Int today = day();
	Int i;
	for (i = 0; i < MAX_PLAYER_COUNT; ++i)
	{
		PlayerState &p = players[i];
		if (!p.inMatch)
			continue;

		if (lastDay > 0)
			logMoney(*this, "DAYSUM", lastDay, i);
		memset(p.money, 0, sizeof(p.money));
		p.boughtToday = 0;
		p.autoBoughtToday = 0;
		p.sharedMoneyToday = 0;

		if (p.role != REBORN_ROLE_NONE && playerOf(i) && systemOn(REBORN_SYSTEM_OIL_MARKET))
			tell(i, EVENT_DAY, today, RebornOilPrice(today));
		if (p.autoBuy && p.role != REBORN_ROLE_NONE && playerOf(i) && systemOn(REBORN_SYSTEM_OIL_MARKET))
			p.autoPending = TRUE;
	}
	lastDay = today;

	auctionOpen = systemOn(REBORN_SYSTEM_URANIUM) && s_rules->auctionSeconds > 0 && s_rules->auctionAmount > 0;
	auctionBid = 0;
	auctionBidder = -1;
	bidLogCount = 0;
	if (auctionOpen)
		tell(EVERYBODY, EVENT_AUCTION_OPEN, s_rules->auctionStart);
}

void RebornEconomy::updateIncome()
{
	const Int frames = dayFrames();
	Int i;
	for (i = 0; i < MAX_PLAYER_COUNT; ++i)
	{
		PlayerState &p = players[i];
		if (playerOf(i) == nullptr)
			continue;

		if (p.role != REBORN_ROLE_NONE && systemOn(REBORN_SYSTEM_OIL))
		{
			addBarrels(i, advance(&p.giftPart, giftToday(i), frames));
			const Int workerFrames = frames * s_rules->complexWorkers;
			addBarrels(i, advance(&p.complexPart, s_rules->complexBarrels * p.workers, workerFrames));
			pay(i, advance(&p.complexMoneyPart, s_rules->complexMoney * p.workers, workerFrames), MONEY_COMPLEX, FALSE);
			if (systemOn(REBORN_SYSTEM_EMBARGO))
				addBarrels(i, advance(&p.derrickPart, s_rules->derrickBarrels * p.derricksOwned, frames));

			// Auto-buy waits while an embargo keeps it away.
			if (p.autoPending && systemOn(REBORN_SYSTEM_OIL_MARKET) && embargoBy(i, FALSE) < 0)
			{
				p.autoPending = FALSE;
				const Int price = RebornOilPrice(day());
				const Int money = ThePlayerList->getNthPlayer(i)->getMoney()->countMoney();
				Int barrels = smaller(quotaLeft(i), room(i));
				if (price > 0)
					barrels = smaller(barrels, money / price * PRICE_BARRELS + (money % price) * PRICE_BARRELS / price);
				barrels -= barrels % s_rules->quotaStep;
				if (barrels > 0)
					buyOil(i, barrels, TRUE);
			}
		}

		// uranium, for every army
		for (Int m = 0; m < REBORN_MINE_COUNT; ++m)
		{
			if (mineOwners[m] == i)
				p.uranium = smaller(s_rules->uraniumMax, p.uranium + advance(&mineParts[m], s_rules->mineUranium, frames));
		}
	}

	// The well: barrels for the two armies, the price of the game's buying for the others.
	if (wellOwner >= 0 && playerOf(wellOwner) && systemOn(REBORN_SYSTEM_OIL))
	{
		if (players[wellOwner].role != REBORN_ROLE_NONE)
			addBarrels(wellOwner, advance(&wellPart, s_rules->wellBarrels, frames));
		else
			pay(wellOwner, advance(&wellPart, oilRevenue(s_rules->wellBarrels, day()), frames), MONEY_WELL, FALSE);
	}

	for (i = 0; i < MAX_PLAYER_COUNT; ++i)
	{
		PlayerState &p = players[i];
		if (p.barrels > p.capacity)
			p.barrels = p.capacity;
		if (p.role != REBORN_ROLE_NONE && playerOf(i) && p.plants > 0)
		{
			if (!p.toldLow && p.barrels < OIL_LOW_BARRELS)
			{
				p.toldLow = TRUE;
				tell(i, EVENT_OIL_LOW, p.barrels);
			}
			else if (p.barrels > 3 * OIL_LOW_BARRELS)
			{
				p.toldLow = FALSE;
			}
		}
	}
}

void RebornEconomy::updateDayIncome()
{
	const Int frame = dayFrame();
	if (frame % LOGICFRAMES_PER_SECOND != 0)
		return;

	for (size_t k = 0; k < m_survey.dayIncomes.size(); ++k)
	{
		Object *obj = m_survey.dayIncomes[k];
		const Int owner = ownerOf(obj);
		Player *player = playerOf(owner);
		const DayIncomeRule &rule = s_rules->dayIncomes[classify(obj->getTemplate()).dayIncome];
		if (player == nullptr || (frame / LOGICFRAMES_PER_SECOND) % rule.period != 0)
			continue;
		if ((rule.window > 0 && frame >= rule.window * LOGICFRAMES_PER_SECOND) || obj->isDisabled() || !player->getEnergy()->hasSufficientPower())
			continue;

		pay(owner, rule.money, MONEY_DAY_INCOME, FALSE);
		if (obj->isLogicallyVisible() && TheInGameUI != nullptr && TheGameText != nullptr)
		{
			UnicodeString text;
			text.format(TheGameText->fetch("GUI:AddCash"), rule.money);
			Coord3D pos = *obj->getPosition();
			pos.z += 10.0f;
			TheInGameUI->addFloatingText(text, &pos, player->getPlayerColor() | GameMakeColor(0, 0, 0, 230));
		}
	}
}

//-------------------------------------------------------------------------------------------------
// Oil: stores, plants and tankers
//-------------------------------------------------------------------------------------------------

void RebornEconomy::updateStores()
{
	size_t k;
	Int i;

	// Stores that are gone: destroyed or taken ones lose their share of the oil.
	for (i = (Int)stores.size() - 1; i >= 0; --i)
	{
		const StoreState store = stores[i];
		Bool present = FALSE;
		for (k = 0; k < m_survey.stores.size() && !present; ++k)
			present = m_survey.stores[k]->getID() == store.id && ownerOf(m_survey.stores[k]) == store.player;
		if (present)
			continue;

		stores.erase(stores.begin() + i);
		const Object *obj = TheGameLogic->findObjectByID(store.id);
		PlayerState &p = players[store.player];
		if (obj && !obj->isEffectivelyDead() && obj->testStatus(OBJECT_STATUS_SOLD))
		{
			log("STORE sold player=%d", store.player);
			continue;	// only what does not fit any more is lost, below
		}
		const Int before = p.capacity + s_rules->storeBarrels;
		const Int lost = before > 0 ? p.barrels * s_rules->storeBarrels / before : 0;
		p.barrels -= lost;
		log("STORE lost player=%d barrels=%d", store.player, lost);
		tell(store.player, EVENT_STORE_LOST, lost);
	}

	for (k = 0; k < m_survey.stores.size(); ++k)
	{
		Object *obj = m_survey.stores[k];
		Bool known = FALSE;
		for (i = 0; i < (Int)stores.size() && !known; ++i)
			known = stores[i].id == obj->getID();
		if (known)
			continue;

		StoreState store;
		store.id = obj->getID();
		store.player = ownerOf(obj);
		stores.push_back(store);

		// The first store of a player brings a tanker.
		PlayerState &p = players[store.player];
		Player *player = playerOf(store.player);
		if (player && p.role != REBORN_ROLE_NONE && !p.gotTanker)
		{
			p.gotTanker = TRUE;
			const ThingTemplate *tanker = findThing(p.role == REBORN_ROLE_PRODUCER ? s_rules->producerTanker : s_rules->importerTanker);
			if (tanker)
			{
				createUnit(tanker, player, obj);
				log("TANKER free player=%d", store.player);
			}
		}
	}

	for (i = 0; i < MAX_PLAYER_COUNT; ++i)
		players[i].barrels = smaller(players[i].barrels, players[i].capacity);

	// the level of the store, for a gauge: USER_1 from a quarter, USER_2 from three quarters
	for (k = 0; k < m_survey.stores.size() && dayFrame() % LOGICFRAMES_PER_SECOND == 0; ++k)
	{
		Object *obj = m_survey.stores[k];
		const PlayerState &p = players[ownerOf(obj)];
		const Int percent = p.capacity > 0 ? p.barrels * 100 / p.capacity : 0;
		ModelConditionFlags set, clear;
		(percent >= 25 ? set : clear).set(MODELCONDITION_USER_1);
		(percent >= 75 ? set : clear).set(MODELCONDITION_USER_2);
		obj->clearAndSetModelConditionFlags(clear, set);
	}
}

PlantState *RebornEconomy::findPlant( ObjectID id )
{
	for (size_t i = 0; i < plants.size(); ++i)
	{
		if (plants[i].id == id)
			return &plants[i];
	}
	return nullptr;
}

/** Dry: the plant gives no power and gets dark. Burning: model condition USER_1 for the smoke. */
void RebornEconomy::setPlantDry( Object *plant, PlantState *state, Bool isDry )
{
	state->isDry = isDry;
	if (isDry)
	{
		if (!plant->isDisabledByType(DISABLED_SCRIPT_UNDERPOWERED))
			plant->setDisabled(DISABLED_SCRIPT_UNDERPOWERED);
		plant->clearModelConditionState(MODELCONDITION_USER_1);
	}
	else
	{
		plant->clearDisabled(DISABLED_SCRIPT_UNDERPOWERED);
		plant->setModelConditionState(MODELCONDITION_USER_1);
	}
}

void RebornEconomy::updatePlants()
{
	const Int frames = dayFrames();
	const Int tank = s_rules->plantTank * frames;
	size_t k;
	Int i;

	std::vector<Bool> seen(plants.size(), FALSE);
	for (k = 0; k < m_survey.plants.size(); ++k)
	{
		Object *obj = m_survey.plants[k];
		const Int owner = ownerOf(obj);
		Int index = -1;
		for (i = 0; i < (Int)plants.size() && index < 0; ++i)
		{
			if (plants[i].id == obj->getID())
				index = i;
		}
		if (index < 0)
		{
			PlantState fresh;
			fresh.id = obj->getID();
			fresh.oil = 0;
			fresh.isDry = FALSE;
			plants.push_back(fresh);
			seen.push_back(FALSE);
			index = (Int)plants.size() - 1;
			if (players[owner].role != REBORN_ROLE_NONE)
				setPlantDry(obj, &plants[index], TRUE);	// a new plant has an empty tank
		}
		seen[index] = TRUE;
		PlantState *state = &plants[index];

		// The plants of the other armies need no oil.
		if (players[owner].role == REBORN_ROLE_NONE || playerOf(owner) == nullptr)
		{
			if (state->isDry)
				setPlantDry(obj, state, FALSE);
			continue;
		}
		PlayerState &p = players[owner];
		++p.plants;

		const Bool wasBurning = !state->isDry;
		if (!state->isDry)
		{
			state->oil -= s_rules->plantBarrels * TICK_FRAMES;
			if (state->oil <= 0)
			{
				state->oil = 0;
				setPlantDry(obj, state, TRUE);
			}
		}
		else if (state->oil >= PLANT_RESTART_BARRELS * frames || (state->oil >= tank && tank > 0))
		{
			setPlantDry(obj, state, FALSE);
		}

		if (state->isDry)
		{
			++p.plantsDry;
			if (wasBurning && !p.toldOut)
			{
				p.toldOut = TRUE;
				log("PLANT dry player=%d plant=%d", owner, (Int)obj->getID());
				tell(owner, EVENT_OIL_OUT);
			}
		}
	}

	for (i = (Int)plants.size() - 1; i >= 0; --i)
	{
		if (!seen[i])
			plants.erase(plants.begin() + i);
	}

	for (i = 0; i < MAX_PLAYER_COUNT; ++i)
	{
		PlayerState &p = players[i];
		if (p.plantsDry == 0)
			p.toldOut = FALSE;

		// Without any store the palace fills the tanks itself, the emptiest first.
		if (p.stores > 0 || p.palace == INVALID_ID || p.plants == 0 || playerOf(i) == nullptr)
			continue;
		while (p.barrels > 0)
		{
			PlantState *emptiest = nullptr;
			for (k = 0; k < m_survey.plants.size(); ++k)
			{
				if (ownerOf(m_survey.plants[k]) != i)
					continue;
				PlantState *state = findPlant(m_survey.plants[k]->getID());
				if (state && state->oil + frames <= tank && (emptiest == nullptr || state->oil < emptiest->oil))
					emptiest = state;
			}
			if (emptiest == nullptr)
				break;
			const Int give = smaller(p.barrels, smaller(10, (tank - emptiest->oil) / frames));
			emptiest->oil += give * frames;
			p.barrels -= give;
		}
	}
}

/** The store (or the palace, without a store) nearest to an object */
Object *RebornEconomy::nearestStore( Int index, const Object *obj )
{
	Object *best = nullptr;
	Real bestDistance = 0.0f;
	const std::vector<Object *> &list = players[index].stores > 0 ? m_survey.stores : m_survey.palaces;
	for (size_t k = 0; k < list.size(); ++k)
	{
		if (ownerOf(list[k]) != index)
			continue;
		const Real distance = distanceTo(obj, list[k]->getPosition());
		if (best == nullptr || distance < bestDistance)
		{
			best = list[k];
			bestDistance = distance;
		}
	}
	return best;
}

/** The plant of a player that needs the most oil, counting what other tankers bring it already */
Object *RebornEconomy::neediestPlant( Int index, const Object *tanker, ObjectID *goal )
{
	const Int frames = dayFrames();
	const Int tank = s_rules->plantTank * frames;
	Object *best = nullptr;
	Int bestNeed = 0;
	for (size_t k = 0; k < m_survey.plants.size(); ++k)
	{
		Object *obj = m_survey.plants[k];
		const PlantState *state = findPlant(obj->getID());
		if (ownerOf(obj) != index || state == nullptr)
			continue;
		Int need = (tank - state->oil) / frames;
		for (size_t t = 0; t < tankers.size(); ++t)
		{
			if (tankers[t].goal == obj->getID() && tankers[t].id != tanker->getID())
				need -= tankers[t].load;
		}
		if (need > bestNeed)
		{
			best = obj;
			bestNeed = need;
		}
	}
	if (goal)
		*goal = best ? best->getID() : INVALID_ID;
	return best;
}

/** Drives a vehicle to the side of a building that faces it. Every try starts at another side. */
Bool RebornEconomy::sendTo( Object *vehicle, const Object *building, Int tries )
{
	AIUpdateInterface *ai = vehicle->getAIUpdateInterface();
	if (ai == nullptr)
		return FALSE;

	const Coord3D *from = building->getPosition();
	const Real dx = vehicle->getPosition()->x - from->x;
	const Real dy = vehicle->getPosition()->y - from->y;

	FindPositionOptions options;
	options.minRadius = radiusOf(building) + radiusOf(vehicle) * 0.5f + 5.0f;
	options.maxRadius = options.minRadius + 80.0f;
	options.startAngle = WWMath::Atan2(dy, dx) + tries * 1.3f;
	options.flags = FPF_IGNORE_ALLY_OR_NEUTRAL_UNITS;
	options.relationshipObject = vehicle;
	options.ignoreObject = vehicle;
	options.sourceToPathToDest = vehicle;

	Coord3D goal;
	if (!ThePartitionManager->findPositionAround(from, &options, &goal))
		goal = *from;
	ai->aiMoveToPosition(&goal, CMD_FROM_AI);
	return TRUE;
}

void RebornEconomy::updateTankers()
{
	const Int frames = dayFrames();
	const Int tank = s_rules->plantTank * frames;
	size_t k;
	Int i;

	std::vector<Bool> seen(tankers.size(), FALSE);
	for (k = 0; k < m_survey.tankers.size(); ++k)
	{
		Object *obj = m_survey.tankers[k];
		const Int owner = ownerOf(obj);
		PlayerState &p = players[owner];
		if (p.role == REBORN_ROLE_NONE || playerOf(owner) == nullptr)
			continue;

		Int index = -1;
		for (i = 0; i < (Int)tankers.size() && index < 0; ++i)
		{
			if (tankers[i].id == obj->getID())
				index = i;
		}
		if (index < 0)
		{
			TankerState fresh;
			fresh.id = obj->getID();
			fresh.load = 0;
			fresh.goal = INVALID_ID;
			fresh.wait = 0;
			fresh.tries = 0;
			tankers.push_back(fresh);
			seen.push_back(FALSE);
			index = (Int)tankers.size() - 1;
			if (obj->getAIUpdateInterface())
				obj->getAIUpdateInterface()->setIsRecruitable(FALSE);
		}
		seen[index] = TRUE;
		TankerState *t = &tankers[index];

		++p.tankers;
		if (t->load > 0)
			++p.tankersLoaded;

		// loaded: a status for the death modules, a model condition for the look
		const Bool loaded = t->load > 0;
		if (obj->testStatus(OBJECT_STATUS_RIDER7) != loaded)
		{
			obj->setStatus(MAKE_OBJECT_STATUS_MASK(OBJECT_STATUS_RIDER7), loaded);
			if (loaded)
				obj->setModelConditionState(MODELCONDITION_CARRYING);
			else
				obj->clearModelConditionState(MODELCONDITION_CARRYING);
		}

		AIUpdateInterface *ai = obj->getAIUpdateInterface();
		if (ai == nullptr)
			continue;

		// A direct order of the player goes first. When it is done the tanker goes on by itself.
		if (ai->getLastCommandSource() == CMD_FROM_PLAYER && !ai->isIdle())
		{
			t->goal = INVALID_ID;
			t->wait = 0;
			continue;
		}
		if (t->wait > 0)
		{
			--t->wait;
			continue;
		}

		if (t->load == 0)
		{
			Object *source = nearestStore(owner, obj);
			if (source == nullptr)
				continue;
			if (isNear(obj, source, NEAR_DISTANCE))
			{
				t->tries = 0;
				ObjectID plantId;
				neediestPlant(owner, obj, &plantId);
				const PlantState *state = findPlant(plantId);
				const Int need = state ? (tank - state->oil) / frames : 0;
				if (need >= TANKER_MIN_ROOM && p.barrels >= TANKER_MIN_LOAD)
				{
					t->load = smaller(s_rules->tankerBarrels, p.barrels);
					p.barrels -= t->load;
					t->wait = 2 * SECOND_TICKS;
					t->goal = INVALID_ID;
					log("TANKER load player=%d tanker=%d barrels=%d", owner, (Int)obj->getID(), t->load);
				}
			}
			else if (ai->isIdle() || t->goal != source->getID())
			{
				sendTo(obj, source, t->tries++);
				t->goal = source->getID();
			}
		}
		else
		{
			Object *plant = findObject(t->goal);
			PlantState *state = plant ? findPlant(plant->getID()) : nullptr;
			if (state == nullptr || state->oil + frames > tank)
			{
				plant = neediestPlant(owner, obj, nullptr);
				state = plant ? findPlant(plant->getID()) : nullptr;
			}
			if (state == nullptr)
				continue;	// everything is full: wait, with the oil on board

			if (isNear(obj, plant, NEAR_DISTANCE))
			{
				const Int give = smaller(t->load, (tank - state->oil) / frames);
				state->oil += give * frames;
				t->load -= give;
				t->wait = 2 * SECOND_TICKS;
				t->goal = INVALID_ID;
				t->tries = 0;
				log("TANKER unload player=%d tanker=%d plant=%d barrels=%d", owner, (Int)obj->getID(), (Int)plant->getID(), give);
			}
			else if (ai->isIdle() || t->goal != plant->getID())
			{
				sendTo(obj, plant, t->tries++);
				t->goal = plant->getID();
			}
		}
	}

	for (i = (Int)tankers.size() - 1; i >= 0; --i)
	{
		if (!seen[i])
		{
			if (tankers[i].load > 0)
				log("TANKER lost tanker=%d barrels=%d", (Int)tankers[i].id, tankers[i].load);
			tankers.erase(tankers.begin() + i);
		}
	}
}

//-------------------------------------------------------------------------------------------------
// People round the producer's palace
//-------------------------------------------------------------------------------------------------

const CampState &RebornEconomy::findCamp( const Object *palace )
{
	for (size_t i = 0; i < camps.size(); ++i)
	{
		if (camps[i].palace == palace->getID())
			return camps[i];
	}

	CampState camp;
	camp.palace = palace->getID();
	const ThingTemplate *campThing = findThing(s_rules->campObject);
	for (Int k = 0; k < 2; ++k)
	{
		const Real angle = palace->getOrientation() + (k == 0 ? 1.0f : -1.0f) * PI / 3.0f;
		const Real distance = radiusOf(palace) + s_rules->campDistance;
		Coord3D wanted = *palace->getPosition();
		wanted.x += distance * Cos(angle);
		wanted.y += distance * Sin(angle);

		FindPositionOptions options;
		options.maxRadius = 60.0f;
		options.startAngle = angle;
		if (!ThePartitionManager->findPositionAround(&wanted, &options, &camp.places[k]))
			camp.places[k] = wanted;
		camp.places[k].z = TheTerrainLogic->getGroundHeight(camp.places[k].x, camp.places[k].y);

		if (campThing)
		{
			Object *fire = TheThingFactory->newObject(campThing, ThePlayerList->getNeutralPlayer()->getDefaultTeam());
			fire->setPosition(&camp.places[k]);
		}
	}
	camps.push_back(camp);
	return camps.back();
}

void RebornEconomy::walkTo( Object *person, const Coord3D &center, Real minimum, Real maximum )
{
	AIUpdateInterface *ai = person->getAIUpdateInterface();
	if (ai == nullptr)
		return;
	const Real angle = GameLogicRandomValueReal(0.0f, TWO_PI);
	const Real distance = GameLogicRandomValueReal(minimum, maximum);
	Coord3D goal = center;
	goal.x += distance * Cos(angle);
	goal.y += distance * Sin(angle);
	goal.z = TheTerrainLogic->getGroundHeight(goal.x, goal.y);
	ai->aiMoveToPosition(&goal, CMD_FROM_AI);
}

/** Inside the complex for a while: not drawn, not a target */
void RebornEconomy::showPerson( Object *person, Bool visible )
{
	person->setStatus(MAKE_OBJECT_STATUS_MASK2(OBJECT_STATUS_MASKED, OBJECT_STATUS_UNSELECTABLE), !visible);
	if (person->getDrawable())
		person->getDrawable()->setDrawableHidden(!visible);
}

void RebornEconomy::updatePeople()
{
	size_t k;
	Int i;

	// who is there
	std::vector<Bool> seen(people.size(), FALSE);
	for (k = 0; k < m_survey.persons.size(); ++k)
	{
		Object *obj = m_survey.persons[k];
		Bool known = FALSE;
		for (i = 0; i < (Int)people.size() && !known; ++i)
		{
			if (people[i].id == obj->getID())
			{
				known = TRUE;
				seen[i] = TRUE;
			}
		}
		if (!known)
		{
			PersonState fresh;
			fresh.id = obj->getID();
			fresh.complex = INVALID_ID;
			fresh.doing = PERSON_IDLE;
			fresh.camp = (Int)obj->getID() % 2;
			fresh.wait = 0;
			people.push_back(fresh);
			seen.push_back(TRUE);
			if (obj->getAIUpdateInterface())
				obj->getAIUpdateInterface()->setIsRecruitable(FALSE);
		}
	}
	for (i = (Int)people.size() - 1; i >= 0; --i)
	{
		if (!seen[i])
			people.erase(people.begin() + i);
	}

	// every finished complex of a producer gets its workers from the idle people
	for (k = 0; k < m_survey.complexes.size(); ++k)
	{
		const Object *complex = m_survey.complexes[k];
		const Int owner = ownerOf(complex);
		if (players[owner].role != REBORN_ROLE_PRODUCER)
			continue;
		Int assigned = 0;
		for (i = 0; i < (Int)people.size(); ++i)
		{
			if (people[i].doing != PERSON_IDLE && people[i].complex == complex->getID())
				++assigned;
		}
		for (i = 0; i < (Int)people.size() && assigned < s_rules->complexWorkers; ++i)
		{
			PersonState &person = people[i];
			const Object *obj = findObject(person.id);
			if (person.doing == PERSON_IDLE && obj && ownerOf(obj) == owner)
			{
				person.doing = PERSON_WALKING;
				person.complex = complex->getID();
				person.wait = 0;
				++assigned;
			}
		}
	}

	for (i = 0; i < (Int)people.size(); ++i)
	{
		PersonState &person = people[i];
		Object *obj = findObject(person.id);
		if (obj == nullptr)
			continue;
		const Int owner = ownerOf(obj);
		PlayerState &p = players[owner];
		AIUpdateInterface *ai = obj->getAIUpdateInterface();
		Object *complex = findObject(person.complex);
		if (person.doing != PERSON_IDLE && (complex == nullptr || ownerOf(complex) != owner || !isFinished(complex)))
		{
			if (person.doing == PERSON_INSIDE)
				showPerson(obj, TRUE);
			person.doing = PERSON_IDLE;
			person.complex = INVALID_ID;
			person.wait = 0;
		}

		switch (person.doing)
		{
			case PERSON_IDLE:
			{
				++p.idlePeople;
				const Object *palace = findObject(p.palace);
				if (palace == nullptr || ai == nullptr)
					break;
				if (person.wait > 0)
				{
					--person.wait;
					break;
				}
				if (!ai->isIdle())
					break;
				const CampState &camp = findCamp(palace);
				if (GameLogicRandomValue(0, 2) == 0)
					ai->aiFacePosition(&camp.places[person.camp], CMD_FROM_AI);
				else
					walkTo(obj, camp.places[person.camp], 8.0f, 30.0f);
				person.wait = GameLogicRandomValue(3, 10) * SECOND_TICKS;
				break;
			}

			case PERSON_WALKING:
				if (isNear(obj, complex, 25.0f))
				{
					person.doing = PERSON_WORKING;
					person.wait = GameLogicRandomValue(2, 6) * SECOND_TICKS;
				}
				else if (ai && ai->isIdle())
				{
					walkTo(obj, *complex->getPosition(), radiusOf(complex) + 5.0f, radiusOf(complex) + 20.0f);
				}
				break;

			case PERSON_WORKING:
				if (--person.wait > 0)
					break;
				if (GameLogicRandomValue(0, 2) == 0)
				{
					person.doing = PERSON_INSIDE;
					showPerson(obj, FALSE);
					person.wait = GameLogicRandomValue(5, 12) * SECOND_TICKS;
				}
				else
				{
					walkTo(obj, *complex->getPosition(), radiusOf(complex) + 3.0f, radiusOf(complex) + 15.0f);
					person.wait = GameLogicRandomValue(4, 8) * SECOND_TICKS;
				}
				break;

			case PERSON_INSIDE:
				if (--person.wait <= 0)
				{
					showPerson(obj, TRUE);
					person.doing = PERSON_WORKING;
					person.wait = 1;
				}
				break;
		}
	}

	// count the workers who have arrived, at most as many as a complex needs
	for (k = 0; k < m_survey.complexes.size(); ++k)
	{
		const Object *complex = m_survey.complexes[k];
		Int arrived = 0;
		for (i = 0; i < (Int)people.size(); ++i)
		{
			if (people[i].complex == complex->getID() && (people[i].doing == PERSON_WORKING || people[i].doing == PERSON_INSIDE))
				++arrived;
		}
		players[ownerOf(complex)].workers += smaller(arrived, s_rules->complexWorkers);
	}

	// one more person every few seconds, up to the number of idle ones
	for (i = 0; i < MAX_PLAYER_COUNT; ++i)
	{
		PlayerState &p = players[i];
		Player *player = playerOf(i);
		const Object *palace = findObject(p.palace);
		if (player == nullptr || p.role != REBORN_ROLE_PRODUCER || palace == nullptr || s_rules->persons.empty())
			continue;
		if (p.nextPersonFrame == 0)
			p.nextPersonFrame = now() + s_rules->personSeconds * LOGICFRAMES_PER_SECOND;
		if (now() < p.nextPersonFrame || p.idlePeople >= s_rules->personMax)
			continue;
		p.nextPersonFrame = now() + s_rules->personSeconds * LOGICFRAMES_PER_SECOND;
		const ThingTemplate *look = findThing(s_rules->persons[p.personCount % s_rules->persons.size()]);
		++p.personCount;
		if (look)
		{
			createUnit(look, player, palace);
			++p.idlePeople;
		}
	}
}

//-------------------------------------------------------------------------------------------------
// Uranium: silos and the auction
//-------------------------------------------------------------------------------------------------

void RebornEconomy::updateSilos()
{
	const Int frames = dayFrames();
	size_t k;
	Int i;

	std::vector<Bool> seen(silos.size(), FALSE);
	for (k = 0; k < m_survey.silos.size(); ++k)
	{
		Object *obj = m_survey.silos[k];
		const Int owner = ownerOf(obj);
		PlayerState &p = players[owner];
		if (playerOf(owner) == nullptr)
			continue;

		const SiloRule &rule = s_rules->silos[classify(obj->getTemplate()).silo];
		const SpecialPowerTemplate *power = TheSpecialPowerStore->findSpecialPowerTemplate(rule.power);
		SpecialPowerModuleInterface *module = power ? obj->getSpecialPowerModule(power) : nullptr;
		if (module == nullptr)
			continue;

		Int index = -1;
		for (i = 0; i < (Int)silos.size() && index < 0; ++i)
		{
			if (silos[i].id == obj->getID())
				index = i;
		}
		if (index < 0)
		{
			SiloState fresh;
			fresh.id = obj->getID();
			fresh.fuel = 0;
			fresh.isStopped = FALSE;
			silos.push_back(fresh);
			seen.push_back(FALSE);
			index = (Int)silos.size() - 1;
		}
		seen[index] = TRUE;
		SiloState *silo = &silos[index];

		++p.silos;
		const UnsignedInt readyFrame = module->getReadyFrame();
		const Int daysLeft = readyFrame > now() ? (Int)((readyFrame - now() + frames - 1) / frames) : 0;
		if (p.siloDaysLeft < 0 || daysLeft < p.siloDaysLeft)
			p.siloDaysLeft = daysLeft;

		if (module->isReady())
		{
			if (silo->isStopped)
			{
				silo->isStopped = FALSE;
				obj->clearDisabled(DISABLED_SCRIPT_UNDERPOWERED);
			}
			continue;
		}

		// Stopped by something else (no power, EMP...): no uranium is used.
		DisabledMaskType others = obj->getDisabledFlags();
		others.set(DISABLED_SCRIPT_UNDERPOWERED, FALSE);
		if (others.any())
			continue;

		++p.silosCounting;
		if (silo->fuel <= 0)
		{
			if (p.uranium >= s_rules->siloUranium)
			{
				p.uranium -= s_rules->siloUranium;
				silo->fuel += frames;
				log("SILO paid player=%d silo=%d uranium=%d left=%d", owner, (Int)obj->getID(), s_rules->siloUranium, p.uranium);
				if (silo->isStopped)
				{
					silo->isStopped = FALSE;
					obj->clearDisabled(DISABLED_SCRIPT_UNDERPOWERED);
					tell(owner, EVENT_URANIUM_BACK);
				}
			}
			else if (!silo->isStopped)
			{
				silo->isStopped = TRUE;
				obj->setDisabled(DISABLED_SCRIPT_UNDERPOWERED);
				log("SILO stopped player=%d silo=%d uranium=%d", owner, (Int)obj->getID(), p.uranium);
				tell(owner, EVENT_URANIUM_OUT);
			}
		}

		if (silo->isStopped)
			++p.silosStopped;
		else
			silo->fuel -= TICK_FRAMES;
	}

	for (i = (Int)silos.size() - 1; i >= 0; --i)
	{
		if (!seen[i])
		{
			Object *obj = findObject(silos[i].id);
			if (obj && silos[i].isStopped)
				obj->clearDisabled(DISABLED_SCRIPT_UNDERPOWERED);	// sold, or its owner is gone
			silos.erase(silos.begin() + i);
		}
	}
}

void RebornEconomy::updateAuction()
{
	if (!auctionOpen || dayFrame() < s_rules->auctionSeconds * LOGICFRAMES_PER_SECOND)
		return;

	auctionOpen = FALSE;
	if (historyCount == REBORN_PRICE_HISTORY)
	{
		memmove(history, history + 1, sizeof(history) - sizeof(history[0]));
		--historyCount;
	}
	history[historyCount++] = auctionBidder >= 0 ? auctionBid : 0;

	if (auctionBidder >= 0 && playerOf(auctionBidder))
	{
		PlayerState &p = players[auctionBidder];
		p.uranium = smaller(s_rules->uraniumMax, p.uranium + s_rules->auctionAmount);
		log("AUCTION won player=%d price=%d uranium=%d", auctionBidder, auctionBid, p.uranium);
		tell(auctionBidder, EVENT_AUCTION_WON, auctionBid);
	}
	else
	{
		log("AUCTION no bid");
	}
	auctionBidder = -1;
	auctionBid = 0;
}

/** Gives the bid back to a bidder who has come under embargo. */
void RebornEconomy::cutOffBidder()
{
	if (auctionBidder >= 0 && embargoBy(auctionBidder, TRUE) >= 0)
	{
		pay(auctionBidder, auctionBid, MONEY_AUCTION, FALSE);
		tell(auctionBidder, EVENT_OUTBID, auctionBid);
		auctionBidder = -1;
		auctionBid = 0;
	}
}

//-------------------------------------------------------------------------------------------------
// Making things
//-------------------------------------------------------------------------------------------------

/** A unit beside an object, finished, for a player */
Object *RebornEconomy::createUnit( const ThingTemplate *thing, Player *player, const Object *beside )
{
	Coord3D pos = *beside->getPosition();
	FindPositionOptions options;
	options.minRadius = radiusOf(beside) + 5.0f;
	options.maxRadius = options.minRadius + 150.0f;
	options.startAngle = beside->getOrientation();
	ThePartitionManager->findPositionAround(beside->getPosition(), &options, &pos);

	Object *obj = TheThingFactory->newObject(thing, player->getDefaultTeam());
	obj->setOrientation(beside->getOrientation());
	obj->setPosition(&pos);
	for (BehaviorModule **m = obj->getBehaviorModules(); *m; ++m)
	{
		CreateModuleInterface *create = (*m)->getCreate();
		if (create)
			create->onBuildComplete();
	}
	if (obj->isKindOf(KINDOF_IMMOBILE))
		TheAI->pathfinder()->addObjectToPathfindMap(obj);
	return obj;
}

/** A finished building on free legal ground near the home of a player */
Object *RebornEconomy::createBuilding( const ThingTemplate *thing, Player *player )
{
	const Object *center = home(player->getPlayerIndex());
	if (center == nullptr)
		return nullptr;

	const Real angle = center->getOrientation();
	const Real start = radiusOf(center) + thing->getTemplateGeometryInfo().getBoundingCircleRadius() + 20.0f;
	Object *made = nullptr;
	for (Real ring = start; ring < start + 700.0f && made == nullptr; ring += 25.0f)
	{
		const Int samples = REAL_TO_INT(TWO_PI * ring / 40.0f) + 1;
		for (Int s = 0; s < samples && made == nullptr; ++s)
		{
			const Real direction = angle + TWO_PI * s / samples;
			Coord3D pos = *center->getPosition();
			pos.x += ring * Cos(direction);
			pos.y += ring * Sin(direction);
			pos.z = TheTerrainLogic->getGroundHeight(pos.x, pos.y);
			if (TheBuildAssistant->isLocationLegalToBuild(&pos, thing, angle,
					BuildAssistant::TERRAIN_RESTRICTIONS | BuildAssistant::NO_OBJECT_OVERLAP, nullptr, player) == LBC_OK)
				made = TheBuildAssistant->buildObjectNow(nullptr, thing, &pos, angle, player);
		}
	}
	TheTerrainVisual->removeAllBibs();
	return made;
}

//-------------------------------------------------------------------------------------------------
// Oil market
//-------------------------------------------------------------------------------------------------

void RebornEconomy::buyOil( Int index, Int barrels, Bool isAuto )
{
	PlayerState &p = players[index];
	if (playerOf(index) == nullptr || p.role == REBORN_ROLE_NONE)
		return;
	if (barrels <= 0 || barrels % s_rules->quotaStep != 0 || barrels > s_rules->dailyQuota)
	{
		tell(index, EVENT_REFUSED_QUOTA);
		return;
	}
	if (embargoBy(index, FALSE) >= 0)
	{
		tell(index, EVENT_REFUSED_EMBARGO);
		return;
	}
	if (barrels > quotaLeft(index))
	{
		tell(index, EVENT_REFUSED_QUOTA);
		return;
	}
	if (barrels > room(index))
	{
		tell(index, EVENT_REFUSED_ROOM);
		return;
	}
	const Int cost = oilCost(barrels, RebornOilPrice(day()));
	if (!charge(index, cost, MONEY_OIL_BOUGHT))
	{
		tell(index, EVENT_REFUSED_MONEY);
		return;
	}
	p.boughtToday += barrels;
	if (isAuto)
		p.autoBoughtToday += barrels;
	addBarrels(index, barrels);
	log("OIL bought player=%d barrels=%d cost=%d auto=%d", index, barrels, cost, (Int)isAuto);
	tell(index, EVENT_OIL_BOUGHT, barrels, cost);

	// The share of the producers: never for the buyer himself. Allies of the buyer get together at most
	// what the game would pay back for the oil, so that two allies cannot make money out of nothing by
	// buying and selling back.
	Int producers = 0, allied = 0;
	Int i;
	for (i = 0; i < MAX_PLAYER_COUNT; ++i)
	{
		if (i != index && players[i].role == REBORN_ROLE_PRODUCER && playerOf(i))
		{
			++producers;
			if (areAllies(i, index))
				++allied;
		}
	}
	if (producers == 0)
		return;
	const Int share = cost * s_rules->producerShare / 100 / producers;
	const Int alliedCap = allied > 0 ? cost * (100 - s_rules->sellBackPercent) / 100 / allied : 0;
	for (i = 0; i < MAX_PLAYER_COUNT; ++i)
	{
		if (i == index || players[i].role != REBORN_ROLE_PRODUCER || playerOf(i) == nullptr)
			continue;
		const Int money = areAllies(i, index) ? smaller(share, alliedCap) : share;
		pay(i, money, MONEY_SHARE, FALSE);
		players[i].sharedMoneyToday += money;
		log("SHARE producer=%d buyer=%d money=%d", i, index, money);
	}
}

void RebornEconomy::sellOil( Int index, Int barrels )
{
	PlayerState &p = players[index];
	if (playerOf(index) == nullptr || p.role == REBORN_ROLE_NONE || barrels <= 0 || barrels > MAX_OFFER_BARRELS)
		return;
	if (barrels > p.barrels)
	{
		tell(index, EVENT_REFUSED_STOCK);
		return;
	}
	const Int revenue = oilRevenue(barrels, day());
	if (revenue <= 0)
		return;
	p.barrels -= barrels;

	// A producer gives a part to the importers, who are no allies of his; or keeps it all without them.
	Int kept = revenue;
	if (p.role == REBORN_ROLE_PRODUCER)
	{
		Int importers = 0;
		Int i;
		for (i = 0; i < MAX_PLAYER_COUNT; ++i)
		{
			if (i != index && players[i].role == REBORN_ROLE_IMPORTER && playerOf(i))
				++importers;
		}
		if (importers > 0)
		{
			const Int share = revenue * s_rules->importerShare / 100 / importers;
			for (i = 0; i < MAX_PLAYER_COUNT; ++i)
			{
				if (i != index && players[i].role == REBORN_ROLE_IMPORTER && playerOf(i))
				{
					pay(i, share, MONEY_IMPORTER_SHARE, FALSE);
					kept -= share;
					log("SHARE importer=%d seller=%d money=%d", i, index, share);
				}
			}
		}
	}
	pay(index, kept, MONEY_OIL_SOLD, TRUE);
	log("OIL sold player=%d barrels=%d revenue=%d kept=%d", index, barrels, revenue, kept);
	tell(index, EVENT_OIL_SOLD, barrels, kept);
}

void RebornEconomy::offerOil( Int index, Bool isWanted, Int barrels, Int cents )
{
	PlayerState &p = players[index];
	if (playerOf(index) == nullptr || p.role == REBORN_ROLE_NONE)
		return;
	if (barrels <= 0 || barrels > MAX_OFFER_BARRELS || cents <= 0 || cents > MAX_CENTS)
		return;
	Int count = 0;
	for (size_t i = 0; i < oilOrders.size(); ++i)
	{
		if (oilOrders[i].playerIndex == index)
			++count;
	}
	if (count >= MAX_OFFERS)
		return;

	if (!isWanted)
	{
		if (barrels > p.barrels)
		{
			tell(index, EVENT_REFUSED_STOCK);
			return;
		}
		p.barrels -= barrels;
	}
	else if (!charge(index, offerCost(barrels, cents), MONEY_TRADE_OUT))
	{
		tell(index, EVENT_REFUSED_MONEY);
		return;
	}

	RebornOilOrder order;
	order.id = nextId++;
	order.playerIndex = index;
	order.isWanted = isWanted;
	order.barrels = barrels;
	order.centsPerBarrel = cents;
	oilOrders.push_back(order);
	log("OFFER oil id=%d player=%d wanted=%d barrels=%d cents=%d", order.id, index, (Int)isWanted, barrels, cents);
}

void RebornEconomy::takeOil( Int index, Int id )
{
	Int at = -1;
	for (Int i = 0; i < (Int)oilOrders.size() && at < 0; ++i)
	{
		if (oilOrders[i].id == id)
			at = i;
	}
	if (at < 0 || playerOf(index) == nullptr)
	{
		tell(index, EVENT_REFUSED_GONE);
		return;
	}
	const RebornOilOrder order = oilOrders[at];
	const Int cost = offerCost(order.barrels, order.centsPerBarrel);
	const Int owner = order.playerIndex;

	// one's own: back to where it came from
	if (owner == index)
	{
		oilOrders.erase(oilOrders.begin() + at);
		if (order.isWanted)
			pay(index, cost, MONEY_TRADE_OUT, FALSE);
		else
			addBarrels(index, order.barrels);
		log("OFFER taken back id=%d player=%d", order.id, index);
		return;
	}

	if (players[index].role == REBORN_ROLE_NONE)
		return;
	if (playerOf(owner) == nullptr)
	{
		oilOrders.erase(oilOrders.begin() + at);
		tell(index, EVENT_REFUSED_GONE);
		return;
	}

	if (!order.isWanted)
	{
		// the taker buys
		if (room(index) < order.barrels)
		{
			tell(index, EVENT_REFUSED_ROOM);
			return;
		}
		if (!charge(index, cost, MONEY_TRADE_OUT))
		{
			tell(index, EVENT_REFUSED_MONEY);
			return;
		}
		addBarrels(index, order.barrels);
		pay(owner, cost, MONEY_TRADE_IN, TRUE);
	}
	else
	{
		// the taker sells, the money is waiting
		if (players[index].barrels < order.barrels)
		{
			tell(index, EVENT_REFUSED_STOCK);
			return;
		}
		if (room(owner) < order.barrels)
		{
			tell(index, EVENT_REFUSED_ROOM);
			return;
		}
		players[index].barrels -= order.barrels;
		addBarrels(owner, order.barrels);
		pay(index, cost, MONEY_TRADE_IN, TRUE);
	}
	oilOrders.erase(oilOrders.begin() + at);
	log("OFFER done id=%d owner=%d taker=%d wanted=%d barrels=%d money=%d", order.id, owner, index, (Int)order.isWanted, order.barrels, cost);
	tell(owner, order.isWanted ? EVENT_OIL_BOUGHT : EVENT_OIL_SOLD, order.barrels, cost);
	tell(index, order.isWanted ? EVENT_OIL_SOLD : EVENT_OIL_BOUGHT, order.barrels, cost);
}

//-------------------------------------------------------------------------------------------------
// Arms market
//-------------------------------------------------------------------------------------------------

Bool RebornEconomy::canSell( const Object *obj, Int index ) const
{
	if (isGone(obj) || ownerOf(obj) != index || !isFinished(obj) || obj->isContained())
		return FALSE;
	if (obj->isDisabledByType(DISABLED_UNMANNED) || obj->isDisabledByType(DISABLED_HELD))
		return FALSE;
	return TRUE;
}

/** An object of this kind that the player owns and has not offered yet, the oldest first */
Object *RebornEconomy::findGoods( Int index, const ThingTemplate *thing ) const
{
	Object *best = nullptr;
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (!canSell(obj, index) || !obj->getTemplate()->isEquivalentTo(thing))
			continue;
		if (best && best->getID() < obj->getID())
			continue;
		Bool offered = FALSE;
		for (size_t i = 0; i < goodsDetails.size() && !offered; ++i)
			offered = goodsDetails[i].object == obj->getID();
		if (!offered)
			best = obj;
	}
	return best;
}

Bool RebornEconomy::isHaulerFree( Int index, RebornHaulerKind hauler ) const
{
	if (index < 0)
		return TRUE;	// the game has as many as it needs
	for (size_t i = 0; i < deliveries.size(); ++i)
	{
		if (deliveries[i].fromPlayer == index && deliveryDetails[i].hauler == hauler)
			return FALSE;
	}
	return TRUE;
}

void RebornEconomy::removeGoodsOrder( Int i )
{
	log("OFFER goods removed id=%d player=%d", goodsOrders[i].id, goodsOrders[i].playerIndex);
	goodsOrders.erase(goodsOrders.begin() + i);
	goodsDetails.erase(goodsDetails.begin() + i);
}

void RebornEconomy::removeDelivery( Int i )
{
	deliveries.erase(deliveries.begin() + i);
	deliveryDetails.erase(deliveryDetails.begin() + i);
}

void RebornEconomy::sellGoods( Int index, Int templateId, Int price )
{
	const ThingTemplate *thing = TheThingFactory->findByTemplateID((UnsignedShort)templateId);
	if (playerOf(index) == nullptr || thing == nullptr || price <= 0 || price > MAX_PRICE)
		return;
	const GoodsRule *rule = goodsRule(thing);
	if (rule == nullptr)
		return;
	Int count = 0;
	for (size_t i = 0; i < goodsOrders.size(); ++i)
	{
		if (goodsOrders[i].playerIndex == index)
			++count;
	}
	if (count >= MAX_OFFERS)
		return;
	Object *obj = findGoods(index, thing);
	if (obj == nullptr)
	{
		tell(index, EVENT_REFUSED_STOCK);
		return;
	}

	RebornGoodsOrder order;
	order.id = nextId++;
	order.playerIndex = index;
	order.thing = obj->getTemplate();
	order.kind = rule->kind;
	order.hauler = rule->hauler;
	order.price = price;
	const BodyModuleInterface *body = obj->getBodyModule();
	order.healthPercent = body->getMaxHealth() > 0.0f ? REAL_TO_INT(body->getHealth() * 100.0f / body->getMaxHealth()) : 100;
	order.deliverySeconds = 0;
	goodsOrders.push_back(order);
	GoodsDetail detail;
	detail.object = obj->getID();
	goodsDetails.push_back(detail);
	log("OFFER goods id=%d player=%d object=%s unit=%d price=%d", order.id, index, thing->getName().str(), (Int)obj->getID(), price);
}

/** The seller's object leaves the map and comes back on a truck for the buyer. The money is held already;
	without a building of the buyer it goes back to him and the seller keeps the goods. */
Bool RebornEconomy::sendGoods( Object *goods, Int seller, Int buyer, Int price )
{
	const ThingTemplate *thing = goods->getTemplate();
	const GoodsRule *rule = goodsRule(thing);
	if (rule == nullptr || home(buyer) == nullptr)
	{
		log("GOODS not sent: buyer=%d has no building", buyer);
		tell(buyer, EVENT_REFUSED_ROOM);
		return FALSE;
	}
	const BodyModuleInterface *body = goods->getBodyModule();
	const Int health = body->getMaxHealth() > 0.0f ? larger(1, REAL_TO_INT(body->getHealth() * 100.0f / body->getMaxHealth())) : 100;
	const Int veterancy = goods->getVeterancyLevel();

	if (goods->getContain())
		goods->getContain()->removeAllContained(FALSE);
	TheGameLogic->destroyObject(goods);

	startDelivery(thing, *rule, seller, buyer, price, health, veterancy);
	tell(seller, EVENT_GOODS_SOLD, price, 0, nameOf(thing));
	return TRUE;
}

void RebornEconomy::buyGoods( Int index, Int id )
{
	Int at = -1;
	for (Int i = 0; i < (Int)goodsOrders.size() && at < 0; ++i)
	{
		if (goodsOrders[i].id == id)
			at = i;
	}
	if (at < 0 || playerOf(index) == nullptr)
	{
		tell(index, EVENT_REFUSED_GONE);
		return;
	}
	const RebornGoodsOrder order = goodsOrders[at];
	if (order.playerIndex == index)
	{
		removeGoodsOrder(at);
		return;
	}

	Object *obj = findObject(goodsDetails[at].object);
	if (playerOf(order.playerIndex) == nullptr || obj == nullptr || !canSell(obj, order.playerIndex))
	{
		removeGoodsOrder(at);
		tell(index, EVENT_REFUSED_GONE);
		return;
	}
	if (!isHaulerFree(order.playerIndex, order.hauler))
	{
		tell(index, EVENT_REFUSED_TRUCK);
		return;
	}
	if (!charge(index, order.price, MONEY_GOODS_OUT))
	{
		tell(index, EVENT_REFUSED_MONEY);
		return;
	}
	if (!sendGoods(obj, order.playerIndex, index, order.price))
	{
		pay(index, order.price, MONEY_GOODS_OUT, FALSE);
		return;
	}
	removeGoodsOrder(at);
	log("GOODS bought id=%d seller=%d buyer=%d price=%d", order.id, order.playerIndex, index, order.price);
}

void RebornEconomy::buyRegulated( Int index )
{
	const ThingTemplate *thing = findThing(s_rules->regulated.object);
	if (playerOf(index) == nullptr || thing == nullptr)
		return;
	if (regulatedLeft <= 0)
	{
		tell(index, EVENT_REFUSED_GONE);
		return;
	}
	const Int price = s_rules->regulated.price > 0 ? s_rules->regulated.price : thing->calcCostToBuild(playerOf(index));
	if (!charge(index, price, MONEY_GOODS_OUT))
	{
		tell(index, EVENT_REFUSED_MONEY);
		return;
	}
	--regulatedLeft;
	log("GOODS regulated buyer=%d price=%d left=%d", index, price, regulatedLeft);
	startDelivery(thing, s_rules->regulated, REBORN_GAME_SELLER, index, price, 100, 0);
}

void RebornEconomy::request( Int index, Int kind, Int price )
{
	if (playerOf(index) == nullptr || kind < 0 || kind >= REBORN_GOODS_KIND_COUNT || price <= 0 || price > MAX_PRICE)
		return;
	Int count = 0;
	for (size_t i = 0; i < requests.size(); ++i)
	{
		if (requests[i].playerIndex == index)
			++count;
	}
	if (count >= MAX_OFFERS)
		return;
	if (!charge(index, price, MONEY_GOODS_OUT))
	{
		tell(index, EVENT_REFUSED_MONEY);
		return;
	}
	RebornRequest wanted;
	wanted.id = nextId++;
	wanted.playerIndex = index;
	wanted.kind = (RebornGoodsKind)kind;
	wanted.price = price;
	requests.push_back(wanted);
	log("REQUEST id=%d player=%d kind=%s price=%d", wanted.id, index, s_goodsKindNames[kind], price);
	for (Int other = 0; other < MAX_PLAYER_COUNT; ++other)
	{
		if (other != index && playerOf(other))
			tell(other, EVENT_REQUEST, price, 0, ThePlayerList->getNthPlayer(index)->getPlayerDisplayName());
	}
}

void RebornEconomy::fillRequest( Int index, Int id, Int templateId )
{
	Int at = -1;
	for (Int i = 0; i < (Int)requests.size() && at < 0; ++i)
	{
		if (requests[i].id == id)
			at = i;
	}
	if (at < 0 || playerOf(index) == nullptr)
	{
		tell(index, EVENT_REFUSED_GONE);
		return;
	}
	const RebornRequest wanted = requests[at];
	if (wanted.playerIndex == index)
	{
		if (templateId == 0)
		{
			requests.erase(requests.begin() + at);
			pay(index, wanted.price, MONEY_GOODS_OUT, FALSE);
			log("REQUEST taken back id=%d", wanted.id);
		}
		return;
	}
	if (playerOf(wanted.playerIndex) == nullptr)
	{
		requests.erase(requests.begin() + at);
		tell(index, EVENT_REFUSED_GONE);
		return;
	}

	const ThingTemplate *thing = TheThingFactory->findByTemplateID((UnsignedShort)templateId);
	const GoodsRule *rule = thing ? goodsRule(thing) : nullptr;
	if (rule == nullptr || rule->kind != wanted.kind)
	{
		tell(index, EVENT_REFUSED_STOCK);
		return;
	}
	Object *obj = findGoods(index, thing);
	if (obj == nullptr)
	{
		tell(index, EVENT_REFUSED_STOCK);
		return;
	}
	if (!isHaulerFree(index, rule->hauler))
	{
		tell(index, EVENT_REFUSED_TRUCK);
		return;
	}
	if (!sendGoods(obj, index, wanted.playerIndex, wanted.price))
		return;	// the request stays, with its money
	requests.erase(requests.begin() + at);
	log("REQUEST filled id=%d seller=%d buyer=%d object=%s price=%d", wanted.id, index, wanted.playerIndex, thing->getName().str(), wanted.price);
}

/** The truck starts at the seller's home, or for the game at the edge of the map nearest to the buyer. */
void RebornEconomy::startDelivery( const ThingTemplate *thing, const GoodsRule &rule, Int seller, Int buyer, Int price, Int health, Int veterancy )
{
	RebornDelivery delivery;
	delivery.thing = thing;
	delivery.fromPlayer = seller;
	delivery.toPlayer = buyer;
	delivery.price = price;
	delivery.secondsLeft = 0;
	delivery.percentDone = 0;
	delivery.truck = INVALID_ID;

	DeliveryDetail detail;
	detail.kind = rule.kind;
	detail.hauler = rule.hauler;
	detail.healthPercent = health;
	detail.veterancy = veterancy;
	detail.distance = 1.0f;
	detail.changedHands = seller < 0;
	detail.tries = 0;

	Player *buyerPlayer = playerOf(buyer);
	const Object *destination = home(buyer);
	const ThingTemplate *truckThing = findThing(s_rules->haulers[rule.hauler]);
	Player *owner = seller >= 0 && playerOf(seller) ? playerOf(seller) : buyerPlayer;
	const Object *from = seller >= 0 ? home(seller) : nullptr;

	Object *truck = nullptr;
	if (truckThing && destination && owner && (from || seller < 0))
	{
		if (from)
		{
			truck = createUnit(truckThing, owner, from);
		}
		else
		{
			// the edge of the map: the nearest place from where it can drive, not too close
			Region3D extent;
			TheTerrainLogic->getMaximumPathfindExtent(&extent);
			const Real inset = 40.0f;
			std::vector<Coord3D> places;
			for (Int s = 1; s < 10; ++s)
			{
				const Real f = s / 10.0f;
				Coord3D pos;
				pos.z = 0.0f;
				pos.x = extent.lo.x + (extent.hi.x - extent.lo.x) * f;
				pos.y = extent.lo.y + inset;	places.push_back(pos);
				pos.y = extent.hi.y - inset;	places.push_back(pos);
				pos.y = extent.lo.y + (extent.hi.y - extent.lo.y) * f;
				pos.x = extent.lo.x + inset;	places.push_back(pos);
				pos.x = extent.hi.x - inset;	places.push_back(pos);
			}
			truck = TheThingFactory->newObject(truckThing, owner->getDefaultTeam());
			const AIUpdateInterface *ai = truck->getAIUpdateInterface();
			Coord3D best = places[0];
			Real bestDistance = -1.0f;
			for (size_t k = 0; k < places.size(); ++k)
			{
				Coord3D pos = places[k];
				pos.z = TheTerrainLogic->getGroundHeight(pos.x, pos.y);
				Real distance = distanceTo(destination, &pos);
				if (distance < 600.0f)
					distance += 100000.0f;	// only when nothing else is there
				if (ai && !TheAI->pathfinder()->clientSafeQuickDoesPathExist(ai->getLocomotorSet(), &pos, destination->getPosition()))
					continue;
				if (bestDistance < 0.0f || distance < bestDistance)
				{
					best = pos;
					bestDistance = distance;
				}
			}
			best.z = TheTerrainLogic->getGroundHeight(best.x, best.y);
			truck->setPosition(&best);
			for (BehaviorModule **m = truck->getBehaviorModules(); *m; ++m)
			{
				CreateModuleInterface *create = (*m)->getCreate();
				if (create)
					create->onBuildComplete();
			}
		}
	}

	if (truck == nullptr)
	{
		// no truck in the rules, or nowhere to go: it is there at once
		log("DELIVERY at once seller=%d buyer=%d object=%s", seller, buyer, thing->getName().str());
		if (!unload(delivery, detail))
		{
			pay(buyer, price, MONEY_GOODS_OUT, FALSE);
			return;
		}
		if (seller >= 0)
		{
			pay(seller, price, MONEY_GOODS_IN, TRUE);
			tell(seller, EVENT_GOODS_PAID, price);
		}
		tell(buyer, EVENT_GOODS_ARRIVED, 0, 0, nameOf(thing));
		return;
	}

	if (truck->getAIUpdateInterface())
		truck->getAIUpdateInterface()->setIsRecruitable(FALSE);
	delivery.truck = truck->getID();
	detail.distance = larger(1, REAL_TO_INT(distanceTo(truck, destination->getPosition())));
	deliveries.push_back(delivery);
	deliveryDetails.push_back(detail);
	sendTo(truck, destination, 0);
	log("DELIVERY start seller=%d buyer=%d object=%s truck=%d distance=%d", seller, buyer, thing->getName().str(), (Int)truck->getID(),
		REAL_TO_INT(detail.distance));
	tell(buyer, EVENT_GOODS_COMING, 0, 0, nameOf(thing));
}

/** The goods appear for the buyer: beside the truck, a building near his home, an aircraft on a new pad */
Bool RebornEconomy::unload( const RebornDelivery &delivery, const DeliveryDetail &detail )
{
	Player *buyer = playerOf(delivery.toPlayer);
	const ThingTemplate *thing = delivery.thing;
	if (buyer == nullptr || thing == nullptr)
		return FALSE;

	const Object *truck = findObject(delivery.truck);
	const Object *beside = truck ? truck : home(delivery.toPlayer);
	Object *obj = nullptr;
	if (thing->isKindOf(KINDOF_STRUCTURE))
	{
		obj = createBuilding(thing, buyer);
	}
	else if (thing->isKindOf(KINDOF_AIRCRAFT))
	{
		const ThingTemplate *padThing = findThing(s_rules->planePad);
		Object *pad = padThing ? createBuilding(padThing, buyer) : nullptr;
		ExitInterface *exit = pad ? pad->getObjectExitInterface() : nullptr;
		ExitDoorType door = exit ? exit->reserveDoorForExit(thing, nullptr) : DOOR_NONE_AVAILABLE;
		if (door != DOOR_NONE_AVAILABLE)
		{
			obj = TheThingFactory->newObject(thing, buyer->getDefaultTeam());
			obj->setProducer(pad);
			exit->exitObjectViaDoor(obj, door);
			for (BehaviorModule **m = obj->getBehaviorModules(); *m; ++m)
			{
				CreateModuleInterface *create = (*m)->getCreate();
				if (create)
					create->onBuildComplete();
			}
		}
		else if (beside)
		{
			obj = createUnit(thing, buyer, pad ? pad : beside);
		}
	}
	else if (beside)
	{
		obj = createUnit(thing, buyer, beside);
	}

	if (obj == nullptr)
	{
		log("DELIVERY nowhere to put %s for player=%d", thing->getName().str(), delivery.toPlayer);
		return FALSE;
	}

	if (detail.healthPercent < 100 && obj->getBodyModule())
		obj->getBodyModule()->setInitialHealth(larger(1, detail.healthPercent));
	if (detail.veterancy > LEVEL_REGULAR && obj->getExperienceTracker())
		obj->getExperienceTracker()->setVeterancyLevel((VeterancyLevel)detail.veterancy, FALSE);
	log("DELIVERY unloaded %s unit=%d player=%d health=%d", thing->getName().str(), (Int)obj->getID(), delivery.toPlayer, detail.healthPercent);
	return TRUE;
}

void RebornEconomy::updateOffers()
{
	for (Int i = (Int)goodsOrders.size() - 1; i >= 0; --i)
	{
		const Object *obj = findObject(goodsDetails[i].object);
		if (obj == nullptr || !canSell(obj, goodsOrders[i].playerIndex))
		{
			removeGoodsOrder(i);
			continue;
		}
		const BodyModuleInterface *body = obj->getBodyModule();
		goodsOrders[i].healthPercent = body->getMaxHealth() > 0.0f ? REAL_TO_INT(body->getHealth() * 100.0f / body->getMaxHealth()) : 100;
	}
}

void RebornEconomy::updateDeliveries()
{
	for (Int i = (Int)deliveries.size() - 1; i >= 0; --i)
	{
		RebornDelivery &delivery = deliveries[i];
		DeliveryDetail &detail = deliveryDetails[i];
		Object *truck = findObject(delivery.truck);
		const Bool sellerAlive = delivery.fromPlayer < 0 || playerOf(delivery.fromPlayer) != nullptr;

		// buyer gone: the goods go back to the seller, the money is gone with the buyer
		if (playerOf(delivery.toPlayer) == nullptr)
		{
			if (sellerAlive && delivery.fromPlayer >= 0)
			{
				RebornDelivery back = delivery;
				back.toPlayer = delivery.fromPlayer;
				unload(back, detail);
			}
			if (truck)
				TheGameLogic->destroyObject(truck);
			log("DELIVERY ended: buyer=%d is gone", delivery.toPlayer);
			removeDelivery(i);
			continue;
		}

		// truck destroyed: goods gone, money back to the buyer
		if (truck == nullptr)
		{
			pay(delivery.toPlayer, delivery.price, MONEY_GOODS_OUT, FALSE);
			log("DELIVERY lost seller=%d buyer=%d object=%s", delivery.fromPlayer, delivery.toPlayer, delivery.thing->getName().str());
			tell(delivery.toPlayer, EVENT_GOODS_LOST, 0, 0, nameOf(delivery.thing));
			if (delivery.fromPlayer >= 0)
				tell(delivery.fromPlayer, EVENT_GOODS_LOST, 0, 0, nameOf(delivery.thing));
			removeDelivery(i);
			continue;
		}

		const Object *destination = home(delivery.toPlayer);
		AIUpdateInterface *ai = truck->getAIUpdateInterface();
		Bool arrived = destination == nullptr || ai == nullptr || isNear(truck, destination, 70.0f) || detail.tries > DELIVERY_TRIES;
		if (destination)
		{
			const Real distance = distanceTo(truck, destination->getPosition());
			delivery.percentDone = larger(0, smaller(99, REAL_TO_INT(100.0f - distance * 100.0f / detail.distance)));
			const Real speed = ai ? ai->getCurLocomotorSpeed() : 0.0f;
			delivery.secondsLeft = speed > 0.0f ? REAL_TO_INT(distance / (speed * LOGICFRAMES_PER_SECOND)) + 1 : 0;
		}

		// the seller's truck becomes the buyer's half way
		if (!detail.changedHands && delivery.percentDone >= 50)
		{
			detail.changedHands = TRUE;
			truck->setTeam(ThePlayerList->getNthPlayer(delivery.toPlayer)->getDefaultTeam());
		}

		if (arrived)
		{
			if (!unload(delivery, detail))
			{
				// nowhere to put it: the buyer gets his money back, the goods are lost
				pay(delivery.toPlayer, delivery.price, MONEY_GOODS_OUT, FALSE);
				tell(delivery.toPlayer, EVENT_GOODS_LOST, 0, 0, nameOf(delivery.thing));
				TheGameLogic->destroyObject(truck);
				removeDelivery(i);
				continue;
			}
			if (delivery.fromPlayer >= 0)
			{
				pay(delivery.fromPlayer, delivery.price, MONEY_GOODS_IN, TRUE);
				tell(delivery.fromPlayer, EVENT_GOODS_PAID, delivery.price);
			}
			tell(delivery.toPlayer, EVENT_GOODS_ARRIVED, 0, 0, nameOf(delivery.thing));
			log("DELIVERY arrived seller=%d buyer=%d object=%s price=%d", delivery.fromPlayer, delivery.toPlayer, delivery.thing->getName().str(), delivery.price);
			TheGameLogic->destroyObject(truck);
			removeDelivery(i);
			continue;
		}

		// nobody else drives it
		if (ai->getLastCommandSource() == CMD_FROM_PLAYER)
		{
			sendTo(truck, destination, detail.tries);
		}
		else if (ai->isIdle())
		{
			++detail.tries;
			sendTo(truck, destination, detail.tries);
		}
	}
}

//-------------------------------------------------------------------------------------------------
// Uranium auction and embargo
//-------------------------------------------------------------------------------------------------

void RebornEconomy::bid( Int index, Int amount )
{
	PlayerState &p = players[index];
	if (playerOf(index) == nullptr)
		return;
	if (embargoBy(index, TRUE) >= 0)
	{
		tell(index, EVENT_REFUSED_EMBARGO);
		return;
	}
	const Int minimum = auctionBidder < 0 ? s_rules->auctionStart : auctionBid + s_rules->auctionStep;
	if (!auctionOpen || index == auctionBidder || amount < minimum || amount > MAX_PRICE)
	{
		tell(index, EVENT_REFUSED_BID);
		return;
	}
	if (p.uranium + s_rules->auctionAmount > s_rules->uraniumMax)
	{
		tell(index, EVENT_REFUSED_ROOM);
		return;
	}
	if (!charge(index, amount, MONEY_AUCTION))
	{
		tell(index, EVENT_REFUSED_MONEY);
		return;
	}

	if (auctionBidder >= 0)
	{
		pay(auctionBidder, auctionBid, MONEY_AUCTION, FALSE);
		tell(auctionBidder, EVENT_OUTBID, amount);
	}
	auctionBidder = index;
	auctionBid = amount;
	memmove(bidLogPlayer + 1, bidLogPlayer, sizeof(bidLogPlayer) - sizeof(bidLogPlayer[0]));
	memmove(bidLogAmount + 1, bidLogAmount, sizeof(bidLogAmount) - sizeof(bidLogAmount[0]));
	bidLogPlayer[0] = index;
	bidLogAmount[0] = amount;
	bidLogCount = smaller(bidLogCount + 1, REBORN_BID_LOG);
	log("BID player=%d amount=%d", index, amount);
}

void RebornEconomy::setEmbargo( Int index, Bool uranium, Bool on )
{
	PlayerState &p = players[index];
	Bool &running = uranium ? p.embargoUranium : p.embargoOil;
	UnsignedInt &ended = uranium ? p.embargoUraniumEnd : p.embargoOilEnd;
	if (running == on)
		return;

	if (on)
	{
		if (!canEmbargo(index, uranium) || (ended != 0 && now() < ended + EMBARGO_PAUSE))
			return;
		running = TRUE;
		log("EMBARGO on player=%d uranium=%d", index, (Int)uranium);
		tell(EVERYBODY, uranium ? EVENT_EMBARGO_URANIUM_ON : EVENT_EMBARGO_OIL_ON, 0, 0, ThePlayerList->getNthPlayer(index)->getPlayerDisplayName());
		if (uranium)
			cutOffBidder();
	}
	else
	{
		running = FALSE;
		ended = now();
		log("EMBARGO off player=%d uranium=%d", index, (Int)uranium);
		tell(EVERYBODY, uranium ? EVENT_EMBARGO_URANIUM_OFF : EVENT_EMBARGO_OIL_OFF);
	}
}

//-------------------------------------------------------------------------------------------------
// Units with rules of their own
//-------------------------------------------------------------------------------------------------

void RebornEconomy::updateLeashes()
{
	for (size_t k = 0; k < m_survey.leashed.size(); ++k)
	{
		Object *obj = m_survey.leashed[k];
		AIUpdateInterface *ai = obj->getAIUpdateInterface();
		if (ai == nullptr)
			continue;
		const LeashRule &rule = s_rules->leashes[classify(obj->getTemplate()).leash];
		const Int owner = ownerOf(obj);

		const Object *anchor = nullptr;
		Real anchorDistance = 0.0f;
		for (size_t a = 0; a < m_survey.leashPlaces.size(); ++a)
		{
			const Object *place = m_survey.leashPlaces[a];
			if (ownerOf(place) != owner || place == obj || !isNamed(place->getTemplate(), rule.places))
				continue;
			const Real distance = distanceTo(obj, place->getPosition());
			if (anchor == nullptr || distance < anchorDistance)
			{
				anchor = place;
				anchorDistance = distance;
			}
		}
		if (anchor == nullptr || anchorDistance <= rule.distance)
			continue;
		if (ai->getLastCommandSource() == CMD_FROM_AI && !ai->isIdle() && !ai->isAttacking())
			continue;	// already on the way back

		// back inside, on the line to the place
		const Real f = rule.distance * 0.85f / anchorDistance;
		Coord3D back = *anchor->getPosition();
		back.x += (obj->getPosition()->x - back.x) * f;
		back.y += (obj->getPosition()->y - back.y) * f;
		back.z = obj->getPosition()->z;
		ai->aiMoveToPosition(&back, CMD_FROM_AI);
	}
}

void RebornEconomy::updateGatherers()
{
	Int counts[MAX_PLAYER_COUNT];
	for (size_t r = 0; r < s_rules->gatherers.size(); ++r)
	{
		memset(counts, 0, sizeof(counts));
		for (size_t k = 0; k < m_survey.gatherers.size(); ++k)
		{
			Object *obj = m_survey.gatherers[k];
			if (classify(obj->getTemplate()).gather != (Int)r)
				continue;
			AIUpdateInterface *ai = obj->getAIUpdateInterface();
			SupplyTruckAIInterface *supply = ai ? ai->getSupplyTruckAIInterface() : nullptr;
			if (supply == nullptr || !supply->isCurrentlyFerryingSupplies())
				continue;
			const Int owner = ownerOf(obj);
			if (++counts[owner] <= s_rules->gatherers[r].limit)
				continue;

			supply->setForceWantingState(FALSE);
			supply->setForceBusyState(TRUE);
			ai->aiIdle(CMD_FROM_AI);
			log("GATHER stopped player=%d unit=%d", owner, (Int)obj->getID());
			if (now() >= players[owner].gatherToldFrame + 30 * LOGICFRAMES_PER_SECOND || players[owner].gatherToldFrame == 0)
			{
				players[owner].gatherToldFrame = now();
				tell(owner, EVENT_GATHER_LIMIT, s_rules->gatherers[r].limit);
			}
		}
	}
}

void RebornEconomy::setAmbush( Object *soldier, Bool on )
{
	StealthUpdate *stealth = soldier->getStealth();
	AIUpdateInterface *ai = soldier->getAIUpdateInterface();
	if (on)
	{
		if (stealth)
			stealth->receiveGrant(TRUE, 0);
		if (ai)
			ai->chooseLocomotorSet(LOCOMOTORSET_SLUGGISH);
		soldier->setModelConditionState(MODELCONDITION_USER_1);
	}
	else
	{
		if (stealth)
			stealth->receiveGrant(FALSE, 0);
		if (ai)
			ai->chooseLocomotorSet(LOCOMOTORSET_NORMAL);
		soldier->clearModelConditionState(MODELCONDITION_USER_1);
	}
}

void RebornEconomy::toggleAmbush( Int index, const VecObjectID *selection )
{
	if (selection == nullptr || playerOf(index) == nullptr)
		return;

	std::vector<Object *> soldiers;
	Bool anyOff = FALSE;
	size_t k;
	for (k = 0; k < selection->size(); ++k)
	{
		Object *obj = findObject((*selection)[k]);
		if (obj == nullptr || ownerOf(obj) != index || !(flagsOf(obj) & IS_AMBUSHER))
			continue;
		soldiers.push_back(obj);
		if (std::find(ambushers.begin(), ambushers.end(), obj->getID()) == ambushers.end())
			anyOff = TRUE;
	}
	if (soldiers.empty())
		return;

	for (k = 0; k < soldiers.size(); ++k)
	{
		Object *obj = soldiers[k];
		std::vector<ObjectID>::iterator it = std::find(ambushers.begin(), ambushers.end(), obj->getID());
		if (anyOff && it == ambushers.end())
		{
			ambushers.push_back(obj->getID());
			setAmbush(obj, TRUE);
		}
		else if (!anyOff && it != ambushers.end())
		{
			ambushers.erase(it);
			setAmbush(obj, FALSE);
		}
	}
	log("AMBUSH player=%d on=%d soldiers=%d", index, (Int)anyOff, (Int)soldiers.size());
	tell(index, anyOff ? EVENT_AMBUSH_ON : EVENT_AMBUSH_OFF);
}

void RebornEconomy::updateAmbushers()
{
	for (Int i = (Int)ambushers.size() - 1; i >= 0; --i)
	{
		Object *obj = findObject(ambushers[i]);
		if (obj == nullptr)
		{
			ambushers.erase(ambushers.begin() + i);
			continue;
		}
		AIUpdateInterface *ai = obj->getAIUpdateInterface();
		// ordered to attack: visible and quick again
		if ((ai && ai->isAttacking()) || obj->testStatus(OBJECT_STATUS_IS_FIRING_WEAPON) || obj->testStatus(OBJECT_STATUS_IS_ATTACKING))
		{
			setAmbush(obj, FALSE);
			ambushers.erase(ambushers.begin() + i);
			log("AMBUSH ends unit=%d", (Int)obj->getID());
			continue;
		}
		if (ai && ai->getCurLocomotorSetType() != LOCOMOTORSET_SLUGGISH)
			ai->chooseLocomotorSet(LOCOMOTORSET_SLUGGISH);
	}
}

void RebornEconomy::updateBlasts()
{
	for (Int i = (Int)blasts.size() - 1; i >= 0; --i)
	{
		if (now() < blasts[i].frame)
			continue;
		const BlastState blast = blasts[i];
		blasts.erase(blasts.begin() + i);

		SimpleObjectIterator *iter = ThePartitionManager->iterateObjectsInRange(&blast.position, blast.radius, FROM_BOUNDINGSPHERE_2D, nullptr);
		MemoryPoolObjectHolder hold(iter);
		Int hit = 0;
		for (Object *other = iter->first(); other; other = iter->next())
		{
			if (other->isEffectivelyDead())
				continue;
			const Real distance = distanceTo(other, &blast.position);
			Real amount = (Real)blast.damage;
			if (distance > blast.innerRadius && blast.radius > blast.innerRadius)
				amount *= 1.0f - 0.9f * (distance - blast.innerRadius) / (blast.radius - blast.innerRadius);
			DamageInfo damage;
			damage.in.m_damageType = DAMAGE_EXPLOSION;
			damage.in.m_deathType = DEATH_EXPLODED;
			damage.in.m_sourceID = INVALID_ID;
			damage.in.m_amount = amount;
			other->attemptDamage(&damage);
			++hit;
		}
		log("BLAST damage=%d radius=%d hit=%d", blast.damage, REAL_TO_INT(blast.radius), hit);
	}
}

//-------------------------------------------------------------------------------------------------
// Computer players
//-------------------------------------------------------------------------------------------------

void RebornEconomy::updateComputers()
{
	const Int today = day();
	const Int gameCents = RebornOilPrice(today) * 100 / PRICE_BARRELS;
	for (Int i = 0; i < MAX_PLAYER_COUNT; ++i)
	{
		Player *player = playerOf(i);
		if (player == nullptr || !isComputer(player))
			continue;
		PlayerState &p = players[i];
		const Int money = player->getMoney()->countMoney();

		// embargo, as soon as it can
		if (canEmbargo(i, FALSE))
			setEmbargo(i, FALSE, TRUE);
		if (canEmbargo(i, TRUE))
			setEmbargo(i, TRUE, TRUE);

		if (p.role != REBORN_ROLE_NONE && systemOn(REBORN_SYSTEM_OIL))
		{
			const Bool market = systemOn(REBORN_SYSTEM_OIL_MARKET);
			p.autoBuy = market;

			// enough tankers: one for up to three plants
			const Int wanted = p.plants > 0 && p.stores > 0 ? 1 + p.plants / 3 : 0;
			const ThingTemplate *tanker = findThing(p.role == REBORN_ROLE_PRODUCER ? s_rules->producerTanker : s_rules->importerTanker);
			if (tanker && p.tankers < wanted)
			{
				const Int cost = tanker->calcCostToBuild(player);
				Object *store = nullptr;
				for (size_t k = 0; k < m_survey.stores.size() && store == nullptr; ++k)
				{
					if (ownerOf(m_survey.stores[k]) == i)
						store = m_survey.stores[k];
				}
				if (store && money >= cost + 500 && charge(i, cost, MONEY_TANKER))
				{
					createUnit(tanker, player, store);
					log("TANKER bought by computer player=%d", i);
				}
			}

			// the producer sells what would be lost; the other buys offers that are not much dearer than the game
			if (market && p.role == REBORN_ROLE_PRODUCER && p.capacity > 0 && p.barrels > p.capacity * 8 / 10)
				sellOil(i, (p.barrels - p.capacity * 6 / 10) / 100 * 100);

			for (Int k = market ? (Int)oilOrders.size() - 1 : -1; k >= 0; --k)
			{
				if (k >= (Int)oilOrders.size())
					continue;
				const RebornOilOrder order = oilOrders[k];
				if (order.playerIndex == i)
					continue;
				const Int cost = offerCost(order.barrels, order.centsPerBarrel);
				const Bool needy = quotaLeft(i) == 0 || embargoBy(i, FALSE) >= 0 || p.plantsDry > 0;
				if (!order.isWanted && needy && order.centsPerBarrel <= gameCents * 13 / 10 && room(i) >= order.barrels && money >= cost * 2)
					takeOil(i, order.id);
				else if (order.isWanted && p.role == REBORN_ROLE_PRODUCER && order.centsPerBarrel >= gameCents * 6 / 10
						&& p.barrels - order.barrels >= p.capacity * 3 / 10)
					takeOil(i, order.id);
			}
		}

		// arms: fill a well paid request, or buy a bargain, once a day
		if (systemOn(REBORN_SYSTEM_ARMS_MARKET) && p.computerBoughtDay != today && GameLogicRandomValue(0, 5) == 0)
		{
			size_t k;
			for (k = 0; k < requests.size(); ++k)
			{
				if (requests[k].playerIndex == i)
					continue;
				for (size_t g = 0; g < s_rules->goods.size(); ++g)
				{
					const GoodsRule &rule = s_rules->goods[g];
					const ThingTemplate *thing = findThing(rule.object);
					if (thing == nullptr || rule.kind != requests[k].kind || !isHaulerFree(i, rule.hauler))
						continue;
					const Int base = rule.price > 0 ? rule.price : thing->calcCostToBuild(player);
					if (requests[k].price >= base * 12 / 10 && findGoods(i, thing))
					{
						p.computerBoughtDay = today;
						fillRequest(i, requests[k].id, thing->getTemplateID());
						break;
					}
				}
				if (p.computerBoughtDay == today)
					break;
			}
			for (k = 0; k < goodsOrders.size() && p.computerBoughtDay != today; ++k)
			{
				const RebornGoodsOrder &order = goodsOrders[k];
				const GoodsRule *rule = goodsRule(order.thing);
				if (order.playerIndex == i || rule == nullptr)
					continue;
				const Int base = rule->price > 0 ? rule->price : order.thing->calcCostToBuild(player);
				if (order.price <= base * 8 / 10 && money >= order.price * 5)
				{
					p.computerBoughtDay = today;
					buyGoods(i, order.id);
				}
			}
		}
	}
}

/** Bids of the computer players, while the auction is open */
static void bidForComputers( RebornEconomy &economy )
{
	if (!economy.auctionOpen)
		return;
	for (Int i = 0; i < MAX_PLAYER_COUNT; ++i)
	{
		Player *player = economy.playerOf(i);
		if (player == nullptr || !economy.isComputer(player) || economy.players[i].silos == 0 || i == economy.auctionBidder)
			continue;
		if (economy.auctionBidder >= 0 && economy.areAllies(i, economy.auctionBidder))
			continue;
		if (economy.players[i].uranium + s_rules->auctionAmount > s_rules->uraniumMax || GameLogicRandomValue(0, 8) != 0)
			continue;
		const Int money = player->getMoney()->countMoney();
		const Int limit = s_rules->aiBidBase + money / s_rules->aiBidCashPart;
		const Int next = economy.auctionBidder < 0 ? s_rules->auctionStart : economy.auctionBid + s_rules->auctionStep;
		if (next <= limit && next <= money && economy.embargoBy(i, TRUE) < 0)
			RebornHandleOrder(player, REBORN_ORDER_BID, next, 0, 0, nullptr);
	}
}

//-------------------------------------------------------------------------------------------------
// The log
//-------------------------------------------------------------------------------------------------

void RebornEconomy::updateLog()
{
	if (s_logPath[0] == 0)
		return;
	for (Int i = 0; i < MAX_PLAYER_COUNT; ++i)
	{
		const PlayerState &p = players[i];
		Player *player = ThePlayerList->getNthPlayer(i);
		if (!p.inMatch || player == nullptr)
			continue;
		log("STATE day=%d player=%d side=%s alive=%d cash=%u barrels=%d/%d gift=%d workers=%d/%d people=%d derricks=%d/%d well=%d"
			" plants=%d dry=%d tankers=%d loaded=%d quota=%d auto=%d uranium=%d mines=%d silos=%d counting=%d stopped=%d days=%d"
			" power=%d/%d embargo=%d/%d by=%d/%d",
			day(), i, player->getSide().str(), (Int)(playerOf(i) != nullptr), player->getMoney()->countMoney(), p.barrels, p.capacity,
			giftToday(i), p.workers, p.complexes * s_rules->complexWorkers, p.idlePeople, p.derricksOwned, derricksTotal, (Int)p.ownsWell,
			p.plants, p.plantsDry, p.tankers, p.tankersLoaded, quotaLeft(i), (Int)p.autoBuy, p.uranium, p.minesOwned, p.silos,
			p.silosCounting, p.silosStopped, p.siloDaysLeft, player->getEnergy()->getProduction(), player->getEnergy()->getConsumption(),
			(Int)p.embargoOil, (Int)p.embargoUranium, embargoBy(i, FALSE), embargoBy(i, TRUE));
		logMoney(*this, "MONEY", day(), i);
	}
	log("MARKET oilOrders=%d goods=%d requests=%d deliveries=%d regulated=%d auction=%d bid=%d bidder=%d",
		(Int)oilOrders.size(), (Int)goodsOrders.size(), (Int)requests.size(), (Int)deliveries.size(), regulatedLeft, (Int)auctionOpen,
		auctionBid, auctionBidder);
}

//-------------------------------------------------------------------------------------------------
// Every frame
//-------------------------------------------------------------------------------------------------

void RebornEconomy::update()
{
	if (!checked)
		start();
	if (s_testPath[0] != 0 && !m_testLoaded)
		loadTest();
	runTest();

	if (!active || now() % TICK_FRAMES != 0)
		return;

	makeSurvey();
	if (!placed && now() >= PLACE_FRAME)
		placeThings();
	updateOwners();
	if (day() != lastDay)
		newDay();

	// every system only when it is switched on in the INI block
	if (systemOn(REBORN_SYSTEM_OIL))
		updateStores();
	if (systemOn(REBORN_SYSTEM_PEOPLE))
	{
		updatePeople();
	}
	else
	{
		for (Int i = 0; i < MAX_PLAYER_COUNT; ++i)
			players[i].workers = players[i].complexes * s_rules->complexWorkers;	// as if every complex had its workers
	}
	updateIncome();
	if (systemOn(REBORN_SYSTEM_OIL))
	{
		updatePlants();
		updateTankers();
	}
	if (systemOn(REBORN_SYSTEM_URANIUM))
	{
		updateSilos();
		updateAuction();
		bidForComputers(*this);
	}
	if (systemOn(REBORN_SYSTEM_BITCOIN))
		updateDayIncome();
	if (systemOn(REBORN_SYSTEM_ARMS_MARKET))
	{
		updateOffers();
		updateDeliveries();
	}
	if (systemOn(REBORN_SYSTEM_UNIT_RULES))
	{
		updateLeashes();
		updateGatherers();
		updateAmbushers();
	}
	updateBlasts();
	if (now() % AI_FRAMES == 0)
		updateComputers();
	if (now() % LOG_FRAMES == 0 && !hits.empty())
	{
		// forget the hits of objects that are gone
		std::map<ObjectID, Int>::iterator it = hits.begin();
		while (it != hits.end())
		{
			if (findObject(it->first) == nullptr)
				hits.erase(it++);
			else
				++it;
		}
	}
	if (now() % LOG_FRAMES == 0)
		updateLog();

	m_survey.clear();	// the objects may be gone before the next tick
}

void RebornEconomy::handleOrder( Player *player, Int order, Int a, Int b, Int c, const VecObjectID *selection )
{
	if (!active || player == nullptr)
		return;
	const Int index = player->getPlayerIndex();
	if (index < 0 || index >= MAX_PLAYER_COUNT || !players[index].inMatch)
		return;
	log("ORDER player=%d order=%d %d %d %d", index, order, a, b, c);

	// an order of a system that is switched off is dropped
	RebornSystem system = REBORN_SYSTEM_COUNT;
	switch (order)
	{
		case REBORN_ORDER_BUY_OIL: case REBORN_ORDER_SELL_OIL: case REBORN_ORDER_AUTO_BUY: case REBORN_ORDER_OFFER_OIL: case REBORN_ORDER_TAKE_OIL:
			system = systemOn(REBORN_SYSTEM_OIL) ? REBORN_SYSTEM_OIL_MARKET : REBORN_SYSTEM_OIL;
			break;
		case REBORN_ORDER_SELL_GOODS: case REBORN_ORDER_BUY_GOODS: case REBORN_ORDER_BUY_REGULATED: case REBORN_ORDER_REQUEST: case REBORN_ORDER_FILL_REQUEST:
			system = REBORN_SYSTEM_ARMS_MARKET;
			break;
		case REBORN_ORDER_BID:			system = REBORN_SYSTEM_URANIUM; break;
		case REBORN_ORDER_EMBARGO:	system = REBORN_SYSTEM_EMBARGO; break;
		case REBORN_ORDER_AMBUSH:		system = REBORN_SYSTEM_UNIT_RULES; break;
		default: break;
	}
	if (system == REBORN_SYSTEM_COUNT || !systemOn(system))
	{
		log("ORDER dropped: its system is switched off");
		return;
	}

	switch (order)
	{
		case REBORN_ORDER_BUY_OIL:				buyOil(index, a, FALSE); break;
		case REBORN_ORDER_SELL_OIL:				sellOil(index, a); break;
		case REBORN_ORDER_AUTO_BUY:
			if (players[index].role != REBORN_ROLE_NONE)
			{
				players[index].autoBuy = a != 0;
				players[index].autoPending = FALSE;	// switched on today: from tomorrow on
			}
			break;
		case REBORN_ORDER_OFFER_OIL:			offerOil(index, a != 0, b, c); break;
		case REBORN_ORDER_TAKE_OIL:				takeOil(index, a); break;
		case REBORN_ORDER_SELL_GOODS:			sellGoods(index, a, b); break;
		case REBORN_ORDER_BUY_GOODS:			buyGoods(index, a); break;
		case REBORN_ORDER_BUY_REGULATED:	buyRegulated(index); break;
		case REBORN_ORDER_REQUEST:				request(index, a, b); break;
		case REBORN_ORDER_FILL_REQUEST:		fillRequest(index, a, b); break;
		case REBORN_ORDER_BID:						bid(index, a); break;
		case REBORN_ORDER_EMBARGO:				setEmbargo(index, a != 0, b != 0); break;
		case REBORN_ORDER_AMBUSH:					toggleAmbush(index, selection); break;
		default: break;
	}
}

Int RebornEconomy::countOffers( Int index ) const
{
	Int count = 0;
	size_t i;
	for (i = 0; i < oilOrders.size(); ++i)
		count += oilOrders[i].playerIndex == index ? 1 : 0;
	for (i = 0; i < goodsOrders.size(); ++i)
		count += goodsOrders[i].playerIndex == index ? 1 : 0;
	for (i = 0; i < requests.size(); ++i)
		count += requests[i].playerIndex == index ? 1 : 0;
	return count;
}

//-------------------------------------------------------------------------------------------------
// Save games and the CRC
//-------------------------------------------------------------------------------------------------

static void xferThing( Xfer *xfer, const ThingTemplate **thing )
{
	AsciiString name;
	if (*thing)
		name = (*thing)->getName();
	xfer->xferAsciiString(&name);
	if (xfer->getXferMode() == XFER_LOAD)
		*thing = findThing(name);
}

template <typename T> static void xferEnum( Xfer *xfer, T *value )
{
	Int number = (Int)*value;
	xfer->xferInt(&number);
	*value = (T)number;
}

/// the length of a list; on load the list gets that length
template <typename T> static void xferCount( Xfer *xfer, std::vector<T> *list )
{
	Int count = (Int)list->size();
	xfer->xferInt(&count);
	if (xfer->getXferMode() == XFER_LOAD)
	{
		list->clear();
		list->resize(count);
	}
}

void RebornEconomy::xfer( Xfer *xfer )
{
	const XferVersion currentVersion = 1;
	XferVersion version = currentVersion;
	xfer->xferVersion(&version, currentVersion);

	xfer->xferBool(&checked);
	xfer->xferBool(&active);
	xfer->xferBool(&placed);
	xfer->xferInt(&dayOffset);
	xfer->xferInt(&lastDay);
	xfer->xferInt(&nextId);

	Int i;
	size_t k;
	for (i = 0; i < MAX_PLAYER_COUNT; ++i)
	{
		PlayerState &p = players[i];
		xfer->xferBool(&p.inMatch);
		xferEnum(xfer, &p.role);
		xfer->xferInt(&p.barrels);
		xfer->xferInt(&p.uranium);
		xfer->xferBool(&p.autoBuy);
		xfer->xferBool(&p.autoPending);
		xfer->xferInt(&p.computerBoughtDay);
		xfer->xferInt(&p.boughtToday);
		xfer->xferInt(&p.autoBoughtToday);
		xfer->xferInt(&p.sharedMoneyToday);
		xfer->xferInt(&p.giftPart);
		xfer->xferInt(&p.complexPart);
		xfer->xferInt(&p.complexMoneyPart);
		xfer->xferInt(&p.derrickPart);
		xfer->xferObjectID(&p.palace);
		xfer->xferBool(&p.hadPalace);
		xfer->xferBool(&p.palaceLost);
		xfer->xferUnsignedInt(&p.palaceAttackFrame);
		xfer->xferBool(&p.gotTanker);
		xfer->xferBool(&p.toldLow);
		xfer->xferBool(&p.toldOut);
		xfer->xferUnsignedInt(&p.nextPersonFrame);
		xfer->xferInt(&p.personCount);
		xfer->xferBool(&p.embargoOil);
		xfer->xferBool(&p.embargoUranium);
		xfer->xferUnsignedInt(&p.embargoOilEnd);
		xfer->xferUnsignedInt(&p.embargoUraniumEnd);
		xfer->xferUnsignedInt(&p.gatherToldFrame);

		// counted in every tick, but orders between two ticks read them
		xfer->xferObjectID(&p.home);
		xfer->xferInt(&p.capacity);
		xfer->xferInt(&p.plants);
		xfer->xferInt(&p.plantsDry);
		xfer->xferInt(&p.tankers);
		xfer->xferInt(&p.tankersLoaded);
		xfer->xferInt(&p.stores);
		xfer->xferInt(&p.complexes);
		xfer->xferInt(&p.workers);
		xfer->xferInt(&p.idlePeople);
		xfer->xferInt(&p.minesOwned);
		xfer->xferInt(&p.derricksOwned);
		xfer->xferBool(&p.ownsWell);
		xfer->xferInt(&p.silos);
		xfer->xferInt(&p.silosCounting);
		xfer->xferInt(&p.silosStopped);
		xfer->xferInt(&p.siloDaysLeft);
		for (Int m = 0; m < MONEY_SOURCE_COUNT; ++m)
			xfer->xferInt(&p.money[m]);
	}

	xferCount(xfer, &stores);
	for (k = 0; k < stores.size(); ++k)
	{
		xfer->xferObjectID(&stores[k].id);
		xfer->xferInt(&stores[k].player);
	}
	xferCount(xfer, &plants);
	for (k = 0; k < plants.size(); ++k)
	{
		xfer->xferObjectID(&plants[k].id);
		xfer->xferInt(&plants[k].oil);
		xfer->xferBool(&plants[k].isDry);
	}
	xferCount(xfer, &tankers);
	for (k = 0; k < tankers.size(); ++k)
	{
		xfer->xferObjectID(&tankers[k].id);
		xfer->xferInt(&tankers[k].load);
		xfer->xferObjectID(&tankers[k].goal);
		xfer->xferInt(&tankers[k].wait);
		xfer->xferInt(&tankers[k].tries);
	}
	xferCount(xfer, &people);
	for (k = 0; k < people.size(); ++k)
	{
		xfer->xferObjectID(&people[k].id);
		xfer->xferObjectID(&people[k].complex);
		xferEnum(xfer, &people[k].doing);
		xfer->xferInt(&people[k].camp);
		xfer->xferInt(&people[k].wait);
	}
	xferCount(xfer, &camps);
	for (k = 0; k < camps.size(); ++k)
	{
		xfer->xferObjectID(&camps[k].palace);
		xfer->xferCoord3D(&camps[k].places[0]);
		xfer->xferCoord3D(&camps[k].places[1]);
	}
	xferCount(xfer, &silos);
	for (k = 0; k < silos.size(); ++k)
	{
		xfer->xferObjectID(&silos[k].id);
		xfer->xferInt(&silos[k].fuel);
		xfer->xferBool(&silos[k].isStopped);
	}
	xferCount(xfer, &blasts);
	for (k = 0; k < blasts.size(); ++k)
	{
		xfer->xferCoord3D(&blasts[k].position);
		xfer->xferUnsignedInt(&blasts[k].frame);
		xfer->xferInt(&blasts[k].damage);
		xfer->xferReal(&blasts[k].innerRadius);
		xfer->xferReal(&blasts[k].radius);
	}
	xfer->xferSTLObjectIDVector(&ambushers);

	Int hitCount = (Int)hits.size();
	xfer->xferInt(&hitCount);
	if (xfer->getXferMode() == XFER_LOAD)
	{
		hits.clear();
		for (Int h = 0; h < hitCount; ++h)
		{
			ObjectID id = INVALID_ID;
			Int count = 0;
			xfer->xferObjectID(&id);
			xfer->xferInt(&count);
			hits[id] = count;
		}
	}
	else
	{
		for (std::map<ObjectID, Int>::iterator it = hits.begin(); it != hits.end(); ++it)
		{
			ObjectID id = it->first;
			xfer->xferObjectID(&id);
			xfer->xferInt(&it->second);
		}
	}

	xfer->xferObjectID(&well);
	xfer->xferInt(&wellOwner);
	xfer->xferInt(&wellPart);
	for (i = 0; i < REBORN_MINE_COUNT; ++i)
	{
		xfer->xferObjectID(&mines[i]);
		xfer->xferInt(&mineOwners[i]);
		xfer->xferInt(&mineParts[i]);
	}

	xferCount(xfer, &oilOrders);
	for (k = 0; k < oilOrders.size(); ++k)
	{
		RebornOilOrder &o = oilOrders[k];
		xfer->xferInt(&o.id);
		xfer->xferInt(&o.playerIndex);
		xfer->xferBool(&o.isWanted);
		xfer->xferInt(&o.barrels);
		xfer->xferInt(&o.centsPerBarrel);
	}
	xferCount(xfer, &goodsOrders);
	xferCount(xfer, &goodsDetails);
	for (k = 0; k < goodsOrders.size() && k < goodsDetails.size(); ++k)
	{
		RebornGoodsOrder &o = goodsOrders[k];
		xfer->xferInt(&o.id);
		xfer->xferInt(&o.playerIndex);
		xferThing(xfer, &o.thing);
		xferEnum(xfer, &o.kind);
		xferEnum(xfer, &o.hauler);
		xfer->xferInt(&o.price);
		xfer->xferInt(&o.healthPercent);
		xfer->xferInt(&o.deliverySeconds);
		xfer->xferObjectID(&goodsDetails[k].object);
	}
	xferCount(xfer, &requests);
	for (k = 0; k < requests.size(); ++k)
	{
		RebornRequest &r = requests[k];
		xfer->xferInt(&r.id);
		xfer->xferInt(&r.playerIndex);
		xferEnum(xfer, &r.kind);
		xfer->xferInt(&r.price);
	}
	xferCount(xfer, &deliveries);
	xferCount(xfer, &deliveryDetails);
	for (k = 0; k < deliveries.size() && k < deliveryDetails.size(); ++k)
	{
		RebornDelivery &d = deliveries[k];
		DeliveryDetail &e = deliveryDetails[k];
		xferThing(xfer, &d.thing);
		xfer->xferInt(&d.fromPlayer);
		xfer->xferInt(&d.toPlayer);
		xfer->xferInt(&d.price);
		xfer->xferInt(&d.secondsLeft);
		xfer->xferInt(&d.percentDone);
		xfer->xferObjectID(&d.truck);
		xferEnum(xfer, &e.kind);
		xferEnum(xfer, &e.hauler);
		xfer->xferInt(&e.healthPercent);
		xfer->xferInt(&e.veterancy);
		xfer->xferReal(&e.distance);
		xfer->xferBool(&e.changedHands);
		xfer->xferInt(&e.tries);
	}
	xfer->xferInt(&regulatedLeft);

	xfer->xferBool(&auctionOpen);
	xfer->xferInt(&auctionBid);
	xfer->xferInt(&auctionBidder);
	xfer->xferInt(&bidLogCount);
	for (i = 0; i < REBORN_BID_LOG; ++i)
	{
		xfer->xferInt(&bidLogPlayer[i]);
		xfer->xferInt(&bidLogAmount[i]);
	}
	xfer->xferInt(&historyCount);
	for (i = 0; i < REBORN_PRICE_HISTORY; ++i)
		xfer->xferInt(&history[i]);
	xfer->xferInt(&derricksTotal);
}

void RebornEconomy::crc( Xfer *xfer )
{
	this->xfer(xfer);
}

void RebornEconomy::loadPostProcess()
{
	m_survey.clear();
	m_classes.clear();
	for (size_t k = 0; k < people.size(); ++k)
	{
		Object *obj = findObject(people[k].id);
		if (obj && people[k].doing == PERSON_INSIDE && obj->getDrawable())
			obj->getDrawable()->setDrawableHidden(TRUE);
	}
}

//-------------------------------------------------------------------------------------------------
// The test script: "<second> <player slot> <action> <arguments>", one a line, # starts a comment.
// The player slot is the number of the slot in the game setup (player0 ...), -1 for nobody.
// The local player's market orders go through network messages, everybody else's straight in.
//-------------------------------------------------------------------------------------------------

static Bool isEarlier( const TestOrder &a, const TestOrder &b ) { return a.frame < b.frame; }

void RebornEconomy::loadTest()
{
	m_testLoaded = TRUE;
	m_test.clear();
	m_testNext = 0;

	FILE *file = fopen(s_testPath, "r");
	if (file == nullptr)
	{
		log("TEST cannot read %s", s_testPath);
		return;
	}
	char line[512];
	while (fgets(line, sizeof(line), file))
	{
		char *comment = strchr(line, '#');
		if (comment)
			*comment = 0;
		const char *seconds = strtok(line, " \t\r\n");
		const char *slot = seconds ? strtok(nullptr, " \t\r\n") : nullptr;
		const char *action = slot ? strtok(nullptr, " \t\r\n") : nullptr;
		if (action == nullptr)
			continue;

		TestOrder order;
		order.frame = (UnsignedInt)(atof(seconds) * LOGICFRAMES_PER_SECOND);
		order.slot = atoi(slot);
		order.action = action;
		order.action.toLower();
		for (const char *arg = strtok(nullptr, " \t\r\n"); arg; arg = strtok(nullptr, " \t\r\n"))
			order.args.push_back(AsciiString(arg));
		m_test.push_back(order);
	}
	fclose(file);
	std::stable_sort(m_test.begin(), m_test.end(), isEarlier);
	log("TEST %d orders from %s", (Int)m_test.size(), s_testPath);
}

void RebornEconomy::runTest()
{
	if (m_testNext >= m_test.size() || !TheGameLogic->isInGame() || TheGameLogic->isInShellGame())
		return;
	while (m_testNext < m_test.size() && m_test[m_testNext].frame <= now())
	{
		const TestOrder order = m_test[m_testNext++];
		Player *player = nullptr;
		if (order.slot >= 0)
		{
			AsciiString name;
			name.format("player%d", order.slot);
			player = ThePlayerList->findPlayerWithNameKey(NAMEKEY(name));
		}
		doTest(order, player);
	}
}

static Int argInt( const TestOrder &order, size_t i, Int fallback = 0 )
{
	return i < order.args.size() ? atoi(order.args[i].str()) : fallback;
}

static AsciiString argText( const TestOrder &order, size_t i )
{
	return i < order.args.size() ? order.args[i] : AsciiString::TheEmptyString;
}

/// "first": the first one of somebody else, "own": the first own one, else the number
template <typename T> static Int pickId( const std::vector<T> &list, const AsciiString &arg, Int index )
{
	if (arg.compareNoCase("first") != 0 && arg.compareNoCase("own") != 0)
		return atoi(arg.str());
	const Bool own = arg.compareNoCase("own") == 0;
	for (size_t i = 0; i < list.size(); ++i)
	{
		if ((list[i].playerIndex == index) == own)
			return list[i].id;
	}
	return -1;
}

static void sendOrder( Int order, Int a, Int b, Int c )
{
	GameMessage *msg = TheMessageStream->appendMessage(GameMessage::MSG_REBORN_ORDER);
	msg->appendIntegerArgument(order);
	msg->appendIntegerArgument(a);
	msg->appendIntegerArgument(b);
	msg->appendIntegerArgument(c);
}

void RebornEconomy::doTest( const TestOrder &order, Player *player )
{
	const AsciiString &action = order.action;
	const Int index = player ? player->getPlayerIndex() : -1;
	log("TEST %s slot=%d player=%d %s %s %s", action.str(), order.slot, index, argText(order, 0).str(), argText(order, 1).str(), argText(order, 2).str());

	if (action == "log")
		return;
	if (action == "quit")
	{
		TheGameEngine->setQuitting(TRUE);
		return;
	}
	if (s_rules == nullptr && action != "cash" && action != "give" && action != "build" && action != "kill" && action != "move")
	{
		log("TEST %s needs the INI block RebornEconomy", action.str());
		return;
	}
	if (action == "day")
	{
		dayOffset = argInt(order, 0, 1) - (Int)(now() / dayFrames() + 1);
		return;
	}
	if (action == "save")
	{
		TheGameState->saveGame(argText(order, 0), UnicodeString(L"reborn test"), SAVE_FILE_TYPE_NORMAL);
		return;
	}
	if (player == nullptr)
	{
		log("TEST no player in slot %d", order.slot);
		return;
	}

	// ---- changes of the state ----
	const ThingTemplate *thing = findThing(argText(order, 0));
	if (action == "cash")
	{
		const Int amount = argInt(order, 0);
		if (amount >= 0)
			player->getMoney()->deposit(amount, FALSE, FALSE);
		else
			player->getMoney()->withdraw(-amount, FALSE);
		return;
	}
	if (action == "oil")
	{
		players[index].barrels = larger(0, argInt(order, 0));
		return;
	}
	if (action == "uranium")
	{
		players[index].uranium = larger(0, argInt(order, 0));
		return;
	}
	if (action == "give" || action == "build" || action == "kill" || action == "move" || action == "ambush" || action == "sellgoods")
	{
		if (thing == nullptr)
		{
			log("TEST unknown object %s", argText(order, 0).str());
			return;
		}
	}
	if (action == "give")
	{
		const Object *beside = home(index);
		const Int count = argInt(order, 1, 1);
		for (Int n = 0; n < count && beside; ++n)
			createUnit(thing, player, beside);
		return;
	}
	if (action == "build")
	{
		Object *made = nullptr;
		if (order.args.size() >= 3)
		{
			AsciiString x = argText(order, 1), y = argText(order, 2);
			Coord3D pos;
			pos.x = (Real)atof(x.str() + (x.startsWith("~") ? 1 : 0));
			pos.y = (Real)atof(y.str() + (y.startsWith("~") ? 1 : 0));
			const Object *center = home(index);
			if (center && x.startsWith("~"))
				pos.x += center->getPosition()->x;
			if (center && y.startsWith("~"))
				pos.y += center->getPosition()->y;
			pos.z = TheTerrainLogic->getGroundHeight(pos.x, pos.y);
			made = TheBuildAssistant->buildObjectNow(nullptr, thing, &pos, 0.0f, player);
			TheTerrainVisual->removeAllBibs();
		}
		else
		{
			made = createBuilding(thing, player);
		}
		log("TEST built %s unit=%d", thing->getName().str(), made ? (Int)made->getID() : 0);
		return;
	}
	if (action == "kill" || action == "move" || action == "ambush")
	{
		VecObjectID chosen;
		for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
		{
			if (!isGone(obj) && ownerOf(obj) == index && obj->getTemplate()->isEquivalentTo(thing))
				chosen.push_back(obj->getID());
		}
		if (action == "ambush")
		{
			handleOrder(player, REBORN_ORDER_AMBUSH, 0, 0, 0, &chosen);
			return;
		}
		for (size_t k = 0; k < chosen.size(); ++k)
		{
			Object *obj = findObject(chosen[k]);
			if (obj == nullptr)
				continue;
			if (action == "kill")
			{
				obj->kill();
			}
			else if (obj->getAIUpdateInterface())
			{
				Coord3D pos;
				pos.x = (Real)argInt(order, 1);
				pos.y = (Real)argInt(order, 2);
				pos.z = TheTerrainLogic->getGroundHeight(pos.x, pos.y);
				obj->getAIUpdateInterface()->aiMoveToPosition(&pos, CMD_FROM_AI);
			}
		}
		log("TEST %s %d objects", action.str(), (Int)chosen.size());
		return;
	}
	if (action == "capture")
	{
		const AsciiString what = argText(order, 0);
		std::vector<Object *> taken;
		if (what == "well")
			taken.push_back(findObject(well));
		else if (what == "mine")
			taken.push_back(findObject(mines[smaller(REBORN_MINE_COUNT - 1, larger(0, argInt(order, 1)))]));
		else if (what == "mines")
			for (Int m = 0; m < REBORN_MINE_COUNT; ++m)
				taken.push_back(findObject(mines[m]));
		else
		{
			const Bool derricks = what == "derricks";
			const ThingTemplate *named = derricks ? nullptr : findThing(argText(order, 1));
			for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
			{
				if (isGone(obj) || ownerOf(obj) == index)
					continue;
				if ((derricks && (flagsOf(obj) & IS_DERRICK)) || (named && obj->getTemplate()->isEquivalentTo(named)))
				{
					taken.push_back(obj);
					if (!derricks)
						break;
				}
			}
		}
		Int count = 0;
		for (size_t k = 0; k < taken.size(); ++k)
		{
			if (taken[k])
			{
				taken[k]->setTeam(player->getDefaultTeam());
				++count;
			}
		}
		log("TEST captured %d", count);
		return;
	}

	// ---- orders ----
	Int a = 0, b = 0, c = 0;
	Int type = -1;
	if (action == "buyoil")				{ type = REBORN_ORDER_BUY_OIL; a = argInt(order, 0); }
	else if (action == "selloil")	{ type = REBORN_ORDER_SELL_OIL; a = argInt(order, 0); }
	else if (action == "autobuy")	{ type = REBORN_ORDER_AUTO_BUY; a = argInt(order, 0); }
	else if (action == "offer")
	{
		type = REBORN_ORDER_OFFER_OIL;
		a = argText(order, 0) == "want" ? 1 : 0;
		b = argInt(order, 1);
		c = argInt(order, 2);
	}
	else if (action == "take")			{ type = REBORN_ORDER_TAKE_OIL; a = pickId(oilOrders, argText(order, 0), index); }
	else if (action == "sellgoods")	{ type = REBORN_ORDER_SELL_GOODS; a = thing->getTemplateID(); b = argInt(order, 1); }
	else if (action == "buygoods")	{ type = REBORN_ORDER_BUY_GOODS; a = pickId(goodsOrders, argText(order, 0), index); }
	else if (action == "regulated")	{ type = REBORN_ORDER_BUY_REGULATED; }
	else if (action == "request")
	{
		type = REBORN_ORDER_REQUEST;
		a = 0;
		while (a < REBORN_GOODS_KIND_COUNT && argText(order, 0).compareNoCase(s_goodsKindNames[a]) != 0)
			++a;
		b = argInt(order, 1);
	}
	else if (action == "fill")
	{
		type = REBORN_ORDER_FILL_REQUEST;
		a = pickId(requests, argText(order, 0), index);
		const ThingTemplate *goods = findThing(argText(order, 1));
		b = goods ? goods->getTemplateID() : 0;
	}
	else if (action == "bid")				{ type = REBORN_ORDER_BID; a = argInt(order, 0); }
	else if (action == "embargo")
	{
		type = REBORN_ORDER_EMBARGO;
		a = argText(order, 0) == "uranium" ? 1 : 0;
		b = argInt(order, 1, 1);
	}

	if (type < 0)
	{
		log("TEST unknown action %s", action.str());
		return;
	}
	if (player == ThePlayerList->getLocalPlayer())
		sendOrder(type, a, b, c);
	else
		handleOrder(player, type, a, b, c, nullptr);
}

//-------------------------------------------------------------------------------------------------
// What the rest of the game calls
//-------------------------------------------------------------------------------------------------

void RebornEconomyReset()
{
	if (s_economy)
		s_economy->reset();
}

void RebornEconomyStart()
{
	// The economy starts by itself in its first update, when the players and the map are there.
}

void RebornEconomyUpdate()
{
	if (s_rules == nullptr && s_testPath[0] == 0)
		return;
	getEconomy().update();
}

Bool RebornEconomyIsActive() { return isActive(); }

Int RebornDay() { return isActive() ? s_economy->day() : 0; }

Int RebornDayFrame() { return isActive() ? s_economy->dayFrame() : 0; }

Int RebornDayFrames() { return s_rules ? s_rules->daySeconds * LOGICFRAMES_PER_SECOND : 1; }

Int RebornOilPrice( Int day )
{
	if (s_rules == nullptr)
		return 0;
	const Int last = s_rules->priceLastDayNumber;
	const Int d = larger(1, smaller(day, last));
	return s_rules->priceFirstDay + (s_rules->priceLastDay - s_rules->priceFirstDay) * (d - 1) / (last - 1);
}

Bool RebornGetPlayer( Int playerIndex, RebornPlayerView *view )
{
	if (!isActive() || view == nullptr || playerIndex < 0 || playerIndex >= MAX_PLAYER_COUNT)
		return FALSE;
	const RebornEconomy &e = *s_economy;
	const PlayerState &p = e.players[playerIndex];
	if (!p.inMatch)
		return FALSE;

	memset(view, 0, sizeof(*view));
	const Bool hasRole = p.role != REBORN_ROLE_NONE;
	view->role = p.role;
	view->barrels = p.barrels;
	view->barrelCapacity = p.capacity;
	view->plants = p.plants;
	view->plantsDry = p.plantsDry;
	view->tankers = p.tankersLoaded;
	view->dayGift = e.giftToday(playerIndex);
	view->dayComplex = hasRole ? s_rules->complexBarrels * p.workers / s_rules->complexWorkers : 0;
	view->dayWells = hasRole && p.ownsWell ? s_rules->wellBarrels : 0;
	view->dayAutoBuy = hasRole && p.autoBuy ? s_rules->dailyQuota : 0;
	view->dayBurn = hasRole ? (p.plants - p.plantsDry) * s_rules->plantBarrels : 0;
	view->workers = p.workers;
	view->workersNeeded = p.complexes * s_rules->complexWorkers;
	view->quotaLeft = e.quotaLeft(playerIndex);
	view->autoBuy = p.autoBuy;
	view->sharedMoneyToday = p.sharedMoneyToday;
	view->uranium = p.uranium;
	view->uraniumCapacity = s_rules->uraniumMax;
	view->minesOwned = p.minesOwned;
	view->silosCounting = p.silosCounting;
	view->silosStopped = p.silosStopped;
	view->siloDaysLeft = p.siloDaysLeft;
	for (Int h = 0; h < REBORN_HAULER_COUNT; ++h)
	{
		view->haulers[h] = findThing(s_rules->haulers[h]) ? 1 : 0;
		view->haulersFree[h] = view->haulers[h] && e.isHaulerFree(playerIndex, (RebornHaulerKind)h) ? 1 : 0;
	}
	view->derricksOwned = p.derricksOwned;
	view->derricksTotal = e.derricksTotal;
	view->canEmbargoOil = e.canEmbargo(playerIndex, FALSE);
	view->canEmbargoUranium = e.canEmbargo(playerIndex, TRUE);
	view->oilEmbargoBy = e.embargoBy(playerIndex, FALSE);
	view->uraniumEmbargoBy = e.embargoBy(playerIndex, TRUE);
	view->dayDerricks = hasRole ? s_rules->derrickBarrels * p.derricksOwned : 0;
	return TRUE;
}

template <typename T> static Int firstOf( const std::vector<T> &list, const T **first )
{
	if (first)
		*first = list.empty() ? nullptr : &list[0];
	return (Int)list.size();
}

Int RebornGetOilOrders( const RebornOilOrder **first )
{
	if (!isActive())
	{
		if (first)
			*first = nullptr;
		return 0;
	}
	return firstOf(s_economy->oilOrders, first);
}

Int RebornGetGoods( const RebornGoodsOrder **first )
{
	if (!isActive())
	{
		if (first)
			*first = nullptr;
		return 0;
	}
	return firstOf(s_economy->goodsOrders, first);
}

Int RebornGetRequests( const RebornRequest **first )
{
	if (!isActive())
	{
		if (first)
			*first = nullptr;
		return 0;
	}
	return firstOf(s_economy->requests, first);
}

Int RebornGetDeliveries( const RebornDelivery **first )
{
	if (!isActive())
	{
		if (first)
			*first = nullptr;
		return 0;
	}
	return firstOf(s_economy->deliveries, first);
}

Int RebornGetStock( Int playerIndex, RebornStockItem *items, Int maxItems )
{
	if (!isActive() || items == nullptr || maxItems <= 0 || playerIndex < 0 || playerIndex >= MAX_PLAYER_COUNT)
		return 0;
	RebornEconomy &e = *s_economy;
	const Player *player = ThePlayerList->getNthPlayer(playerIndex);
	Int count = 0;
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (!(e.flagsOf(obj) & IS_GOODS) || ownerOf(obj) != playerIndex || isGone(obj) || !isFinished(obj) || obj->isContained())
			continue;
		Bool offered = FALSE;
		for (size_t k = 0; k < e.goodsDetails.size() && !offered; ++k)
			offered = e.goodsDetails[k].object == obj->getID();
		if (offered)
			continue;

		Int at = 0;
		while (at < count && !items[at].thing->isEquivalentTo(obj->getTemplate()))
			++at;
		if (at == count)
		{
			if (count == maxItems)
				continue;
			const GoodsRule &rule = s_rules->goods[e.classify(obj->getTemplate()).goods];
			RebornStockItem &item = items[count++];
			item.thing = obj->getTemplate();
			item.kind = rule.kind;
			item.hauler = rule.hauler;
			item.count = 0;
			item.basePrice = rule.price > 0 ? rule.price : obj->getTemplate()->calcCostToBuild(player);
		}
		++items[at].count;
	}
	return count;
}

Int RebornRegulatedGoodsLeft( const ThingTemplate **thing, Int *price )
{
	const ThingTemplate *regulated = s_rules ? findThing(s_rules->regulated.object) : nullptr;
	if (thing)
		*thing = regulated;
	if (price)
		*price = 0;
	if (!isActive() || regulated == nullptr)
		return 0;
	if (price)
	{
		const Player *local = ThePlayerList->getLocalPlayer();
		*price = s_rules->regulated.price > 0 ? s_rules->regulated.price : regulated->calcCostToBuild(local);
	}
	return s_economy->regulatedLeft;
}

void RebornGetAuction( RebornAuctionView *view )
{
	if (view == nullptr)
		return;
	memset(view, 0, sizeof(*view));
	view->bidder = -1;
	if (!isActive())
		return;
	const RebornEconomy &e = *s_economy;
	const Int frame = e.dayFrame();
	view->isOpen = e.auctionOpen;
	const Int framesLeft = e.auctionOpen ? s_rules->auctionSeconds * LOGICFRAMES_PER_SECOND - frame : e.dayFrames() - frame;
	view->secondsLeft = larger(0, (framesLeft + LOGICFRAMES_PER_SECOND - 1) / LOGICFRAMES_PER_SECOND);
	view->bid = e.auctionBid;
	view->bidder = e.auctionBidder;
	view->minimumBid = e.auctionBidder < 0 ? s_rules->auctionStart : e.auctionBid + s_rules->auctionStep;
	view->logCount = e.bidLogCount;
	Int i;
	for (i = 0; i < REBORN_BID_LOG; ++i)
	{
		view->logBidder[i] = e.bidLogPlayer[i];
		view->logBid[i] = e.bidLogAmount[i];
	}
	view->historyCount = e.historyCount;
	for (i = 0; i < REBORN_PRICE_HISTORY; ++i)
		view->history[i] = e.history[i];
}

Int RebornMineOwner( Int mine )
{
	if (!isActive() || mine < 0 || mine >= REBORN_MINE_COUNT)
		return -1;
	return s_economy->mineOwners[mine];
}

Bool RebornMinePosition( Int mine, Coord3D *pos )
{
	if (!isActive() || mine < 0 || mine >= REBORN_MINE_COUNT || pos == nullptr)
		return FALSE;
	const Object *obj = findObject(s_economy->mines[mine]);
	if (obj == nullptr)
		return FALSE;
	*pos = *obj->getPosition();
	return TRUE;
}

Bool RebornWellPosition( Coord3D *pos, Int *ownerIndex )
{
	if (ownerIndex)
		*ownerIndex = -1;
	if (!isActive() || pos == nullptr)
		return FALSE;
	const Object *obj = findObject(s_economy->well);
	if (obj == nullptr)
		return FALSE;
	*pos = *obj->getPosition();
	if (ownerIndex)
		*ownerIndex = s_economy->wellOwner;
	return TRUE;
}

Bool RebornIsEmbargoOn( Int playerIndex, Bool uranium )
{
	if (!isActive() || playerIndex < 0 || playerIndex >= MAX_PLAYER_COUNT)
		return FALSE;
	const PlayerState &p = s_economy->players[playerIndex];
	return uranium ? p.embargoUranium : p.embargoOil;
}

// ---- orders of the local player ----

void RebornSendOrder( Int order, Int a, Int b, Int c )
{
	if (isActive())
		sendOrder(order, a, b, c);
}

void RebornSendBuyOil( Int barrels )												{ RebornSendOrder(REBORN_ORDER_BUY_OIL, barrels, 0, 0); }
void RebornSendSellOil( Int barrels )												{ RebornSendOrder(REBORN_ORDER_SELL_OIL, barrels, 0, 0); }
void RebornSendAutoBuy( Bool on )														{ RebornSendOrder(REBORN_ORDER_AUTO_BUY, on ? 1 : 0, 0, 0); }
void RebornSendOilOrder( Bool isWanted, Int barrels, Int centsPerBarrel )	{ RebornSendOrder(REBORN_ORDER_OFFER_OIL, isWanted ? 1 : 0, barrels, centsPerBarrel); }
void RebornSendTakeOilOrder( Int id )												{ RebornSendOrder(REBORN_ORDER_TAKE_OIL, id, 0, 0); }
void RebornSendSellGoods( const ThingTemplate *thing, Int price )
{
	if (thing)
		RebornSendOrder(REBORN_ORDER_SELL_GOODS, thing->getTemplateID(), price, 0);
}
void RebornSendBuyGoods( Int id )														{ RebornSendOrder(REBORN_ORDER_BUY_GOODS, id, 0, 0); }
void RebornSendBuyRegulatedGoods()													{ RebornSendOrder(REBORN_ORDER_BUY_REGULATED, 0, 0, 0); }
void RebornSendRequest( RebornGoodsKind kind, Int price )		{ RebornSendOrder(REBORN_ORDER_REQUEST, kind, price, 0); }
void RebornSendFillRequest( Int id, const ThingTemplate *thing )	{ RebornSendOrder(REBORN_ORDER_FILL_REQUEST, id, thing ? thing->getTemplateID() : 0, 0); }
void RebornSendBid( Int amount )														{ RebornSendOrder(REBORN_ORDER_BID, amount, 0, 0); }
void RebornSendEmbargo( Bool uranium, Bool on )							{ RebornSendOrder(REBORN_ORDER_EMBARGO, uranium ? 1 : 0, on ? 1 : 0, 0); }

// ---- the places where the game asks ----

void RebornHandleOrder( Player *player, Int order, Int a, Int b, Int c, const VecObjectID *selection )
{
	if (isActive())
		s_economy->handleOrder(player, order, a, b, c, selection);
}

Bool RebornIsPalaceLost( const Player *player )
{
	if (!isActive() || player == nullptr)
		return FALSE;
	const Int index = player->getPlayerIndex();
	return systemOn(REBORN_SYSTEM_PALACE) && index >= 0 && index < MAX_PLAYER_COUNT && s_economy->players[index].palaceLost;
}

Bool RebornCanDetect( const Object *detector, const Object *hidden )
{
	if (!isActive() || hidden == nullptr || !systemOn(REBORN_SYSTEM_HIDDEN))
		return TRUE;
	const UnsignedInt flags = s_economy->flagsOf(hidden);
	if (!(flags & IS_HIDDEN))
		return TRUE;
	return (flags & IS_SCAN_VISIBLE) && detector && (s_economy->flagsOf(detector) & IS_SCANNER);
}

Bool RebornReplacesDeposit( const Object *derrick )
{
	if (!isActive() || derrick == nullptr || !systemOn(REBORN_SYSTEM_EMBARGO) || !(s_economy->flagsOf(derrick) & IS_DERRICK))
		return FALSE;
	const Int owner = ownerOf(derrick);
	return s_economy->players[owner].inMatch && s_economy->players[owner].role != REBORN_ROLE_NONE;
}

/** A nuke silo that is destroyed blows up like its missile, stronger, and takes its base along.
	Not when it is sold, not finished, or its owner is defeated or gave up. */
void RebornOnObjectDie( Object *obj )
{
	if (!isActive() || obj == nullptr || !systemOn(REBORN_SYSTEM_SILO_BLAST))
		return;
	RebornEconomy &e = *s_economy;
	const ThingClass &found = e.classify(obj->getTemplate());
	if (!(found.flags & IS_SILO) || !isFinished(obj))
		return;
	Player *owner = obj->getControllingPlayer();
	if (owner == nullptr || owner->isPlayerDead() || !owner->isPlayerActive() || !e.players[owner->getPlayerIndex()].inMatch)
		return;

	const SiloRule &rule = s_rules->silos[found.silo];
	const ThingTemplate *missileThing = findThing(rule.missile);
	if (missileThing)
	{
		Object *missile = TheThingFactory->newObject(missileThing, owner->getDefaultTeam());
		missile->setPosition(obj->getPosition());
		missile->kill();
	}
	if (s_rules->siloBlastFactor > 1 && rule.damage > 0)
	{
		BlastState blast;
		blast.position = *obj->getPosition();
		blast.frame = now() + LOGICFRAMES_PER_SECOND;
		blast.damage = rule.damage * (s_rules->siloBlastFactor - 1);
		blast.innerRadius = rule.innerRadius;
		blast.radius = rule.radius;
		e.blasts.push_back(blast);
	}
	e.log("SILO destroyed player=%d silo=%d missile=%s blast=%d", owner->getPlayerIndex(), (Int)obj->getID(), rule.missile.str(),
		rule.damage * larger(0, s_rules->siloBlastFactor - 1));
}

UnsignedInt RebornSupplyTrip( const Object *truck, UnsignedInt money )
{
	if (!isActive() || truck == nullptr)
		return money;
	RebornEconomy &e = *s_economy;
	const ThingClass &found = e.classify(truck->getTemplate());
	if (found.gather >= 0 && systemOn(REBORN_SYSTEM_UNIT_RULES))
		money *= (UnsignedInt)larger(1, s_rules->gatherers[found.gather].factor);
	const Int owner = ownerOf(truck);
	if (e.players[owner].inMatch)
		e.players[owner].money[MONEY_SUPPLIES] += (Int)money;
	return money;
}

/** Some objects die after a number of hits by other players' weapons, whatever the size of each hit. Healing, radiation,
	poison and damage that does not lower the health do not count. */
void RebornOnDamage( Object *obj, const DamageInfo *damage )
{
	if (!isActive() || obj == nullptr || damage == nullptr || !systemOn(REBORN_SYSTEM_UNIT_RULES) || s_rules->hitsToKill.empty())
		return;
	if (obj->isEffectivelyDead() || damage->out.m_actualDamageDealt <= 0.0f)
		return;
	const DamageType type = damage->in.m_damageType;
	if (!IsHealthDamagingDamage(type) || type == DAMAGE_HEALING || type == DAMAGE_RADIATION || type == DAMAGE_POISON
			|| type == DAMAGE_UNRESISTABLE || type == DAMAGE_PENALTY || type == DAMAGE_WATER)
		return;
	const Player *owner = obj->getControllingPlayer();
	if (owner == nullptr || damage->in.m_sourcePlayerMask == 0 || BitIsSet(damage->in.m_sourcePlayerMask, owner->getPlayerMask()))
		return;	// nobody's, or its own side's

	RebornEconomy &e = *s_economy;
	const ThingClass &found = e.classify(obj->getTemplate());
	if (found.hits < 0)
		return;
	const Int count = ++e.hits[obj->getID()];
	e.log("HIT unit=%d object=%s hit=%d of %d", (Int)obj->getID(), obj->getTemplate()->getName().str(), count, s_rules->hitsToKill[found.hits].hits);
	if (count >= s_rules->hitsToKill[found.hits].hits)
	{
		e.hits.erase(obj->getID());
		obj->kill();
	}
}

Bool RebornIsInAmbush( const Object *obj )
{
	if (!isActive() || obj == nullptr || !systemOn(REBORN_SYSTEM_UNIT_RULES))
		return FALSE;
	const std::vector<ObjectID> &list = s_economy->ambushers;
	return std::find(list.begin(), list.end(), obj->getID()) != list.end();
}

Snapshot *RebornEconomySnapshot() { return &getEconomy(); }

Bool RebornIsSystemOn( Int system )
{
	return isActive() && system >= 0 && system < REBORN_SYSTEM_COUNT && s_rules->enabled[system];
}

void RebornSetLogFile( const char *path )
{
	strncpy(s_logPath, path ? path : "", sizeof(s_logPath) - 1);
	s_logPath[sizeof(s_logPath) - 1] = 0;
}

void RebornSetTestFile( const char *path )
{
	strncpy(s_testPath, path ? path : "", sizeof(s_testPath) - 1);
	s_testPath[sizeof(s_testPath) - 1] = 0;
}
