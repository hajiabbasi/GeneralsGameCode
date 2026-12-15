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


// FILE: MarketWindow.cpp /////////////////////////////////////////////////////////////////////////
// GeneralsReborn @feature hajiabbasi 15/12/2026
// The market window (tabs oil, war gear and uranium) and the strip with the stores at the top of the
// screen. Everything is drawn in code at the size of the screen from a design of 1240 x 690 pixels.
// The positions are written for left to right; in Persian the whole window is mirrored and the text
// runs from the right. The window reads RebornEconomy.h and sends orders only with its Send functions.
///////////////////////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameClient/MarketWindow.h"

#include <math.h>
#include <map>
#include <vector>

#include "Common/Energy.h"
#include "Common/GameAudio.h"
#include "Common/GameUtility.h"
#include "Common/GlobalData.h"
#include "Common/Money.h"
#include "Common/NameKeyGenerator.h"
#include "Common/OptionPreferences.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/PlayerTemplate.h"
#include "Common/Radar.h"
#include "Common/RebornEconomy.h"
#include "Common/ThingTemplate.h"

#include "GameClient/Color.h"
#include "GameClient/DayLook.h"
#include "GameClient/Display.h"
#include "GameClient/GameText.h"
#include "GameClient/GameWindow.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/Image.h"
#include "GameClient/InGameUI.h"
#include "GameClient/Mouse.h"

#include "GameLogic/GameLogic.h"
#include "GameLogic/VictoryConditions.h"

#include "MarketText.h"

#include <Utility/algorithm_adapter.h>

//-------------------------------------------------------------------------------------------------
// TYPES AND STATE
//-------------------------------------------------------------------------------------------------

enum MarketTab
{
	TAB_OIL,
	TAB_ARMS,
	TAB_URANIUM,

	TAB_COUNT
};

enum TextAlign
{
	ALIGN_START,	///< where reading starts: left in English, right in Persian
	ALIGN_MIDDLE,
	ALIGN_END,
};

enum ButtonLook
{
	LOOK_PLAIN,
	LOOK_GO,			///< the main button, filled with the color of the army
	LOOK_EMBARGO,	///< red outline
	LOOK_EMBARGO_ON,
};

enum MarketAction
{
	MKT_NONE = -1,
	MKT_CLOSE,
	MKT_TAB,
	MKT_LANGUAGE,
	MKT_WEATHER,
	MKT_OPEN,
	MKT_LOT,
	MKT_AUTO_BUY,
	MKT_TAKE_OIL_ORDER,
	MKT_OIL_MODE,
	MKT_SLIDER,
	MKT_OIL_PRICE,
	MKT_SELL_TO_GAME,
	MKT_OFFER_OIL,
	MKT_WANT_OIL,
	MKT_EMBARGO,
	MKT_BID,
	MKT_FILTER,
	MKT_BUY_GOODS,
	MKT_BUY_REGULATED,
	MKT_FILL_REQUEST,
	MKT_ARMS_MODE,
	MKT_PICK,
	MKT_KIND,
	MKT_ARMS_PRICE,
	MKT_PUT_UP,
	MKT_PLACE_REQUEST,
	MKT_SCROLL,		///< value: list * 2 + (0 back, 1 forward)
};

enum MarketList
{
	LIST_OFFERS,
	LIST_TRIPS,
	LIST_GOODS,
	LIST_REQUESTS,
	LIST_STOCK,

	LIST_COUNT
};

enum
{
	DESIGN_WIDTH = 1240,
	DESIGN_HEIGHT = 690,
	HEADER_HEIGHT = 78,
	COLUMN1_WIDTH = 292,
	COLUMN3_WIDTH = 348,
	HIT_MAX = 200,
	STOCK_MAX = 32,
	GOODS_KIND_ALL = REBORN_GOODS_KIND_COUNT,
	FLOW_ROWS_MAX = 9,
	OIL_PRICE_STEP = 50,	///< cents
	ARMS_PRICE_STEP = 100,
	STRIP_HEIGHT = 36,
	TEXT_CACHE_MAX = 300,
};

struct Canvas
{
	Int left, top;		///< screen pixels of the design point 0,0
	Real scale;
	Real width;				///< in design pixels, for the mirror
	Bool mirror;
};

struct Hit
{
	IRegion2D area;
	Int action;
	Int value;
};

struct ListState
{
	Int first;
	Int count;
	Int visible;
	IRegion2D area;
};

static Canvas s_canvas;
static Hit s_hits[HIT_MAX];
static Int s_hitCount = 0;
static Hit s_stripHits[8];
static Int s_stripHitCount = 0;
static ListState s_lists[LIST_COUNT];

static Bool s_isOpen = FALSE;
static MarketTab s_tab = TAB_OIL;
static Bool s_settingsRead = FALSE;
static Bool s_persian = TRUE;
static Int s_moveX = 0;					///< pixels the player has moved the window away from its place
static Int s_moveY = 0;
static Bool s_isMoving = FALSE;
static ICoord2D s_moveStart;
static Int s_pressAction = MKT_NONE;
static Int s_pressValue = 0;
static Bool s_pressInStrip = FALSE;
static IRegion2D s_sliderArea;
static Int s_sliderMax = 0;

// the forms
static Bool s_oilSelling = TRUE;
static Int s_oilAmount = 400;
static Int s_oilCents = 0;						///< 0 until the player sets it
static Int s_hoverLot = 0;
static Int s_noteBarrels = 0;
static UnsignedInt s_noteUntil = 0;
static Int s_lastQuota = -1;
static Int s_lastQuotaDay = -1;
static Int s_filter = GOODS_KIND_ALL;
static Bool s_armsSelling = TRUE;
static const ThingTemplate *s_pick = nullptr;
static Int s_armsPrice = 0;
static Int s_requestKind = REBORN_GOODS_AIRCRAFT;
static Int s_requestPrice = 3000;
static UnsignedInt s_lastFrame = 0;


// data of the frame
static Player *s_player = nullptr;
static RebornPlayerView s_view;
static Bool s_hasView = FALSE;
static Bool s_canOrder = FALSE;
static Int s_cash = 0;
static Color s_accent = 0;
static RebornStockItem s_stock[STOCK_MAX];
static Int s_stockCount = 0;

typedef std::map<UnicodeString, std::vector<UnicodeString> > WrapMap;
static WrapMap s_wraps;

//-------------------------------------------------------------------------------------------------
// COLORS
//-------------------------------------------------------------------------------------------------

static Color fade( Color color, Real factor )
{
	const UnsignedInt bits = (UnsignedInt)color;
	const UnsignedInt alpha = (UnsignedInt)((bits >> 24) * factor + 0.5f);
	return (Color)((bits & 0x00FFFFFF) | (std::min( alpha, (UnsignedInt)255 ) << 24));
}

static Color mix( Color a, Color b, Real part )
{
	UnsignedByte ar, ag, ab, aa, br, bg, bb, ba;
	GameGetColorComponents( a, &ar, &ag, &ab, &aa );
	GameGetColorComponents( b, &br, &bg, &bb, &ba );
	return GameMakeColor( (UnsignedByte)(ar + (br - ar) * part), (UnsignedByte)(ag + (bg - ag) * part),
		(UnsignedByte)(ab + (bb - ab) * part), (UnsignedByte)(aa + (ba - aa) * part) );
}

static const Color INK = (Color)0xFF0A0D12;
static const Color BRIGHT = (Color)0xFFE9EDF2;
static const Color DIM = (Color)0xFF95A1AE;
static const Color LINE = (Color)0x26BCCCDC;
static const Color LINE2 = (Color)0x4DBCCCDC;
static const Color OIL = (Color)0xFFE8A33D;
static const Color BAD = (Color)0xFFEA6A55;
static const Color GOOD = (Color)0xFF8FC98C;
static const Color URANIUM = (Color)0xFFCFE04A;
static const Color PANEL = (Color)0xA80A0E13;		///< rgba(10,14,19,.66)
static const Color SIDE = (Color)0x8C080B10;		///< rgba(8,11,16,.55)
static const Color DARK_TEXT = (Color)0xFF071014;

static Color getAccent( RebornRole role )
{
	if( role == REBORN_ROLE_PRODUCER )
		return (Color)0xFF6FB2EE;
	if( role == REBORN_ROLE_IMPORTER )
		return (Color)0xFF5BB5A8;	// muted turquoise
	return (Color)0xFF8FB0C4;
}

//-------------------------------------------------------------------------------------------------
// TEXTS AND NUMBERS
//-------------------------------------------------------------------------------------------------

static void readSettings()
{
	if( s_settingsRead )
		return;
	s_settingsRead = TRUE;
	OptionPreferences preferences;
	s_persian = preferences.getAsciiString( "MarketLanguage", "fa" ).compareNoCase( "en" ) != 0;
}

static void setPersian( Bool persian )
{
	s_persian = persian;
	s_wraps.clear();
	OptionPreferences preferences;
	preferences.setAsciiString( "MarketLanguage", persian ? "fa" : "en" );
	preferences.write();
}

static UnicodeString getText( MarketText id )
{
	return UnicodeString( s_marketTexts[id][s_persian ? 0 : 1] );
}

static UnicodeString fillText( MarketText id, const UnicodeString &first, const UnicodeString &second = UnicodeString::TheEmptyString )
{
	const WideChar *from = s_marketTexts[id][s_persian ? 0 : 1];
	UnicodeString text;
	while( *from != 0 )
	{
		if( from[0] == L'{' && (from[1] == L'0' || from[1] == L'1') && from[2] == L'}' )
		{
			text.concat( from[1] == L'0' ? first : second );
			from += 3;
		}
		else
		{
			text.concat( *from++ );
		}
	}
	return text;
}

/** Persian digits in Persian */
static UnicodeString localDigits( const UnicodeString &text )
{
	if( !s_persian )
		return text;

	UnicodeString result;
	for( const WideChar *c = text.str(); *c != 0; ++c )
	{
		if( *c >= L'0' && *c <= L'9' )
			result.concat( (WideChar)(0x06F0 + (*c - L'0')) );
		else if( *c == L',' )
			result.concat( (WideChar)0x066C );
		else if( *c == L'.' )
			result.concat( (WideChar)0x066B );
		else
			result.concat( *c );
	}
	return result;
}

static UnicodeString formatNumber( Int value )
{
	UnicodeString text;
	const Int sign = value < 0 ? -1 : 1;
	const Int size = value * sign;
	if( size >= 1000000 )
		text.format( L"%d,%03d,%03d", size / 1000000, (size / 1000) % 1000, size % 1000 );
	else if( size >= 1000 )
		text.format( L"%d,%03d", size / 1000, size % 1000 );
	else
		text.format( L"%d", size );

	if( sign < 0 )
	{
		UnicodeString minus( L"-" );
		minus.concat( text );
		text = minus;
	}
	return localDigits( text );
}

/** a value in hundredths with two places after the point */
static UnicodeString formatCents( Int cents )
{
	UnicodeString text;
	text.format( L"%d.%02d", cents / 100, cents % 100 );
	return localDigits( text );
}

/** a value in tenths with one place after the point */
static UnicodeString formatTenths( Int tenths )
{
	UnicodeString text;
	text.format( L"%d.%d", tenths / 10, tenths % 10 );
	return localDigits( text );
}

static UnicodeString formatMoney( Int dollars )
{
	return fillText( TEXT_DOLLARS, formatNumber( dollars ) );
}

static UnicodeString formatMoneyCents( Int cents )
{
	return fillText( TEXT_DOLLARS, formatCents( cents ) );
}

static UnicodeString formatSigned( Int value )
{
	if( value == 0 )
		return formatNumber( 0 );
	UnicodeString text( value > 0 ? L"+" : (s_persian ? L"\x2212" : L"\x2013") );
	text.concat( formatNumber( value > 0 ? value : -value ) );
	return text;
}

static UnicodeString formatClock( Int seconds )
{
	UnicodeString text;
	text.format( L"%d:%02d", seconds / 60, seconds % 60 );
	return localDigits( text );
}

/** A text of the mod. A .str file holds 8 bit letters, so Persian comes as the bytes of UTF-8. */
static Bool fetchModText( const AsciiString &label, UnicodeString *text )
{
	Bool exists = FALSE;
	const UnicodeString raw = TheGameText->fetch( label, &exists );
	if( !exists || raw.isEmpty() )
		return FALSE;

	UnicodeString decoded;
	const WideChar *c = raw.str();
	while( *c != 0 )
	{
		UnsignedInt first = (UnsignedInt)*c & 0xFFFF;
		if( first >= 0xFF00 )
			first &= 0xFF;		// signed bytes
		if( first >= 0xC0 && first < 0xF0 && c[1] != 0 )
		{
			const Bool three = first >= 0xE0;
			const UnsignedInt second = (UnsignedInt)c[1] & 0x3F;
			if( three && c[2] != 0 )
			{
				decoded.concat( (WideChar)(((first & 0x0F) << 12) | (second << 6) | ((UnsignedInt)c[2] & 0x3F)) );
				c += 3;
				continue;
			}
			if( !three )
			{
				decoded.concat( (WideChar)(((first & 0x1F) << 6) | second) );
				c += 2;
				continue;
			}
		}
		decoded.concat( (WideChar)first );
		++c;
	}
	*text = decoded;
	return TRUE;
}

static UnicodeString getThingName( const ThingTemplate *thing )
{
	if( thing == nullptr )
		return UnicodeString( L"?" );

	UnicodeString text;
	if( s_persian )
	{
		AsciiString label( "REBORNFA:" );
		label.concat( thing->getName() );
		if( fetchModText( label, &text ) )
			return text;
	}
	text = thing->getDisplayName();
	if( text.isEmpty() )
		text.translate( thing->getName() );
	return text;
}

static Player *getPlayer( Int index )
{
	return (index >= 0 && ThePlayerList) ? ThePlayerList->getNthPlayer( index ) : nullptr;
}

/** The army for computer players and the two special armies, the name for other people */
static UnicodeString getPlayerName( Int index )
{
	Player *player = getPlayer( index );
	if( player == nullptr )
		return getText( TEXT_NOBODYS );
	if( player == s_player )
		return getText( TEXT_YOU );

	RebornPlayerView view;
	const Bool special = RebornGetPlayer( index, &view ) && view.role != REBORN_ROLE_NONE;
	if( (special || player->getPlayerType() == PLAYER_COMPUTER) && player->getPlayerTemplate() )
	{
		UnicodeString text;
		if( s_persian )
		{
			AsciiString label( "REBORNFA:Side" );
			label.concat( player->getSide() );
			if( fetchModText( label, &text ) )
				return text;
		}
		text = player->getPlayerTemplate()->getDisplayName();
		if( !text.isEmpty() )
			return text;
	}
	return player->getPlayerDisplayName();
}

/** The color of the player, lighter when it is too dark on the window */
static Color getPlayerColor( Int index )
{
	Player *player = getPlayer( index );
	if( player == nullptr )
		return (Color)0xFF75808C;
	if( player == s_player )
		return s_accent;

	UnsignedByte red, green, blue, alpha;
	GameGetColorComponents( player->getPlayerColor(), &red, &green, &blue, &alpha );
	const Int brightness = (red * 30 + green * 59 + blue * 11) / 100;
	if( brightness >= 140 )
		return GameMakeColor( red, green, blue, 255 );
	return mix( GameMakeColor( red, green, blue, 255 ), (Color)0xFFFFFFFF, (140.0f - brightness) / (255.0f - brightness) );
}

/** the first player of a role, -1 if nobody plays it */
static Int findRole( RebornRole role )
{
	for( Int i = 0; i < ThePlayerList->getPlayerCount(); ++i )
	{
		RebornPlayerView view;
		Player *player = ThePlayerList->getNthPlayer( i );
		if( player && RebornGetPlayer( i, &view ) && view.role == role && !TheVictoryConditions->hasSinglePlayerBeenDefeated( player ) )
			return i;
	}
	return -1;
}

static MarketText getKindText( Int kind )
{
	switch( kind )
	{
		case REBORN_GOODS_AIRCRAFT: return TEXT_AIRCRAFT;
		case REBORN_GOODS_HELICOPTER: return TEXT_HELICOPTER;
		case REBORN_GOODS_TANK: return TEXT_TANK;
		case REBORN_GOODS_DEFENSE: return TEXT_DEFENSE;
		case REBORN_GOODS_DRONE: return TEXT_DRONE;
		default: return TEXT_ALL;
	}
}

//-------------------------------------------------------------------------------------------------
// DRAWING
//-------------------------------------------------------------------------------------------------

static Int toPixels( Real value )
{
	return (Int)floor( value * s_canvas.scale + 0.5f );
}

/** Design box to screen pixels; x counts from the side where reading starts */
static IRegion2D toScreen( Real x, Real y, Real width, Real height )
{
	const Real left = s_canvas.mirror ? s_canvas.width - x - width : x;
	IRegion2D area;
	area.lo.x = s_canvas.left + toPixels( left );
	area.hi.x = s_canvas.left + toPixels( left + width );
	area.lo.y = s_canvas.top + toPixels( y );
	area.hi.y = s_canvas.top + toPixels( y + height );
	return area;
}

/** Design box that keeps left to right in both languages (charts) */
static Bool isMouseIn( const IRegion2D &area )
{
	const ICoord2D mouse = TheMouse->getMouseStatus()->pos;
	return mouse.x >= area.lo.x && mouse.x < area.hi.x && mouse.y >= area.lo.y && mouse.y < area.hi.y;
}

static void fillPixels( const IRegion2D &area, Color color )
{
	if( area.hi.x > area.lo.x && area.hi.y > area.lo.y )
		TheDisplay->drawFillRect( area.lo.x, area.lo.y, area.hi.x - area.lo.x, area.hi.y - area.lo.y, color );
}

static void fill( Real x, Real y, Real width, Real height, Color color )
{
	fillPixels( toScreen( x, y, width, height ), color );
}

/** a line of one pixel across */
static void lineAcross( Real x, Real y, Real width, Color color )
{
	IRegion2D area = toScreen( x, y, width, 0.0f );
	area.hi.y = area.lo.y + 1;
	fillPixels( area, color );
}

static void lineDown( Real x, Real y, Real height, Color color )
{
	IRegion2D area = toScreen( x, y, 0.0f, height );
	if( s_canvas.mirror )
		area.lo.x -= 1;
	area.hi.x = area.lo.x + 1;
	fillPixels( area, color );
}

static Int makeRoundPoints( Real left, Real top, Real right, Real bottom, Real radius, Display::SmoothPoint *points, Color color )
{
	enum { STEPS = 5 };
	radius = std::min( radius, std::min( (right - left) * 0.5f, (bottom - top) * 0.5f ) );
	const Real centers[4][2] = { { right - radius, top + radius }, { right - radius, bottom - radius }, { left + radius, bottom - radius }, { left + radius, top + radius } };
	Int count = 0;
	for( Int corner = 0; corner < 4; ++corner )
	{
		for( Int step = 0; step <= STEPS; ++step )
		{
			const Real angle = (corner - 1 + (Real)step / STEPS) * 1.5707963f;	// starts at the top of the right side
			points[count].x = centers[corner][0] + (Real)cos( angle ) * radius;
			points[count].y = centers[corner][1] + (Real)sin( angle ) * radius;
			points[count].color = color;
			++count;
		}
	}
	return count;
}

/** a panel with round corners and a line of one pixel round it */
static void roundPixels( const IRegion2D &area, Real radius, Color fillColor, Color lineColor )
{
	const Real r = radius * s_canvas.scale;
	if( r < 1.0f )
	{
		if( fillColor & 0xFF000000 )
			fillPixels( area, fillColor );
		if( lineColor & 0xFF000000 )
			TheDisplay->drawOpenRect( area.lo.x, area.lo.y, area.hi.x - area.lo.x - 1, area.hi.y - area.lo.y - 1, 1.0f, lineColor );
		return;
	}

	Display::SmoothPoint points[24];
	Int count;
	if( fillColor & 0xFF000000 )
	{
		count = makeRoundPoints( (Real)area.lo.x, (Real)area.lo.y, (Real)area.hi.x, (Real)area.hi.y, r, points, fillColor );
		TheDisplay->drawSmoothShape( points, count );
	}
	if( lineColor & 0xFF000000 )
	{
		count = makeRoundPoints( area.lo.x + 0.5f, area.lo.y + 0.5f, area.hi.x - 0.5f, area.hi.y - 0.5f, r - 0.5f, points, lineColor );
		TheDisplay->drawSmoothLine( points, count, 1.0f, TRUE );
	}
}

static void roundBox( Real x, Real y, Real width, Real height, Real radius, Color fillColor, Color lineColor )
{
	roundPixels( toScreen( x, y, width, height ), radius, fillColor, lineColor );
}

static void ellipsePixels( Real cx, Real cy, Real rx, Real ry, Color color )
{
	enum { STEPS = 28 };
	Display::SmoothPoint points[STEPS];
	for( Int i = 0; i < STEPS; ++i )
	{
		const Real angle = i * 6.2831853f / STEPS;
		points[i].x = cx + (Real)cos( angle ) * rx;
		points[i].y = cy + (Real)sin( angle ) * ry;
		points[i].color = color;
	}
	TheDisplay->drawSmoothShape( points, STEPS );
}

static void ellipseLinePixels( Real cx, Real cy, Real rx, Real ry, Color color, Real width )
{
	enum { STEPS = 36 };
	Display::SmoothPoint points[STEPS];
	for( Int i = 0; i < STEPS; ++i )
	{
		const Real angle = i * 6.2831853f / STEPS;
		points[i].x = cx + (Real)cos( angle ) * rx;
		points[i].y = cy + (Real)sin( angle ) * ry;
		points[i].color = color;
	}
	TheDisplay->drawSmoothLine( points, STEPS, width, TRUE );
}

/** part of a ring, clockwise from the top */
static void arcPixels( Real cx, Real cy, Real radius, Real part, Real width, Color color )
{
	enum { STEPS = 64 };
	if( part <= 0.0f )
		return;
	const Int count = std::max( 2, (Int)(STEPS * std::min( part, 1.0f )) + 1 );
	Display::SmoothPoint points[STEPS + 1];
	for( Int i = 0; i < count; ++i )
	{
		const Real angle = -1.5707963f + 6.2831853f * part * i / (count - 1);
		points[i].x = cx + (Real)cos( angle ) * radius;
		points[i].y = cy + (Real)sin( angle ) * radius;
		points[i].color = color;
	}
	TheDisplay->drawSmoothLine( points, count, width, part >= 1.0f );
}

//-------------------------------------------------------------------------------------------------
// BRIGHT
//-------------------------------------------------------------------------------------------------

static Bool hasPersianLetters( const UnicodeString &text )
{
	for( const WideChar *c = text.str(); *c != 0; ++c )
	{
		if( *c >= 0x0600 && *c <= 0x06FF )
			return TRUE;
	}
	return FALSE;
}

static Display::SmoothFont getFont( Real size, Bool bold, Bool rightToLeft, Bool persianLetters = FALSE )
{
	Display::SmoothFont font;
	if( s_persian || persianLetters )
		font.families = bold ? "AP Yekan bold:400|Vazirmatn:700|Segoe UI:700" : "AP Yekan:400|Vazirmatn:400|Segoe UI:400";
	else
		font.families = bold ? "Bahnschrift:700|Segoe UI:700" : "Bahnschrift:400|Segoe UI:400";
	font.height = size * s_canvas.scale;
	font.rightToLeft = rightToLeft;
	return font;
}

/** width in design pixels */
static Real textWidth( const UnicodeString &text, Real size, Bool bold )
{
	if( text.isEmpty() )
		return 0.0f;
	Int width, height;
	const Bool persianLetters = hasPersianLetters( text );
	TheDisplay->getSmoothTextSize( text, getFont( size, bold, s_persian && persianLetters, persianLetters ), &width, &height );
	return width / s_canvas.scale;
}

/** The text cut to the width, with three dots at its end */
static UnicodeString fitText( const UnicodeString &text, Real size, Bool bold, Real width )
{
	if( textWidth( text, size, bold ) <= width )
		return text;

	Int low = 0, high = text.getLength();
	UnicodeString best( L"\x2026" );
	while( low < high )
	{
		const Int middle = (low + high + 1) / 2;
		UnicodeString part;
		for( Int i = 0; i < middle; ++i )
			part.concat( text.getCharAt( i ) );
		part.trim();
		part.concat( (WideChar)0x2026 );
		if( textWidth( part, size, bold ) <= width )
		{
			low = middle;
			best = part;
		}
		else
		{
			high = middle - 1;
		}
	}
	return best;
}

/** One line in a box, centered from top to bottom. Returns the width in design pixels. */
static Real drawText( const UnicodeString &text, Real x, Real y, Real width, Real height, Real size, Bool bold,
											Color color, TextAlign align = ALIGN_START, Bool leftToRight = FALSE )
{
	if( text.isEmpty() || (color & 0xFF000000) == 0 )
		return 0.0f;

	// a name only in Latin letters reads from left to right, so that its three dots stay at its end
	const Bool persianLetters = hasPersianLetters( text );
	const Display::SmoothFont font = getFont( size, bold, s_persian && !leftToRight && persianLetters, persianLetters );
	Int textW, textH;
	TheDisplay->getSmoothTextSize( text, font, &textW, &textH );

	const IRegion2D area = toScreen( x, y, width, height );
	Int left;
	const Bool fromRight = s_canvas.mirror ? align == ALIGN_START : align == ALIGN_END;
	if( align == ALIGN_MIDDLE )
		left = (area.lo.x + area.hi.x - textW) / 2;
	else if( fromRight )
		left = area.hi.x - textW;
	else
		left = area.lo.x;

	const Int top = (area.lo.y + area.hi.y - textH) / 2;
	TheDisplay->drawSmoothText( text, font, left, top, color );
	return textW / s_canvas.scale;
}

/** Lines that fit the width, kept until the language changes */
static const std::vector<UnicodeString> &wrapText( const UnicodeString &text, Real size, Real width )
{
	UnicodeString key;
	key.format( L"%d|%d|", (Int)(size * 10), (Int)width );
	key.concat( text );

	WrapMap::iterator it = s_wraps.find( key );
	if( it != s_wraps.end() )
		return it->second;

	if( s_wraps.size() > TEXT_CACHE_MAX )
		s_wraps.clear();

	std::vector<UnicodeString> lines;
	UnicodeString line, word;
	const WideChar *c = text.str();
	for( ;; )
	{
		if( *c == L' ' || *c == 0 )
		{
			UnicodeString tried( line );
			if( !tried.isEmpty() )
				tried.concat( L' ' );
			tried.concat( word );
			if( !line.isEmpty() && textWidth( tried, size, FALSE ) > width )
			{
				lines.push_back( line );
				line = word;
			}
			else
			{
				line = tried;
			}
			word.clear();
			if( *c == 0 )
				break;
		}
		else
		{
			word.concat( *c );
		}
		++c;
	}
	if( !line.isEmpty() )
		lines.push_back( line );

	return s_wraps.insert( std::make_pair( key, lines ) ).first->second;
}

/** Returns the height used */
static Real drawParagraph( const UnicodeString &text, Real x, Real y, Real width, Real size, Color color, Real lineHeight )
{
	const std::vector<UnicodeString> &lines = wrapText( text, size, width );
	for( size_t i = 0; i < lines.size(); ++i )
		drawText( lines[i], x, y + lineHeight * i, width, lineHeight, size, FALSE, color );
	return lineHeight * lines.size();
}

//-------------------------------------------------------------------------------------------------
// PICTURES
//-------------------------------------------------------------------------------------------------

static const Image *findImage( const char *name )
{
	return TheMappedImageCollection ? TheMappedImageCollection->findImageByName( name ) : nullptr;
}

/** The picture fills the box and is cut where it is too large (like object-fit: cover) */
static void drawPicturePixels( const Image *image, const IRegion2D &area, Color color )
{
	const Int boxW = area.hi.x - area.lo.x;
	const Int boxH = area.hi.y - area.lo.y;
	if( image == nullptr || boxW <= 0 || boxH <= 0 || image->getImageWidth() <= 0 || image->getImageHeight() <= 0 )
		return;

	const Real imageAspect = (Real)image->getImageWidth() / image->getImageHeight();
	const Real boxAspect = (Real)boxW / boxH;
	IRegion2D place = area;
	if( imageAspect > boxAspect )
	{
		const Int width = (Int)(boxH * imageAspect + 0.5f);
		place.lo.x = area.lo.x - (width - boxW) / 2;
		place.hi.x = place.lo.x + width;
	}
	else
	{
		const Int height = (Int)(boxW / imageAspect + 0.5f);
		place.lo.y = area.lo.y - (height - boxH) / 2;
		place.hi.y = place.lo.y + height;
	}

	const Bool cut = place.lo.x != area.lo.x || place.lo.y != area.lo.y || place.hi.x != area.hi.x || place.hi.y != area.hi.y;
	if( cut )
	{
		IRegion2D clip = area;
		TheDisplay->setClipRegion( &clip );
	}
	TheDisplay->drawImage( image, place.lo.x, place.lo.y, place.hi.x, place.hi.y, color );
	if( cut )
		TheDisplay->enableClipping( FALSE );
}

/** the picture of something that can be bought, or a plate with its first letter */
static const Image *getGoodsImage( const ThingTemplate *thing, Int kind )
{
	if( thing )
	{
		AsciiString name( "Market_" );
		name.concat( thing->getName() );
		const Image *image = findImage( name.str() );
		if( image )
			return image;
	}

	const char *byKind = nullptr;
	switch( kind )
	{
		case REBORN_GOODS_AIRCRAFT: byKind = "MarketF18"; break;
		case REBORN_GOODS_HELICOPTER: byKind = "MarketHeli"; break;
		case REBORN_GOODS_TANK: byKind = "MarketTank"; break;
		case REBORN_GOODS_DEFENSE: byKind = "MarketDefense"; break;
		case REBORN_GOODS_DRONE: byKind = "MarketDrone"; break;
	}
	if( thing && thing->getButtonImage() )
		return thing->getButtonImage();
	return byKind ? findImage( byKind ) : nullptr;
}

static void drawPicture( const Image *image, Real x, Real y, Real width, Real height, Real radius = 4.0f )
{
	const IRegion2D area = toScreen( x, y, width, height );
	roundPixels( area, radius, (Color)0xFF15191E, 0 );
	drawPicturePixels( image, area, (Color)0xFFFFFFFF );
	roundPixels( area, radius, 0, (Color)0x1FBCCCDC );
}

//-------------------------------------------------------------------------------------------------
// HITS
//-------------------------------------------------------------------------------------------------

/** Returns TRUE when the mouse is over it */
static Bool addHit( const IRegion2D &area, Int action, Int value, Bool enabled )
{
	const Bool over = isMouseIn( area );
	if( !enabled )
		return FALSE;
	if( s_hitCount < HIT_MAX )
	{
		s_hits[s_hitCount].area = area;
		s_hits[s_hitCount].action = action;
		s_hits[s_hitCount].value = value;
		++s_hitCount;
	}
	return over && (s_pressAction == MKT_NONE || (s_pressAction == action && s_pressValue == value));
}

static const Hit *findHit( const Hit *hits, Int count, Int x, Int y )
{
	for( Int i = count - 1; i >= 0; --i )
	{
		const IRegion2D &area = hits[i].area;
		if( x >= area.lo.x && x < area.hi.x && y >= area.lo.y && y < area.hi.y )
			return &hits[i];
	}
	return nullptr;
}

/** a button with one or two lines */
static void drawButton( Real x, Real y, Real width, Real height, const UnicodeString &label, const UnicodeString &second,
												ButtonLook look, Bool enabled, Int action, Int value, Real size = 15.0f,
												const UnicodeString &smallText = UnicodeString::TheEmptyString )
{
	const IRegion2D area = toScreen( x, y, width, height );
	const Bool hot = addHit( area, action, value, enabled );
	const Bool pressed = hot && s_pressAction == action && s_pressValue == value;

	Color back = PANEL, edge = LINE2, color = BRIGHT;
	Bool bold = FALSE;
	switch( look )
	{
		case LOOK_GO:
			back = hot ? mix( s_accent, (Color)0xFFFFFFFF, 0.12f ) : s_accent;
			edge = back;
			color = DARK_TEXT;
			bold = TRUE;
			break;
		case LOOK_EMBARGO:
			back = hot ? fade( BAD, 0.22f ) : fade( BAD, 0.08f );
			edge = BAD;
			bold = TRUE;
			break;
		case LOOK_EMBARGO_ON:
			back = hot ? mix( BAD, (Color)0xFFFFFFFF, 0.12f ) : BAD;
			edge = back;
			color = DARK_TEXT;
			bold = TRUE;
			break;
		default:
			if( hot )
			{
				back = fade( s_accent, 0.17f );
				edge = s_accent;
			}
			break;
	}
	if( pressed )
		back = mix( back, (Color)0xFF000000, 0.25f );
	if( !enabled )
	{
		back = fade( back, 0.42f );
		edge = fade( edge, 0.42f );
		color = fade( color, 0.42f );
	}

	roundPixels( area, 5.0f, back, edge );
	if( !smallText.isEmpty() )
	{
		const Real line = size * 1.3f;
		const Real smallLine = 12.5f * 1.3f;
		const std::vector<UnicodeString> &smallLines = wrapText( smallText, 12.5f, width - 14 );
		const Real total = 2 * line + smallLine * smallLines.size();
		Real top = y + (height - total) * 0.5f;
		drawText( fitText( label, size, bold, width - 12 ), x, top, width, line, size, bold, color, ALIGN_MIDDLE );
		drawText( fitText( second, size, TRUE, width - 12 ), x, top + line, width, line, size, TRUE, color, ALIGN_MIDDLE );
		top += 2 * line;
		for( size_t i = 0; i < smallLines.size(); ++i )
			drawText( smallLines[i], x, top + smallLine * i, width, smallLine, 12.5f, FALSE, enabled ? DIM : fade( DIM, 0.42f ), ALIGN_MIDDLE );
	}
	else if( second.isEmpty() )
	{
		drawText( fitText( label, size, bold, width - 12 ), x, y, width, height, size, bold, color, ALIGN_MIDDLE );
	}
	else
	{
		const Real line = size * 1.35f;
		const Real top = y + (height - 2 * line) * 0.5f;
		drawText( fitText( label, size, bold, width - 12 ), x, top, width, line, size, bold, color, ALIGN_MIDDLE );
		drawText( fitText( second, size, TRUE, width - 12 ), x, top + line, width, line, size, TRUE, color, ALIGN_MIDDLE );
	}
}

static Real buttonWidth( const UnicodeString &label, Real size, Bool bold, Real minimum )
{
	return std::max( minimum, textWidth( label, size, bold ) + 28.0f );
}

/** two or more buttons side by side, one of them chosen */
static void drawChoice( Real x, Real y, Real width, Real height, const MarketText *labels, Int count, Int chosen, Int action )
{
	roundBox( x, y, width, height, 5.0f, PANEL, LINE2 );
	const Real part = width / count;
	for( Int i = 0; i < count; ++i )
	{
		const IRegion2D area = toScreen( x + part * i, y, part, height );
		const Bool hot = addHit( area, action, i, TRUE );
		if( i == chosen )
		{
			IRegion2D inner = area;
			inner.lo.x += 1; inner.hi.x -= 1; inner.lo.y += 1; inner.hi.y -= 1;
			fillPixels( inner, fade( s_accent, 0.17f ) );
			inner.lo.y = inner.hi.y - std::max( 2, toPixels( 2.0f ) );
			fillPixels( inner, s_accent );
		}
		else if( hot )
		{
			IRegion2D inner = area;
			inner.lo.x += 1; inner.hi.x -= 1; inner.lo.y += 1; inner.hi.y -= 1;
			fillPixels( inner, fade( s_accent, 0.08f ) );
		}
		drawText( getText( labels[i] ), x + part * i, y, part, height, 15.0f, i == chosen, BRIGHT, ALIGN_MIDDLE );
	}
}

//-------------------------------------------------------------------------------------------------
// SMALL DRAWINGS
//-------------------------------------------------------------------------------------------------

/** a drum of oil, for a missing picture */
static void drawBarrelPixels( Real left, Real top, Real width, Real height, Real alpha )
{
	enum { COLUMNS = 14 };
	const Real rx = width * 0.5f, ry = width * 0.11f;
	const Real cx = left + rx;
	Display::SmoothPoint upper[COLUMNS], lower[COLUMNS];
	for( Int i = 0; i < COLUMNS; ++i )
	{
		const Real u = -1.0f + 2.0f * i / (COLUMNS - 1);
		const Real bulge = (Real)sqrt( std::max( 0.0f, 1.0f - u * u ) ) * ry;
		upper[i].x = lower[i].x = cx + u * rx;
		upper[i].y = top + ry + bulge;
		lower[i].y = top + height - ry + bulge;
		const Real light = 1.0f - (Real)fabs( u + 0.35f ) * 0.6f;
		upper[i].color = lower[i].color = fade( mix( (Color)0xFF1C1F24, (Color)0xFF4A515B, light ), alpha );
	}
	TheDisplay->drawSmoothBand( upper, lower, COLUMNS );

	// the band of color round the middle
	for( Int j = 0; j < COLUMNS; ++j )
	{
		const Real u = -1.0f + 2.0f * j / (COLUMNS - 1);
		const Real bulge = (Real)sqrt( std::max( 0.0f, 1.0f - u * u ) ) * ry;
		upper[j].y = top + height * 0.47f + bulge;
		lower[j].y = top + height * 0.57f + bulge;
		upper[j].color = lower[j].color = fade( mix( (Color)0xFF6D4710, OIL, 1.0f - (Real)fabs( u + 0.3f ) * 0.5f ), alpha );
	}
	TheDisplay->drawSmoothBand( upper, lower, COLUMNS );

	ellipsePixels( cx, top + ry, rx, ry, fade( (Color)0xFF3C424B, alpha ) );
	ellipsePixels( cx, top + ry, rx * 0.7f, ry * 0.6f, fade( (Color)0xFF14171B, alpha ) );
}

/** the sign for radioactive matter */
static void drawTrefoilPixels( Real cx, Real cy, Real radius, Color color )
{
	enum { STEPS = 8 };
	for( Int blade = 0; blade < 3; ++blade )
	{
		Display::SmoothPoint points[2 * (STEPS + 1)];
		const Real middle = -1.5707963f + blade * 2.0943951f;
		for( Int i = 0; i <= STEPS; ++i )
		{
			const Real angle = middle - 0.5235988f + 1.0471976f * i / STEPS;
			points[i].x = cx + (Real)cos( angle ) * radius;
			points[i].y = cy + (Real)sin( angle ) * radius;
			points[2 * STEPS + 1 - i].x = cx + (Real)cos( angle ) * radius * 0.42f;
			points[2 * STEPS + 1 - i].y = cy + (Real)sin( angle ) * radius * 0.42f;
			points[i].color = points[2 * STEPS + 1 - i].color = color;
		}
		TheDisplay->drawSmoothShape( points, 2 * (STEPS + 1) );
	}
	ellipsePixels( cx, cy, radius * 0.23f, radius * 0.23f, color );
}

/** a drop of oil */
static void drawDropPixels( Real cx, Real cy, Real size, Color color )
{
	enum { STEPS = 14 };
	Display::SmoothPoint points[STEPS + 1];
	const Real r = size * 0.36f;
	const Real bottom = cy + size * 0.5f - r;
	points[0].x = cx;
	points[0].y = cy - size * 0.5f;
	points[0].color = color;
	for( Int i = 0; i < STEPS; ++i )
	{
		const Real angle = -0.35f + (3.1415927f + 0.7f) * i / (STEPS - 1);
		points[i + 1].x = cx + (Real)cos( angle ) * r;
		points[i + 1].y = bottom + (Real)sin( angle ) * r;
		points[i + 1].color = color;
	}
	TheDisplay->drawSmoothShape( points, STEPS + 1 );
}

static void drawSquareDot( Real x, Real y, Real size, Color color )
{
	roundBox( x, y, size, size, 2.0f, color, 0 );
}

/** a tank of the oil store, fill from 0 to 1 */
static void drawOilTank( const IRegion2D &area, Real fill )
{
	enum { COLUMNS = 22 };
	const Real width = (Real)(area.hi.x - area.lo.x);
	const Real rx = width * 0.5f, ry = width * 0.075f;
	const Real cx = area.lo.x + rx;
	const Real top = area.lo.y + ry;
	const Real bottom = area.hi.y - ry;
	const Real level = bottom - (bottom - top) * std::max( 0.0f, std::min( fill, 1.0f ) );

	Display::SmoothPoint upper[COLUMNS], lower[COLUMNS];
	Int i;

	// the body
	for( i = 0; i < COLUMNS; ++i )
	{
		const Real u = -1.0f + 2.0f * i / (COLUMNS - 1);
		upper[i].x = lower[i].x = cx + u * rx;
		upper[i].y = top;
		lower[i].y = bottom + (Real)sqrt( std::max( 0.0f, 1.0f - u * u ) ) * ry;
		upper[i].color = lower[i].color = (Color)0xFF10141A;
	}
	TheDisplay->drawSmoothBand( upper, lower, COLUMNS );

	// the oil, lit from the left
	if( fill > 0.005f )
	{
		static const Color shades[4] = { (Color)0xFF7D5214, (Color)0xFFF0B152, (Color)0xFFB87A22, (Color)0xFF4F320A };
		static const Real stops[4] = { 0.0f, 0.3f, 0.62f, 1.0f };
		for( i = 0; i < COLUMNS; ++i )
		{
			const Real part = (Real)i / (COLUMNS - 1);
			Int stop = 1;
			while( stop < 3 && stops[stop] < part )
				++stop;
			const Color color = mix( shades[stop - 1], shades[stop], (part - stops[stop - 1]) / (stops[stop] - stops[stop - 1]) );
			upper[i].y = level;
			upper[i].color = lower[i].color = color;
		}
		TheDisplay->drawSmoothBand( upper, lower, COLUMNS );
		ellipsePixels( cx, level, rx - 0.5f, ry, (Color)0xFFF6C878 );
	}

	// glass and the line round it
	for( i = 0; i < COLUMNS; ++i )
	{
		const Real part = (Real)i / (COLUMNS - 1);
		upper[i].y = top;
		upper[i].color = lower[i].color = part > 0.2f && part < 0.36f ? (Color)0x1E8B96A3 : (Color)0x00000000;
	}
	TheDisplay->drawSmoothBand( upper, lower, COLUMNS );

	Display::SmoothPoint outline[COLUMNS + 2];
	outline[0].x = cx - rx + 0.5f; outline[0].y = top;
	for( i = 0; i < COLUMNS; ++i )
	{
		const Real u = 1.0f - 2.0f * i / (COLUMNS - 1);
		outline[i + 1].x = cx - u * (rx - 0.5f);
		outline[i + 1].y = bottom + (Real)sqrt( std::max( 0.0f, 1.0f - u * u ) ) * (ry - 0.5f);
	}
	outline[COLUMNS + 1].x = cx + rx - 0.5f; outline[COLUMNS + 1].y = top;
	for( i = 0; i < COLUMNS + 2; ++i )
		outline[i].color = (Color)0x59BCCCDC;
	outline[1].y = bottom; outline[COLUMNS].y = bottom;
	TheDisplay->drawSmoothLine( outline, COLUMNS + 2, 1.0f, FALSE );

	// marks of the quarters
	for( i = 0; i <= 4; ++i )
	{
		const Real y = (Real)floor( bottom - (bottom - top) * i / 4.0f ) + 0.5f;
		Display::SmoothPoint mark[2];
		mark[0].x = cx + rx * 0.76f; mark[1].x = cx + rx - 1.0f;
		mark[0].y = mark[1].y = y;
		mark[0].color = mark[1].color = (Color)0x57E9EDF2;
		TheDisplay->drawSmoothLine( mark, 2, 1.0f );
	}

	ellipsePixels( cx, top, rx, ry * 1.1f, (Color)0xFF262C34 );
	ellipseLinePixels( cx, top, rx - 0.5f, ry * 1.1f - 0.5f, (Color)0x73BCCCDC, 1.0f );
	ellipsePixels( cx, top - 0.5f, rx * 0.21f, ry * 0.32f, (Color)0xFF12161B );
}

/** a can of uranium, fill from 0 to 1 */
static void drawCan( const IRegion2D &area, Real fill )
{
	const Real width = (Real)(area.hi.x - area.lo.x);
	const Real height = (Real)(area.hi.y - area.lo.y);
	const Real s = width / 56.0f;
	const Real left = (Real)area.lo.x, top = (Real)area.lo.y;
	IRegion2D body;
	body.lo.x = (Int)(left + 7 * s); body.hi.x = (Int)(left + 49 * s);
	body.lo.y = (Int)(top + 10 * s); body.hi.y = (Int)(top + height - 10 * s);
	roundPixels( body, 4.0f, (Color)0xFF12171C, (Color)0x4DBCCCDC );

	const Real innerTop = top + 18 * s, innerBottom = top + height - 18 * s;
	const Real level = innerBottom - (innerBottom - innerTop) * std::max( 0.0f, std::min( fill, 1.0f ) );
	if( fill > 0.005f )
	{
		Display::SmoothPoint upper[3], lower[3];
		const Color shades[3] = { (Color)0xFF7D8A1D, (Color)0xFFE6F26D, (Color)0xFF6B7716 };
		const Real xs[3] = { left + 13 * s, left + 23.5f * s, left + 43 * s };
		for( Int i = 0; i < 3; ++i )
		{
			upper[i].x = lower[i].x = xs[i];
			upper[i].y = level;
			lower[i].y = innerBottom;
			upper[i].color = lower[i].color = shades[i];
		}
		TheDisplay->drawSmoothBand( upper, lower, 3 );
		if( level < (innerTop + innerBottom) * 0.5f )
		{
			IRegion2D cut;
			cut.lo.x = (Int)(left + 13 * s); cut.hi.x = (Int)(left + 43 * s);
			cut.lo.y = (Int)((innerTop + innerBottom) * 0.5f); cut.hi.y = cut.lo.y + std::max( 1, (Int)(1.5f * s) );
			fillPixels( cut, (Color)0xFF12171C );
		}
	}

	IRegion2D cap;
	cap.lo.x = (Int)(left + 3 * s); cap.hi.x = (Int)(left + 53 * s);
	cap.lo.y = (Int)(top + 3 * s); cap.hi.y = (Int)(top + 14 * s);
	roundPixels( cap, 3.0f, (Color)0xFF4A535E, 0 );
	cap.lo.y = (Int)(top + height - 14 * s); cap.hi.y = (Int)(top + height - 3 * s);
	roundPixels( cap, 3.0f, (Color)0xFF4A535E, 0 );
	IRegion2D rail;
	rail.lo.y = (Int)(top + 14 * s); rail.hi.y = (Int)(top + height - 14 * s);
	rail.lo.x = (Int)(left + 8 * s); rail.hi.x = rail.lo.x + std::max( 2, (Int)(3 * s) );
	fillPixels( rail, (Color)0xFF39424C );
	rail.hi.x = (Int)(left + 48 * s); rail.lo.x = rail.hi.x - std::max( 2, (Int)(3 * s) );
	fillPixels( rail, (Color)0xFF39424C );
}

/** a sun that goes round once a day */
static void drawDayRing( Real cx, Real cy, Real radius, Real part, Color color )
{
	ellipseLinePixels( cx, cy, radius, radius, (Color)0x40BCCCDC, 2.5f * radius / 9.0f );
	arcPixels( cx, cy, radius, part, 2.5f * radius / 9.0f, color );
	ellipsePixels( cx, cy, radius * 0.38f, radius * 0.38f, color );
}

/** the way of a load: a dashed line, the part that is done and the truck */
static void drawWay( Real x, Real y, Real width, Real part )
{
	const IRegion2D area = toScreen( x, y, width, 2.0f );
	const Int lineHeight = std::max( 2, toPixels( 2.0f ) );
	const Int length = area.hi.x - area.lo.x;
	const Int done = (Int)(length * std::max( 0.0f, std::min( part, 1.0f ) ));
	const Int dash = std::max( 3, toPixels( 3.0f ) ), gap = std::max( 3, toPixels( 4.0f ) );

	for( Int at = 0; at < length; at += dash + gap )
	{
		IRegion2D piece;
		piece.lo.y = area.lo.y;
		piece.hi.y = area.lo.y + lineHeight;
		const Int start = at, end = std::min( at + dash, length );
		piece.lo.x = s_canvas.mirror ? area.hi.x - end : area.lo.x + start;
		piece.hi.x = s_canvas.mirror ? area.hi.x - start : area.lo.x + end;
		fillPixels( piece, LINE2 );
	}

	IRegion2D solid;
	solid.lo.y = area.lo.y;
	solid.hi.y = area.lo.y + lineHeight;
	solid.lo.x = s_canvas.mirror ? area.hi.x - done : area.lo.x;
	solid.hi.x = s_canvas.mirror ? area.hi.x : area.lo.x + done;
	fillPixels( solid, OIL );

	const Int truckW = toPixels( 18.0f ), truckH = toPixels( 10.0f );
	IRegion2D truck;
	const Int middle = s_canvas.mirror ? area.hi.x - done : area.lo.x + done;
	truck.lo.x = middle - truckW / 2;
	truck.hi.x = truck.lo.x + truckW;
	truck.lo.y = area.lo.y + lineHeight / 2 - truckH / 2;
	truck.hi.y = truck.lo.y + truckH;
	IRegion2D shadow = truck;
	shadow.lo.x -= toPixels( 3.0f ); shadow.hi.x += toPixels( 3.0f ); shadow.lo.y -= toPixels( 3.0f ); shadow.hi.y += toPixels( 3.0f );
	roundPixels( shadow, 4.0f, (Color)0xE60A0D12, 0 );
	roundPixels( truck, 2.0f, OIL, 0 );
}

/** a slider for an amount */
static void drawSlider( Real x, Real y, Real width, Int value, Int maximum )
{
	const Real part = maximum > 0 ? (Real)value / maximum : 0.0f;
	const IRegion2D area = toScreen( x, y, width, 22.0f );
	const Real track = 6.0f * s_canvas.scale;
	const Real middle = (area.lo.y + area.hi.y) * 0.5f;
	const Real knob = 8.0f * s_canvas.scale;
	const Real left = area.lo.x + knob, right = area.hi.x - knob;
	const Real at = s_canvas.mirror ? right - (right - left) * part : left + (right - left) * part;

	IRegion2D rail;
	rail.lo.x = area.lo.x; rail.hi.x = area.hi.x;
	rail.lo.y = (Int)(middle - track * 0.5f); rail.hi.y = (Int)(middle + track * 0.5f);
	roundPixels( rail, 3.0f, (Color)0xFF20262E, LINE2 );
	IRegion2D done = rail;
	if( s_canvas.mirror )
		done.lo.x = (Int)at;
	else
		done.hi.x = (Int)at;
	roundPixels( done, 3.0f, OIL, 0 );
	ellipsePixels( at, middle, knob, knob, OIL );
	ellipseLinePixels( at, middle, knob - 0.5f, knob - 0.5f, (Color)0x66000000, 1.0f );

	s_sliderArea = area;
	s_sliderMax = maximum;
	addHit( area, MKT_SLIDER, 0, s_canOrder && maximum > 0 );
}

/** the - number + control, always left to right */
static void drawStepper( Real x, Real y, Real width, const UnicodeString &value, Int action )
{
	const Real height = 34.0f;
	roundBox( x, y, width, height, 5.0f, PANEL, LINE2 );
	const Bool fromRight = s_canvas.mirror;
	const Real first = fromRight ? x + width - 32.0f : x;
	const Real last = fromRight ? x : x + width - 32.0f;
	IRegion2D minus = toScreen( first, y, 32.0f, height );
	IRegion2D plus = toScreen( last, y, 32.0f, height );
	if( addHit( minus, action, -1, s_canOrder ) )
		fillPixels( minus, fade( s_accent, 0.17f ) );
	if( addHit( plus, action, 1, s_canOrder ) )
		fillPixels( plus, fade( s_accent, 0.17f ) );
	drawText( UnicodeString( s_persian ? L"\x2212" : L"\x2013" ), first, y, 32.0f, height, 17.0f, FALSE, BRIGHT, ALIGN_MIDDLE );
	drawText( UnicodeString( L"+" ), last, y, 32.0f, height, 17.0f, FALSE, BRIGHT, ALIGN_MIDDLE );
	drawText( value, x + 32.0f, y, width - 64.0f, height, 15.0f, FALSE, BRIGHT, ALIGN_MIDDLE, TRUE );
}

/** a switch with its text */
static void drawSwitch( Real x, Real y, Real width, Bool on, const UnicodeString &label, Int action, Bool enabled )
{
	const Real height = 26.0f;
	const IRegion2D area = toScreen( x, y, width, height );
	addHit( area, action, on ? 0 : 1, enabled );

	const Real labelWidth = textWidth( label, 15.0f, FALSE );
	const Real start = x + width - labelWidth - 52.0f;
	const IRegion2D track = toScreen( start, y + 2, 42.0f, 22.0f );
	roundPixels( track, 11.0f, on ? fade( s_accent, 0.17f ) : (Color)0xCC0A0E13, on ? s_accent : LINE2 );
	const Real knob = 7.0f * s_canvas.scale;
	const Real middleY = (track.lo.y + track.hi.y) * 0.5f;
	const Bool knobRight = on != (Bool)s_canvas.mirror;
	const Real knobX = knobRight ? track.hi.x - 4.0f * s_canvas.scale - knob : track.lo.x + 4.0f * s_canvas.scale + knob;
	ellipsePixels( knobX, middleY, knob, knob, on ? s_accent : DIM );
	drawText( label, start + 52.0f, y, labelWidth + 2.0f, height, 15.0f, FALSE, enabled ? BRIGHT : DIM );
}

/** a hint of scrolling: arrows at the end of a title, when a list has more rows than it shows */
static void drawScrollArrows( Real x, Real y, Real width, Int list )
{
	const ListState &state = s_lists[list];
	if( state.count <= state.visible )
		return;

	UnicodeString range;
	range.format( L"%d-%d / %d", state.first + 1, std::min( state.first + state.visible, state.count ), state.count );
	const Real end = x + width;
	for( Int forward = 0; forward < 2; ++forward )
	{
		const Real left = forward ? end - 26.0f : end - 56.0f;
		const Bool enabled = forward ? state.first + state.visible < state.count : state.first > 0;
		drawButton( left, y, 26.0f, 22.0f, UnicodeString::TheEmptyString, UnicodeString::TheEmptyString, LOOK_PLAIN, enabled, MKT_SCROLL, list * 2 + forward, 11.0f );
		const IRegion2D area = toScreen( left, y, 26.0f, 22.0f );
		const Real cx = (area.lo.x + area.hi.x) * 0.5f, cy = (area.lo.y + area.hi.y) * 0.5f, size = 4.0f * s_canvas.scale;
		Display::SmoothPoint arrow[3];
		arrow[0].x = cx - size; arrow[1].x = cx + size; arrow[2].x = cx;
		arrow[0].y = arrow[1].y = forward ? cy - size * 0.5f : cy + size * 0.5f;
		arrow[2].y = forward ? cy + size * 0.6f : cy - size * 0.6f;
		arrow[0].color = arrow[1].color = arrow[2].color = enabled ? BRIGHT : fade( BRIGHT, 0.4f );
		TheDisplay->drawSmoothShape( arrow, 3 );
	}
	if( width >= 200.0f )
		drawText( localDigits( range ), end - 160.0f, y, 98.0f, 22.0f, 13.0f, FALSE, DIM, ALIGN_END, TRUE );
}

static void setList( Int list, Int count, Int visible, Real x, Real y, Real width, Real height )
{
	ListState &state = s_lists[list];
	state.count = count;
	state.visible = visible;
	state.first = std::max( 0, std::min( state.first, count - visible ) );
	state.area = toScreen( x, y, width, height );
}

//-------------------------------------------------------------------------------------------------
// WHAT THE WINDOW SHOWS
//-------------------------------------------------------------------------------------------------

/** a tab is there when its systems are switched on in the INI block */
static Bool isTabOn( Int tab )
{
	switch( tab )
	{
		case TAB_OIL: return s_view.role != REBORN_ROLE_NONE && (RebornIsSystemOn( REBORN_SYSTEM_OIL ) || RebornIsSystemOn( REBORN_SYSTEM_OIL_MARKET ));
		case TAB_ARMS: return RebornIsSystemOn( REBORN_SYSTEM_ARMS_MARKET );
		case TAB_URANIUM: return RebornIsSystemOn( REBORN_SYSTEM_URANIUM );
	}
	return FALSE;
}

static Bool isMarketOn()
{
	if( !RebornIsUiPartOn( REBORN_UI_MARKET_WINDOW ) )
		return FALSE;
	for( Int tab = 0; tab < TAB_COUNT; ++tab )
	{
		if( isTabOn( tab ) )
			return TRUE;
	}
	return FALSE;
}

static Bool isAvailable()
{
	if( !TheGameLogic || !TheGameLogic->isInGame() || TheGameLogic->isInShellGame() || TheGameLogic->isLoadingMap() )
		return FALSE;
	if( !ThePlayerList || !TheInGameUI || !TheVictoryConditions || !RebornEconomyIsActive() )
		return FALSE;
	return TheInGameUI->getInputEnabled() && !TheInGameUI->isQuitMenuVisible();
}

/** reads the logic for this frame */
static Bool readView()
{
	s_player = rts::getObservedOrLocalPlayer_Safe();
	s_hasView = s_player != nullptr && RebornGetPlayer( s_player->getPlayerIndex(), &s_view );
	if( !s_hasView )
		return FALSE;

	s_canOrder = s_player->isLocalPlayer() && !s_player->isPlayerObserver() && !TheGameLogic->isInReplayGame() &&
		!TheVictoryConditions->hasSinglePlayerBeenDefeated( s_player );
	s_cash = (Int)s_player->getMoney()->countMoney();
	s_accent = getAccent( s_view.role );
	s_stockCount = RebornGetStock( s_player->getPlayerIndex(), s_stock, STOCK_MAX );

	if( !isTabOn( s_tab ) )	// GeneralsReborn @feature hajiabbasi 15/12/2026 first tab that the INI block leaves on
	{
		for( Int tab = 0; tab < TAB_COUNT; ++tab )
		{
			if( isTabOn( tab ) )
			{
				s_tab = (MarketTab)tab;
				break;
			}
		}
	}

	// a note when the barrels that were ordered have come
	const Int day = RebornDay();
	if( s_lastQuotaDay == day && s_lastQuota > s_view.quotaLeft )
	{
		s_noteBarrels = s_lastQuota - s_view.quotaLeft;
		s_noteUntil = timeGetTime() + 4000;
	}
	s_lastQuota = s_view.quotaLeft;
	s_lastQuotaDay = day;
	return TRUE;
}

static Int getOilInflow()
{
	return s_view.dayGift + s_view.dayComplex + s_view.dayWells + s_view.dayDerricks + s_view.dayAutoBuy;
}

static Int getOilCents()
{
	if( s_oilCents <= 0 )
		s_oilCents = std::max( (Int)OIL_PRICE_STEP, (RebornOilPrice( RebornDay() ) * 100 / 500 * 3 / 4) / OIL_PRICE_STEP * OIL_PRICE_STEP );
	return s_oilCents;
}

static Int getOilAmountMaximum()
{
	const Int room = std::max( 0, s_view.barrelCapacity - s_view.barrels );
	return (s_oilSelling ? s_view.barrels : room) / 20 * 20;
}

/** what the player gets from the game for the amount */
static Int getGameBuyPrice( Int barrels )
{
	Int value = barrels * RebornOilPrice( RebornDay() ) / 1000;
	if( s_view.role == REBORN_ROLE_PRODUCER && findRole( REBORN_ROLE_IMPORTER ) >= 0 )
		value = value * 60 / 100;
	return value;
}

/** something of this kind that the player can deliver now */
static const RebornStockItem *findDeliverable( Int kind )
{
	for( Int i = 0; i < s_stockCount; ++i )
	{
		if( s_stock[i].kind == kind && s_stock[i].count > 0 && s_view.haulersFree[s_stock[i].hauler] > 0 )
			return &s_stock[i];
	}
	return nullptr;
}

//-------------------------------------------------------------------------------------------------
// HEADER
//-------------------------------------------------------------------------------------------------

static void drawWeatherIcon( const IRegion2D &area, Bool on )
{
	const Real cx = (area.lo.x + area.hi.x) * 0.5f - 2.0f * s_canvas.scale;
	const Real cy = (area.lo.y + area.hi.y) * 0.5f - 2.0f * s_canvas.scale;
	const Real r = 4.5f * s_canvas.scale;
	const Color color = on ? OIL : DIM;
	ellipsePixels( cx, cy, r, r, color );
	for( Int ray = 0; ray < 8; ++ray )
	{
		const Real angle = ray * 0.7853982f;
		Display::SmoothPoint line[2];
		line[0].x = cx + (Real)cos( angle ) * r * 1.5f;
		line[0].y = cy + (Real)sin( angle ) * r * 1.5f;
		line[1].x = cx + (Real)cos( angle ) * r * 2.05f;
		line[1].y = cy + (Real)sin( angle ) * r * 2.05f;
		line[0].color = line[1].color = color;
		TheDisplay->drawSmoothLine( line, 2, 1.4f * s_canvas.scale );
	}
	drawDropPixels( cx + r * 2.1f, cy + r * 2.0f, r * 1.7f, on ? (Color)0xFF9CC4E8 : DIM );
	if( !on )
	{
		Display::SmoothPoint slash[2];
		slash[0].x = (Real)area.lo.x + 8.0f * s_canvas.scale; slash[0].y = (Real)area.hi.y - 8.0f * s_canvas.scale;
		slash[1].x = (Real)area.hi.x - 8.0f * s_canvas.scale; slash[1].y = (Real)area.lo.y + 8.0f * s_canvas.scale;
		slash[0].color = slash[1].color = BAD;
		TheDisplay->drawSmoothLine( slash, 2, 1.6f * s_canvas.scale );
	}
}

static UnicodeString getArmyName( Player *player )
{
	UnicodeString army;
	if( player->getPlayerTemplate() == nullptr )
		return player->getPlayerDisplayName();

	AsciiString label( "REBORNFA:Side" );
	label.concat( player->getSide() );
	if( s_persian && fetchModText( label, &army ) )
		return army;
	return player->getPlayerTemplate()->getDisplayName();
}

static void drawHeader()
{
	fill( 0, 0, DESIGN_WIDTH, HEADER_HEIGHT, (Color)0xB8080B10 );
	lineAcross( 0, HEADER_HEIGHT - 1, DESIGN_WIDTH, LINE );

	// emblem, title and the name of the army
	Real x = 22.0f;
	AsciiString emblemName( "MarketEmblem_" );
	emblemName.concat( s_player->getSide() );
	const Image *emblem = findImage( emblemName.str() );
	if( emblem == nullptr && s_player->getPlayerTemplate() )
		emblem = s_player->getPlayerTemplate()->getSideIconImage();
	if( emblem )
	{
		drawPicture( emblem, x, 16, 46, 46, 6.0f );
		x += 62.0f;
	}

	UnicodeString army = getArmyName( s_player );
	if( !s_canOrder )
	{
		army.concat( UnicodeString( L"  \x00B7  " ) );
		army.concat( getText( TEXT_WATCHING ) );
	}
	const Real titleWidth = drawText( getText( TEXT_TITLE ), x, 12, 300, 32, 25.0f, TRUE, BRIGHT );
	const Real armyWidth = drawText( fitText( army, 13.5f, FALSE, 230 ), x, 44, 230, 20, 13.5f, FALSE, DIM );

	// tabs
	Real navX = x + std::max( titleWidth, armyWidth ) + 30.0f;
	const MarketText tabNames[TAB_COUNT] = { TEXT_OIL, TEXT_ARMS, TEXT_URANIUM };
	Real navWidth = 2.0f;
	Real widths[TAB_COUNT];
	Int tab;
	for( tab = 0; tab < TAB_COUNT; ++tab )
	{
		widths[tab] = 0.0f;
		if( !isTabOn( tab ) )
			continue;
		widths[tab] = textWidth( getText( tabNames[tab] ), 16.0f, TRUE ) + 40.0f;
		navWidth += widths[tab] + 4.0f;
	}
	roundBox( navX, 17, navWidth, 44, 7.0f, (Color)0x99080B10, LINE2 );
	navX += 3.0f;
	for( tab = 0; tab < TAB_COUNT; ++tab )
	{
		if( widths[tab] <= 0.0f )
			continue;
		const IRegion2D area = toScreen( navX, 20, widths[tab], 38 );
		const Bool hot = addHit( area, MKT_TAB, tab, TRUE );
		if( tab == s_tab )
			roundPixels( area, 5.0f, s_accent, 0 );
		drawText( getText( tabNames[tab] ), navX, 20, widths[tab], 38, 16.0f, tab == s_tab, tab == s_tab ? DARK_TEXT : (hot ? BRIGHT : DIM), ALIGN_MIDDLE );
		navX += widths[tab] + 4.0f;
	}

	// from the other end: close, language, day look, then cash, day and the time to the next day
	Real end = DESIGN_WIDTH - 22.0f;
	drawButton( end - 36, 21, 36, 36, UnicodeString::TheEmptyString, UnicodeString::TheEmptyString, LOOK_PLAIN, TRUE, MKT_CLOSE, 0 );
	{
		const IRegion2D area = toScreen( end - 36, 21, 36, 36 );
		const Real cx = (area.lo.x + area.hi.x) * 0.5f, cy = (area.lo.y + area.hi.y) * 0.5f, size = 5.5f * s_canvas.scale;
		const Color color = isMouseIn( area ) ? BAD : BRIGHT;
		Display::SmoothPoint cross[2];
		cross[0].color = cross[1].color = color;
		cross[0].x = cx - size; cross[0].y = cy - size; cross[1].x = cx + size; cross[1].y = cy + size;
		TheDisplay->drawSmoothLine( cross, 2, 1.6f * s_canvas.scale );
		cross[0].y = cy + size; cross[1].y = cy - size;
		TheDisplay->drawSmoothLine( cross, 2, 1.6f * s_canvas.scale );
	}
	end -= 44.0f;
	drawButton( end - 36, 21, 36, 36, UnicodeString( s_persian ? L"EN" : L"\x0641\x0627" ), UnicodeString::TheEmptyString, LOOK_PLAIN, TRUE, MKT_LANGUAGE, 0, 14.0f );
	end -= 44.0f;
	Bool weatherHint = FALSE;
	const Real weatherMiddle = end - 18.0f;
	if( RebornIsSystemOn( REBORN_SYSTEM_DAY_NIGHT ) )	// GeneralsReborn @feature hajiabbasi 15/12/2026 no switch when the INI has DayLook = No
	{
		drawButton( end - 36, 21, 36, 36, UnicodeString::TheEmptyString, UnicodeString::TheEmptyString, LOOK_PLAIN, TRUE, MKT_WEATHER, 0 );
		const IRegion2D weather = toScreen( end - 36, 21, 36, 36 );
		drawWeatherIcon( weather, IsDayLookOn() );
		weatherHint = isMouseIn( weather );
		end -= 44.0f;
	}
	end -= 14.0f;

	MarketText labels[3];
	UnicodeString values[3];
	labels[0] = TEXT_CASH; values[0] = formatMoney( s_cash );
	labels[1] = TEXT_DAY; values[1] = formatNumber( RebornDay() );
	labels[2] = TEXT_NEXT_PRICE; values[2] = formatClock( (RebornDayFrames() - RebornDayFrame() + LOGICFRAMES_PER_SECOND - 1) / LOGICFRAMES_PER_SECOND );
	for( Int stat = 0; stat < 3; ++stat )
	{
		const Real width = std::max( textWidth( getText( labels[stat] ), 13.0f, FALSE ), textWidth( values[stat], 21.0f, TRUE ) ) + 2.0f;
		drawText( getText( labels[stat] ), end - width, 15, width, 18, 13.0f, FALSE, DIM, ALIGN_END );
		drawText( values[stat], end - width, 33, width, 30, 21.0f, TRUE, BRIGHT, ALIGN_END );
		end -= width + 22.0f;
	}

	if( weatherHint )
	{
		const UnicodeString hint = getText( TEXT_WEATHER );
		const Real width = textWidth( hint, 13.0f, FALSE ) + 20.0f;
		const Real left = std::min( weatherMiddle - width * 0.5f, DESIGN_WIDTH - 8.0f - width );
		roundBox( left, 62, width, 26, 4.0f, (Color)0xF20A0D12, LINE2 );
		drawText( hint, left, 62, width, 26, 13.0f, FALSE, BRIGHT, ALIGN_MIDDLE );
	}
}

//-------------------------------------------------------------------------------------------------
// OIL
//-------------------------------------------------------------------------------------------------

struct FlowRow
{
	UnicodeString label;
	UnicodeString value;
	Color color;
};

static void drawFlowRows( const FlowRow *rows, Int count, Real x, Real y, Real width, Real bottom )
{
	drawText( getText( TEXT_PER_DAY ), x, y, width, 20, 13.5f, FALSE, DIM );
	y += 24.0f;
	const Real step = std::min( 27.0f, (bottom - y - 8.0f) / std::max( 1, count ) );
	for( Int i = 0; i < count; ++i )
	{
		const Bool isTotal = i == count - 1;
		if( isTotal )
		{
			lineAcross( x, y + 2, width, LINE );
			y += 6.0f;
		}
		drawText( fitText( rows[i].label, 14.5f, isTotal, width - 70 ), x, y, width - 64, step, 14.5f, isTotal, BRIGHT );
		drawText( rows[i].value, x + width - 80, y, 80, step, 14.5f, isTotal, rows[i].color, ALIGN_END, TRUE );
		y += step;
	}
}

static Color getSignColor( Int value )
{
	return value > 0 ? GOOD : value < 0 ? BAD : BRIGHT;
}

static void drawOilStore()
{
	const Real x = 22.0f, width = 248.0f;
	fill( 0, HEADER_HEIGHT, COLUMN1_WIDTH, DESIGN_HEIGHT - HEADER_HEIGHT, SIDE );
	drawText( getText( TEXT_STORE ), x, 96, width, 22, 15.0f, TRUE, BRIGHT );

	// rows of the day, counted first because they decide how much room the tanks get
	FlowRow rows[FLOW_ROWS_MAX];
	Int count = 0;
	const Bool underEmbargo = s_view.oilEmbargoBy >= 0;
	if( s_view.dayGift > 0 || s_view.role == REBORN_ROLE_IMPORTER )
	{
		rows[count].label = getText( underEmbargo ? TEXT_GIFT_CUT : TEXT_GIFT );
		rows[count].value = formatSigned( s_view.dayGift );
		rows[count++].color = underEmbargo ? OIL : getSignColor( s_view.dayGift );
	}
	if( s_view.dayComplex > 0 || s_view.workersNeeded > 0 )
	{
		rows[count].label = getText( TEXT_COMPLEX );
		rows[count].value = formatSigned( s_view.dayComplex );
		rows[count++].color = getSignColor( s_view.dayComplex );
	}
	if( s_view.workersNeeded > 0 )
	{
		rows[count].label = getText( TEXT_WORKERS );
		rows[count].value = fillText( TEXT_N_OF_M, formatNumber( s_view.workers ), formatNumber( s_view.workersNeeded ) );
		rows[count++].color = s_view.workers >= s_view.workersNeeded ? GOOD : OIL;
	}
	if( s_view.dayWells > 0 )
	{
		rows[count].label = getText( TEXT_WELL );
		rows[count].value = formatSigned( s_view.dayWells );
		rows[count++].color = GOOD;
	}
	if( s_view.derricksOwned > 0 )
	{
		rows[count].label = fillText( TEXT_DERRICKS, formatNumber( s_view.derricksOwned ) );
		rows[count].value = formatSigned( s_view.dayDerricks );
		rows[count++].color = getSignColor( s_view.dayDerricks );
	}
	if( s_view.dayAutoBuy > 0 )
	{
		rows[count].label = getText( TEXT_AUTO_ROW );
		rows[count].value = formatSigned( s_view.dayAutoBuy );
		rows[count++].color = GOOD;
	}
	if( s_view.plants > 0 )
	{
		rows[count].label = fillText( TEXT_PLANTS, formatNumber( s_view.plants ) );
		rows[count].value = formatSigned( -s_view.dayBurn );
		rows[count++].color = BAD;
	}
	const Int net = getOilInflow() - s_view.dayBurn;
	rows[count].label = getText( TEXT_TOTAL );
	rows[count].value = formatSigned( net );
	rows[count++].color = getSignColor( net );

	// tanks: the smallText one of the palace and the stores
	const Real tankHeight = count > 6 ? 124.0f : 150.0f;
	const Real tankTop = 128.0f;
	const Int stores = std::max( 0, (s_view.barrelCapacity - 500 + 1999) / 2000 );
	const Int big = std::min( stores, 4 );
	const Real bigWidth = big > 0 ? std::min( 112.0f, (width - 12.0f * big) / (big + 0.55f) ) : 112.0f;
	Real left = x;
	Int remaining = s_view.barrels;
	const Int palace = std::min( 500, s_view.barrelCapacity );
	{
		const Real w = big > 0 ? bigWidth * 0.55f : bigWidth;
		const Real h = big > 0 ? tankHeight * 0.6f : tankHeight;
		const IRegion2D area = toScreen( left, tankTop + tankHeight - h, w, h );
		drawOilTank( area, palace > 0 ? (Real)std::min( remaining, palace ) / palace : 0.0f );
		remaining -= std::min( remaining, palace );
		left += w + 12.0f;
	}
	for( Int tank = 0; tank < big; ++tank )
	{
		const Int share = stores / big + (tank < stores % big ? 1 : 0);
		const Int capacity = share * 2000;
		const IRegion2D area = toScreen( left, tankTop, bigWidth, tankHeight );
		drawOilTank( area, capacity > 0 ? (Real)std::min( remaining, capacity ) / capacity : 0.0f );
		remaining -= std::min( remaining, capacity );
		left += bigWidth + 12.0f;
	}

	// amount
	Real y = tankTop + tankHeight + 12.0f;
	const Real numberWidth = drawText( formatNumber( s_view.barrels ), x, y, width, 42, 34.0f, TRUE, s_view.barrels > 0 ? BRIGHT : BAD );
	drawText( fillText( TEXT_OF_BARRELS, formatNumber( s_view.barrelCapacity ) ), x + numberWidth + 8, y + 12, width - numberWidth - 8, 28, 15.0f, FALSE, DIM );
	y += 52.0f;

	// how long the power lasts
	Color mark = GOOD;
	UnicodeString first;
	if( s_view.plants == 0 )
	{
		first = getText( TEXT_NO_PLANTS );
		mark = LINE2;
	}
	else if( s_view.plantsDry >= s_view.plants )
	{
		first = getText( TEXT_OIL_OUT );
		mark = BAD;
	}
	else if( s_view.plantsDry > 0 )
	{
		first = fillText( TEXT_OIL_SOME_OUT, formatNumber( s_view.plantsDry ) );
		mark = BAD;
	}
	else if( net < 0 )
	{
		const Int tenths = s_view.barrels * 10 / -net;
		first = fillText( TEXT_LASTS, formatTenths( tenths ) );
		mark = tenths < 10 ? BAD : tenths < 30 ? OIL : GOOD;
	}
	else
	{
		first = getText( TEXT_FOREVER );
	}
	roundBox( x, y, width, 60, 4.0f, (Color)0x99080B10, LINE );
	fill( x, y, 3, 60, mark );
	drawText( fitText( first, 15.0f, FALSE, width - 26 ), x + 14, y + 8, width - 22, 24, 15.0f, FALSE, BRIGHT );
	drawText( fillText( TEXT_TANKERS, formatNumber( s_view.tankers ) ), x + 14, y + 32, width - 22, 20, 13.5f, FALSE, DIM );
	y += 74.0f;

	drawFlowRows( rows, count, x, y, width, DESIGN_HEIGHT - 6.0f );
}

static Real getChartY( Real value, Real top, Real bottom )
{
	return top + (bottom - top) * (1.0f - (value - 1500.0f) / 3900.0f);
}

static void drawPriceChart( Real x, Real y, Real width, Real height )
{
	enum { DAYS = 40 };
	const IRegion2D area = toScreen( x, y, width, height );
	const Real s = s_canvas.scale;
	const Real left = area.lo.x + 50 * s, right = area.hi.x - 10 * s;
	const Real top = area.lo.y + 14 * s, bottom = area.hi.y - 30 * s;
	const Real dayWidth = (right - left) / DAYS;
	const Int today = RebornDay();
	const Int firstDay = today <= DAYS - 2 ? 1 : today - DAYS + 6;
	const Display::SmoothFont smallText = getFont( 13.0f, FALSE, FALSE );
	Int w, h;

	Int value;
	for( value = 2000; value <= 5000; value += 1000 )
	{
		const Int lineY = (Int)getChartY( (Real)value, top, bottom );
		TheDisplay->drawFillRect( (Int)left, lineY, (Int)(right - left), 1, (Color)0x1ABCCCDC );
		const UnicodeString label = formatNumber( value );
		TheDisplay->getSmoothTextSize( label, smallText, &w, &h );
		TheDisplay->drawSmoothText( label, smallText, (Int)(left - 8 * s) - w, lineY - h / 2, DIM );
	}

	Int day;
	Real lastY = 0.0f;
	const Int lineWidth = std::max( 2, toPixels( 2.5f ) );
	const Int dashOn = std::max( 2, toPixels( 3.0f ) ), dashStep = std::max( 4, toPixels( 7.0f ) );
	const Color dash = (Color)0x80E8A33D;
	for( day = firstDay; day < firstDay + DAYS; ++day )
	{
		const Real dayLeft = left + (day - firstDay) * dayWidth;
		const Real dayY = getChartY( (Real)RebornOilPrice( day ), top, bottom );
		const Int x0 = (Int)dayLeft, x1 = (Int)(dayLeft + dayWidth);
		const Int top0 = (Int)std::min( lastY, dayY ), size = (Int)fabs( lastY - dayY );
		if( day <= today )
		{
			TheDisplay->drawFillRect( x0, (Int)dayY, x1 - x0, (Int)bottom - (Int)dayY, (Color)0x21E8A33D );
			TheDisplay->drawFillRect( x0, (Int)dayY - lineWidth / 2, x1 - x0 + 1, lineWidth, OIL );
			if( day > firstDay && size > 0 )
				TheDisplay->drawFillRect( x0, top0 - lineWidth / 2, lineWidth, size + lineWidth, OIL );
		}
		if( day >= today )
		{
			for( Int at = day == today ? x1 : x0; at < x1; at += dashStep )
				TheDisplay->drawFillRect( at, (Int)dayY - 1, std::min( dashOn, x1 - at ), 2, dash );
			if( day > today && size > 0 )
				TheDisplay->drawFillRect( x0, top0, 2, size, dash );
		}
		lastY = dayY;
	}

	// today
	const Real todayX = left + (today - firstDay + 0.5f) * dayWidth;
	const Real todayY = getChartY( (Real)RebornOilPrice( today ), top, bottom );
	TheDisplay->drawFillRect( (Int)todayX, (Int)todayY, 1, (Int)(bottom - todayY), (Color)0x80E9EDF2 );
	ellipsePixels( todayX, todayY, 7.0f * s, 7.0f * s, INK );
	ellipsePixels( todayX, todayY, 5.0f * s, 5.0f * s, OIL );

	// days below
	const Int marks[5] = { 0, 9, 19, 30, 39 };
	for( Int mark = 0; mark < 5; ++mark )
	{
		const Int markDay = firstDay + marks[mark];
		const UnicodeString label = formatNumber( markDay );
		TheDisplay->getSmoothTextSize( label, smallText, &w, &h );
		TheDisplay->drawSmoothText( label, smallText, (Int)(left + (marks[mark] + 0.5f) * dayWidth) - w / 2, (Int)(bottom + 8 * s), markDay == today ? BRIGHT : DIM );
	}
	const Display::SmoothFont word = getFont( 13.0f, FALSE, s_persian );
	TheDisplay->getSmoothTextSize( getText( TEXT_DAY ), word, &w, &h );
	TheDisplay->drawSmoothText( getText( TEXT_DAY ), word, (Int)(left - 8 * s) - w, (Int)(bottom + 8 * s), DIM );

	// the price of the day under the mouse
	const ICoord2D mouse = TheMouse->getMouseStatus()->pos;
	if( mouse.x >= left && mouse.x < right && mouse.y >= top && mouse.y < bottom )
	{
		const Int hoverDay = firstDay + (Int)((mouse.x - left) / dayWidth);
		UnicodeString tip = getText( TEXT_DAY );
		tip.concat( L' ' );
		tip.concat( formatNumber( hoverDay ) );
		tip.concat( L": " );
		tip.concat( formatMoney( RebornOilPrice( hoverDay ) ) );
		TheDisplay->getSmoothTextSize( tip, word, &w, &h );
		const Real tipY = getChartY( (Real)RebornOilPrice( hoverDay ), top, bottom ) - 36 * s;
		const Real middle = std::max( left + w * 0.5f + 10 * s, std::min( right - w * 0.5f - 10 * s, left + (hoverDay - firstDay + 0.5f) * dayWidth ) );
		IRegion2D box;
		box.lo.x = (Int)(middle - w * 0.5f - 9 * s); box.hi.x = (Int)(middle + w * 0.5f + 9 * s);
		box.lo.y = (Int)tipY; box.hi.y = (Int)(tipY + 25 * s);
		roundPixels( box, 4.0f, INK, (Color)0x59BCCCDC );
		TheDisplay->drawSmoothText( tip, word, (Int)(middle - w * 0.5f), (box.lo.y + box.hi.y - h) / 2, BRIGHT );
	}
}

static void drawBarrelLot( Real x, Real y, Real width, Real height, Int lot, Bool done, Bool lit, Bool blocked )
{
	const IRegion2D area = toScreen( x, y, width, height );
	addHit( area, MKT_LOT, lot, s_canOrder && !done && !blocked );

	Color back = (Color)0xA80A0E13, edge = LINE2;
	if( lit && !blocked )
	{
		back = (Color)0x21E8A33D;
		edge = OIL;
	}
	if( done )
		back = 0;
	roundPixels( area, 6.0f, back, done ? fade( LINE2, 0.6f ) : edge );

	const IRegion2D picture = toScreen( x + (width - 46.0f) * 0.5f, y + 9, 46.0f, 62.0f );
	const Real alpha = done ? 0.28f : (lit && !blocked ? 1.0f : 0.75f);
	const Image *barrel = findImage( "MarketBarrel" );
	if( barrel )
	{
		const Real aspect = (Real)barrel->getImageWidth() / std::max( 1, barrel->getImageHeight() );
		const Int h = picture.hi.y - picture.lo.y;
		const Int w = (Int)(h * aspect);
		const Int middle = (picture.lo.x + picture.hi.x) / 2;
		const UnsignedByte grey = (UnsignedByte)(lit && !blocked ? 255 : 170);
		TheDisplay->drawImage( barrel, middle - w / 2, picture.lo.y, middle - w / 2 + w, picture.hi.y, GameMakeColor( grey, grey, grey, (UnsignedByte)(255 * alpha) ) );
	}
	else
	{
		drawBarrelPixels( (Real)picture.lo.x + 2 * s_canvas.scale, (Real)picture.lo.y, (Real)(picture.hi.x - picture.lo.x) - 4 * s_canvas.scale,
			(Real)(picture.hi.y - picture.lo.y), alpha );
	}

	drawText( done ? getText( TEXT_BOUGHT ) : formatNumber( 100 ), x, y + 74, width, 22, 14.0f, FALSE, done ? DIM : BRIGHT, ALIGN_MIDDLE );

	if( blocked && !done )
	{
		Display::SmoothPoint cross[2];
		cross[0].color = cross[1].color = (Color)0xC8EA6A55;
		const Real inset = 8.0f * s_canvas.scale;
		cross[0].x = area.lo.x + inset; cross[0].y = area.lo.y + inset;
		cross[1].x = area.hi.x - inset; cross[1].y = area.hi.y - inset;
		TheDisplay->drawSmoothLine( cross, 2, 2.0f * s_canvas.scale );
		cross[0].y = area.hi.y - inset; cross[1].y = area.lo.y + inset;
		TheDisplay->drawSmoothLine( cross, 2, 2.0f * s_canvas.scale );
	}
}

static void drawEmbargoButton( Real x, Real y, Real width, Real height, Bool uranium )
{
	const Bool on = RebornIsEmbargoOn( s_player->getPlayerIndex(), uranium );
	const UnicodeString title = getText( uranium ? TEXT_EMBARGO_URANIUM : TEXT_EMBARGO_OIL );
	if( on )
	{
		drawButton( x, y, width, height, title, getText( TEXT_EMBARGO_LIFT ), LOOK_EMBARGO_ON, s_canOrder, MKT_EMBARGO, uranium ? 1 : 0, 14.0f );
		return;
	}

	drawButton( x, y, width, height, UnicodeString::TheEmptyString, UnicodeString::TheEmptyString, LOOK_EMBARGO, s_canOrder, MKT_EMBARGO, uranium ? 1 : 0 );
	drawText( title, x, y + 6, width, 22, 14.0f, TRUE, s_canOrder ? BRIGHT : DIM, ALIGN_MIDDLE );
	const std::vector<UnicodeString> &lines = wrapText( getText( uranium ? TEXT_EMBARGO_OFF_HINT_U : TEXT_EMBARGO_OFF_HINT ), 11.5f, width - 14 );
	for( size_t i = 0; i < lines.size() && i < 2; ++i )
		drawText( lines[i], x, y + 29 + 15.0f * i, width, 16, 11.5f, FALSE, DIM, ALIGN_MIDDLE );
}

static void drawOilMarket()
{
	const Real x = COLUMN1_WIDTH + 22.0f;
	const Real width = DESIGN_WIDTH - COLUMN1_WIDTH - COLUMN3_WIDTH - 44.0f;
	const Int day = RebornDay();
	const Int price = RebornOilPrice( day );

	// price
	drawText( getText( TEXT_PRICE_500 ), x, 96, width, 20, 13.5f, FALSE, DIM );
	const Real bigWidth = drawText( formatMoney( price ), x, 114, width, 60, 50.0f, TRUE, BRIGHT );
	Real dx = x + bigWidth + 26.0f;
	const UnicodeString one = formatMoneyCents( price * 100 / 500 );
	const UnicodeString half = formatMoneyCents( price * 100 / 1000 );
	Real w = std::max( textWidth( getText( TEXT_PER_BARREL ), 13.0f, FALSE ), textWidth( one, 18.0f, FALSE ) ) + 2.0f;
	drawText( getText( TEXT_PER_BARREL ), dx, 126, w, 18, 13.0f, FALSE, DIM );
	drawText( one, dx, 146, w, 26, 18.0f, FALSE, BRIGHT );
	dx += w + 22.0f;
	w = std::max( textWidth( getText( TEXT_GAME_BUYS ), 13.0f, FALSE ), textWidth( half, 18.0f, FALSE ) ) + 2.0f;
	drawText( getText( TEXT_GAME_BUYS ), dx, 126, w, 18, 13.0f, FALSE, DIM );
	drawText( half, dx, 146, w, 26, 18.0f, FALSE, BRIGHT );

	if( s_view.canEmbargoOil || RebornIsEmbargoOn( s_player->getPlayerIndex(), FALSE ) )
		drawEmbargoButton( x + width - 180.0f, 104, 180, 62, FALSE );

	drawPriceChart( x - 8, 178, width + 8, 236 );
	lineAcross( x, 424, width, LINE );

	// buying from the game
	const Bool underEmbargo = s_view.oilEmbargoBy >= 0;
	drawText( getText( TEXT_REGULATED_OIL ), x, 436, width, 24, 15.0f, TRUE, BRIGHT );
	drawText( s_view.quotaLeft > 0 ? fillText( TEXT_QUOTA_LEFT, formatNumber( s_view.quotaLeft ) ) : getText( TEXT_QUOTA_NONE ),
		x, 436, width, 24, 13.5f, FALSE, DIM, ALIGN_END );

	UnicodeString cut;
	Color cutColor = OIL;
	if( underEmbargo )
	{
		cut = fillText( TEXT_EMBARGO_OIL_BY, getPlayerName( s_view.oilEmbargoBy ) );
		cutColor = BAD;
	}
	else if( s_view.role == REBORN_ROLE_PRODUCER )
	{
		cut = fillText( TEXT_SHARE_MINE, formatMoney( s_view.sharedMoneyToday ) );
	}
	else
	{
		const Int producer = findRole( REBORN_ROLE_PRODUCER );
		if( producer >= 0 )
			cut = fillText( TEXT_SHARE_TO, getPlayerName( producer ) );
	}
	drawText( fitText( cut, 14.0f, FALSE, width ), x, 462, width, 22, 14.0f, FALSE, cutColor );

	const Int lotsLeft = s_view.quotaLeft / 100;
	const Real lotWidth = (width - 40.0f) / 5.0f;
	Int lot;
	s_hoverLot = 0;
	for( lot = 1; lot <= 5; ++lot )
	{
		if( lot <= lotsLeft && !underEmbargo && isMouseIn( toScreen( x + (lot - 1) * (lotWidth + 10.0f), 490, lotWidth, 104 ) ) )
			s_hoverLot = lot;
	}
	for( lot = 1; lot <= 5; ++lot )
		drawBarrelLot( x + (lot - 1) * (lotWidth + 10.0f), 490, lotWidth, 104, lot, lot > lotsLeft, lot <= s_hoverLot, underEmbargo );

	UnicodeString say = getText( lotsLeft > 0 ? TEXT_HOW_MANY : TEXT_QUOTA_NONE );
	Color sayColor = BRIGHT;
	if( underEmbargo )
	{
		say = getText( TEXT_EMBARGO_OIL_SAY );
		sayColor = BAD;
	}
	else if( s_hoverLot > 0 )
	{
		const Int barrels = s_hoverLot * 100;
		const Int cost = barrels * price / 500;
		if( s_view.barrels + barrels > s_view.barrelCapacity )
		{
			say = fillText( TEXT_NO_ROOM, formatNumber( barrels ) );
			sayColor = BAD;
		}
		else if( s_cash < cost )
		{
			say = fillText( TEXT_NO_MONEY, formatNumber( barrels ), formatNumber( cost ) );
			sayColor = BAD;
		}
		else
		{
			say = fillText( TEXT_BUY_COST, formatNumber( barrels ), formatNumber( cost ) );
		}
	}
	else if( s_noteUntil > timeGetTime() )
	{
		say = fillText( TEXT_BOUGHT_NOTE, formatNumber( s_noteBarrels ) );
		sayColor = GOOD;
	}
	drawText( fitText( say, 15.0f, s_hoverLot > 0, width - 250 ), x, 606, width - 250, 28, 15.0f, s_hoverLot > 0, sayColor );
	drawSwitch( x + width - 240, 607, 240, s_view.autoBuy, getText( TEXT_AUTO_BUY ), MKT_AUTO_BUY, s_canOrder );
}

static void drawOilTrade()
{
	const Real columnX = DESIGN_WIDTH - COLUMN3_WIDTH;
	const Real x = columnX + 22.0f, width = COLUMN3_WIDTH - 44.0f;
	fill( columnX, HEADER_HEIGHT, COLUMN3_WIDTH, DESIGN_HEIGHT - HEADER_HEIGHT, SIDE );
	lineDown( columnX, HEADER_HEIGHT, DESIGN_HEIGHT - HEADER_HEIGHT, LINE );
	drawText( getText( TEXT_TRADE ), x, 96, width, 22, 15.0f, TRUE, BRIGHT );

	const RebornOilOrder *orders = nullptr;
	const Int count = RebornGetOilOrders( &orders );
	const Real rowHeight = 84.0f;
	setList( LIST_OFFERS, count, 3, x, 126, width, rowHeight * 3 );
	drawScrollArrows( x, 96, width, LIST_OFFERS );
	if( count == 0 )
		drawText( getText( TEXT_NO_OFFERS ), x, 134, width, 24, 13.5f, FALSE, DIM );

	const Int me = s_player->getPlayerIndex();
	const Int price = RebornOilPrice( RebornDay() );
	for( Int row = 0; row < s_lists[LIST_OFFERS].visible && s_lists[LIST_OFFERS].first + row < count; ++row )
	{
		const RebornOilOrder &order = orders[s_lists[LIST_OFFERS].first + row];
		const Real y = 126.0f + row * rowHeight;
		const Bool mine = order.playerIndex == me;
		const Int value = order.barrels * order.centsPerBarrel / 100;

		UnicodeString label;
		Bool enabled = s_canOrder;
		if( mine )
			label = getText( TEXT_TAKE_BACK );
		else if( order.isWanted )
		{
			label = fillText( TEXT_GIVE, formatMoney( value ) );
			enabled = enabled && s_view.barrels >= order.barrels;
		}
		else
		{
			label = fillText( TEXT_TAKE, formatMoney( value ) );
			enabled = enabled && s_cash >= value && s_view.barrels + order.barrels <= s_view.barrelCapacity;
		}
		const Real buttonW = buttonWidth( label, 15.0f, FALSE, 90.0f );
		drawButton( x + width - buttonW, y + 24, buttonW, 36, label, UnicodeString::TheEmptyString, LOOK_PLAIN, enabled, MKT_TAKE_OIL_ORDER, order.id );

		drawSquareDot( x, y + 17, 10.0f, mine ? s_accent : getPlayerColor( order.playerIndex ) );
		const Real textW = width - buttonW - 31.0f;
		drawText( fitText( mine ? getText( TEXT_YOUR_ORDER ) : getPlayerName( order.playerIndex ), 15.0f, FALSE, textW ), x + 21, y + 10, textW, 24, 15.0f, FALSE, BRIGHT );
		const MarketText what = mine ? (order.isWanted ? TEXT_I_WANT_N : TEXT_I_SELL_N) : (order.isWanted ? TEXT_WANTS : TEXT_SELLS);
		drawText( fillText( what, formatNumber( order.barrels ) ), x + 21, y + 35, textW, 20, 13.5f, FALSE, DIM );
		drawText( fillText( TEXT_EACH, formatMoneyCents( order.centsPerBarrel ) ), x + 21, y + 55, textW, 20, 13.5f, FALSE,
			order.centsPerBarrel * 5 > price * 100 ? OIL : DIM );
		lineAcross( x, y + rowHeight - 1, width, LINE );
	}

	// own orders
	lineAcross( x, 436, width, LINE );
	const MarketText modes[2] = { TEXT_I_SELL, TEXT_I_BUY };
	drawChoice( x, 450, width, 38, modes, 2, s_oilSelling ? 0 : 1, MKT_OIL_MODE );

	const Int maximum = getOilAmountMaximum();
	s_oilAmount = std::max( 0, std::min( s_oilAmount, maximum ) );
	drawText( getText( TEXT_AMOUNT ), x, 500, width, 22, 13.5f, FALSE, DIM );
	drawText( fillText( TEXT_N_BARRELS, formatNumber( s_oilAmount ) ), x, 500, width, 22, 15.0f, FALSE, BRIGHT, ALIGN_END );
	drawSlider( x, 528, width, s_oilAmount, maximum );

	drawText( getText( TEXT_PRICE_BARREL ), x, 562, width, 34, 13.5f, FALSE, DIM );
	drawStepper( x + width - 150, 562, 150, formatCents( getOilCents() ), MKT_OIL_PRICE );

	const Int worth = s_oilAmount * getOilCents() / 100;
	if( s_oilSelling )
	{
		const Real half = (width - 10.0f) * 0.5f;
		UnicodeString note;
		if( s_view.role == REBORN_ROLE_PRODUCER )
		{
			const Int importer = findRole( REBORN_ROLE_IMPORTER );
			if( importer >= 0 )
				note = fillText( TEXT_SHARE_CUT, getPlayerName( importer ) );
		}
		drawButton( x, 610, half, 66, getText( TEXT_TO_GAME ), formatMoney( getGameBuyPrice( s_oilAmount ) ), LOOK_PLAIN,
			s_canOrder && s_oilAmount > 0, MKT_SELL_TO_GAME, 0, 15.0f, note );
		drawButton( x + half + 10.0f, 610, half, 66, getText( TEXT_TO_PLAYERS ), formatMoney( worth ), LOOK_GO,
			s_canOrder && s_oilAmount > 0, MKT_OFFER_OIL, 0 );
	}
	else
	{
		drawButton( x, 610, width, 66, getText( TEXT_PLACE_BUY ), formatMoney( worth ), LOOK_GO,
			s_canOrder && s_oilAmount > 0 && s_cash >= worth, MKT_WANT_OIL, 0 );
	}
}

static void drawOilTab()
{
	drawOilStore();
	drawOilMarket();
	drawOilTrade();
	lineDown( COLUMN1_WIDTH, HEADER_HEIGHT, DESIGN_HEIGHT - HEADER_HEIGHT, LINE );
}

//-------------------------------------------------------------------------------------------------
// WAR GEAR
//-------------------------------------------------------------------------------------------------

static void drawTrips()
{
	const Real x = 22.0f, width = 248.0f;
	fill( 0, HEADER_HEIGHT, COLUMN1_WIDTH, DESIGN_HEIGHT - HEADER_HEIGHT, SIDE );
	drawText( getText( TEXT_ON_THE_WAY ), x, 96, width, 22, 15.0f, TRUE, BRIGHT );

	const Int me = s_player->getPlayerIndex();
	const RebornDelivery *all = nullptr;
	const Int allCount = RebornGetDeliveries( &all );
	Int mine[32];
	Int count = 0;
	Int i;
	for( i = 0; i < allCount && count < 32; ++i )
	{
		if( all[i].toPlayer == me || all[i].fromPlayer == me )
			mine[count++] = i;
	}

	const Real rowHeight = 86.0f;
	setList( LIST_TRIPS, count, 3, x, 126, width, rowHeight * 3 );
	drawScrollArrows( x, 96, width, LIST_TRIPS );
	if( count == 0 )
		drawText( getText( TEXT_NOTHING_ON_WAY ), x, 134, width, 24, 13.5f, FALSE, DIM );

	for( i = 0; i < s_lists[LIST_TRIPS].visible && s_lists[LIST_TRIPS].first + i < count; ++i )
	{
		const RebornDelivery &trip = all[mine[s_lists[LIST_TRIPS].first + i]];
		const Real y = 126.0f + i * rowHeight;
		drawPicture( getGoodsImage( trip.thing, -1 ), x, y + 6, 64, 50 );
		drawText( fitText( getThingName( trip.thing ), 15.0f, TRUE, width - 76 ), x + 75, y + 4, width - 75, 22, 15.0f, TRUE, BRIGHT );
		const UnicodeString seconds = formatNumber( trip.secondsLeft );
		if( trip.toPlayer == me )
		{
			drawText( fitText( fillText( TEXT_TO_YOUR_BASE, seconds ), 13.0f, FALSE, width - 76 ), x + 75, y + 27, width - 75, 18, 13.0f, FALSE, DIM );
		}
		else
		{
			drawText( fitText( fillText( TEXT_TO_OTHER, getPlayerName( trip.toPlayer ), seconds ), 13.0f, FALSE, width - 76 ), x + 75, y + 26, width - 75, 18, 13.0f, FALSE, DIM );
			drawText( fitText( fillText( TEXT_PAID_LATER, formatMoney( trip.price ) ), 13.0f, FALSE, width - 76 ), x + 75, y + 43, width - 75, 18, 13.0f, FALSE, DIM );
		}
		drawWay( x, y + 70, width, trip.percentDone / 100.0f );
		lineAcross( x, y + rowHeight - 1, width, LINE );
	}

	drawParagraph( getText( TEXT_LOAD_RULE ), x, 394, width, 13.0f, DIM, 19.0f );

	// the transporters
	drawText( getText( TEXT_TRANSPORTERS ), x, 486, width, 22, 15.0f, TRUE, BRIGHT );
	static const char *const pictures[REBORN_HAULER_COUNT] = { "MarketHaulerTank", "MarketHaulerPlane", "MarketHaulerModule" };
	static const MarketText names[REBORN_HAULER_COUNT] = { TEXT_HAULER_TANK, TEXT_HAULER_PLANE, TEXT_HAULER_MODULE };
	const Real boxWidth = (width - 16.0f) / 3.0f;
	for( i = 0; i < REBORN_HAULER_COUNT; ++i )
	{
		const Real bx = x + i * (boxWidth + 8.0f);
		drawPicture( findImage( pictures[i] ), bx, 514, boxWidth, 56 );
		UnicodeString label = getText( names[i] );
		label.concat( L' ' );
		label.concat( formatNumber( s_view.haulers[i] ) );
		drawText( fitText( label, 13.0f, FALSE, boxWidth ), bx, 574, boxWidth, 18, 13.0f, FALSE, BRIGHT, ALIGN_MIDDLE );
		drawText( fillText( TEXT_N_FREE, formatNumber( s_view.haulersFree[i] ) ), bx, 592, boxWidth, 16, 12.0f, FALSE,
			s_view.haulersFree[i] > 0 ? DIM : BAD, ALIGN_MIDDLE );
	}
	drawParagraph( getText( TEXT_PAD_RULE ), x, 620, width, 13.0f, DIM, 19.0f );
}

static void drawGoods()
{
	const Real x = COLUMN1_WIDTH + 22.0f;
	const Real width = DESIGN_WIDTH - COLUMN1_WIDTH - COLUMN3_WIDTH - 44.0f;
	const Int me = s_player->getPlayerIndex();

	// what the game itself sells
	const ThingTemplate *regulated = nullptr;
	Int regulatedPrice = 0;
	const Int left = RebornRegulatedGoodsLeft( &regulated, &regulatedPrice );
	roundBox( x, 96, width, 166, 7.0f, (Color)0xB80A0E13, LINE2 );
	const Image *jet = findImage( "MarketF18" );
	if( jet == nullptr )
		jet = getGoodsImage( regulated, REBORN_GOODS_AIRCRAFT );
	{
		const IRegion2D area = toScreen( x + 1, 97, 232, 164 );
		fillPixels( area, (Color)0xFF15191E );
		drawPicturePixels( jet, area, (Color)0xFFFFFFFF );
	}
	const Real tx = x + 248.0f, tw = width - 264.0f;
	drawText( getText( TEXT_REGULATED_ARMS ), tx, 108, tw, 20, 14.0f, FALSE, OIL );
	drawText( fitText( getThingName( regulated ), 21.0f, TRUE, tw ), tx, 128, tw, 32, 21.0f, TRUE, BRIGHT );
	drawParagraph( getText( TEXT_REGULATED_NOTE ), tx, 162, tw, 13.5f, DIM, 19.0f );
	drawText( left > 0 ? fillText( TEXT_N_LEFT, formatNumber( left ) ) : getText( TEXT_SOLD_OUT ), tx, 214, tw, 36, 15.0f, FALSE, BRIGHT );
	{
		const UnicodeString label = fillText( TEXT_TAKE, formatMoney( regulatedPrice ) );
		const Real bw = buttonWidth( label, 15.0f, TRUE, 110.0f );
		drawButton( tx + tw - bw, 214, bw, 36, label, UnicodeString::TheEmptyString, LOOK_GO,
			s_canOrder && left > 0 && s_cash >= regulatedPrice && s_view.haulersFree[REBORN_HAULER_PLANE] >= 0, MKT_BUY_REGULATED, 0 );
	}

	// what the players sell
	const Real titleWidth = drawText( getText( TEXT_FOR_SALE ), x, 278, width, 28, 15.0f, TRUE, BRIGHT );
	Real chipEnd = x + width;
	static const Int chipOrder[GOODS_KIND_ALL + 1] = { REBORN_GOODS_DRONE, REBORN_GOODS_DEFENSE, REBORN_GOODS_TANK, REBORN_GOODS_HELICOPTER, REBORN_GOODS_AIRCRAFT, GOODS_KIND_ALL };
	for( Int chip = 0; chip <= GOODS_KIND_ALL; ++chip )
	{
		const Int kind = chipOrder[chip];
		const UnicodeString label = getText( getKindText( kind ) );
		const Real w = textWidth( label, 14.5f, kind == s_filter ) + 2.0f;
		if( chipEnd - w < x + titleWidth + 12.0f )
			break;
		const IRegion2D area = toScreen( chipEnd - w, 278, w, 28 );
		const Bool hot = addHit( area, MKT_FILTER, kind, TRUE );
		drawText( label, chipEnd - w, 278, w, 28, 14.5f, kind == s_filter, kind == s_filter || hot ? BRIGHT : DIM, ALIGN_MIDDLE );
		if( kind == s_filter )
			fill( chipEnd - w, 306, w, 2, s_accent );
		chipEnd -= w + 16.0f;
	}

	const RebornGoodsOrder *goods = nullptr;
	const Int allCount = RebornGetGoods( &goods );
	Int shown[64];
	Int count = 0;
	Int i;
	for( i = 0; i < allCount && count < 64; ++i )
	{
		if( s_filter == GOODS_KIND_ALL || goods[i].kind == s_filter )
			shown[count++] = i;
	}

	const Real rowHeight = 82.0f;
	setList( LIST_GOODS, count, 4, x, 314, width, rowHeight * 4 );
	if( count == 0 )
		drawText( getText( TEXT_NOTHING_HERE ), x, 326, width, 24, 13.5f, FALSE, DIM );
	for( i = 0; i < s_lists[LIST_GOODS].visible && s_lists[LIST_GOODS].first + i < count; ++i )
	{
		const RebornGoodsOrder &order = goods[shown[s_lists[LIST_GOODS].first + i]];
		const Real y = 314.0f + i * rowHeight;
		const Bool mine = order.playerIndex == me;
		drawPicture( getGoodsImage( order.thing, order.kind ), x, y + 8, 96, 66, 5.0f );

		const UnicodeString label = mine ? getText( TEXT_TAKE_BACK ) : fillText( TEXT_TAKE, formatMoney( order.price ) );
		const Real bw = buttonWidth( label, 15.0f, FALSE, 112.0f );
		drawButton( x + width - bw, y + 22, bw, 38, label, UnicodeString::TheEmptyString, LOOK_PLAIN,
			s_canOrder && (mine || s_cash >= order.price), MKT_BUY_GOODS, order.id );

		const Real tw = width - 110.0f - bw - 12.0f;
		drawText( fitText( getThingName( order.thing ), 16.5f, TRUE, tw ), x + 110, y + 12, tw, 26, 16.5f, TRUE, BRIGHT );
		UnicodeString details = order.playerIndex == REBORN_GAME_SELLER ? getText( TEXT_REGULATED_ARMS ) : getPlayerName( order.playerIndex );
		details.concat( L"   " );
		details.concat( fillText( TEXT_DELIVERY, formatNumber( order.deliverySeconds ) ) );
		details.concat( L"   " );
		details.concat( fillText( TEXT_HEALTH, formatNumber( order.healthPercent ) ) );
		drawSquareDot( x + 110, y + 48, 9.0f, mine ? s_accent : getPlayerColor( order.playerIndex ) );
		drawText( fitText( details, 13.5f, FALSE, tw - 16 ), x + 125, y + 40, tw - 15, 24, 13.5f, FALSE, DIM );
		lineAcross( x, y + rowHeight - 1, width, LINE );
	}
	drawScrollArrows( x, 648, width, LIST_GOODS );
}

static void drawRequests()
{
	const Real columnX = DESIGN_WIDTH - COLUMN3_WIDTH;
	const Real x = columnX + 22.0f, width = COLUMN3_WIDTH - 44.0f;
	const Int me = s_player->getPlayerIndex();
	fill( columnX, HEADER_HEIGHT, COLUMN3_WIDTH, DESIGN_HEIGHT - HEADER_HEIGHT, SIDE );
	lineDown( columnX, HEADER_HEIGHT, DESIGN_HEIGHT - HEADER_HEIGHT, LINE );
	drawText( getText( TEXT_REQUESTS ), x, 96, width, 22, 15.0f, TRUE, BRIGHT );

	const RebornRequest *requests = nullptr;
	const Int count = RebornGetRequests( &requests );
	const Real rowHeight = 60.0f;
	setList( LIST_REQUESTS, count, 4, x, 126, width, rowHeight * 4 );
	drawScrollArrows( x, 96, width, LIST_REQUESTS );
	if( count == 0 )
		drawText( getText( TEXT_NO_REQUESTS ), x, 134, width, 24, 13.5f, FALSE, DIM );

	Int i;
	for( i = 0; i < s_lists[LIST_REQUESTS].visible && s_lists[LIST_REQUESTS].first + i < count; ++i )
	{
		const RebornRequest &request = requests[s_lists[LIST_REQUESTS].first + i];
		const Real y = 126.0f + i * rowHeight;
		const Bool mine = request.playerIndex == me;
		const UnicodeString label = getText( mine ? TEXT_TAKE_BACK : TEXT_DELIVER );
		const Real bw = buttonWidth( label, 15.0f, FALSE, 70.0f );
		drawButton( x + width - bw, y + 11, bw, 36, label, UnicodeString::TheEmptyString, LOOK_PLAIN,
			s_canOrder && (mine || findDeliverable( request.kind ) != nullptr), MKT_FILL_REQUEST, request.id );

		const Real tw = width - bw - 12.0f;
		drawSquareDot( x, y + 15, 9.0f, mine ? s_accent : getPlayerColor( request.playerIndex ) );
		drawText( getText( getKindText( request.kind ) ), x + 16, y + 6, tw - 16, 22, 15.0f, TRUE, BRIGHT );
		drawText( fitText( fillText( TEXT_UP_TO, mine ? getText( TEXT_YOUR_REQUEST ) : getPlayerName( request.playerIndex ), formatMoney( request.price ) ),
			13.5f, FALSE, tw ), x, y + 30, tw, 20, 13.5f, FALSE, DIM );
		lineAcross( x, y + rowHeight - 1, width, LINE );
	}

	// own sale or request
	lineAcross( x, 420, width, LINE );
	const MarketText modes[2] = { TEXT_I_SELL, TEXT_I_REQUEST };
	drawChoice( x, 432, width, 38, modes, 2, s_armsSelling ? 0 : 1, MKT_ARMS_MODE );

	if( s_armsSelling )
	{
		// keep the choice valid
		Int chosen = -1;
		for( i = 0; i < s_stockCount; ++i )
		{
			if( s_stock[i].thing == s_pick )
				chosen = i;
		}
		if( chosen < 0 && s_stockCount > 0 )
		{
			chosen = 0;
			s_pick = s_stock[0].thing;
			s_armsPrice = s_stock[0].basePrice;
		}

		const Real pickWidth = (width - 21.0f) / 4.0f;
		setList( LIST_STOCK, s_stockCount, 4, x, 482, width, 88 );
		if( s_stockCount == 0 )
			drawText( getText( TEXT_NOTHING_TO_SELL ), x, 500, width, 24, 13.5f, FALSE, DIM );
		for( i = 0; i < 4 && s_lists[LIST_STOCK].first + i < s_stockCount; ++i )
		{
			const Int index = s_lists[LIST_STOCK].first + i;
			const RebornStockItem &item = s_stock[index];
			const Real px = x + i * (pickWidth + 7.0f);
			const IRegion2D area = toScreen( px, 482, pickWidth, 88 );
			const Bool hot = addHit( area, MKT_PICK, index, item.count > 0 );
			const Bool picked = index == chosen;
			roundPixels( area, 5.0f, picked ? fade( s_accent, 0.17f ) : (Color)0xB30A0E13, picked || hot ? s_accent : LINE2 );
			const IRegion2D picture = toScreen( px + 1, 483, pickWidth - 2, 46 );
			drawPicturePixels( getGoodsImage( item.thing, item.kind ), picture, item.count > 0 ? (Color)0xFFFFFFFF : (Color)0x66FFFFFF );
			drawText( fitText( getThingName( item.thing ), 12.5f, FALSE, pickWidth - 6 ), px, 531, pickWidth, 18, 12.5f, FALSE, BRIGHT, ALIGN_MIDDLE );
			drawText( formatNumber( item.count ), px, 549, pickWidth, 18, 12.5f, TRUE, BRIGHT, ALIGN_MIDDLE );
		}

		drawText( getText( TEXT_PRICE ), x, 580, width, 34, 13.5f, FALSE, DIM );
		if( s_stockCount > 4 )
			drawScrollArrows( x, 586, width - 160, LIST_STOCK );
		drawStepper( x + width - 150, 580, 150, formatNumber( s_armsPrice ), MKT_ARMS_PRICE );

		const RebornStockItem *item = chosen >= 0 ? &s_stock[chosen] : nullptr;
		const Bool hasHauler = item && s_view.haulersFree[item->hauler] > 0;
		drawButton( x, 626, width, 40, getText( item && !hasHauler ? TEXT_NO_TRANSPORTER : TEXT_PUT_UP ), UnicodeString::TheEmptyString, LOOK_GO,
			s_canOrder && item && item->count > 0 && hasHauler, MKT_PUT_UP, 0 );
	}
	else
	{
		const Real kindWidth = (width - 14.0f) / 3.0f;
		for( i = 0; i < REBORN_GOODS_KIND_COUNT; ++i )
		{
			const Real kx = x + (i % 3) * (kindWidth + 7.0f);
			const Real ky = 482.0f + (i / 3) * 43.0f;
			const IRegion2D area = toScreen( kx, ky, kindWidth, 36 );
			const Bool hot = addHit( area, MKT_KIND, i, TRUE );
			const Bool picked = i == s_requestKind;
			roundPixels( area, 5.0f, picked ? fade( s_accent, 0.17f ) : (Color)0xB30A0E13, picked || hot ? s_accent : LINE2 );
			drawText( fitText( getText( getKindText( i ) ), 14.0f, picked, kindWidth - 6 ), kx, ky, kindWidth, 36, 14.0f, picked, BRIGHT, ALIGN_MIDDLE );
		}
		drawText( getText( TEXT_HIGHEST_PRICE ), x, 580, width, 34, 13.5f, FALSE, DIM );
		drawStepper( x + width - 150, 580, 150, formatNumber( s_requestPrice ), MKT_ARMS_PRICE );
		drawButton( x, 626, width, 40, getText( TEXT_PLACE_REQUEST ), UnicodeString::TheEmptyString, LOOK_GO,
			s_canOrder && s_cash >= s_requestPrice, MKT_PLACE_REQUEST, 0 );
	}
}

static void drawArmsTab()
{
	drawTrips();
	drawGoods();
	drawRequests();
	lineDown( COLUMN1_WIDTH, HEADER_HEIGHT, DESIGN_HEIGHT - HEADER_HEIGHT, LINE );
}

//-------------------------------------------------------------------------------------------------
// URANIUM
//-------------------------------------------------------------------------------------------------

static void drawUraniumStore()
{
	const Real x = 22.0f, width = 248.0f;
	fill( 0, HEADER_HEIGHT, COLUMN1_WIDTH, DESIGN_HEIGHT - HEADER_HEIGHT, SIDE );
	drawText( getText( TEXT_URANIUM_STORE ), x, 96, width, 22, 15.0f, TRUE, BRIGHT );

	const Int capacity = std::max( 1, s_view.uraniumCapacity );
	const Int cans = std::max( 1, std::min( 6, capacity / 200 ) );
	const Real canWidth = std::min( 56.0f, (width - 8.0f * (cans - 1)) / cans );
	Int i;
	for( i = 0; i < cans; ++i )
	{
		const Int each = capacity / cans;
		const Real part = (Real)(s_view.uranium - i * each) / each;
		drawCan( toScreen( x + i * (canWidth + 8.0f), 128, canWidth, 150 ), std::max( 0.0f, std::min( part, 1.0f ) ) );
	}

	const Real numberWidth = drawText( formatNumber( s_view.uranium ), x, 288, width, 42, 34.0f, TRUE, BRIGHT );
	drawText( fillText( TEXT_OF_UNITS, formatNumber( s_view.uraniumCapacity ) ), x + numberWidth + 8, 300, width - numberWidth - 8, 28, 15.0f, FALSE, DIM );

	const Int need = s_view.silosCounting * 200;
	const Int income = s_view.minesOwned * 200;
	UnicodeString state;
	Color mark = GOOD;
	if( s_view.silosCounting == 0 )
	{
		state = getText( TEXT_BOMB_NONE );
		mark = LINE2;
	}
	else if( s_view.silosStopped > 0 )
	{
		state = getText( s_player->getEnergy()->hasSufficientPower() ? TEXT_BOMB_STOPPED : TEXT_BOMB_NO_POWER );
		mark = BAD;
	}
	else if( s_view.siloDaysLeft == 0 )
	{
		state = getText( TEXT_BOMB_READY );
	}
	else if( income < need && s_view.uranium + (income - need) * std::max( 0, s_view.siloDaysLeft - 1 ) < need )
	{
		state = getText( TEXT_BOMB_LOW );
		mark = OIL;
	}
	else
	{
		state = fillText( TEXT_BOMB_READY_IN, formatNumber( s_view.siloDaysLeft ) );
	}
	roundBox( x, 340, width, 48, 4.0f, (Color)0x99080B10, LINE );
	fill( x, 340, 3, 48, mark );
	drawText( fitText( state, 15.0f, FALSE, width - 26 ), x + 14, 340, width - 22, 48, 15.0f, FALSE, BRIGHT );

	FlowRow rows[3];
	Int count = 0;
	if( income > 0 )
	{
		rows[count].label = fillText( TEXT_N_MINES, formatNumber( s_view.minesOwned ) );
		rows[count].value = formatSigned( income );
		rows[count++].color = GOOD;
	}
	if( need > 0 )
	{
		rows[count].label = fillText( TEXT_N_BOMBS, formatNumber( s_view.silosCounting ) );
		rows[count].value = formatSigned( -need );
		rows[count++].color = BAD;
	}
	rows[count].label = getText( TEXT_TOTAL );
	rows[count].value = formatSigned( income - need );
	rows[count++].color = getSignColor( income - need );
	drawFlowRows( rows, count, x, 404, width, 404 + 24 + 27 * count + 14 );

	drawParagraph( getText( TEXT_URANIUM_RULE ), x, 404 + 24 + 27 * count + 22, width, 13.0f, DIM, 19.0f );
}

static void drawAuction()
{
	const Real x = COLUMN1_WIDTH + 22.0f;
	const Real width = DESIGN_WIDTH - COLUMN1_WIDTH - COLUMN3_WIDTH - 44.0f;
	const Int me = s_player->getPlayerIndex();
	RebornAuctionView auction;
	RebornGetAuction( &auction );

	roundBox( x, 96, width, 264, 8.0f, (Color)0xBD0A0E13, LINE2 );
	{
		const IRegion2D area = toScreen( x + 1, 97, 140, 262 );
		fillPixels( area, (Color)0xFF15191E );
		const Image *can = findImage( "MarketCan" );
		if( can != nullptr )
			drawPicturePixels( can, area, (Color)0xFFFFFFFF );
		else
			drawCan( toScreen( x + 39, 140, 64, 176 ), 0.85f );	// without the picture: a drawn can like the ones in the store
	}
	const Real tx = x + 160.0f, tw = width - 180.0f;
	const Bool canEmbargo = s_view.canEmbargoUranium || RebornIsEmbargoOn( me, TRUE );
	if( canEmbargo )
		drawEmbargoButton( tx + tw - 170.0f, 108, 170, 58, TRUE );
	const Real titleWidth = canEmbargo ? tw - 180.0f : tw;
	drawText( getText( TEXT_OFFICE ), tx, 110, titleWidth, 20, 14.0f, FALSE, OIL );
	drawText( fitText( getText( TEXT_LOT ), 21.0f, TRUE, titleWidth ), tx, 130, titleWidth, 32, 21.0f, TRUE, BRIGHT );

	// clock
	const IRegion2D ring = toScreen( tx, 174, 92, 92 );
	const Real cx = (ring.lo.x + ring.hi.x) * 0.5f, cy = (ring.lo.y + ring.hi.y) * 0.5f;
	const Real part = auction.isOpen ? std::max( 0.0f, std::min( 1.0f, (30.0f * LOGICFRAMES_PER_SECOND - RebornDayFrame()) / (30.0f * LOGICFRAMES_PER_SECOND) ) ) : 0.0f;
	ellipseLinePixels( cx, cy, 40.0f * s_canvas.scale, 40.0f * s_canvas.scale, (Color)0x2EBCCCDC, 6.0f * s_canvas.scale );
	arcPixels( cx, cy, 40.0f * s_canvas.scale, part, 6.0f * s_canvas.scale, URANIUM );
	drawText( formatNumber( auction.isOpen ? auction.secondsLeft : 0 ), tx, 174, 92, 92, 30.0f, TRUE, BRIGHT, ALIGN_MIDDLE, TRUE );

	const Bool noBid = auction.bidder < 0;
	const Bool meTop = auction.bidder == me;
	drawText( getText( noBid ? TEXT_START_PRICE : TEXT_TOP_BID ), tx + 108, 178, tw - 108, 20, 13.0f, FALSE, DIM );
	drawText( formatMoney( noBid ? auction.minimumBid : auction.bid ), tx + 108, 196, tw - 108, 46, 36.0f, TRUE, BRIGHT );
	UnicodeString state;
	Color stateColor = OIL;
	const Bool blocked = s_view.uraniumEmbargoBy >= 0;
	if( blocked )
	{
		state = fillText( TEXT_EMBARGO_URANIUM_BY, getPlayerName( s_view.uraniumEmbargoBy ) );
		stateColor = BAD;
	}
	else if( auction.isOpen )
	{
		if( meTop ) { state = getText( TEXT_BID_MINE ); stateColor = GOOD; }
		else if( noBid ) { state = getText( TEXT_NO_BID ); stateColor = DIM; }
		else state = fillText( TEXT_BID_BY, getPlayerName( auction.bidder ) );
	}
	else
	{
		if( meTop ) { state = getText( TEXT_WON_MINE ); stateColor = GOOD; }
		else if( noBid ) { state = getText( TEXT_NO_WINNER ); stateColor = DIM; }
		else state = fillText( TEXT_WON_BY, getPlayerName( auction.bidder ) );
	}
	drawText( fitText( state, 15.0f, FALSE, tw - 108 ), tx + 108, 242, tw - 108, 22, 15.0f, FALSE, stateColor );

	if( auction.isOpen )
	{
		const Int raises[3] = { 0, 200, 600 };
		const Real bw = (tw - 18.0f) / 3.0f;
		for( Int bid = 0; bid < 3; ++bid )
		{
			const Int amount = auction.minimumBid + raises[bid];
			drawButton( tx + bid * (bw + 9.0f), 284, bw, 58, getText( TEXT_BID ), formatMoney( amount ), bid == 0 ? LOOK_GO : LOOK_PLAIN,
				s_canOrder && !meTop && !blocked && s_cash >= amount, MKT_BID, amount );
		}
	}
	else
	{
		drawParagraph( fillText( TEXT_NEXT_AUCTION, formatNumber( RebornDay() + 1 ), formatNumber( auction.secondsLeft ) ), tx, 290, tw, 15.0f, BRIGHT, 22.0f );
	}

	drawParagraph( getText( TEXT_AUCTION_RULE ), x, 370, width, 13.0f, DIM, 19.0f );

	// the last bids
	for( Int row = 0; row < 3 && row < auction.logCount; ++row )
	{
		const Real y = 414.0f + row * 30.0f;
		const Color color = row == 0 ? BRIGHT : DIM;
		drawText( getPlayerName( auction.logBidder[row] ), x, y, width - 140, 26, 14.0f, FALSE, color );
		drawText( formatMoney( auction.logBid[row] ), x + width - 140, y, 140, 26, 14.0f, FALSE, color, ALIGN_END );
		lineAcross( x, y + 28, width, LINE );
	}

	// final prices of the last days
	drawText( getText( TEXT_PAST_PRICES ), x, 516, width, 24, 15.0f, TRUE, BRIGHT );
	if( auction.historyCount == 0 )
	{
		drawText( getText( TEXT_NO_PAST ), x, 548, width, 24, 13.5f, FALSE, DIM );
		return;
	}
	const IRegion2D chart = toScreen( x, 548, width, 126 );
	const Real s = s_canvas.scale;
	Int top = 3000;
	Int i;
	for( i = 0; i < auction.historyCount; ++i )
		top = std::max( top, auction.history[i] );
	const Real step = (chart.hi.x - chart.lo.x) / (Real)REBORN_PRICE_HISTORY;
	const Real barWidth = step * 0.72f;
	const Real base = chart.hi.y - 20 * s;
	const Real room = base - chart.lo.y - 20 * s;
	const Int lastDay = auction.isOpen ? RebornDay() - 1 : RebornDay();
	const Display::SmoothFont smallText = getFont( 12.0f, FALSE, FALSE );
	for( i = 0; i < auction.historyCount; ++i )
	{
		const Bool newest = i == auction.historyCount - 1;
		const Real left = chart.lo.x + i * step + (step - barWidth) * 0.5f;
		const Real height = room * auction.history[i] / (Real)top;
		IRegion2D bar;
		bar.lo.x = (Int)left; bar.hi.x = (Int)(left + barWidth);
		bar.lo.y = (Int)(base - height); bar.hi.y = (Int)base;
		roundPixels( bar, 2.0f, newest ? URANIUM : (Color)0x61CFE04A, 0 );

		Int w, h;
		const UnicodeString value = formatNumber( auction.history[i] );
		TheDisplay->getSmoothTextSize( value, smallText, &w, &h );
		TheDisplay->drawSmoothText( value, smallText, (Int)(left + barWidth * 0.5f) - w / 2, bar.lo.y - h - (Int)(2 * s), newest ? BRIGHT : DIM );
		const UnicodeString dayText = formatNumber( std::max( 1, lastDay - (auction.historyCount - 1 - i) ) );
		TheDisplay->getSmoothTextSize( dayText, smallText, &w, &h );
		TheDisplay->drawSmoothText( dayText, smallText, (Int)(left + barWidth * 0.5f) - w / 2, (Int)(base + 3 * s), DIM );
	}
}

static void drawMinesMap( Real x, Real y, Real width, Real height )
{
	const IRegion2D area = toScreen( x, y, width, height );
	roundPixels( area, 7.0f, (Color)0xFF12181C, 0 );

	IRegion2D inner = area;
	inner.lo.x += 1; inner.lo.y += 1; inner.hi.x -= 1; inner.hi.y -= 1;
	IRegion2D place;
	const Bool hasTerrain = TheRadar && TheRadar->drawTerrain( inner.lo.x, inner.lo.y, inner.hi.x - inner.lo.x, inner.hi.y - inner.lo.y, (Color)0xFF7E8890, &place );
	if( hasTerrain )
		fillPixels( place, (Color)0x4D0A0D12 );
	else
		place = inner;
	roundPixels( area, 7.0f, 0, LINE2 );

	const Real s = s_canvas.scale;
	Real points[REBORN_MINE_COUNT + 1][2];
	Int i;
	for( i = 0; i <= REBORN_MINE_COUNT; ++i )
	{
		// without a position: the middle of each quarter, and the middle
		Real u = i == REBORN_MINE_COUNT ? 0.5f : (i % 2 ? 0.78f : 0.22f);
		Real v = i == REBORN_MINE_COUNT ? 0.5f : (i < 2 ? 0.24f : 0.76f);
		Coord3D world;
		Int owner = -1;
		const Bool known = i == REBORN_MINE_COUNT ? RebornWellPosition( &world, &owner ) : RebornMinePosition( i, &world );
		ICoord2D cell;
		if( hasTerrain && known && TheRadar->worldToRadar( &world, &cell ) )
		{
			u = (cell.x + 0.5f) / RADAR_CELL_WIDTH;
			v = 1.0f - (cell.y + 0.5f) / RADAR_CELL_HEIGHT;
		}
		points[i][0] = place.lo.x + u * (place.hi.x - place.lo.x);
		points[i][1] = place.lo.y + v * (place.hi.y - place.lo.y);
	}

	for( i = 0; i < REBORN_MINE_COUNT; ++i )
	{
		Display::SmoothPoint line[2];
		line[0].x = points[i][0]; line[0].y = points[i][1];
		line[1].x = points[REBORN_MINE_COUNT][0]; line[1].y = points[REBORN_MINE_COUNT][1];
		line[0].color = line[1].color = (Color)0x29BCCCDC;
		TheDisplay->drawSmoothLine( line, 2, 1.0f );
	}

	// the oil well in the middle
	{
		Coord3D world;
		Int owner = -1;
		RebornWellPosition( &world, &owner );
		const Real half = 11.0f * s;
		IRegion2D well;
		well.lo.x = (Int)(points[REBORN_MINE_COUNT][0] - half); well.hi.x = (Int)(points[REBORN_MINE_COUNT][0] + half);
		well.lo.y = (Int)(points[REBORN_MINE_COUNT][1] - half); well.hi.y = (Int)(points[REBORN_MINE_COUNT][1] + half);
		roundPixels( well, 4.0f, (Color)0xFF0F1418, owner >= 0 ? getPlayerColor( owner ) : OIL );
		drawDropPixels( points[REBORN_MINE_COUNT][0], points[REBORN_MINE_COUNT][1], 13.0f * s, OIL );
	}

	for( i = 0; i < REBORN_MINE_COUNT; ++i )
	{
		const Int owner = RebornMineOwner( i );
		const Color color = owner >= 0 ? getPlayerColor( owner ) : (Color)0xFF75808C;
		ellipsePixels( points[i][0], points[i][1], 18.5f * s, 18.5f * s, color );
		ellipsePixels( points[i][0], points[i][1], 15.5f * s, 15.5f * s, (Color)0xFF0F1418 );
		drawTrefoilPixels( points[i][0], points[i][1], 11.3f * s, URANIUM );
	}
}

static void drawMines()
{
	const Real columnX = DESIGN_WIDTH - COLUMN3_WIDTH;
	const Real x = columnX + 22.0f, width = COLUMN3_WIDTH - 44.0f;
	fill( columnX, HEADER_HEIGHT, COLUMN3_WIDTH, DESIGN_HEIGHT - HEADER_HEIGHT, SIDE );
	lineDown( columnX, HEADER_HEIGHT, DESIGN_HEIGHT - HEADER_HEIGHT, LINE );
	drawText( getText( TEXT_FOUR_MINES ), x, 96, width, 22, 15.0f, TRUE, BRIGHT );
	drawMinesMap( x, 126, width, 214 );

	static const MarketText directions[REBORN_MINE_COUNT] = { TEXT_NORTH_WEST, TEXT_NORTH_EAST, TEXT_SOUTH_WEST, TEXT_SOUTH_EAST };
	Real y = 350.0f;
	for( Int mine = 0; mine <= REBORN_MINE_COUNT; ++mine )
	{
		Int owner = -1;
		UnicodeString place;
		UnicodeString amount;
		if( mine < REBORN_MINE_COUNT )
		{
			owner = RebornMineOwner( mine );
			place = getText( directions[mine] );
			amount = fillText( TEXT_A_DAY, formatNumber( 200 ) );
		}
		else
		{
			Coord3D world;
			if( !RebornWellPosition( &world, &owner ) )
				break;
			place = getText( TEXT_OIL_WELL );
			amount = fillText( TEXT_A_DAY, formatNumber( 200 ) );
		}
		const IRegion2D dot = toScreen( x, y + 13, 12, 12 );
		const Real r = (dot.hi.x - dot.lo.x) * 0.5f;
		if( mine < REBORN_MINE_COUNT )
			ellipsePixels( dot.lo.x + r, dot.lo.y + r, r, r, owner >= 0 ? getPlayerColor( owner ) : (Color)0xFF75808C );
		else
			roundPixels( dot, 2.0f, owner >= 0 ? getPlayerColor( owner ) : (Color)0xFF75808C, 0 );
		const Real placeWidth = drawText( place, x + 22, y, width - 110, 38, 14.5f, TRUE, BRIGHT );
		UnicodeString who( s_persian ? L"\x060C " : L", " );
		who.concat( getPlayerName( owner ) );
		drawText( fitText( who, 14.5f, FALSE, width - 110 - placeWidth ), x + 22 + placeWidth, y, width - 110 - placeWidth, 38, 14.5f, FALSE, BRIGHT );
		drawText( amount, x + width - 86, y, 86, 38, 13.5f, FALSE, DIM, ALIGN_END );
		lineAcross( x, y + 37, width, LINE );
		y += 38.0f;
	}
	drawParagraph( getText( TEXT_MINE_RULE ), x, y + 12, width, 13.0f, DIM, 19.0f );
}

static void drawUraniumTab()
{
	drawUraniumStore();
	drawAuction();
	drawMines();
	lineDown( COLUMN1_WIDTH, HEADER_HEIGHT, DESIGN_HEIGHT - HEADER_HEIGHT, LINE );
}

//-------------------------------------------------------------------------------------------------
// THE STRIP AT THE TOP
//-------------------------------------------------------------------------------------------------

enum StripItem
{
	ITEM_BARRELS,
	ITEM_POWER,
	ITEM_URANIUM,
	ITEM_DAY,
	ITEM_MARKET,

	ITEM_COUNT
};

struct StripLayout
{
	Int items[ITEM_COUNT];
	Real widths[ITEM_COUNT];
	Int count;
	Real width;
	Real scale;
};

static StripLayout s_strip;

static NameKeyType getWindowId( Bool strip )
{
	static const NameKeyType marketId = NAMEKEY( "MarketWindow:Window" );
	static const NameKeyType stripId = NAMEKEY( "MarketWindow:Strip" );
	return strip ? stripId : marketId;
}

static GameWindow *findWindow( Bool strip )
{
	return TheWindowManager ? TheWindowManager->winGetWindowFromId( nullptr, getWindowId( strip ) ) : nullptr;
}

static Bool isOilOut()
{
	return s_view.role != REBORN_ROLE_NONE && s_view.plants > 0 && s_view.plantsDry >= s_view.plants;
}

static Bool isBlinkOn()
{
	return (timeGetTime() / 500) % 2 == 0;
}

static UnicodeString getPowerText( Bool *isNumber )
{
	*isNumber = FALSE;
	if( s_view.plants == 0 )
		return getText( TEXT_HUD_NO_PLANT );
	const Int net = getOilInflow() - s_view.dayBurn;
	if( net >= 0 )
		return getText( TEXT_HUD_SAFE );
	*isNumber = TRUE;
	return formatTenths( s_view.barrels * 10 / -net );
}

/** widths of the items, in design pixels of the strip */
static void layoutStrip()
{
	s_strip.count = 0;
	s_strip.width = 0.0f;
	if( s_view.role != REBORN_ROLE_NONE && RebornIsSystemOn( REBORN_SYSTEM_OIL ) )	// GeneralsReborn @feature hajiabbasi 15/12/2026 only what the INI block leaves on
	{
		s_strip.items[s_strip.count++] = ITEM_BARRELS;
		s_strip.items[s_strip.count++] = ITEM_POWER;
	}
	if( RebornIsSystemOn( REBORN_SYSTEM_URANIUM ) )
		s_strip.items[s_strip.count++] = ITEM_URANIUM;
	s_strip.items[s_strip.count++] = ITEM_DAY;
	if( isMarketOn() )
		s_strip.items[s_strip.count++] = ITEM_MARKET;

	for( Int i = 0; i < s_strip.count; ++i )
	{
		Real w = 28.0f;
		switch( s_strip.items[i] )
		{
			case ITEM_BARRELS:
				w += 18.0f + 8.0f + textWidth( formatNumber( s_view.barrels ), 17.0f, TRUE ) + 6.0f + textWidth( getText( TEXT_BARRELS ), 13.0f, FALSE );
				break;
			case ITEM_POWER:
			{
				Bool isNumber;
				const UnicodeString text = getPowerText( &isNumber );
				w += textWidth( text, isNumber ? 16.0f : 13.0f, isNumber );
				if( isNumber )
					w += 6.0f + textWidth( getText( TEXT_HUD_DAYS ), 13.0f, FALSE );
				break;
			}
			case ITEM_URANIUM:
				w += 18.0f + 8.0f + textWidth( formatNumber( s_view.uranium ), 17.0f, TRUE );
				break;
			case ITEM_DAY:
				w += 22.0f + 8.0f + textWidth( getText( TEXT_DAY ), 13.0f, FALSE ) + 6.0f + textWidth( formatNumber( RebornDay() ), 17.0f, TRUE );
				break;
			case ITEM_MARKET:
				w += 8.0f + textWidth( getText( TEXT_TITLE ), 15.0f, TRUE ) + 8.0f + textWidth( UnicodeString( L"F10" ), 11.0f, FALSE );
				break;
		}
		s_strip.widths[i] = w;
		s_strip.width += w;
	}
}

static void drawStripWarnings( Real top )
{
	UnicodeString lines[4];
	Color colors[4];
	Bool blinks[4];
	Int count = 0;
	const Bool oilOn = RebornIsSystemOn( REBORN_SYSTEM_OIL );	// GeneralsReborn @feature hajiabbasi 15/12/2026 only for systems that are on

	if( oilOn && isOilOut() )
	{
		lines[count] = getText( TEXT_OIL_OUT ); colors[count] = BAD; blinks[count++] = TRUE;
	}
	else if( oilOn && s_view.role != REBORN_ROLE_NONE && s_view.plantsDry > 0 )
	{
		lines[count] = fillText( TEXT_OIL_SOME_OUT, formatNumber( s_view.plantsDry ) ); colors[count] = BAD; blinks[count++] = FALSE;
	}
	if( RebornIsSystemOn( REBORN_SYSTEM_URANIUM ) && s_view.silosStopped > 0 )
	{
		lines[count] = getText( s_player->getEnergy()->hasSufficientPower() ? TEXT_BOMB_STOPPED : TEXT_BOMB_NO_POWER );
		colors[count] = BAD; blinks[count++] = TRUE;
	}
	if( s_view.oilEmbargoBy >= 0 )
	{
		lines[count] = fillText( TEXT_EMBARGO_OIL_BY, getPlayerName( s_view.oilEmbargoBy ) ); colors[count] = OIL; blinks[count++] = FALSE;
	}
	if( s_view.uraniumEmbargoBy >= 0 && count < 4 )
	{
		lines[count] = fillText( TEXT_EMBARGO_URANIUM_BY, getPlayerName( s_view.uraniumEmbargoBy ) ); colors[count] = OIL; blinks[count++] = FALSE;
	}

	for( Int i = 0; i < count; ++i )
	{
		const Real width = textWidth( lines[i], 14.0f, FALSE ) + 26.0f;
		// the warnings end where the strip ends, at the side of the screen
		const Real x = s_persian ? 0.0f : s_canvas.width - width;
		const Real y = top + i * 32.0f;
		const Real alpha = blinks[i] && !isBlinkOn() ? 0.55f : 1.0f;
		roundBox( x, y, width, 28, 5.0f, (Color)0xE00C1016, fade( colors[i], 0.55f * alpha ) );
		fill( x, y, 3, 28, fade( colors[i], alpha ) );
		drawText( lines[i], x + 13, y, width - 20, 28, 14.0f, FALSE, fade( BRIGHT, alpha ) );
	}
}

static void drawStrip( GameWindow *window, WinInstanceData *instData )
{
	if( !isAvailable() || !readView() || s_strip.count == 0 )
		return;

	Int left, top;
	window->winGetScreenPosition( &left, &top );
	s_canvas.left = left;
	s_canvas.top = top;
	s_canvas.scale = s_strip.scale;
	s_canvas.width = s_strip.width;
	s_canvas.mirror = s_persian;
	s_stripHitCount = 0;

	TheDisplay->beginBatch();
	roundBox( 0, 0, s_strip.width, STRIP_HEIGHT, 6.0f, (Color)0xD10C1016, LINE );

	Real x = 0.0f;
	for( Int i = 0; i < s_strip.count; ++i )
	{
		const Real w = s_strip.widths[i];
		Real at = x + 14.0f;
		if( i > 0 && s_strip.items[i] != ITEM_MARKET )
			lineDown( x, 0, STRIP_HEIGHT, LINE );

		switch( s_strip.items[i] )
		{
			case ITEM_BARRELS:
			{
				const IRegion2D icon = toScreen( at, 7, 18, 22 );
				const Image *barrel = findImage( "MarketBarrel" );
				if( barrel )
					drawPicturePixels( barrel, icon, (Color)0xFFFFFFFF );
				else
					drawBarrelPixels( (Real)icon.lo.x, (Real)icon.lo.y, (Real)(icon.hi.x - icon.lo.x), (Real)(icon.hi.y - icon.lo.y), 1.0f );
				at += 26.0f;
				const Bool out = isOilOut() || s_view.barrels == 0;
				const Color color = out ? fade( BAD, isBlinkOn() ? 1.0f : 0.45f ) : BRIGHT;
				at += drawText( formatNumber( s_view.barrels ), at, 0, 200, STRIP_HEIGHT, 17.0f, TRUE, color ) + 6.0f;
				drawText( getText( TEXT_BARRELS ), at, 0, 200, STRIP_HEIGHT, 13.0f, FALSE, DIM );
				break;
			}
			case ITEM_POWER:
			{
				Bool isNumber;
				const UnicodeString text = getPowerText( &isNumber );
				if( isNumber )
				{
					const Int net = getOilInflow() - s_view.dayBurn;
					const Int tenths = s_view.barrels * 10 / -net;
					at += drawText( text, at, 0, 200, STRIP_HEIGHT, 16.0f, TRUE, tenths < 10 ? BAD : tenths < 30 ? OIL : BRIGHT ) + 6.0f;
					drawText( getText( TEXT_HUD_DAYS ), at, 0, 200, STRIP_HEIGHT, 13.0f, FALSE, DIM );
				}
				else
				{
					drawText( text, at, 0, 200, STRIP_HEIGHT, 13.0f, FALSE, DIM );
				}
				break;
			}
			case ITEM_URANIUM:
			{
				const IRegion2D icon = toScreen( at, 9, 18, 18 );
				drawTrefoilPixels( (icon.lo.x + icon.hi.x) * 0.5f, (icon.lo.y + icon.hi.y) * 0.5f, (icon.hi.x - icon.lo.x) * 0.5f, URANIUM );
				at += 26.0f;
				const Bool short_ = s_view.silosStopped > 0;
				drawText( formatNumber( s_view.uranium ), at, 0, 200, STRIP_HEIGHT, 17.0f, TRUE, short_ ? fade( BAD, isBlinkOn() ? 1.0f : 0.45f ) : BRIGHT );
				break;
			}
			case ITEM_DAY:
			{
				const IRegion2D icon = toScreen( at, 7, 22, 22 );
				const Real part = (Real)RebornDayFrame() / std::max( 1, RebornDayFrames() );
				drawDayRing( (icon.lo.x + icon.hi.x) * 0.5f, (icon.lo.y + icon.hi.y) * 0.5f, 9.0f * s_canvas.scale, part, OIL );
				at += 30.0f;
				at += drawText( getText( TEXT_DAY ), at, 0, 200, STRIP_HEIGHT, 13.0f, FALSE, DIM ) + 6.0f;
				drawText( formatNumber( RebornDay() ), at, 0, 200, STRIP_HEIGHT, 17.0f, TRUE, BRIGHT );
				break;
			}
			case ITEM_MARKET:
			{
				const IRegion2D area = toScreen( x, 0, w, STRIP_HEIGHT );
				const Bool hot = isMouseIn( toScreen( 0, 0, s_strip.width, STRIP_HEIGHT ) );
				IRegion2D inner = area;
				inner.lo.y += 1; inner.hi.y -= 1;
				if( s_persian ) inner.lo.x += 1; else inner.hi.x -= 1;
				fillPixels( inner, hot || s_isOpen ? s_accent : fade( s_accent, 0.17f ) );
				at += 4.0f;
				at += drawText( getText( TEXT_TITLE ), at, 0, 200, STRIP_HEIGHT, 15.0f, TRUE, hot || s_isOpen ? DARK_TEXT : BRIGHT ) + 8.0f;
				drawText( UnicodeString( L"F10" ), at, 0, 60, STRIP_HEIGHT, 11.0f, FALSE, hot || s_isOpen ? fade( DARK_TEXT, 0.7f ) : DIM, ALIGN_START, TRUE );
				break;
			}
		}
		x += w;
	}
	roundBox( 0, 0, s_strip.width, STRIP_HEIGHT, 6.0f, 0, LINE );

	// the whole strip opens the market
	if( s_stripHitCount < (Int)ARRAY_SIZE( s_stripHits ) )
	{
		s_stripHits[s_stripHitCount].area = toScreen( 0, 0, s_strip.width, STRIP_HEIGHT );
		s_stripHits[s_stripHitCount].action = MKT_OPEN;
		s_stripHits[s_stripHitCount].value = 0;
		++s_stripHitCount;
	}

	drawStripWarnings( STRIP_HEIGHT + 6.0f );
	TheDisplay->endBatch();
}

//-------------------------------------------------------------------------------------------------
// THE WINDOW
//-------------------------------------------------------------------------------------------------

static Real getMarketScale()
{
	const Real screenW = (Real)TheDisplay->getWidth();
	const Real screenH = (Real)TheDisplay->getHeight();
	const Real fit = std::min( (screenW - 16.0f) / DESIGN_WIDTH, (screenH - 16.0f) / DESIGN_HEIGHT );
	const Real aboveBar = std::min( (screenW - 16.0f) / DESIGN_WIDTH, (screenH * 0.70f - 12.0f) / DESIGN_HEIGHT );
	return std::max( 0.5f, std::min( 1.6f, std::max( aboveBar, std::min( fit, 0.86f ) ) ) );
}

static void drawWindowBack( const IRegion2D &area )
{
	const Real s = s_canvas.scale;
	Int i;

	// shadow
	for( i = 3; i >= 1; --i )
	{
		IRegion2D shadow = area;
		const Int grow = (Int)(i * 7 * s);
		shadow.lo.x -= grow; shadow.hi.x += grow; shadow.lo.y -= grow - (Int)(10 * s); shadow.hi.y += grow + (Int)(10 * s);
		roundPixels( shadow, 10.0f + i * 7.0f, GameMakeColor( 0, 0, 0, (UnsignedByte)(34 - i * 8) ), 0 );
	}
	roundPixels( area, 10.0f, (Color)0xFA0A0D12, 0 );

	// the picture, not in the round corners
	const Image *back = findImage( "MarketBack" );
	if( back )
	{
		const Int corner = toPixels( 10.0f );
		IRegion2D parts[3];
		parts[0] = area; parts[0].lo.x += corner; parts[0].hi.x -= corner;
		parts[1] = area; parts[1].hi.x = area.lo.x + corner; parts[1].lo.y += corner; parts[1].hi.y -= corner;
		parts[2] = area; parts[2].lo.x = area.hi.x - corner; parts[2].lo.y += corner; parts[2].hi.y -= corner;
		const Int boxW = area.hi.x - area.lo.x, boxH = area.hi.y - area.lo.y;
		const Real imageAspect = (Real)back->getImageWidth() / std::max( 1, back->getImageHeight() );
		IRegion2D place = area;
		if( imageAspect > (Real)boxW / boxH )
		{
			const Int width = (Int)(boxH * imageAspect);
			place.lo.x = area.lo.x - (width - boxW) / 2; place.hi.x = place.lo.x + width;
		}
		else
		{
			const Int height = (Int)(boxW / imageAspect);
			place.lo.y = area.lo.y - (height - boxH) / 2; place.hi.y = place.lo.y + height;
		}
		for( i = 0; i < 3; ++i )
		{
			TheDisplay->setClipRegion( &parts[i] );
			TheDisplay->drawImage( back, place.lo.x, place.lo.y, place.hi.x, place.hi.y, (Color)0x9EFFFFFF );
		}
		TheDisplay->enableClipping( FALSE );
	}

	// darker at the top, where the header is
	Display::SmoothPoint upper[2], lower[2];
	const Real split = area.lo.y + (area.hi.y - area.lo.y) * 0.22f;
	upper[0].x = lower[0].x = (Real)area.lo.x; upper[1].x = lower[1].x = (Real)area.hi.x;
	upper[0].y = upper[1].y = (Real)area.lo.y + 4.0f * s;
	lower[0].y = lower[1].y = split;
	upper[0].color = upper[1].color = (Color)0xCC06090D;
	lower[0].color = lower[1].color = (Color)0x5706090D;
	TheDisplay->drawSmoothBand( upper, lower, 2 );
	upper[0].y = upper[1].y = split;
	lower[0].y = lower[1].y = (Real)area.hi.y - 4.0f * s;
	upper[0].color = upper[1].color = (Color)0x5706090D;
	lower[0].color = lower[1].color = (Color)0x8C06090D;
	TheDisplay->drawSmoothBand( upper, lower, 2 );
}

static void drawMarket( GameWindow *window, WinInstanceData *instData )
{
	if( !isAvailable() || !readView() )
		return;

	Int left, top, width, height;
	window->winGetScreenPosition( &left, &top );
	window->winGetSize( &width, &height );
	s_canvas.left = left;
	s_canvas.top = top;
	s_canvas.scale = getMarketScale();
	s_canvas.width = DESIGN_WIDTH;
	s_canvas.mirror = s_persian;
	s_hitCount = 0;

	IRegion2D area;
	area.lo.x = left; area.lo.y = top;
	area.hi.x = left + width; area.hi.y = top + height;

	TheDisplay->beginBatch();
	drawWindowBack( area );
	switch( s_tab )
	{
		case TAB_OIL: drawOilTab(); break;
		case TAB_ARMS: drawArmsTab(); break;
		default: drawUraniumTab(); break;
	}
	drawHeader();
	roundPixels( area, 10.0f, 0, LINE2 );
	TheDisplay->endBatch();
}

//-------------------------------------------------------------------------------------------------
// INPUT
//-------------------------------------------------------------------------------------------------

static void playClick()
{
	AudioEventRTS click( "GUIClick" );
	TheAudio->addAudioEvent( &click );
}

static void setSlider( Int mouseX )
{
	const Int width = std::max( 1, s_sliderArea.hi.x - s_sliderArea.lo.x );
	Real part = (Real)(mouseX - s_sliderArea.lo.x) / width;
	if( s_persian )
		part = 1.0f - part;
	part = std::max( 0.0f, std::min( part, 1.0f ) );
	s_oilAmount = (Int)(part * s_sliderMax / 20.0f + 0.5f) * 20;
}

static void scrollList( Int list, Int by )
{
	ListState &state = s_lists[list];
	state.first = std::max( 0, std::min( state.first + by, state.count - state.visible ) );
}

static void runAction( Int action, Int value )
{
	const Int me = s_player ? s_player->getPlayerIndex() : -1;
	const Bool order = s_canOrder && s_hasView;

	switch( action )
	{
		case MKT_CLOSE: s_isOpen = FALSE; break;
		case MKT_TAB: s_tab = (MarketTab)value; break;
		case MKT_LANGUAGE: setPersian( !s_persian ); break;
		case MKT_WEATHER: SetDayLookOn( !IsDayLookOn() ); break;
		case MKT_OPEN: ToggleMarketWindow(); break;
		case MKT_FILTER: s_filter = value; s_lists[LIST_GOODS].first = 0; break;
		case MKT_OIL_MODE:
			s_oilSelling = value == 0;
			s_oilAmount = std::min( 400, getOilAmountMaximum() );
			break;
		case MKT_ARMS_MODE: s_armsSelling = value == 0; break;
		case MKT_KIND: s_requestKind = value; break;
		case MKT_SCROLL: scrollList( value / 2, value % 2 ? s_lists[value / 2].visible : -s_lists[value / 2].visible ); break;
		case MKT_OIL_PRICE: s_oilCents = std::max( (Int)OIL_PRICE_STEP, std::min( getOilCents() + value * OIL_PRICE_STEP, 100000 ) ); break;
		case MKT_ARMS_PRICE:
			if( s_armsSelling )
				s_armsPrice = std::max( (Int)ARMS_PRICE_STEP, s_armsPrice + value * ARMS_PRICE_STEP );
			else
				s_requestPrice = std::max( (Int)ARMS_PRICE_STEP, s_requestPrice + value * ARMS_PRICE_STEP );
			break;
		case MKT_PICK:
			if( value >= 0 && value < s_stockCount )
			{
				s_pick = s_stock[value].thing;
				s_armsPrice = s_stock[value].basePrice;
			}
			break;

		// orders
		case MKT_LOT:
			if( order && s_view.oilEmbargoBy < 0 && value * 100 <= s_view.quotaLeft )
				RebornSendBuyOil( value * 100 );
			break;
		case MKT_AUTO_BUY: if( order ) RebornSendAutoBuy( !s_view.autoBuy ); break;
		case MKT_TAKE_OIL_ORDER: if( order ) RebornSendTakeOilOrder( value ); break;
		case MKT_SELL_TO_GAME: if( order && s_oilAmount > 0 ) RebornSendSellOil( s_oilAmount ); break;
		case MKT_OFFER_OIL: if( order && s_oilAmount > 0 ) RebornSendOilOrder( FALSE, s_oilAmount, getOilCents() ); break;
		case MKT_WANT_OIL: if( order && s_oilAmount > 0 ) RebornSendOilOrder( TRUE, s_oilAmount, getOilCents() ); break;
		case MKT_EMBARGO: if( order ) RebornSendEmbargo( value == 1, !RebornIsEmbargoOn( me, value == 1 ) ); break;
		case MKT_BID: if( order ) RebornSendBid( value ); break;
		case MKT_BUY_GOODS: if( order ) RebornSendBuyGoods( value ); break;
		case MKT_BUY_REGULATED: if( order ) RebornSendBuyRegulatedGoods(); break;
		case MKT_PUT_UP: if( order && s_pick ) RebornSendSellGoods( s_pick, s_armsPrice ); break;
		case MKT_PLACE_REQUEST: if( order ) RebornSendRequest( (RebornGoodsKind)s_requestKind, s_requestPrice ); break;
		case MKT_FILL_REQUEST:
			if( order )
			{
				const RebornRequest *requests = nullptr;
				const Int count = RebornGetRequests( &requests );
				for( Int i = 0; i < count; ++i )
				{
					if( requests[i].id != value )
						continue;
					if( requests[i].playerIndex == me )
						RebornSendFillRequest( value, nullptr );
					else
					{
						const RebornStockItem *item = findDeliverable( requests[i].kind );
						if( item )
							RebornSendFillRequest( value, item->thing );
					}
					break;
				}
			}
			break;
	}
}

static WindowMsgHandledType onInput( GameWindow *window, UnsignedInt msg, WindowMsgData mData1, WindowMsgData mData2, Bool strip )
{
	const Int x = LOLONGTOSHORT( mData1 );
	const Int y = HILONGTOSHORT( mData1 );
	const Hit *hits = strip ? s_stripHits : s_hits;
	const Int hitCount = strip ? s_stripHitCount : s_hitCount;

	switch( msg )
	{
		case GWM_LEFT_DOWN:
		{
			const Hit *hit = findHit( hits, hitCount, x, y );
			s_pressInStrip = strip;
			if( hit )
			{
				s_pressAction = hit->action;
				s_pressValue = hit->value;
				if( hit->action == MKT_SLIDER )
					setSlider( x );
			}
			else if( !strip )
			{
				Int left, top;
				window->winGetScreenPosition( &left, &top );
				if( y < top + toPixels( HEADER_HEIGHT ) )
				{
					s_isMoving = TRUE;
					s_moveStart.x = x - s_moveX;
					s_moveStart.y = y - s_moveY;
				}
			}
			return MSG_HANDLED;	// the click belongs to the window, not to the map under it
		}

		case GWM_LEFT_UP:
		{
			const Int action = s_pressAction, value = s_pressValue;
			s_pressAction = MKT_NONE;
			s_isMoving = FALSE;
			const Hit *hit = findHit( hits, hitCount, x, y );
			if( action != MKT_NONE && action != MKT_SLIDER && hit && hit->action == action && hit->value == value && s_pressInStrip == strip )
			{
				playClick();
				runAction( action, value );
			}
			return MSG_HANDLED;
		}

		case GWM_WHEEL_UP:
		case GWM_WHEEL_DOWN:
			if( !strip )
			{
				const ICoord2D mouse = TheMouse->getMouseStatus()->pos;
				for( Int list = 0; list < LIST_COUNT; ++list )
				{
					const IRegion2D &area = s_lists[list].area;
					if( mouse.x >= area.lo.x && mouse.x < area.hi.x && mouse.y >= area.lo.y && mouse.y < area.hi.y )
						scrollList( list, msg == GWM_WHEEL_UP ? -1 : 1 );
				}
			}
			return MSG_HANDLED;

		case GWM_LEFT_DRAG:
		case GWM_RIGHT_DOWN:
		case GWM_RIGHT_UP:
		case GWM_RIGHT_DRAG:
		case GWM_MIDDLE_DOWN:
		case GWM_MIDDLE_UP:
		case GWM_MIDDLE_DRAG:
			return MSG_HANDLED;

		default:
			return MSG_IGNORED;
	}
}

static WindowMsgHandledType marketInput( GameWindow *window, UnsignedInt msg, WindowMsgData mData1, WindowMsgData mData2 )
{
	return onInput( window, msg, mData1, mData2, FALSE );
}

static WindowMsgHandledType stripInput( GameWindow *window, UnsignedInt msg, WindowMsgData mData1, WindowMsgData mData2 )
{
	return onInput( window, msg, mData1, mData2, TRUE );
}

static WindowMsgHandledType windowSystem( GameWindow *window, UnsignedInt msg, WindowMsgData mData1, WindowMsgData mData2 )
{
	// never take the keyboard
	if( msg == GWM_INPUT_FOCUS )
	{
		if( mData1 == TRUE )
			*(Bool *)mData2 = FALSE;
		return MSG_HANDLED;
	}
	return MSG_IGNORED;
}

static GameWindow *makeWindow( Bool strip, Int width, Int height )
{
	GameWindow *window = TheWindowManager->winCreate( nullptr, WIN_STATUS_ENABLED | WIN_STATUS_NO_FOCUS, 0, 0, width, height, windowSystem );
	if( window == nullptr )
		return nullptr;
	window->winSetWindowId( getWindowId( strip ) );
	window->winSetInputFunc( strip ? stripInput : marketInput );
	window->winSetDrawFunc( strip ? drawStrip : drawMarket );
	return window;
}

static void placeWindow( GameWindow *window, Int x, Int y, Int width, Int height )
{
	Int oldX, oldY, oldWidth, oldHeight;
	window->winGetPosition( &oldX, &oldY );
	window->winGetSize( &oldWidth, &oldHeight );
	if( oldWidth != width || oldHeight != height )
		window->winSetSize( width, height );
	if( oldX != x || oldY != y )
		window->winSetPosition( x, y );
}

static void hideWindow( Bool strip )
{
	GameWindow *window = findWindow( strip );
	if( window && !window->winIsHidden() )
		window->winHide( TRUE );
}

static void updateStrip()
{
	if( !RebornIsUiPartOn( REBORN_UI_STATUS_STRIP ) )	// GeneralsReborn @feature hajiabbasi 15/12/2026 INI StatusStripEnabled = No
	{
		hideWindow( TRUE );
		return;
	}

	const Real screenH = (Real)TheDisplay->getHeight();
	s_strip.scale = std::max( 0.78f, std::min( 1.6f, screenH / 1080.0f ) );
	s_canvas.scale = s_strip.scale;
	layoutStrip();

	const Int width = (Int)(s_strip.width * s_strip.scale + 0.5f);
	const Int height = (Int)(STRIP_HEIGHT * s_strip.scale + 0.5f);
	const Int x = (Int)TheDisplay->getWidth() - width - (Int)(8 * s_strip.scale);
	const Int y = (Int)(30 * s_strip.scale);	// below the clock of the game

	GameWindow *window = findWindow( TRUE );
	if( window == nullptr )
		window = makeWindow( TRUE, width, height );
	if( window == nullptr )
		return;
	placeWindow( window, x, y, width, height );
	if( window->winIsHidden() )
		window->winHide( FALSE );
}

static void updateMarket()
{
	if( !isMarketOn() )	// GeneralsReborn @feature hajiabbasi 15/12/2026 INI MarketWindowEnabled = No, or no tab left
		s_isOpen = FALSE;
	GameWindow *window = findWindow( FALSE );
	if( !s_isOpen )
	{
		hideWindow( FALSE );
		s_isMoving = FALSE;
		return;
	}

	const Real scale = getMarketScale();
	const Int width = (Int)(DESIGN_WIDTH * scale + 0.5f);
	const Int height = (Int)(DESIGN_HEIGHT * scale + 0.5f);
	const Int screenW = (Int)TheDisplay->getWidth(), screenH = (Int)TheDisplay->getHeight();
	const Int freeHeight = (Int)(screenH * 0.70f);
	const Int baseX = (screenW - width) / 2;
	const Int baseY = height <= freeHeight ? (freeHeight - height) / 2 + (Int)(4 * scale) : (screenH - height) / 2;

	// moving with the header; the window stays on the screen
	if( s_isMoving )
	{
		if( window == nullptr || TheWindowManager->winGetGrabWindow() != window )
			s_isMoving = FALSE;
		else
		{
			const ICoord2D mouse = TheMouse->getMouseStatus()->pos;
			s_moveX = mouse.x - s_moveStart.x;
			s_moveY = mouse.y - s_moveStart.y;
		}
	}
	s_moveX = std::max( -baseX, std::min( s_moveX, screenW - width - baseX ) );
	s_moveY = std::max( -baseY, std::min( s_moveY, screenH - height - baseY ) );

	if( s_pressAction == MKT_SLIDER && !s_pressInStrip )
	{
		if( window == nullptr || TheWindowManager->winGetGrabWindow() != window )
			s_pressAction = MKT_NONE;
		else
			setSlider( TheMouse->getMouseStatus()->pos.x );
	}
	else if( s_pressAction != MKT_NONE && TheWindowManager->winGetGrabWindow() == nullptr )
	{
		s_pressAction = MKT_NONE;
	}

	if( window == nullptr )
	{
		window = makeWindow( FALSE, width, height );
		if( window == nullptr )
			return;
	}
	placeWindow( window, baseX + s_moveX, baseY + s_moveY, width, height );
	if( window->winIsHidden() )
	{
		window->winHide( FALSE );
		window->winBringToTop();
	}
}

void UpdateMarketWindow()
{
	readSettings();

	// a new game
	if( TheGameLogic && TheGameLogic->getFrame() < s_lastFrame )
		FreeMarketWindow();
	if( TheGameLogic )
		s_lastFrame = TheGameLogic->getFrame();

	if( !isAvailable() || !readView() )
	{
		hideWindow( TRUE );
		hideWindow( FALSE );
		s_pressAction = MKT_NONE;
		s_isMoving = FALSE;
		return;
	}

	updateStrip();
	updateMarket();
}

void ToggleMarketWindow()
{
	if( !isAvailable() || !readView() || !isMarketOn() )
		return;
	s_isOpen = !s_isOpen;
	s_pressAction = MKT_NONE;
	s_isMoving = FALSE;
}

Bool CloseMarketWindow()
{
	GameWindow *window = findWindow( FALSE );
	if( !s_isOpen || window == nullptr || window->winIsHidden() )
		return FALSE;
	s_isOpen = FALSE;
	s_pressAction = MKT_NONE;
	s_isMoving = FALSE;
	return TRUE;
}

void FreeMarketWindow()
{
	s_isOpen = FALSE;
	s_pressAction = MKT_NONE;
	s_isMoving = FALSE;
	s_pick = nullptr;
	s_lastQuota = -1;
	s_lastQuotaDay = -1;
	s_noteUntil = 0;
	s_oilCents = 0;
	s_hitCount = 0;
	s_stripHitCount = 0;
	s_lastFrame = 0;
	for( Int list = 0; list < LIST_COUNT; ++list )
		s_lists[list].first = 0;
	s_wraps.clear();
}
