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

#include "EditorGuiDoc.h"

namespace DaedalusEditor
{
namespace GuiDoc
{

static const char* const windowKinds[] =
{
	"windowDef", "editDef", "choiceDef", "sliderDef", "markerDef", "bindDef", "listDef", "fieldDef",
	"renderDef", "gameSSDDef", "gameBearShootDef", "gameBustOutDef", "animationDef", NULL
};

bool IsWindowKind( const char* word )
{
	for( int i = 0; windowKinds[i] != NULL; i++ )
	{
		if( idStr::Icmp( word, windowKinds[i] ) == 0 )
		{
			return true;
		}
	}
	return false;
}

/*
===============================================================================

	Reading: tokens with where they are

===============================================================================
*/

enum tokenKind_t
{
	TOKEN_WORD,		// names and numbers ("rect", "0.5", "gui::x", "$var")
	TOKEN_STRING,	// "..."
	TOKEN_PUNCT		// { } , ( ) + - * / ; ...
};

struct token_t
{
	tokenKind_t	kind = TOKEN_WORD;
	int			start = 0;
	int			end = 0;
	int			line = 1;
};

static bool IsWordChar( char c )
{
	return idStr::CharIsAlpha( c ) || idStr::CharIsNumeric( c ) || c == '_' || c == '.' || c == ':' || c == '$' || c == '#' || c == '@';
}

// comments and #lines are skipped (and stay in the text untouched)
static void Tokenize( const char* text, idList<token_t>& out )
{
	out.Clear();
	int line = 1;
	bool lineStart = true;
	const int length = idStr::Length( text );
	int i = 0;
	while( i < length )
	{
		const char c = text[i];
		if( c == '\n' )
		{
			line++;
			lineStart = true;
			i++;
			continue;
		}
		if( c == ' ' || c == '\t' || c == '\r' )
		{
			i++;
			continue;
		}
		if( c == '/' && text[i + 1] == '/' )
		{
			while( i < length && text[i] != '\n' )
			{
				i++;
			}
			continue;
		}
		if( c == '/' && text[i + 1] == '*' )
		{
			i += 2;
			while( i < length && !( text[i] == '*' && text[i + 1] == '/' ) )
			{
				if( text[i] == '\n' )
				{
					line++;
				}
				i++;
			}
			i = Min( length, i + 2 );
			continue;
		}
		if( c == '#' && lineStart )
		{
			// #define, #include: kept as they are, read past
			while( i < length && text[i] != '\n' )
			{
				if( text[i] == '\\' && text[i + 1] == '\n' )
				{
					line++;
					i++;
				}
				i++;
			}
			continue;
		}
		lineStart = false;
		token_t& t = out.Alloc();
		t.start = i;
		t.line = line;
		if( c == '"' )
		{
			t.kind = TOKEN_STRING;
			i++;
			while( i < length && text[i] != '"' )
			{
				if( text[i] == '\\' && i + 1 < length )
				{
					i++;
				}
				if( text[i] == '\n' )
				{
					line++;
				}
				i++;
			}
			i = Min( length, i + 1 );
		}
		else if( IsWordChar( c ) || ( c == '-' && idStr::CharIsNumeric( text[i + 1] ) && ( out.Num() < 2 || out[out.Num() - 2].kind == TOKEN_PUNCT ) ) )
		{
			t.kind = TOKEN_WORD;
			i++;
			while( i < length && IsWordChar( text[i] ) )
			{
				i++;
			}
		}
		else
		{
			t.kind = TOKEN_PUNCT;
			i++;
		}
		t.end = i;
	}
}

struct reader_t
{
	doc_t*					doc;
	idList<window_t>*		list = NULL;	// where the body being read goes: doc->windows, or doc->styles
	bool					style = false;
	const char*				text;
	idList<token_t>			tokens;
	int						at = 0;

	idStr Text( const token_t& t ) const
	{
		idStr s;
		s.Append( text + t.start, t.end - t.start );
		return s;
	}
	bool Is( int i, const char* what ) const
	{
		return i < tokens.Num() && tokens[i].end - tokens[i].start == idStr::Length( what ) && idStr::Cmpn( text + tokens[i].start, what, tokens[i].end - tokens[i].start ) == 0;
	}
	bool Fail( const char* why, int line )
	{
		if( doc->error.Length() == 0 )
		{
			doc->error = why;
			doc->errorLine = line;
		}
		return false;
	}
};

// a value: the rest of the key's line, and on while a line ends with a comma or an operator
static int ValueEnd( reader_t& r, int first, int keyLine )
{
	int last = first;
	int line = keyLine;
	if( first >= r.tokens.Num() )
	{
		return first - 1;
	}
	if( r.tokens[first].line != keyLine )
	{
		return first;	// the value alone on the next line
	}
	for( int i = first; i < r.tokens.Num(); i++ )
	{
		const token_t& t = r.tokens[i];
		if( t.line != line )
		{
			const token_t& previous = r.tokens[i - 1];
			const char p = r.text[previous.start];
			const bool carriesOn = previous.kind == TOKEN_PUNCT && ( p == ',' || p == '+' || p == '-' || p == '*' || p == '/' || p == '(' );
			if( !carriesOn )
			{
				break;
			}
			line = t.line;
		}
		if( t.kind == TOKEN_PUNCT && ( r.text[t.start] == '{' || r.text[t.start] == '}' ) )
		{
			break;
		}
		last = i;
	}
	return last;
}

// past a { ... } block from its {; returns the index after the }
static int SkipBlock( reader_t& r, int open )
{
	int depth = 0;
	for( int i = open; i < r.tokens.Num(); i++ )
	{
		if( r.Is( i, "{" ) )
		{
			depth++;
		}
		else if( r.Is( i, "}" ) )
		{
			depth--;
			if( depth == 0 )
			{
				return i + 1;
			}
		}
	}
	return -1;
}

static bool ReadWindow( reader_t& r, int parent, int depth );
static bool ReadStyle( reader_t& r, idList<window_t>& list, bool named );

static bool ReadBody( reader_t& r, int index )
{
	while( r.at < r.tokens.Num() )
	{
		const token_t& t = r.tokens[r.at];
		if( r.Is( r.at, "}" ) )
		{
			( *r.list )[index].close = t.start;
			r.at++;
			return true;
		}
		if( t.kind != TOKEN_WORD )
		{
			return r.Fail( va( "unexpected '%s'", r.Text( t ).c_str() ), t.line );
		}
		const idStr word = r.Text( t );
		if( r.style && ( IsWindowKind( word ) || ( word.Length() > 2 && idStr::Icmpn( word, "on", 2 ) == 0 ) ) )
		{
			return r.Fail( va( "style %s can only hold settings, not %s", ( *r.list )[index].name.c_str(), word.c_str() ), t.line );
		}
		// 3.9d2: state hover { settings }
		if( !r.style && word == "state" && r.Is( r.at + 2, "{" ) )
		{
			const int look = r.doc->looks.Num();
			if( !ReadStyle( r, r.doc->looks, true ) )
			{
				return false;
			}
			r.doc->looks[look].parent = index;
			continue;
		}
		if( IsWindowKind( word ) )
		{
			if( !ReadWindow( r, index, ( *r.list )[index].depth + 1 ) )
			{
				return false;
			}
			continue;
		}
		if( word.Length() > 2 && idStr::Icmpn( word, "on", 2 ) == 0 )
		{
			// an event: its words up to {, then the block
			int open = r.at + 1;
			while( open < r.tokens.Num() && !r.Is( open, "{" ) && r.tokens[open].line == t.line )
			{
				open++;
			}
			if( !r.Is( open, "{" ) )
			{
				return r.Fail( va( "%s has no { on its line", word.c_str() ), t.line );
			}
			const int after = SkipBlock( r, open );
			if( after < 0 )
			{
				return r.Fail( va( "%s's block has no end", word.c_str() ), t.line );
			}
			event_t& e = ( *r.list )[index].events.Alloc();
			e.name.Append( r.text + t.start, r.tokens[open].start - t.start );
			e.name.StripTrailingWhitespace();
			e.start = t.start;
			e.end = r.tokens[after - 1].end;
			e.line = t.line;
			r.at = after;
			continue;
		}
		// a setting; variables keep their name in the key ("definefloat speed")
		setting_t s;
		s.start = t.start;
		s.line = t.line;
		s.key = word;
		int first = r.at + 1;
		const bool variable = word.Icmp( "definefloat" ) == 0 || word.Icmp( "definevec4" ) == 0 || word.Icmp( "float" ) == 0 || word.Icmp( "vec4" ) == 0;
		if( variable && first < r.tokens.Num() )
		{
			s.key += " ";
			s.key += r.Text( r.tokens[first] );
			first++;
		}
		const int last = ValueEnd( r, first, t.line );
		if( last < first || first >= r.tokens.Num() )
		{
			// a key with nothing after it on its line
			s.valueStart = s.valueEnd = t.end;
			r.at = first;
		}
		else
		{
			s.valueStart = r.tokens[first].start;
			s.valueEnd = r.tokens[last].end;
			s.value.Append( r.text + s.valueStart, s.valueEnd - s.valueStart );
			r.at = last + 1;
		}
		( *r.list )[index].settings.Append( s );
	}
	return r.Fail( va( "%s has no closing }", ( *r.list )[index].name.c_str() ), ( *r.list )[index].line );
}

static bool ReadWindow( reader_t& r, int parent, int depth )
{
	const token_t& kind = r.tokens[r.at];
	if( r.at + 2 >= r.tokens.Num() )
	{
		return r.Fail( "a window with no name or body", kind.line );
	}
	const int index = r.doc->windows.Num();
	window_t& w = r.doc->windows.Alloc();
	w.kind = r.Text( kind );
	w.name = r.Text( r.tokens[r.at + 1] );
	w.name.StripQuotes();
	w.parent = parent;
	w.depth = depth;
	w.start = kind.start;
	w.line = kind.line;
	if( !r.Is( r.at + 2, "{" ) )
	{
		return r.Fail( va( "%s %s has no {", w.kind.c_str(), w.name.c_str() ), kind.line );
	}
	w.open = r.tokens[r.at + 2].start;
	if( parent >= 0 )
	{
		r.doc->windows[parent].children.Append( index );
	}
	r.at += 3;
	return ReadBody( r, index );
}

// 3.9c5: styleDef Name { settings }; 3.9d1: pretendDef { settings } (no name)
static bool ReadStyle( reader_t& r, idList<window_t>& list, bool named )
{
	const token_t& kind = r.tokens[r.at];
	const int brace = r.at + ( named ? 2 : 1 );
	if( brace >= r.tokens.Num() || !r.Is( brace, "{" ) )
	{
		return r.Fail( named ? "a styleDef needs a name and a {" : "a pretendDef needs a {", kind.line );
	}
	if( !named && list.Num() > 0 )
	{
		return r.Fail( "only one pretendDef", kind.line );
	}
	const int index = list.Num();
	window_t& w = list.Alloc();
	w.kind = r.Text( kind );
	if( named )
	{
		w.name = r.Text( r.tokens[r.at + 1] );
		w.name.StripQuotes();
	}
	else
	{
		w.name = "pretend";
	}
	w.start = kind.start;
	w.line = kind.line;
	w.open = r.tokens[brace].start;
	r.at = brace + 1;
	r.list = &list;
	r.style = true;
	const bool ok = ReadBody( r, index );
	r.list = &r.doc->windows;
	r.style = false;
	return ok;
}

idWindow::arrange_t ArrangeOf( const window_t& window )
{
	idWindow::arrange_t a;
	const setting_t* s;
	idStr word;
	if( ( s = FindSetting( window, "layout" ) ) != NULL )
	{
		word = s->value;
		word.StripLeading( '"' );
		word.StripTrailing( '"' );
		a.layout = idWindow::LayoutFromWord( word );
	}
	if( ( s = FindSetting( window, "align" ) ) != NULL )
	{
		word = s->value;
		word.StripLeading( '"' );
		word.StripTrailing( '"' );
		a.align = idWindow::PlaceFromWord( word, idWindow::PLACE_STRETCH );
	}
	if( ( s = FindSetting( window, "justify" ) ) != NULL )
	{
		word = s->value;
		word.StripLeading( '"' );
		word.StripTrailing( '"' );
		a.justify = idWindow::PlaceFromWord( word, idWindow::PLACE_START );
	}
	if( ( s = FindSetting( window, "gap" ) ) != NULL )
	{
		a.gap = ( float )atof( s->value );
	}
	if( ( s = FindSetting( window, "padding" ) ) != NULL )
	{
		a.padding = ( float )atof( s->value );
	}
	if( ( s = FindSetting( window, "columns" ) ) != NULL )
	{
		a.columns = Max( atoi( s->value ), 1 );
	}
	return a;
}

bool MoveWindowOrder( doc_t& doc, int window, int position )
{
	if( window <= 0 || window >= doc.windows.Num() )
	{
		return false;
	}
	const window_t& w = doc.windows[window];
	const window_t& p = doc.windows[w.parent];
	const int from = p.children.FindIndex( window );
	if( position < 0 || position >= p.children.Num() )
	{
		position = p.children.Num() - 1;
	}
	if( from < 0 || position == from )
	{
		return from >= 0;
	}
	// the window's whole lines, as RemoveWindow takes them
	int start = w.start;
	while( start > 0 && ( doc.text[start - 1] == ' ' || doc.text[start - 1] == '\t' ) )
	{
		start--;
	}
	int end = w.close + 1;
	while( end < doc.text.Length() && ( doc.text[end] == ' ' || doc.text[end] == '\t' || doc.text[end] == '\r' ) )
	{
		end++;
	}
	if( end < doc.text.Length() && doc.text[end] == '\n' )
	{
		end++;
	}
	const idStr block( doc.text.c_str(), start, end );
	// where it goes: before the sibling now at position (moving down: after it)
	const window_t& to = doc.windows[p.children[position]];
	int at;
	if( position < from )
	{
		at = to.start;
		while( at > 0 && ( doc.text[at - 1] == ' ' || doc.text[at - 1] == '\t' ) )
		{
			at--;
		}
	}
	else
	{
		at = to.close + 1;
		while( at < doc.text.Length() && ( doc.text[at] == ' ' || doc.text[at] == '\t' || doc.text[at] == '\r' ) )
		{
			at++;
		}
		if( at < doc.text.Length() && doc.text[at] == '\n' )
		{
			at++;
		}
	}
	idStr text;
	if( at < start )
	{
		text = idStr( doc.text.c_str(), 0, at ) + block + idStr( doc.text.c_str(), at, start ) + idStr( doc.text.c_str() + end );
	}
	else
	{
		text = idStr( doc.text.c_str(), 0, start ) + idStr( doc.text.c_str(), end, at ) + block + idStr( doc.text.c_str() + at );
	}
	const idStr path = doc.path;
	if( !Parse( doc, text ) )
	{
		return false;
	}
	doc.path = path;
	return true;
}

bool ParseRect( const char* value, idVec4& rect )
{
	idStrList parts;
	idStr v = value;
	int n = 0;
	int from = 0;
	for( int i = 0; i <= v.Length(); i++ )
	{
		if( i == v.Length() || v[i] == ',' )
		{
			idStr part = v.Mid( from, i - from );
			part.StripLeading( ' ' );
			part.StripTrailingWhitespace();
			part.StripLeading( '\t' );
			if( part.Length() == 0 || n >= 4 )
			{
				return false;
			}
			for( int c = 0; c < part.Length(); c++ )
			{
				if( !( idStr::CharIsNumeric( part[c] ) || part[c] == '.' || ( part[c] == '-' && c == 0 ) ) )
				{
					return false;
				}
			}
			rect[n++] = atof( part );
			from = i + 1;
		}
	}
	return n == 4;
}

idStr RectText( const idVec4& rect )
{
	idStr out;
	for( int i = 0; i < 4; i++ )
	{
		float v = rect[i];
		out += idMath::Fabs( v - idMath::Rint( v ) ) < 0.001f ? va( "%d", ( int )idMath::Rint( v ) ) : va( "%g", v );
		if( i < 3 )
		{
			out += ", ";
		}
	}
	return out;
}

bool Parse( doc_t& doc, const char* text )
{
	doc.text = text;
	doc.windows.Clear();
	doc.styles.Clear();
	doc.pretend.Clear();
	doc.looks.Clear();
	doc.error.Clear();
	doc.errorLine = 0;
	reader_t r;
	r.doc = &doc;
	r.list = &doc.windows;
	r.text = doc.text.c_str();
	Tokenize( r.text, r.tokens );
	while( r.at < r.tokens.Num() )
	{
		const token_t& t = r.tokens[r.at];
		if( t.kind == TOKEN_WORD && IsWindowKind( r.Text( t ) ) )
		{
			if( !ReadWindow( r, -1, 0 ) )
			{
				break;
			}
			continue;
		}
		if( t.kind == TOKEN_WORD && ( r.Text( t ) == "styleDef" || r.Text( t ) == "pretendDef" ) )
		{
			const bool named = r.Text( t ) == "styleDef";
			if( !ReadStyle( r, named ? doc.styles : doc.pretend, named ) )
			{
				break;
			}
			continue;
		}
		r.Fail( va( "'%s' outside any window", r.Text( t ).c_str() ), t.line );
		break;
	}
	// where each window is: as written, then (in a Daedalus GUI) where its container puts it
	const bool daedalus = idStr::Icmpn( doc.text.c_str() + Max( doc.text.Find( "//" ), 0 ), DAEDALUS_GUI_LINE, idStr::Length( DAEDALUS_GUI_LINE ) ) == 0;
	for( int i = 0; i < doc.windows.Num(); i++ )
	{
		window_t& w = doc.windows[i];
		const setting_t* rect = FindSetting( w, "rect" );
		// a bar that fills with a game value (3.9d3) is placed and sized as it is when full
		w.rectKnown = rect != NULL ? ( ParseRect( rect->value, w.rect ) || FillRect( rect->value, w.rect ) ) : ( w.parent < 0 );
		if( rect == NULL && w.parent < 0 )
		{
			w.rect.Set( 0, 0, 640, 480 );
		}
	}
	for( int i = 0; i < doc.windows.Num(); i++ )
	{
		window_t& w = doc.windows[i];
		const idWindow::arrange_t arrange = daedalus ? ArrangeOf( w ) : idWindow::arrange_t();
		if( arrange.layout != idWindow::LAYOUT_NONE && w.rectKnown )
		{
			idList<idWindow::arrangeChild_t> in;
			idList<int> shown;
			for( int c = 0; c < w.children.Num(); c++ )
			{
				const window_t& child = doc.windows[w.children[c]];
				const setting_t* visible = FindSetting( child, "visible" );
				if( visible != NULL && visible->value == "0" )
				{
					continue;
				}
				idWindow::arrangeChild_t a;
				a.w = child.rectKnown ? child.rect.z : 0.0f;
				a.h = child.rectKnown ? child.rect.w : 0.0f;
				const setting_t* grow = FindSetting( child, "grow" );
				a.grow = grow != NULL ? ( float )atof( grow->value ) : 0.0f;
				in.Append( a );
				shown.Append( w.children[c] );
			}
			idList<idRectangle> out;
			out.SetNum( in.Num() );
			idWindow::Arrange( arrange, idVec2( w.rect.z, w.rect.w ), in.Ptr(), in.Num(), out.Ptr() );
			for( int c = 0; c < shown.Num(); c++ )
			{
				window_t& child = doc.windows[shown[c]];
				child.rect.Set( out[c].x, out[c].y, out[c].w, out[c].h );
				child.rectKnown = true;
				child.arranged = true;
			}
		}
	}
	for( int i = 0; i < doc.windows.Num(); i++ )
	{
		window_t& w = doc.windows[i];
		w.absolute = w.rect;
		if( w.parent >= 0 )
		{
			const window_t& p = doc.windows[w.parent];
			w.absolute.x += p.absolute.x;
			w.absolute.y += p.absolute.y;
			w.rectKnown = w.rectKnown && p.rectKnown;
		}
	}
	return doc.error.Length() == 0;
}

int FindWindow( const doc_t& doc, const char* name )
{
	for( int i = 0; i < doc.windows.Num(); i++ )
	{
		if( doc.windows[i].name.Icmp( name ) == 0 )
		{
			return i;
		}
	}
	return -1;
}

const setting_t* FindSetting( const window_t& window, const char* key )
{
	for( int i = 0; i < window.settings.Num(); i++ )
	{
		if( window.settings[i].key.Icmp( key ) == 0 )
		{
			return &window.settings[i];
		}
	}
	return NULL;
}

int LineOf( const doc_t& doc, int at )
{
	int line = 1;
	for( int i = 0; i < at && i < doc.text.Length(); i++ )
	{
		if( doc.text[i] == '\n' )
		{
			line++;
		}
	}
	return line;
}

/*
===============================================================================

	Writing: only the bytes that change

===============================================================================
*/

static bool Replace( doc_t& doc, int start, int end, const char* with )
{
	idStr text = doc.text.Left( start );
	text += with;
	text += doc.text.c_str() + end;
	return Parse( doc, text );
}

// the whitespace a line starts with
static idStr IndentAt( const doc_t& doc, int at )
{
	int s = at;
	while( s > 0 && doc.text[s - 1] != '\n' )
	{
		s--;
	}
	idStr out;
	while( s < doc.text.Length() && ( doc.text[s] == ' ' || doc.text[s] == '\t' ) )
	{
		out += doc.text[s++];
	}
	return out;
}

// the file's own line ending
static const char* LineEnd( const doc_t& doc )
{
	return doc.text.Find( "\r\n" ) >= 0 ? "\r\n" : "\n";
}

static bool SetValueIn( doc_t& doc, const window_t& w, const char* key, const char* value )
{
	const setting_t* s = FindSetting( w, key );
	if( s != NULL )
	{
		if( s->valueStart == s->valueEnd )
		{
			return Replace( doc, s->valueEnd, s->valueEnd, va( " %s", value ) );
		}
		return Replace( doc, s->valueStart, s->valueEnd, value );
	}
	// a new one: after the last setting, or first in the window
	const char* eol = LineEnd( doc );
	if( w.settings.Num() > 0 )
	{
		const setting_t& last = w.settings[w.settings.Num() - 1];
		const idStr indent = IndentAt( doc, last.start );
		return Replace( doc, last.valueEnd, last.valueEnd, va( "%s%s%s\t%s", eol, indent.c_str(), key, value ) );
	}
	const idStr indent = IndentAt( doc, w.start ) + "\t";
	return Replace( doc, w.open + 1, w.open + 1, va( "%s%s%s\t%s", eol, indent.c_str(), key, value ) );
}

bool SetValue( doc_t& doc, int window, const char* key, const char* value )
{
	if( window < 0 || window >= doc.windows.Num() )
	{
		return false;
	}
	return SetValueIn( doc, doc.windows[window], key, value );
}

bool SetFirst( doc_t& doc, int window, const char* key, const char* value )
{
	if( window < 0 || window >= doc.windows.Num() )
	{
		return false;
	}
	const window_t& w = doc.windows[window];
	if( FindSetting( w, key ) != NULL || w.settings.Num() == 0 )
	{
		return SetValueIn( doc, w, key, value );
	}
	const idStr indent = IndentAt( doc, w.settings[0].start );
	return Replace( doc, w.open + 1, w.open + 1, va( "%s%s%s\t%s", LineEnd( doc ), indent.c_str(), key, value ) );
}

static bool RemoveSettingIn( doc_t& doc, const window_t& w, const char* key )
{
	const setting_t* s = FindSetting( w, key );
	if( s == NULL )
	{
		return false;
	}
	// the whole line when the setting has it to itself
	int start = s->start;
	int end = s->valueEnd;
	int lineStart = start;
	while( lineStart > 0 && ( doc.text[lineStart - 1] == ' ' || doc.text[lineStart - 1] == '\t' ) )
	{
		lineStart--;
	}
	int lineEnd = end;
	while( lineEnd < doc.text.Length() && ( doc.text[lineEnd] == ' ' || doc.text[lineEnd] == '\t' || doc.text[lineEnd] == '\r' ) )
	{
		lineEnd++;
	}
	if( ( lineStart == 0 || doc.text[lineStart - 1] == '\n' ) && ( lineEnd >= doc.text.Length() || doc.text[lineEnd] == '\n' ) )
	{
		start = lineStart;
		end = Min( doc.text.Length(), lineEnd + 1 );
	}
	return Replace( doc, start, end, "" );
}

bool RemoveSetting( doc_t& doc, int window, const char* key )
{
	if( window < 0 || window >= doc.windows.Num() )
	{
		return false;
	}
	return RemoveSettingIn( doc, doc.windows[window], key );
}

/*
===============================================================================

	Styles (3.9c5)

===============================================================================
*/

int FindStyle( const doc_t& doc, const char* name )
{
	for( int i = 0; i < doc.styles.Num(); i++ )
	{
		if( doc.styles[i].name.Icmp( name ) == 0 )
		{
			return i;
		}
	}
	return -1;
}

idStr StyleNameOf( const doc_t& doc, int window )
{
	if( window < 0 || window >= doc.windows.Num() )
	{
		return "";
	}
	const setting_t* s = FindSetting( doc.windows[window], "style" );
	if( s == NULL )
	{
		return "";
	}
	idStr name = s->value;
	name.StripQuotes();
	return name;
}

int StyleOf( const doc_t& doc, int window )
{
	const idStr name = StyleNameOf( doc, window );
	return name.Length() > 0 ? FindStyle( doc, name ) : -1;
}

const setting_t* Effective( const doc_t& doc, int window, const char* key, bool* fromStyle )
{
	if( fromStyle != NULL )
	{
		*fromStyle = false;
	}
	if( window < 0 || window >= doc.windows.Num() )
	{
		return NULL;
	}
	const setting_t* own = FindSetting( doc.windows[window], key );
	if( own != NULL )
	{
		return own;
	}
	const int style = StyleOf( doc, window );
	const setting_t* s = style >= 0 ? FindSetting( doc.styles[style], key ) : NULL;
	if( s != NULL && fromStyle != NULL )
	{
		*fromStyle = true;
	}
	return s;
}

int StyleUsers( const doc_t& doc, int style )
{
	int users = 0;
	for( int i = 0; style >= 0 && style < doc.styles.Num() && i < doc.windows.Num(); i++ )
	{
		users += StyleNameOf( doc, i ).Icmp( doc.styles[style].name ) == 0 ? 1 : 0;
	}
	return users;
}

static bool IsName( const char* name )
{
	// a name starts with a letter or _, as DOOM 3's script names do
	if( name == NULL || !( idStr::CharIsAlpha( name[0] ) || name[0] == '_' ) )
	{
		return false;
	}
	for( const char* c = name; *c != '\0'; c++ )
	{
		if( !( idStr::CharIsAlpha( *c ) || idStr::CharIsNumeric( *c ) || *c == '_' ) )
		{
			return false;
		}
	}
	return true;
}

idStr FreeStyleName( const doc_t& doc, const char* base )
{
	if( FindStyle( doc, base ) < 0 )
	{
		return base;
	}
	for( int n = 2; ; n++ )
	{
		const idStr name = va( "%s%d", base, n );
		if( FindStyle( doc, name ) < 0 )
		{
			return name;
		}
	}
}

int AddStyle( doc_t& doc, const char* name )
{
	if( !IsName( name ) || FindStyle( doc, name ) >= 0 )
	{
		return -1;
	}
	const char* eol = LineEnd( doc );
	bool done;
	if( doc.styles.Num() > 0 )
	{
		const int after = doc.styles[doc.styles.Num() - 1].close + 1;
		done = Replace( doc, after, after, va( "%s%sstyleDef %s%s{%s}", eol, eol, name, eol, eol ) );
	}
	else
	{
		const int at = doc.windows.Num() > 0 ? doc.windows[0].start : doc.text.Length();
		done = Replace( doc, at, at, va( "styleDef %s%s{%s}%s%s", name, eol, eol, eol, eol ) );
	}
	return done ? FindStyle( doc, name ) : -1;
}

bool SetStyleValue( doc_t& doc, int style, const char* key, const char* value )
{
	if( style < 0 || style >= doc.styles.Num() )
	{
		return false;
	}
	return SetValueIn( doc, doc.styles[style], key, value );
}

bool RemoveStyleSetting( doc_t& doc, int style, const char* key )
{
	if( style < 0 || style >= doc.styles.Num() )
	{
		return false;
	}
	return RemoveSettingIn( doc, doc.styles[style], key );
}

bool RemoveStyle( doc_t& doc, int style )
{
	if( style < 0 || style >= doc.styles.Num() )
	{
		return false;
	}
	const idStr name = doc.styles[style].name;
	// its text, and the blank line after it
	const window_t& s = doc.styles[style];
	int end = s.close + 1;
	for( int lines = 0; end < doc.text.Length() && lines < 2; )
	{
		const char c = doc.text[end];
		if( c == '\n' )
		{
			lines++;
		}
		else if( c != ' ' && c != '\t' && c != '\r' )
		{
			break;
		}
		end++;
	}
	if( !Replace( doc, s.start, end, "" ) )
	{
		return false;
	}
	for( int i = 0; i < doc.windows.Num(); i++ )
	{
		if( StyleNameOf( doc, i ).Icmp( name ) == 0 )
		{
			RemoveSetting( doc, i, "style" );
			i = -1;	// read again: start over
		}
	}
	return true;
}

bool RenameStyle( doc_t& doc, int style, const char* name )
{
	if( style < 0 || style >= doc.styles.Num() || !IsName( name ) || FindStyle( doc, name ) >= 0 )
	{
		return false;
	}
	const idStr old = doc.styles[style].name;
	const window_t& s = doc.styles[style];
	const int at = doc.text.Find( old, true, s.start + s.kind.Length() );
	if( at < 0 || at > s.open || !Replace( doc, at, at + old.Length(), name ) )
	{
		return false;
	}
	for( int i = 0; i < doc.windows.Num(); i++ )
	{
		if( StyleNameOf( doc, i ).Icmp( old ) == 0 )
		{
			SetValue( doc, i, "style", va( "\"%s\"", name ) );
		}
	}
	return true;
}

/*
===============================================================================

	Pretend game values (3.9d1)

===============================================================================
*/

void ReadValues( const doc_t& doc, idStrList& names )
{
	names.Clear();
	const char* text = doc.text.c_str();
	for( const char* at = strstr( text, "gui::" ); at != NULL; at = strstr( at + 5, "gui::" ) )
	{
		idStr name;
		for( const char* c = at + 5; *c != '\0' && ( idStr::CharIsAlpha( *c ) || idStr::CharIsNumeric( *c ) || *c == '_' ); c++ )
		{
			name += *c;
		}
		if( name.Length() > 0 )
		{
			name.ToLower();
			names.AddUnique( name );
		}
	}
	for( int i = 0; doc.pretend.Num() > 0 && i < doc.pretend[0].settings.Num(); i++ )
	{
		idStr name = doc.pretend[0].settings[i].key;
		name.ToLower();
		names.AddUnique( name );
	}
}

idStr PretendValue( const doc_t& doc, const char* name )
{
	const setting_t* s = doc.pretend.Num() > 0 ? FindSetting( doc.pretend[0], name ) : NULL;
	if( s == NULL )
	{
		return "";
	}
	idStr v = s->value;
	v.StripQuotes();
	return v;
}

bool SetPretend( doc_t& doc, const char* name, const char* value )
{
	if( !IsName( name ) )
	{
		return false;
	}
	const bool none = value == NULL || value[0] == '\0';
	if( none )
	{
		if( doc.pretend.Num() == 0 || !RemoveSettingIn( doc, doc.pretend[0], name ) )
		{
			return true;
		}
		if( doc.pretend[0].settings.Num() == 0 )
		{
			// the empty block goes too, with the blank line after it
			const window_t& p = doc.pretend[0];
			int end = p.close + 1;
			for( int lines = 0; end < doc.text.Length() && lines < 2; end++ )
			{
				const char c = doc.text[end];
				if( c == '\n' )
				{
					lines++;
				}
				else if( c != ' ' && c != '\t' && c != '\r' )
				{
					break;
				}
			}
			return Replace( doc, p.start, end, "" );
		}
		return true;
	}
	idStr quoted = value;
	quoted.Replace( "\"", "'" );
	quoted = va( "\"%s\"", quoted.c_str() );
	if( doc.pretend.Num() == 0 )
	{
		// before the windows, after any styles
		const char* eol = LineEnd( doc );
		const int at = doc.styles.Num() > 0 ? doc.styles[doc.styles.Num() - 1].close + 1 : ( doc.windows.Num() > 0 ? doc.windows[0].start : doc.text.Length() );
		const idStr block = doc.styles.Num() > 0 ? va( "%s%s// pretend game values, for previews in the editor: the game never reads them%spretendDef%s{%s}", eol, eol, eol, eol, eol ) :
							va( "// pretend game values, for previews in the editor: the game never reads them%spretendDef%s{%s}%s%s", eol, eol, eol, eol, eol );
		if( !Replace( doc, at, at, block ) || doc.pretend.Num() == 0 )
		{
			return false;
		}
	}
	return SetValueIn( doc, doc.pretend[0], name, quoted );
}

/*
===============================================================================

	States (3.9d2)

===============================================================================
*/

int FindLook( const doc_t& doc, int window, const char* look )
{
	for( int i = 0; i < doc.looks.Num(); i++ )
	{
		if( doc.looks[i].parent == window && doc.looks[i].name.Icmp( look ) == 0 )
		{
			return i;
		}
	}
	return -1;
}

bool SetLookValue( doc_t& doc, int window, const char* look, const char* key, const char* value )
{
	if( window < 0 || window >= doc.windows.Num() || idWindow::LookFromWord( look ) < 0 )
	{
		return false;
	}
	int at = FindLook( doc, window, look );
	if( value == NULL || value[0] == '\0' )
	{
		if( at < 0 || !RemoveSettingIn( doc, doc.looks[at], key ) )
		{
			return true;
		}
		at = FindLook( doc, window, look );
		if( at >= 0 && doc.looks[at].settings.Num() == 0 )
		{
			const window_t& l = doc.looks[at];
			int start = l.start;
			while( start > 0 && ( doc.text[start - 1] == ' ' || doc.text[start - 1] == '\t' ) )
			{
				start--;
			}
			int end = l.close + 1;
			while( end < doc.text.Length() && ( doc.text[end] == ' ' || doc.text[end] == '\t' || doc.text[end] == '\r' ) )
			{
				end++;
			}
			if( end < doc.text.Length() && doc.text[end] == '\n' )
			{
				end++;
			}
			return Replace( doc, start, end, "" );
		}
		return true;
	}
	if( at < 0 )
	{
		// after the window's settings (and its other states), before its windows and events
		const window_t& w = doc.windows[window];
		const char* eol = LineEnd( doc );
		int after = w.open + 1;
		idStr indent = IndentAt( doc, w.start ) + "\t";
		if( w.settings.Num() > 0 )
		{
			after = w.settings[w.settings.Num() - 1].valueEnd;
			indent = IndentAt( doc, w.settings[w.settings.Num() - 1].start );
		}
		for( int i = 0; i < doc.looks.Num(); i++ )
		{
			if( doc.looks[i].parent == window && doc.looks[i].close + 1 > after )
			{
				after = doc.looks[i].close + 1;
			}
		}
		if( !Replace( doc, after, after, va( "%s%sstate %s%s%s{%s%s}", eol, indent.c_str(), look, eol, indent.c_str(), eol, indent.c_str() ) ) )
		{
			return false;
		}
		at = FindLook( doc, window, look );
		if( at < 0 )
		{
			return false;
		}
	}
	return SetValueIn( doc, doc.looks[at], key, value );
}

idStr FreeName( const doc_t& doc, const char* base )
{
	if( FindWindow( doc, base ) < 0 )
	{
		return base;
	}
	for( int n = 2; ; n++ )
	{
		const idStr name = va( "%s%d", base, n );
		if( FindWindow( doc, name ) < 0 )
		{
			return name;
		}
	}
}

int AddWindow( doc_t& doc, int parent, const char* kind, const char* name, const char* rect )
{
	if( parent < 0 || parent >= doc.windows.Num() || !IsWindowKind( kind ) )
	{
		return -1;
	}
	const window_t& p = doc.windows[parent];
	const char* eol = LineEnd( doc );
	const idStr outer = IndentAt( doc, p.start );
	const idStr inner = outer + "\t";
	// before the parent's }, on a line of its own
	int at = p.close;
	while( at > 0 && ( doc.text[at - 1] == ' ' || doc.text[at - 1] == '\t' ) )
	{
		at--;
	}
	idStr block;
	if( at > 0 && doc.text[at - 1] != '\n' )
	{
		block += eol;
	}
	block += va( "%s%s %s%s%s{%s", inner.c_str(), kind, name, eol, inner.c_str(), eol );
	block += va( "%s\trect\t%s%s", inner.c_str(), rect, eol );
	block += va( "%s\tvisible\t1%s", inner.c_str(), eol );
	block += va( "%s}%s", inner.c_str(), eol );
	if( !Replace( doc, at, at, block ) )
	{
		return -1;
	}
	return FindWindow( doc, name );
}

int InsertWindows( doc_t& doc, int parent, const char* block, const char* name )
{
	if( parent < 0 || parent >= doc.windows.Num() || block == NULL )
	{
		return -1;
	}
	const window_t& p = doc.windows[parent];
	const char* eol = LineEnd( doc );
	const idStr inner = IndentAt( doc, p.start ) + "\t";
	int at = p.close;
	while( at > 0 && ( doc.text[at - 1] == ' ' || doc.text[at - 1] == '\t' ) )
	{
		at--;
	}
	idStr text;
	if( at > 0 && doc.text[at - 1] != '\n' )
	{
		text += eol;
	}
	idStr line;
	for( const char* c = block; ; c++ )
	{
		if( *c == '\n' || *c == '\0' )
		{
			if( line.Length() > 0 || *c == '\n' )
			{
				if( line.Length() > 0 )
				{
					text += inner;
					text += line;
				}
				text += eol;
			}
			line.Clear();
			if( *c == '\0' )
			{
				break;
			}
			continue;
		}
		line += *c;
	}
	if( !Replace( doc, at, at, text ) )
	{
		return -1;
	}
	return FindWindow( doc, name );
}

int FindEvent( const window_t& window, const char* name )
{
	for( int i = 0; i < window.events.Num(); i++ )
	{
		if( window.events[i].name.Icmp( name ) == 0 )
		{
			return i;
		}
	}
	return -1;
}

idStr EventBody( const doc_t& doc, int window, int event )
{
	if( window < 0 || window >= doc.windows.Num() || event < 0 || event >= doc.windows[window].events.Num() )
	{
		return "";
	}
	const event_t& e = doc.windows[window].events[event];
	const int open = doc.text.Find( '{', e.start );
	if( open < 0 || open >= e.end )
	{
		return "";
	}
	return doc.text.Mid( open + 1, e.end - 1 - ( open + 1 ) );
}

bool SetEvent( doc_t& doc, int window, const char* name, const idStrList& statements )
{
	if( window < 0 || window >= doc.windows.Num() )
	{
		return false;
	}
	const window_t& w = doc.windows[window];
	const char* eol = LineEnd( doc );
	const int index = FindEvent( w, name );
	if( index >= 0 )
	{
		const event_t& e = w.events[index];
		if( statements.Num() == 0 )
		{
			// the whole event, with its line
			int start = e.start;
			while( start > 0 && ( doc.text[start - 1] == ' ' || doc.text[start - 1] == '\t' ) )
			{
				start--;
			}
			int end = e.end;
			while( end < doc.text.Length() && ( doc.text[end] == ' ' || doc.text[end] == '\t' || doc.text[end] == '\r' ) )
			{
				end++;
			}
			if( end < doc.text.Length() && doc.text[end] == '\n' && ( start == 0 || doc.text[start - 1] == '\n' ) )
			{
				end++;
			}
			return Replace( doc, start, end, "" );
		}
		const idStr outer = IndentAt( doc, e.start );
		const int open = doc.text.Find( '{', e.start );
		idStr body = eol;
		for( int i = 0; i < statements.Num(); i++ )
		{
			if( statements[i].Length() > 0 )
			{
				body += outer + "\t" + statements[i] + eol;
			}
		}
		body += outer;
		return Replace( doc, open + 1, e.end - 1, body );
	}
	if( statements.Num() == 0 )
	{
		return true;
	}
	// a new event: after the last setting, or first in the window
	const idStr outer = IndentAt( doc, w.start ) + "\t";
	int at;
	if( w.settings.Num() > 0 )
	{
		const setting_t& last = w.settings[w.settings.Num() - 1];
		at = last.valueEnd > last.start ? last.valueEnd : last.start + last.key.Length();
		while( at < doc.text.Length() && doc.text[at] != '\n' )
		{
			at++;
		}
		at = at < doc.text.Length() ? at + 1 : at;
	}
	else
	{
		at = w.open + 1;
		while( at < doc.text.Length() && doc.text[at] != '\n' )
		{
			at++;
		}
		at = at < doc.text.Length() ? at + 1 : at;
	}
	idStr block;
	if( at > 0 && doc.text[at - 1] != '\n' )
	{
		block += eol;
	}
	block += outer + name + eol + outer + "{" + eol;
	for( int i = 0; i < statements.Num(); i++ )
	{
		if( statements[i].Length() > 0 )
		{
			block += outer + "\t" + statements[i] + eol;
		}
	}
	block += outer + "}" + eol;
	return Replace( doc, at, at, block );
}

bool RemoveWindow( doc_t& doc, int window )
{
	if( window <= 0 || window >= doc.windows.Num() )
	{
		return false;	// never the top one
	}
	const window_t& w = doc.windows[window];
	int start = w.start;
	while( start > 0 && ( doc.text[start - 1] == ' ' || doc.text[start - 1] == '\t' ) )
	{
		start--;
	}
	int end = w.close + 1;
	while( end < doc.text.Length() && ( doc.text[end] == ' ' || doc.text[end] == '\t' || doc.text[end] == '\r' ) )
	{
		end++;
	}
	if( end < doc.text.Length() && doc.text[end] == '\n' && ( start == 0 || doc.text[start - 1] == '\n' ) )
	{
		end++;
	}
	return Replace( doc, start, end, "" );
}

bool RenameWindow( doc_t& doc, int window, const char* name )
{
	// a name starts with a letter or _, as DOOM 3's script names do
	if( window < 0 || window >= doc.windows.Num() || name == NULL || !( idStr::CharIsAlpha( name[0] ) || name[0] == '_' ) || FindWindow( doc, name ) >= 0 )
	{
		return false;
	}
	for( const char* c = name; *c != '\0'; c++ )
	{
		if( !( idStr::CharIsAlpha( *c ) || idStr::CharIsNumeric( *c ) || *c == '_' ) )
		{
			return false;
		}
	}
	const window_t& w = doc.windows[window];
	// the name follows the kind
	const int at = doc.text.Find( w.name, true, w.start + w.kind.Length() );
	if( at < 0 || at > w.open )
	{
		return false;
	}
	return Replace( doc, at, at + w.name.Length(), name );
}

/*
===============================================================================

	Bindings (3.9d3): a key that follows a game value, written as the engine's own expression,
	so a classic file can have them too. ReadBinding knows the forms BindingText writes; any
	other value that reads a game value is shown as written (BIND_OWN)

===============================================================================
*/

// the value as tokens: "quoted" strings, numbers (a minus after an operator joins the number), two-character
// operators, single characters
static void BindTokens( const char* value, idStrList& tokens )
{
	tokens.Clear();
	const char* c = value;
	while( *c != '\0' )
	{
		if( *c == ' ' || *c == '\t' || *c == '\r' || *c == '\n' )
		{
			c++;
			continue;
		}
		idStr t;
		if( *c == '"' )
		{
			t += *c++;
			while( *c != '\0' && *c != '"' )
			{
				t += *c++;
			}
			if( *c == '"' )
			{
				t += *c++;
			}
		}
		else if( idStr::CharIsNumeric( *c ) || ( *c == '.' && idStr::CharIsNumeric( c[1] ) ) ||
				 ( *c == '-' && ( idStr::CharIsNumeric( c[1] ) || c[1] == '.' ) &&
				   ( tokens.Num() == 0 || idStr::FindText( "(,?:*/+-<>%=&|", tokens[tokens.Num() - 1].Right( 1 ) ) >= 0 ) ) )
		{
			t += *c++;
			while( idStr::CharIsNumeric( *c ) || *c == '.' )
			{
				t += *c++;
			}
		}
		else if( idStr::CharIsAlpha( *c ) || *c == '_' )
		{
			while( idStr::CharIsAlpha( *c ) || idStr::CharIsNumeric( *c ) || *c == '_' || *c == ':' )
			{
				t += *c++;
			}
		}
		else if( ( c[0] == '>' || c[0] == '<' || c[0] == '=' || c[0] == '!' ) && c[1] == '=' )
		{
			t += *c++;
			t += *c++;
		}
		else if( ( c[0] == '&' && c[1] == '&' ) || ( c[0] == '|' && c[1] == '|' ) )
		{
			t += *c++;
			t += *c++;
		}
		else
		{
			t += *c++;
		}
		tokens.Append( t );
	}
}

static bool IsNumberToken( const idStr& t )
{
	return t.Length() > 0 && ( idStr::CharIsNumeric( t[0] ) || t[0] == '.' || ( t[0] == '-' && t.Length() > 1 ) );
}

// "gui::name" (quoted or not): the name, else ""
static idStr GuiName( const idStr& t )
{
	idStr s = t;
	s.StripQuotes();
	if( idStr::Icmpn( s, "gui::", 5 ) != 0 || s.Length() == 5 )
	{
		return "";
	}
	return s.c_str() + 5;
}

/*
	A pattern's words: $v a game value, $m a number or a game value, $n and $0..$9 numbers. A name
	seen twice must be the same both times. Anything else is itself
*/
struct bindMatch_t
{
	idStr	v, m;
	idStr	num[10];
	bool	has[10] = {};
	idStr	n;
};

static bool BindMatch( const idStrList& tokens, const char* pattern, bindMatch_t& out )
{
	idStrList words;
	BindTokens( pattern, words );
	// the pattern's "$" words come out as "$" and a name: join them
	idStrList p;
	for( int i = 0; i < words.Num(); i++ )
	{
		if( words[i] == "$" && i + 1 < words.Num() )
		{
			p.Append( idStr( "$" ) + words[++i] );
		}
		else
		{
			p.Append( words[i] );
		}
	}
	if( p.Num() != tokens.Num() )
	{
		return false;
	}
	bindMatch_t m;
	for( int i = 0; i < p.Num(); i++ )
	{
		const idStr& t = tokens[i];
		if( p[i][0] != '$' || p[i].Length() < 2 )
		{
			if( p[i].Icmp( t ) != 0 )
			{
				return false;
			}
			continue;
		}
		const char what = p[i][1];
		if( what == 'v' || what == 'm' )
		{
			const idStr name = GuiName( t );
			idStr got = name.Length() > 0 ? name : ( what == 'm' && IsNumberToken( t ) ? t : idStr( "" ) );
			if( got.Length() == 0 )
			{
				return false;
			}
			idStr& slot = what == 'v' ? m.v : m.m;
			if( slot.Length() > 0 && slot.Icmp( got ) != 0 )
			{
				return false;
			}
			slot = got;
			continue;
		}
		if( !IsNumberToken( t ) )
		{
			return false;
		}
		if( what == 'n' )
		{
			if( m.n.Length() > 0 && m.n != t )
			{
				return false;
			}
			m.n = t;
			continue;
		}
		const int k = what - '0';
		if( k < 0 || k > 9 )
		{
			return false;
		}
		if( m.has[k] && m.num[k] != t )
		{
			return false;
		}
		m.num[k] = t;
		m.has[k] = true;
	}
	out = m;
	return true;
}

static idStr BindNum( float v )
{
	return idMath::Fabs( v - idMath::Rint( v ) ) < 0.001f ? va( "%d", ( int )idMath::Rint( v ) ) : va( "%g", v );
}

static bool OutOfIsNumber( const char* outOf )
{
	return IsNumberToken( outOf );
}

// the share of the way from 0 to "out of", held between 0 and 1. Comparisons give 1 or 0, so it's
// share * ( v > 0 ) * ( v < m ) + ( v >= m ): DOOM 3's "a ? b : c" works out c after it has chosen, so a
// computed c reads as 0. An "out of" that's a game value at 0 or less divides by 1 more, never by 0
static idStr Fraction( const binding_t& b, const char* v = "$v", const char* m = "$m" )
{
	const idStr divisor = ( b.outOf.Length() == 0 || OutOfIsNumber( b.outOf ) ) ? idStr( m ) : idStr( va( "( %s + ( %s <= 0 ) )", m, m ) );
	return va( "( ( %s / %s ) * ( %s > 0 ) * ( %s < %s ) + ( %s >= %s ) )", v, divisor.c_str(), v, v, m, v, m );
}

static const char* const fillPatterns[] =
{
	"$0, $1, $2 * F, $3",							// left to right
	"( $0 + $2 ) - ( $2 * F ), $1, $2 * F, $3",		// right to left
	"$0, ( $1 + $3 ) - ( $3 * F ), $2, $3 * F",		// bottom up
	"$0, $1, $2, $3 * F"								// top down
};

static idStr WithFraction( const char* pattern, const idStr& fraction )
{
	idStr out = pattern;
	out.Replace( "F", fraction );
	return out;
}

bool ReadBinding( const char* key, const char* value, binding_t& b )
{
	b = binding_t();
	b.key = key;
	b.expression = value;
	if( idStr::FindText( value, "gui::", false ) < 0 )
	{
		return false;
	}
	b.kind = BIND_OWN;
	idStrList tokens;
	BindTokens( value, tokens );
	bindMatch_t m;
	if( idStr::Icmp( key, "text" ) == 0 )
	{
		if( BindMatch( tokens, "$v", m ) )
		{
			b.kind = BIND_TEXT;
			b.value = m.v;
		}
		return true;
	}
	if( idStr::Icmp( key, "visible" ) == 0 )
	{
		static const char* const tests[] = { "$v", "$v > $n", "$v < $n" };
		for( int i = 0; i < 3; i++ )
		{
			if( BindMatch( tokens, tests[i], m ) )
			{
				b.kind = BIND_SHOWN;
				b.value = m.v;
				b.test = i;
				b.than = m.n.Length() > 0 ? atof( m.n ) : 0.0f;
				return true;
			}
		}
		return true;
	}
	// the share of the way, with "out of" a number or a game value
	idStr fractions[2];
	{
		binding_t number, named;
		number.outOf = "1";
		named.outOf = "x";
		fractions[0] = Fraction( number );
		fractions[1] = Fraction( named );
	}
	if( idStr::Icmp( key, "rect" ) == 0 )
	{
		for( int way = 0; way < 4; way++ )
		{
			for( int f = 0; f < 2; f++ )
			{
				if( BindMatch( tokens, WithFraction( fillPatterns[way], fractions[f] ), m ) && ( f == 0 ? IsNumberToken( m.m ) : !IsNumberToken( m.m ) ) )
				{
					b.kind = BIND_FILL;
					b.value = m.v;
					b.outOf = m.m;
					b.way = way;
					b.full.Set( atof( m.num[0] ), atof( m.num[1] ), atof( m.num[2] ), atof( m.num[3] ) );
					return true;
				}
			}
		}
		// the older templates' bars: "x, y, "gui::v" * perPoint, h", across, out of 100
		if( BindMatch( tokens, "$0 , $1 , $v * $2 , $3", m ) )
		{
			b.kind = BIND_FILL;
			b.value = m.v;
			b.outOf = "100";
			b.way = FILL_RIGHT;
			b.full.Set( atof( m.num[0] ), atof( m.num[1] ), atof( m.num[2] ) * 100.0f, atof( m.num[3] ) );
		}
		return true;
	}
	if( idStr::Icmp( key, "forecolor" ) == 0 || idStr::Icmp( key, "backcolor" ) == 0 || idStr::Icmp( key, "matcolor" ) == 0 || idStr::Icmp( key, "bordercolor" ) == 0 )
	{
		for( int f = 0; f < 2; f++ )
		{
			if( BindMatch( tokens, idStr( "$0 , $1 , $2 , $3 * " ) + fractions[f], m ) && ( f == 0 ? IsNumberToken( m.m ) : !IsNumberToken( m.m ) ) )
			{
				b.kind = BIND_FADE;
				b.value = m.v;
				b.outOf = m.m;
				b.full.Set( atof( m.num[0] ), atof( m.num[1] ), atof( m.num[2] ), atof( m.num[3] ) );
				return true;
			}
		}
	}
	return true;
}

idStr BindingText( const binding_t& b )
{
	const idStr v = va( "\"gui::%s\"", b.value.c_str() );
	const idStr m = OutOfIsNumber( b.outOf ) ? b.outOf : idStr( va( "\"gui::%s\"", b.outOf.c_str() ) );
	idStr out;
	switch( b.kind )
	{
		case BIND_TEXT:
			return v;
		case BIND_SHOWN:
			return b.test == SHOWN_ABOVE ? idStr( va( "%s > %s", v.c_str(), BindNum( b.than ).c_str() ) ) :
				   b.test == SHOWN_BELOW ? idStr( va( "%s < %s", v.c_str(), BindNum( b.than ).c_str() ) ) : v;
		case BIND_FILL:
			out = WithFraction( fillPatterns[idMath::ClampInt( 0, 3, b.way )], Fraction( b, v, m ) );
			break;
		case BIND_FADE:
			out = idStr( "$0, $1, $2, $3 * " ) + Fraction( b, v, m );
			break;
		default:
			return b.expression;
	}
	for( int i = 0; i < 4; i++ )
	{
		out.Replace( va( "$%d", i ), BindNum( b.full[i] ) );
	}
	return out;
}

static const char* const bindKeys[] = { "text", "rect", "visible", "forecolor", "backcolor", "matcolor", "bordercolor", NULL };

void Bindings( const doc_t& doc, int window, idList<binding_t>& out )
{
	out.Clear();
	if( window < 0 || window >= doc.windows.Num() )
	{
		return;
	}
	const window_t& w = doc.windows[window];
	for( int i = 0; bindKeys[i] != NULL; i++ )
	{
		const setting_t* s = FindSetting( w, bindKeys[i] );
		binding_t b;
		if( s != NULL && ReadBinding( bindKeys[i], s->value, b ) )
		{
			out.Append( b );
		}
	}
}

bool SetBinding( doc_t& doc, int window, const binding_t& b )
{
	if( window < 0 || window >= doc.windows.Num() || b.kind == BIND_NONE || b.kind == BIND_OWN || !IsName( b.value ) ||
			( ( b.kind == BIND_FILL || b.kind == BIND_FADE ) && !OutOfIsNumber( b.outOf ) && !IsName( b.outOf ) ) )
	{
		return false;
	}
	if( ( b.kind == BIND_FILL || b.kind == BIND_FADE ) && OutOfIsNumber( b.outOf ) && atof( b.outOf ) <= 0.0f )
	{
		return false;	// out of nothing
	}
	return SetValue( doc, window, b.key, BindingText( b ) );
}

bool Unbind( doc_t& doc, int window, const char* key, const char* text )
{
	if( window < 0 || window >= doc.windows.Num() )
	{
		return false;
	}
	const setting_t* s = FindSetting( doc.windows[window], key );
	binding_t b;
	if( s == NULL || !ReadBinding( key, s->value, b ) )
	{
		return false;
	}
	switch( b.kind )
	{
		case BIND_TEXT:
			return SetValue( doc, window, key, va( "\"%s\"", text != NULL ? text : "" ) );
		case BIND_SHOWN:
			return RemoveSetting( doc, window, key );
		case BIND_FILL:
			return SetValue( doc, window, key, RectText( b.full ) );
		case BIND_FADE:
			return SetValue( doc, window, key, RectText( b.full ) );
		default:
			return false;	// written by hand: changed as text
	}
}

bool FillRect( const char* value, idVec4& full )
{
	binding_t b;
	if( ReadBinding( "rect", value, b ) && b.kind == BIND_FILL )
	{
		full = b.full;
		return true;
	}
	return false;
}
/*
===============================================================================

	Animations (3.9d4): a windowDef Anim_<Name> of onTime events, each setting and
	transitioning other windows' keys ("Panel::rect"), which stock DOOM 3 plays. Hidden,
	so it draws nothing and takes no room in a container. One that plays when told has
	notime 1 and an onNamedEvent of its own name that starts it (resetTime 0); one that
	loops starts again at its end

===============================================================================
*/

static const char* const tweenKeys[] = { "rect", "forecolor", "backcolor", "matcolor", "bordercolor", "hovercolor", "textscale", "rotate", NULL };
static const char* const stepKeys[] = { "visible", "text", NULL };

bool AnimatableKey( const char* key, bool& words )
{
	for( int i = 0; tweenKeys[i] != NULL; i++ )
	{
		if( idStr::Icmp( key, tweenKeys[i] ) == 0 )
		{
			words = false;
			return true;
		}
	}
	for( int i = 0; stepKeys[i] != NULL; i++ )
	{
		if( idStr::Icmp( key, stepKeys[i] ) == 0 )
		{
			words = true;
			return true;
		}
	}
	return false;
}

bool IsAnimWindow( const doc_t& doc, int window )
{
	return window > 0 && window < doc.windows.Num() && idStr::Icmpn( doc.windows[window].name, ANIM_PREFIX, idStr::Length( ANIM_PREFIX ) ) == 0 &&
		   doc.windows[window].name.Length() > idStr::Length( ANIM_PREFIX );
}

// an event body's statements, each as words with the quotes taken off
static void StatementWords( const char* body, idList<idStrList>& out )
{
	out.Clear();
	idStrList words;
	idStr word;
	bool quoted = false, has = false;
	for( const char* c = body;; c++ )
	{
		const bool end = *c == '\0';
		if( !end && quoted )
		{
			if( *c == '"' )
			{
				quoted = false;
				words.Append( word );
				word.Clear();
				has = false;
			}
			else
			{
				word += *c;
			}
			continue;
		}
		if( end || *c == ' ' || *c == '\t' || *c == '\r' || *c == '\n' || *c == ';' || *c == '"' )
		{
			if( has )
			{
				words.Append( word );
				word.Clear();
				has = false;
			}
			if( !end && *c == '"' )
			{
				quoted = true;
				continue;
			}
			if( ( end || *c == ';' ) && words.Num() > 0 )
			{
				out.Append( words );
				words.Clear();
			}
			if( end )
			{
				break;
			}
			continue;
		}
		word += *c;
		has = true;
	}
}

static animTrack_t* TrackFor( anim_t& a, const idStr& target )
{
	const int sep = target.Find( "::" );
	if( sep <= 0 )
	{
		return NULL;
	}
	const idStr window = target.Left( sep );
	const idStr key = target.Right( target.Length() - sep - 2 );
	bool words = false;
	if( !AnimatableKey( key, words ) )
	{
		return NULL;
	}
	for( int i = 0; i < a.tracks.Num(); i++ )
	{
		if( a.tracks[i].window.Icmp( window ) == 0 && a.tracks[i].key.Icmp( key ) == 0 )
		{
			return &a.tracks[i];
		}
	}
	animTrack_t& t = a.tracks.Alloc();
	t.window = window;
	t.key = key;
	t.track.words = words;
	t.track.label = va( "%s  %s", window.c_str(), key.c_str() );
	return &t;
}

static void PutKey( animTrack_t& t, int time, const idStr& value, Timeline::ease_t ease )
{
	for( int i = 0; i < t.track.keys.Num(); i++ )
	{
		if( t.track.keys[i].time == time )
		{
			t.track.keys[i].value = value;
			t.track.keys[i].ease = ease;
			return;
		}
	}
	Timeline::key_t k;
	k.time = time;
	k.value = value;
	k.ease = ease;
	t.track.keys.Append( k );
}

static bool ReadAnimation( const doc_t& doc, int window, anim_t& a )
{
	const window_t& w = doc.windows[window];
	a = anim_t();
	a.name = w.name.c_str() + idStr::Length( ANIM_PREFIX );
	a.window = window;
	const setting_t* notime = FindSetting( w, "notime" );
	a.plays = notime != NULL && atoi( notime->value ) != 0 ? PLAYS_TOLD : PLAYS_SHOWN;
	for( int e = 0; e < w.events.Num(); e++ )
	{
		const idStr& name = w.events[e].name;
		idList<idStrList> statements;
		StatementWords( EventBody( doc, window, e ), statements );
		if( idStr::Icmpn( name, "onNamedEvent", 12 ) == 0 )
		{
			continue;	// what starts it: written again from plays
		}
		if( idStr::Icmpn( name, "onTime", 6 ) != 0 )
		{
			a.own = true;
			continue;
		}
		const int time = atoi( name.c_str() + 6 );
		for( int s = 0; s < statements.Num(); s++ )
		{
			const idStrList& words = statements[s];
			if( words[0].Icmp( "resetTime" ) == 0 && words.Num() == 2 && atoi( words[1] ) == 0 )
			{
				a.loops = true;
				a.length = time;
				continue;
			}
			if( words[0].Icmp( "set" ) == 0 && words.Num() == 3 )
			{
				animTrack_t* t = TrackFor( a, words[1] );
				if( t == NULL )
				{
					a.own = true;
					continue;
				}
				PutKey( *t, time, words[2], Timeline::EASE_STEP );
				continue;
			}
			if( words[0].Icmp( "transition" ) == 0 && ( words.Num() == 5 || words.Num() == 7 ) )
			{
				animTrack_t* t = TrackFor( a, words[1] );
				if( t == NULL || t->track.words )
				{
					a.own = true;
					continue;
				}
				const Timeline::ease_t ease = words.Num() == 7 ? Timeline::EaseFromShares( ( float )atof( words[5] ), ( float )atof( words[6] ) ) : Timeline::EASE_LINEAR;
				bool hasStart = false;
				for( int k = 0; k < t->track.keys.Num(); k++ )
				{
					hasStart |= t->track.keys[k].time == time;
				}
				if( !hasStart )
				{
					PutKey( *t, time, words[2], Timeline::EASE_LINEAR );
				}
				PutKey( *t, time + atoi( words[4] ), words[3], ease );
				continue;
			}
			a.own = true;
		}
	}
	for( int i = 0; i < a.tracks.Num(); i++ )
	{
		Timeline::SortKeys( a.tracks[i].track );
		if( a.tracks[i].track.keys.Num() > 0 )
		{
			a.tracks[i].track.keys[0].ease = Timeline::EASE_STEP;
		}
	}
	return true;
}

void Animations( const doc_t& doc, idList<anim_t>& out )
{
	out.Clear();
	for( int i = 1; i < doc.windows.Num(); i++ )
	{
		if( IsAnimWindow( doc, i ) )
		{
			ReadAnimation( doc, i, out.Alloc() );
		}
	}
}

int FindAnimation( const idList<anim_t>& anims, const char* name )
{
	for( int i = 0; i < anims.Num(); i++ )
	{
		if( anims[i].name.Icmp( name ) == 0 )
		{
			return i;
		}
	}
	return -1;
}

// the windowDef, lines from no indent
static idStr AnimText( const anim_t& a )
{
	// statements by time
	idList<int> times;
	idList<idStrList> at;
	auto Add = [&]( int time, const idStr & statement )
	{
		int i = times.FindIndex( time );
		if( i < 0 )
		{
			int where = 0;
			while( where < times.Num() && times[where] < time )
			{
				where++;
			}
			times.Insert( time, where );
			at.Insert( idStrList(), where );
			i = where;
		}
		at[i].Append( statement );
	};
	for( int t = 0; t < a.tracks.Num(); t++ )
	{
		const animTrack_t& track = a.tracks[t];
		const idList<Timeline::key_t>& keys = track.track.keys;
		const idStr target = va( "%s::%s", track.window.c_str(), track.key.c_str() );
		for( int k = 0; k < keys.Num(); k++ )
		{
			const bool step = k == 0 || track.track.words || keys[k].ease == Timeline::EASE_STEP;
			if( step )
			{
				Add( keys[k].time, va( "set \"%s\" \"%s\" ;", target.c_str(), keys[k].value.c_str() ) );
				continue;
			}
			float accel, decel;
			Timeline::EaseShares( keys[k].ease, accel, decel );
			const int from = keys[k - 1].time;
			const idStr shares = accel > 0.0f || decel > 0.0f ? idStr( va( " \"%g\" \"%g\"", accel, decel ) ) : idStr( "" );
			Add( from, va( "transition \"%s\" \"%s\" \"%s\" \"%d\"%s ;", target.c_str(), keys[k - 1].value.c_str(), keys[k].value.c_str(), keys[k].time - from, shares.c_str() ) );
		}
	}
	if( a.loops )
	{
		Add( Max( a.length, Max( 1, Timeline::LastTime( TracksOf( a ) ) ) ), "resetTime 0 ;" );
	}
	idStr out = va( "windowDef %s%s\n{\n\trect\t\t0, 0, 0, 0\n\tvisible\t\t0\n\tnoevents\t1\n", ANIM_PREFIX, a.name.c_str() );
	if( a.plays == PLAYS_TOLD )
	{
		out += va( "\tnotime\t\t1\n\n\tonNamedEvent %s%s\n\t{\n\t\tresetTime 0 ;\n\t}\n", ANIM_PREFIX, a.name.c_str() );
	}
	for( int i = 0; i < times.Num(); i++ )
	{
		out += va( "\n\tonTime %d\n\t{\n", times[i] );
		for( int s = 0; s < at[i].Num(); s++ )
		{
			out += "\t\t" + at[i][s] + "\n";
		}
		out += "\t}\n";
	}
	out += "}\n";
	return out;
}

idList<Timeline::track_t> TracksOf( const anim_t& a )
{
	idList<Timeline::track_t> out;
	for( int i = 0; i < a.tracks.Num(); i++ )
	{
		out.Append( a.tracks[i].track );
	}
	return out;
}

bool SetAnimation( doc_t& doc, const anim_t& a )
{
	if( !IsName( a.name ) || doc.windows.Num() == 0 )
	{
		return false;
	}
	for( int i = 0; i < a.tracks.Num(); i++ )
	{
		if( FindWindow( doc, a.tracks[i].window ) < 0 )
		{
			return false;
		}
	}
	const idStr name = va( "%s%s", ANIM_PREFIX, a.name.c_str() );
	const int old = FindWindow( doc, name );
	if( old >= 0 && !RemoveWindow( doc, old ) )
	{
		return false;
	}
	return InsertWindows( doc, 0, AnimText( a ), name ) >= 0;
}

bool RemoveAnimation( doc_t& doc, const char* name )
{
	const int w = FindWindow( doc, va( "%s%s", ANIM_PREFIX, name ) );
	return w >= 0 && IsAnimWindow( doc, w ) && RemoveWindow( doc, w );
}

idStr BakeAt( const doc_t& doc, const anim_t& a, int time )
{
	doc_t copy = doc;
	// nothing plays: every animation still
	idList<anim_t> all;
	Animations( copy, all );
	for( int i = 0; i < all.Num(); i++ )
	{
		const int w = FindWindow( copy, va( "%s%s", ANIM_PREFIX, all[i].name.c_str() ) );
		if( w >= 0 )
		{
			SetValue( copy, w, "notime", "1" );
		}
	}
	// and its keys' values at the time, written where the windows are
	for( int i = 0; i < a.tracks.Num(); i++ )
	{
		const int w = FindWindow( copy, a.tracks[i].window );
		const idStr v = Timeline::ValueAt( a.tracks[i].track, time );
		if( w < 0 || v.Length() == 0 )
		{
			continue;
		}
		idVec4 n;
		const int count = Timeline::ValueNumbers( v, n );
		if( a.tracks[i].key.Icmp( "text" ) == 0 || count == 0 )
		{
			SetValue( copy, w, a.tracks[i].key, va( "\"%s\"", v.c_str() ) );
		}
		else
		{
			idStr list;
			for( int c = 0; c < count; c++ )
			{
				list += c > 0 ? ", " : "";
				list += Timeline::NumbersText( idVec4( n[c], 0, 0, 0 ), 1 );
			}
			SetValue( copy, w, a.tracks[i].key, list );
		}
	}
	return copy.text;
}

idStr PlayText( const doc_t& doc, const anim_t& a )
{
	doc_t copy = doc;
	idList<anim_t> all;
	Animations( copy, all );
	for( int i = 0; i < all.Num(); i++ )
	{
		const int w = FindWindow( copy, va( "%s%s", ANIM_PREFIX, all[i].name.c_str() ) );
		if( w >= 0 )
		{
			SetValue( copy, w, "notime", all[i].name.Icmp( a.name ) == 0 ? "0" : "1" );
		}
	}
	return copy.text;
}
}
}

#endif
