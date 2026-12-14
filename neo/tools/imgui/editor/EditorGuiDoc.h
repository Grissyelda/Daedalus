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
#include "EditorTimeline.h"		// 3.9d4 animations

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
	idList<window_t>	styles;		// 3.9c5: styleDef Name { key value ... }, before the windows (kind "styleDef", settings only)
	idList<window_t>	pretend;	// 3.9d1: none or one pretendDef { name "value" ... }: game values for previews, never played
	idList<window_t>	looks;		// 3.9d2: state <hover|pressed|focused|disabled> { key value } in a window (parent: its window)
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
// a setting put first in the window (so its own settings after it win), or its value changed where it is
bool				SetFirst( doc_t& doc, int window, const char* key, const char* value );

// 3.9c5 styles: a named set of look settings windows share. A window's style "Name" reads the style's
// settings where it's written (first), so the window's own settings win
int					FindStyle( const doc_t& doc, const char* name );
// the style a window uses (-1: none, or one that isn't there)
int					StyleOf( const doc_t& doc, int window );
idStr				StyleNameOf( const doc_t& doc, int window );
// a setting as the window ends up with it: its own, else its style's (fromStyle says which)
const setting_t*	Effective( const doc_t& doc, int window, const char* key, bool* fromStyle = NULL );
// how many windows use a style
int					StyleUsers( const doc_t& doc, int style );
// a new, empty style after the others (before the first window); returns it, or -1
int					AddStyle( doc_t& doc, const char* name );
bool				SetStyleValue( doc_t& doc, int style, const char* key, const char* value );
bool				RemoveStyleSetting( doc_t& doc, int style, const char* key );
// the windows that used it stop using it
bool				RemoveStyle( doc_t& doc, int style );
// the windows that use it follow
bool				RenameStyle( doc_t& doc, int style, const char* name );
// a name no style has yet
idStr				FreeStyleName( const doc_t& doc, const char* base );

// 3.9d1 pretend game values: the gui:: values the file reads (in the order first read), and what the
// preview pretends each is ("" for nothing: as the game leaves it)
void				ReadValues( const doc_t& doc, idStrList& names );
idStr				PretendValue( const doc_t& doc, const char* name );
// "" or NULL takes the pretend value away (and the block with the last one)
bool				SetPretend( doc_t& doc, const char* name, const char* value );

// 3.9d2 states: a window's look while hovered, pressed, focused or disabled (a state block in it)
int					FindLook( const doc_t& doc, int window, const char* look );
// a key's value in a state ("" or NULL takes it away, and the block with the last one)
bool				SetLookValue( doc_t& doc, int window, const char* look, const char* key, const char* value );

// 3.9d3 bindings: a key that follows a game value, written as the engine's own expression (so classic
// files have them too). Text shows a value; a bar fills with one (its rect); a window is shown when one
// is on, above or below a number (visible); a colour fades with one (its alpha)
enum bindKind_t { BIND_NONE, BIND_TEXT, BIND_FILL, BIND_SHOWN, BIND_FADE, BIND_OWN /* reads a game value, written by hand */ };
enum fillWay_t { FILL_RIGHT, FILL_LEFT, FILL_UP, FILL_DOWN };	// left to right, right to left, bottom up, top down
enum shownTest_t { SHOWN_ON, SHOWN_ABOVE, SHOWN_BELOW };
struct binding_t
{
	bindKind_t	kind = BIND_NONE;
	idStr		key;					// text, rect, visible, forecolor, backcolor, matcolor, bordercolor
	idStr		value;					// the game value, without gui::
	idStr		outOf = "100";			// FILL, FADE: full at this number, or at this game value's name
	int			way = FILL_RIGHT;		// FILL
	int			test = SHOWN_ON;		// SHOWN
	float		than = 0.0f;			// SHOWN above or below
	idVec4		full = idVec4( 0, 0, 0, 0 );	// FILL: the rect when full; FADE: the colour when full
	idStr		expression;				// the value as written
};
// false when the value reads no game value; BIND_OWN when it does in a form of its own
bool				ReadBinding( const char* key, const char* value, binding_t& binding );
// the window's keys that read game values
void				Bindings( const doc_t& doc, int window, idList<binding_t>& bindings );
// the value a binding writes
idStr				BindingText( const binding_t& binding );
bool				SetBinding( doc_t& doc, int window, const binding_t& binding );
// back to a plain value: the bar full, the colour full, shown always, the text given
bool				Unbind( doc_t& doc, int window, const char* key, const char* text = NULL );
// a bar's rect when full
bool				FillRect( const char* value, idVec4& full );

// 3.9d4 animations: a hidden windowDef Anim_<Name> of onTime events that set and transition other windows'
// keys ("Panel::rect"), as stock DOOM 3 plays them. It plays when the GUI is shown, or when told (notime 1,
// started by its own named event, or a button's resetTime "Anim_<Name>" 0); one that loops starts again
#define ANIM_PREFIX "Anim_"
enum animPlays_t { PLAYS_SHOWN, PLAYS_TOLD };
struct animTrack_t
{
	idStr				window;
	idStr				key;		// rect, forecolor... (eased); visible, text (at once)
	Timeline::track_t	track;
};
struct anim_t
{
	idStr				name;		// without Anim_
	int					window = -1;
	int					plays = PLAYS_SHOWN;
	bool				loops = false;
	int					length = 0;	// where a loop starts again (0: its last key)
	idList<animTrack_t>	tracks;
	bool				own = false;	// has what the timeline can't show: kept only if it's left alone
};
// keys an animation can change; words: they change at once
bool				AnimatableKey( const char* key, bool& words );
bool				IsAnimWindow( const doc_t& doc, int window );
void				Animations( const doc_t& doc, idList<anim_t>& anims );
int					FindAnimation( const idList<anim_t>& anims, const char* name );
idList<Timeline::track_t>	TracksOf( const anim_t& anim );
// written again (or added) at the end of the top window
bool				SetAnimation( doc_t& doc, const anim_t& anim );
bool				RemoveAnimation( doc_t& doc, const char* name );
// the text with every animation still and anim's values at time written in: the canvas while scrubbing
idStr				BakeAt( const doc_t& doc, const anim_t& anim, int time );
// the text with only anim playing, from when the GUI starts: the canvas while playing
idStr				PlayText( const doc_t& doc, const anim_t& anim );

}
}

#endif
