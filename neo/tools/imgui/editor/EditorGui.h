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

#ifndef __EDITOR_GUI_H__
#define __EDITOR_GUI_H__

/*
===============================================================================

	GUI panel (decision record 0010, step 3.9a): a .gui file shown as the
	engine draws it, its windows in a tree, picked and moved and resized on
	the canvas, their settings listed (Understand) and written back without
	touching anything else in the file. Templates, stamps, When/Do on buttons,
	layout, states and the timeline come in the steps after this one.

===============================================================================
*/

#include "EditorGuiDoc.h"

namespace DaedalusEditor
{
namespace Gui
{

void		Draw( const char* title, bool* open );
bool		HasFocus();
// before the frame's other 2D drawing: the engine draws the open GUI into an image for the canvas
void		RenderOffscreen();
void		RegisterCommands();

bool		Open( const char* path );
// 3.9e3 breakpoints on GUI events: every frame while playing; true when the game just stopped after one
// (the shell pauses Play). Carry on calls resume
bool		DebugUpdate( bool playing );
void		SetDebugResume( void ( *resume )() );
void		DebugResumed();
const char*	DebugStopText();		// "Go's onAction in guis/menu.gui", "" when nothing stopped
bool		IsOpen();
const GuiDoc::doc_t& Doc();
int			Selected();
void		Select( int window );
bool		Save( const char* path = NULL );
bool		IsDirty();

// 3.9b: a new file from a kind (GuiKit::kind_t; how: 0 the file only, 1 put to use: a HUD becomes the
// level's, anything else goes on a wall); a stamp (GuiKit::stamp_t) centred at x, y of the 640x480
// screen, in parent (-1: whatever holds that point); the open GUI as the level's HUD, or on a Screen
bool		New( int kind, const char* name, int how );
int			Stamp( int stamp, int parent, float x, float y );
bool		IsLevelHud();
// 3.9c: a Daedalus GUI (first line DAEDALUS_GUI_LINE) or classic, and how a window follows a wider screen
bool		IsDaedalusFile();
bool		SetClassic( bool classic );
bool		SetAnchor( int window, int anchorBits );
bool		UseAsLevelHud();
// 3.9c4: fonts. A .ttf or .otf brought in goes to the project's fonts/<name>.<ext>; the fonts a window
// can use: Daedalus's Inter, the ones brought in, and DOOM 3's (from the player's own install)
struct font_t
{
	idStr	name;		// what goes after "fonts/" in a window's font key
	idStr	label;		// in the picker
	bool	classic;	// DOOM 3's: works in a classic file too
};
bool		IsFontFile( const char* path );
bool		ImportFont( const char* osPath, idStr& message );
void		Fonts( idList<font_t>& fonts );
bool		SetFont( int window, const char* font );
// 3.9c5: styles, named sets of look settings windows share (Daedalus GUIs). A new style takes the
// window's look settings (when a window is given) and the window uses it; none or "" stops using one
bool		IsStyleKey( const char* key );
int			NewStyle( const char* name, int window = -1 );
bool		UseStyle( int window, const char* style );
// the window's own look settings go into its style (its look stays the same, others' follow)
bool		UpdateStyleFrom( int window );
// the window's own settings its style also has are taken away (it looks like its style)
int			ClearOverrides( int window );
void		SelectStyle( int style );
// 3.9d1: a game value the preview pretends ("" or NULL: as the game sets it); saved with the GUI
bool		SetPretend( const char* name, const char* value );
// 3.9d2: a window's look while hovered, pressed, focused or disabled ("" value: as normal); the canvas
// showing a window in a state (NULL or "normal": as it is)
bool		SetState( int window, const char* look, const char* key, const char* value );
void		ShowState( int window, const char* look );
bool		PutOnWall( const idVec3* point = NULL, const idVec3* normal = NULL );

}
}

#endif
