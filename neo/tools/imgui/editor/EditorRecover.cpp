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

#if defined( DAEDALUS_EDITOR )

#include "../../../libs/imgui/imgui.h"
#include "EditorRecover.h"

namespace DaedalusEditor
{
idCVar editor_autosave( "editor_autosave", "60", CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_INTEGER | CVAR_NOCHEAT, "seconds between copies of unsaved work, for bringing back after a crash (0: none)" );

namespace Recover
{
static const char*		FOLDER = "autosave/";
static const char*		OLD_FOLDER = "autosave/old/";

struct kept_t
{
	idStr				path;
	int					hash = 0;
	bool				unsaved = false;
};

static idList<kept_t>	kept;
static idList<offer_t>	offers;
static bool				looked = false;
static int				lastLook = 0;

bool Due( bool force )
{
	const int now = Sys_Milliseconds();
	if( !force )
	{
		if( editor_autosave.GetInteger() <= 0 || now - lastLook < editor_autosave.GetInteger() * 1000 || ImGui::IsMouseDown( ImGuiMouseButton_Left ) )
		{
			return false;
		}
	}
	lastLook = now;
	return true;
}

void Begin()
{
	Offers();		// what the last run left is found before this one writes anything
	for( int i = 0; i < kept.Num(); i++ )
	{
		kept[i].unsaved = false;
	}
}

static int Find( const char* path )
{
	for( int i = 0; i < kept.Num(); i++ )
	{
		if( kept[i].path.Icmp( path ) == 0 )
		{
			return i;
		}
	}
	return -1;
}

static bool Write( const char* path, const idStr& text )
{
	idFile* f = fileSystem->OpenFileWrite( path, "fs_basepath" );
	if( f == NULL )
	{
		return false;
	}
	const bool whole = f->Write( text.c_str(), text.Length() ) == text.Length();
	fileSystem->CloseFile( f );
	return whole;
}

void Still( const char* path )
{
	const int at = Find( path );
	if( at >= 0 )
	{
		kept[at].unsaved = true;
	}
}

void Keep( const char* path, const idStr& text )
{
	int at = Find( path );
	const int hash = idStr::Hash( text.c_str() );
	if( at >= 0 && kept[at].hash == hash )
	{
		kept[at].unsaved = true;
		return;
	}
	if( !Write( va( "%s%s", FOLDER, path ), text ) )
	{
		common->Warning( "Editor: couldn't write a recovery copy of %s", path );
		return;
	}
	if( at < 0 )
	{
		at = kept.Num();
		kept.Alloc().path = path;
	}
	kept[at].hash = hash;
	kept[at].unsaved = true;
	common->DPrintf( "Editor: recovery copy of %s\n", path );
}

void End()
{
	for( int i = kept.Num() - 1; i >= 0; i-- )
	{
		if( !kept[i].unsaved )
		{
			// saved since (or undone): nothing to bring back
			fileSystem->RemoveFile( va( "%s%s", FOLDER, kept[i].path.c_str() ) );
			kept.RemoveIndex( i );
		}
	}
}

bool Read( const char* path, idStr& text )
{
	char* buffer = NULL;
	const int length = fileSystem->ReadFile( va( "%s%s", FOLDER, path ), ( void** )&buffer, NULL );
	if( length <= 0 || buffer == NULL )
	{
		return false;
	}
	text.Clear();
	text.Append( buffer, length );
	fileSystem->FreeFile( buffer );
	return true;
}

const idList<offer_t>& Offers( bool again )
{
	if( looked && !again )
	{
		return offers;
	}
	looked = true;
	offers.Clear();
	const char* const exts[] = { ".map", ".gui", ".script" };
	for( int e = 0; e < 3; e++ )
	{
		idFileList* list = fileSystem->ListFilesTree( "autosave", exts[e], true );
		for( int i = 0; i < list->GetNumFiles(); i++ )
		{
			idStr copy = list->GetFile( i );
			copy.BackSlashesToSlashes();
			if( copy.Icmpn( OLD_FOLDER, idStr::Length( OLD_FOLDER ) ) == 0 || copy.Icmpn( FOLDER, idStr::Length( FOLDER ) ) != 0 )
			{
				continue;
			}
			offer_t offer;
			offer.path = copy.c_str() + idStr::Length( FOLDER );
			const ID_TIME_T copied = fileSystem->GetTimestamp( copy );
			const ID_TIME_T saved = fileSystem->GetTimestamp( offer.path );
			if( saved != FILE_NOT_FOUND_TIMESTAMP && copied < saved )
			{
				continue;		// saved after the copy was made
			}
			offer.minutes = saved == FILE_NOT_FOUND_TIMESTAMP ? -1 : ( int )( ( copied - saved ) / 60 );
			offers.Append( offer );
		}
		fileSystem->FreeFileList( list );
	}
	return offers;
}

void Done( const char* path )
{
	idStr text;
	// moved, not deleted: a wrong click loses nothing
	if( Read( path, text ) && Write( va( "%s%s", OLD_FOLDER, path ), text ) )
	{
		fileSystem->RemoveFile( va( "%s%s", FOLDER, path ) );
	}
	const int at = Find( path );
	if( at >= 0 )
	{
		kept.RemoveIndex( at );
	}
	for( int i = offers.Num() - 1; i >= 0; i-- )
	{
		if( offers[i].path.Icmp( path ) == 0 )
		{
			offers.RemoveIndex( i );
		}
	}
}

bool PutBack( const char* path )
{
	idStr text;
	if( !Read( path, text ) )
	{
		return false;
	}
	char* buffer = NULL;
	const int length = fileSystem->ReadFile( path, ( void** )&buffer, NULL );
	idStr before;
	if( length > 0 && buffer != NULL )
	{
		before.Append( buffer, length );
		fileSystem->FreeFile( buffer );
	}
	if( before.Length() > 0 && !Write( va( "%s%s", OLD_FOLDER, path ), before ) )
	{
		return false;	// not without keeping what it would replace
	}
	if( !Write( path, text ) )
	{
		return false;
	}
	fileSystem->RemoveFile( va( "%s%s", FOLDER, path ) );
	for( int i = offers.Num() - 1; i >= 0; i-- )
	{
		if( offers[i].path.Icmp( path ) == 0 )
		{
			offers.RemoveIndex( i );
		}
	}
	return true;
}
}
}

#endif
