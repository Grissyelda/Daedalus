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

#ifndef __EDITOR_LEVELS_H__
#define __EDITOR_LEVELS_H__

#include "EditorProblems.h"
#include "../../../framework/LevelOrder.h"

/*
===============================================================================

	The game's levels, in order (the file is described in LevelOrder.h)

	Changes are undo steps of the open level, as changes to pieces are.

===============================================================================
*/

namespace DaedalusEditor
{
namespace Levels
{

const idList<LevelOrder::level_t>& Order();
int			Find( const char* map );				// its place, or -1

bool		Add( const char* map, int at = -1, bool undoable = true );		// at the end, or before the one at 'at'
bool		Remove( const char* map );				// out of the game; the level itself stays
bool		Move( int from, int to );
bool		SetTitle( const char* map, const char* title );
idStr		Name( const char* map );				// its title, or its name without folders

// undo put the file back, or it changed on disk
void		FilesRestored();

// is there a maps/<map>.map (loose, or in a game's data)?
bool		Exists( const char* map );

// about the open level: next levels that aren't there, a level with no way on
void		AddProblems( const idMapFile* map, const char* level, idList<Problems::problem_t>& out );

void		RegisterCommands();

} // namespace Levels
} // namespace DaedalusEditor

#endif
