/*
===========================================================================

Daedalus editor: bringing models in

Copyright (C) 2026 the Daedalus authors

This file is part of Daedalus, which is based on the Doom 3 BFG Edition GPL
Source Code and RBDOOM-3-BFG. It is free software: you can redistribute it
and/or modify it under the terms of the GNU General Public License as
published by the Free Software Foundation, either version 3 of the License,
or (at your option) any later version.

===========================================================================
*/

#include "precompiled.h"
#pragma hdrstop

#include "EditorImport.h"
#include "EditorAssets.h"

#include "rapidjson/document.h"
#include "rapidjson/writer.h"
#include "rapidjson/stringbuffer.h"

#define STBI_NO_STDIO
#include "../../../libs/stb/stb_image.h"
#include "../../../libs/stb/stb_image_write.h"
#include "../../../libs/openfbx/ofbx.h"

namespace DaedalusEditor
{
namespace Import
{

static const char*	IMPORTED_DIR = "models/imported";
static const char*	IMPORT_FOLDER = "import";
static const int	SKELETON_VERSION = 1;		// goes up when characters are written another way: 1, one plain skeleton with its animations (3.12)
static const float	INCHES_PER_METER = 39.3700787f;
static const int	POLL_MS = 500;
static const int	SETTLE_MS = 700;		// a source must stop changing for this long before it's read

static idList<model_t>	models;
static bool				modelsRead = false;
static idStr			activity;
static int				activityTime = 0;
static int				lastPoll = 0;
static idStrList		importFolderKnown;		// files in the import folder already looked at, with their times
static idSysMutex		dropMutex;
static idStrList		dropped;

/*
-------------------------------------------------------------------------------
	small helpers
-------------------------------------------------------------------------------
*/

const char* MadeInLabel( madeIn_t madeIn )
{
	switch( madeIn )
	{
		case MADE_IN_METERS:
			return "Meters";
		case MADE_IN_CENTIMETERS:
			return "Centimeters";
		case MADE_IN_INCHES:
			return "Game units";
		default:
			return "Custom size";
	}
}

static const char* MadeInKey( madeIn_t madeIn )
{
	switch( madeIn )
	{
		case MADE_IN_METERS:
			return "meters";
		case MADE_IN_CENTIMETERS:
			return "centimeters";
		case MADE_IN_INCHES:
			return "units";
		default:
			return "custom";
	}
}

static madeIn_t MadeInFromKey( const char* key )
{
	for( int i = 0; i < MADE_IN_COUNT; i++ )
	{
		if( idStr::Icmp( key, MadeInKey( ( madeIn_t )i ) ) == 0 )
		{
			return ( madeIn_t )i;
		}
	}
	return MADE_IN_METERS;
}

float MadeInScale( madeIn_t madeIn, float custom )
{
	switch( madeIn )
	{
		case MADE_IN_METERS:
			return INCHES_PER_METER;
		case MADE_IN_CENTIMETERS:
			return INCHES_PER_METER * 0.01f;
		case MADE_IN_INCHES:
			return 1.0f;
		default:
			return custom > 0.0f ? custom : 1.0f;
	}
}

// names in paths and decls: lower case letters, digits, _ and -
static idStr CleanName( const char* text )
{
	idStr name;
	for( const char* c = text; *c != '\0'; c++ )
	{
		const char ch = idStr::ToLower( *c );
		if( ( ch >= 'a' && ch <= 'z' ) || ( ch >= '0' && ch <= '9' ) || ch == '_' || ch == '-' )
		{
			name += ch;
		}
		else if( name.Length() > 0 && name[name.Length() - 1] != '_' )
		{
			name += '_';
		}
	}
	name.StripTrailing( '_' );
	return name;
}

// the same cleaning the engine does when it looks a model's material up (Model_gltf.cpp)
static idStr MaterialPart( const char* text )
{
	idStr name;
	for( const char* c = text; *c != '\0'; c++ )
	{
		const char ch = idStr::ToLower( *c );
		const bool keep = ( ch >= 'a' && ch <= 'z' ) || ( ch >= '0' && ch <= '9' ) || ch == '_' || ch == '-';
		name += keep ? ch : '_';
	}
	return name;
}

bool IsModelFile( const char* path )
{
	idStr ext;
	idStr( path ).ExtractFileExtension( ext );
	return ext.Icmp( "glb" ) == 0 || ext.Icmp( "gltf" ) == 0 || ext.Icmp( "obj" ) == 0 || ext.Icmp( "fbx" ) == 0;
}

static void Activity( const char* text )
{
	activity = text;
	activityTime = Sys_Milliseconds();
	common->Printf( "Import: %s\n", text );
}

const char* LastActivity()
{
	if( activity.Length() > 0 && Sys_Milliseconds() - activityTime > 8000 )
	{
		activity.Clear();
	}
	return activity.c_str();
}

static idStr ModelFolder( const char* name )
{
	return va( "%s/%s", IMPORTED_DIR, name );
}

static idStr SettingsPath( const char* name )
{
	return va( "%s/%s/%s.import", IMPORTED_DIR, name, name );
}

static idStr MaterialFile( const char* name )
{
	// decl folders aren't searched below their top level, so this sits in materials/ itself
	return va( "materials/imported_%s.mtr", name );
}

static idStr GameFolderOS()
{
	idStr path = fileSystem->RelativePathToOSPath( "", "fs_basepath" );
	path.BackSlashesToSlashes();
	path.StripTrailing( '/' );
	return path;
}

// sources inside the project are kept relative to it, so the project can move
static idStr StoredSourcePath( const char* osPath )
{
	idStr path = osPath;
	path.BackSlashesToSlashes();
	const idStr game = GameFolderOS() + "/";
	if( path.Length() > game.Length() && path.Left( game.Length() ).Icmp( game ) == 0 )
	{
		return path.c_str() + game.Length();
	}
	return path;
}

static idStr SourceOSPath( const model_t& m )
{
	idStr path = m.source;
	path.BackSlashesToSlashes();
	const bool absolute = path.Length() > 0 && ( path[0] == '/' || ( path.Length() > 1 && path[1] == ':' ) );
	if( absolute )
	{
		return path;
	}
	return GameFolderOS() + "/" + path;
}

static bool ReadOSFile( const char* osPath, idList<byte>& bytes, ID_TIME_T* time = NULL )
{
	bytes.Clear();
	idFile* f = fileSystem->OpenExplicitFileRead( osPath );
	if( f == NULL )
	{
		return false;
	}
	const int length = f->Length();
	bytes.SetNum( length );
	const int got = length > 0 ? f->Read( bytes.Ptr(), length ) : 0;
	if( time != NULL )
	{
		*time = f->Timestamp();
	}
	fileSystem->CloseFile( f );
	return got == length;
}

static bool StatOSFile( const char* osPath, ID_TIME_T& time, int& length )
{
	idFile* f = fileSystem->OpenExplicitFileRead( osPath );
	if( f == NULL )
	{
		return false;
	}
	time = f->Timestamp();
	length = f->Length();
	fileSystem->CloseFile( f );
	return true;
}

static idStr OSFolderOf( const char* osPath )
{
	idStr folder = osPath;
	folder.BackSlashesToSlashes();
	folder.StripFilename();
	return folder;
}

// a path in a model file, relative to the folder the file is in
static idStr ResolveRelative( const idStr& folder, const char* uri )
{
	idStr decoded;
	for( const char* c = uri; *c != '\0'; c++ )
	{
		// glTF uris are URL-encoded; spaces are the common case
		if( c[0] == '%' && isxdigit( ( unsigned char )c[1] ) && isxdigit( ( unsigned char )c[2] ) )
		{
			const char hex[3] = { c[1], c[2], '\0' };
			decoded += ( char )strtol( hex, NULL, 16 );
			c += 2;
		}
		else
		{
			decoded += *c;
		}
	}
	decoded.BackSlashesToSlashes();
	if( decoded.Length() > 0 && ( decoded[0] == '/' || ( decoded.Length() > 1 && decoded[1] == ':' ) ) )
	{
		return decoded;
	}
	return folder + "/" + decoded;
}

static bool DecodeDataUri( const char* uri, idList<byte>& bytes, idStr* mimeType )
{
	// data:[<mime>][;base64],<data>
	const char* comma = strchr( uri, ',' );
	if( idStr::Cmpn( uri, "data:", 5 ) != 0 || comma == NULL )
	{
		return false;
	}
	idStr header( uri + 5, 0, ( int )( comma - uri - 5 ) );
	if( mimeType != NULL )
	{
		*mimeType = header;
		const int semi = mimeType->Find( ';' );
		if( semi >= 0 )
		{
			mimeType->CapLength( semi );
		}
	}
	if( header.Find( ";base64" ) < 0 )
	{
		return false;
	}
	idBase64 b64;
	b64 = idStr( comma + 1 );
	bytes.SetNum( b64.DecodeLength() );
	const int length = b64.Decode( bytes.Ptr() );
	bytes.SetNum( length );
	return true;
}

/*
-------------------------------------------------------------------------------
	images
-------------------------------------------------------------------------------
*/

struct image_t
{
	byte*	pixels = NULL;		// RGBA
	int		width = 0;
	int		height = 0;

	~image_t()
	{
		if( pixels != NULL )
		{
			stbi_image_free( pixels );
		}
	}
	bool Load( const byte* data, int length )
	{
		int channels = 0;
		pixels = stbi_load_from_memory( data, length, &width, &height, &channels, 4 );
		return pixels != NULL;
	}
	bool Valid() const
	{
		return pixels != NULL;
	}
	// a channel at a point given in another image's size (nearest), for mixing differently sized maps
	byte Sample( int x, int y, int otherWidth, int otherHeight, int channel ) const
	{
		const int sx = idMath::ClampInt( 0, width - 1, x * width / Max( 1, otherWidth ) );
		const int sy = idMath::ClampInt( 0, height - 1, y * height / Max( 1, otherHeight ) );
		return pixels[( sy * width + sx ) * 4 + channel];
	}
};

static void PngWrite( void* context, void* data, int size )
{
	idList<byte>* out = static_cast<idList<byte>*>( context );
	const int at = out->Num();
	out->SetNum( at + size );
	memcpy( out->Ptr() + at, data, size );
}

static bool WritePNG( const char* relativePath, const byte* rgba, int width, int height )
{
	idList<byte> png;
	if( !stbi_write_png_to_func( PngWrite, &png, width, height, 4, rgba, width * 4 ) )
	{
		return false;
	}
	return fileSystem->WriteFile( relativePath, png.Ptr(), png.Num(), "fs_basepath" ) == png.Num();
}

// where a picture comes from: bytes from the model, or a file next to it
struct imageSource_t
{
	idList<byte>	bytes;
	idStr			file;		// for messages
	bool Valid() const
	{
		return bytes.Num() > 0;
	}
	unsigned int Hash() const
	{
		return bytes.Num() > 0 ? MD5_BlockChecksum( bytes.Ptr(), bytes.Num() ) : 0;
	}
};

/*
-------------------------------------------------------------------------------
	materials

	Every material is a PBR material: base colour, normal map and an RMAO map
	(roughness, metal, ambient occlusion in red, green and blue: the engine
	takes a map as RMAO when its name ends in _rmao). Pictures are written as
	.png files, and only when what they're made from has changed.
-------------------------------------------------------------------------------
*/

struct material_t
{
	idStr			name;				// as the model calls it
	idVec4			baseColor = idVec4( 1, 1, 1, 1 );
	float			metal = 1.0f;		// glTF's defaults
	float			rough = 1.0f;
	idVec3			emissive = vec3_zero;
	bool			alphaMask = false;
	float			alphaCutoff = 0.5f;
	bool			alphaBlend = false;
	bool			twoSided = false;
	imageSource_t	base;
	imageSource_t	normal;
	imageSource_t	metalRough;			// glTF: roughness in green, metal in blue
	imageSource_t	roughOnly;			// OBJ: separate maps, value in red
	imageSource_t	metalOnly;
	imageSource_t	occlusion;			// red
	imageSource_t	emissiveMap;
};

struct writeContext_t
{
	idStr		name;				// the import's name
	idStr		texFolder;			// models/imported/<name>/textures
	idStrList	cacheIn;			// "file hash" lines from the last import
	idStrList	cacheOut;
	idStrList*	warnings;
	idStrList	writtenImages;		// image names (no extension) rewritten this time
	int			written = 0;
	int			reused = 0;
};

// write a picture made from these sources unless the same sources made it last time
template< typename func_t >
static bool WriteMap( writeContext_t& ctx, const char* file, unsigned int hash, func_t make )
{
	const idStr rel = ctx.texFolder + "/" + file;
	const idStr line = va( "%s %u", file, hash );
	ctx.cacheOut.Append( line );
	if( ctx.cacheIn.FindIndex( line ) >= 0 && fileSystem->GetFileLength( rel ) > 0 )
	{
		ctx.reused++;
		return true;
	}
	if( !make( rel ) )
	{
		ctx.warnings->Append( va( "Couldn't write the picture %s.", file ) );
		return false;
	}
	ctx.written++;
	idStr image = rel;
	image.StripFileExtension();
	ctx.writtenImages.Append( image );
	return true;
}

static bool CopyPicture( const char* rel, const imageSource_t& src, idStrList& warnings )
{
	image_t img;
	if( !img.Load( src.bytes.Ptr(), src.bytes.Num() ) )
	{
		warnings.Append( va( "Couldn't read the picture %s (%s).", src.file.c_str(), stbi_failure_reason() ) );
		return false;
	}
	return WritePNG( rel, img.pixels, img.width, img.height );
}

static idStr MaterialText( writeContext_t& ctx, const char* declName, material_t& mat )
{
	const idStr part = MaterialPart( mat.name );
	idStr text;
	text += va( "%s\n{\n", declName );
	text += va( "\t// \"%s\" from the model\n", mat.name.c_str() );
	if( mat.twoSided )
	{
		text += "\ttwoSided\n";
	}

	// base colour
	const bool tinted = !mat.baseColor.Compare( idVec4( 1, 1, 1, 1 ), 0.002f );
	idStr baseMap = "_white";
	if( mat.base.Valid() )
	{
		const idStr file = part + "_basecolor.png";
		if( WriteMap( ctx, file, mat.base.Hash(), [&]( const idStr & rel )
	{
		return CopyPicture( rel, mat.base, *ctx.warnings );
		} ) )
		{
			baseMap = ctx.texFolder + "/" + part + "_basecolor";
		}
	}
	text += "\t{\n\t\tblend\tbasecolormap\n";
	text += va( "\t\tmap\t\t%s\n", baseMap.c_str() );
	if( tinted )
	{
		text += va( "\t\tcolor\t%.4f, %.4f, %.4f, %.4f\n", mat.baseColor.x, mat.baseColor.y, mat.baseColor.z, mat.baseColor.w );
	}
	if( mat.alphaMask || mat.alphaBlend )
	{
		text += va( "\t\talphaTest\t%.3f\n", mat.alphaMask ? mat.alphaCutoff : 0.5f );
	}
	text += "\t}\n";
	if( mat.alphaBlend )
	{
		ctx.warnings->Append( va( "\"%s\" is see-through in the model; it's drawn with see-through parts cut out instead.", mat.name.c_str() ) );
	}

	// normal map
	if( mat.normal.Valid() )
	{
		const idStr file = part + "_normal.png";
		if( WriteMap( ctx, file, mat.normal.Hash(), [&]( const idStr & rel )
	{
		return CopyPicture( rel, mat.normal, *ctx.warnings );
		} ) )
		{
			text += va( "\tnormalmap\t%s/%s_normal\n", ctx.texFolder.c_str(), part.c_str() );
		}
	}

	// roughness, metal and occlusion, put together
	{
		const idStr file = part + "_rmao.png";
		const idStr values = va( "%.4f %.4f", mat.rough, mat.metal );
		unsigned int hash = MD5_BlockChecksum( values.c_str(), values.Length() );
		hash ^= mat.metalRough.Hash() * 3 ^ mat.roughOnly.Hash() * 5 ^ mat.metalOnly.Hash() * 7 ^ mat.occlusion.Hash() * 11;
		const bool ok = WriteMap( ctx, file, hash, [&]( const idStr & rel )
		{
			image_t mr, r, m, ao;
			if( mat.metalRough.Valid() )
			{
				mr.Load( mat.metalRough.bytes.Ptr(), mat.metalRough.bytes.Num() );
			}
			if( mat.roughOnly.Valid() )
			{
				r.Load( mat.roughOnly.bytes.Ptr(), mat.roughOnly.bytes.Num() );
			}
			if( mat.metalOnly.Valid() )
			{
				m.Load( mat.metalOnly.bytes.Ptr(), mat.metalOnly.bytes.Num() );
			}
			if( mat.occlusion.Valid() )
			{
				ao.Load( mat.occlusion.bytes.Ptr(), mat.occlusion.bytes.Num() );
			}
			// the biggest of the maps sets the size; with no maps at all a tiny one holds the values
			int w = 4, h = 4;
			const image_t* maps[4] = { &mr, &r, &m, &ao };
			for( int i = 0; i < 4; i++ )
			{
				if( maps[i]->Valid() && maps[i]->width * maps[i]->height > w * h )
				{
					w = maps[i]->width;
					h = maps[i]->height;
				}
			}
			idList<byte> out;
			out.SetNum( w * h * 4 );
			for( int y = 0; y < h; y++ )
			{
				for( int x = 0; x < w; x++ )
				{
					float rough = mat.rough;
					float metal = mat.metal;
					float occ = 1.0f;
					if( mr.Valid() )
					{
						rough *= mr.Sample( x, y, w, h, 1 ) / 255.0f;
						metal *= mr.Sample( x, y, w, h, 2 ) / 255.0f;
					}
					if( r.Valid() )
					{
						rough *= r.Sample( x, y, w, h, 0 ) / 255.0f;
					}
					if( m.Valid() )
					{
						metal *= m.Sample( x, y, w, h, 0 ) / 255.0f;
					}
					if( ao.Valid() )
					{
						occ = ao.Sample( x, y, w, h, 0 ) / 255.0f;
					}
					byte* p = &out[( y * w + x ) * 4];
					p[0] = ( byte )idMath::ClampInt( 0, 255, idMath::Ftoi( rough * 255.0f + 0.5f ) );
					p[1] = ( byte )idMath::ClampInt( 0, 255, idMath::Ftoi( metal * 255.0f + 0.5f ) );
					p[2] = ( byte )idMath::ClampInt( 0, 255, idMath::Ftoi( occ * 255.0f + 0.5f ) );
					p[3] = 128;		// room for a height map later
				}
			}
			return WritePNG( rel, out.Ptr(), w, h );
		} );
		if( ok )
		{
			text += va( "\trmaomap\t\t%s/%s_rmao\n", ctx.texFolder.c_str(), part.c_str() );
		}
	}

	// glow
	if( mat.emissiveMap.Valid() || mat.emissive.LengthSqr() > 0.0001f )
	{
		idStr glowMap = "_white";
		if( mat.emissiveMap.Valid() )
		{
			const idStr file = part + "_emissive.png";
			if( WriteMap( ctx, file, mat.emissiveMap.Hash(), [&]( const idStr & rel )
		{
			return CopyPicture( rel, mat.emissiveMap, *ctx.warnings );
			} ) )
			{
				glowMap = ctx.texFolder + "/" + part + "_emissive";
			}
		}
		const idVec3 glow = mat.emissiveMap.Valid() && mat.emissive.LengthSqr() < 0.0001f ? idVec3( 1, 1, 1 ) : mat.emissive;
		text += "\t{\n\t\tblend\tadd\n";
		text += va( "\t\tmap\t\t%s\n", glowMap.c_str() );
		text += va( "\t\tcolor\t%.4f, %.4f, %.4f, 1\n", glow.x, glow.y, glow.z );
		text += "\t}\n";
	}

	text += "}\n\n";
	return text;
}

static bool WriteMaterials( const model_t& m, idList<material_t>& mats, idStrList& cacheIn, idStrList& cacheOut, idStrList& warnings, idStrList& writtenImages, bool& textChanged )
{
	writeContext_t ctx;
	ctx.name = m.name;
	ctx.texFolder = ModelFolder( m.name ) + "/textures";
	ctx.cacheIn = cacheIn;
	ctx.warnings = &warnings;

	idStr prefix = m.model;
	prefix.StripFileExtension();

	idStr text;
	text += va( "/*\n\tMaterials for the imported model \"%s\", written by the Daedalus editor.\n", m.name.c_str() );
	text += "\tThey're written again each time the model is brought in again, so changes made here\n";
	text += "\tdon't last: change the model, or make a material of your own with another name.\n*/\n\n";
	for( int i = 0; i < mats.Num(); i++ )
	{
		const idStr declName = prefix + "/" + MaterialPart( mats[i].name );
		text += MaterialText( ctx, declName, mats[i] );
	}
	cacheOut = ctx.cacheOut;
	writtenImages = ctx.writtenImages;

	const idStr file = MaterialFile( m.name );
	{
		// unchanged materials aren't written (or reloaded) again
		char* old = NULL;
		const int oldLength = fileSystem->ReadFile( file, ( void** )&old );
		textChanged = oldLength != text.Length() || old == NULL || memcmp( old, text.c_str(), text.Length() ) != 0;
		if( old != NULL )
		{
			fileSystem->FreeFile( old );
		}
		if( !textChanged )
		{
			common->Printf( "Import: materials unchanged, %d pictures written, %d unchanged\n", ctx.written, ctx.reused );
			return true;
		}
	}
	if( fileSystem->WriteFile( file, text.c_str(), text.Length(), "fs_basepath" ) != text.Length() )
	{
		warnings.Append( va( "Couldn't write %s.", file.c_str() ) );
		return false;
	}
	common->Printf( "Import: %d materials, %d pictures written, %d unchanged\n", mats.Num(), ctx.written, ctx.reused );
	return true;
}

/*
-------------------------------------------------------------------------------
	glTF

	Whatever it came as (.glb, or .gltf with its .bin and pictures beside it),
	the project gets one .glb with everything inside: one buffer holding all
	the data, and every picture stored in it. The engine reads paths in a
	.gltf from the top of the project, not from beside the file, and stops
	when one is missing, so a self-contained .glb is the safe form.
-------------------------------------------------------------------------------
*/

static const unsigned int GLB_MAGIC = 0x46546C67;	// "glTF"
static const unsigned int GLB_JSON = 0x4E4F534A;
static const unsigned int GLB_BIN = 0x004E4942;

static unsigned int ReadU32( const byte* p )
{
	return ( unsigned int )p[0] | ( ( unsigned int )p[1] << 8 ) | ( ( unsigned int )p[2] << 16 ) | ( ( unsigned int )p[3] << 24 );
}

static void AppendU32( idList<byte>& out, unsigned int v )
{
	out.Append( ( byte )( v & 0xff ) );
	out.Append( ( byte )( ( v >> 8 ) & 0xff ) );
	out.Append( ( byte )( ( v >> 16 ) & 0xff ) );
	out.Append( ( byte )( ( v >> 24 ) & 0xff ) );
}

static void Align4( idList<byte>& bin, byte pad )
{
	while( bin.Num() & 3 )
	{
		bin.Append( pad );
	}
}

struct gltfSource_t
{
	rapidjson::Document		doc;
	idList<byte>			bin;		// one buffer with all the data, after Flatten()
};

static bool ReadGltf( const char* osPath, gltfSource_t& src, idStr& error )
{
	idList<byte> file;
	if( !ReadOSFile( osPath, file ) || file.Num() == 0 )
	{
		error = "The file couldn't be read.";
		return false;
	}

	idStr json;
	idList<byte> glbBin;
	if( file.Num() >= 12 && ReadU32( file.Ptr() ) == GLB_MAGIC )
	{
		if( ReadU32( file.Ptr() + 4 ) != 2 )
		{
			error = "It's an old glTF 1 file; export it again as glTF 2.";
			return false;
		}
		int at = 12;
		while( at + 8 <= file.Num() )
		{
			const unsigned int length = ReadU32( file.Ptr() + at );
			const unsigned int type = ReadU32( file.Ptr() + at + 4 );
			if( at + 8 + ( int )length > file.Num() )
			{
				error = "The file is cut short (was it still being saved?).";
				return false;
			}
			if( type == GLB_JSON )
			{
				json = idStr( ( const char* )file.Ptr() + at + 8, 0, length );
			}
			else if( type == GLB_BIN && glbBin.Num() == 0 )
			{
				glbBin.SetNum( length );
				memcpy( glbBin.Ptr(), file.Ptr() + at + 8, length );
			}
			at += 8 + ( ( length + 3 ) & ~3u );
		}
	}
	else
	{
		json = idStr( ( const char* )file.Ptr(), 0, file.Num() );
	}

	src.doc.Parse( json.c_str() );
	if( src.doc.HasParseError() || !src.doc.IsObject() )
	{
		error = "The file isn't a glTF model that can be read (it may be damaged, or still being saved).";
		return false;
	}
	if( !src.doc.HasMember( "asset" ) || !src.doc["asset"].IsObject() || !src.doc["asset"].HasMember( "version" ) ||
			!src.doc["asset"]["version"].IsString() || src.doc["asset"]["version"].GetString()[0] != '2' )
	{
		error = "Only glTF 2 models can be brought in.";
		return false;
	}
	if( !src.doc.HasMember( "meshes" ) || !src.doc["meshes"].IsArray() || src.doc["meshes"].Size() == 0 )
	{
		error = "The file has no meshes in it.";
		return false;
	}

	// gather every buffer into one
	rapidjson::Document::AllocatorType& alloc = src.doc.GetAllocator();
	const idStr folder = OSFolderOf( osPath );
	idList<int> bufferBase;
	if( src.doc.HasMember( "buffers" ) && src.doc["buffers"].IsArray() )
	{
		rapidjson::Value& buffers = src.doc["buffers"];
		for( rapidjson::SizeType i = 0; i < buffers.Size(); i++ )
		{
			idList<byte> data;
			if( buffers[i].HasMember( "uri" ) && buffers[i]["uri"].IsString() )
			{
				const char* uri = buffers[i]["uri"].GetString();
				if( !DecodeDataUri( uri, data, NULL ) && !ReadOSFile( ResolveRelative( folder, uri ), data ) )
				{
					error = va( "The data file \"%s\" next to the model is missing.", uri );
					return false;
				}
			}
			else
			{
				data = glbBin;
			}
			Align4( src.bin, 0 );
			bufferBase.Append( src.bin.Num() );
			const int at = src.bin.Num();
			src.bin.SetNum( at + data.Num() );
			if( data.Num() > 0 )
			{
				memcpy( src.bin.Ptr() + at, data.Ptr(), data.Num() );
			}
		}
	}
	if( src.doc.HasMember( "bufferViews" ) && src.doc["bufferViews"].IsArray() )
	{
		rapidjson::Value& views = src.doc["bufferViews"];
		for( rapidjson::SizeType i = 0; i < views.Size(); i++ )
		{
			rapidjson::Value& v = views[i];
			const int buffer = v.HasMember( "buffer" ) && v["buffer"].IsInt() ? v["buffer"].GetInt() : 0;
			if( buffer < 0 || buffer >= bufferBase.Num() )
			{
				error = "The model points at data that isn't there.";
				return false;
			}
			const int offset = v.HasMember( "byteOffset" ) && v["byteOffset"].IsInt() ? v["byteOffset"].GetInt() : 0;
			if( v.HasMember( "buffer" ) )
			{
				v["buffer"].SetInt( 0 );
			}
			else
			{
				v.AddMember( "buffer", 0, alloc );
			}
			if( v.HasMember( "byteOffset" ) )
			{
				v["byteOffset"].SetInt( offset + bufferBase[buffer] );
			}
			else
			{
				v.AddMember( "byteOffset", offset + bufferBase[buffer], alloc );
			}
		}
	}

	// pictures stored as files beside the model go inside it
	if( src.doc.HasMember( "images" ) && src.doc["images"].IsArray() )
	{
		rapidjson::Value& images = src.doc["images"];
		for( rapidjson::SizeType i = 0; i < images.Size(); i++ )
		{
			rapidjson::Value& img = images[i];
			if( !img.HasMember( "uri" ) || !img["uri"].IsString() )
			{
				continue;
			}
			const char* uri = img["uri"].GetString();
			idList<byte> data;
			idStr mime;
			if( !DecodeDataUri( uri, data, &mime ) )
			{
				ReadOSFile( ResolveRelative( folder, uri ), data );
				idStr ext;
				idStr( uri ).ExtractFileExtension( ext );
				mime = ext.Icmp( "png" ) == 0 ? "image/png" : "image/jpeg";
			}
			img.RemoveMember( "uri" );
			if( data.Num() == 0 )
			{
				continue;		// a missing picture is reported when the material asks for it
			}
			Align4( src.bin, 0 );
			rapidjson::Value view( rapidjson::kObjectType );
			view.AddMember( "buffer", 0, alloc );
			view.AddMember( "byteOffset", src.bin.Num(), alloc );
			view.AddMember( "byteLength", data.Num(), alloc );
			if( !src.doc.HasMember( "bufferViews" ) )
			{
				src.doc.AddMember( "bufferViews", rapidjson::Value( rapidjson::kArrayType ), alloc );
			}
			src.doc["bufferViews"].PushBack( view, alloc );
			const int at = src.bin.Num();
			src.bin.SetNum( at + data.Num() );
			memcpy( src.bin.Ptr() + at, data.Ptr(), data.Num() );
			img.AddMember( "bufferView", ( int )src.doc["bufferViews"].Size() - 1, alloc );
			if( !img.HasMember( "mimeType" ) )
			{
				rapidjson::Value mimeValue( mime.c_str(), alloc );
				img.AddMember( "mimeType", mimeValue, alloc );
			}
		}
	}
	Align4( src.bin, 0 );

	// one buffer, inside the file
	rapidjson::Value buffers( rapidjson::kArrayType );
	rapidjson::Value buffer( rapidjson::kObjectType );
	buffer.AddMember( "byteLength", src.bin.Num(), alloc );
	buffers.PushBack( buffer, alloc );
	if( src.doc.HasMember( "buffers" ) )
	{
		src.doc["buffers"] = buffers;
	}
	else
	{
		src.doc.AddMember( "buffers", buffers, alloc );
	}
	return true;
}

static void WriteGlb( gltfSource_t& src, idList<byte>& out )
{
	// the engine's reader wants the buffers and their views before anything that uses them
	rapidjson::Document ordered;
	ordered.SetObject();
	rapidjson::Document::AllocatorType& alloc = ordered.GetAllocator();
	const char* first[] = { "asset", "buffers", "bufferViews" };
	for( int i = 0; i < 3; i++ )
	{
		if( src.doc.HasMember( first[i] ) )
		{
			rapidjson::Value key( first[i], alloc );
			rapidjson::Value value( src.doc[first[i]], alloc );
			ordered.AddMember( key, value, alloc );
		}
	}
	for( rapidjson::Value::ConstMemberIterator it = src.doc.MemberBegin(); it != src.doc.MemberEnd(); ++it )
	{
		const char* name = it->name.GetString();
		if( idStr::Cmp( name, "asset" ) == 0 || idStr::Cmp( name, "buffers" ) == 0 || idStr::Cmp( name, "bufferViews" ) == 0 )
		{
			continue;
		}
		rapidjson::Value key( name, alloc );
		rapidjson::Value value( it->value, alloc );
		ordered.AddMember( key, value, alloc );
	}

	rapidjson::StringBuffer sb;
	rapidjson::Writer<rapidjson::StringBuffer> writer( sb );
	ordered.Accept( writer );

	idList<byte> json;
	json.SetNum( ( int )sb.GetSize() );
	memcpy( json.Ptr(), sb.GetString(), sb.GetSize() );
	Align4( json, ' ' );

	out.Clear();
	AppendU32( out, GLB_MAGIC );
	AppendU32( out, 2 );
	AppendU32( out, 12 + 8 + json.Num() + ( src.bin.Num() > 0 ? 8 + src.bin.Num() : 0 ) );
	AppendU32( out, json.Num() );
	AppendU32( out, GLB_JSON );
	out.Append( json );
	if( src.bin.Num() > 0 )
	{
		AppendU32( out, src.bin.Num() );
		AppendU32( out, GLB_BIN );
		out.Append( src.bin );
	}
}

#define RAGDOLL_POSE "af_pose"	// the pose a ragdoll is set up from, as the game names it

/*
==============
Skeletons and ragdolls

A skinned glTF model keeps its skeleton. Daedalus adds a one-pose animation named
"af_pose" (the pose it was modelled in), which the game needs to set up a ragdoll,
and fills in the skin's root when the file leaves it out. A ragdoll is written on
request: bodies along the skeleton's longer bones, joined with cone-limited joints,
in the style of DOOM 3's own articulated figures.
==============
*/

// a node's transform as a 3x3 matrix (column vectors) and a translation
struct gltfXform_t
{
	float m[3][3];
	float t[3];
};

static void XformIdentity( gltfXform_t& x )
{
	memset( &x, 0, sizeof( x ) );
	x.m[0][0] = x.m[1][1] = x.m[2][2] = 1.0f;
}

// out = a * b: b's transform, then a's (a parent's transform times its child's)
static void XformMul( const gltfXform_t& a, const gltfXform_t& b, gltfXform_t& out )
{
	gltfXform_t r;
	for( int i = 0; i < 3; i++ )
	{
		for( int j = 0; j < 3; j++ )
		{
			r.m[i][j] = a.m[i][0] * b.m[0][j] + a.m[i][1] * b.m[1][j] + a.m[i][2] * b.m[2][j];
		}
		r.t[i] = a.m[i][0] * b.t[0] + a.m[i][1] * b.t[1] + a.m[i][2] * b.t[2] + a.t[i];
	}
	out = r;
}

static float JsonFloat( const rapidjson::Value& v, int i, float fallback )
{
	return ( v.IsArray() && ( int )v.Size() > i && v[i].IsNumber() ) ? ( float )v[i].GetDouble() : fallback;
}

// a rotation, as its three columns, to a quaternion (x y z w)
static void MatrixQuat( const float c[3][3], float q[4] )
{
	const float r00 = c[0][0], r11 = c[1][1], r22 = c[2][2];
	const float trace = r00 + r11 + r22;
	if( trace > 0.0f )
	{
		const float k = 0.5f / idMath::Sqrt( trace + 1.0f );
		q[3] = 0.25f / k;
		q[0] = ( c[1][2] - c[2][1] ) * k;
		q[1] = ( c[2][0] - c[0][2] ) * k;
		q[2] = ( c[0][1] - c[1][0] ) * k;
	}
	else if( r00 > r11 && r00 > r22 )
	{
		const float k = 2.0f * idMath::Sqrt( 1.0f + r00 - r11 - r22 );
		q[3] = ( c[1][2] - c[2][1] ) / k;
		q[0] = 0.25f * k;
		q[1] = ( c[1][0] + c[0][1] ) / k;
		q[2] = ( c[2][0] + c[0][2] ) / k;
	}
	else if( r11 > r22 )
	{
		const float k = 2.0f * idMath::Sqrt( 1.0f + r11 - r00 - r22 );
		q[3] = ( c[2][0] - c[0][2] ) / k;
		q[0] = ( c[1][0] + c[0][1] ) / k;
		q[1] = 0.25f * k;
		q[2] = ( c[2][1] + c[1][2] ) / k;
	}
	else
	{
		const float k = 2.0f * idMath::Sqrt( 1.0f + r22 - r00 - r11 );
		q[3] = ( c[0][1] - c[1][0] ) / k;
		q[0] = ( c[2][0] + c[0][2] ) / k;
		q[1] = ( c[2][1] + c[1][2] ) / k;
		q[2] = 0.25f * k;
	}
}

// a node's local translation, rotation (x y z w) and scale
static void NodeTRS( const rapidjson::Value& node, float t[3], float q[4], float s[3] )
{
	t[0] = t[1] = t[2] = 0.0f;
	q[0] = q[1] = q[2] = 0.0f;
	q[3] = 1.0f;
	s[0] = s[1] = s[2] = 1.0f;
	if( node.HasMember( "matrix" ) && node["matrix"].IsArray() && node["matrix"].Size() == 16 )
	{
		const rapidjson::Value& a = node["matrix"];
		float c[3][3];	// columns
		for( int col = 0; col < 3; col++ )
		{
			for( int row = 0; row < 3; row++ )
			{
				c[col][row] = JsonFloat( a, col * 4 + row, 0.0f );
			}
			s[col] = idMath::Sqrt( c[col][0] * c[col][0] + c[col][1] * c[col][1] + c[col][2] * c[col][2] );
			if( s[col] > 1e-8f )
			{
				c[col][0] /= s[col];
				c[col][1] /= s[col];
				c[col][2] /= s[col];
			}
			t[col] = JsonFloat( a, 12 + col, 0.0f );
		}
		MatrixQuat( c, q );
		return;
	}
	if( node.HasMember( "translation" ) )
	{
		for( int i = 0; i < 3; i++ )
		{
			t[i] = JsonFloat( node["translation"], i, 0.0f );
		}
	}
	if( node.HasMember( "rotation" ) )
	{
		for( int i = 0; i < 4; i++ )
		{
			q[i] = JsonFloat( node["rotation"], i, i == 3 ? 1.0f : 0.0f );
		}
	}
	if( node.HasMember( "scale" ) )
	{
		for( int i = 0; i < 3; i++ )
		{
			s[i] = JsonFloat( node["scale"], i, 1.0f );
		}
	}
}

static void MakeXform( const float t[3], const float q[4], const float s[3], gltfXform_t& x )
{
	const float X = q[0], Y = q[1], Z = q[2], W = q[3];
	const float r[3][3] =
	{
		{ 1 - 2 * ( Y * Y + Z * Z ), 2 * ( X * Y - Z * W ), 2 * ( X * Z + Y * W ) },
		{ 2 * ( X * Y + Z * W ), 1 - 2 * ( X * X + Z * Z ), 2 * ( Y * Z - X * W ) },
		{ 2 * ( X * Z - Y * W ), 2 * ( Y * Z + X * W ), 1 - 2 * ( X * X + Y * Y ) }
	};
	for( int i = 0; i < 3; i++ )
	{
		for( int j = 0; j < 3; j++ )
		{
			x.m[i][j] = r[i][j] * s[j];
		}
		x.t[i] = t[i];
	}
}

static void NodeXform( const rapidjson::Value& node, gltfXform_t& x )
{
	float t[3], q[4], s[3];
	NodeTRS( node, t, q, s );
	MakeXform( t, q, s, x );
}

// the skin's joints with their names, parents (among the joints) and positions in the model, in glTF units
struct skeleton_t
{
	idStrList		names;
	idList<int>		parents;	// index into the joints, -1 for a root
	idList<idVec3>	positions;
	idList<int>		nodes;		// the glTF node of each joint
};

static bool ReadSkeleton( const rapidjson::Document& doc, skeleton_t& skel, idStr& error )
{
	skel = skeleton_t();
	if( !doc.HasMember( "skins" ) || !doc["skins"].IsArray() || doc["skins"].Size() == 0 || !doc.HasMember( "nodes" ) || !doc["nodes"].IsArray() )
	{
		error = "It has no skeleton.";
		return false;
	}
	const rapidjson::Value& nodes = doc["nodes"];
	const int numNodes = ( int )nodes.Size();
	idList<int> nodeParent;
	nodeParent.SetNum( numNodes );
	for( int i = 0; i < numNodes; i++ )
	{
		nodeParent[i] = -1;
	}
	for( int i = 0; i < numNodes; i++ )
	{
		if( nodes[i].HasMember( "children" ) && nodes[i]["children"].IsArray() )
		{
			const rapidjson::Value& kids = nodes[i]["children"];
			for( rapidjson::SizeType k = 0; k < kids.Size(); k++ )
			{
				if( kids[k].IsInt() && kids[k].GetInt() >= 0 && kids[k].GetInt() < numNodes )
				{
					nodeParent[kids[k].GetInt()] = i;
				}
			}
		}
	}

	const rapidjson::Value& skin = doc["skins"][0];
	if( !skin.IsObject() || !skin.HasMember( "joints" ) || !skin["joints"].IsArray() || skin["joints"].Size() == 0 )
	{
		error = "Its skeleton has no bones.";
		return false;
	}
	const rapidjson::Value& joints = skin["joints"];
	for( rapidjson::SizeType j = 0; j < joints.Size(); j++ )
	{
		const int n = joints[j].IsInt() ? joints[j].GetInt() : -1;
		if( n < 0 || n >= numNodes )
		{
			error = "Its skeleton points at bones that aren't there.";
			return false;
		}
		skel.nodes.Append( n );
		const char* name = nodes[n].HasMember( "name" ) && nodes[n]["name"].IsString() ? nodes[n]["name"].GetString() : "";
		skel.names.Append( name );
	}
	for( int j = 0; j < skel.nodes.Num(); j++ )
	{
		// the nearest ancestor that is a joint
		int parent = -1;
		for( int n = nodeParent[skel.nodes[j]]; n >= 0 && parent < 0; n = nodeParent[n] )
		{
			parent = skel.nodes.FindIndex( n );
		}
		skel.parents.Append( parent );

		// where it is: its transform and every ancestor's
		gltfXform_t world;
		NodeXform( nodes[skel.nodes[j]], world );
		for( int n = nodeParent[skel.nodes[j]]; n >= 0; n = nodeParent[n] )
		{
			gltfXform_t local;
			NodeXform( nodes[n], local );
			XformMul( local, world, world );
		}
		skel.positions.Append( idVec3( world.t[0], world.t[1], world.t[2] ) );
	}
	return true;
}

static int AppendAccessor( gltfSource_t& src, const void* data, int bytes, int count, const char* type, const float* minValue = NULL, const float* maxValue = NULL, int componentType = 5126 )
{
	rapidjson::Document::AllocatorType& alloc = src.doc.GetAllocator();
	Align4( src.bin, 0 );
	rapidjson::Value view( rapidjson::kObjectType );
	view.AddMember( "buffer", 0, alloc );
	view.AddMember( "byteOffset", src.bin.Num(), alloc );
	view.AddMember( "byteLength", bytes, alloc );
	if( !src.doc.HasMember( "bufferViews" ) )
	{
		src.doc.AddMember( "bufferViews", rapidjson::Value( rapidjson::kArrayType ), alloc );
	}
	src.doc["bufferViews"].PushBack( view, alloc );
	const int at = src.bin.Num();
	src.bin.SetNum( at + bytes );
	memcpy( src.bin.Ptr() + at, data, bytes );

	rapidjson::Value acc( rapidjson::kObjectType );
	acc.AddMember( "bufferView", ( int )src.doc["bufferViews"].Size() - 1, alloc );
	acc.AddMember( "componentType", componentType, alloc );
	acc.AddMember( "count", count, alloc );
	rapidjson::Value typeValue( type, alloc );
	acc.AddMember( "type", typeValue, alloc );
	if( minValue != NULL && maxValue != NULL )
	{
		rapidjson::Value mn( rapidjson::kArrayType ), mx( rapidjson::kArrayType );
		mn.PushBack( *minValue, alloc );
		mx.PushBack( *maxValue, alloc );
		acc.AddMember( "min", mn, alloc );
		acc.AddMember( "max", mx, alloc );
	}
	if( !src.doc.HasMember( "accessors" ) )
	{
		src.doc.AddMember( "accessors", rapidjson::Value( rapidjson::kArrayType ), alloc );
	}
	src.doc["accessors"].PushBack( acc, alloc );
	return ( int )src.doc["accessors"].Size() - 1;
}

static void AddSampler( rapidjson::Value& anim, rapidjson::Document::AllocatorType& alloc, int input, int output, int node, const char* path )
{
	rapidjson::Value sampler( rapidjson::kObjectType );
	sampler.AddMember( "input", input, alloc );
	sampler.AddMember( "output", output, alloc );
	sampler.AddMember( "interpolation", "LINEAR", alloc );
	anim["samplers"].PushBack( sampler, alloc );

	rapidjson::Value target( rapidjson::kObjectType );
	target.AddMember( "node", node, alloc );
	rapidjson::Value pathValue( path, alloc );
	target.AddMember( "path", pathValue, alloc );
	rapidjson::Value channel( rapidjson::kObjectType );
	channel.AddMember( "sampler", ( int )anim["samplers"].Size() - 1, alloc );
	channel.AddMember( "target", target, alloc );
	anim["channels"].PushBack( channel, alloc );
}

// the engine applies a model's size inside its skeleton's rotations, which only works at
// size 1, so a skinned model is made the right size here and loaded at size 1: every node's
// position, the mesh positions, the skin's bind matrices and animated positions
static void ScaleFloats( gltfSource_t& src, int accessor, const int* components, int numComponents, float scale )
{
	const rapidjson::Value& accs = src.doc["accessors"];
	if( accessor < 0 || accessor >= ( int )accs.Size() )
	{
		return;
	}
	rapidjson::Value& acc = src.doc["accessors"][accessor];
	if( !acc.HasMember( "bufferView" ) || !acc["bufferView"].IsInt() || acc.HasMember( "sparse" ) ||
			!acc.HasMember( "componentType" ) || acc["componentType"].GetInt() != 5126 || !acc.HasMember( "count" ) )
	{
		return;
	}
	const rapidjson::Value& view = src.doc["bufferViews"][acc["bufferView"].GetInt()];
	const char* type = acc.HasMember( "type" ) && acc["type"].IsString() ? acc["type"].GetString() : "SCALAR";
	const int width = !idStr::Cmp( type, "VEC2" ) ? 2 : !idStr::Cmp( type, "VEC3" ) ? 3 : !idStr::Cmp( type, "VEC4" ) ? 4 : !idStr::Cmp( type, "MAT4" ) ? 16 : 1;
	const int stride = view.HasMember( "byteStride" ) && view["byteStride"].IsInt() ? view["byteStride"].GetInt() : width * 4;
	const int start = ( view.HasMember( "byteOffset" ) ? view["byteOffset"].GetInt() : 0 ) + ( acc.HasMember( "byteOffset" ) ? acc["byteOffset"].GetInt() : 0 );
	const int count = acc["count"].GetInt();
	for( int i = 0; i < count; i++ )
	{
		for( int c = 0; c < numComponents; c++ )
		{
			const int at = start + i * stride + components[c] * 4;
			if( at + 4 > src.bin.Num() )
			{
				return;
			}
			float v;
			memcpy( &v, src.bin.Ptr() + at, 4 );
			v *= scale;
			memcpy( src.bin.Ptr() + at, &v, 4 );
		}
	}
	const char* bounds[2] = { "min", "max" };
	for( int b = 0; b < 2; b++ )
	{
		if( acc.HasMember( bounds[b] ) && acc[bounds[b]].IsArray() )
		{
			rapidjson::Value& m = acc[bounds[b]];
			for( int c = 0; c < numComponents; c++ )
			{
				if( components[c] < ( int )m.Size() && m[components[c]].IsNumber() )
				{
					m[components[c]].SetDouble( m[components[c]].GetDouble() * scale );
				}
			}
		}
	}
}

static void BakeSkinnedScale( gltfSource_t& src, float scale )
{
	if( scale == 1.0f )
	{
		return;
	}
	static const int xyz[3] = { 0, 1, 2 };
	static const int matrixTranslation[3] = { 12, 13, 14 };
	rapidjson::Document::AllocatorType& alloc = src.doc.GetAllocator();
	if( src.doc.HasMember( "nodes" ) && src.doc["nodes"].IsArray() )
	{
		rapidjson::Value& nodes = src.doc["nodes"];
		for( rapidjson::SizeType i = 0; i < nodes.Size(); i++ )
		{
			if( nodes[i].HasMember( "translation" ) && nodes[i]["translation"].IsArray() )
			{
				for( rapidjson::SizeType k = 0; k < nodes[i]["translation"].Size(); k++ )
				{
					nodes[i]["translation"][k].SetDouble( nodes[i]["translation"][k].GetDouble() * scale );
				}
			}
			if( nodes[i].HasMember( "matrix" ) && nodes[i]["matrix"].IsArray() && nodes[i]["matrix"].Size() == 16 )
			{
				for( int k = 12; k < 15; k++ )
				{
					nodes[i]["matrix"][k].SetDouble( nodes[i]["matrix"][k].GetDouble() * scale );
				}
			}
		}
	}
	idList<int> done;
	if( src.doc.HasMember( "meshes" ) && src.doc["meshes"].IsArray() )
	{
		const rapidjson::Value& meshes = src.doc["meshes"];
		for( rapidjson::SizeType i = 0; i < meshes.Size(); i++ )
		{
			if( !meshes[i].HasMember( "primitives" ) || !meshes[i]["primitives"].IsArray() )
			{
				continue;
			}
			const rapidjson::Value& prims = meshes[i]["primitives"];
			for( rapidjson::SizeType k = 0; k < prims.Size(); k++ )
			{
				if( prims[k].HasMember( "attributes" ) && prims[k]["attributes"].HasMember( "POSITION" ) && prims[k]["attributes"]["POSITION"].IsInt() )
				{
					const int a = prims[k]["attributes"]["POSITION"].GetInt();
					if( done.FindIndex( a ) < 0 && done.Append( a ) >= 0 )
					{
						ScaleFloats( src, a, xyz, 3, scale );
					}
				}
			}
		}
	}
	if( src.doc.HasMember( "skins" ) && src.doc["skins"].IsArray() )
	{
		const rapidjson::Value& skins = src.doc["skins"];
		for( rapidjson::SizeType i = 0; i < skins.Size(); i++ )
		{
			if( skins[i].HasMember( "inverseBindMatrices" ) && skins[i]["inverseBindMatrices"].IsInt() )
			{
				const int a = skins[i]["inverseBindMatrices"].GetInt();
				if( done.FindIndex( a ) < 0 && done.Append( a ) >= 0 )
				{
					ScaleFloats( src, a, matrixTranslation, 3, scale );
				}
			}
		}
	}
	if( src.doc.HasMember( "animations" ) && src.doc["animations"].IsArray() )
	{
		const rapidjson::Value& anims = src.doc["animations"];
		for( rapidjson::SizeType i = 0; i < anims.Size(); i++ )
		{
			if( !anims[i].HasMember( "channels" ) || !anims[i].HasMember( "samplers" ) )
			{
				continue;
			}
			const rapidjson::Value& channels = anims[i]["channels"];
			const rapidjson::Value& samplers = anims[i]["samplers"];
			for( rapidjson::SizeType c = 0; c < channels.Size(); c++ )
			{
				const rapidjson::Value& target = channels[c]["target"];
				if( !target.HasMember( "path" ) || !target["path"].IsString() || idStr::Cmp( target["path"].GetString(), "translation" ) != 0 )
				{
					continue;
				}
				const int sampler = channels[c]["sampler"].GetInt();
				if( sampler >= 0 && sampler < ( int )samplers.Size() && samplers[sampler]["output"].IsInt() )
				{
					const int a = samplers[sampler]["output"].GetInt();
					if( done.FindIndex( a ) < 0 && done.Append( a ) >= 0 )
					{
						ScaleFloats( src, a, xyz, 3, scale );
					}
				}
			}
		}
	}
	( void )alloc;
}

// the size a model is loaded at: skinned glTF models are made the right size when brought in
static float LoadScale( const model_t& m )
{
	return m.skinned && m.sourceType != "fbx" && m.sourceType != "obj" ? 1.0f : MadeInScale( m.madeIn, m.customScale );
}

// does the skeleton have the "origin" joint DOOM 3's figures hang from?
static bool HasOriginJoint( const skeleton_t& skel )
{
	for( int j = 0; j < skel.names.Num(); j++ )
	{
		if( skel.names[j] == "origin" )
		{
			return true;
		}
	}
	return false;
}

// for a skinned model: a node above the top bone and the skin's root when the file leaves
// them out, joints as translation, rotation and scale (animations can't move a matrix), and
// the "af_pose" animation a ragdoll is set up from. Returns true when the engine should add
// an "origin" joint above the skeleton (the game's ragdolls hang from one).
static bool PrepareSkeleton( gltfSource_t& src, idStrList& warnings )
{
	rapidjson::Document::AllocatorType& alloc = src.doc.GetAllocator();
	skeleton_t skel;
	idStr error;
	if( !ReadSkeleton( src.doc, skel, error ) )
	{
		return false;
	}
	rapidjson::Value& nodes = src.doc["nodes"];

	// the engine puts its origin joint under the node holding the top bone, so there must be one
	for( int j = 0; j < skel.nodes.Num(); j++ )
	{
		if( skel.parents[j] >= 0 )
		{
			continue;
		}
		const int top = skel.nodes[j];
		bool held = false;
		for( rapidjson::SizeType i = 0; i < nodes.Size() && !held; i++ )
		{
			if( nodes[i].HasMember( "children" ) && nodes[i]["children"].IsArray() )
			{
				for( rapidjson::SizeType k = 0; k < nodes[i]["children"].Size(); k++ )
				{
					held |= nodes[i]["children"][k].IsInt() && nodes[i]["children"][k].GetInt() == top;
				}
			}
		}
		if( held )
		{
			continue;
		}
		const int holder = ( int )nodes.Size();
		rapidjson::Value node( rapidjson::kObjectType );
		node.AddMember( "name", "Armature", alloc );
		rapidjson::Value kids( rapidjson::kArrayType );
		kids.PushBack( top, alloc );
		node.AddMember( "children", kids, alloc );
		nodes.PushBack( node, alloc );
		if( src.doc.HasMember( "scenes" ) && src.doc["scenes"].IsArray() )
		{
			rapidjson::Value& scenes = src.doc["scenes"];
			for( rapidjson::SizeType sc = 0; sc < scenes.Size(); sc++ )
			{
				if( scenes[sc].HasMember( "nodes" ) && scenes[sc]["nodes"].IsArray() )
				{
					for( rapidjson::SizeType k = 0; k < scenes[sc]["nodes"].Size(); k++ )
					{
						if( scenes[sc]["nodes"][k].IsInt() && scenes[sc]["nodes"][k].GetInt() == top )
						{
							scenes[sc]["nodes"][k].SetInt( holder );
						}
					}
				}
			}
		}
	}
	rapidjson::Value& skin = src.doc["skins"][0];
	const bool addOrigin = !HasOriginJoint( skel );

	// the engine looks for the skeleton's root by the skin's name when it isn't given
	if( !skin.HasMember( "skeleton" ) )
	{
		const char* skinName = skin.HasMember( "name" ) && skin["name"].IsString() ? skin["name"].GetString() : "";
		bool named = false;
		for( rapidjson::SizeType i = 0; i < nodes.Size() && skinName[0] != '\0'; i++ )
		{
			named |= nodes[i].HasMember( "name" ) && nodes[i]["name"].IsString() && idStr::Cmp( nodes[i]["name"].GetString(), skinName ) == 0;
		}
		if( !named )
		{
			// the node holding the top bone (the armature), or the top bone itself
			int top = skel.nodes[0];
			for( int j = 0; j < skel.nodes.Num(); j++ )
			{
				if( skel.parents[j] < 0 )
				{
					top = skel.nodes[j];
					break;
				}
			}
			int holder = -1;
			for( rapidjson::SizeType i = 0; i < nodes.Size() && holder < 0; i++ )
			{
				if( nodes[i].HasMember( "children" ) && nodes[i]["children"].IsArray() )
				{
					for( rapidjson::SizeType k = 0; k < nodes[i]["children"].Size(); k++ )
					{
						if( nodes[i]["children"][k].IsInt() && nodes[i]["children"][k].GetInt() == top )
						{
							holder = ( int )i;
						}
					}
				}
			}
			skin.AddMember( "skeleton", holder >= 0 ? holder : top, alloc );
		}
	}

	// matrices to translation, rotation and scale
	for( int j = 0; j < skel.nodes.Num(); j++ )
	{
		rapidjson::Value& node = nodes[skel.nodes[j]];
		if( !node.HasMember( "matrix" ) )
		{
			continue;
		}
		float t[3], q[4], s[3];
		NodeTRS( node, t, q, s );
		node.RemoveMember( "matrix" );
		rapidjson::Value tv( rapidjson::kArrayType ), qv( rapidjson::kArrayType ), sv( rapidjson::kArrayType );
		for( int i = 0; i < 3; i++ )
		{
			tv.PushBack( t[i], alloc );
			sv.PushBack( s[i], alloc );
		}
		for( int i = 0; i < 4; i++ )
		{
			qv.PushBack( q[i], alloc );
		}
		node.AddMember( "translation", tv, alloc );
		node.AddMember( "rotation", qv, alloc );
		node.AddMember( "scale", sv, alloc );
	}

	// the pose it was modelled in, as a short animation
	if( src.doc.HasMember( "animations" ) && src.doc["animations"].IsArray() )
	{
		const rapidjson::Value& anims = src.doc["animations"];
		for( rapidjson::SizeType i = 0; i < anims.Size(); i++ )
		{
			if( anims[i].HasMember( "name" ) && anims[i]["name"].IsString() && idStr::Cmp( anims[i]["name"].GetString(), RAGDOLL_POSE ) == 0 )
			{
				return addOrigin;		// the model has its own
			}
		}
	}
	const float times[2] = { 0.0f, 1.0f / 24.0f };
	const int input = AppendAccessor( src, times, sizeof( times ), 2, "SCALAR", &times[0], &times[1] );
	rapidjson::Value anim( rapidjson::kObjectType );
	anim.AddMember( "name", RAGDOLL_POSE, alloc );
	anim.AddMember( "samplers", rapidjson::Value( rapidjson::kArrayType ), alloc );
	anim.AddMember( "channels", rapidjson::Value( rapidjson::kArrayType ), alloc );
	for( int j = 0; j < skel.nodes.Num(); j++ )
	{
		float t[3], q[4], s[3];
		NodeTRS( nodes[skel.nodes[j]], t, q, s );
		const float tt[6] = { t[0], t[1], t[2], t[0], t[1], t[2] };
		const float qq[8] = { q[0], q[1], q[2], q[3], q[0], q[1], q[2], q[3] };
		const float ss[6] = { s[0], s[1], s[2], s[0], s[1], s[2] };
		AddSampler( anim, alloc, input, AppendAccessor( src, tt, sizeof( tt ), 2, "VEC3" ), skel.nodes[j], "translation" );
		AddSampler( anim, alloc, input, AppendAccessor( src, qq, sizeof( qq ), 2, "VEC4" ), skel.nodes[j], "rotation" );
		AddSampler( anim, alloc, input, AppendAccessor( src, ss, sizeof( ss ), 2, "VEC3" ), skel.nodes[j], "scale" );
	}
	if( !src.doc.HasMember( "animations" ) || !src.doc["animations"].IsArray() )
	{
		if( src.doc.HasMember( "animations" ) )
		{
			src.doc.RemoveMember( "animations" );
		}
		src.doc.AddMember( "animations", rapidjson::Value( rapidjson::kArrayType ), alloc );
	}
	src.doc["animations"].PushBack( anim, alloc );
	Align4( src.bin, 0 );
	src.doc["buffers"][0]["byteLength"].SetInt( src.bin.Num() );
	return addOrigin;
}

// the bytes of a picture a material uses, by texture index
static bool GltfTextureBytes( gltfSource_t& src, const rapidjson::Value& info, imageSource_t& out )
{
	if( !info.IsObject() || !info.HasMember( "index" ) || !info["index"].IsInt() )
	{
		return false;
	}
	const rapidjson::Value& d = src.doc;
	const int tex = info["index"].GetInt();
	if( !d.HasMember( "textures" ) || tex < 0 || tex >= ( int )d["textures"].Size() )
	{
		return false;
	}
	const rapidjson::Value& t = d["textures"][tex];
	if( !t.HasMember( "source" ) || !t["source"].IsInt() )
	{
		return false;
	}
	const int image = t["source"].GetInt();
	if( !d.HasMember( "images" ) || image < 0 || image >= ( int )d["images"].Size() )
	{
		return false;
	}
	const rapidjson::Value& img = d["images"][image];
	out.file = img.HasMember( "name" ) && img["name"].IsString() ? img["name"].GetString() : va( "picture %d", image );
	if( !img.HasMember( "bufferView" ) || !img["bufferView"].IsInt() )
	{
		return false;
	}
	const rapidjson::Value& view = d["bufferViews"][img["bufferView"].GetInt()];
	const int offset = view.HasMember( "byteOffset" ) ? view["byteOffset"].GetInt() : 0;
	const int length = view["byteLength"].GetInt();
	if( offset < 0 || offset + length > src.bin.Num() )
	{
		return false;
	}
	out.bytes.SetNum( length );
	memcpy( out.bytes.Ptr(), src.bin.Ptr() + offset, length );
	return true;
}

static float JsonFloat( const rapidjson::Value& v, const char* key, float def )
{
	return v.IsObject() && v.HasMember( key ) && v[key].IsNumber() ? v[key].GetDouble() : def;
}

static void GltfMaterials( gltfSource_t& src, idList<material_t>& mats, idStrList& warnings )
{
	const rapidjson::Value& d = src.doc;
	if( !d.HasMember( "materials" ) || !d["materials"].IsArray() )
	{
		return;
	}
	const rapidjson::Value& list = d["materials"];
	for( rapidjson::SizeType i = 0; i < list.Size(); i++ )
	{
		const rapidjson::Value& m = list[i];
		material_t& mat = mats.Alloc();
		mat.name = m.HasMember( "name" ) && m["name"].IsString() && m["name"].GetString()[0] ? m["name"].GetString() : va( "material_%d", ( int )i );

		if( m.HasMember( "pbrMetallicRoughness" ) && m["pbrMetallicRoughness"].IsObject() )
		{
			const rapidjson::Value& pbr = m["pbrMetallicRoughness"];
			if( pbr.HasMember( "baseColorFactor" ) && pbr["baseColorFactor"].IsArray() && pbr["baseColorFactor"].Size() == 4 )
			{
				for( int c = 0; c < 4; c++ )
				{
					mat.baseColor[c] = pbr["baseColorFactor"][c].GetDouble();
				}
			}
			mat.metal = JsonFloat( pbr, "metallicFactor", 1.0f );
			mat.rough = JsonFloat( pbr, "roughnessFactor", 1.0f );
			if( pbr.HasMember( "baseColorTexture" ) && !GltfTextureBytes( src, pbr["baseColorTexture"], mat.base ) )
			{
				warnings.Append( va( "The colour picture for \"%s\" isn't in the model.", mat.name.c_str() ) );
			}
			if( pbr.HasMember( "metallicRoughnessTexture" ) )
			{
				GltfTextureBytes( src, pbr["metallicRoughnessTexture"], mat.metalRough );
			}
		}
		if( m.HasMember( "normalTexture" ) )
		{
			GltfTextureBytes( src, m["normalTexture"], mat.normal );
		}
		if( m.HasMember( "occlusionTexture" ) )
		{
			GltfTextureBytes( src, m["occlusionTexture"], mat.occlusion );
		}
		if( m.HasMember( "emissiveTexture" ) )
		{
			GltfTextureBytes( src, m["emissiveTexture"], mat.emissiveMap );
		}
		if( m.HasMember( "emissiveFactor" ) && m["emissiveFactor"].IsArray() && m["emissiveFactor"].Size() == 3 )
		{
			for( int c = 0; c < 3; c++ )
			{
				mat.emissive[c] = m["emissiveFactor"][c].GetDouble();
			}
		}
		if( m.HasMember( "alphaMode" ) && m["alphaMode"].IsString() )
		{
			mat.alphaMask = idStr::Icmp( m["alphaMode"].GetString(), "MASK" ) == 0;
			mat.alphaBlend = idStr::Icmp( m["alphaMode"].GetString(), "BLEND" ) == 0;
		}
		mat.alphaCutoff = JsonFloat( m, "alphaCutoff", 0.5f );
		mat.twoSided = m.HasMember( "doubleSided" ) && m["doubleSided"].IsBool() && m["doubleSided"].GetBool();
	}
}

/*
-------------------------------------------------------------------------------
	OBJ

	OBJ files stand Y up (Blender's default export), the game stands Z up, so
	the copy is turned to match and scaled to game units. Its materials come
	from the .mtl file beside it.
-------------------------------------------------------------------------------
*/

static idStr RestOfLine( const char* line, int skip )
{
	idStr rest = line + skip;
	rest.StripLeading( ' ' );
	rest.StripLeading( '\t' );
	rest.StripTrailingWhitespace();
	return rest;
}

// a map line in an .mtl ends in the file name, after any options such as "-bm 1.0"
static idStr MtlMapFile( const idStr& rest )
{
	idStrList words;
	idStr word;
	for( int i = 0; i <= rest.Length(); i++ )
	{
		const char c = i < rest.Length() ? rest[i] : ' ';
		if( c == ' ' || c == '\t' )
		{
			if( word.Length() > 0 )
			{
				words.Append( word );
				word.Clear();
			}
		}
		else
		{
			word += c;
		}
	}
	// skip options and their values; what's left (the file name may hold spaces) is the file
	int i = 0;
	while( i < words.Num() && words[i][0] == '-' )
	{
		const idStr opt = words[i];
		int values = 1;
		if( opt == "-o" || opt == "-s" || opt == "-t" )
		{
			values = 3;
		}
		else if( opt == "-mm" )
		{
			values = 2;
		}
		i += 1 + values;
	}
	idStr file;
	for( ; i < words.Num(); i++ )
	{
		if( file.Length() > 0 )
		{
			file += ' ';
		}
		file += words[i];
	}
	return file;
}

static void ReadMtl( const idStr& mtlPath, idList<material_t>& mats, idStrList& warnings )
{
	idList<byte> bytes;
	if( !ReadOSFile( mtlPath, bytes ) )
	{
		warnings.Append( "The .mtl file with the model's materials is missing, so it's plain white." );
		return;
	}
	bytes.Append( 0 );
	const idStr folder = OSFolderOf( mtlPath );
	material_t* mat = NULL;
	float specularExponent = -1.0f;

	auto loadMap = [&]( const idStr & rest, imageSource_t & dest )
	{
		const idStr file = MtlMapFile( rest );
		dest.file = file;
		if( !ReadOSFile( ResolveRelative( folder, file ), dest.bytes ) )
		{
			warnings.Append( va( "The picture \"%s\" isn't next to the model.", file.c_str() ) );
		}
	};
	auto finish = [&]()
	{
		if( mat != NULL && specularExponent >= 0.0f && !mat->roughOnly.Valid() && mat->rough == 1.0f )
		{
			// Blender writes roughness r as Ns = (1 - r)^2 * 1000
			mat->rough = 1.0f - idMath::Sqrt( idMath::ClampFloat( 0.0f, 1000.0f, specularExponent ) / 1000.0f );
		}
		specularExponent = -1.0f;
	};

	idStr text = ( const char* )bytes.Ptr();
	int start = 0;
	while( start < text.Length() )
	{
		int end = text.Find( '\n', start );
		if( end < 0 )
		{
			end = text.Length();
		}
		idStr line( text, start, end );
		start = end + 1;
		line.StripTrailingWhitespace();
		line.StripLeading( ' ' );
		line.StripLeading( '\t' );
		if( line.IsEmpty() || line[0] == '#' )
		{
			continue;
		}
		idStr key = line;
		int space = line.Find( ' ' );
		const int tab = line.Find( '\t' );
		if( space < 0 || ( tab >= 0 && tab < space ) )
		{
			space = tab;
		}
		key.CapLength( space >= 0 ? space : line.Length() );
		const idStr rest = RestOfLine( line, key.Length() );

		if( key.Icmp( "newmtl" ) == 0 )
		{
			finish();
			mat = &mats.Alloc();
			mat->name = rest;
			mat->metal = 0.0f;		// OBJ has no metal unless it says so
			mat->rough = 1.0f;
			continue;
		}
		if( mat == NULL )
		{
			continue;
		}
		idLexer src( rest.c_str(), rest.Length(), "mtl", LEXFL_NOERRORS | LEXFL_NOWARNINGS );
		if( key.Icmp( "Kd" ) == 0 )
		{
			mat->baseColor.x = src.ParseFloat();
			mat->baseColor.y = src.ParseFloat();
			mat->baseColor.z = src.ParseFloat();
		}
		else if( key.Icmp( "d" ) == 0 )
		{
			mat->baseColor.w = src.ParseFloat();
		}
		else if( key.Icmp( "Tr" ) == 0 )
		{
			mat->baseColor.w = 1.0f - src.ParseFloat();
		}
		else if( key.Icmp( "Ns" ) == 0 )
		{
			specularExponent = src.ParseFloat();
		}
		else if( key.Icmp( "Pr" ) == 0 )
		{
			mat->rough = src.ParseFloat();
			specularExponent = -1.0f;
		}
		else if( key.Icmp( "Pm" ) == 0 )
		{
			mat->metal = src.ParseFloat();
		}
		else if( key.Icmp( "Ke" ) == 0 )
		{
			mat->emissive.x = src.ParseFloat();
			mat->emissive.y = src.ParseFloat();
			mat->emissive.z = src.ParseFloat();
		}
		else if( key.Icmp( "map_Kd" ) == 0 )
		{
			loadMap( rest, mat->base );
		}
		else if( key.Icmp( "map_Bump" ) == 0 || key.Icmp( "bump" ) == 0 || key.Icmp( "norm" ) == 0 )
		{
			loadMap( rest, mat->normal );
		}
		else if( key.Icmp( "map_Pr" ) == 0 )
		{
			loadMap( rest, mat->roughOnly );
			mat->rough = 1.0f;
			specularExponent = -1.0f;
		}
		else if( key.Icmp( "map_Pm" ) == 0 )
		{
			loadMap( rest, mat->metalOnly );
			mat->metal = 1.0f;
		}
		else if( key.Icmp( "map_Ke" ) == 0 )
		{
			loadMap( rest, mat->emissiveMap );
		}
		else if( key.Icmp( "map_d" ) == 0 )
		{
			mat->alphaMask = true;
		}
	}
	finish();
	for( int i = 0; i < mats.Num(); i++ )
	{
		if( mats[i].baseColor.w < 0.99f )
		{
			mats[i].alphaBlend = true;
		}
	}
}

// one corner of an OBJ face: v, vt and vn indices (0-based; -1 when missing)
struct objCorner_t
{
	int v = -1, vt = -1, vn = -1;
};

// "12", "12/3", "12//7", "12/3/7"; negative numbers count back from the end
static bool ParseObjCorner( const idStr& word, int numV, int numVt, int numVn, objCorner_t& c )
{
	int values[3] = { 0, 0, 0 };
	bool have[3] = { false, false, false };
	int part = 0;
	idStr digits;
	for( int i = 0; i <= word.Length(); i++ )
	{
		const char ch = i < word.Length() ? word[i] : '/';
		if( ch == '/' )
		{
			if( digits.Length() > 0 && part < 3 )
			{
				values[part] = atoi( digits );
				have[part] = true;
			}
			digits.Clear();
			part++;
		}
		else
		{
			digits += ch;
		}
	}
	auto resolve = []( int value, int count )
	{
		return value > 0 ? value - 1 : count + value;
	};
	if( !have[0] )
	{
		return false;
	}
	c.v = resolve( values[0], numV );
	c.vt = have[1] ? resolve( values[1], numVt ) : -1;
	c.vn = have[2] ? resolve( values[2], numVn ) : -1;
	return c.v >= 0 && c.v < numV && c.vt < numVt && c.vn < numVn;
}

/*
The engine's OBJ reader takes only triangles written v/vt/vn and stops at
anything else, so the copy is written in exactly that form: faces are split
into triangles, a missing texture coordinate points at a spare (0, 0), and a
missing normal gets the face's own. Each material is its own object, because
the reader gives an object the material in use when the object ends.
*/
static bool ConvertObj( const char* osPath, const model_t& m, float scale, idStr& out, idList<material_t>& mats, int& meshes, idStrList& warnings, idStr& error )
{
	idList<byte> bytes;
	if( !ReadOSFile( osPath, bytes ) || bytes.Num() == 0 )
	{
		error = "The file couldn't be read.";
		return false;
	}
	bytes.Append( 0 );
	const idStr text = ( const char* )bytes.Ptr();
	const idStr folder = OSFolderOf( osPath );

	idStr prefix = m.model;
	prefix.StripFileExtension();

	// Y up to Z up (undoing what Blender's OBJ export does), then the extra turn
	const idMat3 turn = idAngles( 0.0f, m.turn, 0.0f ).ToMat3();
	idList<idVec3> verts, normals;
	idList<idVec2> texCoords;
	struct objFace_t
	{
		int material;
		objCorner_t corners[3];
	};
	idList<objFace_t> faces;
	idStrList usedMaterials;
	int current = -1;
	int skipped = 0;
	idStrList groups;

	int start = 0;
	while( start < text.Length() )
	{
		int end = text.Find( '\n', start );
		if( end < 0 )
		{
			end = text.Length();
		}
		idStr line( text, start, end );
		start = end + 1;
		line.StripTrailingWhitespace();
		line.StripLeading( ' ' );
		line.StripLeading( '\t' );

		if( line.Cmpn( "v ", 2 ) == 0 || line.Cmpn( "vn ", 3 ) == 0 || line.Cmpn( "vt ", 3 ) == 0 )
		{
			const int skip = line[1] == ' ' ? 2 : 3;
			idLexer src( line.c_str() + skip, line.Length() - skip, "obj", LEXFL_NOERRORS | LEXFL_NOWARNINGS );
			const float x = src.ParseFloat();
			const float y = src.ParseFloat();
			if( line[1] == 't' )
			{
				texCoords.Append( idVec2( x, y ) );
				continue;
			}
			const float z = src.ParseFloat();
			idVec3 v( x, -z, y );
			v = v * turn;
			if( line[1] == 'n' )
			{
				v.Normalize();
				normals.Append( v );
			}
			else
			{
				verts.Append( v * scale );
			}
		}
		else if( line.Cmpn( "usemtl", 6 ) == 0 )
		{
			const idStr name = RestOfLine( line, 6 );
			current = usedMaterials.FindIndex( name );
			if( current < 0 )
			{
				current = usedMaterials.Append( name );
			}
		}
		else if( line.Cmpn( "mtllib", 6 ) == 0 )
		{
			ReadMtl( ResolveRelative( folder, RestOfLine( line, 6 ) ), mats, warnings );
		}
		else if( line.Cmpn( "o ", 2 ) == 0 || line.Cmpn( "g ", 2 ) == 0 )
		{
			const idStr name = RestOfLine( line, 2 );
			if( groups.FindIndex( name ) < 0 )
			{
				groups.Append( name );
			}
		}
		else if( line.Cmpn( "f ", 2 ) == 0 )
		{
			idStrList words;
			idStr word;
			const idStr rest = RestOfLine( line, 2 );
			for( int i = 0; i <= rest.Length(); i++ )
			{
				const char c = i < rest.Length() ? rest[i] : ' ';
				if( c == ' ' || c == '\t' )
				{
					if( word.Length() > 0 )
					{
						words.Append( word );
						word.Clear();
					}
				}
				else
				{
					word += c;
				}
			}
			idList<objCorner_t> corners;
			bool ok = words.Num() >= 3;
			for( int i = 0; i < words.Num() && ok; i++ )
			{
				objCorner_t c;
				ok = ParseObjCorner( words[i], verts.Num(), texCoords.Num(), normals.Num(), c );
				corners.Append( c );
			}
			if( !ok )
			{
				skipped++;
				continue;
			}
			if( current < 0 )
			{
				current = usedMaterials.Append( "default" );
			}
			// a fan of triangles; corners without a normal get the face's
			for( int i = 1; i + 1 < corners.Num(); i++ )
			{
				objFace_t& f = faces.Alloc();
				f.material = current;
				f.corners[0] = corners[0];
				f.corners[1] = corners[i];
				f.corners[2] = corners[i + 1];
				const idVec3& a = verts[f.corners[0].v];
				idVec3 n = ( verts[f.corners[1].v] - a ).Cross( verts[f.corners[2].v] - a );
				const bool needNormal = f.corners[0].vn < 0 || f.corners[1].vn < 0 || f.corners[2].vn < 0;
				if( needNormal )
				{
					if( n.Normalize() == 0.0f )
					{
						n.Set( 0, 0, 1 );
					}
					const int index = normals.Append( n );
					for( int k = 0; k < 3; k++ )
					{
						if( f.corners[k].vn < 0 )
						{
							f.corners[k].vn = index;
						}
					}
				}
			}
		}
		// everything else (comments, s, l, ...) is left out: the reader wouldn't take it
	}
	if( faces.Num() == 0 )
	{
		error = "The file has no faces in it.";
		return false;
	}
	if( skipped > 0 )
	{
		warnings.Append( va( "%d faces in the file couldn't be read and were left out.", skipped ) );
	}
	meshes = Max( groups.Num(), 1 );

	const int spareTexCoord = texCoords.Append( idVec2( 0, 0 ) );
	out = va( "# %s, brought in by the Daedalus editor: standing Z up, in game units, as triangles\n", m.name.c_str() );
	for( int i = 0; i < verts.Num(); i++ )
	{
		out += va( "v %.6f %.6f %.6f\n", verts[i].x, verts[i].y, verts[i].z );
	}
	for( int i = 0; i < texCoords.Num(); i++ )
	{
		out += va( "vt %.6f %.6f\n", texCoords[i].x, texCoords[i].y );
	}
	for( int i = 0; i < normals.Num(); i++ )
	{
		out += va( "vn %.6f %.6f %.6f\n", normals[i].x, normals[i].y, normals[i].z );
	}
	for( int mat = 0; mat < usedMaterials.Num(); mat++ )
	{
		out += va( "o part_%d\nusemtl %s/%s\n", mat, prefix.c_str(), MaterialPart( usedMaterials[mat] ).c_str() );
		for( int i = 0; i < faces.Num(); i++ )
		{
			if( faces[i].material != mat )
			{
				continue;
			}
			out += "f";
			for( int k = 0; k < 3; k++ )
			{
				const objCorner_t& c = faces[i].corners[k];
				out += va( " %d/%d/%d", c.v + 1, ( c.vt >= 0 ? c.vt : spareTexCoord ) + 1, c.vn + 1 );
			}
			out += "\n";
		}
	}

	// materials the faces use that the .mtl didn't describe still get a plain one
	for( int i = 0; i < usedMaterials.Num(); i++ )
	{
		bool have = false;
		for( int j = 0; j < mats.Num() && !have; j++ )
		{
			have = MaterialPart( mats[j].name ) == MaterialPart( usedMaterials[i] );
		}
		if( !have )
		{
			material_t& mat = mats.Alloc();
			mat.name = usedMaterials[i];
			mat.metal = 0.0f;
		}
	}
	return true;
}

/*
-------------------------------------------------------------------------------
	FBX

	An .fbx (from Blender, Maya, 3ds Max or an asset store) is read with
	OpenFBX and written as the same triangle OBJ an .obj becomes. The file says
	its own size (UnitScaleFactor, in centimetres) and which way is up, so it
	comes out the right size with "made in" left at meters. Each mesh is placed
	where the file puts it. Pictures come from inside the file or from next to it.
-------------------------------------------------------------------------------
*/

// a 4x4 FBX matrix (column major, translation in the last four)
static ofbx::DMatrix FbxMul( const ofbx::DMatrix& a, const ofbx::DMatrix& b )
{
	ofbx::DMatrix c;
	for( int col = 0; col < 4; col++ )
	{
		for( int row = 0; row < 4; row++ )
		{
			double sum = 0.0;
			for( int k = 0; k < 4; k++ )
			{
				sum += a.m[k * 4 + row] * b.m[col * 4 + k];
			}
			c.m[col * 4 + row] = sum;
		}
	}
	return c;
}

static idVec3 FbxPoint( const ofbx::DMatrix& m, double x, double y, double z )
{
	return idVec3( ( float )( m.m[0] * x + m.m[4] * y + m.m[8] * z + m.m[12] ),
				   ( float )( m.m[1] * x + m.m[5] * y + m.m[9] * z + m.m[13] ),
				   ( float )( m.m[2] * x + m.m[6] * y + m.m[10] * z + m.m[14] ) );
}

static idVec3 FbxDirection( const ofbx::DMatrix& m, double x, double y, double z )
{
	return idVec3( ( float )( m.m[0] * x + m.m[4] * y + m.m[8] * z ),
				   ( float )( m.m[1] * x + m.m[5] * y + m.m[9] * z ),
				   ( float )( m.m[2] * x + m.m[6] * y + m.m[10] * z ) );
}

static idStr FbxString( const ofbx::DataView& view )
{
	idStr s;
	for( const ofbx::u8* c = view.begin; c != NULL && c < view.end && *c != 0; c++ )
	{
		s += ( char ) * c;
	}
	return s;
}

// a picture's bytes from inside the file, or from a file next to it
static void FbxPicture( const ofbx::Texture* tex, const idStr& folder, imageSource_t& dest, idStrList& warnings )
{
	if( tex == NULL )
	{
		return;
	}
	idStr file = FbxString( tex->getRelativeFileName() );
	if( file.IsEmpty() )
	{
		file = FbxString( tex->getFileName() );
	}
	file.BackSlashesToSlashes();
	dest.file = file;

	const ofbx::DataView embedded = tex->getEmbeddedData();
	if( embedded.begin != NULL && embedded.end > embedded.begin + 8 )
	{
		// the content may start with its length
		const ofbx::u8* start = embedded.begin;
		int x, y, comp;
		if( !stbi_info_from_memory( start, ( int )( embedded.end - start ), &x, &y, &comp ) && stbi_info_from_memory( start + 4, ( int )( embedded.end - start - 4 ), &x, &y, &comp ) )
		{
			start += 4;
		}
		dest.bytes.SetNum( ( int )( embedded.end - start ) );
		memcpy( dest.bytes.Ptr(), start, dest.bytes.Num() );
		return;
	}

	idStr bare = file;
	bare.StripPath();
	idStrList tries;
	tries.Append( ResolveRelative( folder, file ) );
	tries.Append( FbxString( tex->getFileName() ) );
	tries.Append( ResolveRelative( folder, bare ) );
	tries.Append( ResolveRelative( folder, va( "textures/%s", bare.c_str() ) ) );
	for( int i = 0; i < tries.Num(); i++ )
	{
		if( !tries[i].IsEmpty() && ReadOSFile( tries[i], dest.bytes ) && dest.bytes.Num() > 0 )
		{
			return;
		}
	}
	dest.bytes.Clear();
	warnings.Append( va( "The picture \"%s\" isn't in the file or next to it.", bare.c_str() ) );
}

static bool ConvertFbx( const char* osPath, const model_t& m, float scale, idStr& out, idList<material_t>& mats, int& meshes, bool& skinned, idStrList& warnings, idStr& error )
{
	idList<byte> bytes;
	if( !ReadOSFile( osPath, bytes ) || bytes.Num() == 0 )
	{
		error = "The file couldn't be read.";
		return false;
	}
	const ofbx::u16 flags = ( ofbx::u16 )ofbx::LoadFlags::IGNORE_ANIMATIONS | ( ofbx::u16 )ofbx::LoadFlags::IGNORE_CAMERAS |
							( ofbx::u16 )ofbx::LoadFlags::IGNORE_LIGHTS | ( ofbx::u16 )ofbx::LoadFlags::IGNORE_BLEND_SHAPES;
	ofbx::IScene* scene = ofbx::load( bytes.Ptr(), bytes.Num(), flags );
	if( scene == NULL )
	{
		const char* why = ofbx::getError();
		error = va( "It isn't an FBX file OpenFBX can read%s%s.", why != NULL && why[0] ? ": " : "", why != NULL ? why : "" );
		return false;
	}
	const idStr folder = OSFolderOf( osPath );
	idStr prefix = m.model;
	prefix.StripFileExtension();

	// the file's units (centimetres per unit) to meters, then to game units
	const ofbx::GlobalSettings* settings = scene->getGlobalSettings();
	const float unitToMeters = ( settings != NULL && settings->UnitScaleFactor > 0.0f ? settings->UnitScaleFactor : 1.0f ) / 100.0f;
	const bool zUp = settings != NULL && settings->UpAxis == ofbx::CoordinateAxis::POSITIVE_Z;
	const idMat3 turn = idAngles( 0.0f, m.turn, 0.0f ).ToMat3();
	auto toGame = [&]( const idVec3 & v )
	{
		idVec3 g = zUp ? v : idVec3( v.x, -v.z, v.y );
		return g * turn;
	};

	idList<idVec3> verts, normals;
	idList<idVec2> texCoords;
	struct fbxFace_t
	{
		int material;
		int v[3], vt[3], vn[3];
	};
	idList<fbxFace_t> faces;
	idStrList usedMaterials;
	idList<const ofbx::Material*> usedMaterialPtrs;
	idList<int> tri, tmp;
	skinned = false;
	meshes = 0;

	for( int mi = 0; mi < scene->getMeshCount(); mi++ )
	{
		const ofbx::Mesh* mesh = scene->getMesh( mi );
		if( mesh == NULL )
		{
			continue;
		}
		const ofbx::GeometryData& geom = mesh->getGeometryData();
		const ofbx::Vec3Attributes positions = geom.getPositions();
		if( positions.values == NULL || positions.count == 0 )
		{
			continue;
		}
		const ofbx::Vec3Attributes norms = geom.getNormals();
		const ofbx::Vec2Attributes uvs = geom.getUVs();
		skinned |= mesh->getSkin() != NULL;
		meshes++;

		const ofbx::DMatrix world = FbxMul( mesh->getGlobalTransform(), mesh->getGeometricMatrix() );
		const idVec3 ax = FbxDirection( world, 1, 0, 0 ), ay = FbxDirection( world, 0, 1, 0 ), az = FbxDirection( world, 0, 0, 1 );
		const bool mirrored = ax.Cross( ay ) * az < 0.0f;

		for( int pi = 0; pi < geom.getPartitionCount(); pi++ )
		{
			const ofbx::GeometryPartition part = geom.getPartition( pi );
			const ofbx::Material* fmat = pi < mesh->getMaterialCount() ? mesh->getMaterial( pi ) : NULL;
			int matIndex = usedMaterialPtrs.FindIndex( fmat );
			if( matIndex < 0 )
			{
				idStr name = fmat != NULL ? idStr( fmat->name ) : idStr( "default" );
				if( name.IsEmpty() || usedMaterials.FindIndex( name ) >= 0 )
				{
					name = va( "%s_%d", name.IsEmpty() ? "material" : name.c_str(), usedMaterials.Num() );
				}
				matIndex = usedMaterials.Append( name );
				usedMaterialPtrs.Append( fmat );
			}

			for( int poly = 0; poly < part.polygon_count; poly++ )
			{
				const ofbx::GeometryPartition::Polygon& p = part.polygons[poly];
				if( p.vertex_count < 3 )
				{
					continue;
				}
				// the polygon's corners, once each
				const int firstV = verts.Num();
				const int firstVt = texCoords.Num();
				const int firstVn = normals.Num();
				for( int c = p.from_vertex; c < p.from_vertex + p.vertex_count; c++ )
				{
					const ofbx::Vec3 v = positions.get( c );
					verts.Append( toGame( FbxPoint( world, v.x, v.y, v.z ) ) * ( unitToMeters * scale ) );
					if( uvs.values != NULL )
					{
						const ofbx::Vec2 t = uvs.get( c );
						texCoords.Append( idVec2( ( float )t.x, ( float )t.y ) );
					}
					if( norms.values != NULL )
					{
						const ofbx::Vec3 n = norms.get( c );
						idVec3 gn = toGame( FbxDirection( world, n.x, n.y, n.z ) );
						if( gn.Normalize() == 0.0f )
						{
							gn.Set( 0, 0, 1 );
						}
						normals.Append( gn );
					}
				}
				tri.SetNum( ( p.vertex_count - 2 ) * 3 );
				tmp.SetNum( p.vertex_count );
				const int numIndexes = ( int )ofbx::triangulate( geom, p, tri.Ptr(), tmp.Ptr() );
				for( int t = 0; t + 2 < numIndexes; t += 3 )
				{
					fbxFace_t& f = faces.Alloc();
					f.material = matIndex;
					for( int k = 0; k < 3; k++ )
					{
						const int corner = tri[t + ( mirrored && k > 0 ? 3 - k : k )] - p.from_vertex;
						f.v[k] = firstV + corner;
						f.vt[k] = uvs.values != NULL ? firstVt + corner : -1;
						f.vn[k] = norms.values != NULL ? firstVn + corner : -1;
					}
					if( f.vn[0] < 0 )
					{
						const idVec3& a = verts[f.v[0]];
						idVec3 n = ( verts[f.v[1]] - a ).Cross( verts[f.v[2]] - a );
						if( n.Normalize() == 0.0f )
						{
							n.Set( 0, 0, 1 );
						}
						f.vn[0] = f.vn[1] = f.vn[2] = normals.Append( n );
					}
				}
			}
		}
	}

	// materials
	for( int i = 0; i < usedMaterials.Num(); i++ )
	{
		material_t& mat = mats.Alloc();
		mat.name = usedMaterials[i];
		mat.metal = 0.0f;
		mat.rough = 0.8f;
		const ofbx::Material* fmat = usedMaterialPtrs[i];
		if( fmat == NULL )
		{
			continue;
		}
		const ofbx::Color d = fmat->getDiffuseColor();
		mat.baseColor.Set( d.r, d.g, d.b, idMath::ClampFloat( 0.0f, 1.0f, ( float )fmat->getOpacity() ) );
		if( mat.baseColor.w <= 0.0f )
		{
			mat.baseColor.w = 1.0f;		// many exporters leave it at 0
		}
		const double shine = fmat->getShininessExponent();
		if( shine > 0.0 )
		{
			// a Blinn-Phong exponent as a roughness
			mat.rough = idMath::ClampFloat( 0.05f, 1.0f, idMath::Sqrt( 2.0f / ( ( float )shine + 2.0f ) ) );
		}
		const ofbx::Color e = fmat->getEmissiveColor();
		const float ef = ( float )fmat->getEmissiveFactor();
		mat.emissive.Set( e.r * ef, e.g * ef, e.b * ef );
		FbxPicture( fmat->getTexture( ofbx::Texture::DIFFUSE ), folder, mat.base, warnings );
		FbxPicture( fmat->getTexture( ofbx::Texture::NORMAL ), folder, mat.normal, warnings );
		FbxPicture( fmat->getTexture( ofbx::Texture::EMISSIVE ), folder, mat.emissiveMap, warnings );
		if( mat.base.Valid() )
		{
			mat.baseColor.x = mat.baseColor.y = mat.baseColor.z = 1.0f;	// the picture is the colour
		}
		if( mat.baseColor.w < 0.99f )
		{
			mat.alphaBlend = true;
		}
	}
	scene->destroy();

	if( faces.Num() == 0 )
	{
		error = "The file has no meshes in it.";
		return false;
	}
	if( skinned )
	{
		warnings.Append( "It has a skeleton. It's placed standing still for now; animated characters come with the gameplay tools." );
	}

	const int spareTexCoord = texCoords.Append( idVec2( 0, 0 ) );
	out = va( "# %s, brought in by the Daedalus editor from FBX: standing Z up, in game units, as triangles\n", m.name.c_str() );
	for( int i = 0; i < verts.Num(); i++ )
	{
		out += va( "v %.6f %.6f %.6f\n", verts[i].x, verts[i].y, verts[i].z );
	}
	for( int i = 0; i < texCoords.Num(); i++ )
	{
		out += va( "vt %.6f %.6f\n", texCoords[i].x, texCoords[i].y );
	}
	for( int i = 0; i < normals.Num(); i++ )
	{
		out += va( "vn %.6f %.6f %.6f\n", normals[i].x, normals[i].y, normals[i].z );
	}
	for( int mat = 0; mat < usedMaterials.Num(); mat++ )
	{
		out += va( "o part_%d\nusemtl %s/%s\n", mat, prefix.c_str(), MaterialPart( usedMaterials[mat] ).c_str() );
		for( int i = 0; i < faces.Num(); i++ )
		{
			if( faces[i].material != mat )
			{
				continue;
			}
			out += "f";
			for( int k = 0; k < 3; k++ )
			{
				out += va( " %d/%d/%d", faces[i].v[k] + 1, ( faces[i].vt[k] >= 0 ? faces[i].vt[k] : spareTexCoord ) + 1, faces[i].vn[k] + 1 );
			}
			out += "\n";
		}
	}
	return true;
}

/*
-------------------------------------------------------------------------------
	the settings file
-------------------------------------------------------------------------------
*/

static idStr Quote( const idStr& s )
{
	idStr q = s;
	q.Replace( "\"", "'" );
	return idStr( "\"" ) + q + "\"";
}

static bool WriteSettings( const model_t& m, const idStrList& cache )
{
	const float scale = LoadScale( m );
	idStr text;
	text += "// Daedalus import settings, written by the editor. Change them on the model's card in the Inspector.\n";
	if( m.id.Length() > 0 )
	{
		text += va( "id \"%s\"\n", m.id.c_str() );
	}
	if( m.importedTime > 0 )
	{
		text += va( "imported %lld\n", ( long long )m.importedTime );
	}
	text += va( "source %s\n", Quote( m.source ).c_str() );
	text += va( "type %s\n", m.sourceType.c_str() );
	text += va( "madeIn %s\n", MadeInKey( m.madeIn ) );
	text += va( "customScale %g\n", m.customScale );
	text += va( "turn %g\n", m.turn );
	text += va( "materials %d\n", m.materials );
	text += va( "textures %d\n", m.textures );
	text += va( "meshes %d\n", m.meshes );
	text += va( "skinned %d\n", m.skinned ? 1 : 0 );
	if( m.skinned )
	{
		text += va( "skeleton %d\n", m.skeleton );
	}
	for( int i = 0; i < m.animations.Num(); i++ )
	{
		text += va( "animation %s\n", m.animations[i].c_str() );
	}
	if( m.sourceType != "obj" && m.sourceType != "fbx" )
	{
		// read by the engine when it loads the model (see Model_gltf.cpp)
		text += va( "options - scale %g - rotate %g%s\n", scale, m.turn, m.addOrigin ? " - addorigin" : "" );	// the option reader wants "-" and the name apart
	}
	for( int i = 0; i < cache.Num(); i++ )
	{
		text += va( "cache %s\n", cache[i].c_str() );
	}
	for( int i = 0; i < m.warnings.Num(); i++ )
	{
		text += va( "warning %s\n", Quote( m.warnings[i] ).c_str() );
	}
	const idStr path = SettingsPath( m.name );
	return fileSystem->WriteFile( path, text.c_str(), text.Length(), "fs_basepath" ) == text.Length();
}

static bool ReadSettings( const char* name, model_t& m, idStrList* cache )
{
	char* text = NULL;
	const idStr path = SettingsPath( name );
	if( fileSystem->ReadFile( path, ( void** )&text ) <= 0 || text == NULL )
	{
		return false;
	}
	m = model_t();
	m.name = name;
	idLexer src( text, idStr::Length( text ), path, LEXFL_NOSTRINGCONCAT | LEXFL_ALLOWPATHNAMES | LEXFL_NOFATALERRORS | LEXFL_NOSTRINGESCAPECHARS );
	idToken token, value;
	while( src.ReadToken( &token ) )
	{
		if( token == "source" && src.ReadToken( &value ) )
		{
			m.source = value;
		}
		else if( token == "id" && src.ReadToken( &value ) )
		{
			m.id = value;
		}
		else if( token == "imported" )
		{
			idStr line;
			src.ReadRestOfLine( line );
			line.StripLeading( ' ' );
			m.importedTime = ( ID_TIME_T )atoll( line.c_str() );
		}
		else if( token == "type" && src.ReadToken( &value ) )
		{
			m.sourceType = value;
		}
		else if( token == "madeIn" && src.ReadToken( &value ) )
		{
			m.madeIn = MadeInFromKey( value );
		}
		else if( token == "customScale" )
		{
			m.customScale = src.ParseFloat();
		}
		else if( token == "turn" )
		{
			m.turn = src.ParseFloat();
		}
		else if( token == "materials" )
		{
			m.materials = src.ParseInt();
		}
		else if( token == "textures" )
		{
			m.textures = src.ParseInt();
		}
		else if( token == "meshes" )
		{
			m.meshes = src.ParseInt();
		}
		else if( token == "skinned" )
		{
			m.skinned = src.ParseInt() != 0;
		}
		else if( token == "skeleton" )
		{
			m.skeleton = src.ParseInt();
		}
		else if( token == "animation" && src.ReadToken( &value ) )
		{
			m.animations.Append( value );
		}
		else if( token == "cache" )
		{
			idStr line;
			src.ReadRestOfLine( line );
			line.StripLeading( ' ' );
			line.StripTrailingWhitespace();
			if( cache != NULL )
			{
				cache->Append( line );
			}
		}
		else if( token == "warning" && src.ReadToken( &value ) )
		{
			m.warnings.Append( value );
		}
		else
		{
			src.SkipRestOfLine();
		}
	}
	fileSystem->FreeFile( text );
	m.model = va( "%s/%s/%s.%s", IMPORTED_DIR, name, name, ( m.sourceType == "obj" || m.sourceType == "fbx" ) ? "obj" : "glb" );
	StatOSFile( SourceOSPath( m ), m.sourceTime, m.sourceLength );
	return true;
}

/*
-------------------------------------------------------------------------------
	importing
-------------------------------------------------------------------------------
*/

static model_t* FindEditable( const char* name )
{
	for( int i = 0; i < models.Num(); i++ )
	{
		if( models[i].name.Icmp( name ) == 0 )
		{
			return &models[i];
		}
	}
	return NULL;
}

static idStr UniqueName( const char* base )
{
	idStr name = CleanName( base );
	if( name.IsEmpty() )
	{
		name = "model";
	}
	if( name[0] >= '0' && name[0] <= '9' )
	{
		name = "model_" + name;
	}
	idStr tried = name;
	for( int n = 2; FindEditable( tried ) != NULL; n++ )
	{
		tried = va( "%s_%d", name.c_str(), n );
	}
	return tried;
}

// load a newly written file, or one that changed, so the editor and a paused game see it now
static idCVar editor_importReload( "editor_importReload", "7", CVAR_INTEGER, "what reloads after a model is brought in again: 1 materials, 2 pictures, 4 the model" );

/*
	A model with a skeleton is read by the game in three parts: the model, its animations, and the
	definitions that put them together, which are thrown away when the parts don't fit each other.
	So the model reloads first, at the start of a frame, and the rest right after it.
*/
static idStr RagdollDefFile( const char* name );
static idStr RagdollAFFile( const char* name );

static bool GameRuns()
{
	return session != NULL && ( session->GetState() == idSession::LOADING || session->GetState() == idSession::INGAME );
}

static void ReloadCharacter( const model_t& m )
{
	cmdSystem->BufferCommandText( CMD_EXEC_INSERT, va( "reloadModels \"%s\"\neditorCharacterChanged \"%s\"\n", m.model.c_str(), m.name.c_str() ) );
}

void CharacterChanged( const char* name )
{
	model_t* m = FindEditable( name );
	if( m == NULL )
	{
		return;
	}
	m->reloading = false;
	idStr start = m->model;
	start.StripFileExtension();
	gameEdit->ANIM_FilesChanged( start + "." );
	const idStr files[] = { AnimatedDefFile( name ), RagdollDefFile( name ), RagdollAFFile( name ) };
	for( int i = 0; i < 3; i++ )
	{
		if( fileSystem->ReadFile( files[i], NULL ) > 0 )
		{
			declManager->ReloadFile( files[i], true );
		}
	}
}

// the names of a model file's bones, in their order
static void BoneNames( const char* model, idStrList& names )
{
	gltfSource_t src;
	idStr error;
	skeleton_t skel;
	names.Clear();
	if( fileSystem->ReadFile( model, NULL ) > 0 && ReadGltf( fileSystem->RelativePathToOSPath( model, "fs_basepath" ), src, error ) && ReadSkeleton( src.doc, skel, error ) )
	{
		names = skel.names;
	}
}

static void ReloadInEngine( const model_t& m, bool materialsChanged, const idStrList& images, bool modelChanged )
{
	const int what = editor_importReload.GetInteger();
	if( ( what & 1 ) && materialsChanged )
	{
		declManager->ReloadFile( MaterialFile( m.name ), true );
	}
	if( ( what & 2 ) && images.Num() > 0 )
	{
		idStr cmd = "reloadImage";
		for( int i = 0; i < images.Num(); i++ )
		{
			cmd += va( " \"%s\"", images[i].c_str() );
		}
		cmdSystem->BufferCommandText( CMD_EXEC_INSERT, cmd + "\n" );
	}
	if( modelChanged && ( what & 4 ) )
	{
		// by name: rewritten within the second it was last loaded in, its timestamp looks unchanged
		if( !m.reloading )
		{
			cmdSystem->BufferCommandText( CMD_EXEC_INSERT, va( "reloadModels \"%s\"\n", m.model.c_str() ) );
		}
		else if( !m.waitsForStop )
		{
			ReloadCharacter( m );
		}
	}
}

static bool HasRagdollFiles( const char* name );
static bool WriteRagdoll( const model_t& m, idStr& message );
static void NameAnimations( gltfSource_t& src, idStrList& names );
static void TidySkeleton( gltfSource_t& src, idStrList& warnings );
static void DropUnused( gltfSource_t& src );
static bool WriteAnimated( const model_t& m );

static bool DoImport( model_t& m, idStr& message, bool isNew, bool reload = false )
{
	const idStr osPath = SourceOSPath( m );
	idStr error;
	idStrList warnings, bones;
	idList<material_t> mats;
	idStrList cacheIn, cacheOut;
	model_t previous;
	const bool hadSettings = ReadSettings( m.name, previous, &cacheIn );
	// it keeps its identity across imports; a new model gets one
	if( m.id.Length() == 0 )
	{
		m.id = ( hadSettings && previous.id.Length() > 0 ) ? previous.id : Assets::NewId();
	}
	// the size and turn are applied when the model loads, so a change to them reloads it
	const bool settingsChanged = reload || !hadSettings || previous.madeIn != m.madeIn || previous.customScale != m.customScale || previous.turn != m.turn;

	idList<byte> modelBytes;
	if( m.sourceType == "fbx" )
	{
		idStr obj;
		int meshes = 0;
		bool skinned = false;
		if( !ConvertFbx( osPath, m, MadeInScale( m.madeIn, m.customScale ), obj, mats, meshes, skinned, warnings, error ) )
		{
			message = va( "Couldn't bring in %s: %s", m.name.c_str(), error.c_str() );
			return false;
		}
		m.meshes = meshes;
		m.skinned = skinned;
		modelBytes.SetNum( obj.Length() );
		memcpy( modelBytes.Ptr(), obj.c_str(), obj.Length() );
	}
	else if( m.sourceType == "obj" )
	{
		idStr obj;
		int meshes = 0;
		m.animations.Clear();
		if( !ConvertObj( osPath, m, MadeInScale( m.madeIn, m.customScale ), obj, mats, meshes, warnings, error ) )
		{
			message = va( "Couldn't bring in %s: %s", m.name.c_str(), error.c_str() );
			return false;
		}
		m.meshes = meshes;
		m.skinned = false;
		modelBytes.SetNum( obj.Length() );
		memcpy( modelBytes.Ptr(), obj.c_str(), obj.Length() );
	}
	else
	{
		gltfSource_t src;
		if( !ReadGltf( osPath, src, error ) )
		{
			message = va( "Couldn't bring in %s: %s", m.name.c_str(), error.c_str() );
			return false;
		}
		m.meshes = ( int )src.doc["meshes"].Size();
		m.skinned = src.doc.HasMember( "skins" ) && src.doc["skins"].IsArray() && src.doc["skins"].Size() > 0;
		m.animations.Clear();
		if( m.skinned )
		{
			NameAnimations( src, m.animations );
			if( isNew && !hadSettings && m.animations.Num() > 0 )
			{
				m.turn = 90.0f;		// glTF's front looks along its +Z: turned to look the way the thing's arrow points
			}
			BakeSkinnedScale( src, MadeInScale( m.madeIn, m.customScale ) );
			TidySkeleton( src, warnings );
			m.addOrigin = PrepareSkeleton( src, warnings );
			DropUnused( src );
			skeleton_t skel;
			if( ReadSkeleton( src.doc, skel, error ) )
			{
				bones = skel.names;
			}
		}
		GltfMaterials( src, mats, warnings );
		WriteGlb( src, modelBytes );
	}

	m.skeleton = SKELETON_VERSION;
	m.materials = mats.Num();
	m.textures = 0;
	for( int i = 0; i < mats.Num(); i++ )
	{
		m.textures += ( mats[i].base.Valid() ? 1 : 0 ) + ( mats[i].normal.Valid() ? 1 : 0 ) + ( mats[i].emissiveMap.Valid() ? 1 : 0 );
	}

	// materials first, so they're there when the model is loaded
	idStrList writtenImages;
	bool materialsChanged = true;
	if( !WriteMaterials( m, mats, cacheIn, cacheOut, warnings, writtenImages, materialsChanged ) )
	{
		message = va( "Couldn't write the materials for %s.", m.name.c_str() );
		return false;
	}
	m.warnings = warnings;
	{
		int sourceLength = 0;
		StatOSFile( osPath, m.importedTime, sourceLength );
	}
	if( !WriteSettings( m, cacheOut ) )
	{
		message = va( "Couldn't write the settings for %s.", m.name.c_str() );
		return false;
	}
	bool modelChanged = true;
	{
		// an unchanged model isn't written (or reloaded) again
		void* old = NULL;
		const int oldLength = fileSystem->ReadFile( m.model, &old );
		modelChanged = settingsChanged || oldLength != modelBytes.Num() || old == NULL || memcmp( old, modelBytes.Ptr(), modelBytes.Num() ) != 0;
		if( old != NULL )
		{
			fileSystem->FreeFile( old );
		}
	}
	if( !isNew && modelChanged && m.skinned && m.sourceType != "fbx" && ( editor_importReload.GetInteger() & 4 ) )
	{
		idStrList before;
		if( GameRuns() )
		{
			BoneNames( m.model, before );
		}
		m.reloading = true;
		bool same = before.Num() == 0 || before.Num() == bones.Num();
		for( int i = 0; i < before.Num() && same; i++ )
		{
			same = before[i].Icmp( bones[i] ) == 0;
		}
		// things in the running game have a place in memory for each bone they started with
		m.waitsForStop = m.waitsForStop || !same;
	}
	if( modelChanged && fileSystem->WriteFile( m.model, modelBytes.Ptr(), modelBytes.Num(), "fs_basepath" ) != modelBytes.Num() )
	{
		message = va( "Couldn't write %s.", m.model.c_str() );
		return false;
	}
	StatOSFile( osPath, m.sourceTime, m.sourceLength );
	m.sourceMissing = false;
	m.pendingLength = -1;

	if( !isNew )
	{
		ReloadInEngine( m, materialsChanged, writtenImages, modelChanged );
	}
	else
	{
		declManager->ReloadFile( MaterialFile( m.name ), true );
	}
	// what plays its animations; the events put on their frames stay
	if( ( m.animations.Num() > 0 || fileSystem->ReadFile( AnimatedDefFile( m.name ), NULL ) > 0 ) && !WriteAnimated( m ) )
	{
		Activity( va( "Couldn't write %s.", AnimatedDefFile( m.name ).c_str() ) );
	}
	// a ragdoll follows its model's skeleton
	if( !isNew && m.skinned && HasRagdollFiles( m.name ) )
	{
		idStr ragdollMessage;
		if( !WriteRagdoll( m, ragdollMessage ) )
		{
			Activity( ragdollMessage );
		}
	}
	idStr notes;
	if( m.warnings.Num() > 0 )
	{
		notes = va( ", %d note%s in Problems", m.warnings.Num(), m.warnings.Num() == 1 ? "" : "s" );
	}
	message = va( "%s %s (%d material%s%s)", isNew ? "Brought in" : "Updated", m.name.c_str(), m.materials, m.materials == 1 ? "" : "s", notes.c_str() );
	if( m.waitsForStop )
	{
		message += ". Its bones changed, so it shows once you stop playing";
	}
	Activity( message );
	return true;
}

/*
-------------------------------------------------------------------------------
	animations: a skinned glTF model's own, each under a clean name, in a model
	definition the game's animator reads (and DOOM 3's would). The events on their
	frames are kept in that definition too (EditorAnim.cpp puts them there), so
	they're read back before it's written again.
-------------------------------------------------------------------------------
*/

idStr AnimatedDefFile( const char* name )
{
	return va( "def/animated_%s.def", name );	// decl folders aren't searched below their top level
}

idStr AnimatedClass( const char* name )
{
	return va( "animated_%s", name );
}

const model_t* FindByAnimatedClass( const char* classname )
{
	return idStr::Icmpn( classname, "animated_", 9 ) == 0 ? FindByName( classname + 9 ) : NULL;
}

// "Armature|Walk Cycle.001" is walk_cycle_001: the game reads the name from a path, and people type it
static void NameAnimations( gltfSource_t& src, idStrList& names )
{
	if( !src.doc.HasMember( "animations" ) || !src.doc["animations"].IsArray() )
	{
		return;
	}
	rapidjson::Document::AllocatorType& alloc = src.doc.GetAllocator();
	rapidjson::Value& anims = src.doc["animations"];
	for( rapidjson::SizeType i = 0; i < anims.Size(); i++ )
	{
		if( !anims[i].IsObject() )
		{
			continue;
		}
		idStr was = anims[i].HasMember( "name" ) && anims[i]["name"].IsString() ? anims[i]["name"].GetString() : "";
		if( was == RAGDOLL_POSE )
		{
			continue;
		}
		const int bar = was.Last( '|' );
		if( bar >= 0 )
		{
			was = was.Right( was.Length() - bar - 1 );
		}
		idStr clean;
		for( int c = 0; c < was.Length(); c++ )
		{
			const char ch = idStr::ToLower( was[c] );
			const bool keep = ( ch >= 'a' && ch <= 'z' ) || ( ch >= '0' && ch <= '9' );
			if( keep )
			{
				clean += ch;
			}
			else if( clean.Length() > 0 && clean[clean.Length() - 1] != '_' )
			{
				clean += '_';
			}
		}
		clean.StripTrailing( '_' );
		// the game reads a number at the end as one of several to pick from, and a name can't be only that
		if( clean.IsEmpty() || ( clean[0] >= '0' && clean[0] <= '9' ) )
		{
			clean = clean.IsEmpty() ? idStr( va( "anim_%d", ( int )i + 1 ) ) : idStr( "anim_" ) + clean;
		}
		const idStr base = clean;
		for( int n = 2; names.FindIndex( clean ) >= 0; n++ )
		{
			clean = va( "%s_%c", base.c_str(), n <= 26 ? 'a' + n - 1 : 'z' );
			if( n > 26 )
			{
				clean += va( "_%d_x", n );
			}
		}
		names.Append( clean );
		rapidjson::Value text( clean.c_str(), alloc );
		if( anims[i].HasMember( "name" ) )
		{
			anims[i]["name"] = text;
		}
		else
		{
			anims[i].AddMember( "name", text, alloc );
		}
	}
}

// an accessor's numbers, whole numbers made fractions as glTF says (unless they're asked for whole); empty when it can't be read
static void ReadNumbers( gltfSource_t& src, int accessor, int width, idList<float>& out, bool whole = false )
{
	out.Clear();
	if( !src.doc.HasMember( "accessors" ) || accessor < 0 || accessor >= ( int )src.doc["accessors"].Size() )
	{
		return;
	}
	const rapidjson::Value& acc = src.doc["accessors"][accessor];
	if( !acc.HasMember( "bufferView" ) || !acc["bufferView"].IsInt() || !acc.HasMember( "componentType" ) || !acc.HasMember( "count" ) )
	{
		return;
	}
	const rapidjson::Value& view = src.doc["bufferViews"][acc["bufferView"].GetInt()];
	const int type = acc["componentType"].GetInt();
	const int size = ( type == 5126 || type == 5125 ) ? 4 : ( type == 5122 || type == 5123 ) ? 2 : 1;
	const int stride = view.HasMember( "byteStride" ) && view["byteStride"].IsInt() ? view["byteStride"].GetInt() : width * size;
	const int start = ( view.HasMember( "byteOffset" ) ? view["byteOffset"].GetInt() : 0 ) + ( acc.HasMember( "byteOffset" ) ? acc["byteOffset"].GetInt() : 0 );
	const int count = acc["count"].GetInt();
	if( count <= 0 || start < 0 || start + ( count - 1 ) * stride + width * size > src.bin.Num() )
	{
		return;
	}
	out.SetNum( count * width );
	for( int i = 0; i < count; i++ )
	{
		for( int c = 0; c < width; c++ )
		{
			const byte* at = src.bin.Ptr() + start + i * stride + c * size;
			float& v = out[i * width + c];
			short s;
			unsigned short us;
			switch( type )
			{
				case 5126:
					memcpy( &v, at, 4 );
					break;
				case 5122:
					memcpy( &s, at, 2 );
					v = Max( s / 32767.0f, -1.0f );
					break;
				case 5123:
					memcpy( &us, at, 2 );
					v = whole ? us : us / 65535.0f;
					break;
				case 5120:
					v = Max( ( signed char )*at / 127.0f, -1.0f );
					break;
				default:
					v = whole ? *at : *at / 255.0f;
					break;
			}
		}
	}
}

// a channel's value at a time, between its keys the way its sampler says
static void SampleKeys( const idList<float>& times, const idList<float>& values, int width, const char* how, float time, float* out )
{
	const bool cubic = idStr::Icmp( how, "CUBICSPLINE" ) == 0;
	const int each = cubic ? width * 3 : width;		// a spline's keys have a slope before and after
	const int keys = Min( times.Num(), values.Num() / each );
	const int mid = cubic ? width : 0;
	int k = 0;
	while( k < keys - 1 && times[k + 1] <= time )
	{
		k++;
	}
	const float* a = &values[k * each];
	if( k >= keys - 1 || time <= times[k] || idStr::Icmp( how, "STEP" ) == 0 )
	{
		memcpy( out, a + mid, width * sizeof( float ) );
	}
	else
	{
		const float* b = &values[( k + 1 ) * each];
		const float span = times[k + 1] - times[k];
		const float t = ( time - times[k] ) / span;
		if( cubic )
		{
			const float t2 = t * t;
			const float t3 = t2 * t;
			for( int c = 0; c < width; c++ )
			{
				out[c] = ( 2.0f * t3 - 3.0f * t2 + 1.0f ) * a[width + c] + ( t3 - 2.0f * t2 + t ) * span * a[2 * width + c]
						 + ( -2.0f * t3 + 3.0f * t2 ) * b[width + c] + ( t3 - t2 ) * span * b[c];
			}
		}
		else if( width == 4 )
		{
			idQuat q;
			q.Slerp( idQuat( a[0], a[1], a[2], a[3] ), idQuat( b[0], b[1], b[2], b[3] ), t );
			memcpy( out, q.ToFloatPtr(), 4 * sizeof( float ) );
		}
		else
		{
			for( int c = 0; c < width; c++ )
			{
				out[c] = a[c] + ( b[c] - a[c] ) * t;
			}
		}
	}
	if( width == 4 )
	{
		// the engine keeps three of the four numbers, and takes the fourth to be positive
		const float length = idMath::Sqrt( out[0] * out[0] + out[1] * out[1] + out[2] * out[2] + out[3] * out[3] );
		const float by = length < 1e-6f ? 0.0f : ( out[3] < 0.0f ? -1.0f : 1.0f ) / length;
		for( int c = 0; c < 4; c++ )
		{
			out[c] *= by;
		}
		if( by == 0.0f )
		{
			out[3] = 1.0f;
		}
	}
}

struct nodeTRS_t
{
	float	t[3];
	float	q[4];
	float	s[3];
};

// a transform without its size: its directions made square to each other again
static void WithoutSize( const gltfXform_t& in, gltfXform_t& out )
{
	idVec3 x( in.m[0][0], in.m[1][0], in.m[2][0] );
	idVec3 y( in.m[0][1], in.m[1][1], in.m[2][1] );
	if( x.Normalize() < 1e-8f )
	{
		x.Set( 1.0f, 0.0f, 0.0f );
	}
	y -= x * ( x * y );
	if( y.Normalize() < 1e-8f )
	{
		idVec3 other;
		x.NormalVectors( y, other );
	}
	const idVec3 z = x.Cross( y );
	for( int r = 0; r < 3; r++ )
	{
		out.m[r][0] = x[r];
		out.m[r][1] = y[r];
		out.m[r][2] = z[r];
		out.t[r] = in.t[r];
	}
}

// b as seen from a, both without size
static void XformFrom( const gltfXform_t& a, const gltfXform_t& b, gltfXform_t& out )
{
	gltfXform_t back;
	for( int r = 0; r < 3; r++ )
	{
		for( int c = 0; c < 3; c++ )
		{
			back.m[r][c] = a.m[c][r];
		}
		back.t[r] = -( a.m[0][r] * a.t[0] + a.m[1][r] * a.t[1] + a.m[2][r] * a.t[2] );
	}
	XformMul( back, b, out );
}

static void XformQuat( const gltfXform_t& x, float q[4] )
{
	float c[3][3];
	for( int col = 0; col < 3; col++ )
	{
		for( int row = 0; row < 3; row++ )
		{
			c[col][row] = x.m[row][col];
		}
	}
	MatrixQuat( c, q );
	// the engine keeps three of the four numbers, and takes the fourth to be positive
	const float length = idMath::Sqrt( q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3] );
	const float by = ( q[3] < 0.0f ? -1.0f : 1.0f ) / Max( length, 1e-6f );
	for( int i = 0; i < 4; i++ )
	{
		q[i] *= by;
	}
}

static rapidjson::Value Numbers( const float* v, int num, rapidjson::Document::AllocatorType& alloc )
{
	rapidjson::Value list( rapidjson::kArrayType );
	for( int i = 0; i < num; i++ )
	{
		list.PushBack( v[i], alloc );
	}
	return list;
}

// Every program writes skeletons its own way, and the engine reads one way. So a skinned model is
// written again the way it reads:
//	- one skeleton, whatever number of skins the file has, its bones in order from the top, each
//	  hanging from the nearest bone above, with names of their own
//	- bones without a size, and nothing turned or sized above them (Mixamo's hang from an armature
//	  a hundredth the size, on its side): that goes into the mesh and the bones themselves
//	- the mesh as it stands in the file's own pose, and what hangs from a bone (a hat) bound to it
//	- animations with a key for every bone 24 times a second: the engine takes the keys as its frames,
//	  whatever their times, and exporters leave out the bones that don't move
static void TidySkeleton( gltfSource_t& src, idStrList& warnings )
{
	const float RATE = 24.0f;			// gltf_animSampleRate
	const int MAX_FRAMES = 24 * 300;
	skeleton_t check;
	idStr error;
	if( !ReadSkeleton( src.doc, check, error ) || !src.doc.HasMember( "meshes" ) || !src.doc["meshes"].IsArray() )
	{
		return;
	}
	rapidjson::Document::AllocatorType& alloc = src.doc.GetAllocator();
	rapidjson::Value& nodes = src.doc["nodes"];
	const int numNodes = ( int )nodes.Size();

	// the file's nodes, each followed by everything below it: the game finds a bone's limb that way
	// (idDeclModelDef::GetJointList, for ragdolls and for the legs and torso of characters)
	idList<int> parent, order;
	idList<nodeTRS_t> rest;
	parent.SetNum( numNodes );
	rest.SetNum( numNodes );
	for( int i = 0; i < numNodes; i++ )
	{
		parent[i] = -1;
		NodeTRS( nodes[i], rest[i].t, rest[i].q, rest[i].s );
	}
	for( int i = 0; i < numNodes; i++ )
	{
		if( nodes[i].HasMember( "children" ) && nodes[i]["children"].IsArray() )
		{
			for( rapidjson::SizeType k = 0; k < nodes[i]["children"].Size(); k++ )
			{
				const int kid = nodes[i]["children"][k].IsInt() ? nodes[i]["children"][k].GetInt() : -1;
				if( kid >= 0 && kid < numNodes && kid != i )
				{
					parent[kid] = i;
				}
			}
		}
	}
	idList<int> waiting;
	for( int i = numNodes - 1; i >= 0; i-- )
	{
		if( parent[i] < 0 )
		{
			waiting.Append( i );
		}
	}
	while( waiting.Num() > 0 )
	{
		const int n = waiting[waiting.Num() - 1];
		waiting.SetNum( waiting.Num() - 1 );
		order.Append( n );
		for( int i = numNodes - 1; i >= 0; i-- )
		{
			if( parent[i] == n )
			{
				waiting.Append( i );
			}
		}
	}

	auto Worlds = [&]( const idList<nodeTRS_t>& local, idList<gltfXform_t>& world )
	{
		world.SetNum( numNodes );
		for( int o = 0; o < order.Num(); o++ )
		{
			const int n = order[o];
			gltfXform_t x;
			MakeXform( local[n].t, local[n].q, local[n].s, x );
			if( parent[n] >= 0 )
			{
				XformMul( world[parent[n]], x, world[n] );
			}
			else
			{
				world[n] = x;
			}
		}
	};
	idList<gltfXform_t> world;
	Worlds( rest, world );

	// the bones, of all the skins
	idList<int> jointOf, joints, jointParent;	// a node's bone or -1; a bone's node; a bone's parent bone
	jointOf.SetNum( numNodes );
	for( int i = 0; i < numNodes; i++ )
	{
		jointOf[i] = -1;
	}
	for( rapidjson::SizeType s = 0; s < src.doc["skins"].Size(); s++ )
	{
		const rapidjson::Value& skin = src.doc["skins"][s];
		for( rapidjson::SizeType j = 0; skin.HasMember( "joints" ) && j < skin["joints"].Size(); j++ )
		{
			const int n = skin["joints"][j].IsInt() ? skin["joints"][j].GetInt() : -1;
			if( n >= 0 && n < numNodes )
			{
				jointOf[n] = 0;
			}
		}
	}
	idStrList names;
	idList<gltfXform_t> bind;
	for( int o = 0; o < order.Num(); o++ )
	{
		const int n = order[o];
		if( jointOf[n] < 0 )
		{
			continue;
		}
		jointOf[n] = joints.Append( n );
		int up = parent[n];
		while( up >= 0 && jointOf[up] < 0 )
		{
			up = parent[up];
		}
		jointParent.Append( up >= 0 ? jointOf[up] : -1 );
		idStr name = nodes[n].HasMember( "name" ) && nodes[n]["name"].IsString() ? nodes[n]["name"].GetString() : "";
		if( name.IsEmpty() )
		{
			name = va( "bone_%d", joints.Num() );
		}
		if( name.Icmp( "origin" ) == 0 )
		{
			name = "root";		// the engine adds one with that name, for the figure to stand on
		}
		const idStr base = name;
		for( int k = 2; names.FindIndex( name ) >= 0 || name.Icmp( "Armature" ) == 0; k++ )
		{
			name = va( "%s_%d", base.c_str(), k );
		}
		names.Append( name );
		WithoutSize( world[n], bind.Alloc() );
	}
	if( joints.Num() > 250 )
	{
		warnings.Append( va( "It has %d bones, and the game reads up to 250. Some of it will be out of place.", joints.Num() ) );
	}

	// the animations first: they're read by the old nodes
	bool sizes = false;
	const int numAnims = src.doc.HasMember( "animations" ) && src.doc["animations"].IsArray() ? ( int )src.doc["animations"].Size() : 0;
	for( int i = 0; i < numAnims; i++ )
	{
		struct keys_t
		{
			int				node;
			int				what;		// 0 where, 1 turned, 2 size
			idStr			how;
			idList<float>	times, values;
		};
		idList<keys_t> channels;
		float first = idMath::INFINITUM;
		float last = 0.0f;
		if( src.doc["animations"][i].IsObject() && src.doc["animations"][i].HasMember( "channels" ) && src.doc["animations"][i].HasMember( "samplers" ) )
		{
			const rapidjson::Value& anim = src.doc["animations"][i];
			for( rapidjson::SizeType c = 0; c < anim["channels"].Size(); c++ )
			{
				const rapidjson::Value& channel = anim["channels"][c];
				if( !channel.HasMember( "target" ) || !channel["target"].HasMember( "node" ) || !channel["target"].HasMember( "path" ) || !channel.HasMember( "sampler" ) )
				{
					continue;
				}
				const idStr path = channel["target"]["path"].GetString();
				const int sampler = channel["sampler"].GetInt();
				const int node = channel["target"]["node"].GetInt();
				const int what = path == "translation" ? 0 : path == "rotation" ? 1 : path == "scale" ? 2 : -1;
				if( what < 0 || node < 0 || node >= numNodes || sampler < 0 || sampler >= ( int )anim["samplers"].Size() )
				{
					continue;
				}
				const rapidjson::Value& s = anim["samplers"][sampler];
				keys_t& k = channels.Alloc();
				k.node = node;
				k.what = what;
				k.how = s.HasMember( "interpolation" ) && s["interpolation"].IsString() ? s["interpolation"].GetString() : "LINEAR";
				ReadNumbers( src, s["input"].GetInt(), 1, k.times );
				ReadNumbers( src, s["output"].GetInt(), what == 1 ? 4 : 3, k.values );
				if( k.times.Num() == 0 || k.values.Num() < ( what == 1 ? 4 : 3 ) * ( k.how == "CUBICSPLINE" ? 3 : 1 ) )
				{
					channels.RemoveIndex( channels.Num() - 1 );
					continue;
				}
				first = Min( first, k.times[0] );
				last = Max( last, k.times[k.times.Num() - 1] );
				for( int v = 3; what == 2 && k.how != "CUBICSPLINE" && v < k.values.Num(); v++ )
				{
					sizes |= idMath::Fabs( k.values[v] - k.values[v - 3] ) > 0.02f * idMath::Fabs( k.values[v] );
				}
			}
		}
		const int frames = channels.Num() == 0 ? 2 : idMath::ClampInt( 2, MAX_FRAMES, idMath::Ftoi( ( last - first ) * RATE + 0.5f ) + 1 );
		idList<float> times;
		idList<idList<float>> where, turned;
		where.SetNum( joints.Num() );
		turned.SetNum( joints.Num() );
		for( int f = 0; f < frames; f++ )
		{
			times.Append( f / RATE );
			idList<nodeTRS_t> now = rest;
			for( int c = 0; c < channels.Num(); c++ )
			{
				nodeTRS_t& n = now[channels[c].node];
				SampleKeys( channels[c].times, channels[c].values, channels[c].what == 1 ? 4 : 3, channels[c].how, first + times[f], channels[c].what == 0 ? n.t : channels[c].what == 1 ? n.q : n.s );
			}
			idList<gltfXform_t> moved, plain;
			Worlds( now, moved );
			plain.SetNum( joints.Num() );
			for( int j = 0; j < joints.Num(); j++ )
			{
				WithoutSize( moved[joints[j]], plain[j] );
				gltfXform_t local = plain[j];
				if( jointParent[j] >= 0 )
				{
					XformFrom( plain[jointParent[j]], plain[j], local );
				}
				float q[4];
				XformQuat( local, q );
				for( int k = 0; k < 3; k++ )
				{
					where[j].Append( local.t[k] );
				}
				for( int k = 0; k < 4; k++ )
				{
					turned[j].Append( q[k] );
				}
			}
		}
		const int input = AppendAccessor( src, times.Ptr(), frames * sizeof( float ), frames, "SCALAR", &times[0], &times[frames - 1] );
		rapidjson::Value made( rapidjson::kObjectType );
		if( src.doc["animations"][i].IsObject() && src.doc["animations"][i].HasMember( "name" ) )
		{
			rapidjson::Value name( src.doc["animations"][i]["name"], alloc );
			made.AddMember( "name", name, alloc );
		}
		made.AddMember( "samplers", rapidjson::Value( rapidjson::kArrayType ), alloc );
		made.AddMember( "channels", rapidjson::Value( rapidjson::kArrayType ), alloc );
		for( int j = 0; j < joints.Num(); j++ )
		{
			AddSampler( made, alloc, input, AppendAccessor( src, where[j].Ptr(), where[j].Num() * sizeof( float ), frames, "VEC3" ), 1 + j, "translation" );
			AddSampler( made, alloc, input, AppendAccessor( src, turned[j].Ptr(), turned[j].Num() * sizeof( float ), frames, "VEC4" ), 1 + j, "rotation" );
		}
		src.doc["animations"][i] = made;
	}
	if( sizes )
	{
		warnings.Append( "Some of its animations change the size of its bones, which the game can't do: they stay the size they are." );
	}

	// the meshes, each by itself, as they stand
	rapidjson::Value newMeshes( rapidjson::kArrayType ), newMeshNodes( rapidjson::kArrayType );
	bool shapes = false;
	int leftOut = 0;
	for( int n = 0; n < numNodes; n++ )
	{
		if( !nodes[n].HasMember( "mesh" ) || !nodes[n]["mesh"].IsInt() || nodes[n]["mesh"].GetInt() < 0 || nodes[n]["mesh"].GetInt() >= ( int )src.doc["meshes"].Size() )
		{
			continue;
		}
		const int skinIndex = nodes[n].HasMember( "skin" ) && nodes[n]["skin"].IsInt() ? nodes[n]["skin"].GetInt() : -1;
		const bool skinned = skinIndex >= 0 && skinIndex < ( int )src.doc["skins"].Size();
		int holder = n;
		while( holder >= 0 && jointOf[holder] < 0 )
		{
			holder = parent[holder];
		}
		if( !skinned && holder < 0 )
		{
			leftOut++;
			continue;
		}
		// where each of its skin's bones has taken the mesh, from where it was bound
		idList<gltfXform_t> moves;
		idList<int> bones;
		if( skinned )
		{
			idList<float> inverse;
			const rapidjson::Value& skin = src.doc["skins"][skinIndex];
			const int accessor = skin.HasMember( "inverseBindMatrices" ) && skin["inverseBindMatrices"].IsInt() ? skin["inverseBindMatrices"].GetInt() : -1;
			ReadNumbers( src, accessor, 16, inverse );
			for( rapidjson::SizeType j = 0; j < skin["joints"].Size(); j++ )
			{
				const int node = skin["joints"][j].GetInt();
				gltfXform_t back;
				XformIdentity( back );
				if( ( int )( j + 1 ) * 16 <= inverse.Num() )
				{
					for( int r = 0; r < 3; r++ )
					{
						for( int c = 0; c < 3; c++ )
						{
							back.m[r][c] = inverse[j * 16 + c * 4 + r];
						}
						back.t[r] = inverse[j * 16 + 12 + r];
					}
				}
				XformMul( world[node], back, moves.Alloc() );
				bones.Append( jointOf[node] );
			}
		}
		rapidjson::Value mesh( src.doc["meshes"][nodes[n]["mesh"].GetInt()], alloc );
		rapidjson::Value kept( rapidjson::kArrayType );
		for( rapidjson::SizeType p = 0; mesh.HasMember( "primitives" ) && p < mesh["primitives"].Size(); p++ )
		{
			rapidjson::Value& prim = mesh["primitives"][p];
			if( !prim.HasMember( "attributes" ) || !prim["attributes"].HasMember( "POSITION" ) )
			{
				continue;
			}
			rapidjson::Value& attribs = prim["attributes"];
			auto Read = [&]( const char* name, int width, idList<float>& to, bool whole )
			{
				ReadNumbers( src, attribs.HasMember( name ) && attribs[name].IsInt() ? attribs[name].GetInt() : -1, width, to, whole );
			};
			idList<float> position, normal, tangent, ids[2], weights[2];
			Read( "POSITION", 3, position, false );
			Read( "NORMAL", 3, normal, false );
			Read( "TANGENT", 4, tangent, false );
			Read( "JOINTS_0", 4, ids[0], true );
			Read( "JOINTS_1", 4, ids[1], true );
			Read( "WEIGHTS_0", 4, weights[0], false );
			Read( "WEIGHTS_1", 4, weights[1], false );
			const int verts = position.Num() / 3;
			if( verts == 0 )
			{
				continue;
			}
			idList<unsigned short> newIds;
			idList<float> newWeights;
			float mins[3] = { idMath::INFINITUM, idMath::INFINITUM, idMath::INFINITUM };
			float maxs[3] = { -idMath::INFINITUM, -idMath::INFINITUM, -idMath::INFINITUM };
			for( int v = 0; v < verts; v++ )
			{
				// the four bones that pull it most
				int best[4] = { 0, 0, 0, 0 };
				float pull[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
				for( int set = 0; skinned && set < 2; set++ )
				{
					for( int k = 0; k < 4 && v * 4 + k < Min( ids[set].Num(), weights[set].Num() ); k++ )
					{
						const int bone = idMath::Ftoi( ids[set][v * 4 + k] );
						const float w = weights[set][v * 4 + k];
						if( bone < 0 || bone >= moves.Num() || w <= 0.0f )
						{
							continue;
						}
						for( int at = 0; at < 4; at++ )
						{
							if( w > pull[at] )
							{
								for( int m = 3; m > at; m-- )
								{
									best[m] = best[m - 1];
									pull[m] = pull[m - 1];
								}
								best[at] = bone;
								pull[at] = w;
								break;
							}
						}
					}
				}
				const float all = pull[0] + pull[1] + pull[2] + pull[3];
				gltfXform_t move;
				if( all > 0.0f )
				{
					memset( &move, 0, sizeof( move ) );
					for( int k = 0; k < 4; k++ )
					{
						pull[k] /= all;
						for( int r = 0; r < 3 && pull[k] > 0.0f; r++ )
						{
							for( int c = 0; c < 3; c++ )
							{
								move.m[r][c] += moves[best[k]].m[r][c] * pull[k];
							}
							move.t[r] += moves[best[k]].t[r] * pull[k];
						}
						newIds.Append( pull[k] > 0.0f ? bones[best[k]] : 0 );
						newWeights.Append( pull[k] );
					}
				}
				else
				{
					// nothing pulls it: with what it hangs from, or the top bone
					move = world[n];
					for( int k = 0; k < 4; k++ )
					{
						newIds.Append( k == 0 && holder >= 0 ? jointOf[holder] : 0 );
						newWeights.Append( k == 0 ? 1.0f : 0.0f );
					}
				}
				auto Turn = [&move]( float* at, float add )
				{
					const float was[3] = { at[0], at[1], at[2] };
					for( int r = 0; r < 3; r++ )
					{
						at[r] = move.m[r][0] * was[0] + move.m[r][1] * was[1] + move.m[r][2] * was[2] + move.t[r] * add;
					}
				};
				Turn( &position[v * 3], 1.0f );
				for( int k = 0; k < 3; k++ )
				{
					mins[k] = Min( mins[k], position[v * 3 + k] );
					maxs[k] = Max( maxs[k], position[v * 3 + k] );
				}
				if( v * 3 + 2 < normal.Num() )
				{
					Turn( &normal[v * 3], 0.0f );
					reinterpret_cast<idVec3*>( &normal[v * 3] )->Normalize();
				}
				if( v * 4 + 3 < tangent.Num() )
				{
					Turn( &tangent[v * 4], 0.0f );
					reinterpret_cast<idVec3*>( &tangent[v * 4] )->Normalize();
				}
			}
			rapidjson::Value fresh( rapidjson::kObjectType );
			const int at = AppendAccessor( src, position.Ptr(), position.Num() * sizeof( float ), verts, "VEC3" );
			src.doc["accessors"][at].AddMember( "min", Numbers( mins, 3, alloc ), alloc );
			src.doc["accessors"][at].AddMember( "max", Numbers( maxs, 3, alloc ), alloc );
			fresh.AddMember( "POSITION", at, alloc );
			if( normal.Num() == verts * 3 )
			{
				fresh.AddMember( "NORMAL", AppendAccessor( src, normal.Ptr(), normal.Num() * sizeof( float ), verts, "VEC3" ), alloc );
			}
			if( tangent.Num() == verts * 4 )
			{
				fresh.AddMember( "TANGENT", AppendAccessor( src, tangent.Ptr(), tangent.Num() * sizeof( float ), verts, "VEC4" ), alloc );
			}
			fresh.AddMember( "JOINTS_0", AppendAccessor( src, newIds.Ptr(), newIds.Num() * sizeof( unsigned short ), verts, "VEC4", NULL, NULL, 5123 ), alloc );
			fresh.AddMember( "WEIGHTS_0", AppendAccessor( src, newWeights.Ptr(), newWeights.Num() * sizeof( float ), verts, "VEC4" ), alloc );
			for( rapidjson::Value::MemberIterator m = attribs.MemberBegin(); m != attribs.MemberEnd(); ++m )
			{
				const idStr name = m->name.GetString();
				if( name.IcmpPrefix( "TEXCOORD" ) == 0 || name.IcmpPrefix( "COLOR" ) == 0 )
				{
					rapidjson::Value key( m->name, alloc ), value( m->value, alloc );
					fresh.AddMember( key, value, alloc );
				}
			}
			shapes |= prim.HasMember( "targets" );
			prim.RemoveMember( "targets" );
			prim["attributes"] = fresh;
			rapidjson::Value copy( prim, alloc );
			kept.PushBack( copy, alloc );
		}
		if( kept.Size() == 0 )
		{
			continue;
		}
		mesh.RemoveMember( "weights" );
		mesh["primitives"] = kept;
		rapidjson::Value node( rapidjson::kObjectType );
		rapidjson::Value name( va( "mesh_%d", ( int )newMeshes.Size() ), alloc );
		node.AddMember( "name", name, alloc );
		node.AddMember( "mesh", ( int )newMeshes.Size(), alloc );
		node.AddMember( "skin", 0, alloc );
		newMeshNodes.PushBack( node, alloc );
		newMeshes.PushBack( mesh, alloc );
	}
	if( shapes )
	{
		warnings.Append( "It has shapes to change into (shape keys), which the game can't use: only its bones move it." );
	}
	if( leftOut > 0 )
	{
		warnings.Append( va( "%d of its meshes %s left out: %s tied to its skeleton.", leftOut, leftOut == 1 ? "is" : "are", leftOut == 1 ? "it isn't" : "they aren't" ) );
	}

	// and the nodes: what holds it all, the bones, the meshes
	rapidjson::Value newNodes( rapidjson::kArrayType ), top( rapidjson::kArrayType ), bones( rapidjson::kArrayType );
	idList<float> inverse;
	{
		rapidjson::Value armature( rapidjson::kObjectType );
		armature.AddMember( "name", "Armature", alloc );
		for( int j = 0; j < joints.Num(); j++ )
		{
			if( jointParent[j] < 0 )
			{
				top.PushBack( 1 + j, alloc );
			}
		}
		for( rapidjson::SizeType m = 0; m < newMeshNodes.Size(); m++ )
		{
			top.PushBack( 1 + joints.Num() + ( int )m, alloc );
		}
		armature.AddMember( "children", top, alloc );
		newNodes.PushBack( armature, alloc );
	}
	for( int j = 0; j < joints.Num(); j++ )
	{
		gltfXform_t local = bind[j];
		if( jointParent[j] >= 0 )
		{
			XformFrom( bind[jointParent[j]], bind[j], local );
		}
		float q[4];
		XformQuat( local, q );
		rapidjson::Value node( rapidjson::kObjectType ), kids( rapidjson::kArrayType );
		rapidjson::Value name( names[j].c_str(), alloc );
		node.AddMember( "name", name, alloc );
		node.AddMember( "translation", Numbers( local.t, 3, alloc ), alloc );
		node.AddMember( "rotation", Numbers( q, 4, alloc ), alloc );
		for( int k = j + 1; k < joints.Num(); k++ )
		{
			if( jointParent[k] == j )
			{
				kids.PushBack( 1 + k, alloc );
			}
		}
		if( kids.Size() > 0 )
		{
			node.AddMember( "children", kids, alloc );
		}
		newNodes.PushBack( node, alloc );
		bones.PushBack( 1 + j, alloc );
		gltfXform_t none, back;
		XformIdentity( none );
		XformFrom( bind[j], none, back );
		for( int c = 0; c < 4; c++ )
		{
			for( int r = 0; r < 4; r++ )
			{
				inverse.Append( r == 3 ? ( c == 3 ? 1.0f : 0.0f ) : c == 3 ? back.t[r] : back.m[r][c] );
			}
		}
	}
	for( rapidjson::SizeType m = 0; m < newMeshNodes.Size(); m++ )
	{
		rapidjson::Value node( newMeshNodes[m], alloc );
		newNodes.PushBack( node, alloc );
	}
	rapidjson::Value skin( rapidjson::kObjectType ), skins( rapidjson::kArrayType );
	skin.AddMember( "name", "Skin", alloc );
	skin.AddMember( "joints", bones, alloc );
	skin.AddMember( "skeleton", 0, alloc );
	skin.AddMember( "inverseBindMatrices", AppendAccessor( src, inverse.Ptr(), inverse.Num() * sizeof( float ), joints.Num(), "MAT4" ), alloc );
	skins.PushBack( skin, alloc );
	rapidjson::Value scene( rapidjson::kObjectType ), scenes( rapidjson::kArrayType ), first( rapidjson::kArrayType );
	first.PushBack( 0, alloc );
	scene.AddMember( "nodes", first, alloc );
	scenes.PushBack( scene, alloc );
	src.doc["nodes"] = newNodes;
	src.doc["skins"] = skins;
	src.doc["meshes"] = newMeshes;
	src.doc.RemoveMember( "scenes" );
	src.doc.RemoveMember( "scene" );
	src.doc.AddMember( "scenes", scenes, alloc );
	src.doc.AddMember( "scene", 0, alloc );
	Align4( src.bin, 0 );
	src.doc["buffers"][0]["byteLength"].SetInt( src.bin.Num() );
}

// takes the numbers nothing uses any more out of the file. What was there keeps its place in the
// lists, so everything that points into them stays right
static void DropUnused( gltfSource_t& src )
{
	if( !src.doc.HasMember( "accessors" ) || !src.doc.HasMember( "bufferViews" ) )
	{
		return;
	}
	idList<bool> used, usedViews;
	used.SetNum( ( int )src.doc["accessors"].Size() );
	usedViews.SetNum( ( int )src.doc["bufferViews"].Size() );
	memset( used.Ptr(), 0, used.Num() * sizeof( bool ) );
	memset( usedViews.Ptr(), 0, usedViews.Num() * sizeof( bool ) );
	auto Use = [&]( const rapidjson::Value & v )
	{
		if( v.IsInt() && v.GetInt() >= 0 && v.GetInt() < used.Num() )
		{
			used[v.GetInt()] = true;
		}
	};
	for( rapidjson::SizeType m = 0; m < src.doc["meshes"].Size(); m++ )
	{
		const rapidjson::Value& prims = src.doc["meshes"][m]["primitives"];
		for( rapidjson::SizeType p = 0; p < prims.Size(); p++ )
		{
			for( rapidjson::Value::ConstMemberIterator a = prims[p]["attributes"].MemberBegin(); a != prims[p]["attributes"].MemberEnd(); ++a )
			{
				Use( a->value );
			}
			if( prims[p].HasMember( "indices" ) )
			{
				Use( prims[p]["indices"] );
			}
		}
	}
	for( rapidjson::SizeType s = 0; s < src.doc["skins"].Size(); s++ )
	{
		if( src.doc["skins"][s].HasMember( "inverseBindMatrices" ) )
		{
			Use( src.doc["skins"][s]["inverseBindMatrices"] );
		}
	}
	for( rapidjson::SizeType i = 0; src.doc.HasMember( "animations" ) && i < src.doc["animations"].Size(); i++ )
	{
		const rapidjson::Value& samplers = src.doc["animations"][i]["samplers"];
		for( rapidjson::SizeType s = 0; s < samplers.Size(); s++ )
		{
			Use( samplers[s]["input"] );
			Use( samplers[s]["output"] );
		}
	}
	for( int i = 0; i < used.Num(); i++ )
	{
		rapidjson::Value& acc = src.doc["accessors"][i];
		if( !used[i] )
		{
			acc["count"].SetInt( 1 );
		}
		else if( acc.HasMember( "sparse" ) )
		{
			return;		// it points at more of them
		}
		else if( acc.HasMember( "bufferView" ) && acc["bufferView"].IsInt() && acc["bufferView"].GetInt() >= 0 && acc["bufferView"].GetInt() < usedViews.Num() )
		{
			usedViews[acc["bufferView"].GetInt()] = true;
		}
	}
	for( rapidjson::SizeType i = 0; src.doc.HasMember( "images" ) && i < src.doc["images"].Size(); i++ )
	{
		const rapidjson::Value& image = src.doc["images"][i];
		if( image.HasMember( "bufferView" ) && image["bufferView"].IsInt() && image["bufferView"].GetInt() >= 0 && image["bufferView"].GetInt() < usedViews.Num() )
		{
			usedViews[image["bufferView"].GetInt()] = true;
		}
	}
	rapidjson::Document::AllocatorType& alloc = src.doc.GetAllocator();
	idList<byte> bin;
	bin.SetNum( 64 );		// as much as one of anything takes, for the ones left in the lists
	memset( bin.Ptr(), 0, 64 );
	for( int i = 0; i < usedViews.Num(); i++ )
	{
		rapidjson::Value& view = src.doc["bufferViews"][i];
		const int offset = view.HasMember( "byteOffset" ) ? view["byteOffset"].GetInt() : 0;
		const int length = view["byteLength"].GetInt();
		int to = 0;
		if( usedViews[i] && offset >= 0 && offset + length <= src.bin.Num() )
		{
			Align4( bin, 0 );
			to = bin.Num();
			bin.SetNum( to + length );
			memcpy( bin.Ptr() + to, src.bin.Ptr() + offset, length );
		}
		view["byteLength"].SetInt( to > 0 ? length : 64 );
		view.RemoveMember( "byteOffset" );
		view.AddMember( "byteOffset", to, alloc );
	}
	for( int i = 0; i < used.Num(); i++ )
	{
		rapidjson::Value& acc = src.doc["accessors"][i];
		if( !used[i] && acc.HasMember( "byteOffset" ) )
		{
			acc["byteOffset"].SetInt( 0 );
		}
	}
	Align4( bin, 0 );
	src.bin = bin;
	src.doc["buffers"][0]["byteLength"].SetInt( src.bin.Num() );
}

// the braces after an animation in the definition as it is now, with the events in them; "" when it has none
static idStr AnimationBlock( const idStr& def, const char* anim )
{
	idLexer src( def.c_str(), def.Length(), "animated", LEXFL_NOSTRINGCONCAT | LEXFL_ALLOWPATHNAMES | LEXFL_NOFATALERRORS | LEXFL_NOSTRINGESCAPECHARS | LEXFL_NOERRORS | LEXFL_NOWARNINGS );
	idToken token;
	while( src.ReadToken( &token ) )
	{
		if( token != "anim" || !src.ReadToken( &token ) || token.Icmp( anim ) != 0 || !src.ReadToken( &token ) )
		{
			continue;
		}
		if( !src.CheckTokenString( "{" ) )
		{
			return "";
		}
		const int start = src.GetFileOffset();
		while( src.ReadToken( &token ) )
		{
			if( token == "}" )
			{
				return def.Mid( start, src.GetFileOffset() - 1 - start );
			}
		}
	}
	return "";
}

static bool WriteAnimated( const model_t& m )
{
	const idStr path = AnimatedDefFile( m.name );
	idStr before;
	char* old = NULL;
	if( fileSystem->ReadFile( path, ( void** )&old ) > 0 && old != NULL )
	{
		before = old;
		fileSystem->FreeFile( old );
	}
	const idStr thing = AnimatedClass( m.name );
	idStr stem = m.model;
	stem.StripFileExtension();
	idStr text = "// Written by Daedalus from the model's animations. Daedalus writes it again when the model is updated, and keeps the events on their frames.\n\n";
	text += va( "model %s {\n", thing.c_str() );
	text += va( "\toptions - scale %g - rotate %g%s\n", LoadScale( m ), m.turn, m.addOrigin ? " - addorigin" : "" );	// as the .import says
	text += va( "\tmesh %s\n", m.model.c_str() );
	for( int i = 0; i < m.animations.Num(); i++ )
	{
		text += va( "\tanim %s %s.%s.glb", m.animations[i].c_str(), stem.c_str(), m.animations[i].c_str() );
		const idStr block = AnimationBlock( before, m.animations[i] );
		if( block.Length() > 0 )
		{
			text += " {";
			text += block;
			text += "}";
		}
		text += "\n";
	}
	text += va( "\tanim %s %s.%s.glb\n", RAGDOLL_POSE, stem.c_str(), RAGDOLL_POSE );
	text += "}\n\n";
	text += va( "entityDef %s {\n", thing.c_str() );
	text += va( "\t\"editor_usage\" \"%s, playing its animations. Made by Daedalus from the model.\"\n", m.name.c_str() );
	text += "\t\"editor_color\" \"0.6 0.8 1\"\n";
	text += "\t\"spawnclass\" \"idAnimated\"\n";
	text += va( "\t\"model\" \"%s\"\n", thing.c_str() );
	text += "\t\"blend_in\" \"6\"\n";
	text += "\t\"back_to_start\" \"1\"\n";
	text += "}\n";
	if( text.Cmp( before ) != 0 )
	{
		if( fileSystem->WriteFile( path, text.c_str(), text.Length(), "fs_basepath" ) != text.Length() )
		{
			return false;
		}
	}
	if( !m.reloading || before.IsEmpty() )
	{
		declManager->ReloadFile( path, true );	// else CharacterChanged does
	}
	return true;
}

static idStr RagdollDefFile( const char* name )
{
	return va( "def/imported_%s.def", name );	// decl folders aren't searched below their top level
}

static idStr RagdollAFFile( const char* name )
{
	return va( "af/imported_%s.af", name );
}

idStr RagdollName( const char* name )
{
	return va( "imported_%s", name );
}

idStr RagdollClass( const char* name )
{
	return va( "ragdoll_%s", name );
}

struct ragdollBody_t
{
	int			start;		// the joint it starts at (and is named after)
	int			end;		// the joint it reaches to
	int			parent;		// the body it hangs from, -1 for the first
	idList<int>	children;
};

struct ragdollBuilder_t
{
	const skeleton_t*		skel;
	idList<idVec3>			pos;		// in game units
	idList< idList<int> >	children;
	idList<float>			reach;		// how far each joint's descendants reach from it
	float					stepLength;	// a body is at least about this long
	float					minLength;	// shorter ones stay part of the body they hang from
	float					height;
	idList<ragdollBody_t>	bodies;
};

static const int RAGDOLL_MAX_BODIES = 24;

// the way a body carries on from a joint: its longest branch, passing over mirrored pairs
// (at the hips that's the spine, not a leg; at the chest, the neck, not an arm)
static int MainChild( const ragdollBuilder_t& b, int joint )
{
	const idList<int>& kids = b.children[joint];
	idList<float> span;
	for( int i = 0; i < kids.Num(); i++ )
	{
		span.Append( ( b.pos[kids[i]] - b.pos[joint] ).Length() + b.reach[kids[i]] );
	}
	for( int pass = 0; pass < 2; pass++ )
	{
		int best = -1;
		for( int i = 0; i < kids.Num(); i++ )
		{
			bool twin = false;
			for( int k = 0; k < kids.Num() && pass == 0; k++ )
			{
				twin |= k != i && idMath::Fabs( span[i] - span[k] ) < 0.1f * Max( span[i], span[k] );
			}
			if( !twin && ( best < 0 || span[i] > span[best] ) )
			{
				best = i;
			}
		}
		if( best >= 0 )
		{
			return kids[best];
		}
	}
	return -1;
}

static int MakeRagdollBody( ragdollBuilder_t& b, int start, int parent )
{
	if( b.bodies.Num() >= RAGDOLL_MAX_BODIES )
	{
		return -1;
	}
	// follow the longest way down until the body is long enough
	idList<int> path;
	path.Append( start );
	int end = start;
	while( ( b.pos[end] - b.pos[start] ).Length() < b.stepLength )
	{
		const int next = MainChild( b, end );
		if( next < 0 )
		{
			break;
		}
		end = next;
		path.Append( end );
	}
	if( ( b.pos[end] - b.pos[start] ).Length() < b.minLength )
	{
		return -1;		// too small: part of the body above
	}

	const int id = b.bodies.Num();
	ragdollBody_t& body = b.bodies.Alloc();
	body.start = start;
	body.end = end;
	body.parent = parent;
	if( parent >= 0 )
	{
		b.bodies[parent].children.Append( id );
	}

	// branches along the way (arms off the chest, legs off the hips), then on past the end
	for( int i = 0; i < path.Num() - 1; i++ )
	{
		for( int k = 0; k < b.children[path[i]].Num(); k++ )
		{
			const int c = b.children[path[i]][k];
			if( c != path[i + 1] )
			{
				MakeRagdollBody( b, c, id );
			}
		}
	}
	MakeRagdollBody( b, end, id );
	return id;
}

static bool SafeJointName( const idStr& name )
{
	if( name.IsEmpty() )
	{
		return false;
	}
	for( int i = 0; i < name.Length(); i++ )
	{
		if( name[i] == ' ' || name[i] == '"' || name[i] == '\t' || name[i] == '*' || ( name[i] == '-' && i == 0 ) )
		{
			return false;
		}
	}
	return true;
}

// the ragdoll's text: an articulated figure, the model with its pose, and a thing to place
static bool BuildRagdoll( const model_t& m, const skeleton_t& skel, idStr& afText, idStr& defText, int& numBodies, idStr& error )
{
	for( int j = 0; j < skel.names.Num(); j++ )
	{
		if( !SafeJointName( skel.names[j] ) )
		{
			error = va( "a bone is named \"%s\"; ragdolls need bone names without spaces. Rename it in your modelling program.", skel.names[j].c_str() );
			return false;
		}
		for( int k = 0; k < j; k++ )
		{
			if( skel.names[k] == skel.names[j] )
			{
				error = va( "two bones are both named \"%s\"; give each bone its own name.", skel.names[j].c_str() );
				return false;
			}
		}
	}

	ragdollBuilder_t b;
	b.skel = &skel;
	const float scale = LoadScale( m );	// the stored model is already its size
	idBounds bounds;
	bounds.Clear();
	for( int j = 0; j < skel.positions.Num(); j++ )
	{
		b.pos.Append( skel.positions[j] * scale );
		bounds.AddPoint( b.pos[j] );
	}
	b.children.SetNum( skel.names.Num() );
	b.reach.SetNum( skel.names.Num() );
	for( int j = 0; j < skel.names.Num(); j++ )
	{
		b.reach[j] = 0.0f;
		if( skel.parents[j] >= 0 )
		{
			b.children[skel.parents[j]].Append( j );
		}
	}
	// reach: walk up from each joint (parents come in any order in a glTF skin)
	for( int j = 0; j < skel.names.Num(); j++ )
	{
		int guard = 0;
		for( int p = skel.parents[j]; p >= 0 && guard < 1024; p = skel.parents[p], guard++ )
		{
			b.reach[p] = Max( b.reach[p], ( b.pos[j] - b.pos[p] ).Length() );
		}
	}
	const idVec3 size = bounds[1] - bounds[0];
	b.height = Max( size.x, Max( size.y, size.z ) );
	if( b.height < 1.0f )
	{
		error = "its skeleton is too small to make a ragdoll from.";
		return false;
	}
	b.stepLength = 0.12f * b.height;
	b.minLength = 0.04f * b.height;

	// from the top bone; any other top bones hang from the first body. The first body is
	// fixed to the "origin" joint (the game's rule): the engine's own above the skeleton,
	// unless the skeleton has one, which then isn't a bone of its own.
	const bool hasOrigin = HasOriginJoint( skel );
	idList<int> roots;
	for( int j = 0; j < skel.names.Num(); j++ )
	{
		const int p = skel.parents[j];
		if( p < 0 ? skel.names[j] != "origin" : ( skel.names[p] == "origin" && skel.parents[p] < 0 ) )
		{
			roots.Append( j );
		}
	}
	if( roots.Num() == 0 || MakeRagdollBody( b, roots[0], -1 ) != 0 )
	{
		error = "its skeleton is too small or too short to make a ragdoll from.";
		return false;
	}
	for( int i = 1; i < roots.Num(); i++ )
	{
		MakeRagdollBody( b, roots[i], 0 );
	}
	if( b.bodies.Num() < 2 )
	{
		error = "its skeleton has only one long bone, so it would fall as one stiff piece. A ragdoll needs at least two.";
		return false;
	}

	const idStr afName = RagdollName( m.name );
	afText = "// Written by Daedalus from the model's skeleton. Daedalus writes it again when the model is updated.\n\n";
	afText += va( "articulatedFigure %s {\n\n", afName.c_str() );
	afText += "settings {\n";
	afText += va( "\tmodel \"%s\"\n", afName.c_str() );
	afText += "\tskin \"\"\n";
	afText += "\tfriction 0.01, 0.01, 0.5, 0.5\n";
	afText += "\tsuspendSpeed 20, 30, 40, 60\n";
	afText += "\tnoMoveTime 1\n";
	afText += "\tnoMoveTranslation 10\n";
	afText += "\tnoMoveRotation 10\n";
	afText += "\tminMoveTime -1\n";
	afText += "\tmaxMoveTime 15\n";
	afText += "\ttotalMass -1\n";
	afText += "\tcontents corpse\n";
	afText += "\tclipMask solid, corpse\n";
	afText += "\tselfCollision 1\n";
	afText += "}\n";

	for( int i = 0; i < b.bodies.Num(); i++ )
	{
		const ragdollBody_t& body = b.bodies[i];
		const char* s = skel.names[body.start].c_str();
		const char* e = skel.names[body.end].c_str();
		const float length = ( b.pos[body.end] - b.pos[body.start] ).Length();
		// the body the others hang from (hips, chest) is wider than a limb
		const float width = body.children.Num() >= 2 ? idMath::ClampFloat( 0.06f * b.height, 0.14f * b.height, 0.5f * length ) :
							idMath::ClampFloat( 0.03f * b.height, 0.1f * b.height, 0.3f * length );
		// the first body holds everything from the origin down that no other body does
		idStr contained = va( "*%s", i == 0 ? "origin" : s );
		for( int k = 0; k < body.children.Num(); k++ )
		{
			contained += va( " -*%s", skel.names[b.bodies[body.children[k]].start].c_str() );
		}
		afText += va( "\nbody \"%s\" {\n", s );
		afText += va( "\tjoint \"%s\"\n", i == 0 ? "origin" : s );
		afText += "\tmod orientation\n";
		afText += va( "\tmodel bone( joint( \"%s\" ), joint( \"%s\" ), %g )\n", s, e, width );
		afText += va( "\torigin bonecenter( \"%s\", \"%s\" )\n", s, e );
		afText += "\tdensity 0.1\n";
		afText += "\tfriction 0.01, 0.01, 0.5\n";
		afText += "\tcontents corpse\n";
		afText += "\tclipMask solid, corpse\n";
		afText += "\tselfCollision 1\n";
		afText += va( "\tcontainedJoints \"%s\"\n", contained.c_str() );
		afText += "}\n";
	}
	for( int i = 1; i < b.bodies.Num(); i++ )
	{
		const ragdollBody_t& body = b.bodies[i];
		const char* s = skel.names[body.start].c_str();
		const char* e = skel.names[body.end].c_str();
		afText += va( "\nuniversalJoint \"%s\" {\n", s );
		afText += va( "\tbody1 \"%s\"\n", s );
		afText += va( "\tbody2 \"%s\"\n", skel.names[b.bodies[body.parent].start].c_str() );
		afText += va( "\tanchor joint( \"%s\" )\n", s );
		afText += va( "\tshafts bonedir( \"%s\", \"%s\" ), -bonedir( \"%s\", \"%s\" )\n", s, e, s, e );
		afText += "\tfriction 0.8\n";
		afText += va( "\tconeLimit bonedir( \"%s\", \"%s\" ), %d\n", s, e, body.parent == 0 ? 75 : 60 );
		afText += "}\n";
	}
	afText += "\n}\n";

	defText = "// Written by Daedalus for the model's ragdoll. Daedalus writes it again when the model is updated.\n\n";
	defText += va( "model %s {\n", afName.c_str() );
	defText += va( "\toptions - scale %g - rotate %g%s\n", scale, m.turn, hasOrigin ? "" : " - addorigin" );	// as the .import says
	defText += va( "\tmesh %s\n", m.model.c_str() );
	idStr pose = m.model;
	pose.StripFileExtension();
	defText += va( "\tanim %s %s.%s.glb\n", RAGDOLL_POSE, pose.c_str(), RAGDOLL_POSE );
	defText += "}\n\n";
	defText += va( "entityDef %s {\n", RagdollClass( m.name ).c_str() );
	defText += va( "\t\"editor_usage\" \"%s as a ragdoll: it falls limp when the level starts, and things knock it about. Made by Daedalus from the model's skeleton.\"\n", m.name.c_str() );
	defText += "\t\"editor_color\" \"0.6 0.8 1\"\n";
	defText += "\t\"spawnclass\" \"idAFEntity_Generic\"\n";
	defText += va( "\t\"model\" \"%s\"\n", afName.c_str() );
	defText += va( "\t\"articulatedFigure\" \"%s\"\n", afName.c_str() );
	defText += "}\n";
	numBodies = b.bodies.Num();
	return true;
}

static bool WriteTextFile( const char* path, const idStr& text )
{
	return fileSystem->WriteFile( path, text.c_str(), text.Length(), "fs_basepath" ) == text.Length();
}

static bool HasRagdollFiles( const char* name )
{
	return fileSystem->ReadFile( RagdollAFFile( name ), NULL ) > 0;
}

bool HasRagdoll( const char* name )
{
	return HasRagdollFiles( name );
}

// write (or write again) a model's ragdoll, and load it
static bool WriteRagdoll( const model_t& m, idStr& message )
{
	if( !m.skinned || ( m.sourceType != "glb" && m.sourceType != "gltf" ) )
	{
		message = m.skinned ? va( "%s was brought in from an .fbx, which comes in standing still. Export it as glTF (.glb) to make a ragdoll.", m.name.c_str() ) :
				  va( "%s has no skeleton, so it can't be a ragdoll.", m.name.c_str() );
		return false;
	}
	gltfSource_t src;
	idStr error;
	idStr osPath = fileSystem->RelativePathToOSPath( m.model, "fs_basepath" );
	skeleton_t skel;
	if( !ReadGltf( osPath, src, error ) || !ReadSkeleton( src.doc, skel, error ) )
	{
		message = va( "Couldn't make a ragdoll of %s: %s", m.name.c_str(), error.c_str() );
		return false;
	}
	const bool isNew = !HasRagdollFiles( m.name );
	idStr afText, defText;
	int numBodies = 0;
	if( !BuildRagdoll( m, skel, afText, defText, numBodies, error ) )
	{
		message = va( "Couldn't make a ragdoll of %s: %s", m.name.c_str(), error.c_str() );
		return false;
	}
	if( !WriteTextFile( RagdollAFFile( m.name ), afText ) || !WriteTextFile( RagdollDefFile( m.name ), defText ) )
	{
		message = va( "Couldn't write the ragdoll files for %s.", m.name.c_str() );
		return false;
	}
	if( !m.reloading || isNew )
	{
		declManager->ReloadFile( RagdollAFFile( m.name ), true );	// else CharacterChanged does
		declManager->ReloadFile( RagdollDefFile( m.name ), true );
	}
	message = va( "Made a ragdoll of %s: %d bodies from %d bones", m.name.c_str(), numBodies, skel.names.Num() );
	return true;
}

bool MakeRagdoll( const char* name, idStr& message )
{
	model_t* m = FindEditable( name );
	if( m == NULL )
	{
		message = va( "There's no model called %s.", name );
		return false;
	}
	// models brought in before ragdolls existed don't have the pose yet
	if( m->skinned && ( m->sourceType == "glb" || m->sourceType == "gltf" ) )
	{
		void* buffer = NULL;
		const int length = fileSystem->ReadFile( m->model, &buffer );
		bool hasPose = false;
		const char* const pose = "\"" RAGDOLL_POSE "\"";
		const int poseLength = idStr::Length( pose );
		for( int i = 0; buffer != NULL && i + poseLength <= length && !hasPose; i++ )
		{
			hasPose = memcmp( ( const char* )buffer + i, pose, poseLength ) == 0;
		}
		if( buffer != NULL )
		{
			fileSystem->FreeFile( buffer );
		}
		if( !hasPose && !DoImport( *m, message, false ) )
		{
			return false;
		}
	}
	return WriteRagdoll( *m, message );
}

const model_t* FindByRagdollClass( const char* classname )
{
	if( idStr::Icmpn( classname, "ragdoll_", 8 ) != 0 )
	{
		return NULL;
	}
	return FindByName( classname + 8 );
}

bool ImportFile( const char* sourcePath, idStr& name, idStr& message )
{
	Refresh();
	if( !IsModelFile( sourcePath ) )
	{
		message = "Only .glb, .gltf, .fbx and .obj models can be brought in.";
		return false;
	}
	idStr osPath = sourcePath;
	osPath.BackSlashesToSlashes();
	const idStr stored = StoredSourcePath( osPath );

	// the same file again is an update
	for( int i = 0; i < models.Num(); i++ )
	{
		if( models[i].source.Icmp( stored ) == 0 )
		{
			name = models[i].name;
			return DoImport( models[i], message, false );
		}
	}

	idStr base = osPath;
	base.StripPath();
	base.StripFileExtension();
	idStr ext;
	osPath.ExtractFileExtension( ext );
	ext.ToLower();

	model_t m;
	m.name = UniqueName( base );
	m.source = stored;
	m.sourceType = ( ext == "obj" || ext == "fbx" || ext == "gltf" ) ? ext : idStr( "glb" );
	m.model = va( "%s/%s/%s.%s", IMPORTED_DIR, m.name.c_str(), m.name.c_str(), ( m.sourceType == "obj" || m.sourceType == "fbx" ) ? "obj" : "glb" );
	if( !DoImport( m, message, true ) )
	{
		return false;
	}
	models.Append( m );
	name = m.name;
	return true;
}

bool Reimport( const char* name, idStr& message )
{
	Refresh();
	model_t* m = FindEditable( name );
	if( m == NULL )
	{
		message = va( "There's no imported model called %s.", name );
		return false;
	}
	return DoImport( *m, message, false );
}

bool SetMadeIn( const char* name, madeIn_t madeIn, float customScale, idStr& message )
{
	Refresh();
	model_t* m = FindEditable( name );
	if( m == NULL )
	{
		message = va( "There's no imported model called %s.", name );
		return false;
	}
	const madeIn_t oldMadeIn = m->madeIn;
	const float oldScale = m->customScale;
	m->madeIn = madeIn;
	if( customScale > 0.0f )
	{
		m->customScale = customScale;
	}
	if( !DoImport( *m, message, false ) )
	{
		m->madeIn = oldMadeIn;
		m->customScale = oldScale;
		return false;
	}
	return true;
}

bool SetTurn( const char* name, float degrees, idStr& message )
{
	Refresh();
	model_t* m = FindEditable( name );
	if( m == NULL )
	{
		message = va( "There's no imported model called %s.", name );
		return false;
	}
	const float oldTurn = m->turn;
	m->turn = idMath::AngleNormalize360( degrees );
	if( !DoImport( *m, message, false ) )
	{
		m->turn = oldTurn;
		return false;
	}
	return true;
}

void SettingsFiles( const char* name, idStrList& paths )
{
	paths.Append( SettingsPath( name ) );
	paths.Append( RagdollAFFile( name ) );
	paths.Append( RagdollDefFile( name ) );
	paths.Append( AnimatedDefFile( name ) );
}

bool FilesRestored( const idStrList& paths )
{
	bool any = false;
	Refresh();
	for( int i = 0; i < models.Num(); i++ )
	{
		model_t& m = models[i];
		const bool settings = paths.FindIndex( SettingsPath( m.name ) ) >= 0;
		const bool ragdoll = paths.FindIndex( RagdollAFFile( m.name ) ) >= 0;
		if( settings )
		{
			model_t restored;
			if( ReadSettings( m.name, restored, NULL ) )
			{
				m.madeIn = restored.madeIn;
				m.customScale = restored.customScale;
				m.turn = restored.turn;
				idStr message;
				if( !DoImport( m, message, false, true ) )
				{
					// the file it came from has gone: the settings are back, and a glTF reads them itself
					Activity( message );
					m.reloading = m.skinned && m.sourceType != "fbx";
					ReloadInEngine( m, false, idStrList(), true );
				}
				any = true;
			}
		}
		if( ragdoll && !settings && HasRagdollFiles( m.name ) )
		{
			declManager->ReloadFile( RagdollAFFile( m.name ), true );
			declManager->ReloadFile( RagdollDefFile( m.name ), true );
			any = true;
		}
	}
	return any;
}

void Refresh()
{
	if( modelsRead )
	{
		return;
	}
	modelsRead = true;
	models.Clear();
	idStrList folders;
	const idStr root = fileSystem->RelativePathToOSPath( IMPORTED_DIR, "fs_basepath" );
	Sys_ListFiles( root, "/", folders );
	folders.SortWithTemplate( idSort_PathStr() );
	for( int i = 0; i < folders.Num(); i++ )
	{
		if( folders[i] == "." || folders[i] == ".." )
		{
			continue;
		}
		model_t m;
		if( ReadSettings( folders[i], m, NULL ) )
		{
			models.Append( m );
		}
	}
}

const idList<model_t>& Models()
{
	Refresh();
	return models;
}

const model_t* FindByName( const char* name )
{
	Refresh();
	return FindEditable( name );
}

const model_t* FindByModel( const char* modelPath )
{
	Refresh();
	idStr path = modelPath;
	path.BackSlashesToSlashes();
	for( int i = 0; i < models.Num(); i++ )
	{
		if( models[i].model.Icmp( path ) == 0 || RagdollName( models[i].name ).Icmp( path ) == 0 || AnimatedClass( models[i].name ).Icmp( path ) == 0 )
		{
			return &models[i];
		}
	}
	return NULL;
}

idStr ImportFolder()
{
	idStr path = fileSystem->RelativePathToOSPath( IMPORT_FOLDER, "fs_basepath" );
	path.BackSlashesToSlashes();
	if( Sys_IsFolder( path ) != FOLDER_YES )
	{
		Sys_Mkdir( path );
	}
	return path;
}

/*
-------------------------------------------------------------------------------
	watching
-------------------------------------------------------------------------------
*/

static bool WatchImportFolder( idStr& message )
{
	const idStr folder = ImportFolder();
	idStrList files;
	Sys_ListFiles( folder, "", files );
	for( int i = 0; i < files.Num(); i++ )
	{
		if( !IsModelFile( files[i] ) )
		{
			continue;
		}
		const idStr osPath = folder + "/" + files[i];
		const idStr stored = StoredSourcePath( osPath );
		bool known = false;
		for( int j = 0; j < models.Num() && !known; j++ )
		{
			known = models[j].source.Icmp( stored ) == 0;
		}
		if( known )
		{
			continue;		// changes to it are picked up like any other source
		}

		// a new file: wait until it stops growing (it may still be being saved)
		ID_TIME_T time = 0;
		int length = 0;
		if( !StatOSFile( osPath, time, length ) )
		{
			continue;
		}
		const idStr seen = va( "%s|%d|%d", files[i].c_str(), ( int )time, length );
		if( importFolderKnown.FindIndex( seen ) < 0 )
		{
			// first sighting at this size; remember it, and try again next time round
			for( int j = importFolderKnown.Num() - 1; j >= 0; j-- )
			{
				if( importFolderKnown[j].Cmpn( files[i] + "|", files[i].Length() + 1 ) == 0 )
				{
					importFolderKnown.RemoveIndex( j );
				}
			}
			importFolderKnown.Append( seen );
			continue;
		}
		idStr name;
		ImportFile( osPath, name, message );
		return true;
	}
	return false;
}

bool Poll()
{
	for( int i = 0; i < models.Num() && !GameRuns(); i++ )
	{
		if( models[i].waitsForStop )
		{
			models[i].waitsForStop = false;
			ReloadCharacter( models[i] );
			return true;
		}
	}
	const int now = Sys_Milliseconds();
	if( now - lastPoll < POLL_MS )
	{
		return false;
	}
	lastPoll = now;
	Refresh();

	idStr message;
	for( int i = 0; i < models.Num(); i++ )
	{
		model_t& m = models[i];
		ID_TIME_T time = 0;
		int length = 0;
		if( !StatOSFile( SourceOSPath( m ), time, length ) )
		{
			m.sourceMissing = true;
			continue;
		}
		m.sourceMissing = false;
		if( m.skinned && m.sourceType != "fbx" && m.skeleton < SKELETON_VERSION && !GameRuns() )
		{
			// brought in by an older Daedalus: its bones are put in order, and its animations come too
			if( !DoImport( m, message, false ) )
			{
				m.skeleton = SKELETON_VERSION;		// not over and over
				Activity( message );
			}
			return true;
		}
		if( time == m.sourceTime && length == m.sourceLength )
		{
			m.pendingLength = -1;
			continue;
		}
		// changed: wait until it has stayed the same for a moment (the tool may still be writing it)
		if( time != m.pendingTime || length != m.pendingLength )
		{
			m.pendingTime = time;
			m.pendingLength = length;
			m.pendingSince = now;
			Activity( va( "%s changed, updating...", m.name.c_str() ) );
			continue;
		}
		if( now - m.pendingSince < SETTLE_MS )
		{
			continue;
		}
		if( !DoImport( m, message, false ) )
		{
			// a half-written or broken file: remember this version so it isn't tried over and over
			m.sourceTime = time;
			m.sourceLength = length;
			m.pendingLength = -1;
			Activity( message );
		}
		return true;
	}
	return WatchImportFolder( message );
}

/*
-------------------------------------------------------------------------------
	dropped files and the system's file windows
-------------------------------------------------------------------------------
*/

void QueueDroppedFile( const char* osPath )
{
	idScopedCriticalSection lock( dropMutex );
	dropped.Append( osPath );
}

bool TakeDroppedFile( idStr& osPath )
{
	idScopedCriticalSection lock( dropMutex );
	if( dropped.Num() == 0 )
	{
		return false;
	}
	osPath = dropped[0];
	dropped.RemoveIndex( 0 );
	return true;
}

void ShowFolder( const char* osPath )
{
	Sys_OpenFolder( osPath );
}

bool BrowseForModel( idStr& osPath )
{
	char path[MAX_OSPATH * 4];
	if( !Sys_OpenFileDialog( "Bring in a model", "Models (.glb .gltf .fbx .obj)|*.glb;*.gltf;*.fbx;*.obj", path, sizeof( path ) ) )
	{
		return false;
	}
	osPath = path;
	return true;
}

} // namespace Import
} // namespace DaedalusEditor
