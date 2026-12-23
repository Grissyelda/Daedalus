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

#ifndef __EDITOR_RECOVER_H__
#define __EDITOR_RECOVER_H__

/*
===============================================================================

	Autosave and recovery (roadmap 3.10)

	Unsaved work is copied into the project's autosave folder now and then, each
	file at its own path (autosave/maps/room.map, autosave/guis/hud.gui). Saving
	takes the copy away. So a copy that's still there, newer than its file, when
	the editor starts is work a crash or a power cut would have lost: the editor
	offers it back.

	What's on disk is never touched without being asked. Bringing a level back is
	a change that Undo takes away; a GUI or script keeps the version it replaces
	in autosave/old.

===============================================================================
*/

namespace DaedalusEditor
{
namespace Recover
{
struct offer_t
{
	idStr				path;		// "maps/testmaps/room.map"
	int					minutes = 0;	// how much newer than the file it is (-1: the file was never saved)
};

// time to look at what's unsaved (editor_autosave seconds, not in the middle of a drag)?
bool			Due( bool force = false );
// between these, Keep for each file with unsaved changes; End takes away the copies of the others
void			Begin();
void			Keep( const char* path, const idStr& text );
// it has unsaved changes, the same as at the last Keep
void			Still( const char* path );
void			End();

// what could be brought back, looked for once (again: when asked)
const idList<offer_t>& Offers( bool again = false );
bool			Read( const char* path, idStr& text );
// it's been answered: the copy goes to autosave/old and isn't offered again
void			Done( const char* path );
// a GUI or script: puts the copy in the file's place, the old file in autosave/old
bool			PutBack( const char* path );
}
}

#endif
