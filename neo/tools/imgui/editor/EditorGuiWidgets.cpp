/*
===========================================================================

Daedalus: GUI widgets of your own (3.9e1). See EditorGuiWidgets.h

===========================================================================
*/

#include "precompiled.h"
#pragma hdrstop

#if defined( DAEDALUS_EDITOR )

#include "EditorGuiWidgets.h"
#include "../../../ui/UserInterface.h"

namespace DaedalusEditor
{
namespace GuiWidgets
{

/*
===============================================================================

	Widget files

===============================================================================
*/

struct cached_t
{
	idStr			name;
	GuiDoc::doc_t	doc;
	int				root = -1;
	bool			found = false;
};
static idList<cached_t> cache;

idStr WidgetPath( const char* name )
{
	return va( WIDGET_FOLDER "/%s.gui", name );
}

bool IsWidgetPath( const char* path )
{
	idStr p = path;
	p.BackSlashesToSlashes();
	return p.Icmpn( WIDGET_FOLDER "/", idStr::Length( WIDGET_FOLDER "/" ) ) == 0;
}

void ListWidgets( idStrList& names )
{
	names.Clear();
	idFileList* list = fileSystem->ListFiles( WIDGET_FOLDER, ".gui", true );
	if( list != NULL )
	{
		for( int i = 0; i < list->GetNumFiles(); i++ )
		{
			idStr name = list->GetFile( i );
			name.StripPath();
			name.StripFileExtension();
			names.AddUnique( name );
		}
		fileSystem->FreeFileList( list );
	}
}

void Forget()
{
	cache.Clear();
}

// the widget's file, read once: its top window is the window called name (else the desktop's first)
static const cached_t* Load( const char* name )
{
	for( int i = 0; i < cache.Num(); i++ )
	{
		if( cache[i].name.Icmp( name ) == 0 )
		{
			return cache[i].found ? &cache[i] : NULL;
		}
	}
	cached_t& c = cache.Alloc();
	c.name = name;
	void* buffer = NULL;
	const int length = fileSystem->ReadFile( WidgetPath( name ), &buffer );
	if( length > 0 && buffer != NULL )
	{
		idStr text;
		text.Append( ( const char* )buffer, length );
		GuiDoc::Parse( c.doc, text );
		c.root = GuiDoc::FindWindow( c.doc, name );
		if( c.root < 0 && c.doc.windows.Num() > 0 && c.doc.windows[0].children.Num() > 0 )
		{
			c.root = c.doc.windows[0].children[0];
		}
		c.found = c.root > 0;
	}
	if( buffer != NULL )
	{
		fileSystem->FreeFile( buffer );
	}
	return c.found ? &c : NULL;
}

/*
===============================================================================

	Names

===============================================================================
*/

static bool IsNameChar( char c )
{
	return idStr::CharIsAlpha( c ) || idStr::CharIsNumeric( c ) || c == '_';
}

static int NameIndex( const idStrList& names, const char* name )
{
	for( int i = 0; i < names.Num(); i++ )
	{
		if( names[i].Icmp( name ) == 0 )
		{
			return i;
		}
	}
	return -1;
}

idStr RenameIn( const char* text, const idStrList& from, const idStrList& to )
{
	idStr out;
	idStr lastWord;		// the last bare word, to know a window's name and a focus key's value
	const char* c = text;
	while( *c != '\0' )
	{
		// comments as they are
		if( c[0] == '/' && c[1] == '/' )
		{
			while( *c != '\0' && *c != '\n' )
			{
				out += *c++;
			}
			continue;
		}
		if( c[0] == '/' && c[1] == '*' )
		{
			const char* end = strstr( c + 2, "*/" );
			const char* stop = end != NULL ? end + 2 : c + strlen( c );
			while( c < stop )
			{
				out += *c++;
			}
			continue;
		}
		if( *c == '"' )
		{
			// a string: "Name::key", or all of it a name after focusup / resetTime
			const char* start = ++c;
			while( *c != '\0' && *c != '"' )
			{
				c++;
			}
			idStr s( start, 0, ( int )( c - start ) );
			if( *c == '"' )
			{
				c++;
			}
			const int colons = s.Find( "::" );
			if( colons > 0 )
			{
				const int n = NameIndex( from, s.Left( colons ) );
				if( n >= 0 )
				{
					s = to[n] + s.Right( s.Length() - colons );
				}
			}
			else if( lastWord.Icmpn( "focus", 5 ) == 0 || lastWord.Icmp( "resetTime" ) == 0 )
			{
				const int n = NameIndex( from, s );
				if( n >= 0 )
				{
					s = to[n];
				}
			}
			out += '"';
			out += s;
			out += '"';
			continue;
		}
		if( IsNameChar( *c ) )
		{
			const char* start = c;
			while( IsNameChar( *c ) )
			{
				c++;
			}
			idStr word( start, 0, ( int )( c - start ) );
			if( GuiDoc::IsWindowKind( lastWord ) )
			{
				const int n = NameIndex( from, word );
				if( n >= 0 )
				{
					word = to[n];
				}
			}
			out += word;
			lastWord = word;
			continue;
		}
		if( *c == ';' || *c == '{' || *c == '}' )
		{
			lastWord.Clear();
		}
		out += *c++;
	}
	return out;
}

// the window and every window in it, in file order
static void Subtree( const GuiDoc::doc_t& doc, int window, idList<int>& out )
{
	out.Append( window );
	for( int i = 0; i < doc.windows[window].children.Num(); i++ )
	{
		Subtree( doc, doc.windows[window].children[i], out );
	}
}

static idStr Unquoted( const char* value )
{
	idStr v = value;
	v.StripTrailingWhitespace();
	v.StripQuotes();
	return v;
}

idStr WidgetOf( const GuiDoc::doc_t& doc, int window )
{
	if( window <= 0 || window >= doc.windows.Num() )
	{
		return "";
	}
	const GuiDoc::setting_t* s = GuiDoc::FindSetting( doc.windows[window], "widget" );
	return s != NULL ? Unquoted( s->value ) : idStr();
}

int CopyOf( const GuiDoc::doc_t& doc, int window )
{
	for( int w = window; w > 0 && w < doc.windows.Num(); w = doc.windows[w].parent )
	{
		if( WidgetOf( doc, w ).Length() > 0 )
		{
			return w;
		}
	}
	return -1;
}

void Overrides( const GuiDoc::doc_t& doc, int copy, idStrList& entries )
{
	entries.Clear();
	const GuiDoc::setting_t* s = copy > 0 && copy < doc.windows.Num() ? GuiDoc::FindSetting( doc.windows[copy], "overrides" ) : NULL;
	if( s == NULL )
	{
		return;
	}
	idStrList parts;
	idStr all = Unquoted( s->value );
	int at = 0;
	while( at <= all.Length() )
	{
		int end = all.Find( ';', at );
		if( end < 0 )
		{
			end = all.Length();
		}
		idStr part = all.Mid( at, end - at );
		part.StripLeading( ' ' );
		part.StripTrailing( ' ' );
		if( part.Length() > 0 )
		{
			entries.AddUnique( part );
		}
		at = end + 1;
	}
}

// the widget's name for a copy's window: "" for the copy itself, "Label" for Copy_Label
static idStr PartOf( const GuiDoc::doc_t& doc, int copy, int window )
{
	if( window == copy )
	{
		return "";
	}
	const idStr& c = doc.windows[copy].name;
	const idStr& n = doc.windows[window].name;
	if( n.Length() > c.Length() + 1 && n.Icmpn( c, c.Length() ) == 0 && n[c.Length()] == '_' )
	{
		return n.Right( n.Length() - c.Length() - 1 );
	}
	return n;
}

void OverridesOf( const GuiDoc::doc_t& doc, int window, idStrList& entries )
{
	entries.Clear();
	const int copy = CopyOf( doc, window );
	if( copy < 0 )
	{
		return;
	}
	idStrList all;
	Overrides( doc, copy, all );
	const idStr part = PartOf( doc, copy, window );
	for( int i = 0; i < all.Num(); i++ )
	{
		const idStr& e = all[i];
		if( e[0] == '+' || e[0] == '-' )
		{
			if( part.Length() > 0 && e.Right( e.Length() - 1 ).Icmp( part ) == 0 )
			{
				entries.Append( e );
			}
			continue;
		}
		const int dot = e.Find( '.' );
		const idStr owner = dot >= 0 ? e.Left( dot ) : idStr();
		if( owner.Icmp( part ) == 0 )
		{
			entries.Append( e );
		}
	}
}

idStr EntryWords( const char* entry )
{
	idStr e = entry;
	if( e[0] == '+' )
	{
		return va( "%s, added here", e.c_str() + 1 );
	}
	if( e[0] == '-' )
	{
		return va( "%s, taken away here", e.c_str() + 1 );
	}
	const int dot = e.Find( '.' );
	const idStr owner = dot >= 0 ? e.Left( dot ) : idStr();
	idStr what = dot >= 0 ? e.Right( e.Length() - dot - 1 ) : e;
	if( what.Icmpn( "on", 2 ) == 0 )
	{
		what = va( "what %s does", what.c_str() );
	}
	else if( what.Icmpn( "state ", 6 ) == 0 )
	{
		what = va( "its %s look", what.c_str() + 6 );
	}
	return owner.Length() ? idStr( va( "%s's %s", owner.c_str(), what.c_str() ) ) : what;
}

static bool WriteOverrides( GuiDoc::doc_t& doc, int copy, const idStrList& entries )
{
	idStr all;
	for( int i = 0; i < entries.Num(); i++ )
	{
		if( i > 0 )
		{
			all += "; ";
		}
		all += entries[i];
	}
	const GuiDoc::setting_t* s = GuiDoc::FindSetting( doc.windows[copy], "overrides" );
	if( all.Length() == 0 )
	{
		return s != NULL && GuiDoc::RemoveSetting( doc, copy, "overrides" );
	}
	if( s != NULL && Unquoted( s->value ) == all )
	{
		return false;
	}
	return GuiDoc::SetValue( doc, copy, "overrides", va( "\"%s\"", all.c_str() ) );
}

/*
===============================================================================

	A copy's text

===============================================================================
*/

// a window's block as written, from its kind to its closing brace, indented from nothing (its own indent
// taken off every line); lines of only spaces left empty
static idStr Block( const GuiDoc::doc_t& doc, int window )
{
	const GuiDoc::window_t& w = doc.windows[window];
	int lineStart = w.start;
	while( lineStart > 0 && doc.text[lineStart - 1] != '\n' )
	{
		lineStart--;
	}
	const idStr indent = doc.text.Mid( lineStart, w.start - lineStart );
	idStr raw = doc.text.Mid( w.start, w.close + 1 - w.start );
	raw.Replace( "\r\n", "\n" );
	idStr out;
	int at = 0;
	bool first = true;
	while( at < raw.Length() )
	{
		int end = raw.Find( '\n', at );
		if( end < 0 )
		{
			end = raw.Length();
		}
		idStr line = raw.Mid( at, end - at );
		if( !first && indent.Length() > 0 && line.Cmpn( indent, indent.Length() ) == 0 )
		{
			line = line.Right( line.Length() - indent.Length() );
		}
		bool blank = true;
		for( int i = 0; i < line.Length() && blank; i++ )
		{
			blank = line[i] == ' ' || line[i] == '\t';
		}
		if( blank )
		{
			line.Clear();
		}
		out += line;
		if( end < raw.Length() )
		{
			out += '\n';
		}
		first = false;
		at = end + 1;
	}
	return out;
}

// the names a copy's windows get: Copy, Copy_Label...
static void CopyNames( const cached_t& widget, const char* copyName, idStrList& from, idStrList& to )
{
	idList<int> windows;
	Subtree( widget.doc, widget.root, windows );
	from.Clear();
	to.Clear();
	for( int i = 0; i < windows.Num(); i++ )
	{
		from.Append( widget.doc.windows[windows[i]].name );
		to.Append( i == 0 ? idStr( copyName ) : idStr( va( "%s_%s", copyName, widget.doc.windows[windows[i]].name.c_str() ) ) );
	}
}

// the widget's block as a copy: renamed, at rect, marked
static idStr CopyText( const cached_t& widget, const char* copyName, const idVec4& rect )
{
	idStrList from, to;
	CopyNames( widget, copyName, from, to );
	GuiDoc::doc_t d;
	GuiDoc::Parse( d, RenameIn( Block( widget.doc, widget.root ), from, to ) );
	if( d.windows.Num() == 0 )
	{
		return "";
	}
	GuiDoc::SetValue( d, 0, "rect", GuiDoc::RectText( rect ) );
	GuiDoc::RemoveSetting( d, 0, "overrides" );
	GuiDoc::SetFirst( d, 0, "widget", va( "\"%s\"", widget.name.c_str() ) );
	return d.text;
}

// the styles the widget uses that the file hasn't: added
static void CopyStyles( GuiDoc::doc_t& doc, const cached_t& widget )
{
	for( int s = 0; s < widget.doc.styles.Num(); s++ )
	{
		const GuiDoc::window_t& style = widget.doc.styles[s];
		if( GuiDoc::FindStyle( doc, style.name ) >= 0 )
		{
			continue;
		}
		const int made = GuiDoc::AddStyle( doc, style.name );
		for( int k = 0; k < style.settings.Num() && made >= 0; k++ )
		{
			GuiDoc::SetStyleValue( doc, GuiDoc::FindStyle( doc, style.name ), style.settings[k].key, style.settings[k].value );
		}
	}
}

/*
===============================================================================

	Overrides: what a copy changed

===============================================================================
*/

static idStr Squeezed( const char* text )
{
	// whitespace doesn't make a change
	idStr out;
	bool space = false;
	for( const char* c = text; *c != '\0'; c++ )
	{
		const bool white = *c == ' ' || *c == '\t' || *c == '\r' || *c == '\n';
		if( white )
		{
			space = out.Length() > 0;
			continue;
		}
		if( space )
		{
			out += ' ';
			space = false;
		}
		out += *c;
	}
	return out;
}

static idStr LookText( const GuiDoc::doc_t& doc, int look )
{
	idStr t;
	for( int k = 0; look >= 0 && k < doc.looks[look].settings.Num(); k++ )
	{
		t += va( "%s %s;", doc.looks[look].settings[k].key.c_str(), Squeezed( doc.looks[look].settings[k].value ).c_str() );
	}
	return t;
}

static bool KeyIsCopyOwn( const char* key )
{
	return idStr::Icmp( key, "widget" ) == 0 || idStr::Icmp( key, "overrides" ) == 0;
}

// how window a (in doc a) differs from b (in doc b): entries with prefix
static void Differ( const GuiDoc::doc_t& da, int a, const GuiDoc::doc_t& db, int b, const char* prefix, bool top, idStrList& out )
{
	const GuiDoc::window_t& wa = da.windows[a];
	const GuiDoc::window_t& wb = db.windows[b];
	idStrList keys;
	for( int i = 0; i < wa.settings.Num(); i++ )
	{
		keys.AddUnique( wa.settings[i].key );
	}
	for( int i = 0; i < wb.settings.Num(); i++ )
	{
		keys.AddUnique( wb.settings[i].key );
	}
	for( int i = 0; i < keys.Num(); i++ )
	{
		if( KeyIsCopyOwn( keys[i] ) )
		{
			continue;
		}
		const GuiDoc::setting_t* sa = GuiDoc::FindSetting( wa, keys[i] );
		const GuiDoc::setting_t* sb = GuiDoc::FindSetting( wb, keys[i] );
		bool differs = ( sa == NULL ) != ( sb == NULL ) || ( sa != NULL && Squeezed( sa->value ) != Squeezed( sb->value ) );
		if( differs && top && keys[i].Icmp( "rect" ) == 0 && sa != NULL && sb != NULL )
		{
			// where a copy is is its own: only its size can differ
			idVec4 ra, rb;
			differs = !GuiDoc::ParseRect( sa->value, ra ) || !GuiDoc::ParseRect( sb->value, rb ) || ra.z != rb.z || ra.w != rb.w;
		}
		if( differs )
		{
			out.AddUnique( va( "%s%s", prefix, keys[i].c_str() ) );
		}
	}
	idStrList events;
	for( int i = 0; i < wa.events.Num(); i++ )
	{
		events.AddUnique( wa.events[i].name );
	}
	for( int i = 0; i < wb.events.Num(); i++ )
	{
		events.AddUnique( wb.events[i].name );
	}
	for( int i = 0; i < events.Num(); i++ )
	{
		const int ea = GuiDoc::FindEvent( wa, events[i] );
		const int eb = GuiDoc::FindEvent( wb, events[i] );
		if( ( ea < 0 ) != ( eb < 0 ) || ( ea >= 0 && Squeezed( GuiDoc::EventBody( da, a, ea ) ) != Squeezed( GuiDoc::EventBody( db, b, eb ) ) ) )
		{
			out.AddUnique( va( "%s%s", prefix, events[i].c_str() ) );
		}
	}
	for( int l = 0; l < idWindow::LOOK_COUNT; l++ )
	{
		const char* look = idWindow::LookWord( l );
		if( LookText( da, GuiDoc::FindLook( da, a, look ) ) != LookText( db, GuiDoc::FindLook( db, b, look ) ) )
		{
			out.AddUnique( va( "%sstate %s", prefix, look ) );
		}
	}
}

// the copy as the widget would make it now, read into fresh (its top window 0)
static bool Fresh( const GuiDoc::doc_t& doc, int copy, const cached_t& widget, bool ownSize, GuiDoc::doc_t& fresh )
{
	idVec4 rect( 0, 0, 0, 0 );
	const GuiDoc::setting_t* r = GuiDoc::FindSetting( doc.windows[copy], "rect" );
	idVec4 own;
	const bool known = r != NULL && GuiDoc::ParseRect( r->value, own );
	idVec4 size( 0, 0, 0, 0 );
	const GuiDoc::setting_t* wr = GuiDoc::FindSetting( widget.doc.windows[widget.root], "rect" );
	if( wr == NULL || !GuiDoc::ParseRect( wr->value, size ) )
	{
		size = own;
	}
	rect.Set( known ? own.x : 0, known ? own.y : 0, ownSize && known ? own.z : size.z, ownSize && known ? own.w : size.w );
	fresh = GuiDoc::doc_t();
	return GuiDoc::Parse( fresh, CopyText( widget, doc.windows[copy].name, rect ) ) && fresh.windows.Num() > 0;
}

static void DiffCopy( const GuiDoc::doc_t& doc, int copy, const GuiDoc::doc_t& fresh, idStrList& out )
{
	idList<int> mine, theirs;
	Subtree( doc, copy, mine );
	Subtree( fresh, 0, theirs );
	for( int i = 0; i < mine.Num(); i++ )
	{
		const idStr part = PartOf( doc, copy, mine[i] );
		const int match = GuiDoc::FindWindow( fresh, doc.windows[mine[i]].name );
		if( match < 0 )
		{
			// added here, only the top one of what was added
			const int parent = doc.windows[mine[i]].parent;
			if( parent == copy || GuiDoc::FindWindow( fresh, doc.windows[parent].name ) >= 0 )
			{
				out.AddUnique( va( "+%s", part.c_str() ) );
			}
			continue;
		}
		Differ( doc, mine[i], fresh, match, part.Length() ? va( "%s.", part.c_str() ) : "", i == 0, out );
	}
	for( int i = 1; i < theirs.Num(); i++ )
	{
		if( GuiDoc::FindWindow( doc, fresh.windows[theirs[i]].name ) < 0 )
		{
			const int parent = fresh.windows[theirs[i]].parent;
			if( parent == 0 || GuiDoc::FindWindow( doc, fresh.windows[parent].name ) >= 0 )
			{
				out.AddUnique( va( "-%s", PartOf( fresh, 0, theirs[i] ).c_str() ) );
			}
		}
	}
}

bool NoteOverrides( GuiDoc::doc_t& doc )
{
	bool changed = false;
	for( int w = 1; w < doc.windows.Num(); w++ )
	{
		const idStr widgetName = WidgetOf( doc, w );
		const cached_t* widget = widgetName.Length() ? Load( widgetName ) : NULL;
		if( widget == NULL )
		{
			continue;
		}
		idStrList entries;
		Overrides( doc, w, entries );
		GuiDoc::doc_t fresh;
		if( !Fresh( doc, w, *widget, entries.FindIndex( "rect" ) >= 0, fresh ) )
		{
			continue;
		}
		idStrList found;
		DiffCopy( doc, w, fresh, found );
		const int before = entries.Num();
		for( int i = 0; i < found.Num(); i++ )
		{
			entries.AddUnique( found[i] );
		}
		if( entries.Num() != before && WriteOverrides( doc, w, entries ) )
		{
			changed = true;
		}
	}
	return changed;
}

/*
===============================================================================

	Making, stamping and bringing up to date

===============================================================================
*/

bool MakeWidget( GuiDoc::doc_t& doc, int window, const char* name, idStr& why )
{
	if( window <= 0 || window >= doc.windows.Num() || GuiDoc::IsAnimWindow( doc, window ) )
	{
		why = "pick a window on the screen first";
		return false;
	}
	if( name == NULL || !( idStr::CharIsAlpha( name[0] ) || name[0] == '_' ) )
	{
		why = "a widget's name starts with a letter";
		return false;
	}
	for( const char* c = name; *c != '\0'; c++ )
	{
		if( !IsNameChar( *c ) )
		{
			why = "a widget's name is letters, numbers and _";
			return false;
		}
	}
	idStrList have;
	ListWidgets( have );
	if( NameIndex( have, name ) >= 0 )
	{
		why = va( "there's a widget called %s already", name );
		return false;
	}
	if( CopyOf( doc, window ) >= 0 )
	{
		why = va( "it's in a %s already: make one from the widget's own file", WidgetOf( doc, CopyOf( doc, window ) ).c_str() );
		return false;
	}
	// the widget's own windows: as they're called now, without the copy's name in front
	const idStr copyName = doc.windows[window].name;
	idList<int> windows;
	Subtree( doc, window, windows );
	idStrList from, widgetNames, copyNames;
	for( int i = 0; i < windows.Num(); i++ )
	{
		const idStr& n = doc.windows[windows[i]].name;
		idStr own = i == 0 ? idStr( name ) : n;
		if( i > 0 && own.Length() > copyName.Length() + 1 && own.Icmpn( copyName, copyName.Length() ) == 0 && own[copyName.Length()] == '_' )
		{
			own = own.Right( own.Length() - copyName.Length() - 1 );
		}
		from.Append( n );
		widgetNames.Append( own );
		copyNames.Append( i == 0 ? copyName : idStr( va( "%s_%s", copyName.c_str(), own.c_str() ) ) );
	}
	for( int i = 1; i < copyNames.Num(); i++ )
	{
		const int other = GuiDoc::FindWindow( doc, copyNames[i] );
		if( other >= 0 && windows.FindIndex( other ) < 0 )
		{
			why = va( "another window is called %s", copyNames[i].c_str() );
			return false;
		}
	}
	// the widget's file: a GUI with it in the middle, and the styles it uses
	GuiDoc::doc_t block;
	GuiDoc::Parse( block, RenameIn( Block( doc, window ), from, widgetNames ) );
	idVec4 rect( 0, 0, 160, 48 );
	const GuiDoc::setting_t* r = GuiDoc::FindSetting( block.windows[0], "rect" );
	if( r != NULL )
	{
		GuiDoc::ParseRect( r->value, rect );
	}
	GuiDoc::SetValue( block, 0, "rect", GuiDoc::RectText( idVec4( idMath::Floor( ( 640.0f - rect.z ) * 0.5f ), idMath::Floor( ( 480.0f - rect.w ) * 0.5f ), rect.z, rect.w ) ) );
	idStr text = DAEDALUS_GUI_LINE "\n";
	text += va( "// The widget %s, made in the GUI panel. Change it here: every copy follows, except what a copy changed.\n", name );
	idStrList styles;
	for( int i = 0; i < windows.Num(); i++ )
	{
		const idStr style = GuiDoc::StyleNameOf( doc, windows[i] );
		if( style.Length() && GuiDoc::FindStyle( doc, style ) >= 0 )
		{
			styles.AddUnique( style );
		}
	}
	for( int i = 0; i < styles.Num(); i++ )
	{
		const GuiDoc::window_t& s = doc.styles[GuiDoc::FindStyle( doc, styles[i] )];
		text += doc.text.Mid( s.start, s.close + 1 - s.start );
		text += "\n";
	}
	text += "windowDef Desktop\n{\n\trect\t\t0, 0, 640, 480\n\tbackcolor\t0.06, 0.08, 0.1, 1\n\tmenugui\t\t0\n\n";
	// indented one step
	idStr body = block.text;
	body.Replace( "\r\n", "\n" );
	idStr indented = "\t";
	for( int i = 0; i < body.Length(); i++ )
	{
		indented += body[i];
		if( body[i] == '\n' && i + 1 < body.Length() )
		{
			indented += '\t';
		}
	}
	text += indented;
	if( text[text.Length() - 1] != '\n' )
	{
		text += "\n";
	}
	text += "}\n";
	const idStr path = WidgetPath( name );
	if( fileSystem->WriteFile( path, text.c_str(), text.Length(), "fs_basepath" ) != text.Length() )
	{
		why = va( "couldn't write %s", path.c_str() );
		return false;
	}
	Forget();
	// the window becomes its first copy: its windows renamed (and what refers to them), marked
	bool renames = false;
	for( int i = 0; i < from.Num(); i++ )
	{
		renames |= from[i] != copyNames[i];
	}
	if( renames )
	{
		const idStr renamed = RenameIn( doc.text, from, copyNames );
		GuiDoc::Parse( doc, renamed );
	}
	const int copy = GuiDoc::FindWindow( doc, copyName );
	if( copy < 0 || !GuiDoc::SetFirst( doc, copy, "widget", va( "\"%s\"", name ) ) )
	{
		why = "couldn't mark it as a copy";
		return false;
	}
	return true;
}

int StampWidget( GuiDoc::doc_t& doc, int parent, const char* name, float x, float y, idStr& why )
{
	const cached_t* widget = Load( name );
	if( widget == NULL )
	{
		why = va( "no widget %s", name );
		return -1;
	}
	if( parent < 0 || parent >= doc.windows.Num() )
	{
		parent = 0;
	}
	// a name for the copy whose windows' names are all free
	idStr copyName;
	idStrList from, to;
	for( int n = 1; n < 1000; n++ )
	{
		copyName = n == 1 ? idStr( name ) : idStr( va( "%s%d", name, n ) );
		CopyNames( *widget, copyName, from, to );
		bool free = true;
		for( int i = 0; i < to.Num() && free; i++ )
		{
			free = GuiDoc::FindWindow( doc, to[i] ) < 0;
		}
		if( free )
		{
			break;
		}
	}
	idVec4 size( 0, 0, 160, 48 );
	const GuiDoc::setting_t* r = GuiDoc::FindSetting( widget->doc.windows[widget->root], "rect" );
	if( r != NULL )
	{
		GuiDoc::ParseRect( r->value, size );
	}
	const GuiDoc::window_t& p = doc.windows[parent];
	const idVec4 at = p.rectKnown ? p.absolute : idVec4( 0, 0, 640, 480 );
	const float left = idMath::ClampFloat( 0.0f, Max( 0.0f, at.z - size.z ), x - at.x - size.z * 0.5f );
	const float top = idMath::ClampFloat( 0.0f, Max( 0.0f, at.w - size.w ), y - at.y - size.w * 0.5f );
	CopyStyles( doc, *widget );
	parent = GuiDoc::FindWindow( doc, p.name );
	const int made = GuiDoc::InsertWindows( doc, parent, CopyText( *widget, copyName, idVec4( idMath::Floor( left ), idMath::Floor( top ), size.z, size.w ) ), copyName );
	if( made < 0 )
	{
		why = va( "couldn't put a %s in", name );
	}
	return made;
}

// what a copy changed, kept to be written in again
struct kept_t
{
	idStr		entry;
	idStr		window;		// the copy's window it's in
	idStr		what;		// key, event or look word
	int			kind = 0;	// 0 key, 1 event, 2 look, 3 added window, 4 taken away
	bool		had = false;
	idStr		value;		// a key's value; an event's body; an added window's block
	idStrList	keys, values;	// a look's
	idStr		parent;		// an added window's
};

bool Sync( GuiDoc::doc_t& doc, int copy, idStr& report )
{
	const idStr widgetName = WidgetOf( doc, copy );
	const cached_t* widget = widgetName.Length() ? Load( widgetName ) : NULL;
	if( widget == NULL )
	{
		if( widgetName.Length() )
		{
			report += va( "%s: no widget %s (it keeps what it is)\n", doc.windows[copy].name.c_str(), widgetName.c_str() );
		}
		return false;
	}
	const idStr copyName = doc.windows[copy].name;
	idStrList entries;
	Overrides( doc, copy, entries );
	// what it changed, as it is now
	idList<kept_t> kept;
	for( int i = 0; i < entries.Num(); i++ )
	{
		const idStr& e = entries[i];
		kept_t k;
		k.entry = e;
		if( e[0] == '+' || e[0] == '-' )
		{
			k.kind = e[0] == '+' ? 3 : 4;
			k.window = va( "%s_%s", copyName.c_str(), e.c_str() + 1 );
			const int w = GuiDoc::FindWindow( doc, k.window );
			if( k.kind == 3 && w >= 0 )
			{
				k.had = true;
				k.value = Block( doc, w );
				k.parent = doc.windows[doc.windows[w].parent].name;
			}
			kept.Append( k );
			continue;
		}
		const int dot = e.Find( '.' );
		k.window = dot >= 0 ? idStr( va( "%s_%s", copyName.c_str(), e.Left( dot ).c_str() ) ) : copyName;
		k.what = dot >= 0 ? e.Right( e.Length() - dot - 1 ) : e;
		const int w = GuiDoc::FindWindow( doc, k.window );
		if( w < 0 )
		{
			continue;
		}
		if( k.what.Icmpn( "state ", 6 ) == 0 )
		{
			k.kind = 2;
			const int look = GuiDoc::FindLook( doc, w, k.what.c_str() + 6 );
			for( int s = 0; look >= 0 && s < doc.looks[look].settings.Num(); s++ )
			{
				k.keys.Append( doc.looks[look].settings[s].key );
				k.values.Append( doc.looks[look].settings[s].value );
			}
		}
		else if( k.what.Icmpn( "on", 2 ) == 0 )
		{
			k.kind = 1;
			const int ev = GuiDoc::FindEvent( doc.windows[w], k.what );
			k.had = ev >= 0;
			k.value = k.had ? GuiDoc::EventBody( doc, w, ev ) : idStr();
		}
		else
		{
			const GuiDoc::setting_t* s = GuiDoc::FindSetting( doc.windows[w], k.what );
			k.had = s != NULL;
			k.value = k.had ? s->value : idStr();
		}
		kept.Append( k );
	}
	GuiDoc::doc_t fresh;
	if( !Fresh( doc, copy, *widget, entries.FindIndex( "rect" ) >= 0, fresh ) )
	{
		return false;
	}
	const idStr before = doc.text;
	// the copy made again where it was
	const int parent = doc.windows[copy].parent;
	const idStr parentName = doc.windows[parent].name;
	const int order = doc.windows[parent].children.FindIndex( copy );
	CopyStyles( doc, *widget );
	GuiDoc::RemoveWindow( doc, GuiDoc::FindWindow( doc, copyName ) );
	const int made = GuiDoc::InsertWindows( doc, GuiDoc::FindWindow( doc, parentName ), fresh.text, copyName );
	if( made < 0 )
	{
		GuiDoc::Parse( doc, before );
		report += va( "%s: couldn't be made again from %s\n", copyName.c_str(), widgetName.c_str() );
		return false;
	}
	GuiDoc::MoveWindowOrder( doc, made, order );
	// and what it changed, written in again
	for( int i = 0; i < kept.Num(); i++ )
	{
		const kept_t& k = kept[i];
		if( k.kind == 3 )
		{
			const int p = GuiDoc::FindWindow( doc, k.parent );
			if( k.had && p >= 0 )
			{
				GuiDoc::InsertWindows( doc, p, k.value, k.window );
			}
			continue;
		}
		const int w = GuiDoc::FindWindow( doc, k.window );
		if( w < 0 )
		{
			continue;
		}
		if( k.kind == 4 )
		{
			GuiDoc::RemoveWindow( doc, w );
		}
		else if( k.kind == 2 )
		{
			const char* look = k.what.c_str() + 6;
			const int at = GuiDoc::FindLook( doc, w, look );
			idStrList old;
			for( int s = 0; at >= 0 && s < doc.looks[at].settings.Num(); s++ )
			{
				old.Append( doc.looks[at].settings[s].key );
			}
			for( int s = 0; s < old.Num(); s++ )
			{
				GuiDoc::SetLookValue( doc, GuiDoc::FindWindow( doc, k.window ), look, old[s], NULL );
			}
			for( int s = 0; s < k.keys.Num(); s++ )
			{
				GuiDoc::SetLookValue( doc, GuiDoc::FindWindow( doc, k.window ), look, k.keys[s], k.values[s] );
			}
		}
		else if( k.kind == 1 )
		{
			idStrList statements;
			if( k.had )
			{
				idStr body = k.value;
				body.Replace( "\r\n", "\n" );
				int at = 0;
				while( at < body.Length() )
				{
					int end = body.Find( '\n', at );
					if( end < 0 )
					{
						end = body.Length();
					}
					idStr line = body.Mid( at, end - at );
					line.StripLeading( '\t' );
					line.StripLeading( ' ' );
					line.StripTrailingWhitespace();
					if( line.Length() )
					{
						statements.Append( line );
					}
					at = end + 1;
				}
				if( statements.Num() == 0 )
				{
					statements.Append( "" );
				}
			}
			GuiDoc::SetEvent( doc, w, k.what, statements );
		}
		else if( k.had )
		{
			GuiDoc::SetValue( doc, w, k.what, k.value );
		}
		else
		{
			GuiDoc::RemoveSetting( doc, w, k.what );
		}
	}
	const int now = GuiDoc::FindWindow( doc, copyName );
	if( now >= 0 )
	{
		WriteOverrides( doc, now, entries );
	}
	return doc.text != before;
}

int SyncAll( GuiDoc::doc_t& doc, idStr& report )
{
	idStrList copies;
	for( int w = 1; w < doc.windows.Num(); w++ )
	{
		if( WidgetOf( doc, w ).Length() > 0 )
		{
			copies.Append( doc.windows[w].name );
		}
	}
	int changed = 0;
	for( int i = 0; i < copies.Num(); i++ )
	{
		const int w = GuiDoc::FindWindow( doc, copies[i] );
		if( w > 0 && Sync( doc, w, report ) )
		{
			changed++;
			report += va( "%s brought up to date with %s\n", copies[i].c_str(), WidgetOf( doc, GuiDoc::FindWindow( doc, copies[i] ) ).c_str() );
		}
	}
	return changed;
}

bool Revert( GuiDoc::doc_t& doc, int copy, const char* entry )
{
	idStrList entries;
	Overrides( doc, copy, entries );
	const int at = entries.FindIndex( entry );
	if( at < 0 )
	{
		return false;
	}
	entries.RemoveIndex( at );
	const idStr name = doc.windows[copy].name;
	if( entries.Num() == 0 )
	{
		GuiDoc::RemoveSetting( doc, copy, "overrides" );
	}
	else
	{
		WriteOverrides( doc, copy, entries );
	}
	idStr report;
	Sync( doc, GuiDoc::FindWindow( doc, name ), report );
	return true;
}

bool Unlink( GuiDoc::doc_t& doc, int copy )
{
	if( WidgetOf( doc, copy ).Length() == 0 )
	{
		return false;
	}
	const idStr name = doc.windows[copy].name;
	GuiDoc::RemoveSetting( doc, copy, "overrides" );
	return GuiDoc::RemoveSetting( doc, GuiDoc::FindWindow( doc, name ), "widget" );
}

}
}

#endif
