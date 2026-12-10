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

#ifndef __EDITOR_CODEVIEW_H__
#define __EDITOR_CODEVIEW_H__

#include "../../../libs/imgui/imgui.h"

/*
===============================================================================

	Code view (decision record 0009): Daedalus's own text editor for Doom Script,
	drawn with ImGui. Line numbers, colours, undo, selection, find and replace,
	go to line, indent, comments, matching brackets, completion and hover help.

	It knows nothing of files or the game: the Script panel gives it the text,
	the words to complete and the marks to show (errors, the debugger's line).
	The debugger and the GUI editor's text view use it too.

===============================================================================
*/

namespace DaedalusEditor
{
namespace CodeView
{

struct pos_t
{
	int		line = 0;
	int		col = 0;			// a byte in the line

	bool	operator==( const pos_t& o ) const
	{
		return line == o.line && col == o.col;
	}
	bool	operator!=( const pos_t& o ) const
	{
		return !( *this == o );
	}
	bool	operator<( const pos_t& o ) const
	{
		return line < o.line || ( line == o.line && col < o.col );
	}
};

enum markKind_t
{
	MARK_ERROR,
	MARK_WARNING,
	MARK_NOTE,
	MARK_CURRENT,				// the debugger's line, or a line opened from the play log
	MARK_BREAK					// a breakpoint (the debugger)
};

struct mark_t
{
	int			line = 0;
	markKind_t	kind = MARK_NOTE;
	idStr		text;
};

enum wordKind_t
{
	WORD_EVENT,					// sys.wait, $thing.show...
	WORD_FUNCTION,
	WORD_VARIABLE,
	WORD_THING,					// a thing in the level, by name
	WORD_KEYWORD,
	WORD_TYPE
};

struct word_t
{
	idStr		word;
	wordKind_t	kind = WORD_KEYWORD;
	idStr		detail;			// "void wait( float time )"
	idStr		help;			// what it does, in plain words
};

// what a namespace, function or global is, for the outline
struct outline_t
{
	idStr		name;
	idStr		kind;			// "namespace", "function", "variable", "object"
	idStr		signature;
	int			line = 0;
	int			depth = 0;
};

struct snapshot_t
{
	idStr		text;
	pos_t		cursor;
	pos_t		anchor;
};

// one open text
struct view_t
{
	idStrList			lines;
	pos_t				cursor;
	pos_t				anchor;				// where a selection started; == cursor when nothing is selected
	bool				readOnly = false;
	bool				changed = false;	// since SetText or MarkSaved
	int					revision = 0;		// goes up with every change
	idList<mark_t>		marks;
	idList<word_t>		words;				// what completes, besides the file's own names

	// undo: whole-text snapshots, typing joined into one step
	idList<snapshot_t>	undo;
	idList<snapshot_t>	redo;
	int					undoGroup = 0;		// typing of this kind joins the last step
	int					lastEditMs = 0;

	// find and replace
	bool				findOpen = false;
	bool				replaceOpen = false;
	bool				findFocus = false;
	char				find[128] = {};
	char				replace[128] = {};
	bool				matchCase = false;
	bool				wholeWord = false;

	// go to line
	bool				gotoOpen = false;
	char				gotoLine[16] = {};

	// completion
	bool				completing = false;
	int					completeIndex = 0;
	idList<int>			completeShown;		// indexes into the gathered list
	idList<word_t>		completeAll;

	// drawing
	bool				scrollToCursor = false;
	int					scrollToLine = -1;
	bool				focused = false;
	bool				wantFocus = false;
	int					dragging = 0;		// 1 chars, 2 words, 3 lines
	pos_t				dragOrigin;
	int					lastClickMs = 0;
	int					clicks = 0;
	float				preferredX = -1.0f;	// up and down keep to this column
	idList<char>		blockState;			// per line: inside a /* comment at its start
	bool				statesStale = true;
	int					hoverLine = -1;		// a line the mouse is on, for hover help

	// Ctrl+click or F12 on an #include or a $thing: the panel showing the view acts on these
	idStr				followFile;
	idStr				followThing;
	// the debugger: clicking the marks column or F9 asks for a breakpoint on a line (the panel
	// keeps them, as MARK_BREAK marks); hovering a name asks hoverValue for what it holds
	bool				breakpoints = false;
	int					toggleBreak = -1;
	bool				( *hoverValue )( const char* name, idStr& value ) = NULL;
};

void		SetText( view_t& view, const char* text );
idStr		GetText( const view_t& view );
void		MarkSaved( view_t& view );

// draws the view filling the given size (0 = what's left); returns true when the text changed
bool		Draw( view_t& view, const char* id, const ImVec2& size = ImVec2( 0, 0 ) );

// for commands and other panels
void		GoTo( view_t& view, int line, int col = 0, bool select = false );
void		Insert( view_t& view, const char* text );		// at the cursor, replacing the selection
void		SelectAll( view_t& view );
bool		HasSelection( const view_t& view );
idStr		Selected( const view_t& view );
bool		FindNext( view_t& view, const char* what, bool matchCase, bool wholeWord, bool backwards = false );
int			ReplaceAll( view_t& view, const char* what, const char* with, bool matchCase, bool wholeWord );
bool		Undo( view_t& view );
bool		Redo( view_t& view );
void		ToggleComment( view_t& view );
void		Indent( view_t& view, bool out );
// goes to what's at p: a function or global's definition in the file; an #include or a $thing
// is left in followFile or followThing for the panel. False when there's nothing to go to
bool		Follow( view_t& view, const pos_t& p );

// Doom Script, read loosely: its namespaces, functions, objects and globals
void		Outline( const view_t& view, idList<outline_t>& out );
void		Outline( const char* text, idList<outline_t>& out );

// Doom Script's own words, for colouring and completion
bool		IsKeyword( const char* word );
bool		IsType( const char* word );
void		Keywords( idList<word_t>& out );

}
}

#endif
