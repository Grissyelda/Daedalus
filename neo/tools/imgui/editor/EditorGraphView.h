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

#ifndef __EDITOR_GRAPH_VIEW_H__
#define __EDITOR_GRAPH_VIEW_H__

#include "EditorGraph.h"

/*
===============================================================================

	The Graph panel (Understand): a thing's rules as boxes and wires, drawn by
	Daedalus with Dear ImGui's draw lists (decision record 0008).

	The canvas on the left: pan with the middle or right mouse button (or
	Space and drag), zoom with the wheel. Drag from a node's right edge to wire
	it; let go on empty canvas to add a node there, wired. Click to select,
	Ctrl or Shift to add, drag on empty canvas to select a box. Delete, Ctrl+C,
	Ctrl+V, Ctrl+D, Ctrl+A, F to frame. The selected node's details on the right.
	Every change is one undo step, written back to the thing's keys.

===============================================================================
*/

class idMapEntity;

namespace DaedalusEditor
{
namespace GraphView
{

// what the panel needs from the editor shell
struct hooks_t
{
	void	( *selectThing )( const char* name );			// select it and frame it in the view
	void	( *status )( const char* text );
	void	( *ensureName )( idMapEntity* ent );			// give it a name if it has none
	bool	( *doValue )( Rules::do_t& d, int id );			// the Do's value editor, as on the card
	int		( *selectedThing )();							// the selection's entity index, -1 for none
};

void		SetHooks( const hooks_t& hooks );

// draws the panel; open is the View menu's flag
void		Draw( const char* title, bool* open );

// shows a thing's graph (from its card's "Open the graph")
void		Open( const char* owner );

// shows the whole level's logic: every thing with rules, and what each acts on
void		ShowLevel();
// how many things the whole level shows with rules of their own
int			LevelThings();

// a node goes off while playing: it glows for a moment (from the play log)
void		Pulse( const char* owner, const char* nodeId );

// the canvas has the keyboard: the shell leaves Delete, Ctrl+D, F and Escape to it
bool		HasFocus();

} // namespace GraphView
} // namespace DaedalusEditor

#endif
