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

// FILE: W3DDisplaySmooth.cpp /////////////////////////////////////////////////////////////////////
// GeneralsReborn @feature hajiabbasi 15/12/2026
// Shapes and text with smooth edges for windows that are drawn in code.
// Shapes: every edge gets a border of one pixel that runs out to nothing.
// Text: Windows draws the whole line at four times its size into a bitmap, which is then made smaller.
// So letters that have to join (Persian, Arabic) and lines that mix both directions come out right with
// every font, the text has any size and the engine needs no tables of letter forms.
///////////////////////////////////////////////////////////////////////////////////////////////////

// SYSTEM INCLUDES ////////////////////////////////////////////////////////////
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <map>
#include <vector>

// USER INCLUDES //////////////////////////////////////////////////////////////
#include "Common/AsciiString.h"
#include "Common/FileSystem.h"
#include "Common/GameMemory.h"
#include "Common/UnicodeString.h"
#include "Common/file.h"
#include "W3DDevice/GameClient/W3DDisplay.h"
#include "WW3D2/render2d.h"
#include "WW3D2/surfaceclass.h"
#include "WW3D2/texture.h"
#include "WW3D2/ww3dformat.h"

#include <Utility/algorithm_adapter.h>

///////////////////////////////////////////////////////////////////////////////////////////////////
// SHAPES /////////////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////////////////

enum
{
	SMOOTH_POINTS_MAX = 128,
	SMOOTH_BATCH_MAX = 9000,	///< points that are collected before they are drawn
};

//-------------------------------------------------------------------------------------------------
/** The colour list is a different vector class in the two games */
//-------------------------------------------------------------------------------------------------
template <class COLORS>
static void setLastColors( COLORS &colors, unsigned long colorB, unsigned long colorC )
{
	const int last = colors.Count() - 1;
	colors[last - 1] = colorB;
	colors[last] = colorC;
}

//-------------------------------------------------------------------------------------------------
static unsigned long scaleAlpha( Color color, Real factor )
{
	const unsigned long bits = (unsigned long)color;
	const unsigned long alpha = (unsigned long)((bits >> 24) * factor + 0.5f);
	return (bits & 0x00FFFFFF) | (alpha << 24);
}

//-------------------------------------------------------------------------------------------------
static void addTriangle( Render2DClass *render, const Vector2 &a, const Vector2 &b, const Vector2 &c,
												 unsigned long colorA, unsigned long colorB, unsigned long colorC )
{
	const Vector2 none( 0.0f, 0.0f );

	// Only one direction of turning is visible.
	const Real turn = (b.X - a.X) * (c.Y - a.Y) - (b.Y - a.Y) * (c.X - a.X);
	if( turn > 0.0f )
	{
		render->Add_Tri( a, c, b, none, none, none, colorA );
		const unsigned long swap = colorB;
		colorB = colorC;
		colorC = swap;
	}
	else
	{
		render->Add_Tri( a, b, c, none, none, none, colorA );
	}

	setLastColors( render->Get_Color_Array(), colorB, colorC );
}

//-------------------------------------------------------------------------------------------------
/** The points run round the area: first, second, third, fourth */
//-------------------------------------------------------------------------------------------------
static void addQuad( Render2DClass *render, const Vector2 &a, const Vector2 &b, const Vector2 &c, const Vector2 &d,
										 unsigned long colorA, unsigned long colorB, unsigned long colorC, unsigned long colorD )
{
	addTriangle( render, a, b, c, colorA, colorB, colorC );
	addTriangle( render, a, c, d, colorA, colorC, colorD );
}

//-------------------------------------------------------------------------------------------------
/** The unit vector that points to the side of the way from a to b. Equal points give nothing. */
//-------------------------------------------------------------------------------------------------
static Vector2 getSide( const Display::SmoothPoint &a, const Display::SmoothPoint &b )
{
	const Real x = b.x - a.x;
	const Real y = b.y - a.y;
	const Real length = (Real)sqrt( x * x + y * y );
	if( length < 0.0001f )
		return Vector2( 0.0f, 0.0f );
	return Vector2( y / length, -x / length );
}

//-------------------------------------------------------------------------------------------------
/** Where the corner between two sides goes when both sides move out by one pixel */
//-------------------------------------------------------------------------------------------------
static Vector2 joinSides( const Vector2 &a, const Vector2 &b )
{
	Vector2 sum( (a.X + b.X) * 0.5f, (a.Y + b.Y) * 0.5f );
	const Real length2 = sum.X * sum.X + sum.Y * sum.Y;
	if( length2 < 0.0001f )
		return sum;

	const Real scale = std::min( 1.0f / length2, 4.0f );	// sharp corners are cut
	sum.X *= scale;
	sum.Y *= scale;
	return sum;
}

//-------------------------------------------------------------------------------------------------
void W3DDisplay::beginSmoothShape()
{
	if( m_isBatching && m_2DRender->Get_Color_Array().Count() > SMOOTH_BATCH_MAX )
		onFlush();

	setup2DRenderState( nullptr, DRAW_IMAGE_ALPHA, FALSE );
}

//-------------------------------------------------------------------------------------------------
void W3DDisplay::drawSmoothShape( const SmoothPoint *points, Int count )
{
	if( count < 3 || count > SMOOTH_POINTS_MAX || m_2DRender == nullptr )
		return;

	Vector2 inner[SMOOTH_POINTS_MAX];
	Vector2 outer[SMOOTH_POINTS_MAX];
	Real area = 0.0f;
	Real middleX = 0.0f, middleY = 0.0f;
	UnsignedInt sum[4] = { 0, 0, 0, 0 };
	Int i;

	for( i = 0; i < count; ++i )
	{
		const SmoothPoint &point = points[i];
		const SmoothPoint &next = points[(i + 1) % count];
		area += point.x * next.y - next.x * point.y;
		middleX += point.x;
		middleY += point.y;
		for( Int part = 0; part < 4; ++part )
			sum[part] += ((UnsignedInt)point.color >> (part * 8)) & 0xFF;
	}

	const Vector2 middle( middleX / count, middleY / count );
	unsigned long middleColor = 0;
	for( i = 0; i < 4; ++i )
		middleColor |= (unsigned long)(sum[i] / count) << (i * 8);

	const Real half = area >= 0.0f ? 0.5f : -0.5f;
	for( i = 0; i < count; ++i )
	{
		const SmoothPoint &before = points[(i + count - 1) % count];
		const SmoothPoint &next = points[(i + 1) % count];
		const Vector2 out = joinSides( getSide( before, points[i] ), getSide( points[i], next ) );
		inner[i].Set( points[i].x - out.X * half, points[i].y - out.Y * half );
		outer[i].Set( points[i].x + out.X * half, points[i].y + out.Y * half );
	}

	beginSmoothShape();
	for( i = 0; i < count; ++i )
	{
		const Int next = (i + 1) % count;
		addTriangle( m_2DRender, middle, inner[i], inner[next], middleColor, points[i].color, points[next].color );
		addQuad( m_2DRender, inner[i], inner[next], outer[next], outer[i], points[i].color, points[next].color,
			scaleAlpha( points[next].color, 0.0f ), scaleAlpha( points[i].color, 0.0f ) );
	}

	if( !m_isBatching )
		m_2DRender->Render();
}

//-------------------------------------------------------------------------------------------------
void W3DDisplay::drawSmoothBand( const SmoothPoint *top, const SmoothPoint *bottom, Int count )
{
	if( count < 2 || m_2DRender == nullptr )
		return;

	beginSmoothShape();

	Vector2 last[4];
	unsigned long lastTop = 0, lastBottom = 0;

	for( Int i = 0; i < count; ++i )
	{
		Real x = top[i].x - bottom[i].x;
		Real y = top[i].y - bottom[i].y;
		const Real length = (Real)sqrt( x * x + y * y );
		Real strength = 1.0f;

		if( length < 0.0001f )
		{
			x = 0.0f;
			y = -1.0f;
			strength = 0.0f;
		}
		else
		{
			x /= length;
			y /= length;
			strength = std::min( length, 1.0f );
		}

		const Real in = std::min( length * 0.5f, 0.5f );
		Vector2 now[4];
		now[0].Set( top[i].x + x * 0.5f, top[i].y + y * 0.5f );
		now[1].Set( top[i].x - x * in, top[i].y - y * in );
		now[2].Set( bottom[i].x + x * in, bottom[i].y + y * in );
		now[3].Set( bottom[i].x - x * 0.5f, bottom[i].y - y * 0.5f );
		const unsigned long nowTop = scaleAlpha( top[i].color, strength );
		const unsigned long nowBottom = scaleAlpha( bottom[i].color, strength );

		if( i > 0 )
		{
			addQuad( m_2DRender, last[0], now[0], now[1], last[1], lastTop & 0x00FFFFFF, nowTop & 0x00FFFFFF, nowTop, lastTop );
			addQuad( m_2DRender, last[1], now[1], now[2], last[2], lastTop, nowTop, nowBottom, lastBottom );
			addQuad( m_2DRender, last[2], now[2], now[3], last[3], lastBottom, nowBottom, nowBottom & 0x00FFFFFF, lastBottom & 0x00FFFFFF );
		}

		for( Int j = 0; j < 4; ++j )
			last[j] = now[j];
		lastTop = nowTop;
		lastBottom = nowBottom;
	}

	if( !m_isBatching )
		m_2DRender->Render();
}

//-------------------------------------------------------------------------------------------------
void W3DDisplay::drawSmoothLine( const SmoothPoint *points, Int count, Real width, Bool closed )
{
	if( count < 2 || m_2DRender == nullptr )
		return;

	const Real strength = std::min( width, 1.0f );
	const Real half = std::max( width, 1.0f ) * 0.5f;
	const Real in = half - 0.5f;
	const Real out = half + 0.5f;

	beginSmoothShape();

	Vector2 last[4];
	unsigned long lastColor = 0;
	const Int steps = closed ? count + 1 : count;

	for( Int i = 0; i < steps; ++i )
	{
		const Int here = i % count;
		const Bool hasBefore = closed || here > 0;
		const Bool hasNext = closed || here < count - 1;
		const Vector2 sideBefore = hasBefore ? getSide( points[(here + count - 1) % count], points[here] ) : getSide( points[here], points[here + 1] );
		const Vector2 sideNext = hasNext ? getSide( points[here], points[(here + 1) % count] ) : sideBefore;
		const Vector2 side = joinSides( sideBefore, sideNext );
		const unsigned long nowColor = scaleAlpha( points[here].color, strength );

		Vector2 now[4];
		now[0].Set( points[here].x + side.X * out, points[here].y + side.Y * out );
		now[1].Set( points[here].x + side.X * in, points[here].y + side.Y * in );
		now[2].Set( points[here].x - side.X * in, points[here].y - side.Y * in );
		now[3].Set( points[here].x - side.X * out, points[here].y - side.Y * out );

		if( i > 0 )
		{
			addQuad( m_2DRender, last[0], now[0], now[1], last[1], lastColor & 0x00FFFFFF, nowColor & 0x00FFFFFF, nowColor, lastColor );
			if( in > 0.0f )
				addQuad( m_2DRender, last[1], now[1], now[2], last[2], lastColor, nowColor, nowColor, lastColor );
			addQuad( m_2DRender, last[2], now[2], now[3], last[3], lastColor, nowColor, nowColor & 0x00FFFFFF, lastColor & 0x00FFFFFF );
		}

		for( Int j = 0; j < 4; ++j )
			last[j] = now[j];
		lastColor = nowColor;
	}

	if( !m_isBatching )
		m_2DRender->Render();
}

//-------------------------------------------------------------------------------------------------
void W3DDisplay::multiplyScreen( Color topColor, Color bottomColor )
{
	if( m_2DRender == nullptr )
		return;

	setup2DRenderState( nullptr, DRAW_IMAGE_MULTIPLY, FALSE );
	m_2DRender->Add_Quad_VGradient( RectClass( 0, 0, getWidth(), getHeight() ), topColor, bottomColor );

	if( !m_isBatching )
	{
		m_2DRender->Render();
		m_2DRender->Enable_Alpha( true );
	}
}

///////////////////////////////////////////////////////////////////////////////////////////////////
// TEXT ///////////////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////////////////

enum
{
	TEXT_SCALE = 4,									///< how much bigger Windows draws the text
	TEXT_MARGIN = 3,								///< pixels left and right, some letters reach over their place
	TEXT_WIDTH_MAX = 1024,
	TEXT_KEEP_MILLISECONDS = 4000,	///< texts that were not drawn for so long are freed
	TEXT_CHECK_COUNT = 64,					///< new texts between two looks for old ones
	TEXT_FONT_FILES = 4,
};

struct SmoothTextKey
{
	UnicodeString text;
	AsciiString families;
	Int height;	///< in pixels of the big bitmap
	Bool rightToLeft;

	bool operator<( const SmoothTextKey &other ) const
	{
		if( height != other.height )
			return height < other.height;
		if( rightToLeft != other.rightToLeft )
			return rightToLeft < other.rightToLeft;
		const int order = text.compare( other.text );
		if( order != 0 )
			return order < 0;
		return families.compare( other.families ) < 0;
	}
};

struct SmoothTextPicture
{
	TextureClass *texture;
	Int width, height;									///< of the text
	Int textureWidth, textureHeight;
	DWORD lastUsed;
};

struct SmoothFontKey
{
	AsciiString families;
	Int height;

	bool operator<( const SmoothFontKey &other ) const
	{
		return height != other.height ? height < other.height : families.compare( other.families ) < 0;
	}
};

typedef std::map<SmoothTextKey, SmoothTextPicture> SmoothTextMap;
typedef std::map<SmoothFontKey, HFONT> SmoothFontMap;

static SmoothTextMap s_texts;
static SmoothFontMap s_fonts;
static HDC s_textContext = nullptr;
static Int s_newTexts = 0;

//-------------------------------------------------------------------------------------------------
/** A modification can bring its own fonts as Data\Fonts\MarketFont1.ttf to MarketFont4.ttf. They are
	* known to this program only. */
//-------------------------------------------------------------------------------------------------
static void loadFontFiles()
{
	typedef HANDLE (WINAPI *AddFontMemory)( PVOID, DWORD, PVOID, DWORD * );
	const AddFontMemory addFont = (AddFontMemory)GetProcAddress( GetModuleHandleA( "gdi32.dll" ), "AddFontMemResourceEx" );
	if( addFont == nullptr || TheFileSystem == nullptr )
		return;

	for( Int i = 1; i <= TEXT_FONT_FILES; ++i )
	{
		AsciiString name;
		name.format( "Data\\Fonts\\MarketFont%d.ttf", i );
		if( !TheFileSystem->doesFileExist( name.str() ) )
			continue;

		File *file = TheFileSystem->openFile( name.str(), File::READ | File::BINARY );
		if( file == nullptr )
			continue;

		const Int size = file->size();
		char *data = file->readEntireAndClose();
		DWORD count = 0;
		if( data != nullptr && size > 0 )
			addFont( data, size, nullptr, &count );
		delete [] data;
	}
}

//-------------------------------------------------------------------------------------------------
/** The first font of the list that this computer has */
//-------------------------------------------------------------------------------------------------
static HFONT getFont( const AsciiString &families, Int height )
{
	SmoothFontKey key;
	key.families = families;
	key.height = height;

	SmoothFontMap::const_iterator it = s_fonts.find( key );
	if( it != s_fonts.end() )
		return it->second;

	HFONT font = nullptr;
	const char *next = families.str();
	while( *next != 0 )
	{
		char name[LF_FACESIZE];
		Int length = 0;
		while( *next != 0 && *next != ':' && *next != '|' )
		{
			if( length < LF_FACESIZE - 1 )
				name[length++] = *next;
			++next;
		}
		name[length] = 0;

		Int weight = FW_NORMAL;
		if( *next == ':' )
		{
			++next;
			weight = atoi( next );
			while( *next != 0 && *next != '|' )
				++next;
		}
		if( *next == '|' )
			++next;

		font = CreateFontA( -height, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
			CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_DONTCARE, name );

		char face[LF_FACESIZE] = { 0 };
		HGDIOBJ old = SelectObject( s_textContext, font );
		GetTextFaceA( s_textContext, LF_FACESIZE, face );
		SelectObject( s_textContext, old );

		if( *next == 0 || _stricmp( face, name ) == 0 )
			break;

		DeleteObject( font );
		font = nullptr;
	}

	s_fonts[key] = font;
	return font;
}

//-------------------------------------------------------------------------------------------------
static void makeTextTexture( const SmoothTextKey &key, SmoothTextPicture &picture )
{
	Int width = picture.width + 2 * TEXT_MARGIN;
	const Int height = picture.height;
	if( width > TEXT_WIDTH_MAX )
		width = TEXT_WIDTH_MAX;

	BITMAPINFO info;
	memset( &info, 0, sizeof( info ) );
	info.bmiHeader.biSize = sizeof( BITMAPINFOHEADER );
	info.bmiHeader.biWidth = width * TEXT_SCALE;
	info.bmiHeader.biHeight = -height * TEXT_SCALE;	// the first row is the top one
	info.bmiHeader.biPlanes = 1;
	info.bmiHeader.biBitCount = 32;
	info.bmiHeader.biCompression = BI_RGB;

	void *memory = nullptr;
	HBITMAP bitmap = CreateDIBSection( s_textContext, &info, DIB_RGB_COLORS, &memory, nullptr, 0 );
	if( bitmap == nullptr || memory == nullptr )
		return;

	HGDIOBJ oldBitmap = SelectObject( s_textContext, bitmap );
	HGDIOBJ oldFont = SelectObject( s_textContext, getFont( key.families, key.height ) );
	SetTextColor( s_textContext, RGB( 255, 255, 255 ) );
	SetBkColor( s_textContext, RGB( 0, 0, 0 ) );
	SetTextAlign( s_textContext, TA_LEFT | TA_TOP );
	ExtTextOutW( s_textContext, TEXT_MARGIN * TEXT_SCALE, 0, (key.rightToLeft ? ETO_RTLREADING : 0) | ETO_NUMERICSLATIN, nullptr,
		key.text.str(), key.text.getLength(), nullptr );
	GdiFlush();

	picture.textureWidth = 16;
	while( picture.textureWidth < width )
		picture.textureWidth *= 2;
	picture.textureHeight = 16;
	while( picture.textureHeight < height )
		picture.textureHeight *= 2;

	picture.texture = MSGNEW("TextureClass") TextureClass( picture.textureWidth, picture.textureHeight, WW3D_FORMAT_A8R8G8B8, MIP_LEVELS_1 );
	picture.texture->Get_Filter().Set_U_Addr_Mode( TextureFilterClass::TEXTURE_ADDRESS_CLAMP );
	picture.texture->Get_Filter().Set_V_Addr_Mode( TextureFilterClass::TEXTURE_ADDRESS_CLAMP );
	picture.texture->Get_Filter().Set_Min_Filter( TextureFilterClass::FILTER_TYPE_NONE );
	picture.texture->Get_Filter().Set_Mag_Filter( TextureFilterClass::FILTER_TYPE_NONE );
	picture.texture->Get_Filter().Set_Mip_Mapping( TextureFilterClass::FILTER_TYPE_NONE );

	SurfaceClass *surface = picture.texture->Get_Surface_Level();
	int pitch = 0;
	UnsignedByte *target = surface ? (UnsignedByte *)surface->Lock( &pitch ) : nullptr;
	if( target != nullptr )
	{
		const UnsignedInt *source = (const UnsignedInt *)memory;
		const Int stride = width * TEXT_SCALE;
		for( Int y = 0; y < picture.textureHeight; ++y )
		{
			UnsignedInt *row = (UnsignedInt *)(target + y * pitch);
			for( Int x = 0; x < picture.textureWidth; ++x )
			{
				UnsignedInt cover = 0;
				if( y < height && x < width )
				{
					const UnsignedInt *block = source + y * TEXT_SCALE * stride + x * TEXT_SCALE;
					for( Int j = 0; j < TEXT_SCALE; ++j, block += stride )
					{
						for( Int i = 0; i < TEXT_SCALE; ++i )
							cover += block[i] & 0xFF;
					}
					cover /= TEXT_SCALE * TEXT_SCALE;
				}
				row[x] = 0x00FFFFFF | (cover << 24);
			}
		}
		surface->Unlock();
	}
	REF_PTR_RELEASE( surface );

	SelectObject( s_textContext, oldFont );
	SelectObject( s_textContext, oldBitmap );
	DeleteObject( bitmap );
}

//-------------------------------------------------------------------------------------------------
static void freeOldTexts()
{
	const DWORD now = timeGetTime();
	SmoothTextMap::iterator it = s_texts.begin();
	while( it != s_texts.end() )
	{
		SmoothTextMap::iterator old = it++;
		if( now - old->second.lastUsed > TEXT_KEEP_MILLISECONDS )
		{
			REF_PTR_RELEASE( old->second.texture );
			s_texts.erase( old );
		}
	}
}

//-------------------------------------------------------------------------------------------------
static SmoothTextPicture &findText( const UnicodeString &text, const Display::SmoothFont &font )
{
	SmoothTextKey key;
	key.text = text;
	key.families = font.families;
	key.height = std::max( 4, REAL_TO_INT( font.height * TEXT_SCALE + 0.5f ) );
	key.rightToLeft = font.rightToLeft;

	SmoothTextMap::iterator it = s_texts.find( key );
	if( it != s_texts.end() )
	{
		it->second.lastUsed = timeGetTime();
		return it->second;
	}

	if( ++s_newTexts >= TEXT_CHECK_COUNT )
	{
		s_newTexts = 0;
		freeOldTexts();
	}

	if( s_textContext == nullptr )
	{
		s_textContext = CreateCompatibleDC( nullptr );
		loadFontFiles();
	}

	SmoothTextPicture picture;
	picture.texture = nullptr;
	picture.textureWidth = 0;
	picture.textureHeight = 0;
	picture.lastUsed = timeGetTime();

	SIZE size = { 0, 0 };
	TEXTMETRICA metric;
	memset( &metric, 0, sizeof( metric ) );
	HGDIOBJ old = SelectObject( s_textContext, getFont( key.families, key.height ) );
	GetTextExtentPoint32W( s_textContext, key.text.str(), key.text.getLength(), &size );
	GetTextMetricsA( s_textContext, &metric );
	SelectObject( s_textContext, old );
	picture.width = (size.cx + TEXT_SCALE - 1) / TEXT_SCALE;
	picture.height = std::max( 1, (Int)(metric.tmHeight + TEXT_SCALE - 1) / TEXT_SCALE );

	return s_texts.insert( std::make_pair( key, picture ) ).first->second;
}

//-------------------------------------------------------------------------------------------------
void W3DDisplay::freeSmoothText()
{
	for( SmoothTextMap::iterator text = s_texts.begin(); text != s_texts.end(); ++text )
		REF_PTR_RELEASE( text->second.texture );
	s_texts.clear();

	for( SmoothFontMap::iterator font = s_fonts.begin(); font != s_fonts.end(); ++font )
	{
		if( font->second != nullptr )
			DeleteObject( font->second );
	}
	s_fonts.clear();
}

//-------------------------------------------------------------------------------------------------
void W3DDisplay::getSmoothTextSize( const UnicodeString &text, const SmoothFont &font, Int *width, Int *height )
{
	const SmoothTextPicture &picture = findText( text, font );
	*width = picture.width;
	*height = picture.height;
}

//-------------------------------------------------------------------------------------------------
void W3DDisplay::drawSmoothText( const UnicodeString &text, const SmoothFont &font, Int x, Int y, Color color )
{
	if( text.isEmpty() || m_2DRender == nullptr )
		return;

	SmoothTextPicture &picture = findText( text, font );
	if( picture.texture == nullptr )
	{
		SmoothTextKey key;
		key.text = text;
		key.families = font.families;
		key.height = std::max( 4, REAL_TO_INT( font.height * TEXT_SCALE + 0.5f ) );
		key.rightToLeft = font.rightToLeft;
		makeTextTexture( key, picture );
		if( picture.texture == nullptr )
			return;
	}

	setup2DRenderState( picture.texture, DRAW_IMAGE_ALPHA, FALSE );

	const Int width = std::min( picture.width + 2 * TEXT_MARGIN, picture.textureWidth );
	const Int left = x - TEXT_MARGIN;
	m_2DRender->Add_Quad( RectClass( left, y, left + width, y + picture.height ),
		RectClass( 0.0f, 0.0f, (Real)width / picture.textureWidth, (Real)picture.height / picture.textureHeight ), color );

	if( !m_isBatching )
		m_2DRender->Render();
}
