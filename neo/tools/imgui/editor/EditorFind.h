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

#ifndef __EDITOR_FIND_H__
#define __EDITOR_FIND_H__

/*
===============================================================================

	Find anything (roadmap 3.10)

	One box (Ctrl+K) that finds every tool, command, panel, setting, thing in the
	level, kind of thing to add, material, sound, model, piece, level and Help page
	by plain words, and does it, opens it or goes to it.

	The shell says what there is (the source, asked each time the box opens). This
	file ranks it, draws the box, and remembers what was picked.

===============================================================================
*/

namespace DaedalusEditor
{
namespace Find
{
struct item_t
{
	const char* 	icon = "";
	idStr			label;			// what it's called on the screen
	const char* 	kind = "";		// "Tool", "Help"...: shown at the right of the row
	idStr			words;			// other words people use for it: also searched
	idStr			text;			// long text (a Help page, a description): searched last
	const char* 	key = "";		// its shortcut
	int				weight = 0;		// above others that match as well (tools above materials)
	bool			starter = false;	// shown before anything is typed
	const char* 	cant = NULL;	// why it can't be done now ("Select something first."), or NULL
	void			( *run )( const char* arg ) = NULL;
	idStr			arg;
};

typedef void ( *source_t )( idList<item_t>& items );

void	Init( source_t source, void ( *status )( const char* text ) );	// adds the console commands too
void	Open();
void	Draw();		// every frame, outside other windows
}
}

#endif
