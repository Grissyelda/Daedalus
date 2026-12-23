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

#include "LevelOrder.h"

const char* const LevelOrder::FILE_NAME = "def/daedalus_levels.def";
const char* const LevelOrder::DEF_NAME = "daedalus_levels";
const char* const LevelOrder::NEXT_KEY = "daedalus_next";

static idStr CleanMap( const char* map )
{
	idStr name = map;
	name.BackSlashesToSlashes();
	name.StripLeadingOnce( "maps/" );
	name.StripFileExtension();
	return name;
}

void LevelOrder::Read( idList<level_t>& levels )
{
	levels.Clear();
	const idDeclEntityDef* def = static_cast<const idDeclEntityDef*>( declManager->FindType( DECL_ENTITYDEF, DEF_NAME, false ) );
	if( def == NULL )
	{
		return;
	}
	for( int i = 1; ; i++ )
	{
		const char* map = def->dict.GetString( va( "level%d", i ) );
		if( map[0] == '\0' )
		{
			break;
		}
		level_t& level = levels.Alloc();
		level.map = CleanMap( map );
		level.title = def->dict.GetString( va( "title%d", i ) );
	}
}

int LevelOrder::Find( const idList<level_t>& levels, const char* map )
{
	const idStr name = CleanMap( map );
	for( int i = 0; i < levels.Num(); i++ )
	{
		if( levels[i].map.Icmp( name ) == 0 )
		{
			return i;
		}
	}
	return -1;
}

idStr LevelOrder::First()
{
	idList<level_t> levels;
	Read( levels );
	return levels.Num() > 0 ? levels[0].map : idStr( "" );
}

bool LevelOrder::Next( const char* map, idStr& next )
{
	next.Clear();
	idList<level_t> levels;
	Read( levels );
	const int at = Find( levels, map );
	if( at < 0 )
	{
		return false;
	}
	if( at + 1 < levels.Num() )
	{
		next = levels[at + 1].map;
	}
	return true;
}
