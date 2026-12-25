/*
===========================================================================

Daedalus GPL Source Code
Copyright (C) 2026 Daedalus contributors

This file is part of Daedalus, which is based on RBDOOM-3-BFG and the
Doom 3 BFG Edition GPL Source Code.

Daedalus is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

Daedalus is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Daedalus.  If not, see <http://www.gnu.org/licenses/>.

===========================================================================
*/

#include "precompiled.h"
#pragma hdrstop

#include <time.h>

#include "EditorAssets.h"

// ids are made by the import code too, which the game-only build also compiles
namespace DaedalusEditor
{
namespace Assets
{

static uint64 Mix( uint64 x )
{
	x += 0x9e3779b97f4a7c15ULL;
	x = ( x ^ ( x >> 30 ) ) * 0xbf58476d1ce4e5b9ULL;
	x = ( x ^ ( x >> 27 ) ) * 0x94d049bb133111ebULL;
	return x ^ ( x >> 31 );
}

idStr NewId()
{
	static uint64 counter = 0;
	static uint64 state = 0;
	if( state == 0 )
	{
		state = Mix( ( uint64 )time( NULL ) ^ ( ( uint64 )Sys_Milliseconds() << 32 ) ^ ( uint64 )( intptr_t )&counter );
	}
	state = Mix( state ^ ( ++counter ) ^ ( ( uint64 )Sys_Milliseconds() << 20 ) );
	return va( "%08x%08x", ( unsigned int )( state >> 32 ), ( unsigned int )( state & 0xffffffff ) );
}

idStr IdOnLine( const char* text, const char* mark )
{
	const idStr all = text;
	const int at = all.Find( va( "// %s ", mark ) );
	if( at < 0 )
	{
		return "";
	}
	int end = at;
	while( end < all.Length() && all[end] != '\n' && all[end] != '\r' )
	{
		end++;
	}
	const idStr line = all.Mid( at, end - at );
	const int key = line.Find( " id \"" );
	if( key < 0 )
	{
		return "";
	}
	const int start = key + 5;
	const int close = line.Find( '"', start );
	return close > start ? line.Mid( start, close - start ) : idStr();
}

} // namespace Assets
} // namespace DaedalusEditor

#if defined( DAEDALUS_EDITOR )

#include "EditorAssets.h"
#include "EditorImport.h"
#include "EditorAnim.h"
#include "EditorSounds.h"
#include "EditorMaterials.h"
#include "EditorPrefabs.h"
#include "EditorPdas.h"
#include "EditorRules.h"

namespace DaedalusEditor
{
namespace Assets
{

static const int		FORMAT = 1;					// what this editor writes (decision record 0007)
static const char*		CACHE_FILE = "generated/assets.cache";
static const char*		MATERIAL_MARK = "daedalus-material";
static const char*		SOUND_MARK = "daedalus-sound";
static const char*		MAP_ID_KEY = "daedalus_id";
static const int		REFRESH_MS = 3000;

static idList<asset_t>	assets;
static bool				stale = true;
static int				lastRefresh = -REFRESH_MS;

// what a level or piece uses, kept until its file changes
struct mapUses_t
{
	idStr		path;
	ID_TIME_T	time = 0;
	int			length = 0;
	idStr		id;
	idStrList	uses;
};
static idList<mapUses_t> mapCache;

// the last-known ref of each id, and the renames found from it ("<kind>:<old>" -> new ref)
static idDict			knownRefs;
static idDict			renames;
static bool				cacheRead = false;

const char* KindName( kind_t kind )
{
	static const char* names[ASSET_KIND_COUNT] = { "model", "sound", "material", "piece", "level" };
	return ( kind >= 0 && kind < ASSET_KIND_COUNT ) ? names[kind] : "?";
}

/*
-------------------------------------------------------------------------------
	ids
-------------------------------------------------------------------------------
*/

/*
-------------------------------------------------------------------------------
	the project's own files
-------------------------------------------------------------------------------
*/

static idStr ProjectFolder()
{
	const char* game = cvarSystem->GetCVarString( "fs_game" );
	idStr folder = cvarSystem->GetCVarString( "fs_basepath" );
	folder.AppendPath( ( game != NULL && game[0] != '\0' ) ? game : BASE_GAMEDIR );
	return folder;
}

static idStr OSPath( const char* relative )
{
	idStr path = ProjectFolder();
	path.AppendPath( relative );
	return path;
}

static bool ReadOS( const char* osPath, idStr& text, ID_TIME_T* time = NULL, int* length = NULL )
{
	idFile* f = fileSystem->OpenExplicitFileRead( osPath );
	if( f == NULL )
	{
		return false;
	}
	const int len = f->Length();
	idList<char> bytes;
	bytes.SetNum( len + 1 );
	const bool ok = len == 0 || f->Read( bytes.Ptr(), len ) == len;
	bytes[len] = '\0';
	if( time != NULL )
	{
		*time = f->Timestamp();
	}
	if( length != NULL )
	{
		*length = len;
	}
	fileSystem->CloseFile( f );
	text = bytes.Ptr();
	return ok;
}

static bool WriteOS( const char* osPath, const idStr& text )
{
	fileSystem->CreateOSPath( osPath );
	idFile* f = fileSystem->OpenExplicitFileWrite( osPath );
	if( f == NULL )
	{
		return false;
	}
	const bool ok = text.Length() == 0 || f->Write( text.c_str(), text.Length() ) == text.Length();
	fileSystem->CloseFile( f );
	return ok;
}

// the .map files under maps/, relative to maps/ and without ".map"
static void ListMaps( const idStr& root, const idStr& rel, idStrList& out )
{
	idStr folder = root;
	if( rel.Length() > 0 )
	{
		folder.AppendPath( rel );
	}
	idStrList folders, files;
	if( !Sys_ListFolder( folder, folders, files ) )
	{
		return;
	}
	for( int i = 0; i < files.Num(); i++ )
	{
		idStr ext;
		files[i].ExtractFileExtension( ext );
		if( ext.Icmp( "map" ) == 0 )
		{
			idStr name = rel.Length() > 0 ? idStr( va( "%s/%s", rel.c_str(), files[i].c_str() ) ) : files[i];
			name.StripFileExtension();
			out.Append( name );
		}
	}
	for( int i = 0; i < folders.Num(); i++ )
	{
		// autosaves and backups are copies, not levels of their own
		if( folders[i][0] == '.' || folders[i].Icmp( "autosave" ) == 0 )
		{
			continue;
		}
		ListMaps( root, rel.Length() > 0 ? idStr( va( "%s/%s", rel.c_str(), folders[i].c_str() ) ) : folders[i], out );
	}
}

static void ListMaterialFiles( idStrList& names )
{
	idStrList folders, files;
	if( !Sys_ListFolder( OSPath( "materials" ), folders, files ) )
	{
		return;
	}
	for( int i = 0; i < files.Num(); i++ )
	{
		idStr ext;
		files[i].ExtractFileExtension( ext );
		if( ext.Icmp( "mtr" ) == 0 )
		{
			idStr name = files[i];
			name.StripFileExtension();
			names.Append( name );
		}
	}
}

/*
-------------------------------------------------------------------------------
	what a level uses
-------------------------------------------------------------------------------
*/

static void AddUse( idStrList& uses, kind_t kind, const char* ref )
{
	if( ref == NULL || ref[0] == '\0' )
	{
		return;
	}
	const idStr use = va( "%s:%s", KindName( kind ), ref );
	for( int i = 0; i < uses.Num(); i++ )
	{
		if( uses[i].Icmp( use ) == 0 )
		{
			return;
		}
	}
	uses.Append( use );
}

static void MapUses( const idMapFile* map, idStrList& uses )
{
	for( int e = 0; e < map->GetNumEntities(); e++ )
	{
		const idMapEntity* ent = map->GetEntity( e );
		const char* classname = ent->epairs.GetString( "classname" );
		if( idStr::Icmp( classname, PREFAB_CLASS ) == 0 )
		{
			AddUse( uses, ASSET_PIECE, ent->epairs.GetString( KEY_PREFAB ) );
		}
		if( ent->GetNumPrimitives() == 0 )
		{
			AddUse( uses, ASSET_MODEL, ent->epairs.GetString( "model" ) );
		}
		const Import::model_t* ragdoll = Import::FindByRagdollClass( classname );
		if( ragdoll != NULL )
		{
			AddUse( uses, ASSET_MODEL, ragdoll->model );
		}
		const Import::model_t* animated = Import::FindByAnimatedClass( classname );
		if( animated != NULL )
		{
			AddUse( uses, ASSET_MODEL, animated->model );
		}
		AddUse( uses, ASSET_SOUND, ent->epairs.GetString( "s_shader" ) );
		AddUse( uses, ASSET_SOUND, ent->epairs.GetString( "snd_footstep" ) );
		idStrList played;		// on its animations' frames
		Anims::SoundsOf( ent, played );
		for( int i = 0; i < played.Num(); i++ )
		{
			AddUse( uses, ASSET_SOUND, played[i] );
		}

		if( e == 0 )
		{
			// audio logs play on the player's PDA, whatever the level
			idStrList logs;
			Pdas::Sounds( logs );
			for( int i = 0; i < logs.Num(); i++ )
			{
				AddUse( uses, ASSET_SOUND, logs[i] );
			}
		}

		// what its rules play, and the levels they go to
		idList<Rules::do_t> dos;
		Rules::Read( ent, dos );
		for( int i = 0; i < dos.Num(); i++ )
		{
			if( dos[i].kind == Rules::DO_SOUND )
			{
				AddUse( uses, ASSET_SOUND, dos[i].arg );
			}
			else if( dos[i].kind == Rules::DO_LEVEL && dos[i].arg.Icmp( Rules::NEXT_LEVEL ) != 0 )
			{
				AddUse( uses, ASSET_LEVEL, dos[i].arg );
			}
		}

		for( int p = 0; p < ent->GetNumPrimitives(); p++ )
		{
			const idMapPrimitive* prim = ent->GetPrimitive( p );
			if( prim->GetType() == idMapPrimitive::TYPE_BRUSH )
			{
				const idMapBrush* brush = static_cast<const idMapBrush*>( prim );
				for( int s = 0; s < brush->GetNumSides(); s++ )
				{
					AddUse( uses, ASSET_MATERIAL, brush->GetSide( s )->GetMaterial() );
				}
			}
			else if( prim->GetType() == idMapPrimitive::TYPE_PATCH )
			{
				AddUse( uses, ASSET_MATERIAL, static_cast<const idMapPatch*>( prim )->GetMaterial() );
			}
		}
	}
}

static const mapUses_t* UsesOfMap( const char* mapName )
{
	const idStr path = OSPath( va( "maps/%s.map", mapName ) );
	ID_TIME_T time = 0;
	int length = 0;
	idFile* f = fileSystem->OpenExplicitFileRead( path );
	if( f == NULL )
	{
		return NULL;
	}
	time = f->Timestamp();
	length = f->Length();
	fileSystem->CloseFile( f );

	mapUses_t* cached = NULL;
	for( int i = 0; i < mapCache.Num(); i++ )
	{
		if( mapCache[i].path.Icmp( path ) == 0 )
		{
			cached = &mapCache[i];
			break;
		}
	}
	if( cached != NULL && cached->time == time && cached->length == length )
	{
		return cached;
	}
	if( cached == NULL )
	{
		cached = &mapCache.Alloc();
		cached->path = path;
	}
	cached->time = time;
	cached->length = length;
	cached->uses.Clear();
	cached->id.Clear();
	idMapFile* map = ReadMapForEditing( mapName );
	if( map != NULL )
	{
		cached->id = map->GetEntity( 0 )->epairs.GetString( MAP_ID_KEY );
		MapUses( map, cached->uses );
		delete map;
	}
	return cached;
}

/*
-------------------------------------------------------------------------------
	the registry
-------------------------------------------------------------------------------
*/

static void ReadCache()
{
	cacheRead = true;
	knownRefs.Clear();
	renames.Clear();
	idStr text;
	if( !ReadOS( OSPath( CACHE_FILE ), text ) )
	{
		return;
	}
	idLexer src( text.c_str(), text.Length(), CACHE_FILE, LEXFL_NOERRORS | LEXFL_NOWARNINGS | LEXFL_ALLOWPATHNAMES | LEXFL_NOSTRINGCONCAT );
	idToken word, a, b;
	while( src.ReadToken( &word ) )
	{
		if( word == "asset" && src.ReadToken( &a ) && src.ReadToken( &b ) )
		{
			knownRefs.Set( a, b );		// id -> "<kind>:<ref>"
		}
		else if( word == "renamed" && src.ReadToken( &a ) && src.ReadToken( &b ) )
		{
			renames.Set( a, b );		// "<kind>:<old>" -> new ref
		}
		else
		{
			src.SkipRestOfLine();
		}
	}
}

static void WriteCache()
{
	idStr text = "// Daedalus: the last-known name of each asset, to notice renames (decision record 0007).\n// Made for the editor itself: deleting it only forgets renames.\n";
	for( int i = 0; i < knownRefs.GetNumKeyVals(); i++ )
	{
		const idKeyValue* kv = knownRefs.GetKeyVal( i );
		text += va( "asset \"%s\" \"%s\"\n", kv->GetKey().c_str(), kv->GetValue().c_str() );
	}
	for( int i = 0; i < renames.GetNumKeyVals(); i++ )
	{
		const idKeyValue* kv = renames.GetKeyVal( i );
		text += va( "renamed \"%s\" \"%s\"\n", kv->GetKey().c_str(), kv->GetValue().c_str() );
	}
	idStr old;
	if( !ReadOS( OSPath( CACHE_FILE ), old ) || old != text )
	{
		WriteOS( OSPath( CACHE_FILE ), text );
	}
}

static void NoticeRenames()
{
	if( !cacheRead )
	{
		ReadCache();
	}
	for( int i = 0; i < assets.Num(); i++ )
	{
		const asset_t& a = assets[i];
		if( a.id.Length() == 0 )
		{
			continue;
		}
		const idStr now = va( "%s:%s", KindName( a.kind ), a.ref.c_str() );
		const char* before = knownRefs.GetString( a.id, "" );
		if( before[0] != '\0' && idStr::Icmp( before, now ) != 0 && FindRef( a.kind, idStr( before ).c_str() + idStr::Length( KindName( a.kind ) ) + 1 ) == NULL )
		{
			renames.Set( before, a.ref );
		}
		knownRefs.Set( a.id, now );
	}
	// a rename stops mattering once something has that name again
	for( int i = renames.GetNumKeyVals() - 1; i >= 0; i-- )
	{
		const idStr key = renames.GetKeyVal( i )->GetKey();
		const int colon = key.Find( ':' );
		for( int k = 0; k < ASSET_KIND_COUNT; k++ )
		{
			if( colon > 0 && key.Left( colon ).Icmp( KindName( ( kind_t )k ) ) == 0 && FindRef( ( kind_t )k, key.c_str() + colon + 1 ) != NULL )
			{
				renames.Delete( key );
				break;
			}
		}
	}
	WriteCache();
}

void Invalidate()
{
	stale = true;
}

void Refresh( bool force )
{
	const int now = Sys_Milliseconds();
	if( !force && !stale && now - lastRefresh < REFRESH_MS )
	{
		return;
	}
	stale = false;
	lastRefresh = now;
	assets.Clear();

	// models brought in
	Import::Refresh();
	const idList<Import::model_t>& models = Import::Models();
	for( int i = 0; i < models.Num(); i++ )
	{
		asset_t& a = assets.Alloc();
		a.kind = ASSET_MODEL;
		a.name = models[i].name;
		a.ref = models[i].model;
		a.id = models[i].id;
		a.file = va( "models/imported/%s/%s.import", models[i].name.c_str(), models[i].name.c_str() );
		a.madeFrom.Append( models[i].source );
		a.sourceTime = models[i].importedTime;
	}

	// sounds brought in
	Sounds::Refresh();
	const idList<Sounds::sound_t>& sounds = Sounds::List();
	for( int i = 0; i < sounds.Num(); i++ )
	{
		asset_t& a = assets.Alloc();
		a.kind = ASSET_SOUND;
		a.name = sounds[i].name;
		a.ref = Sounds::ShaderName( sounds[i].name );
		a.id = sounds[i].id;
		a.file = Sounds::FilePath( sounds[i].name );
	}

	// materials made in the editor: one file each, with the settings line
	idStrList materialNames;
	ListMaterialFiles( materialNames );
	for( int i = 0; i < materialNames.Num(); i++ )
	{
		idStr text;
		if( !ReadOS( OSPath( Materials::FilePath( materialNames[i] ) ), text ) || text.Find( va( "// %s ", MATERIAL_MARK ) ) < 0 )
		{
			continue;
		}
		Materials::settings_t s;
		Materials::Load( materialNames[i], s );
		asset_t& a = assets.Alloc();
		a.kind = ASSET_MATERIAL;
		a.name = materialNames[i];
		a.ref = Materials::DeclName( materialNames[i] );
		a.id = IdOnLine( text, MATERIAL_MARK );
		a.file = Materials::FilePath( materialNames[i] );
		for( int p = 0; p < Materials::SLOT_COUNT; p++ )
		{
			if( s.pictures[p].Length() > 0 )
			{
				a.madeFrom.Append( s.pictures[p] );
			}
		}
	}

	// pieces and levels: the project's own map files
	idStrList maps;
	ListMaps( OSPath( "maps" ), "", maps );
	maps.SortWithTemplate( idSort_PathStr() );
	const idStr piecePrefix = va( "%s/", PREFAB_FOLDER );
	for( int i = 0; i < maps.Num(); i++ )
	{
		const mapUses_t* uses = UsesOfMap( maps[i] );
		if( uses == NULL )
		{
			continue;
		}
		const bool isPiece = maps[i].Icmpn( piecePrefix, piecePrefix.Length() ) == 0;
		asset_t& a = assets.Alloc();
		a.kind = isPiece ? ASSET_PIECE : ASSET_LEVEL;
		a.name = isPiece ? maps[i].Right( maps[i].Length() - piecePrefix.Length() ) : maps[i];
		a.ref = a.name;
		a.id = uses->id;
		a.file = va( "maps/%s.map", maps[i].c_str() );
		a.uses = uses->uses;
	}

	NoticeRenames();
}

const idList<asset_t>& All()
{
	Refresh();
	return assets;
}

const asset_t* FindRef( kind_t kind, const char* ref )
{
	for( int i = 0; i < assets.Num(); i++ )
	{
		if( assets[i].kind == kind && assets[i].ref.Icmp( ref ) == 0 )
		{
			return &assets[i];
		}
	}
	return NULL;
}

const asset_t* Find( const char* nameOrRef )
{
	Refresh();
	for( int i = 0; i < assets.Num(); i++ )
	{
		const asset_t& a = assets[i];
		if( a.name.Icmp( nameOrRef ) == 0 || a.ref.Icmp( nameOrRef ) == 0 || ( a.id.Length() > 0 && a.id.Icmp( nameOrRef ) == 0 ) )
		{
			return &a;
		}
	}
	return NULL;
}

static bool UsesRef( const asset_t& user, const asset_t& a )
{
	const idStr use = va( "%s:%s", KindName( a.kind ), a.ref.c_str() );
	for( int i = 0; i < user.uses.Num(); i++ )
	{
		if( user.uses[i].Icmp( use ) == 0 )
		{
			return true;
		}
	}
	return false;
}

void UsedBy( const asset_t& a, idList<const asset_t*>& users )
{
	users.Clear();
	for( int i = 0; i < assets.Num(); i++ )
	{
		if( &assets[i] != &a && UsesRef( assets[i], a ) )
		{
			users.Append( &assets[i] );
		}
	}
}

void Uses( const asset_t& a, idList<const asset_t*>& used )
{
	used.Clear();
	for( int i = 0; i < assets.Num(); i++ )
	{
		if( &assets[i] != &a && UsesRef( a, assets[i] ) )
		{
			used.Append( &assets[i] );
		}
	}
}

idStr RenamedTo( kind_t kind, const char* oldRef )
{
	Refresh();
	return renames.GetString( va( "%s:%s", KindName( kind ), oldRef ), "" );
}

/*
-------------------------------------------------------------------------------
	problems
-------------------------------------------------------------------------------
*/

static Problems::problem_t& AddProblem( idList<Problems::problem_t>& out, Problems::severity_t severity, const char* code )
{
	Problems::problem_t& p = out.Alloc();
	p = Problems::problem_t();
	p.severity = severity;
	p.code = code;
	p.where = Selection();
	p.where.entity = -1;
	return p;
}

void Check( idList<Problems::problem_t>& out, bool cleanup )
{
	Refresh();

	// a copy that kept its original's identity
	for( int i = 0; i < assets.Num() && !cleanup; i++ )
	{
		for( int j = 0; j < i; j++ )
		{
			if( assets[i].id.Length() > 0 && assets[i].id.Icmp( assets[j].id ) == 0 )
			{
				Problems::problem_t& p = AddProblem( out, Problems::SEV_WARNING, "same_id" );
				p.text = va( "The %s \"%s\" has the same identity as \"%s\": one is a copy of the other.", KindName( assets[i].kind ), assets[i].name.c_str(), assets[j].name.c_str() );
				p.next = "Give the copy its own, so Daedalus can tell them apart when one is renamed.";
				p.subject = assets[i].file;
				p.fix = Problems::FIX_NEW_ASSET_ID;
				break;
			}
		}
	}

	for( int i = 0; i < assets.Num(); i++ )
	{
		const asset_t& a = assets[i];
		if( a.kind == ASSET_MODEL )
		{
			// one file brought in twice
			for( int j = 0; j < i && cleanup; j++ )
			{
				if( assets[j].kind == ASSET_MODEL && a.madeFrom.Num() > 0 && assets[j].madeFrom.Num() > 0 && a.madeFrom[0].Length() > 0 && a.madeFrom[0].Icmp( assets[j].madeFrom[0] ) == 0 )
				{
					Problems::problem_t& p = AddProblem( out, Problems::SEV_NOTE, "same_source" );
					p.text = va( "The models \"%s\" and \"%s\" were both brought in from %s.", assets[j].name.c_str(), a.name.c_str(), a.madeFrom[0].c_str() );
					p.next = "Use one of them: the other only makes the project bigger.";
					p.subject = a.name;
					break;
				}
			}
			// a source changed while the editor wasn't watching
			const Import::model_t* m = Import::FindByName( a.name );
			if( !cleanup && m != NULL && !m->sourceMissing && a.sourceTime > 0 && m->sourceTime > 0 && m->sourceTime != a.sourceTime && m->pendingLength < 0 )
			{
				Problems::problem_t& p = AddProblem( out, Problems::SEV_NOTE, "source_changed" );
				p.text = va( "The model \"%s\" changed in %s since it was brought in.", a.name.c_str(), a.madeFrom.Num() > 0 ? a.madeFrom[0].c_str() : "its file" );
				p.next = "Bring it in again to update it.";
				p.subject = a.name;
				p.fix = Problems::FIX_REIMPORT;
			}
		}
		// what nothing uses (levels are what you play: they need no user)
		if( cleanup && a.kind != ASSET_LEVEL )
		{
			idList<const asset_t*> users;
			UsedBy( a, users );
			if( users.Num() == 0 )
			{
				Problems::problem_t& p = AddProblem( out, Problems::SEV_NOTE, "unused" );
				p.text = va( "Nothing in the project's levels uses the %s \"%s\".", KindName( a.kind ), a.name.c_str() );
				p.next = "If you don't need it, it can go; a shared mod still carries it.";
				p.subject = a.name;
			}
		}
	}
}

static bool SetIdInText( idStr& text, const char* file, const idStr& id )
{
	idStr ext;
	idStr( file ).ExtractFileExtension( ext );
	if( ext.Icmp( "import" ) == 0 )
	{
		const int at = text.Find( "\nid \"" );
		if( at >= 0 )
		{
			const int close = text.Find( '"', at + 5 );
			text = text.Left( at + 5 ) + id + text.Right( text.Length() - close );
		}
		else
		{
			const int header = text.Find( '\n' );
			text.Insert( va( "id \"%s\"\n", id.c_str() ), header >= 0 ? header + 1 : 0 );
		}
		return true;
	}
	if( ext.Icmp( "map" ) == 0 )
	{
		const int at = text.Find( va( "\"%s\" \"", MAP_ID_KEY ) );
		if( at >= 0 )
		{
			const int start = at + idStr::Length( MAP_ID_KEY ) + 4;
			const int close = text.Find( '"', start );
			text = text.Left( start ) + id + text.Right( text.Length() - close );
			return true;
		}
		// into worldspawn, after its opening brace
		const int brace = text.Find( '{' );
		if( brace < 0 )
		{
			return false;
		}
		int lineEnd = text.Find( '\n', brace );
		lineEnd = lineEnd < 0 ? text.Length() : lineEnd + 1;
		text.Insert( va( "\"%s\" \"%s\"\n", MAP_ID_KEY, id.c_str() ), lineEnd );
		return true;
	}
	const char* mark = ext.Icmp( "mtr" ) == 0 ? MATERIAL_MARK : SOUND_MARK;
	const idStr markText = va( "// %s ", mark );
	const int at = text.Find( markText );
	if( at < 0 )
	{
		return false;
	}
	int end = at;
	while( end < text.Length() && text[end] != '\n' && text[end] != '\r' )
	{
		end++;
	}
	const int key = text.Find( " id \"", at );
	if( key >= 0 && key < end )
	{
		const int close = text.Find( '"', key + 5 );
		text = text.Left( key + 5 ) + id + text.Right( text.Length() - close );
	}
	else
	{
		text.Insert( va( "id \"%s\" ", id.c_str() ), at + markText.Length() );
	}
	return true;
}

bool GiveNewId( const char* file, idStr& message )
{
	idStr text;
	const idStr path = OSPath( file );
	if( !ReadOS( path, text ) )
	{
		message = va( "Couldn't read %s.", file );
		return false;
	}
	const idStr id = NewId();
	if( !SetIdInText( text, file, id ) || !WriteOS( path, text ) )
	{
		message = va( "Couldn't write %s.", file );
		return false;
	}
	for( int i = 0; i < mapCache.Num(); i++ )
	{
		mapCache[i].time = 0;
	}
	Invalidate();
	Refresh( true );
	message = va( "%s has its own identity now.", file );
	return true;
}

void ForgetMapId( idMapFile* map )
{
	if( map != NULL && map->GetNumEntities() > 0 )
	{
		map->GetEntity( 0 )->epairs.Delete( MAP_ID_KEY );
	}
}

void EnsureMapId( idMapFile* map, const char* mapName )
{
	if( map == NULL || map->GetNumEntities() == 0 )
	{
		return;
	}
	idMapEntity* world = map->GetEntity( 0 );
	if( world->epairs.GetString( MAP_ID_KEY )[0] != '\0' )
	{
		return;
	}
	// the file may have one the map lost (an undo back past the first save)
	idStr text, id;
	if( ReadOS( OSPath( va( "maps/%s.map", mapName ) ), text ) )
	{
		const idStr key = va( "\"%s\" \"", MAP_ID_KEY );
		const int at = text.Find( key );
		if( at >= 0 )
		{
			const int close = text.Find( '"', at + key.Length() );
			if( close > at + key.Length() )
			{
				id = text.Mid( at + key.Length(), close - at - key.Length() );
			}
		}
	}
	world->epairs.Set( MAP_ID_KEY, id.Length() > 0 ? id : NewId() );
	Invalidate();
}

/*
-------------------------------------------------------------------------------
	project versions
-------------------------------------------------------------------------------
*/

bool ProjectFile( idStr& osPath )
{
	osPath = OSPath( "project.daedalus" );
	idFile* f = fileSystem->OpenExplicitFileRead( osPath );
	if( f == NULL )
	{
		return false;
	}
	fileSystem->CloseFile( f );
	return true;
}

int CurrentFormat()
{
	return FORMAT;
}

int ProjectFormat()
{
	idStr path, text;
	if( !ProjectFile( path ) || !ReadOS( path, text ) )
	{
		return -1;
	}
	idLexer src( text.c_str(), text.Length(), "project.daedalus", LEXFL_NOERRORS | LEXFL_NOWARNINGS | LEXFL_ALLOWPATHNAMES );
	idToken token;
	while( src.ReadToken( &token ) )
	{
		if( token.Icmp( "format" ) == 0 )
		{
			return src.ParseInt();
		}
		src.SkipRestOfLine();
	}
	return 0;
}

// a rule line in the older quoted form: "ruleN" "when triggered do hide "lamp_a"" (which the
// map file can't even hold); its text written as this version does, or "" when it's fine
static idStr UpgradedRuleLine( const idStr& line )
{
	idStr trimmed = line;
	trimmed.StripLeading( ' ' );
	trimmed.StripLeading( '\t' );
	trimmed.StripTrailingWhitespace();
	if( trimmed.Icmpn( "\"rule", 5 ) != 0 )
	{
		return "";
	}
	const int keyEnd = trimmed.Find( '"', 1 );
	if( keyEnd < 0 || !Rules::IsRuleKey( trimmed.Mid( 1, keyEnd - 1 ) ) )
	{
		return "";
	}
	const int valueStart = trimmed.Find( '"', keyEnd + 1 );
	const int valueEnd = trimmed.Last( '"' );
	if( valueStart < 0 || valueEnd <= valueStart )
	{
		return "";
	}
	const idStr value = trimmed.Mid( valueStart + 1, valueEnd - valueStart - 1 );
	if( value.Find( '"' ) < 0 )
	{
		return "";		// already quote-free
	}
	Rules::do_t d;
	if( !Rules::Parse( value, d ) )
	{
		return "";
	}
	return va( "%s \"%s\"", trimmed.Left( keyEnd + 1 ).c_str(), Rules::Format( d ).c_str() );
}

struct change_t
{
	idStr		file;			// relative to the project
	idStr		text;			// what it becomes
	idStr		why;
};

static idStr FixRuleLines( const idStr& text, int& fixed )
{
	idStr out;
	int start = 0;
	while( start < text.Length() )
	{
		int end = text.Find( '\n', start );
		end = end < 0 ? text.Length() : end + 1;
		idStr line = text.Mid( start, end - start );
		idStr ending;
		while( line.Length() > 0 && ( line[line.Length() - 1] == '\n' || line[line.Length() - 1] == '\r' ) )
		{
			ending.Insert( line[line.Length() - 1], 0 );
			line.CapLength( line.Length() - 1 );
		}
		const idStr upgraded = UpgradedRuleLine( line );
		if( upgraded.Length() > 0 )
		{
			int indent = 0;
			while( indent < line.Length() && ( line[indent] == ' ' || line[indent] == '\t' ) )
			{
				indent++;
			}
			out += line.Left( indent ) + upgraded + ending;
			fixed++;
		}
		else
		{
			out += line + ending;
		}
		start = end;
	}
	return out;
}

static void PlanChanges( idList<change_t>& changes, int counts[ASSET_KIND_COUNT], int& ruleLevels )
{
	changes.Clear();
	ruleLevels = 0;
	for( int k = 0; k < ASSET_KIND_COUNT; k++ )
	{
		counts[k] = 0;
	}
	Refresh( true );
	for( int i = 0; i < assets.Num(); i++ )
	{
		const asset_t& a = assets[i];
		idStr text;
		if( !ReadOS( OSPath( a.file ), text ) )
		{
			continue;
		}
		idStr changed = text;
		idStr why;
		if( a.id.Length() == 0 && SetIdInText( changed, a.file, NewId() ) )
		{
			counts[a.kind]++;
			why = "an identity";
		}
		if( a.kind == ASSET_LEVEL || a.kind == ASSET_PIECE )
		{
			int fixed = 0;
			changed = FixRuleLines( changed, fixed );
			if( fixed > 0 )
			{
				ruleLevels++;
				why += why.Length() > 0 ? ", rules" : "rules";
			}
		}
		if( changed != text )
		{
			change_t& c = changes.Alloc();
			c.file = a.file;
			c.text = changed;
			c.why = why;
		}
	}
}

void UpgradePlan( idStrList& lines )
{
	lines.Clear();
	const int format = ProjectFormat();
	if( format < 0 || format >= FORMAT )
	{
		return;
	}
	idList<change_t> changes;
	int counts[ASSET_KIND_COUNT];
	int ruleLevels = 0;
	PlanChanges( changes, counts, ruleLevels );
	idStr ids;
	for( int k = 0; k < ASSET_KIND_COUNT; k++ )
	{
		if( counts[k] > 0 )
		{
			ids += va( "%s%d %s%s", ids.Length() > 0 ? ", " : "", counts[k], KindName( ( kind_t )k ), counts[k] == 1 ? "" : "s" );
		}
	}
	if( ids.Length() > 0 )
	{
		lines.Append( va( "Give %s an identity, so renaming one doesn't lose it.", ids.c_str() ) );
	}
	if( ruleLevels > 0 )
	{
		lines.Append( va( "Write the When/Do rules in %d level%s the way this version reads them.", ruleLevels, ruleLevels == 1 ? "" : "s" ) );
	}
	lines.Append( va( "Mark the project as format %d (it says %d).", FORMAT, format ) );
}

bool Upgrade( idStr& message )
{
	idStr projectPath, projectText;
	const int format = ProjectFormat();
	if( format < 0 || !ProjectFile( projectPath ) || !ReadOS( projectPath, projectText ) )
	{
		message = "There's no project to upgrade: this is the engine's own content.";
		return false;
	}
	if( format >= FORMAT )
	{
		message = va( "The project is up to date (format %d).", format );
		return true;
	}

	idList<change_t> changes;
	int counts[ASSET_KIND_COUNT];
	int ruleLevels = 0;
	PlanChanges( changes, counts, ruleLevels );

	// the new project file: the format line replaced, or added
	idStr newProject;
	{
		bool replaced = false;
		int start = 0;
		while( start < projectText.Length() )
		{
			int end = projectText.Find( '\n', start );
			end = end < 0 ? projectText.Length() : end + 1;
			idStr line = projectText.Mid( start, end - start );
			idStr word = line;
			word.StripLeading( ' ' );
			word.StripLeading( '\t' );
			if( word.Icmpn( "format", 6 ) == 0 && ( word.Length() == 6 || word[6] == ' ' || word[6] == '\t' ) )
			{
				line = va( "format %d\n", FORMAT );
				replaced = true;
			}
			newProject += line;
			start = end;
		}
		if( !replaced )
		{
			if( newProject.Length() > 0 && newProject[newProject.Length() - 1] != '\n' )
			{
				newProject += "\n";
			}
			newProject += va( "format %d\n", FORMAT );
		}
	}
	change_t& projectChange = changes.Alloc();
	projectChange.file = "project.daedalus";
	projectChange.text = newProject;
	projectChange.why = "format";

	// back up first: if any copy fails, nothing is changed
	char stamp[64];
	const time_t now = time( NULL );
	strftime( stamp, sizeof( stamp ), "%Y-%m-%d_%H-%M-%S", localtime( &now ) );
	const idStr backup = va( "backups/%s", stamp );
	for( int i = 0; i < changes.Num(); i++ )
	{
		idStr old;
		if( !ReadOS( OSPath( changes[i].file ), old ) || !WriteOS( OSPath( va( "%s/%s", backup.c_str(), changes[i].file.c_str() ) ), old ) )
		{
			message = va( "Couldn't back up %s, so nothing was changed.", changes[i].file.c_str() );
			return false;
		}
	}
	int written = 0;
	for( int i = 0; i < changes.Num(); i++ )
	{
		if( !WriteOS( OSPath( changes[i].file ), changes[i].text ) )
		{
			message = va( "Couldn't write %s: %d file%s changed before it. Everything as it was is in %s.", changes[i].file.c_str(), written, written == 1 ? "" : "s", backup.c_str() );
			return false;
		}
		written++;
		common->Printf( "upgraded %s (%s)\n", changes[i].file.c_str(), changes[i].why.c_str() );
	}
	for( int i = 0; i < mapCache.Num(); i++ )
	{
		mapCache[i].time = 0;
	}
	Invalidate();
	Refresh( true );
	message = va( "Upgraded the project to format %d: %d file%s changed, each backed up first in %s.", FORMAT, written, written == 1 ? "" : "s", backup.c_str() );
	return true;
}

} // namespace Assets
} // namespace DaedalusEditor

#endif
