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

#include "precompiled.h"
#pragma hdrstop

#if defined( DAEDALUS_EDITOR )

#include "EditorCodeView.h"
#include "EditorTheme.h"
#include "EditorIcons.h"
#include "../../../libs/imgui/imgui_internal.h"

namespace DaedalusEditor
{
namespace CodeView
{

static const int TAB_SIZE = 4;
static const int MAX_UNDO = 400;
static const int JOIN_MS = 1200;			// typing within this long of the last is one undo step

enum
{
	GROUP_NONE,
	GROUP_TYPE,
	GROUP_DELETE,
	GROUP_BACKSPACE
};

/*
===============================================================================

	Doom Script's words

===============================================================================
*/

static const char* keywords[] =
{
	"if", "else", "for", "while", "do", "return", "break", "continue", "namespace", "object",
	"thread", "scriptEvent", "sys", "virtual", NULL
};

static const char* keywordHelp[] =
{
	"if( test ) { ... } else { ... }",
	"what runs when the if's test is false",
	"for( i = 0; i < 10; i++ ) { ... }",
	"while( test ) { ... }: runs again and again while the test holds",
	"do { ... } while( test );",
	"leaves the function, with a value if it gives one",
	"leaves the loop it's in",
	"goes straight to the loop's next time round",
	"namespace map_mylevel { ... }: keeps a level's names apart from other levels'",
	"object name : parent { ... }: a script object, as the player and monsters have",
	"thread myFunction(); runs a function alongside, without waiting for it",
	"declares one of the game's own events, as script/doom_events.script does",
	"the game itself: sys.wait( 1 ), sys.trigger( $door ), sys.getEntity( \"door\" )",
	"a function a script object's children can change",
	NULL
};

static const char* types[] =
{
	"void", "float", "vector", "entity", "string", "boolean", NULL
};

static const char* typeHelp[] =
{
	"gives back nothing",
	"a number: 1, 0.5, -3",
	"three numbers: '0 0 64', a place or a direction",
	"a thing in the level: $door, or sys.getEntity( \"door\" )",
	"words: \"Hello\"",
	"true or false (the game's own TRUE and FALSE)",
	NULL
};

bool IsKeyword( const char* word )
{
	for( int i = 0; keywords[i] != NULL; i++ )
	{
		if( idStr::Cmp( keywords[i], word ) == 0 )
		{
			return true;
		}
	}
	return false;
}

bool IsType( const char* word )
{
	for( int i = 0; types[i] != NULL; i++ )
	{
		if( idStr::Cmp( types[i], word ) == 0 )
		{
			return true;
		}
	}
	return false;
}

void Keywords( idList<word_t>& out )
{
	for( int i = 0; keywords[i] != NULL; i++ )
	{
		word_t& w = out.Alloc();
		w.word = keywords[i];
		w.kind = WORD_KEYWORD;
		w.help = keywordHelp[i];
	}
	for( int i = 0; types[i] != NULL; i++ )
	{
		word_t& w = out.Alloc();
		w.word = types[i];
		w.kind = WORD_TYPE;
		w.help = typeHelp[i];
	}
}

static bool IsWordChar( int c )
{
	return ( c >= 'a' && c <= 'z' ) || ( c >= 'A' && c <= 'Z' ) || ( c >= '0' && c <= '9' ) || c == '_';
}

static bool IsSpace( int c )
{
	return c == ' ' || c == '\t';
}

/*
===============================================================================

	Text

===============================================================================
*/

static int LineCount( const view_t& view )
{
	return view.lines.Num();
}

static int LineLength( const view_t& view, int line )
{
	return ( line >= 0 && line < view.lines.Num() ) ? view.lines[line].Length() : 0;
}

static pos_t Clamp( const view_t& view, pos_t p )
{
	if( view.lines.Num() == 0 )
	{
		return pos_t();
	}
	p.line = idMath::ClampInt( 0, view.lines.Num() - 1, p.line );
	p.col = idMath::ClampInt( 0, view.lines[p.line].Length(), p.col );
	return p;
}

static pos_t SelStart( const view_t& view )
{
	return view.anchor < view.cursor ? view.anchor : view.cursor;
}

static pos_t SelEnd( const view_t& view )
{
	return view.anchor < view.cursor ? view.cursor : view.anchor;
}

bool HasSelection( const view_t& view )
{
	return view.anchor != view.cursor;
}

static idStr TextRange( const view_t& view, pos_t a, pos_t b )
{
	idStr out;
	a = Clamp( view, a );
	b = Clamp( view, b );
	if( b < a )
	{
		const pos_t t = a;
		a = b;
		b = t;
	}
	for( int line = a.line; line <= b.line; line++ )
	{
		const idStr& text = view.lines[line];
		const int from = line == a.line ? a.col : 0;
		const int to = line == b.line ? b.col : text.Length();
		out.Append( text.c_str() + from, to - from );
		if( line != b.line )
		{
			out += "\n";
		}
	}
	return out;
}

idStr Selected( const view_t& view )
{
	return TextRange( view, view.anchor, view.cursor );
}

static void Changed( view_t& view )
{
	view.revision++;
	view.changed = true;
	view.statesStale = true;
	view.scrollToCursor = true;
}

static void DeleteRange( view_t& view, pos_t a, pos_t b )
{
	a = Clamp( view, a );
	b = Clamp( view, b );
	if( b < a )
	{
		const pos_t t = a;
		a = b;
		b = t;
	}
	if( a == b )
	{
		return;
	}
	idStr joined = view.lines[a.line].Left( a.col );
	joined += view.lines[b.line].c_str() + b.col;
	view.lines[a.line] = joined;
	for( int line = b.line; line > a.line; line-- )
	{
		view.lines.RemoveIndex( line );
	}
	Changed( view );
}

// puts text in at p; returns where it ends
static pos_t InsertAt( view_t& view, pos_t p, const char* text )
{
	p = Clamp( view, p );
	if( view.lines.Num() == 0 )
	{
		view.lines.Append( "" );
	}
	const idStr after = view.lines[p.line].c_str() + p.col;
	idStr current = view.lines[p.line].Left( p.col );
	int line = p.line;
	for( const char* c = text; *c != '\0'; c++ )
	{
		if( *c == '\r' )
		{
			continue;
		}
		if( *c == '\n' )
		{
			view.lines[line] = current;
			line++;
			view.lines.Insert( "", line );
			current.Clear();
			continue;
		}
		current += *c;
	}
	pos_t end;
	end.line = line;
	end.col = current.Length();
	current += after;
	view.lines[line] = current;
	Changed( view );
	return end;
}

/*
===============================================================================

	Undo

===============================================================================
*/

static snapshot_t Snapshot( const view_t& view )
{
	snapshot_t s;
	s.text = GetText( view );
	s.cursor = view.cursor;
	s.anchor = view.anchor;
	return s;
}

static void Restore( view_t& view, const snapshot_t& s )
{
	idStrList lines;
	const char* text = s.text.c_str();
	idStr current;
	for( const char* c = text; *c != '\0'; c++ )
	{
		if( *c == '\n' )
		{
			lines.Append( current );
			current.Clear();
			continue;
		}
		current += *c;
	}
	lines.Append( current );
	view.lines = lines;
	view.cursor = Clamp( view, s.cursor );
	view.anchor = Clamp( view, s.anchor );
	Changed( view );
}

// before a change: keeps what was there, unless it's more of the same typing
static void BeginEdit( view_t& view, int group = GROUP_NONE )
{
	const int now = Sys_Milliseconds();
	const bool join = group != GROUP_NONE && group == view.undoGroup && now - view.lastEditMs < JOIN_MS && view.undo.Num() > 0;
	view.undoGroup = group;
	view.lastEditMs = now;
	if( join )
	{
		return;
	}
	view.undo.Append( Snapshot( view ) );
	if( view.undo.Num() > MAX_UNDO )
	{
		view.undo.RemoveIndex( 0 );
	}
	view.redo.Clear();
}

bool Undo( view_t& view )
{
	if( view.undo.Num() == 0 || view.readOnly )
	{
		return false;
	}
	view.redo.Append( Snapshot( view ) );
	Restore( view, view.undo[view.undo.Num() - 1] );
	view.undo.RemoveIndex( view.undo.Num() - 1 );
	view.undoGroup = GROUP_NONE;
	return true;
}

bool Redo( view_t& view )
{
	if( view.redo.Num() == 0 || view.readOnly )
	{
		return false;
	}
	view.undo.Append( Snapshot( view ) );
	Restore( view, view.redo[view.redo.Num() - 1] );
	view.redo.RemoveIndex( view.redo.Num() - 1 );
	view.undoGroup = GROUP_NONE;
	return true;
}

/*
===============================================================================

	Text in and out

===============================================================================
*/

void SetText( view_t& view, const char* text )
{
	view.lines.Clear();
	idStr current;
	for( const char* c = text != NULL ? text : ""; *c != '\0'; c++ )
	{
		if( *c == '\r' )
		{
			continue;
		}
		if( *c == '\n' )
		{
			view.lines.Append( current );
			current.Clear();
			continue;
		}
		current += *c;
	}
	view.lines.Append( current );
	view.cursor = pos_t();
	view.anchor = pos_t();
	view.undo.Clear();
	view.redo.Clear();
	view.undoGroup = GROUP_NONE;
	view.changed = false;
	view.statesStale = true;
	view.completing = false;
}

idStr GetText( const view_t& view )
{
	idStr out;
	for( int i = 0; i < view.lines.Num(); i++ )
	{
		out += view.lines[i];
		if( i + 1 < view.lines.Num() )
		{
			out += "\n";
		}
	}
	return out;
}

void MarkSaved( view_t& view )
{
	view.changed = false;
}

void GoTo( view_t& view, int line, int col, bool select )
{
	pos_t p;
	p.line = line;
	p.col = col;
	p = Clamp( view, p );
	view.cursor = p;
	if( select )
	{
		view.anchor = p;
		view.anchor.col = 0;
		view.cursor.col = LineLength( view, p.line );
	}
	else
	{
		view.anchor = p;
	}
	view.scrollToLine = p.line;
	view.scrollToCursor = true;
	view.preferredX = -1.0f;
	view.wantFocus = true;
}

void Insert( view_t& view, const char* text )
{
	if( view.readOnly )
	{
		return;
	}
	BeginEdit( view );
	if( HasSelection( view ) )
	{
		const pos_t start = SelStart( view );
		DeleteRange( view, view.anchor, view.cursor );
		view.cursor = start;
	}
	view.cursor = InsertAt( view, view.cursor, text );
	view.anchor = view.cursor;
}

void SelectAll( view_t& view )
{
	view.anchor = pos_t();
	view.cursor.line = Max( 0, view.lines.Num() - 1 );
	view.cursor.col = LineLength( view, view.cursor.line );
}

/*
===============================================================================

	Moving about

===============================================================================
*/

static pos_t Left( const view_t& view, pos_t p )
{
	if( p.col > 0 )
	{
		p.col--;
	}
	else if( p.line > 0 )
	{
		p.line--;
		p.col = LineLength( view, p.line );
	}
	return p;
}

static pos_t Right( const view_t& view, pos_t p )
{
	if( p.col < LineLength( view, p.line ) )
	{
		p.col++;
	}
	else if( p.line + 1 < LineCount( view ) )
	{
		p.line++;
		p.col = 0;
	}
	return p;
}

static int CharAt( const view_t& view, pos_t p )
{
	if( p.line < 0 || p.line >= view.lines.Num() || p.col < 0 || p.col >= view.lines[p.line].Length() )
	{
		return '\n';
	}
	return ( unsigned char )view.lines[p.line][p.col];
}

static int CharClass( int c )
{
	if( IsWordChar( c ) )
	{
		return 2;
	}
	if( IsSpace( c ) || c == '\n' )
	{
		return 0;
	}
	return 1;
}

static pos_t WordLeft( const view_t& view, pos_t p )
{
	p = Left( view, p );
	while( ( p.line > 0 || p.col > 0 ) && CharClass( CharAt( view, p ) ) == 0 )
	{
		p = Left( view, p );
	}
	const int kind = CharClass( CharAt( view, p ) );
	while( p.col > 0 )
	{
		pos_t before = p;
		before.col--;
		if( CharClass( CharAt( view, before ) ) != kind )
		{
			break;
		}
		p = before;
	}
	return p;
}

static pos_t WordRight( const view_t& view, pos_t p )
{
	const int length = LineLength( view, p.line );
	if( p.col >= length )
	{
		return Right( view, p );
	}
	const int kind = CharClass( CharAt( view, p ) );
	while( p.col < length && CharClass( CharAt( view, p ) ) == kind )
	{
		p.col++;
	}
	while( p.col < length && CharClass( CharAt( view, p ) ) == 0 )
	{
		p.col++;
	}
	return p;
}

static void WordAt( const view_t& view, pos_t p, pos_t& start, pos_t& end )
{
	start = end = Clamp( view, p );
	const idStr& text = view.lines[start.line];
	if( text.Length() == 0 )
	{
		return;
	}
	int at = Min( start.col, text.Length() - 1 );
	if( at > 0 && !IsWordChar( ( unsigned char )text[at] ) && IsWordChar( ( unsigned char )text[at - 1] ) )
	{
		at--;
	}
	const int kind = CharClass( ( unsigned char )text[at] );
	int a = at;
	int b = at;
	while( a > 0 && CharClass( ( unsigned char )text[a - 1] ) == kind )
	{
		a--;
	}
	while( b < text.Length() && CharClass( ( unsigned char )text[b] ) == kind )
	{
		b++;
	}
	start.col = a;
	end.col = b;
}

static int Indentation( const idStr& line )
{
	int i = 0;
	while( i < line.Length() && IsSpace( line[i] ) )
	{
		i++;
	}
	return i;
}

// visual column of a byte, with tabs to the next stop
static int VisualCol( const idStr& line, int col )
{
	int x = 0;
	for( int i = 0; i < col && i < line.Length(); i++ )
	{
		x = line[i] == '\t' ? ( x / TAB_SIZE + 1 ) * TAB_SIZE : x + 1;
	}
	return x;
}

static int ColFromVisual( const idStr& line, float visual )
{
	int x = 0;
	for( int i = 0; i < line.Length(); i++ )
	{
		const int next = line[i] == '\t' ? ( x / TAB_SIZE + 1 ) * TAB_SIZE : x + 1;
		if( visual < ( x + next ) * 0.5f )
		{
			return i;
		}
		x = next;
	}
	return line.Length();
}

/*
===============================================================================

	Editing

===============================================================================
*/

static void DeleteSelection( view_t& view )
{
	const pos_t start = SelStart( view );
	DeleteRange( view, view.anchor, view.cursor );
	view.cursor = view.anchor = start;
}

static void TypeChar( view_t& view, int c )
{
	BeginEdit( view, GROUP_TYPE );
	if( HasSelection( view ) )
	{
		DeleteSelection( view );
	}
	// a closing brace on a line of only spaces goes back one step
	if( c == '}' )
	{
		idStr& line = view.lines[view.cursor.line];
		if( Indentation( line ) == line.Length() && view.cursor.col == line.Length() && line.Length() > 0 )
		{
			if( line[line.Length() - 1] == '\t' )
			{
				line.CapLength( line.Length() - 1 );
			}
			else
			{
				line.CapLength( Max( 0, line.Length() - TAB_SIZE ) );
			}
			view.cursor.col = line.Length();
		}
	}
	char text[2] = { ( char )c, '\0' };
	view.cursor = view.anchor = InsertAt( view, view.cursor, text );
}

static void NewLine( view_t& view )
{
	BeginEdit( view );
	if( HasSelection( view ) )
	{
		DeleteSelection( view );
	}
	const idStr& line = view.lines[view.cursor.line];
	idStr indent = line.Left( Min( Indentation( line ), view.cursor.col ) );
	int before = view.cursor.col - 1;
	while( before >= 0 && IsSpace( line[before] ) )
	{
		before--;
	}
	const bool opens = before >= 0 && line[before] == '{';
	const bool closes = view.cursor.col < line.Length() && line[view.cursor.col] == '}';
	// spaces left at the end of the line go
	int trailing = view.cursor.col;
	while( trailing > 0 && IsSpace( line[trailing - 1] ) && trailing > indent.Length() )
	{
		trailing--;
	}
	if( trailing < view.cursor.col )
	{
		pos_t from = view.cursor;
		from.col = trailing;
		DeleteRange( view, from, view.cursor );
		view.cursor = from;
	}
	idStr text = "\n" + indent;
	if( opens )
	{
		text += "\t";
	}
	view.cursor = InsertAt( view, view.cursor, text );
	if( opens && closes )
	{
		InsertAt( view, view.cursor, "\n" + indent );
	}
	view.anchor = view.cursor;
}

static void Backspace( view_t& view, bool word )
{
	if( HasSelection( view ) )
	{
		BeginEdit( view );
		DeleteSelection( view );
		return;
	}
	if( view.cursor.line == 0 && view.cursor.col == 0 )
	{
		return;
	}
	BeginEdit( view, word ? GROUP_NONE : GROUP_BACKSPACE );
	pos_t from = word ? WordLeft( view, view.cursor ) : Left( view, view.cursor );
	DeleteRange( view, from, view.cursor );
	view.cursor = view.anchor = from;
}

static void DeleteForward( view_t& view, bool word )
{
	if( HasSelection( view ) )
	{
		BeginEdit( view );
		DeleteSelection( view );
		return;
	}
	BeginEdit( view, word ? GROUP_NONE : GROUP_DELETE );
	const pos_t to = word ? WordRight( view, view.cursor ) : Right( view, view.cursor );
	DeleteRange( view, view.cursor, to );
	view.anchor = view.cursor;
}

static void SelectedLines( const view_t& view, int& first, int& last )
{
	const pos_t a = SelStart( view );
	const pos_t b = SelEnd( view );
	first = a.line;
	last = b.line;
	if( last > first && b.col == 0 )
	{
		last--;
	}
}

void Indent( view_t& view, bool out )
{
	if( view.readOnly )
	{
		return;
	}
	int first, last;
	SelectedLines( view, first, last );
	BeginEdit( view );
	for( int line = first; line <= last; line++ )
	{
		idStr& text = view.lines[line];
		int removed = 0;
		if( out )
		{
			if( text.Length() > 0 && text[0] == '\t' )
			{
				removed = 1;
			}
			else
			{
				while( removed < TAB_SIZE && removed < text.Length() && text[removed] == ' ' )
				{
					removed++;
				}
			}
			text = text.c_str() + removed;
		}
		else if( text.Length() > 0 )
		{
			text = "\t" + text;
		}
		const int shift = out ? -removed : ( text.Length() > 0 ? 1 : 0 );
		if( view.cursor.line == line )
		{
			view.cursor.col = Max( 0, view.cursor.col + shift );
		}
		if( view.anchor.line == line )
		{
			view.anchor.col = Max( 0, view.anchor.col + shift );
		}
	}
	view.cursor = Clamp( view, view.cursor );
	view.anchor = Clamp( view, view.anchor );
	Changed( view );
}

void ToggleComment( view_t& view )
{
	if( view.readOnly )
	{
		return;
	}
	int first, last;
	SelectedLines( view, first, last );
	// all commented: take the comments off; else put them on, at the least indentation
	bool all = true;
	int least = 100000;
	for( int line = first; line <= last; line++ )
	{
		const idStr& text = view.lines[line];
		const int indent = Indentation( text );
		if( indent == text.Length() )
		{
			continue;
		}
		least = Min( least, indent );
		if( idStr::Cmpn( text.c_str() + indent, "//", 2 ) != 0 )
		{
			all = false;
		}
	}
	if( least == 100000 )
	{
		return;
	}
	BeginEdit( view );
	for( int line = first; line <= last; line++ )
	{
		idStr& text = view.lines[line];
		const int indent = Indentation( text );
		if( indent == text.Length() )
		{
			continue;
		}
		int shift;
		if( all )
		{
			const int cut = ( indent + 2 < text.Length() && text[indent + 2] == ' ' ) ? 3 : 2;
			text = text.Left( indent ) + ( text.c_str() + indent + cut );
			shift = -cut;
		}
		else
		{
			text = text.Left( least ) + "// " + ( text.c_str() + least );
			shift = 3;
		}
		if( view.cursor.line == line )
		{
			view.cursor.col = Max( 0, view.cursor.col + shift );
		}
		if( view.anchor.line == line )
		{
			view.anchor.col = Max( 0, view.anchor.col + shift );
		}
	}
	view.cursor = Clamp( view, view.cursor );
	view.anchor = Clamp( view, view.anchor );
	Changed( view );
}

static void DuplicateLines( view_t& view )
{
	int first, last;
	SelectedLines( view, first, last );
	BeginEdit( view );
	const int count = last - first + 1;
	for( int i = 0; i < count; i++ )
	{
		// a copy: inserting can move the list
		const idStr copy = view.lines[first + i];
		view.lines.Insert( copy, last + 1 + i );
	}
	view.cursor.line += count;
	view.anchor.line += count;
	Changed( view );
}

static void MoveLines( view_t& view, int by )
{
	int first, last;
	SelectedLines( view, first, last );
	if( ( by < 0 && first == 0 ) || ( by > 0 && last + 1 >= view.lines.Num() ) )
	{
		return;
	}
	BeginEdit( view );
	if( by < 0 )
	{
		const idStr moved = view.lines[first - 1];
		view.lines.RemoveIndex( first - 1 );
		view.lines.Insert( moved, last );
	}
	else
	{
		const idStr moved = view.lines[last + 1];
		view.lines.RemoveIndex( last + 1 );
		view.lines.Insert( moved, first );
	}
	view.cursor.line += by;
	view.anchor.line += by;
	Changed( view );
}

static void DeleteLines( view_t& view )
{
	int first, last;
	SelectedLines( view, first, last );
	BeginEdit( view );
	for( int line = last; line >= first; line-- )
	{
		if( view.lines.Num() > 1 )
		{
			view.lines.RemoveIndex( line );
		}
		else
		{
			view.lines[0].Clear();
		}
	}
	view.cursor.line = first;
	view.cursor.col = 0;
	view.cursor = Clamp( view, view.cursor );
	view.anchor = view.cursor;
	Changed( view );
}

/*
===============================================================================

	Find and replace

===============================================================================
*/

static int FindIn( const idStr& line, const char* what, int from, bool matchCase, bool wholeWord )
{
	const int length = idStr::Length( what );
	if( length == 0 )
	{
		return -1;
	}
	for( int i = Max( 0, from ); i + length <= line.Length(); i++ )
	{
		const bool same = matchCase ? idStr::Cmpn( line.c_str() + i, what, length ) == 0 : idStr::Icmpn( line.c_str() + i, what, length ) == 0;
		if( !same )
		{
			continue;
		}
		if( wholeWord )
		{
			if( ( i > 0 && IsWordChar( ( unsigned char )line[i - 1] ) ) || ( i + length < line.Length() && IsWordChar( ( unsigned char )line[i + length] ) ) )
			{
				continue;
			}
		}
		return i;
	}
	return -1;
}

static int FindLastIn( const idStr& line, const char* what, int before, bool matchCase, bool wholeWord )
{
	int found = -1;
	int at = FindIn( line, what, 0, matchCase, wholeWord );
	while( at >= 0 && at < before )
	{
		found = at;
		at = FindIn( line, what, at + 1, matchCase, wholeWord );
	}
	return found;
}

bool FindNext( view_t& view, const char* what, bool matchCase, bool wholeWord, bool backwards )
{
	const int length = idStr::Length( what );
	if( length == 0 || view.lines.Num() == 0 || idStr::FindChar( what, '\n' ) >= 0 )
	{
		return false;
	}
	const int count = view.lines.Num();
	if( !backwards )
	{
		const pos_t from = SelEnd( view );
		for( int step = 0; step <= count; step++ )
		{
			const int line = ( from.line + step ) % count;
			const int at = FindIn( view.lines[line], what, step == 0 ? from.col : 0, matchCase, wholeWord );
			if( at >= 0 )
			{
				view.anchor.line = view.cursor.line = line;
				view.anchor.col = at;
				view.cursor.col = at + length;
				view.scrollToCursor = true;
				return true;
			}
		}
	}
	else
	{
		const pos_t from = SelStart( view );
		for( int step = 0; step <= count; step++ )
		{
			const int line = ( ( from.line - step ) % count + count ) % count;
			const int at = FindLastIn( view.lines[line], what, step == 0 ? from.col : view.lines[line].Length() + 1, matchCase, wholeWord );
			if( at >= 0 )
			{
				view.anchor.line = view.cursor.line = line;
				view.anchor.col = at;
				view.cursor.col = at + length;
				view.scrollToCursor = true;
				return true;
			}
		}
	}
	return false;
}

int ReplaceAll( view_t& view, const char* what, const char* with, bool matchCase, bool wholeWord )
{
	const int length = idStr::Length( what );
	if( length == 0 || view.readOnly )
	{
		return 0;
	}
	int count = 0;
	bool begun = false;
	for( int line = 0; line < view.lines.Num(); line++ )
	{
		int at = FindIn( view.lines[line], what, 0, matchCase, wholeWord );
		while( at >= 0 )
		{
			if( !begun )
			{
				BeginEdit( view );
				begun = true;
			}
			idStr& text = view.lines[line];
			text = text.Left( at ) + with + ( text.c_str() + at + length );
			count++;
			at = FindIn( text, what, at + idStr::Length( with ), matchCase, wholeWord );
		}
	}
	if( count > 0 )
	{
		view.cursor = Clamp( view, view.cursor );
		view.anchor = view.cursor;
		Changed( view );
	}
	return count;
}

static void ReplaceOne( view_t& view )
{
	if( view.readOnly )
	{
		return;
	}
	// the selection is a match: replace it, then find the next
	const idStr selected = Selected( view );
	const bool matches = view.matchCase ? selected.Cmp( view.find ) == 0 : selected.Icmp( view.find ) == 0;
	if( HasSelection( view ) && matches )
	{
		Insert( view, view.replace );
	}
	FindNext( view, view.find, view.matchCase, view.wholeWord );
}

/*
===============================================================================

	Outline: Doom Script read loosely

===============================================================================
*/

struct token_t
{
	idStr	text;
	int		line;
	bool	word;
};

static void Tokenize( const char* text, idList<token_t>& out )
{
	int line = 0;
	const char* c = text;
	while( *c != '\0' )
	{
		if( *c == '\n' )
		{
			line++;
			c++;
			continue;
		}
		if( c[0] == '/' && c[1] == '/' )
		{
			while( *c != '\0' && *c != '\n' )
			{
				c++;
			}
			continue;
		}
		if( c[0] == '/' && c[1] == '*' )
		{
			c += 2;
			while( *c != '\0' && !( c[0] == '*' && c[1] == '/' ) )
			{
				if( *c == '\n' )
				{
					line++;
				}
				c++;
			}
			if( *c != '\0' )
			{
				c += 2;
			}
			continue;
		}
		if( *c == '#' )
		{
			// the preprocessor's lines aren't the outline's
			while( *c != '\0' && *c != '\n' )
			{
				c++;
			}
			continue;
		}
		if( *c == '"' || *c == '\'' )
		{
			const char quote = *c++;
			token_t& t = out.Alloc();
			t.line = line;
			t.word = false;
			t.text = quote == '"' ? "\"\"" : "''";
			while( *c != '\0' && *c != quote && *c != '\n' )
			{
				if( *c == '\\' && c[1] != '\0' )
				{
					c++;
				}
				c++;
			}
			if( *c == quote )
			{
				c++;
			}
			continue;
		}
		if( IsWordChar( ( unsigned char )*c ) )
		{
			token_t& t = out.Alloc();
			t.line = line;
			t.word = true;
			while( IsWordChar( ( unsigned char )*c ) )
			{
				t.text += *c++;
			}
			continue;
		}
		if( c[0] == ':' && c[1] == ':' )
		{
			token_t& t = out.Alloc();
			t.line = line;
			t.word = false;
			t.text = "::";
			c += 2;
			continue;
		}
		if( !IsSpace( *c ) && *c != '\r' )
		{
			token_t& t = out.Alloc();
			t.line = line;
			t.word = false;
			t.text.Clear();
			t.text += *c;
		}
		c++;
	}
}

void Outline( const char* text, idList<outline_t>& out )
{
	idList<token_t> tokens;
	Tokenize( text, tokens );
	idStrList objects;					// names of script objects, which are types too
	idList<int> scopes;					// brace depth each namespace or object opened at
	int depth = 0;
	const int count = tokens.Num();
	for( int i = 0; i < count; i++ )
	{
		const token_t& t = tokens[i];
		if( t.text == "{" )
		{
			depth++;
			continue;
		}
		if( t.text == "}" )
		{
			depth = Max( 0, depth - 1 );
			while( scopes.Num() > 0 && scopes[scopes.Num() - 1] >= depth )
			{
				scopes.RemoveIndex( scopes.Num() - 1 );
			}
			continue;
		}
		// only names at a namespace's or object's own level
		if( depth != scopes.Num() || !t.word )
		{
			continue;
		}
		if( ( t.text == "namespace" || t.text == "object" ) && i + 1 < count && tokens[i + 1].word )
		{
			outline_t& o = out.Alloc();
			o.name = tokens[i + 1].text;
			o.kind = t.text;
			o.line = t.line;
			o.depth = scopes.Num();
			if( t.text == "object" )
			{
				objects.Append( o.name );
			}
			int j = i + 2;
			while( j < count && tokens[j].text != "{" && tokens[j].text != ";" )
			{
				j++;
			}
			if( j < count && tokens[j].text == "{" )
			{
				depth++;
				scopes.Append( depth - 1 );
			}
			i = j;
			continue;
		}
		if( t.text == "scriptEvent" )
		{
			while( i < count && tokens[i].text != ";" )
			{
				i++;
			}
			continue;
		}
		const bool virt = t.text == "virtual";
		const int typeAt = virt ? i + 1 : i;
		if( typeAt >= count || !( IsType( tokens[typeAt].text ) || objects.FindIndex( tokens[typeAt].text ) >= 0 ) )
		{
			continue;
		}
		// a name, maybe Owner::name
		int j = typeAt + 1;
		if( j >= count || !tokens[j].word )
		{
			continue;
		}
		idStr name = tokens[j].text;
		j++;
		while( j + 1 < count && tokens[j].text == "::" && tokens[j + 1].word )
		{
			name += "::" + tokens[j + 1].text;
			j += 2;
		}
		if( j < count && tokens[j].text == "(" )
		{
			idStr signature = tokens[typeAt].text + " " + name + "(";
			int parens = 0;
			int k = j;
			for( ; k < count; k++ )
			{
				if( tokens[k].text == "(" )
				{
					parens++;
					if( parens == 1 )
					{
						continue;
					}
				}
				else if( tokens[k].text == ")" )
				{
					parens--;
					if( parens == 0 )
					{
						break;
					}
				}
				if( tokens[k].text == "," )
				{
					signature += ",";
				}
				else
				{
					signature += " " + tokens[k].text;
				}
			}
			signature += " )";
			const bool body = k + 1 < count && tokens[k + 1].text == "{";
			outline_t& o = out.Alloc();
			o.name = name;
			o.kind = "function";
			o.signature = signature;
			o.line = t.line;
			o.depth = scopes.Num();
			if( !body )
			{
				// a prototype: its body comes later
				o.kind = "prototype";
			}
			// skip the body
			i = k;
			if( body )
			{
				int braces = 0;
				for( int b = k + 1; b < count; b++ )
				{
					if( tokens[b].text == "{" )
					{
						braces++;
					}
					else if( tokens[b].text == "}" )
					{
						braces--;
						if( braces == 0 )
						{
							i = b;
							break;
						}
					}
					i = b;
				}
			}
			continue;
		}
		// a global
		outline_t& o = out.Alloc();
		o.name = name;
		o.kind = "variable";
		o.signature = tokens[typeAt].text + " " + name;
		o.line = t.line;
		o.depth = scopes.Num();
		while( j < count && tokens[j].text != ";" && tokens[j].text != "{" )
		{
			j++;
		}
		i = j;
	}
}

void Outline( const view_t& view, idList<outline_t>& out )
{
	Outline( GetText( view ).c_str(), out );
}

bool Follow( view_t& view, const pos_t& at )
{
	const pos_t p = Clamp( view, at );
	const idStr& text = view.lines[p.line];
	// #include "script/file.script"
	const int indent = Indentation( text );
	if( idStr::Cmpn( text.c_str() + indent, "#include", 8 ) == 0 )
	{
		const int open = text.Find( '"' );
		const int close = open >= 0 ? text.Find( '"', open + 1 ) : -1;
		if( close > open + 1 )
		{
			view.followFile = text.Mid( open + 1, close - open - 1 );
			return true;
		}
		return false;
	}
	pos_t a, b;
	WordAt( view, p, a, b );
	if( b.col <= a.col || !IsWordChar( CharAt( view, a ) ) )
	{
		return false;
	}
	const idStr word = text.Mid( a.col, b.col - a.col );
	// $thing, or sys.getEntity( "thing" )
	if( a.col > 0 && text[a.col - 1] == '$' )
	{
		view.followThing = word;
		return true;
	}
	if( a.col > 0 && text[a.col - 1] == '"' && text.Find( "getEntity" ) >= 0 )
	{
		view.followThing = word;
		return true;
	}
	// a function or global in the file: its definition (a prototype only when there's no body)
	idList<outline_t> outline;
	Outline( view, outline );
	int best = -1;
	for( int i = 0; i < outline.Num(); i++ )
	{
		const outline_t& o = outline[i];
		const int colons = o.name.Find( "::" );
		const char* last = o.name.c_str();
		for( int c = o.name.Length() - 2; c >= 0 && colons >= 0; c-- )
		{
			if( o.name[c] == ':' && o.name[c + 1] == ':' )
			{
				last = o.name.c_str() + c + 2;
				break;
			}
		}
		if( idStr::Cmp( last, word ) != 0 || o.kind == "namespace" )
		{
			continue;
		}
		if( best < 0 || ( outline[best].kind == "prototype" && o.kind != "prototype" ) )
		{
			best = i;
		}
	}
	if( best < 0 || outline[best].line == p.line )
	{
		return false;
	}
	GoTo( view, outline[best].line, Max( 0, view.lines[outline[best].line].Find( word ) ) );
	return true;
}

/*
===============================================================================

	Colours

===============================================================================
*/

enum colour_t
{
	C_TEXT,
	C_KEYWORD,
	C_TYPE,
	C_STRING,
	C_NUMBER,
	C_COMMENT,
	C_EVENT,
	C_THING,
	C_PREPROCESSOR,
	C_FUNCTION,
	C_PUNCT,
	C_COUNT
};

static ImU32 Colour( colour_t c )
{
	switch( c )
	{
		case C_KEYWORD:
			return IM_COL32( 198, 146, 234, 255 );		// soft violet
		case C_TYPE:
			return IM_COL32( 94, 200, 214, 255 );		// teal
		case C_STRING:
			return IM_COL32( 232, 176, 112, 255 );		// warm sand
		case C_NUMBER:
			return IM_COL32( 176, 214, 128, 255 );		// light green
		case C_COMMENT:
			return IM_COL32( 112, 128, 120, 255 );		// grey-green
		case C_EVENT:
			return IM_COL32( 120, 170, 250, 255 );		// blue
		case C_THING:
			return UI::AccentU32();						// the level's things in the accent
		case C_PREPROCESSOR:
			return IM_COL32( 230, 128, 168, 255 );		// pink
		case C_FUNCTION:
			return IM_COL32( 236, 220, 150, 255 );		// pale yellow
		case C_PUNCT:
			return IM_COL32( 170, 178, 190, 255 );
		default:
			return IM_COL32( 220, 224, 230, 255 );
	}
}

struct span_t
{
	int			from;
	int			to;
	colour_t	colour;
};

static void UpdateStates( view_t& view )
{
	if( !view.statesStale && view.blockState.Num() == view.lines.Num() )
	{
		return;
	}
	view.blockState.SetNum( view.lines.Num() );
	bool inside = false;
	for( int line = 0; line < view.lines.Num(); line++ )
	{
		view.blockState[line] = inside ? 1 : 0;
		const idStr& text = view.lines[line];
		bool inString = false;
		for( int i = 0; i < text.Length(); i++ )
		{
			if( inside )
			{
				if( text[i] == '*' && i + 1 < text.Length() && text[i + 1] == '/' )
				{
					inside = false;
					i++;
				}
				continue;
			}
			if( inString )
			{
				if( text[i] == '\\' )
				{
					i++;
				}
				else if( text[i] == '"' )
				{
					inString = false;
				}
				continue;
			}
			if( text[i] == '"' )
			{
				inString = true;
			}
			else if( text[i] == '/' && i + 1 < text.Length() && text[i + 1] == '/' )
			{
				break;
			}
			else if( text[i] == '/' && i + 1 < text.Length() && text[i + 1] == '*' )
			{
				inside = true;
				i++;
			}
		}
	}
	view.statesStale = false;
}

static const word_t* FindWord( const view_t& view, const char* word, bool event )
{
	for( int i = 0; i < view.words.Num(); i++ )
	{
		const word_t& w = view.words[i];
		if( ( w.kind == WORD_EVENT ) != event )
		{
			continue;
		}
		if( w.word.Cmp( word ) == 0 )
		{
			return &w;
		}
	}
	return NULL;
}

static void Colourize( const view_t& view, int line, idList<span_t>& spans )
{
	spans.Clear();
	const idStr& text = view.lines[line];
	bool inside = line < view.blockState.Num() && view.blockState[line] != 0;
	int i = 0;
	const int length = text.Length();
	const int first = Indentation( text );
	auto add = [&]( int from, int to, colour_t colour )
	{
		span_t& s = spans.Alloc();
		s.from = from;
		s.to = to;
		s.colour = colour;
	};
	while( i < length )
	{
		if( inside )
		{
			const int start = i;
			while( i < length && !( text[i] == '*' && i + 1 < length && text[i + 1] == '/' ) )
			{
				i++;
			}
			if( i < length )
			{
				i += 2;
				inside = false;
			}
			add( start, i, C_COMMENT );
			continue;
		}
		const int c = ( unsigned char )text[i];
		if( c == '/' && i + 1 < length && text[i + 1] == '/' )
		{
			add( i, length, C_COMMENT );
			break;
		}
		if( c == '/' && i + 1 < length && text[i + 1] == '*' )
		{
			inside = true;
			const int start = i;
			i += 2;
			while( i < length && !( text[i] == '*' && i + 1 < length && text[i + 1] == '/' ) )
			{
				i++;
			}
			if( i < length )
			{
				i += 2;
				inside = false;
			}
			add( start, i, C_COMMENT );
			continue;
		}
		if( c == '#' && i == first )
		{
			int end = i + 1;
			while( end < length && IsWordChar( ( unsigned char )text[end] ) )
			{
				end++;
			}
			add( i, end, C_PREPROCESSOR );
			i = end;
			continue;
		}
		if( c == '"' || c == '\'' )
		{
			const int start = i++;
			while( i < length && text[i] != c )
			{
				if( text[i] == '\\' )
				{
					i++;
				}
				i++;
			}
			i = Min( length, i + 1 );
			add( start, i, C_STRING );
			continue;
		}
		if( ( c >= '0' && c <= '9' ) || ( c == '.' && i + 1 < length && text[i + 1] >= '0' && text[i + 1] <= '9' ) )
		{
			const int start = i;
			while( i < length && ( IsWordChar( ( unsigned char )text[i] ) || text[i] == '.' ) )
			{
				i++;
			}
			add( start, i, C_NUMBER );
			continue;
		}
		if( c == '$' )
		{
			const int start = i++;
			while( i < length && ( IsWordChar( ( unsigned char )text[i] ) ) )
			{
				i++;
			}
			add( start, i, C_THING );
			continue;
		}
		if( IsWordChar( c ) )
		{
			const int start = i;
			while( i < length && IsWordChar( ( unsigned char )text[i] ) )
			{
				i++;
			}
			const idStr word = text.Mid( start, i - start );
			const bool afterDot = start > 0 && text[start - 1] == '.';
			int next = i;
			while( next < length && IsSpace( text[next] ) )
			{
				next++;
			}
			const bool call = next < length && text[next] == '(';
			colour_t colour = C_TEXT;
			if( IsKeyword( word ) )
			{
				colour = C_KEYWORD;
			}
			else if( IsType( word ) )
			{
				colour = C_TYPE;
			}
			else if( afterDot && call )
			{
				colour = C_EVENT;
			}
			else if( call )
			{
				colour = FindWord( view, word, true ) != NULL ? C_EVENT : C_FUNCTION;
			}
			add( start, i, colour );
			continue;
		}
		const int start = i;
		while( i < length && !IsWordChar( ( unsigned char )text[i] ) && text[i] != '"' && text[i] != '\'' && text[i] != '$' && text[i] != '/' && text[i] != '#' && !( text[i] >= '0' && text[i] <= '9' ) )
		{
			i++;
		}
		if( i == start )
		{
			i++;
		}
		add( start, i, C_PUNCT );
	}
}

/*
===============================================================================

	Completion

===============================================================================
*/

static int WordStart( const view_t& view )
{
	const idStr& text = view.lines[view.cursor.line];
	int start = view.cursor.col;
	while( start > 0 && IsWordChar( ( unsigned char )text[start - 1] ) )
	{
		start--;
	}
	return start;
}

static void GatherCompletion( view_t& view )
{
	view.completeAll.Clear();
	view.completeShown.Clear();
	const idStr& text = view.lines[view.cursor.line];
	const int start = WordStart( view );
	const idStr prefix = text.Mid( start, view.cursor.col - start );
	const bool afterDot = start > 0 && text[start - 1] == '.';
	const bool afterDollar = start > 0 && text[start - 1] == '$';
	// inside sys.getEntity( "..." ): the level's things
	bool inQuotes = false;
	for( int i = 0; i < start; i++ )
	{
		if( text[i] == '"' )
		{
			inQuotes = !inQuotes;
		}
	}
	if( inQuotes && !( start >= 1 && text[start - 1] == '"' ) )
	{
		return;
	}
	if( inQuotes || afterDollar )
	{
		for( int i = 0; i < view.words.Num(); i++ )
		{
			if( view.words[i].kind == WORD_THING )
			{
				view.completeAll.Append( view.words[i] );
			}
		}
	}
	else if( afterDot )
	{
		for( int i = 0; i < view.words.Num(); i++ )
		{
			if( view.words[i].kind == WORD_EVENT )
			{
				view.completeAll.Append( view.words[i] );
			}
		}
	}
	else
	{
		Keywords( view.completeAll );
		idList<outline_t> outline;
		Outline( view, outline );
		for( int i = 0; i < outline.Num(); i++ )
		{
			if( outline[i].kind == "namespace" || outline[i].kind == "object" )
			{
				continue;
			}
			word_t& w = view.completeAll.Alloc();
			const int colons = outline[i].name.Find( "::" );
			w.word = colons >= 0 ? outline[i].name.c_str() + colons + 2 : outline[i].name.c_str();
			w.kind = outline[i].kind == "variable" ? WORD_VARIABLE : WORD_FUNCTION;
			w.detail = outline[i].signature;
		}
		for( int i = 0; i < view.words.Num(); i++ )
		{
			if( view.words[i].kind != WORD_EVENT && view.words[i].kind != WORD_THING )
			{
				view.completeAll.Append( view.words[i] );
			}
		}
	}
	// what starts with the typed letters first, then what has them inside
	for( int pass = 0; pass < 2; pass++ )
	{
		for( int i = 0; i < view.completeAll.Num(); i++ )
		{
			const idStr& w = view.completeAll[i].word;
			if( w.Icmp( prefix ) == 0 && prefix.Length() > 0 && pass == 0 )
			{
				// already typed in full: still listed, for its help
			}
			const bool starts = w.Icmpn( prefix, prefix.Length() ) == 0;
			const bool has = !starts && prefix.Length() > 1 && w.FindText( w.c_str(), prefix, false ) >= 0;
			if( ( pass == 0 && starts ) || ( pass == 1 && has ) )
			{
				// one of each word
				bool seen = false;
				for( int j = 0; j < view.completeShown.Num() && !seen; j++ )
				{
					seen = view.completeAll[view.completeShown[j]].word.Cmp( w ) == 0;
				}
				if( !seen )
				{
					view.completeShown.Append( i );
				}
			}
		}
	}
	view.completeIndex = idMath::ClampInt( 0, Max( 0, view.completeShown.Num() - 1 ), view.completeIndex );
}

static void AcceptCompletion( view_t& view )
{
	if( view.completeIndex < 0 || view.completeIndex >= view.completeShown.Num() )
	{
		view.completing = false;
		return;
	}
	const word_t& w = view.completeAll[view.completeShown[view.completeIndex]];
	BeginEdit( view );
	pos_t from = view.cursor;
	from.col = WordStart( view );
	DeleteRange( view, from, view.cursor );
	view.cursor = InsertAt( view, from, w.word );
	// an event or function gets its brackets
	if( ( w.kind == WORD_EVENT || w.kind == WORD_FUNCTION ) && CharAt( view, view.cursor ) != '(' )
	{
		const bool takes = w.detail.Find( "()" ) < 0 && w.detail.Find( "( )" ) < 0;
		view.cursor = InsertAt( view, view.cursor, takes ? "( " : "()" );
		if( takes )
		{
			InsertAt( view, view.cursor, " )" );
		}
	}
	view.anchor = view.cursor;
	view.completing = false;
}

static const char* WordKindName( wordKind_t kind )
{
	switch( kind )
	{
		case WORD_EVENT:
			return "event";
		case WORD_FUNCTION:
			return "function";
		case WORD_VARIABLE:
			return "variable";
		case WORD_THING:
			return "thing";
		case WORD_KEYWORD:
			return "keyword";
		case WORD_TYPE:
			return "type";
	}
	return "";
}

static ImU32 WordKindColour( wordKind_t kind )
{
	switch( kind )
	{
		case WORD_EVENT:
			return Colour( C_EVENT );
		case WORD_FUNCTION:
			return Colour( C_FUNCTION );
		case WORD_THING:
			return Colour( C_THING );
		case WORD_KEYWORD:
			return Colour( C_KEYWORD );
		case WORD_TYPE:
			return Colour( C_TYPE );
		default:
			return Colour( C_TEXT );
	}
}

/*
===============================================================================

	Keys

===============================================================================
*/

static bool Pressed( ImGuiKey key, bool repeat = true )
{
	return ImGui::IsKeyPressed( key, repeat );
}

static void MoveTo( view_t& view, pos_t p, bool select, bool keepX = false )
{
	view.cursor = Clamp( view, p );
	if( !select )
	{
		view.anchor = view.cursor;
	}
	if( !keepX )
	{
		view.preferredX = -1.0f;
	}
	view.scrollToCursor = true;
}

static void UpDown( view_t& view, int by, bool select )
{
	const idStr& from = view.lines[view.cursor.line];
	if( view.preferredX < 0.0f )
	{
		view.preferredX = ( float )VisualCol( from, view.cursor.col );
	}
	pos_t p = view.cursor;
	p.line = idMath::ClampInt( 0, view.lines.Num() - 1, p.line + by );
	if( p.line == view.cursor.line && by != 0 )
	{
		p.col = by < 0 ? 0 : LineLength( view, p.line );
	}
	else
	{
		p.col = ColFromVisual( view.lines[p.line], view.preferredX );
	}
	MoveTo( view, p, select, true );
}

static void HandleKeys( view_t& view, int pageLines )
{
	ImGuiIO& io = ImGui::GetIO();
	const bool ctrl = io.KeyCtrl;
	const bool shift = io.KeyShift;
	const bool alt = io.KeyAlt;
	const bool edit = !view.readOnly;

	// completion takes the keys it needs first
	if( view.completing )
	{
		if( Pressed( ImGuiKey_Escape, false ) )
		{
			view.completing = false;
			return;
		}
		if( view.completeShown.Num() > 0 )
		{
			if( Pressed( ImGuiKey_DownArrow ) )
			{
				view.completeIndex = ( view.completeIndex + 1 ) % view.completeShown.Num();
				return;
			}
			if( Pressed( ImGuiKey_UpArrow ) )
			{
				view.completeIndex = ( view.completeIndex + view.completeShown.Num() - 1 ) % view.completeShown.Num();
				return;
			}
			if( Pressed( ImGuiKey_PageDown ) )
			{
				view.completeIndex = Min( view.completeShown.Num() - 1, view.completeIndex + 8 );
				return;
			}
			if( Pressed( ImGuiKey_PageUp ) )
			{
				view.completeIndex = Max( 0, view.completeIndex - 8 );
				return;
			}
			if( Pressed( ImGuiKey_Enter, false ) || Pressed( ImGuiKey_KeypadEnter, false ) || Pressed( ImGuiKey_Tab, false ) )
			{
				AcceptCompletion( view );
				return;
			}
		}
	}

	if( ctrl && !alt )
	{
		if( Pressed( ImGuiKey_A, false ) )
		{
			SelectAll( view );
			return;
		}
		if( Pressed( ImGuiKey_C, false ) || Pressed( ImGuiKey_Insert, false ) )
		{
			// nothing selected: the whole line
			const idStr text = HasSelection( view ) ? Selected( view ) : view.lines[view.cursor.line] + "\n";
			ImGui::SetClipboardText( text.c_str() );
			return;
		}
		if( Pressed( ImGuiKey_X, false ) && edit )
		{
			if( HasSelection( view ) )
			{
				ImGui::SetClipboardText( Selected( view ).c_str() );
				BeginEdit( view );
				DeleteSelection( view );
			}
			else
			{
				ImGui::SetClipboardText( ( view.lines[view.cursor.line] + "\n" ).c_str() );
				DeleteLines( view );
			}
			return;
		}
		if( Pressed( ImGuiKey_V, false ) && edit )
		{
			const char* clip = ImGui::GetClipboardText();
			if( clip != NULL && clip[0] != '\0' )
			{
				Insert( view, clip );
			}
			return;
		}
		if( Pressed( ImGuiKey_Z, false ) )
		{
			if( shift )
			{
				Redo( view );
			}
			else
			{
				Undo( view );
			}
			return;
		}
		if( Pressed( ImGuiKey_Y, false ) )
		{
			Redo( view );
			return;
		}
		if( Pressed( ImGuiKey_F, false ) || ( Pressed( ImGuiKey_H, false ) && edit ) )
		{
			view.findOpen = true;
			view.replaceOpen = ImGui::IsKeyDown( ImGuiKey_H );
			view.findFocus = true;
			if( HasSelection( view ) && view.cursor.line == view.anchor.line )
			{
				idStr::Copynz( view.find, Selected( view ), sizeof( view.find ) );
			}
			return;
		}
		if( Pressed( ImGuiKey_G, false ) )
		{
			view.gotoOpen = true;
			view.gotoLine[0] = '\0';
			return;
		}
		if( Pressed( ImGuiKey_Slash, false ) && edit )
		{
			ToggleComment( view );
			return;
		}
		if( Pressed( ImGuiKey_D, false ) && edit )
		{
			DuplicateLines( view );
			return;
		}
		if( shift && Pressed( ImGuiKey_K, false ) && edit )
		{
			DeleteLines( view );
			return;
		}
		if( Pressed( ImGuiKey_Space, false ) )
		{
			view.completing = true;
			view.completeIndex = 0;
			GatherCompletion( view );
			return;
		}
		if( Pressed( ImGuiKey_LeftBracket, false ) && edit )
		{
			Indent( view, true );
			return;
		}
		if( Pressed( ImGuiKey_RightBracket, false ) && edit )
		{
			Indent( view, false );
			return;
		}
	}
	if( Pressed( ImGuiKey_F12, false ) )
	{
		Follow( view, view.cursor );
		return;
	}
	if( view.breakpoints && Pressed( ImGuiKey_F9, false ) )
	{
		view.toggleBreak = view.cursor.line;
		return;
	}
	if( Pressed( ImGuiKey_F3 ) )
	{
		FindNext( view, view.find, view.matchCase, view.wholeWord, shift );
		return;
	}
	if( Pressed( ImGuiKey_Escape, false ) )
	{
		view.findOpen = false;
		view.gotoOpen = false;
		view.anchor = view.cursor;
		return;
	}

	if( alt && !ctrl && edit )
	{
		if( Pressed( ImGuiKey_UpArrow ) )
		{
			MoveLines( view, -1 );
			return;
		}
		if( Pressed( ImGuiKey_DownArrow ) )
		{
			MoveLines( view, 1 );
			return;
		}
	}

	// moving
	if( Pressed( ImGuiKey_LeftArrow ) )
	{
		view.completing = false;
		if( HasSelection( view ) && !shift )
		{
			MoveTo( view, SelStart( view ), false );
		}
		else
		{
			MoveTo( view, ctrl ? WordLeft( view, view.cursor ) : Left( view, view.cursor ), shift );
		}
		return;
	}
	if( Pressed( ImGuiKey_RightArrow ) )
	{
		view.completing = false;
		if( HasSelection( view ) && !shift )
		{
			MoveTo( view, SelEnd( view ), false );
		}
		else
		{
			MoveTo( view, ctrl ? WordRight( view, view.cursor ) : Right( view, view.cursor ), shift );
		}
		return;
	}
	if( Pressed( ImGuiKey_UpArrow ) && !alt )
	{
		UpDown( view, -1, shift );
		return;
	}
	if( Pressed( ImGuiKey_DownArrow ) && !alt )
	{
		UpDown( view, 1, shift );
		return;
	}
	if( Pressed( ImGuiKey_PageUp ) )
	{
		UpDown( view, -pageLines, shift );
		return;
	}
	if( Pressed( ImGuiKey_PageDown ) )
	{
		UpDown( view, pageLines, shift );
		return;
	}
	if( Pressed( ImGuiKey_Home ) )
	{
		pos_t p = view.cursor;
		if( ctrl )
		{
			p = pos_t();
		}
		else
		{
			// the first non-space, then the line's very start
			const int indent = Indentation( view.lines[p.line] );
			p.col = p.col == indent ? 0 : indent;
		}
		MoveTo( view, p, shift );
		return;
	}
	if( Pressed( ImGuiKey_End ) )
	{
		pos_t p = view.cursor;
		if( ctrl )
		{
			p.line = view.lines.Num() - 1;
		}
		p.col = LineLength( view, p.line );
		MoveTo( view, p, shift );
		return;
	}

	if( !edit )
	{
		return;
	}

	// changing
	if( Pressed( ImGuiKey_Backspace ) )
	{
		Backspace( view, ctrl );
		if( view.completing )
		{
			GatherCompletion( view );
		}
		return;
	}
	if( Pressed( ImGuiKey_Delete ) )
	{
		view.completing = false;
		DeleteForward( view, ctrl );
		return;
	}
	if( Pressed( ImGuiKey_Enter ) || Pressed( ImGuiKey_KeypadEnter ) )
	{
		view.completing = false;
		NewLine( view );
		return;
	}
	if( Pressed( ImGuiKey_Tab ) )
	{
		const bool lines = HasSelection( view ) && view.cursor.line != view.anchor.line;
		if( shift || lines )
		{
			Indent( view, shift );
		}
		else
		{
			TypeChar( view, '\t' );
		}
		return;
	}

	// typing
	if( ( !ctrl || alt ) && io.InputQueueCharacters.Size > 0 )
	{
		for( int i = 0; i < io.InputQueueCharacters.Size; i++ )
		{
			const ImWchar c = io.InputQueueCharacters[i];
			if( c < 32 || c == 127 || c > 255 )
			{
				continue;
			}
			TypeChar( view, c );
			// letters keep the list going; '.' and '$' start one
			if( c == '.' || c == '$' || ( c == '"' && view.cursor.col >= 2 ) )
			{
				view.completing = c != '"' || view.lines[view.cursor.line].Find( "getEntity" ) >= 0;
				view.completeIndex = 0;
			}
			else if( !IsWordChar( c ) )
			{
				view.completing = false;
			}
			else if( !view.completing && WordStart( view ) == view.cursor.col - 2 )
			{
				// two letters of a word: offer what it could be
				view.completing = true;
				view.completeIndex = 0;
			}
		}
		io.InputQueueCharacters.resize( 0 );
		if( view.completing )
		{
			GatherCompletion( view );
			if( view.completeShown.Num() == 0 )
			{
				view.completing = false;
			}
		}
	}
}

/*
===============================================================================

	Brackets

===============================================================================
*/

static bool MatchBracket( const view_t& view, pos_t at, pos_t& match )
{
	const char* open = "([{";
	const char* close = ")]}";
	const int c = CharAt( view, at );
	const int o = idStr::FindChar( open, ( char )c );
	const int k = idStr::FindChar( close, ( char )c );
	if( c == '\n' || ( o < 0 && k < 0 ) )
	{
		return false;
	}
	const bool forward = o >= 0;
	const char mine = ( char )c;
	const char other = forward ? close[o] : open[k];
	int depth = 0;
	pos_t p = at;
	// stops at a few thousand lines' worth
	for( int steps = 0; steps < 200000; steps++ )
	{
		const int ch = CharAt( view, p );
		if( ch == mine )
		{
			depth++;
		}
		else if( ch == other )
		{
			depth--;
			if( depth == 0 )
			{
				match = p;
				return true;
			}
		}
		const pos_t next = forward ? Right( view, p ) : Left( view, p );
		if( next == p )
		{
			break;
		}
		p = next;
	}
	return false;
}

/*
===============================================================================

	Drawing

===============================================================================
*/

static void DrawFindBar( view_t& view )
{
	if( view.gotoOpen )
	{
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted( "Go to line" );
		ImGui::SameLine();
		ImGui::SetNextItemWidth( 80.0f );
		if( !ImGui::IsAnyItemActive() )
		{
			ImGui::SetKeyboardFocusHere();
		}
		if( ImGui::InputText( "##goto", view.gotoLine, sizeof( view.gotoLine ), ImGuiInputTextFlags_CharsDecimal | ImGuiInputTextFlags_EnterReturnsTrue ) )
		{
			GoTo( view, atoi( view.gotoLine ) - 1 );
			view.gotoOpen = false;
		}
		ImGui::SameLine();
		ImGui::TextDisabled( "of %d", view.lines.Num() );
		ImGui::SameLine();
		if( UI::IconButton( "goto_close", ICON_CLOSE, "Close (Escape)" ) )
		{
			view.gotoOpen = false;
			view.wantFocus = true;
		}
	}
	if( !view.findOpen )
	{
		return;
	}
	const float width = Max( 120.0f, ImGui::GetContentRegionAvail().x * 0.35f );
	ImGui::SetNextItemWidth( width );
	if( view.findFocus )
	{
		ImGui::SetKeyboardFocusHere();
		view.findFocus = false;
	}
	const bool enter = ImGui::InputTextWithHint( "##find", "Find", view.find, sizeof( view.find ), ImGuiInputTextFlags_EnterReturnsTrue );
	if( enter )
	{
		FindNext( view, view.find, view.matchCase, view.wholeWord, ImGui::GetIO().KeyShift );
		ImGui::SetKeyboardFocusHere( -1 );
	}
	if( ImGui::IsItemActive() && ImGui::IsKeyPressed( ImGuiKey_Escape, false ) )
	{
		view.findOpen = false;
		view.wantFocus = true;
	}
	ImGui::SameLine();
	if( UI::IconButton( "find_prev", ICON_CHEVRON_DOWN, "Find the one before (Shift+F3)" ) )
	{
		FindNext( view, view.find, view.matchCase, view.wholeWord, true );
	}
	ImGui::SameLine();
	if( UI::IconButton( "find_next", ICON_CHEVRON_RIGHT, "Find the next (F3)" ) )
	{
		FindNext( view, view.find, view.matchCase, view.wholeWord );
	}
	ImGui::SameLine();
	ImGui::Checkbox( "Aa", &view.matchCase );
	if( ImGui::IsItemHovered() )
	{
		ImGui::SetTooltip( "Match capitals" );
	}
	ImGui::SameLine();
	ImGui::Checkbox( "Whole word", &view.wholeWord );
	// how many there are
	int count = 0;
	if( view.find[0] != '\0' )
	{
		for( int line = 0; line < view.lines.Num(); line++ )
		{
			int at = FindIn( view.lines[line], view.find, 0, view.matchCase, view.wholeWord );
			while( at >= 0 )
			{
				count++;
				at = FindIn( view.lines[line], view.find, at + 1, view.matchCase, view.wholeWord );
			}
		}
		ImGui::SameLine();
		ImGui::TextDisabled( count == 1 ? "1 found" : "%d found", count );
	}
	ImGui::SameLine();
	if( UI::IconButton( "find_close", ICON_CLOSE, "Close (Escape)" ) )
	{
		view.findOpen = false;
		view.wantFocus = true;
	}
	if( view.replaceOpen && !view.readOnly )
	{
		ImGui::SetNextItemWidth( width );
		const bool go = ImGui::InputTextWithHint( "##replace", "Replace with", view.replace, sizeof( view.replace ), ImGuiInputTextFlags_EnterReturnsTrue );
		ImGui::SameLine();
		if( ImGui::Button( "Replace" ) || go )
		{
			ReplaceOne( view );
		}
		ImGui::SameLine();
		if( ImGui::Button( "Replace all" ) )
		{
			const int replaced = ReplaceAll( view, view.find, view.replace, view.matchCase, view.wholeWord );
			common->Printf( "script: replaced %d\n", replaced );
		}
	}
}

static const word_t* HelpFor( const view_t& view, const idStr& word, bool afterDot )
{
	const word_t* found = FindWord( view, word, true );
	if( found != NULL && ( afterDot || found->kind == WORD_EVENT ) )
	{
		return found;
	}
	for( int i = 0; i < view.words.Num(); i++ )
	{
		if( view.words[i].word.Cmp( word ) == 0 )
		{
			return &view.words[i];
		}
	}
	return found;
}

bool Draw( view_t& view, const char* id, const ImVec2& size )
{
	if( view.lines.Num() == 0 )
	{
		view.lines.Append( "" );
	}
	const int revisionBefore = view.revision;

	ImGui::PushID( id );
	DrawFindBar( view );

	ImFont* font = UI::Font( UI::FONT_CODE );
	ImGui::PushFont( font );
	const float charW = font->CalcTextSizeA( font->FontSize, FLT_MAX, 0.0f, "M" ).x;
	const float lineH = idMath::Ceil( font->FontSize * 1.25f );
	int digits = 1;
	for( int n = view.lines.Num(); n >= 10; n /= 10 )
	{
		digits++;
	}
	const float markW = charW * 2.0f;
	const float gutterW = markW + charW * ( digits + 2 );

	UpdateStates( view );

	// the widest line, for the scroll bar
	int widest = 0;
	for( int i = 0; i < view.lines.Num(); i++ )
	{
		widest = Max( widest, VisualCol( view.lines[i], view.lines[i].Length() ) );
	}

	ImGui::PushStyleColor( ImGuiCol_ChildBg, IM_COL32( 22, 25, 30, 255 ) );
	ImGui::PushStyleVar( ImGuiStyleVar_WindowPadding, ImVec2( 0, 0 ) );
	const bool open = ImGui::BeginChild( "##code", size, true, ImGuiWindowFlags_HorizontalScrollbar | ImGuiWindowFlags_NoNavInputs | ImGuiWindowFlags_NoMove );
	ImGui::PopStyleVar();
	if( !open )
	{
		ImGui::EndChild();
		ImGui::PopStyleColor();
		ImGui::PopFont();
		ImGui::PopID();
		return false;
	}
	if( view.wantFocus )
	{
		ImGui::SetWindowFocus();
		view.wantFocus = false;
	}
	view.focused = ImGui::IsWindowFocused();

	ImGuiWindow* window = ImGui::GetCurrentWindow();
	const ImVec2 origin = window->DC.CursorStartPos;		// content's top-left, scrolled
	const ImVec2 winPos = ImGui::GetWindowPos();
	const ImVec2 winSize = ImGui::GetWindowSize();
	const float scrollY = ImGui::GetScrollY();
	const float scrollX = ImGui::GetScrollX();
	const int pageLines = Max( 1, ( int )( winSize.y / lineH ) - 1 );
	const float textX = origin.x + gutterW + charW * 0.5f;	// where column 0 is, scrolled
	ImGuiIO& io = ImGui::GetIO();

	if( view.focused )
	{
		ImGui::SetNextFrameWantCaptureKeyboard( true );
		HandleKeys( view, pageLines );
	}

	// the completion list's place, worked out where it's drawn; clicks on it aren't the text's
	static ImRect completeRect;
	const bool overCompletion = view.completing && completeRect.Contains( io.MousePos );

	// the mouse
	const bool hovered = ImGui::IsWindowHovered() && !overCompletion;
	auto posAt = [&]( const ImVec2& mouse ) -> pos_t
	{
		pos_t p;
		p.line = idMath::ClampInt( 0, view.lines.Num() - 1, ( int )( ( mouse.y - origin.y ) / lineH ) );
		p.col = ColFromVisual( view.lines[p.line], ( mouse.x - textX ) / charW );
		return p;
	};
	const bool inScrollbar = io.MousePos.x > winPos.x + winSize.x - ImGui::GetStyle().ScrollbarSize || io.MousePos.y > winPos.y + winSize.y - ImGui::GetStyle().ScrollbarSize;
	if( hovered && !inScrollbar && ImGui::IsMouseClicked( ImGuiMouseButton_Left ) )
	{
		const int now = Sys_Milliseconds();
		const pos_t p = posAt( io.MousePos );
		view.clicks = ( now - view.lastClickMs < 400 && p.line == view.dragOrigin.line ) ? view.clicks % 3 + 1 : 1;
		view.lastClickMs = now;
		view.completing = false;
		view.preferredX = -1.0f;
		const bool inGutter = io.MousePos.x < winPos.x + gutterW;
		if( inGutter && view.breakpoints && io.MousePos.x < winPos.x + markW && p.line < view.lines.Num() )
		{
			// the marks column: a breakpoint on or off, nothing selected
			view.toggleBreak = p.line;
			view.clicks = 0;
		}
		else if( inGutter )
		{
			view.clicks = 3;
		}
		if( view.clicks == 0 )
		{
		}
		else if( view.clicks == 1 )
		{
			if( io.KeyShift )
			{
				view.cursor = p;
			}
			else
			{
				view.cursor = view.anchor = p;
			}
			if( io.KeyCtrl && !inGutter )
			{
				Follow( view, p );
			}
		}
		else if( view.clicks == 2 )
		{
			WordAt( view, p, view.anchor, view.cursor );
		}
		else
		{
			view.anchor = p;
			view.anchor.col = 0;
			view.cursor = p;
			view.cursor.col = LineLength( view, p.line );
			if( p.line + 1 < view.lines.Num() )
			{
				view.cursor.line++;
				view.cursor.col = 0;
			}
		}
		view.dragOrigin = p;
		view.dragging = view.clicks;
	}
	if( view.dragging != 0 )
	{
		if( !ImGui::IsMouseDown( ImGuiMouseButton_Left ) )
		{
			view.dragging = 0;
		}
		else if( ImGui::IsMouseDragging( ImGuiMouseButton_Left, 2.0f ) )
		{
			const pos_t p = posAt( io.MousePos );
			if( view.dragging == 2 )
			{
				pos_t a, b, oa, ob;
				WordAt( view, p, a, b );
				WordAt( view, view.dragOrigin, oa, ob );
				view.anchor = p < view.dragOrigin ? ob : oa;
				view.cursor = p < view.dragOrigin ? a : b;
			}
			else if( view.dragging == 3 )
			{
				pos_t a = view.dragOrigin;
				a.col = 0;
				pos_t b = p;
				b.col = LineLength( view, p.line );
				view.anchor = p < view.dragOrigin ? pos_t{ view.dragOrigin.line, LineLength( view, view.dragOrigin.line ) } : a;
				view.cursor = p < view.dragOrigin ? pos_t{ p.line, 0 } : b;
			}
			else
			{
				view.cursor = p;
			}
			// past the edges: scroll
			if( io.MousePos.y < winPos.y )
			{
				ImGui::SetScrollY( Max( 0.0f, scrollY - lineH ) );
			}
			else if( io.MousePos.y > winPos.y + winSize.y )
			{
				ImGui::SetScrollY( scrollY + lineH );
			}
		}
	}

	ImDrawList* draw = ImGui::GetWindowDrawList();
	const int firstLine = Max( 0, ( int )( scrollY / lineH ) );
	const int lastLine = Min( view.lines.Num() - 1, ( int )( ( scrollY + winSize.y ) / lineH ) + 1 );
	const pos_t selA = SelStart( view );
	const pos_t selB = SelEnd( view );
	const bool selection = HasSelection( view );

	// matching brackets: at the cursor, or just before it
	pos_t bracketA, bracketB;
	bool brackets = false;
	if( !selection )
	{
		pos_t at = view.cursor;
		if( MatchBracket( view, at, bracketB ) )
		{
			bracketA = at;
			brackets = true;
		}
		else if( at.col > 0 )
		{
			at.col--;
			if( MatchBracket( view, at, bracketB ) )
			{
				bracketA = at;
				brackets = true;
			}
		}
	}

	// the word under the cursor shows elsewhere too
	idStr cursorWord;
	if( !selection )
	{
		pos_t a, b;
		WordAt( view, view.cursor, a, b );
		if( b.col > a.col && IsWordChar( CharAt( view, a ) ) )
		{
			cursorWord = view.lines[a.line].Mid( a.col, b.col - a.col );
		}
	}
	else if( selA.line == selB.line && selB.col - selA.col > 1 )
	{
		cursorWord = Selected( view );
	}

	idList<span_t> spans;
	for( int line = firstLine; line <= lastLine; line++ )
	{
		const idStr& text = view.lines[line];
		const float y = origin.y + line * lineH;

		// the cursor's line
		if( line == view.cursor.line && !selection )
		{
			draw->AddRectFilled( ImVec2( winPos.x, y ), ImVec2( winPos.x + winSize.x + scrollX, y + lineH ), IM_COL32( 255, 255, 255, view.focused ? 10 : 5 ) );
		}
		// marks colour the line
		for( int m = 0; m < view.marks.Num(); m++ )
		{
			const mark_t& mark = view.marks[m];
			if( mark.line != line )
			{
				continue;
			}
			ImU32 tint = 0;
			switch( mark.kind )
			{
				case MARK_ERROR:
					tint = IM_COL32( 220, 60, 60, 40 );
					break;
				case MARK_WARNING:
					tint = IM_COL32( 230, 190, 60, 30 );
					break;
				case MARK_CURRENT:
					tint = IM_COL32( 230, 190, 60, 55 );
					break;
				default:
					break;
			}
			if( tint != 0 )
			{
				draw->AddRectFilled( ImVec2( winPos.x, y ), ImVec2( winPos.x + winSize.x + scrollX, y + lineH ), tint );
			}
		}
		// the selection
		if( selection && line >= selA.line && line <= selB.line )
		{
			const int from = line == selA.line ? VisualCol( text, selA.col ) : 0;
			const int to = line == selB.line ? VisualCol( text, selB.col ) : VisualCol( text, text.Length() ) + 1;
			draw->AddRectFilled( ImVec2( textX + from * charW, y ), ImVec2( textX + to * charW, y + lineH ), UI::AccentU32( view.focused ? 0.35f : 0.2f ) );
		}
		// matches of what's being found, and of the word at the cursor
		const char* highlight = view.findOpen && view.find[0] != '\0' ? view.find : ( cursorWord.Length() > 1 ? cursorWord.c_str() : NULL );
		if( highlight != NULL )
		{
			const bool exact = view.findOpen ? view.matchCase : true;
			const bool whole = view.findOpen ? view.wholeWord : true;
			int at = FindIn( text, highlight, 0, exact, whole );
			while( at >= 0 )
			{
				const float x0 = textX + VisualCol( text, at ) * charW;
				const float x1 = textX + VisualCol( text, at + idStr::Length( highlight ) ) * charW;
				if( view.findOpen )
				{
					draw->AddRectFilled( ImVec2( x0, y ), ImVec2( x1, y + lineH ), IM_COL32( 230, 190, 60, 60 ) );
				}
				else
				{
					draw->AddRect( ImVec2( x0, y ), ImVec2( x1, y + lineH ), IM_COL32( 255, 255, 255, 40 ) );
				}
				at = FindIn( text, highlight, at + 1, exact, whole );
			}
		}
		// brackets
		if( brackets )
		{
			for( int b = 0; b < 2; b++ )
			{
				const pos_t& p = b == 0 ? bracketA : bracketB;
				if( p.line == line )
				{
					const float x = textX + VisualCol( text, p.col ) * charW;
					draw->AddRect( ImVec2( x, y ), ImVec2( x + charW, y + lineH ), UI::AccentU32( 0.8f ) );
				}
			}
		}
		// the text, coloured
		Colourize( view, line, spans );
		for( int s = 0; s < spans.Num(); s++ )
		{
			const span_t& span = spans[s];
			// tabs are drawn as space up to the next stop
			int from = span.from;
			while( from < span.to )
			{
				int to = from;
				while( to < span.to && text[to] != '\t' )
				{
					to++;
				}
				if( to > from )
				{
					const float x = textX + VisualCol( text, from ) * charW;
					draw->AddText( font, font->FontSize, ImVec2( x, y + ( lineH - font->FontSize ) * 0.5f ), Colour( span.colour ), text.c_str() + from, text.c_str() + to );
				}
				from = to < span.to ? to + 1 : to;
			}
		}
		// an error's wavy line under the line's text
		for( int m = 0; m < view.marks.Num(); m++ )
		{
			const mark_t& mark = view.marks[m];
			if( mark.line != line || ( mark.kind != MARK_ERROR && mark.kind != MARK_WARNING ) )
			{
				continue;
			}
			const float x0 = textX + VisualCol( text, Indentation( text ) ) * charW;
			const float x1 = Max( x0 + charW * 3.0f, textX + VisualCol( text, text.Length() ) * charW );
			const ImU32 colour = mark.kind == MARK_ERROR ? IM_COL32( 240, 90, 90, 255 ) : IM_COL32( 240, 200, 80, 255 );
			const float base = y + lineH - 2.0f;
			for( float x = x0; x < x1; x += 4.0f )
			{
				draw->AddLine( ImVec2( x, base ), ImVec2( x + 2.0f, base - 2.0f ), colour );
				draw->AddLine( ImVec2( x + 2.0f, base - 2.0f ), ImVec2( x + 4.0f, base ), colour );
			}
		}
	}

	// the cursor, blinking
	if( view.focused )
	{
		const float blink = ( float )fmod( ImGui::GetTime(), 1.0 );
		// solid while typing, then blinking
		if( blink < 0.6f || Sys_Milliseconds() - view.lastEditMs < 500 )
		{
			const float x = textX + VisualCol( view.lines[view.cursor.line], view.cursor.col ) * charW;
			const float y = origin.y + view.cursor.line * lineH;
			draw->AddRectFilled( ImVec2( x, y + 1.0f ), ImVec2( x + 2.0f, y + lineH - 1.0f ), UI::AccentU32() );
		}
	}

	// the gutter, over the text when it's scrolled sideways
	const ImVec2 clipMin = window->InnerClipRect.Min;
	const ImVec2 clipMax = window->InnerClipRect.Max;
	draw->PushClipRect( clipMin, clipMax, false );
	const float gutterX = winPos.x;
	draw->AddRectFilled( ImVec2( gutterX, clipMin.y ), ImVec2( gutterX + gutterW, clipMax.y ), IM_COL32( 26, 30, 36, 255 ) );
	for( int line = firstLine; line <= lastLine; line++ )
	{
		const float y = origin.y + line * lineH;
		const idStr number = va( "%*d", digits, line + 1 );
		const bool current = line == view.cursor.line;
		draw->AddText( font, font->FontSize, ImVec2( gutterX + markW, y + ( lineH - font->FontSize ) * 0.5f ), current ? IM_COL32( 210, 215, 225, 255 ) : IM_COL32( 100, 108, 120, 255 ), number.c_str() );
		for( int m = 0; m < view.marks.Num(); m++ )
		{
			const mark_t& mark = view.marks[m];
			if( mark.line != line )
			{
				continue;
			}
			const ImVec2 centre( gutterX + markW * 0.5f, y + lineH * 0.5f );
			switch( mark.kind )
			{
				case MARK_ERROR:
					draw->AddCircleFilled( centre, lineH * 0.28f, IM_COL32( 230, 80, 80, 255 ) );
					break;
				case MARK_WARNING:
					draw->AddTriangleFilled( ImVec2( centre.x, centre.y - lineH * 0.3f ), ImVec2( centre.x - lineH * 0.3f, centre.y + lineH * 0.25f ), ImVec2( centre.x + lineH * 0.3f, centre.y + lineH * 0.25f ), IM_COL32( 230, 190, 60, 255 ) );
					break;
				case MARK_BREAK:
					draw->AddCircleFilled( centre, lineH * 0.32f, IM_COL32( 200, 50, 50, 255 ) );
					break;
				case MARK_CURRENT:
					draw->AddTriangleFilled( ImVec2( centre.x - lineH * 0.25f, centre.y - lineH * 0.3f ), ImVec2( centre.x - lineH * 0.25f, centre.y + lineH * 0.3f ), ImVec2( centre.x + lineH * 0.3f, centre.y ), IM_COL32( 240, 200, 70, 255 ) );
					break;
				default:
					draw->AddCircle( centre, lineH * 0.25f, IM_COL32( 150, 160, 170, 255 ) );
					break;
			}
		}
	}
	draw->PopClipRect();

	// hover: a mark's words, or what an event or thing is
	if( hovered && !inScrollbar && view.dragging == 0 )
	{
		const pos_t p = posAt( io.MousePos );
		const bool inGutter = io.MousePos.x < winPos.x + gutterW;
		idStr tip;
		for( int m = 0; m < view.marks.Num(); m++ )
		{
			if( view.marks[m].line == p.line && view.marks[m].text.Length() > 0 && ( inGutter || view.marks[m].kind == MARK_ERROR || view.marks[m].kind == MARK_WARNING ) )
			{
				tip += view.marks[m].text;
				tip += "\n";
			}
		}
		if( !inGutter && p.col < LineLength( view, p.line ) )
		{
			pos_t a, b;
			WordAt( view, p, a, b );
			if( b.col > a.col && IsWordChar( CharAt( view, a ) ) )
			{
				const idStr& text = view.lines[a.line];
				const idStr word = text.Mid( a.col, b.col - a.col );
				const bool afterDot = a.col > 0 && text[a.col - 1] == '.';
				const word_t* w = HelpFor( view, word, afterDot );
				idStr value;
				const bool isThing = a.col > 0 && text[a.col - 1] == '$';
				if( view.hoverValue != NULL && !afterDot && view.hoverValue( isThing ? va( "$%s", word.c_str() ) : word.c_str(), value ) )
				{
					tip += va( "%s%s = %s\n", isThing ? "$" : "", word.c_str(), value.c_str() );
				}
				if( w != NULL )
				{
					if( tip.Length() > 0 )
					{
						tip += "\n";
					}
					tip += w->detail.Length() > 0 ? w->detail : w->word;
					if( w->help.Length() > 0 )
					{
						tip += "\n";
						tip += w->help;
					}
				}
			}
		}
		if( tip.Length() > 0 )
		{
			tip.StripTrailingWhitespace();
			ImGui::PopFont();
			ImGui::BeginTooltip();
			ImGui::PushTextWrapPos( ImGui::GetFontSize() * 30.0f );
			ImGui::TextUnformatted( tip );
			ImGui::PopTextWrapPos();
			ImGui::EndTooltip();
			ImGui::PushFont( font );
		}
	}

	// keep the cursor in sight
	if( view.scrollToCursor || view.scrollToLine >= 0 )
	{
		const int line = view.scrollToLine >= 0 ? view.scrollToLine : view.cursor.line;
		const float y = line * lineH;
		if( view.scrollToLine >= 0 )
		{
			// opened at a line: put it a third of the way down
			ImGui::SetScrollY( Max( 0.0f, y - winSize.y * 0.33f ) );
		}
		else if( y < scrollY )
		{
			ImGui::SetScrollY( y );
		}
		else if( y + lineH * 2.0f > scrollY + winSize.y )
		{
			ImGui::SetScrollY( y + lineH * 2.0f - winSize.y );
		}
		const float x = VisualCol( view.lines[view.cursor.line], view.cursor.col ) * charW;
		const float visibleW = winSize.x - gutterW - charW * 2.0f;
		if( x < scrollX )
		{
			ImGui::SetScrollX( Max( 0.0f, x - charW * 4.0f ) );
		}
		else if( x > scrollX + visibleW )
		{
			ImGui::SetScrollX( x - visibleW + charW * 4.0f );
		}
		view.scrollToCursor = false;
		view.scrollToLine = -1;
	}

	// the content's size, for the scroll bars
	ImGui::SetCursorPos( ImVec2( 0, 0 ) );
	ImGui::Dummy( ImVec2( gutterW + ( widest + 4 ) * charW, view.lines.Num() * lineH + winSize.y * 0.5f ) );

	// completion, beside the cursor
	completeRect = ImRect();
	if( view.completing && view.completeShown.Num() > 0 && view.focused )
	{
		const int shown = Min( 10, view.completeShown.Num() );
		const int top = idMath::ClampInt( 0, Max( 0, view.completeShown.Num() - shown ), view.completeIndex - shown / 2 );
		const float x = textX + VisualCol( view.lines[view.cursor.line], WordStart( view ) ) * charW;
		const float y = origin.y + ( view.cursor.line + 1 ) * lineH;
		float w = charW * 24.0f;
		for( int i = top; i < top + shown; i++ )
		{
			const word_t& word = view.completeAll[view.completeShown[i]];
			w = Max( w, charW * ( word.word.Length() + word.detail.Length() + 14 ) );
		}
		w = Min( w, charW * 90.0f );
		const word_t& chosen = view.completeAll[view.completeShown[view.completeIndex]];
		const float helpH = chosen.help.Length() > 0 ? lineH * 2.5f : 0.0f;
		ImVec2 at( x - charW, y );
		const float h = shown * lineH + helpH + 4.0f;
		if( at.y + h > winPos.y + winSize.y && y - lineH - h > winPos.y )
		{
			at.y = y - lineH - h;
		}
		completeRect = ImRect( at, ImVec2( at.x + w, at.y + h ) );
		ImDrawList* fg = ImGui::GetForegroundDrawList();
		fg->AddRectFilled( completeRect.Min, completeRect.Max, IM_COL32( 34, 38, 46, 250 ), 4.0f );
		fg->AddRect( completeRect.Min, completeRect.Max, IM_COL32( 70, 78, 92, 255 ), 4.0f );
		for( int i = top; i < top + shown; i++ )
		{
			const word_t& word = view.completeAll[view.completeShown[i]];
			const float rowY = at.y + 2.0f + ( i - top ) * lineH;
			const ImRect row( ImVec2( at.x + 2.0f, rowY ), ImVec2( at.x + w - 2.0f, rowY + lineH ) );
			if( i == view.completeIndex )
			{
				fg->AddRectFilled( row.Min, row.Max, UI::AccentU32( 0.3f ), 3.0f );
			}
			if( row.Contains( io.MousePos ) )
			{
				fg->AddRectFilled( row.Min, row.Max, IM_COL32( 255, 255, 255, 18 ), 3.0f );
				if( ImGui::IsMouseClicked( ImGuiMouseButton_Left ) )
				{
					view.completeIndex = i;
					AcceptCompletion( view );
					view.wantFocus = true;
				}
			}
			const float textY = rowY + ( lineH - font->FontSize ) * 0.5f;
			fg->AddText( font, font->FontSize, ImVec2( row.Min.x + charW * 0.5f, textY ), WordKindColour( word.kind ), WordKindName( word.kind ) );
			fg->AddText( font, font->FontSize, ImVec2( row.Min.x + charW * 10.0f, textY ), IM_COL32( 230, 232, 236, 255 ), word.word.c_str() );
			if( word.detail.Length() > 0 )
			{
				fg->PushClipRect( row.Min, row.Max, true );
				fg->AddText( font, font->FontSize, ImVec2( row.Min.x + charW * ( 11.0f + word.word.Length() ), textY ), IM_COL32( 120, 130, 145, 255 ), word.detail.c_str() );
				fg->PopClipRect();
			}
		}
		if( helpH > 0.0f && view.completing && view.completeIndex < view.completeShown.Num() )
		{
			const word_t& help = view.completeAll[view.completeShown[view.completeIndex]];
			const float helpY = at.y + 4.0f + shown * lineH;
			fg->AddLine( ImVec2( at.x + 4.0f, helpY - 1.0f ), ImVec2( at.x + w - 4.0f, helpY - 1.0f ), IM_COL32( 70, 78, 92, 255 ) );
			ImFont* body = UI::Font( UI::FONT_SMALL );
			fg->AddText( body, body->FontSize, ImVec2( at.x + charW * 0.5f, helpY + 2.0f ), IM_COL32( 190, 196, 206, 255 ), help.help.c_str(), NULL, w - charW );
		}
	}

	ImGui::EndChild();
	ImGui::PopStyleColor();
	ImGui::PopFont();
	ImGui::PopID();

	return view.revision != revisionBefore;
}

}
}

#endif
