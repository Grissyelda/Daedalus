/*
===========================================================================

Doom 3 BFG Edition GPL Source Code
Copyright (C) 1993-2012 id Software LLC, a ZeniMax Media company.

This file is part of the Doom 3 BFG Edition GPL Source Code ("Doom 3 BFG Edition Source Code").

Doom 3 BFG Edition Source Code is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

Doom 3 BFG Edition Source Code is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Doom 3 BFG Edition Source Code.  If not, see <http://www.gnu.org/licenses/>.

In addition, the Doom 3 BFG Edition Source Code is also subject to certain additional terms. You should have received a copy of these additional terms immediately following the terms and conditions of the GNU General Public License which accompanied the Doom 3 BFG Edition Source Code.  If not, please request a copy in writing from id Software at the address below.

If you have questions concerning this license or the applicable additional terms, you may contact in writing id Software LLC, c/o ZeniMax Media Inc., Suite 120, Rockville, Maryland 20850 USA.

===========================================================================
*/
#include "precompiled.h"
#pragma hdrstop
#include "Font.h"
#include "RenderCommon.h"

// Daedalus: engine default font, generated from DejaVu Sans by scripts/content/make_font.py
const char* DEFAULT_FONT = "daedalussans";

// Daedalus (3.9c4): TrueType fonts made into distance-field atlases (stb_truetype, as ImGui has it;
// a private copy here, as ImGui keeps its own static)
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "../libs/imgui/imstb_truetype.h"

static const float old_scale2 = 0.6f;
static const float old_scale1 = 0.3f;

/*
==============================
Old_SelectValueForScale
==============================
*/
ID_INLINE float Old_SelectValueForScale( float scale, float v0, float v1, float v2 )
{
	return ( scale >= old_scale2 ) ? v2 : ( scale >= old_scale1 ) ? v1 : v0;
}

/*
==============================
idFont::RemapFont
==============================
*/
idFont* idFont::RemapFont( const char* baseName )
{
	idStr cleanName = baseName;

	if( cleanName == DEFAULT_FONT )
	{
		return NULL;
	}

	// Daedalus: a TrueType font of that name is itself, never another font
	idStr trueType;
	if( TrueTypeSource( cleanName, trueType ) )
	{
		return NULL;
	}

	const char* remapped = idLocalization::FindString( "#font_" + cleanName );
	if( remapped != NULL )
	{
		return renderSystem->RegisterFont( remapped );
	}

	const char* wildcard = idLocalization::FindString( "#font_*" );
	if( wildcard != NULL && cleanName.Icmp( wildcard ) != 0 )
	{
		return renderSystem->RegisterFont( wildcard );
	}

	// Note single | so both sides are always executed
	if( cleanName.ReplaceChar( ' ', '_' ) | cleanName.ReplaceChar( '-', '_' ) )
	{
		return renderSystem->RegisterFont( cleanName );
	}

	return NULL;
}

/*
==============================
idFont::~idFont
==============================
*/
idFont::~idFont()
{
	// SRS - Free glyph data before deleting fontInfo, otherwise will leak
	if( fontInfo )
	{
		Mem_Free( fontInfo->glyphData );
		fontInfo->glyphData = NULL;
		Mem_Free( fontInfo->charIndex );
		fontInfo->charIndex = NULL;
	}
	delete fontInfo;
}

/*
==============================
idFont::idFont
==============================
*/
idFont::idFont( const char* n ) : name( n )
{
	fontInfo = NULL;
	alias = RemapFont( n );

	if( alias != NULL )
	{
		// Make sure we don't have a circular reference
		for( idFont* f = alias; f != NULL; f = f->alias )
		{
			if( f == this )
			{
				idLib::FatalError( "Font alias \"%s\" is a circular reference!", n );
			}
		}
		return;
	}

	if( !LoadFont() )
	{
		if( name.Icmp( DEFAULT_FONT ) == 0 )
		{
			idLib::FatalError( "Could not load default font \"%s\"", DEFAULT_FONT );
		}
		else
		{
			idLib::Warning( "Could not load font %s", n );
			alias = renderSystem->RegisterFont( DEFAULT_FONT );
		}
	}
}

struct oldGlyphInfo_t
{
	int					height;			// number of scan lines
	int					top;			// top of glyph in buffer
	int					bottom;			// bottom of glyph in buffer
	int					pitch;			// width for copying
	int					xSkip;			// x adjustment
	int					imageWidth;		// width of actual image
	int					imageHeight;	// height of actual image
	float				s;				// x offset in image where glyph starts
	float				t;				// y offset in image where glyph starts
	float				s2;
	float				t2;
	int					junk;
	char				materialName[32];
};
static const int GLYPHS_PER_FONT = 256;

/*
==============================
LoadOldGlyphData
==============================
*/
bool LoadOldGlyphData( const char* filename, oldGlyphInfo_t glyphInfo[GLYPHS_PER_FONT] )
{
	idFile* fd = fileSystem->OpenFileRead( filename );
	if( fd == NULL )
	{
		return false;
	}
	fd->Read( glyphInfo, GLYPHS_PER_FONT * sizeof( oldGlyphInfo_t ) );
	for( int i = 0; i < GLYPHS_PER_FONT; i++ )
	{
		idSwap::Little( glyphInfo[i].height );
		idSwap::Little( glyphInfo[i].top );
		idSwap::Little( glyphInfo[i].bottom );
		idSwap::Little( glyphInfo[i].pitch );
		idSwap::Little( glyphInfo[i].xSkip );
		idSwap::Little( glyphInfo[i].imageWidth );
		idSwap::Little( glyphInfo[i].imageHeight );
		idSwap::Little( glyphInfo[i].s );
		idSwap::Little( glyphInfo[i].t );
		idSwap::Little( glyphInfo[i].s2 );
		idSwap::Little( glyphInfo[i].t2 );
		assert( glyphInfo[i].imageWidth == glyphInfo[i].pitch );
		assert( glyphInfo[i].imageHeight == glyphInfo[i].height );
		assert( glyphInfo[i].imageWidth == ( glyphInfo[i].s2 - glyphInfo[i].s ) * 256 );
		assert( glyphInfo[i].imageHeight == ( glyphInfo[i].t2 - glyphInfo[i].t ) * 256 );
		assert( glyphInfo[i].junk == 0 );
	}
	delete fd;
	return true;
}


/*
==============================
ConvertOldFont

Daedalus: DOOM 3 (2004) keeps its fonts as fonts/<language>/<name>/fontImage_48.dat with the
glyphs spread over several 256x256 pictures. The BFG font code wants newfonts/<name>/48.dat
and one picture. This makes those from the old files, once, into the save folder (never into
a project: they're made from the game's data).
==============================
*/
static bool ConvertOldFont( const char* name )
{
	idStr oldName = va( "fonts/english/%s/fontImage_48.dat", name );
	oldGlyphInfo_t old[GLYPHS_PER_FONT];
	if( !LoadOldGlyphData( oldName, old ) )
	{
		return false;
	}

	// which pictures the glyphs use: "fonts/fontImage_<page>_48.tga"
	int pages = 0;
	int glyphPage[GLYPHS_PER_FONT];
	for( int i = 0; i < GLYPHS_PER_FONT; i++ )
	{
		glyphPage[i] = 0;
		const char* under = strstr( old[i].materialName, "Image_" );
		if( under == NULL )
		{
			under = strstr( old[i].materialName, "image_" );
		}
		if( under != NULL )
		{
			glyphPage[i] = atoi( under + 6 );
		}
		pages = Max( pages, glyphPage[i] + 1 );
	}
	pages = idMath::ClampInt( 1, 16, pages );

	// one tall picture: the pages stacked
	const int pageSize = 256;
	idList<byte> atlas;
	atlas.SetNum( pageSize * pageSize * pages * 4 );
	memset( atlas.Ptr(), 0, atlas.Num() );
	for( int p = 0; p < pages; p++ )
	{
		byte* pic = NULL;
		int w = 0, h = 0;
		R_LoadImage( va( "fonts/english/%s/fontimage_%d_48", name, p ), &pic, &w, &h, NULL, false, NULL );
		if( pic == NULL )
		{
			continue;
		}
		for( int y = 0; y < Min( h, pageSize ); y++ )
		{
			memcpy( atlas.Ptr() + ( ( p * pageSize + y ) * pageSize ) * 4, pic + y * w * 4, Min( w, pageSize ) * 4 );
		}
		R_StaticFree( pic );
	}

	struct newGlyph_t
	{
		byte	width;
		byte	height;
		signed char	top;
		signed char	left;
		byte	xSkip;
		uint16	s;
		uint16	t;
	};
	idList<newGlyph_t> glyphs;
	idList<uint32> chars;
	short ascender = 0, descender = 0;
	for( int i = 0; i < GLYPHS_PER_FONT; i++ )
	{
		if( old[i].imageWidth <= 0 && old[i].xSkip <= 0 )
		{
			continue;
		}
		newGlyph_t g;
		g.width = ( byte )idMath::ClampInt( 0, 255, old[i].imageWidth );
		g.height = ( byte )idMath::ClampInt( 0, 255, old[i].imageHeight );
		g.top = ( signed char )idMath::ClampInt( -128, 127, old[i].top );
		g.left = 0;
		g.xSkip = ( byte )idMath::ClampInt( 0, 255, old[i].xSkip );
		g.s = ( uint16 )idMath::Ftoi( old[i].s * pageSize + 0.5f );
		g.t = ( uint16 )( idMath::Ftoi( old[i].t * pageSize + 0.5f ) + idMath::ClampInt( 0, pages - 1, glyphPage[i] ) * pageSize );
		glyphs.Append( g );
		chars.Append( ( uint32 )i );
		ascender = Max( ascender, ( short )old[i].top );
		descender = Min( descender, ( short )( old[i].top - old[i].imageHeight ) );
	}
	if( glyphs.Num() == 0 )
	{
		return false;
	}

	// newfonts/<name>/48.dat, as idFont::LoadFont reads it
	idFile* f = fileSystem->OpenFileWrite( va( "newfonts/%s/48.dat", name ), "fs_savepath" );
	if( f == NULL )
	{
		return false;
	}
	const int FONT_INFO_VERSION = 42;
	const int FONT_INFO_MAGIC = ( FONT_INFO_VERSION | ( 'i' << 24 ) | ( 'd' << 16 ) | ( 'f' << 8 ) );
	f->WriteBig( ( uint32 )FONT_INFO_MAGIC );
	f->WriteBig( ( short )48 );
	f->WriteBig( ascender );
	f->WriteBig( descender );
	f->WriteBig( ( short )glyphs.Num() );
	for( int i = 0; i < glyphs.Num(); i++ )
	{
		newGlyph_t g = glyphs[i];
		idSwap::Little( g.s );
		idSwap::Little( g.t );
		f->Write( &g, sizeof( g ) );
	}
	for( int i = 0; i < chars.Num(); i++ )
	{
		uint32 c = chars[i];
		idSwap::Little( c );
		f->Write( &c, sizeof( c ) );
	}
	fileSystem->CloseFile( f );

	R_WriteTGA( va( "newfonts/%s/48.tga", name ), atlas.Ptr(), pageSize, pageSize * pages, false, "fs_savepath" );
	idLib::Printf( "Made font %s from DOOM 3's fonts/english/%s (%d glyphs, %d pages)\n", name, name, glyphs.Num(), pages );
	return true;
}

/*
==============================
idFont::TrueTypeSource
==============================
*/
bool idFont::TrueTypeSource( const char* name, idStr& path )
{
	if( name == NULL || name[0] == '\0' )
	{
		return false;
	}
	// Daedalus's own Inter (the default font of a Daedalus GUI)
	if( idStr::Icmp( name, "inter" ) == 0 )
	{
		path = "editor/fonts/Inter-Regular.ttf";
	}
	else if( idStr::Icmp( name, "inter_semibold" ) == 0 )
	{
		path = "editor/fonts/Inter-SemiBold.ttf";
	}
	else
	{
		// the project's fonts/<name>.ttf or .otf (brought in from the editor)
		path = va( "fonts/%s.ttf", name );
		if( fileSystem->ReadFile( path, NULL, NULL ) > 0 )
		{
			return true;
		}
		path = va( "fonts/%s.otf", name );
	}
	return fileSystem->ReadFile( path, NULL, NULL ) > 0;
}

bool idFont::IsDistanceField() const
{
	if( alias != NULL )
	{
		return alias->IsDistanceField();
	}
	return fontInfo != NULL && fontInfo->distanceField;
}

static const int FONT_INFO_MAGIC = ( 42 | ( 'i' << 24 ) | ( 'd' << 16 ) | ( 'f' << 8 ) );
static const int FONT_INFO_MAGIC_SDF = ( 43 | ( 'i' << 24 ) | ( 'd' << 16 ) | ( 'f' << 8 ) );	// Daedalus: a distance field

/*
==============================
ConvertTrueTypeFont

Daedalus (3.9c4): a .ttf or .otf made into newfonts/<name>/48.dat and a distance-field picture
(the glyphs' outlines as distances, so text is sharp at any size: drawn alpha-tested, Valve's
2007 way), in the save folder, made again when the font file is newer
==============================
*/
static bool ConvertTrueTypeFont( const char* name, const char* sourcePath )
{
	void* data = NULL;
	const int length = fileSystem->ReadFile( sourcePath, &data, NULL );
	if( length <= 0 || data == NULL )
	{
		return false;
	}
	stbtt_fontinfo info;
	const unsigned char* bytes = ( const unsigned char* )data;
	if( !stbtt_InitFont( &info, bytes, stbtt_GetFontOffsetForIndex( bytes, 0 ) ) )
	{
		fileSystem->FreeFile( data );
		idLib::Warning( "%s isn't a font Daedalus can read", sourcePath );
		return false;
	}
	// made at 96 pixels (twice the engine's 48, the file says so), so big text stays crisp
	const float MADE_AT = 96.0f;
	const float scale = stbtt_ScaleForPixelHeight( &info, MADE_AT );
	int ascent = 0, descent = 0, lineGap = 0;
	stbtt_GetFontVMetrics( &info, &ascent, &descent, &lineGap );

	// the distance field: half (128) on the outline, solid a pixel inside and gone a pixel outside, so
	// the picture blended as it is draws a smooth, crisp edge up to about twice the size it was made
	// at (a GUI pass that alpha-tests would want a gentler slope: the depth-less 2D pass drops
	// alpha-tested stages)
	const int PADDING = 2;
	const unsigned char ON_EDGE = 128;
	const float PER_PIXEL = 128.0f;
	const int ATLAS_WIDTH = 2048;

	struct newGlyph_t
	{
		byte	width;
		byte	height;
		signed char	top;
		signed char	left;
		byte	xSkip;
		uint16	s;
		uint16	t;
	};
	idList<newGlyph_t> glyphs;
	idList<uint32> chars;
	idList<byte> atlas;
	int penX = 1, penY = 1, rowHeight = 0, atlasHeight = 0;
	struct pending_t
	{
		unsigned char* sdf;
		int w, h;
	};
	idList<pending_t> pending;
	for( uint32 cp = 32; cp < 256; cp++ )
	{
		if( cp >= 127 && cp < 160 )
		{
			continue;
		}
		if( cp != 32 && stbtt_FindGlyphIndex( &info, cp ) == 0 )
		{
			continue;
		}
		int advance = 0, bearing = 0;
		stbtt_GetCodepointHMetrics( &info, cp, &advance, &bearing );
		int w = 0, h = 0, xoff = 0, yoff = 0;
		unsigned char* sdf = stbtt_GetCodepointSDF( &info, scale, cp, PADDING, ON_EDGE, PER_PIXEL, &w, &h, &xoff, &yoff );
		if( w > 255 || h > 255 )
		{
			stbtt_FreeSDF( sdf, NULL );
			continue;
		}
		if( penX + w + 1 > ATLAS_WIDTH )
		{
			penX = 1;
			penY += rowHeight + 1;
			rowHeight = 0;
		}
		newGlyph_t g;
		g.width = ( byte )w;
		g.height = ( byte )h;
		g.top = ( signed char )idMath::ClampInt( -128, 127, -yoff );
		g.left = ( signed char )idMath::ClampInt( -128, 127, xoff );
		g.xSkip = ( byte )idMath::ClampInt( 0, 255, idMath::Ftoi( advance * scale + 0.5f ) );
		g.s = ( uint16 )penX;
		g.t = ( uint16 )penY;
		glyphs.Append( g );
		chars.Append( cp );
		pending_t p = { sdf, w, h };
		pending.Append( p );
		penX += w + 1;
		rowHeight = Max( rowHeight, h );
		atlasHeight = Max( atlasHeight, penY + h + 1 );
	}
	int height = 64;
	while( height < atlasHeight )
	{
		height *= 2;
	}
	atlas.SetNum( ATLAS_WIDTH * height * 4 );
	for( int i = 0; i < atlas.Num(); i += 4 )
	{
		atlas[i] = atlas[i + 1] = atlas[i + 2] = 255;
		atlas[i + 3] = 0;
	}
	for( int i = 0; i < glyphs.Num(); i++ )
	{
		const pending_t& p = pending[i];
		for( int y = 0; y < p.h && p.sdf != NULL; y++ )
		{
			for( int x = 0; x < p.w; x++ )
			{
				atlas[( ( glyphs[i].t + y ) * ATLAS_WIDTH + glyphs[i].s + x ) * 4 + 3] = p.sdf[y * p.w + x];
			}
		}
		if( p.sdf != NULL )
		{
			stbtt_FreeSDF( p.sdf, NULL );
		}
	}
	fileSystem->FreeFile( data );
	if( glyphs.Num() == 0 )
	{
		return false;
	}

	idFile* f = fileSystem->OpenFileWrite( va( "newfonts/%s/48.dat", name ), "fs_savepath" );
	if( f == NULL )
	{
		return false;
	}
	f->WriteBig( ( uint32 )FONT_INFO_MAGIC_SDF );
	f->WriteBig( ( short )MADE_AT );
	f->WriteBig( ( short )idMath::Ftoi( ascent * scale + 0.5f ) );
	f->WriteBig( ( short )idMath::Ftoi( descent * scale - 0.5f ) );
	f->WriteBig( ( short )glyphs.Num() );
	for( int i = 0; i < glyphs.Num(); i++ )
	{
		newGlyph_t g = glyphs[i];
		idSwap::Little( g.s );
		idSwap::Little( g.t );
		f->Write( &g, sizeof( g ) );
	}
	for( int i = 0; i < chars.Num(); i++ )
	{
		uint32 c = chars[i];
		idSwap::Little( c );
		f->Write( &c, sizeof( c ) );
	}
	fileSystem->CloseFile( f );
	R_WriteTGA( va( "newfonts/%s/48.tga", name ), atlas.Ptr(), ATLAS_WIDTH, height, false, "fs_savepath" );
	idLib::Printf( "Made font %s from %s (%d glyphs, %d x %d distance field)\n", name, sourcePath, glyphs.Num(), ATLAS_WIDTH, height );
	return true;
}

/*
==============================
idFont::LoadFont
==============================
*/
bool idFont::LoadFont()
{
	idStr fontName = va( "newfonts/%s/48.dat", GetName() );
	// Daedalus: a TrueType font is made (again, when its file is newer than what was made)
	idStr trueType;
	if( TrueTypeSource( GetName(), trueType ) )
	{
		ID_TIME_T made = FILE_NOT_FOUND_TIMESTAMP;
		fileSystem->ReadFile( fontName, NULL, &made );
		ID_TIME_T source = FILE_NOT_FOUND_TIMESTAMP;
		fileSystem->ReadFile( trueType, NULL, &source );
		if( made == FILE_NOT_FOUND_TIMESTAMP || ( source != FILE_NOT_FOUND_TIMESTAMP && source > made ) )
		{
			ConvertTrueTypeFont( GetName(), trueType );
		}
	}
	idFile* fd = fileSystem->OpenFileRead( fontName );
	if( fd == NULL && ConvertOldFont( GetName() ) )
	{
		fd = fileSystem->OpenFileRead( fontName );
	}
	if( fd == NULL )
	{
		return false;
	}

	uint32 version = 0;
	fd->ReadBig( version );
	if( version != FONT_INFO_MAGIC && version != FONT_INFO_MAGIC_SDF )
	{
		idLib::Warning( "Wrong version in %s", GetName() );
		delete fd;
		return false;
	}

	fontInfo = new( TAG_FONT ) fontInfo_t;
	fontInfo->distanceField = version == FONT_INFO_MAGIC_SDF;

	short pointSize = 0;

	fd->ReadBig( pointSize );
	// Daedalus: a TrueType font is made bigger than 48 (its metrics are scaled back to 48)
	assert( pointSize == 48 || fontInfo->distanceField );
	fontInfo->metricScale = pointSize > 0 ? 48.0f / pointSize : 1.0f;

	fd->ReadBig( fontInfo->ascender );
	fd->ReadBig( fontInfo->descender );

	fd->ReadBig( fontInfo->numGlyphs );

	fontInfo->glyphData = ( glyphInfo_t* )Mem_Alloc( sizeof( glyphInfo_t ) * fontInfo->numGlyphs, TAG_FONT );
	fontInfo->charIndex = ( uint32* )Mem_Alloc( sizeof( uint32 ) * fontInfo->numGlyphs, TAG_FONT );

	fd->Read( fontInfo->glyphData, fontInfo->numGlyphs * sizeof( glyphInfo_t ) );

	for( int i = 0; i < fontInfo->numGlyphs; i++ )
	{
		idSwap::Little( fontInfo->glyphData[i].width );
		idSwap::Little( fontInfo->glyphData[i].height );
		idSwap::Little( fontInfo->glyphData[i].top );
		idSwap::Little( fontInfo->glyphData[i].left );
		idSwap::Little( fontInfo->glyphData[i].xSkip );
		idSwap::Little( fontInfo->glyphData[i].s );
		idSwap::Little( fontInfo->glyphData[i].t );
	}

	fd->Read( fontInfo->charIndex, fontInfo->numGlyphs * sizeof( uint32 ) );
	idSwap::LittleArray( fontInfo->charIndex, fontInfo->numGlyphs );

	memset( fontInfo->ascii, -1, sizeof( fontInfo->ascii ) );
	for( int i = 0; i < fontInfo->numGlyphs; i++ )
	{
		if( fontInfo->charIndex[i] < 128 )
		{
			fontInfo->ascii[fontInfo->charIndex[i]] = i;
		}
		else
		{
			// Since the characters are sorted, as soon as we find a non-ascii character, we can stop
			break;
		}
	}

	idStr fontTextureName = fontName;
	fontTextureName.SetFileExtension( "tga" );

	fontInfo->material = declManager->FindMaterial( fontTextureName );
	if( fontInfo->distanceField )
	{
		// Daedalus: the distance field blended as it is (its slope makes the edge)
		const idStr text = va( "%s // Daedalus: a distance-field font\n{\n\t{\n\t\tblend blend\n\t\tcolored\n\t\tmap \"%s\"\n\t\tclamp\n\t}\n}\n", fontTextureName.c_str(), fontTextureName.c_str() );
		const_cast<idMaterial*>( fontInfo->material )->Parse( text.c_str(), text.Length(), false );
	}
	fontInfo->material->SetSort( SS_GUI );

	// Load the old glyph data because we want our new fonts to fit in the old glyph metrics
	int pointSizes[3] = { 12, 24, 48 };
	float scales[3] = { 4.0f, 2.0f, 1.0f };
	for( int i = 0; i < 3; i++ )
	{
		oldGlyphInfo_t oldGlyphInfo[GLYPHS_PER_FONT];
		idStr oldFileName = va( "newfonts/%s/old_%d.dat", GetName(), pointSizes[i] );
		if( LoadOldGlyphData( oldFileName, oldGlyphInfo ) )
		{
			int mh = 0;
			int mw = 0;
			for( int g = 0; g < GLYPHS_PER_FONT; g++ )
			{
				if( mh < oldGlyphInfo[g].height )
				{
					mh = oldGlyphInfo[g].height;
				}
				if( mw < oldGlyphInfo[g].xSkip )
				{
					mw = oldGlyphInfo[g].xSkip;
				}
			}
			fontInfo->oldInfo[i].maxWidth = scales[i] * mw;
			fontInfo->oldInfo[i].maxHeight = scales[i] * mh;
		}
		else
		{
			int mh = 0;
			int mw = 0;
			for( int g = 0; g < fontInfo->numGlyphs; g++ )
			{
				if( mh < fontInfo->glyphData[g].height )
				{
					mh = fontInfo->glyphData[g].height;
				}
				if( mw < fontInfo->glyphData[g].xSkip )
				{
					mw = fontInfo->glyphData[g].xSkip;
				}
			}
			fontInfo->oldInfo[i].maxWidth = mw * fontInfo->metricScale;
			fontInfo->oldInfo[i].maxHeight = mh * fontInfo->metricScale;
		}
	}
	delete fd;
	return true;
}

/*
==============================
idFont::GetGlyphIndex
==============================
*/
int	idFont::GetGlyphIndex( uint32 idx ) const
{
	if( idx < 128 )
	{
		return fontInfo->ascii[idx];
	}
	if( fontInfo->numGlyphs == 0 )
	{
		return -1;
	}
	if( fontInfo->charIndex == NULL )
	{
		return idx;
	}
	int len = fontInfo->numGlyphs;
	int mid = fontInfo->numGlyphs;
	int offset = 0;
	while( mid > 0 )
	{
		mid = len >> 1;
		if( fontInfo->charIndex[offset + mid] <= idx )
		{
			offset += mid;
		}
		len -= mid;
	}
	return ( fontInfo->charIndex[offset] == idx ) ? offset : -1;
}

/*
==============================
idFont::GetLineHeight
==============================
*/
float idFont::GetLineHeight( float scale ) const
{
	if( alias != NULL )
	{
		return alias->GetLineHeight( scale );
	}
	if( fontInfo != NULL )
	{
		return scale * Old_SelectValueForScale( scale, fontInfo->oldInfo[0].maxHeight, fontInfo->oldInfo[1].maxHeight, fontInfo->oldInfo[2].maxHeight );
	}
	return 0.0f;
}

/*
==============================
idFont::GetAscender
==============================
*/
float idFont::GetAscender( float scale ) const
{
	if( alias != NULL )
	{
		return alias->GetAscender( scale );
	}
	if( fontInfo != NULL )
	{
		return scale * fontInfo->ascender * fontInfo->metricScale;
	}
	return 0.0f;
}

/*
==============================
idFont::GetMaxCharWidth
==============================
*/
float idFont::GetMaxCharWidth( float scale ) const
{
	if( alias != NULL )
	{
		return alias->GetMaxCharWidth( scale );
	}
	if( fontInfo != NULL )
	{
		return scale * Old_SelectValueForScale( scale, fontInfo->oldInfo[0].maxWidth, fontInfo->oldInfo[1].maxWidth, fontInfo->oldInfo[2].maxWidth );
	}
	return 0.0f;
}

/*
==============================
idFont::GetGlyphWidth
==============================
*/
float idFont::GetGlyphWidth( float scale, uint32 idx ) const
{
	if( alias != NULL )
	{
		return alias->GetGlyphWidth( scale, idx );
	}
	if( fontInfo != NULL )
	{
		int i = GetGlyphIndex( idx );
		const int asterisk = 42;
		if( i == -1 && idx != asterisk )
		{
			i = GetGlyphIndex( asterisk );
		}
		if( i >= 0 )
		{
			return scale * fontInfo->metricScale * fontInfo->glyphData[i].xSkip;
		}
	}
	return 0.0f;
}

/*
==============================
idFont::GetScaledGlyph
==============================
*/
void idFont::GetScaledGlyph( float scale, uint32 idx, scaledGlyphInfo_t& glyphInfo ) const
{
	if( alias != NULL )
	{
		return alias->GetScaledGlyph( scale, idx, glyphInfo );
	}
	if( fontInfo != NULL )
	{
		int i = GetGlyphIndex( idx );
		const int asterisk = 42;
		if( i == -1 && idx != asterisk )
		{
			i = GetGlyphIndex( asterisk );
		}
		if( i >= 0 )
		{
			float invMaterialWidth = 1.0f / fontInfo->material->GetImageWidth();
			float invMaterialHeight = 1.0f / fontInfo->material->GetImageHeight();
			glyphInfo_t& gi = fontInfo->glyphData[i];
			scale *= fontInfo->metricScale;	// Daedalus: glyphs made bigger than 48
			glyphInfo.xSkip = scale * gi.xSkip;
			glyphInfo.top = scale * gi.top;
			glyphInfo.left = scale * gi.left;
			glyphInfo.width = scale * gi.width;
			glyphInfo.height = scale * gi.height;
			glyphInfo.s1 = ( gi.s - 0.5f ) * invMaterialWidth;
			glyphInfo.t1 = ( gi.t - 0.5f ) * invMaterialHeight;
			glyphInfo.s2 = ( gi.s + gi.width + 0.5f ) * invMaterialWidth;
			glyphInfo.t2 = ( gi.t + gi.height + 0.5f ) * invMaterialHeight;
			glyphInfo.material = fontInfo->material;
			return;
		}
	}
	memset( &glyphInfo, 0, sizeof( glyphInfo ) );
}

/*
==============================
idFont::Touch
==============================
*/
void idFont::Touch()
{
	if( alias != NULL )
	{
		alias->Touch();
	}
	if( fontInfo != NULL )
	{
		const_cast<idMaterial*>( fontInfo->material )->EnsureNotPurged();
		fontInfo->material->SetSort( SS_GUI );
	}
}
