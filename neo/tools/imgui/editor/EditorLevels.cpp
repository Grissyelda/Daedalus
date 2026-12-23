/*
===========================================================================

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

#if defined( DAEDALUS_EDITOR )

#include "EditorDocument.h"
#include "EditorLevels.h"
#include "EditorRules.h"

namespace DaedalusEditor
{
namespace Levels
{

static idList<LevelOrder::level_t>	order;
static bool							orderRead = false;

const idList<LevelOrder::level_t>& Order()
{
	if( !orderRead )
	{
		orderRead = true;
		LevelOrder::Read( order );
	}
	return order;
}

int Find( const char* map )
{
	return LevelOrder::Find( Order(), map );
}

bool Exists( const char* map )
{
	return map[0] != '\0' && fileSystem->ReadFile( va( "maps/%s.map", map ), NULL, NULL ) > 0;
}

idStr Name( const char* map )
{
	const int at = Find( map );
	if( at >= 0 && order[at].title.Length() > 0 )
	{
		return order[at].title;
	}
	idStr name = map;
	name.StripPath();
	return name;
}

// a level the game itself names (DOOM 3's own) keeps that name
static bool NamedByTheGame( const char* map )
{
	const idDecl* decl = declManager->FindType( DECL_MAPDEF, map, false );
	return decl != NULL && idStr::Icmp( decl->GetFileName(), LevelOrder::FILE_NAME ) != 0;
}

static idStr FileText( const idList<LevelOrder::level_t>& levels )
{
	idStr text = "// The game's levels, in the order they're played. Written by Daedalus (Content > Levels).\n\n";
	text += va( "entityDef %s\n{\n", LevelOrder::DEF_NAME );
	for( int i = 0; i < levels.Num(); i++ )
	{
		text += va( "\t\"level%d\"\t\t\"%s\"\n", i + 1, levels[i].map.c_str() );
		if( levels[i].title.Length() > 0 )
		{
			text += va( "\t\"title%d\"\t\t\"%s\"\n", i + 1, levels[i].title.c_str() );
		}
	}
	text += "}\n";
	for( int i = 0; i < levels.Num(); i++ )
	{
		if( levels[i].title.Length() > 0 && !NamedByTheGame( levels[i].map ) )
		{
			text += va( "\nmapDef %s\n{\n\t\"name\"\t\t\"%s\"\n}\n", levels[i].map.c_str(), levels[i].title.c_str() );
		}
	}
	return text;
}

static bool Write( const idList<LevelOrder::level_t>& levels, const char* label, bool undoable )
{
	// with no file yet, undo goes back to an empty list: a file taken away would leave the list in memory
	idStr before = FileText( idList<LevelOrder::level_t>() );
	char* old = NULL;
	if( fileSystem->ReadFile( LevelOrder::FILE_NAME, ( void** )&old ) >= 0 && old != NULL )
	{
		before = old;
		fileSystem->FreeFile( old );
	}
	const idStr after = FileText( levels );
	if( fileSystem->WriteFile( LevelOrder::FILE_NAME, after.c_str(), after.Length(), "fs_basepath" ) != after.Length() )
	{
		common->Warning( "Couldn't write %s", LevelOrder::FILE_NAME );
		return false;
	}
	declManager->ReloadFile( LevelOrder::FILE_NAME, true );
	order = levels;
	orderRead = true;
	if( undoable && document.IsOpen() && !document.IsChangeOpen() )
	{
		document.BeginChange( label );
		document.RecordFileWrite( LevelOrder::FILE_NAME, true, before, after );
		document.EndChange();
	}
	return true;
}

bool Add( const char* map, int at, bool undoable )
{
	if( Find( map ) >= 0 )
	{
		return false;
	}
	idList<LevelOrder::level_t> levels = Order();
	LevelOrder::level_t level;
	level.map = map;
	if( at < 0 || at >= levels.Num() )
	{
		levels.Append( level );
	}
	else
	{
		levels.Insert( level, at );
	}
	return Write( levels, "Add to the game", undoable );
}

bool Remove( const char* map )
{
	const int at = Find( map );
	if( at < 0 )
	{
		return false;
	}
	idList<LevelOrder::level_t> levels = Order();
	levels.RemoveIndex( at );
	return Write( levels, "Take out of the game", true );
}

bool Move( int from, int to )
{
	idList<LevelOrder::level_t> levels = Order();
	if( from < 0 || from >= levels.Num() || to < 0 || to >= levels.Num() || from == to )
	{
		return false;
	}
	const LevelOrder::level_t level = levels[from];
	levels.RemoveIndex( from );
	levels.Insert( level, to );
	return Write( levels, "Level order", true );
}

bool SetTitle( const char* map, const char* title )
{
	const int at = Find( map );
	if( at < 0 )
	{
		return false;
	}
	idStr clean = title;
	clean.Replace( "\"", "'" );
	clean.Replace( "\\", "/" );
	clean.StripLeading( ' ' );
	clean.StripTrailingWhitespace();
	if( order[at].title.Cmp( clean ) == 0 )
	{
		return false;
	}
	idList<LevelOrder::level_t> levels = Order();
	levels[at].title = clean;
	return Write( levels, "Name the level", true );
}

void FilesRestored()
{
	if( fileSystem->ReadFile( LevelOrder::FILE_NAME, NULL, NULL ) > 0 )
	{
		declManager->ReloadFile( LevelOrder::FILE_NAME, true );
	}
	orderRead = false;
}

void AddProblems( const idMapFile* map, const char* level, idList<Problems::problem_t>& out )
{
	if( map == NULL )
	{
		return;
	}
	const int at = Find( level );
	bool goesOn = false;
	idList<Rules::do_t> dos;
	for( int e = 0; e < map->GetNumEntities(); e++ )
	{
		const idMapEntity* ent = map->GetEntity( e );
		goesOn |= idStr::Icmp( ent->epairs.GetString( "classname" ), "target_endlevel" ) == 0;
		Rules::Read( ent, dos );
		for( int i = 0; i < dos.Num(); i++ )
		{
			if( dos[i].kind != Rules::DO_LEVEL )
			{
				continue;
			}
			goesOn = true;
			const bool next = dos[i].arg.Icmp( Rules::NEXT_LEVEL ) == 0;
			if( next && at >= 0 )
			{
				continue;		// the game's list is checked below
			}
			if( !next && ( dos[i].arg.IsEmpty() || Exists( dos[i].arg ) ) )
			{
				continue;		// "none picked" shows on the card
			}
			Problems::problem_t& p = out.Alloc();
			p = Problems::problem_t();
			p.where = Selection( e );
			if( next )
			{
				p.code = "next_not_in_game";
				p.text = va( "%s goes to the next level, but this level isn't in the game's list, so nothing comes next.", ent->epairs.GetString( "name" ) );
				p.next = "Add this level to your game (Content > Levels has the list), or pick a level on the card.";
				p.fix = Problems::FIX_ADD_TO_GAME;
			}
			else
			{
				p.code = "missing_level";
				p.subject = dos[i].arg;
				p.text = va( "%s goes to the level %s, which isn't there.", ent->epairs.GetString( "name" ), dos[i].arg.c_str() );
				p.next = "Pick a level it has, on its Go to level card.";
			}
		}
	}
	if( at < 0 )
	{
		return;
	}
	if( at + 1 < order.Num() )
	{
		if( !Exists( order[at + 1].map ) )
		{
			Problems::problem_t& p = out.Alloc();
			p = Problems::problem_t();
			p.code = "missing_level";
			p.subject = order[at + 1].map;
			p.text = va( "The next level in the game, %s, isn't there.", order[at + 1].map.c_str() );
			p.next = "Take it out of the game in Content > Levels, or make it with New level.";
		}
		else if( !goesOn )
		{
			Problems::problem_t& p = out.Alloc();
			p = Problems::problem_t();
			p.severity = Problems::SEV_NOTE;
			p.code = "no_way_on";
			p.text = va( "Nothing here takes the player on to the next level, %s.", Name( order[at + 1].map ).c_str() );
			p.next = "On a door, button or trigger zone at the end, add a Do: Go to level, The next level. A script can do it too.";
		}
	}
}

/*
-------------------------------------------------------------------------------
	console commands, for tests and scripts
-------------------------------------------------------------------------------
*/

static void EditorLevels_f( const idCmdArgs& args )
{
	const idStr what = args.Argc() > 1 ? args.Argv( 1 ) : "";
	const char* map = args.Argv( 2 );
	bool ok = true;
	if( what == "add" && args.Argc() == 3 )
	{
		ok = Add( map );
	}
	else if( what == "remove" && args.Argc() == 3 )
	{
		ok = Remove( map );
	}
	else if( what == "move" && args.Argc() == 4 )
	{
		ok = Move( Find( map ), atoi( args.Argv( 3 ) ) - 1 );
	}
	else if( what == "title" && args.Argc() == 4 )
	{
		ok = SetTitle( map, args.Argv( 3 ) );
	}
	else if( what.Length() > 0 )
	{
		common->Printf( "usage: editorLevels [add|remove <level>] [move <level> <place>] [title <level> <name>]\n" );
		return;
	}
	if( !ok )
	{
		common->Printf( "levels: nothing changed\n" );
	}
	idStr line;
	for( int i = 0; i < Order().Num(); i++ )
	{
		line += va( "%s%d %s", i > 0 ? ", " : "", i + 1, order[i].map.c_str() );
		if( order[i].title.Length() > 0 )
		{
			line += va( " (%s)", order[i].title.c_str() );
		}
	}
	common->Printf( "levels: %s\n", line.Length() > 0 ? line.c_str() : "none in the game" );
}

void RegisterCommands()
{
	cmdSystem->AddCommand( "editorLevels", EditorLevels_f, CMD_FL_SYSTEM, "lists or changes the game's levels, in order: editorLevels [add|remove|move|title] <level> [place|name]" );
}

} // namespace Levels
} // namespace DaedalusEditor

#endif
