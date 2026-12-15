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

// FILE: RebornRules.h ////////////////////////////////////////////////////////////////////////////
// GeneralsReborn @feature hajiabbasi 15/12/2026
// The places where the rest of the game asks the economy of RebornEconomy.h. Everything here does
// nothing and changes nothing while RebornEconomyIsActive() is false.
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

#include "GameLogic/AI.h"

class DamageInfo;
class INI;
class Object;
class Player;
class Snapshot;

// Orders of a player, argument 0 of MSG_REBORN_ORDER. The other three arguments depend on it.
enum RebornOrderType
{
	REBORN_ORDER_BUY_OIL,				///< barrels
	REBORN_ORDER_SELL_OIL,			///< barrels
	REBORN_ORDER_AUTO_BUY,			///< on
	REBORN_ORDER_OFFER_OIL,			///< is wanted, barrels, cents for a barrel
	REBORN_ORDER_TAKE_OIL,			///< id
	REBORN_ORDER_SELL_GOODS,		///< template, price
	REBORN_ORDER_BUY_GOODS,			///< id
	REBORN_ORDER_BUY_REGULATED,
	REBORN_ORDER_REQUEST,				///< kind, price
	REBORN_ORDER_FILL_REQUEST,	///< id, template or 0
	REBORN_ORDER_BID,						///< amount
	REBORN_ORDER_EMBARGO,				///< uranium, on
	REBORN_ORDER_AMBUSH,				///< the selected units switch ambush mode

	REBORN_ORDER_COUNT
};

/// An order of the local player, sent as MSG_REBORN_ORDER (the Send functions of RebornEconomy.h use it too)
void RebornSendOrder( Int order, Int a, Int b, Int c );

/// An order has arrived on all computers. The selection is null without selected units.
void RebornHandleOrder( Player *player, Int order, Int a, Int b, Int c, const VecObjectID *selection );

Bool RebornIsPalaceLost( const Player *player );													///< such a player is defeated
Bool RebornCanDetect( const Object *detector, const Object *hidden );			///< may a stealth detector reveal this object
Bool RebornReplacesDeposit( const Object *derrick );											///< an oil derrick that gives barrels, no money
void RebornOnObjectDie( Object *obj );																		///< a destroyed nuke silo takes its base along
UnsignedInt RebornSupplyTrip( const Object *truck, UnsignedInt money );		///< what a trip with supplies is worth
Bool RebornIsInAmbush( const Object *obj );
void RebornOnDamage( Object *obj, const DamageInfo *damage );								///< counts the hits of objects that die after a number of hits

Snapshot *RebornEconomySnapshot();																				///< state for the CRC and for save games
void parseRebornEconomyBlock( INI *ini );																	///< the INI block RebornEconomy

// Tests: a log of the economy, and a script with orders for single player games
void RebornSetLogFile( const char *path );
void RebornSetTestFile( const char *path );
