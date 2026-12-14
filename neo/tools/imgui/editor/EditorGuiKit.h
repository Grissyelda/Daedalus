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

#ifndef __EDITOR_GUIKIT_H__
#define __EDITOR_GUIKIT_H__

/*
===============================================================================

	What the GUI panel makes things from (decision record 0010, step 3.9b).

	Kinds: whole .gui files that work as soon as they're placed. A HUD the
	game draws over Play (the level's "hud" setting), a menu with pages, a
	screen with a button, a readable note, a PDA page.

	Stamps: widgets put into an open GUI, each a plain windowDef (or listDef,
	sliderDef, choiceDef, renderDef) that DOOM 3's own GUI code runs.

	A button's Dos: the statements of its onAction, read as cards. Show and
	Hide act inside the GUI; a Do on the level ("Open the door") is a
	"set cmd activate <relay>", where the relay is a trigger_relay in the
	level carrying ordinary When/Do rules (and button_gui, button_window), so the play log, graphs and
	saving treat it as they treat any other thing.

===============================================================================
*/

namespace DaedalusEditor
{
namespace GuiKit
{

enum kind_t
{
	KIND_HUD,
	KIND_MENU,
	KIND_SCREEN,
	KIND_READABLE,
	KIND_PDA,
	KIND_NUM
};

const char*		KindWord( kind_t kind );		// "HUD"
const char*		KindName( kind_t kind );		// "hud", as commands take it
const char*		KindHelp( kind_t kind );
const char*		KindIcon( kind_t kind );
kind_t			KindFromName( const char* name );	// KIND_NUM when it isn't one
// the whole file
idStr			KindText( kind_t kind );

enum stamp_t
{
	STAMP_TEXT,
	STAMP_PICTURE,
	STAMP_BUTTON,
	STAMP_BAR,
	STAMP_LIST,
	STAMP_SLIDER,
	STAMP_TOGGLE,
	STAMP_MODEL,
	STAMP_NUM
};

const char*		StampWord( stamp_t stamp );		// "Button"; new ones are named after it
const char*		StampName( stamp_t stamp );		// "button", as commands take it
const char*		StampHelp( stamp_t stamp );
const char*		StampIcon( stamp_t stamp );
stamp_t			StampFromName( const char* name );	// STAMP_NUM when it isn't one
idVec2			StampSize( stamp_t stamp );
// the window (and any inside it) as lines from no indent, at rect in its parent
idStr			StampText( stamp_t stamp, const char* name, const idVec4& rect );

// what a button does when it's pressed: one Do per statement of its onAction
enum doKind_t
{
	GDO_LEVEL,			// set "cmd" "activate <relay>": the relay's When/Do cards in the level
	GDO_SHOW,			// set "<window>::visible" "1"
	GDO_HIDE,			// set "<window>::visible" "0"
	GDO_SOUND,			// set "cmd" "play <sound>"
	GDO_ANIMATE,		// resetTime "Anim_<name>" "0": plays an animation (3.9d4)
	GDO_FUNCTION,		// set "cmd" "runScript <function>" (Control)
	GDO_SCRIPT,			// anything else, kept as written (Control)
	GDO_NUM
};

struct do_t
{
	doKind_t	kind = GDO_SCRIPT;
	idStr		arg;		// the relay, window, sound or function
	idStr		text;		// the statement as written, with its ;
};

const char*		DoWord( doKind_t kind );		// "Show"
const char*		DoHelp( doKind_t kind );
// every statement of an event's body, kept as written
void			ReadDos( const char* body, idList<do_t>& dos );
// a Do's statement, as SetEvent takes it ("set \"Menu::visible\" \"1\" ;"); GDO_SCRIPT is its text
idStr			Statement( const do_t& d );
// in words: "Show Options", "Sets off its things in the level"
idStr			Sentence( const do_t& d );

// the level's relay for a button: "<file>_<window>" ("door_panel_Open"), what a level name can hold
idStr			RelayName( const char* guiPath, const char* window );

}
}

#endif
