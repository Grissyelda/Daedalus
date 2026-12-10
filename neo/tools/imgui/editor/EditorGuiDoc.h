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

#ifndef __EDITOR_GUIDOC_H__
#define __EDITOR_GUIDOC_H__

#include "../../../ui/UserInterface.h"
#include "../../../ui/Window.h"	// containers: idWindow::Arrange

/*
===============================================================================

	A .gui file as text, read without losing a byte (decision record 0010).

	DOOM 3's GUIs are trees of windowDefs (and editDef, choiceDef, listDef...)
	holding settings ("rect 0, 0, 640, 480"), variables ("definefloat x 1")
	and event blocks ("onAction { ... }"). The document keeps the file's text
	as it is and knows where each window, setting and event lies in it; an
	edit changes only those bytes and the text is read again. So comments,
	the order of things, #defines and #includes all stay as they were, and a
	file opened and saved unchanged is the same file.

===============================================================================
*/

namespace DaedalusEditor
{
namespace GuiDoc
{

struct setting_t
{
	idStr		key;			// "rect", "backcolor", "definefloat speed"
	idStr		value;			// as written: "0, 0, 640, 480", "\"text\"", "\"gui::health\" * 2"
	int			start = 0;		// the key's first byte
	int			valueStart = 0;
	int			valueEnd = 0;	// one past the value's last byte
	int			line = 0;		// from 1
};

struct event_t
{
	idStr		name;			// "onAction", "onTime 500", "onNamedEvent open"
	int			start = 0;
	int			end = 0;		// one past its closing brace
	int			line = 0;
};

struct window_t
{
	idStr				kind;		// "windowDef", "editDef", ...
	idStr				name;
	int					parent = -1;
	int					depth = 0;
	idList<int>			children;
	idList<setting_t>	settings;
	idList<event_t>		events;
	int					start = 0;	// the kind's first byte
	int					open = 0;	// its {
	int					close = 0;	// its }
	int					line = 0;
	// its rect, where it's plain numbers ("x, y, w, h"), relative to its parent
	bool				rectKnown = false;
	idVec4				rect = idVec4( 0, 0, 0, 0 );
	idVec4				absolute = idVec4( 0, 0, 0, 0 );	// on the 640x480 screen
	bool				arranged = false;	// placed by its parent, a container: its own x and y aren't used
};

struct doc_t
{
	idStr				path;
	idStr				text;
	idList<window_t>	windows;	// in file order; the first is the top one (usually Desktop)
	idStr				error;		// what couldn't be read, with its line
	int					errorLine = 0;
};

// the kinds of window DOOM 3 knows
bool				IsWindowKind( const char* word );
// reads text into windows; false (with error) when it can't be read, the text is kept either way
bool				Parse( doc_t& doc, const char* text );
int					FindWindow( const doc_t& doc, const char* name );
const setting_t*	FindSetting( const window_t& window, const char* key );
// a setting's new value, written as it will be in the file; a new setting goes after the window's last one
bool				SetValue( doc_t& doc, int window, const char* key, const char* value );
bool				RemoveSetting( doc_t& doc, int window, const char* key );
// a new window at the end of the parent; returns its index, or -1
int					AddWindow( doc_t& doc, int parent, const char* kind, const char* name, const char* rect );
bool				RemoveWindow( doc_t& doc, int window );
// a block of windowDefs (lines split by newlines, indented from nothing) at the end of the parent; returns the window
// called name, or -1. The block's indents are made the file's own
int					InsertWindows( doc_t& doc, int parent, const char* block, const char* name );
// an event by name ("onAction"); -1 when the window has none
int					FindEvent( const window_t& window, const char* name );
// what's between an event's braces
idStr				EventBody( const doc_t& doc, int window, int event );
// an event's statements replaced (one per line, each as written: "set \"x\" \"1\" ;"), or the event added
// after the window's settings; no statements takes the event away, one "" leaves it empty
bool				SetEvent( doc_t& doc, int window, const char* name, const idStrList& statements );
bool				RenameWindow( doc_t& doc, int window, const char* name );
// "x, y, w, h" of plain numbers
bool				ParseRect( const char* value, idVec4& rect );
// a container's settings (layout, gap, padding, columns, align, justify), as the engine reads them
idWindow::arrange_t	ArrangeOf( const window_t& window );
// moves a window to another place among its parent's children (0 first; -1 or past the end last)
bool				MoveWindowOrder( doc_t& doc, int window, int position );
idStr				RectText( const idVec4& rect );
// the line a byte is on, from 1
int					LineOf( const doc_t& doc, int at );
// a name no window has yet: "Panel", "Panel2"...
idStr				FreeName( const doc_t& doc, const char* base );

}
}

#endif
