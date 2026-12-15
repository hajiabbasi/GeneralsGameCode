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


// FILE: DayLook.cpp //////////////////////////////////////////////////////////////////////////////
// GeneralsReborn @feature hajiabbasi 15/12/2026
// The light of the day is one color that the finished picture of the world is multiplied with. The
// engine's own time of day would color the whole ground anew for every step, which is slow enough to see.
// Rain (or snow on a map with snow) is drawn on the screen and moves along with the camera.
///////////////////////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameClient/DayLook.h"

#include <math.h>

#include "Common/GlobalData.h"
#include "Common/OptionPreferences.h"
#include "Common/RebornEconomy.h"

#include "GameClient/Color.h"
#include "GameClient/Display.h"
#include "GameClient/InGameUI.h"
#include "GameClient/View.h"

#include "GameLogic/GameLogic.h"

#include <Utility/algorithm_adapter.h>

//-------------------------------------------------------------------------------------------------

struct LightKey
{
	Real time;				///< part of the day
	Real top[3];			///< red, green, blue at the top of the screen, which is far away
	Real bottom[3];
};

// The day starts in the morning. The last key is the first one again.
static const LightKey s_light[] =
{
	{ 0.00f,	{ 0.80f, 0.70f, 0.74f },	{ 0.74f, 0.68f, 0.76f } },	// the sun comes up
	{ 0.09f,	{ 1.00f, 0.90f, 0.78f },	{ 0.94f, 0.88f, 0.82f } },	// morning
	{ 0.24f,	{ 1.00f, 0.98f, 0.93f },	{ 1.00f, 0.98f, 0.94f } },
	{ 0.32f,	{ 1.00f, 1.00f, 1.00f },	{ 1.00f, 1.00f, 1.00f } },	// noon
	{ 0.50f,	{ 1.00f, 1.00f, 0.98f },	{ 1.00f, 1.00f, 0.98f } },
	{ 0.62f,	{ 1.00f, 0.80f, 0.58f },	{ 1.00f, 0.86f, 0.70f } },	// evening
	{ 0.71f,	{ 0.92f, 0.60f, 0.48f },	{ 0.80f, 0.62f, 0.60f } },
	{ 0.79f,	{ 0.48f, 0.46f, 0.68f },	{ 0.44f, 0.46f, 0.70f } },
	{ 0.86f,	{ 0.36f, 0.44f, 0.70f },	{ 0.40f, 0.48f, 0.74f } },	// night
	{ 0.94f,	{ 0.38f, 0.45f, 0.70f },	{ 0.42f, 0.49f, 0.74f } },
	{ 1.00f,	{ 0.80f, 0.70f, 0.74f },	{ 0.74f, 0.68f, 0.76f } },
};

enum
{
	DROP_COUNT = 420,					///< for a screen of 1920 x 1080
	RAIN_CHANCE = 35,					///< days of a hundred
};

struct Drop
{
	Real x, y;				///< part of the screen, 0 to 1
	Real depth;				///< 0 far away, 1 closeness
	Real phase;
};

static Drop s_drops[DROP_COUNT];
static Bool s_dropsMade = FALSE;
static UnsignedInt s_lastTime = 0;
static Real s_clock = 0.0f;
static Bool s_hasGround = FALSE;
static Coord3D s_ground;						///< the place on the ground that was in the middle of the last picture

static Bool s_settingRead = FALSE;
static Bool s_isOn = TRUE;

//-------------------------------------------------------------------------------------------------
Bool IsDayLookOn()
{
	if( !s_settingRead )
	{
		s_settingRead = TRUE;
		OptionPreferences preferences;
		s_isOn = preferences.getBool( "DayAndRain", TRUE );
	}
	return s_isOn;
}

//-------------------------------------------------------------------------------------------------
void SetDayLookOn( Bool on )
{
	s_settingRead = TRUE;
	s_isOn = on;

	OptionPreferences preferences;
	preferences.setBool( "DayAndRain", on );
	preferences.write();
}

//-------------------------------------------------------------------------------------------------
/** A number from 0 to 99 that depends on the day only, so all players of a match see the same weather */
//-------------------------------------------------------------------------------------------------
static Int getDayNumber( Int day, Int salt )
{
	UnsignedInt value = (UnsignedInt)day * 2654435761u + (UnsignedInt)salt * 40503u;
	value ^= value >> 15;
	value *= 2246822519u;
	value ^= value >> 13;
	return (Int)(value % 100);
}

//-------------------------------------------------------------------------------------------------
/** How strong it rains, 0 to 1 */
//-------------------------------------------------------------------------------------------------
static Real getRain( Int day, Real time )
{
	if( day < 2 || getDayNumber( day, 1 ) >= RAIN_CHANCE )
		return 0.0f;

	const Real start = 0.04f + getDayNumber( day, 2 ) * 0.0045f;
	const Real length = 0.30f + getDayNumber( day, 3 ) * 0.0030f;
	const Real fade = 0.06f;
	const Real inside = std::min( time - start, start + length - time );
	return std::max( 0.0f, std::min( 1.0f, inside / fade ) );
}

//-------------------------------------------------------------------------------------------------
static Color makeLight( const Real *light )
{
	return GameMakeColor( (UnsignedByte)(light[0] * 255.0f + 0.5f), (UnsignedByte)(light[1] * 255.0f + 0.5f), (UnsignedByte)(light[2] * 255.0f + 0.5f), 255 );
}

//-------------------------------------------------------------------------------------------------
static void drawLight( Real time, Real rain )
{
	const Int count = ARRAY_SIZE( s_light );
	Int next = 1;
	while( next < count - 1 && s_light[next].time <= time )
		++next;

	const LightKey &from = s_light[next - 1];
	const LightKey &to = s_light[next];
	Real part = (time - from.time) / (to.time - from.time);
	part = part * part * (3.0f - 2.0f * part);

	// A map that is dark by itself must not become black.
	Real strength = 1.0f;
	if( TheGlobalData->m_timeOfDay == TIME_OF_DAY_NIGHT )
		strength = 0.35f;
	else if( TheGlobalData->m_timeOfDay == TIME_OF_DAY_EVENING )
		strength = 0.75f;

	static const Real rainLight[3] = { 0.72f, 0.78f, 0.86f };
	Real top[3], bottom[3];
	Bool isPlain = TRUE;
	for( Int i = 0; i < 3; ++i )
	{
		const Real wet = 1.0f - rain * (1.0f - rainLight[i]);
		top[i] = (1.0f - strength * (1.0f - (from.top[i] + (to.top[i] - from.top[i]) * part))) * wet;
		bottom[i] = (1.0f - strength * (1.0f - (from.bottom[i] + (to.bottom[i] - from.bottom[i]) * part))) * wet;
		if( top[i] < 0.998f || bottom[i] < 0.998f )
			isPlain = FALSE;
	}

	if( !isPlain )
		TheDisplay->multiplyScreen( makeLight( top ), makeLight( bottom ) );
}

//-------------------------------------------------------------------------------------------------
static void makeDrops()
{
	// No random numbers of the game here, so nothing else changes because of the rain.
	UnsignedInt seed = 12345;
	for( Int i = 0; i < DROP_COUNT; ++i )
	{
		Real part[4];
		for( Int j = 0; j < 4; ++j )
		{
			seed = seed * 1664525u + 1013904223u;
			part[j] = (seed >> 16) / 65536.0f;
		}
		s_drops[i].x = part[0];
		s_drops[i].y = part[1];
		s_drops[i].depth = part[2] * part[2];	// more of them far away
		s_drops[i].phase = part[3];
	}
	s_dropsMade = TRUE;
}

//-------------------------------------------------------------------------------------------------
static Real wrap( Real value )
{
	return value - (Real)floor( value );
}

//-------------------------------------------------------------------------------------------------
static void drawRain( Real rain, Real seconds )
{
	if( !s_dropsMade )
		makeDrops();

	const Real width = (Real)TheDisplay->getWidth();
	const Real height = (Real)TheDisplay->getHeight();
	const Real scale = height / 1080.0f;
	const Bool isSnow = TheGlobalData->m_weather == WEATHER_SNOWY;
	const Int count = std::min( (Int)DROP_COUNT, (Int)(DROP_COUNT * (width * height) / (1920.0f * 1080.0f)) );
	const Int used = (Int)(count * rain);

	// When the camera moves over the ground the drops stay over their places.
	Real moveX = 0.0f, moveY = 0.0f;
	ICoord2D middle, before;
	middle.x = (Int)(width * 0.5f);
	middle.y = (Int)(height * 0.4f);
	if( s_hasGround && TheTacticalView->worldToScreen( &s_ground, &before ) )
	{
		moveX = (before.x - middle.x) / width;
		moveY = (before.y - middle.y) / height;
		if( fabs( moveX ) > 0.5f || fabs( moveY ) > 0.5f )
			moveX = moveY = 0.0f;	// a jump
	}
	s_hasGround = TheTacticalView->screenToTerrain( &middle, &s_ground );

	const Real fall = isSnow ? 0.10f : 1.55f;			// screen heights a second
	const Real slant = isSnow ? 0.03f : -0.16f;

	for( Int i = 0; i < count; ++i )
	{
		Drop &drop = s_drops[i];
		const Real closeness = 0.55f + 0.45f * drop.depth;
		drop.y = wrap( drop.y + fall * closeness * seconds + moveY * closeness );
		drop.x = wrap( drop.x + slant * closeness * seconds + moveX * closeness );
		if( i >= used )
			continue;

		// The area is a little larger than the screen, so nothing appears or ends inside of it.
		const Real x = (drop.x * 1.1f - 0.05f) * width;
		const Real y = (drop.y * 1.1f - 0.05f) * height;
		Display::SmoothPoint line[2];

		if( isSnow )
		{
			const Real sway = (Real)sin( s_clock * 1.3f + drop.phase * 6.283f ) * 14.0f * scale;
			const Real size = (1.4f + 2.2f * drop.depth) * scale;
			line[0].x = x + sway - size * 0.5f;
			line[0].y = y;
			line[1].x = x + sway + size * 0.5f;
			line[1].y = y;
			line[0].color = line[1].color = GameMakeColor( 240, 244, 250, (UnsignedByte)(90 + 110 * drop.depth) );
			TheDisplay->drawSmoothLine( line, 2, size );
		}
		else
		{
			const Real length = (16.0f + 30.0f * drop.depth) * scale;
			line[0].x = x - slant / fall * length * (width / height);
			line[0].y = y - length;
			line[1].x = x;
			line[1].y = y;
			line[0].color = GameMakeColor( 190, 205, 225, 0 );
			line[1].color = GameMakeColor( 205, 218, 235, (UnsignedByte)(52 + 70 * drop.depth) );
			TheDisplay->drawSmoothLine( line, 2, (0.9f + 0.6f * drop.depth) * std::max( 1.0f, scale ) );
		}
	}

	if( isSnow )
		return;

	// Where drops hit the ground a small ring opens.
	const Int rings = used / 5;
	for( Int ring = 0; ring < rings; ++ring )
	{
		const Drop &drop = s_drops[ring];
		const Real age = wrap( s_clock * 2.6f + drop.phase );
		const Int round = (Int)floor( s_clock * 2.6f + drop.phase );
		const Real x = wrap( drop.phase * 7.31f + round * 0.6180f + ring * 0.137f ) * width;
		const Real y = wrap( drop.depth * 3.77f + round * 0.7549f + ring * 0.319f ) * height;
		const Real radius = (1.5f + 5.5f * age) * scale;
		Display::SmoothPoint points[12];
		for( Int corner = 0; corner < 12; ++corner )
		{
			const Real angle = corner * 6.2831853f / 12.0f;
			points[corner].x = x + (Real)cos( angle ) * radius;
			points[corner].y = y + (Real)sin( angle ) * radius * 0.55f;
			points[corner].color = GameMakeColor( 215, 226, 240, (UnsignedByte)(80.0f * (1.0f - age)) );
		}
		TheDisplay->drawSmoothLine( points, 12, 1.0f, TRUE );
	}
}

//-------------------------------------------------------------------------------------------------
void DrawDayLook()
{
	if( !RebornEconomyIsActive() || !RebornIsSystemOn( REBORN_SYSTEM_DAY_NIGHT ) || !IsDayLookOn() || !TheGameLogic->isInGame() || TheGameLogic->isInShellGame() || TheGameLogic->isLoadingMap() )
	{
		s_hasGround = FALSE;
		return;
	}

	const UnsignedInt now = timeGetTime();
	Real seconds = (now - s_lastTime) * 0.001f;
	s_lastTime = now;
	if( seconds > 0.1f || TheGameLogic->isGamePaused() )
		seconds = 0.0f;
	s_clock += seconds;
	if( s_clock > 3600.0f )
		s_clock -= 3600.0f;

	const Real time = (Real)RebornDayFrame() / (Real)std::max( 1, RebornDayFrames() );
	const Real rain = getRain( RebornDay(), time );

	TheDisplay->beginBatch();
	drawLight( time, rain );
	if( rain > 0.0f )
		drawRain( rain, seconds );
	else
		s_hasGround = FALSE;
	TheDisplay->endBatch();
}
