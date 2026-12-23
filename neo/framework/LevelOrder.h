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

#ifndef __LEVELORDER_H__
#define __LEVELORDER_H__

/*
===============================================================================

	The game's levels, in the order they're played

	def/daedalus_levels.def, written by the editor (Content > Levels), holds one
	entityDef called daedalus_levels: level1, level2... are maps (as in maps/,
	without the extension) and title1, title2... the names players see. Each
	level with a title also gets a DOOM 3 mapDef, which names it on the loading
	screen and in saved games.

	The game's own lists (DOOM 3's mapDefs, a target_endlevel's nextMap) still
	work: the order is only used by "Go to level: the next one" and New game.

===============================================================================
*/

namespace LevelOrder
{

struct level_t
{
	idStr	map;		// as in maps/, without the extension
	idStr	title;		// the name players see, or ""
};

extern const char* const FILE_NAME;		// def/daedalus_levels.def
extern const char* const DEF_NAME;		// daedalus_levels
extern const char* const NEXT_KEY;		// on a target_endlevel: go to the next level in the order, whatever it is

void	Read( idList<level_t>& levels );
int		Find( const idList<level_t>& levels, const char* map );		// -1: not in the game
idStr	First();						// "" with no order
bool	Next( const char* map, idStr& next );	// false: map isn't in the order. next is "" after the last one

}

#endif
