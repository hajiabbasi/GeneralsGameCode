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


// FILE: RebornEconomyStub.cpp ////////////////////////////////////////////////////////////////////
// GeneralsReborn @feature hajiabbasi 15/12/2026
// STUB, DELETE THIS FILE (and its line in CMakeLists.txt) WHEN THE REAL RebornEconomy.cpp IS MERGED.
// Made-up values so that the market window can be built and looked at before the logic exists.
// It is active in every skirmish and LAN game. The local role comes from the base side of the army:
// China = producer, GLA = importer, others none; the environment variable REBORN_STUB_ROLE
// (producer, importer, none) overrides it. Orders change the made-up values on this computer only.
///////////////////////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "Common/RebornEconomy.h"

#include <stdlib.h>
#include <string.h>

#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/ThingFactory.h"
#include "Common/ThingTemplate.h"

#include "GameLogic/GameLogic.h"
#include "GameLogic/TerrainLogic.h"

enum { STUB_DAY_FRAMES = 3600, STUB_MAX = 8 };

static RebornOilOrder s_oil[STUB_MAX];
static Int s_oilCount = 0;
static RebornGoodsOrder s_goods[STUB_MAX];
static Int s_goodsCount = 0;
static RebornRequest s_requests[STUB_MAX];
static Int s_requestCount = 0;
static RebornDelivery s_deliveries[STUB_MAX];
static Int s_deliveryCount = 0;
static UnsignedInt s_madeFrame = 0xFFFFFFFF;
static Int s_regulatedLeft = 2;
static Int s_extraBarrels = 0;
static Int s_boughtToday = 0;
static Int s_boughtDay = 0;
static Bool s_autoBuy = FALSE;
static Bool s_embargo[2] = { FALSE, FALSE };
static Int s_myBid = 0;
static Int s_nextId = 100;

static Int localIndex()
{
	return ThePlayerList && ThePlayerList->getLocalPlayer() ? ThePlayerList->getLocalPlayer()->getPlayerIndex() : 0;
}

static RebornRole roleOf( Player *player )
{
	if( player == nullptr )
		return REBORN_ROLE_NONE;
	if( player->isLocalPlayer() )
	{
		const char *forced = getenv( "REBORN_STUB_ROLE" );
		if( forced && strcmp( forced, "producer" ) == 0 ) return REBORN_ROLE_PRODUCER;
		if( forced && strcmp( forced, "importer" ) == 0 ) return REBORN_ROLE_IMPORTER;
		if( forced && strcmp( forced, "none" ) == 0 ) return REBORN_ROLE_NONE;
	}
	if( player->getBaseSide() == "China" ) return REBORN_ROLE_PRODUCER;
	if( player->getBaseSide() == "GLA" ) return REBORN_ROLE_IMPORTER;
	return REBORN_ROLE_NONE;
}

/** another player that really plays, or the local one */
static Int otherPlayer( Int nth )
{
	Int found = 0;
	for( Int i = 0; i < ThePlayerList->getPlayerCount(); ++i )
	{
		Player *player = ThePlayerList->getNthPlayer( i );
		if( player && player->isPlayableSide() && !player->isLocalPlayer() && player->getPlayerTemplate() != nullptr )
		{
			if( found++ == nth )
				return i;
		}
	}
	return localIndex();
}

static const ThingTemplate *thing( const char *name )
{
	return TheThingFactory ? TheThingFactory->findTemplate( name, FALSE ) : nullptr;
}

static void makeLists()
{
	if( s_madeFrame <= TheGameLogic->getFrame() && s_oilCount > 0 )
		return;
	s_madeFrame = TheGameLogic->getFrame();
	const Int me = localIndex(), a = otherPlayer( 0 ), b = otherPlayer( 1 );

	s_oilCount = 0;
	RebornOilOrder o1 = { 1, a, FALSE, 400, 350 };
	RebornOilOrder o2 = { 2, b, TRUE, 200, 300 };
	RebornOilOrder o3 = { 3, me, FALSE, 300, 450 };
	s_oil[s_oilCount++] = o1; s_oil[s_oilCount++] = o2; s_oil[s_oilCount++] = o3;

	s_goodsCount = 0;
	const char *names[] = { "ChinaTankOverlord", "AmericaTankCrusader", "AmericaVehicleComanche", "ChinaGattlingCannon", "AmericaJetRaptor" };
	const RebornGoodsKind kinds[] = { REBORN_GOODS_TANK, REBORN_GOODS_TANK, REBORN_GOODS_HELICOPTER, REBORN_GOODS_DEFENSE, REBORN_GOODS_AIRCRAFT };
	const Int prices[] = { 2400, 1050, 1900, 2100, 4800 };
	for( Int g = 0; g < 5; ++g )
	{
		RebornGoodsOrder order;
		order.id = 10 + g;
		order.playerIndex = g == 3 ? me : (g % 2 ? a : b);
		order.thing = thing( names[g] );
		order.kind = kinds[g];
		order.hauler = kinds[g] == REBORN_GOODS_TANK ? REBORN_HAULER_TANK : kinds[g] == REBORN_GOODS_DEFENSE ? REBORN_HAULER_MODULE : REBORN_HAULER_PLANE;
		order.price = prices[g];
		order.healthPercent = g == 1 ? 88 : 100;
		order.deliverySeconds = 45 + g * 10;
		if( order.thing )
			s_goods[s_goodsCount++] = order;
	}

	s_requestCount = 0;
	RebornRequest r1 = { 20, a, REBORN_GOODS_AIRCRAFT, 5200 };
	RebornRequest r2 = { 21, b, REBORN_GOODS_TANK, 900 };
	RebornRequest r3 = { 22, me, REBORN_GOODS_DEFENSE, 1700 };
	s_requests[s_requestCount++] = r1; s_requests[s_requestCount++] = r2; s_requests[s_requestCount++] = r3;
}

void RebornEconomyReset() { s_oilCount = 0; s_madeFrame = 0xFFFFFFFF; s_regulatedLeft = 2; s_extraBarrels = 0; s_deliveryCount = 0; }
void RebornEconomyStart() { }
void RebornEconomyUpdate() { }

Bool RebornEconomyIsActive()
{
	return TheGameLogic && TheGameLogic->isInGame() && !TheGameLogic->isInShellGame() &&
		(TheGameLogic->isInSkirmishGame() || TheGameLogic->isInMultiplayerGame() || TheGameLogic->isInReplayGame());
}

Int RebornDay() { return (Int)(TheGameLogic->getFrame() / STUB_DAY_FRAMES) + 3; }
Int RebornDayFrame() { return (Int)(TheGameLogic->getFrame() % STUB_DAY_FRAMES); }
Int RebornDayFrames() { return STUB_DAY_FRAMES; }
Int RebornOilPrice( Int day ) { if( day > 31 ) day = 31; if( day < 1 ) day = 1; return 2000 + 3000 * (day - 1) / 30; }

Bool RebornGetPlayer( Int playerIndex, RebornPlayerView *view )
{
	Player *player = ThePlayerList ? ThePlayerList->getNthPlayer( playerIndex ) : nullptr;
	if( player == nullptr || !RebornEconomyIsActive() )
		return FALSE;

	memset( view, 0, sizeof( *view ) );
	const Int frame = RebornDayFrame();
	if( s_boughtDay != RebornDay() ) { s_boughtDay = RebornDay(); s_boughtToday = 0; }
	view->role = roleOf( player );
	const Bool producer = view->role == REBORN_ROLE_PRODUCER;
	view->barrelCapacity = producer ? 4500 : 2500;
	view->barrels = (producer ? 2760 : 820) + s_extraBarrels - frame / 30;
	if( view->barrels < 0 ) view->barrels = 0;
	if( view->barrels > view->barrelCapacity ) view->barrels = view->barrelCapacity;
	view->plants = producer ? 3 : 4;
	view->plantsDry = 0;
	view->tankers = 2;
	view->dayGift = producer ? 0 : 300;
	view->dayComplex = producer ? 400 : 0;
	view->workers = producer ? 4 : 0;
	view->workersNeeded = producer ? 6 : 0;
	view->dayWells = producer ? 0 : 200;
	view->dayDerricks = 150;
	view->derricksOwned = 3;
	view->derricksTotal = producer ? 3 : 5;
	view->dayAutoBuy = s_autoBuy ? 500 : 0;
	view->dayBurn = view->plants * 180;
	view->quotaLeft = 500 - s_boughtToday;
	view->autoBuy = s_autoBuy;
	view->sharedMoneyToday = producer ? 1112 : 0;
	view->uranium = producer ? 540 : 260;
	view->uraniumCapacity = 800;
	view->minesOwned = producer ? 2 : 1;
	view->silosCounting = producer ? 2 : 1;
	view->silosStopped = 0;
	view->siloDaysLeft = 4;
	for( Int h = 0; h < REBORN_HAULER_COUNT; ++h ) { view->haulers[h] = h == REBORN_HAULER_TANK ? 2 : 1; view->haulersFree[h] = 1; }
	view->canEmbargoOil = producer;
	view->canEmbargoUranium = FALSE;
	view->oilEmbargoBy = !producer && view->role == REBORN_ROLE_IMPORTER && getenv( "REBORN_STUB_EMBARGO" ) ? otherPlayer( 0 ) : -1;
	view->uraniumEmbargoBy = view->oilEmbargoBy;
	return TRUE;
}

Int RebornGetOilOrders( const RebornOilOrder **first ) { makeLists(); *first = s_oil; return s_oilCount; }
Int RebornGetGoods( const RebornGoodsOrder **first ) { makeLists(); *first = s_goods; return s_goodsCount; }
Int RebornGetRequests( const RebornRequest **first ) { makeLists(); *first = s_requests; return s_requestCount; }

Int RebornGetDeliveries( const RebornDelivery **first )
{
	makeLists();
	if( s_deliveryCount == 0 && s_goodsCount > 1 )
	{
		RebornDelivery d;
		d.thing = s_goods[0].thing; d.fromPlayer = otherPlayer( 0 ); d.toPlayer = localIndex(); d.price = 2400;
		d.truck = INVALID_ID;
		s_deliveries[s_deliveryCount++] = d;
		d.thing = s_goods[3 < s_goodsCount ? 3 : 1].thing; d.fromPlayer = localIndex(); d.toPlayer = otherPlayer( 1 ); d.price = 800;
		s_deliveries[s_deliveryCount++] = d;
	}
	for( Int i = 0; i < s_deliveryCount; ++i )
	{
		const Int total = 60 + i * 20;
		const Int done = (Int)(TheGameLogic->getFrame() / 30 + i * 25) % total;
		s_deliveries[i].secondsLeft = total - done;
		s_deliveries[i].percentDone = done * 100 / total;
	}
	*first = s_deliveries;
	return s_deliveryCount;
}

Int RebornGetStock( Int playerIndex, RebornStockItem *items, Int maxItems )
{
	const char *names[] = { "AmericaJetStealthFighter", "GLAVehicleTechnical", "ChinaTankBattleMaster", "GLAStingerSite", "AmericaPatriotBattery" };
	const RebornGoodsKind kinds[] = { REBORN_GOODS_AIRCRAFT, REBORN_GOODS_TANK, REBORN_GOODS_TANK, REBORN_GOODS_DEFENSE, REBORN_GOODS_DEFENSE };
	const Int counts[] = { 1, 4, 2, 1, 2 };
	const Int prices[] = { 4000, 480, 800, 1500, 1200 };
	Int count = 0;
	for( Int i = 0; i < 5 && count < maxItems; ++i )
	{
		const ThingTemplate *t = thing( names[i] );
		if( t == nullptr ) continue;
		items[count].thing = t;
		items[count].kind = kinds[i];
		items[count].hauler = kinds[i] == REBORN_GOODS_TANK ? REBORN_HAULER_TANK : kinds[i] == REBORN_GOODS_DEFENSE ? REBORN_HAULER_MODULE : REBORN_HAULER_PLANE;
		items[count].count = counts[i];
		items[count].basePrice = prices[i];
		++count;
	}
	return count;
}

Int RebornRegulatedGoodsLeft( const ThingTemplate **t, Int *price )
{
	*t = thing( "RebornF18" );
	if( *t == nullptr ) *t = thing( "AmericaJetRaptor" );
	*price = 2500;
	return s_regulatedLeft;
}

void RebornGetAuction( RebornAuctionView *view )
{
	memset( view, 0, sizeof( *view ) );
	const Int seconds = RebornDayFrame() / 30;
	view->isOpen = seconds < 30;
	view->secondsLeft = view->isOpen ? 30 - seconds : 120 - seconds;
	const Int raised = view->isOpen ? seconds / 4 : 7;
	view->bid = 1000 + raised * 200;
	view->bidder = raised == 0 ? -1 : (raised % 2 ? otherPlayer( 0 ) : otherPlayer( 1 ));
	if( s_myBid > view->bid ) { view->bid = s_myBid; view->bidder = localIndex(); }
	view->minimumBid = view->bid + 100;
	view->logCount = raised < REBORN_BID_LOG ? raised : REBORN_BID_LOG;
	for( Int i = 0; i < view->logCount; ++i )
	{
		view->logBidder[i] = (raised - i) % 2 ? otherPlayer( 0 ) : otherPlayer( 1 );
		view->logBid[i] = 1000 + (raised - i) * 200;
	}
	static const Int past[] = { 1100, 1400, 1250, 1700, 1900, 1600, 2200, 2050, 2600, 2400 };
	view->historyCount = REBORN_PRICE_HISTORY;
	for( Int h = 0; h < REBORN_PRICE_HISTORY; ++h )
		view->history[h] = past[h];
}

Int RebornMineOwner( Int mine )
{
	if( mine == 0 ) return localIndex();
	if( mine == 1 || mine == 3 ) return otherPlayer( 0 );
	return -1;
}

Bool RebornMinePosition( Int mine, Coord3D *pos )
{
	const Region3D *extent = nullptr;
	Region3D box;
	TheTerrainLogic->getExtent( &box );
	extent = &box;
	const Real mx = (extent->lo.x + extent->hi.x) * 0.5f, my = (extent->lo.y + extent->hi.y) * 0.5f;
	const Real qx = (extent->hi.x - extent->lo.x) * 0.25f, qy = (extent->hi.y - extent->lo.y) * 0.25f;
	pos->x = mx + (mine % 2 ? qx : -qx);
	pos->y = my + (mine < 2 ? qy : -qy);	// north is +y
	pos->z = 0.0f;
	return TRUE;
}

Bool RebornWellPosition( Coord3D *pos, Int *ownerIndex )
{
	Region3D box;
	TheTerrainLogic->getExtent( &box );
	pos->x = (box.lo.x + box.hi.x) * 0.5f;
	pos->y = (box.lo.y + box.hi.y) * 0.5f;
	pos->z = 0.0f;
	*ownerIndex = otherPlayer( 0 );
	return TRUE;
}

Bool RebornIsEmbargoOn( Int playerIndex, Bool uranium ) { return playerIndex == localIndex() && s_embargo[uranium ? 1 : 0]; }

void RebornSendBuyOil( Int barrels ) { s_boughtToday += barrels; s_extraBarrels += barrels; }
void RebornSendSellOil( Int barrels ) { s_extraBarrels -= barrels; }
void RebornSendAutoBuy( Bool on ) { s_autoBuy = on; }
void RebornSendOilOrder( Bool isWanted, Int barrels, Int centsPerBarrel )
{
	makeLists();
	if( s_oilCount >= STUB_MAX ) return;
	RebornOilOrder order = { s_nextId++, localIndex(), isWanted, barrels, centsPerBarrel };
	s_oil[s_oilCount++] = order;
	if( !isWanted ) s_extraBarrels -= barrels;
}
void RebornSendTakeOilOrder( Int id )
{
	for( Int i = 0; i < s_oilCount; ++i )
		if( s_oil[i].id == id ) { s_oil[i] = s_oil[--s_oilCount]; return; }
}
void RebornSendSellGoods( const ThingTemplate *t, Int price )
{
	if( s_goodsCount >= STUB_MAX || t == nullptr ) return;
	RebornGoodsOrder order;
	order.id = s_nextId++; order.playerIndex = localIndex(); order.thing = t; order.kind = REBORN_GOODS_TANK;
	order.hauler = REBORN_HAULER_TANK; order.price = price; order.healthPercent = 100; order.deliverySeconds = 50;
	s_goods[s_goodsCount++] = order;
}
void RebornSendBuyGoods( Int id )
{
	for( Int i = 0; i < s_goodsCount; ++i )
		if( s_goods[i].id == id ) { s_goods[i] = s_goods[--s_goodsCount]; return; }
}
void RebornSendBuyRegulatedGoods() { if( s_regulatedLeft > 0 ) --s_regulatedLeft; }
void RebornSendRequest( RebornGoodsKind kind, Int price )
{
	if( s_requestCount >= STUB_MAX ) return;
	RebornRequest request = { s_nextId++, localIndex(), kind, price };
	s_requests[s_requestCount++] = request;
}
void RebornSendFillRequest( Int id, const ThingTemplate *t )
{
	for( Int i = 0; i < s_requestCount; ++i )
		if( s_requests[i].id == id ) { s_requests[i] = s_requests[--s_requestCount]; return; }
}
void RebornSendBid( Int amount ) { s_myBid = amount; }
void RebornSendEmbargo( Bool uranium, Bool on ) { s_embargo[uranium ? 1 : 0] = on; }
