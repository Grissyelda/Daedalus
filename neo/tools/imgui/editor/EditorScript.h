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

#ifndef __EDITOR_SCRIPT_H__
#define __EDITOR_SCRIPT_H__

/*
===============================================================================

	Script panel (decision record 0009): the level's own Doom Script
	(maps/<level>.script), the rules script saving makes (read-only), and the
	scripts the level #includes, in Daedalus's own code view.

	Control writes; Understand reads. The game's own compiler checks the level's
	script while nothing plays; errors show on their line and in Problems. A
	card's "Run my script" picks from the functions found here.

	The debugger (Understand and up): breakpoints on lines, kept by the editor
	and given to the game; a script that reaches one stops there and Play pauses.
	The panel then shows its line, the functions it's inside, their values and
	any names watched, and lets it carry on or go a line at a time.

===============================================================================
*/

#include "EditorProblems.h"

namespace DaedalusEditor
{
namespace Script
{

struct function_t
{
	idStr	name;			// as a card calls it: "map_mylevel::open_doors"
	idStr	signature;		// "void open_doors()"
	int		line = 0;
	bool	takesNothing = true;	// a card can only call one that takes nothing
};

struct check_t
{
	bool	checked = false;
	bool	ok = true;
	idStr	file;			// the file the error is in
	int		line = 0;		// counted from 1; 0 when the compiler didn't say
	idStr	error;			// the compiler's words, file and line taken off
	bool	playing = false;	// the game stopped on it while playing, rather than a check
};

// how the panel shows a $thing (Ctrl+click, F12) in the view: the shell's
void		SetSelectThing( void ( *select )( const char* name ) );

void		Draw( const char* title, bool* open );
bool		HasFocus();

// opens the level's own script (one is started from a template if there's none yet) at a line (from 1)
void		OpenLevel( int line = 0 );
void		OpenRules( int line = 0 );
void		OpenFile( const char* path, int line = 0 );
// the level changed: its tabs close
void		LevelChanged();

const char*	LevelPath();			// "maps/testmaps/test_room.script"
idStr		LevelNamespace();		// "map_test_room"
bool		LevelHasScript();		// saved, or being written

// the level script's functions, as cards call them; from the text being written when it's open
void		Functions( idList<function_t>& out );
bool		HasFunction( const char* name );
// adds "void <name>()" to the level's namespace and opens it there; returns the full name
idStr		AddFunction( const char* name );

// saves every changed tab; then checks the level's script
bool		SaveAll();
bool		AnyUnsaved();
// the game's compiler on the level's script as it stands (only while nothing plays)
const check_t& Check();
const check_t& LastCheck();
// an error the game stopped on while playing; true when it was a script's ("Error: file f, line n: ..."
// from the compiler, "f(n): Thread 't': ..." from a running script)
bool		NoteGameError( const char* message );

// the debugger. The shell's Play: how a step lets the game go on
void		SetResume( void ( *resume )() );
// every frame; playing: the game is up. True when a script has just stopped (the shell pauses Play)
bool		DebugUpdate( bool playing );
bool		DebugHeld();
const char*	DebugFile();
int			DebugLine();				// from 1
// let the stopped script go: 0 on to the next breakpoint, 1 step into, 2 step over, 3 step out
void		DebugStep( int how );
// Play resumed some other way, or stopped: the script carries on, or is let go
void		DebugPlayResumed();
void		DebugStopped();
// a breakpoint on or off (line from 1); returns whether it's on now
bool		ToggleBreakpoint( const char* path, int line );
int			NumBreakpoints();
// for tests: what's stopped, where, its call stack and values; a name's value
void		DebugPrint();
idStr		DebugValue( const char* name );

// for commands and tests
void		Insert( const char* text );
void		GoToLine( int line );
bool		Find( const char* text );
bool		Undo();
idStr		Text();
idStr		CurrentPath();
// the scripts with unsaved changes, as they are now (for autosave)
void		Unsaved( idStrList& paths, idStrList& texts );

// script problems for the open level: the last check's error, cards calling a function the script lacks
void		AddProblems( const idMapFile* map, idList<Problems::problem_t>& out );

}
}

#endif
