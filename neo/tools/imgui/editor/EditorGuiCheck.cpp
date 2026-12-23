/*
===========================================================================

Daedalus: checks on a GUI (decision record 0010, 3.9f2). See EditorGuiCheck.h.

===========================================================================
*/

#include "precompiled.h"
#pragma hdrstop

#if defined( DAEDALUS_EDITOR )
#include "EditorGuiCheck.h"
#include "EditorGui.h"
#include "../../../ui/UserInterface.h"
#include "../../../ui/Window.h"
#include "../../../ui/UserInterfaceLocal.h"

namespace DaedalusEditor
{
namespace GuiCheck
{

// DOOM 3 draws text at textscale 0.35 when a window doesn't say; below this it's hard to read from a sofa
static const float SMALL_TEXT = 0.18f;
// WCAG's least for large text; 4.5 is better
static const float LOW_CONTRAST = 3.0f;

static bool IsDaedalus( const GuiDoc::doc_t& doc )
{
	return idStr::Icmpn( doc.text, DAEDALUS_GUI_LINE, idStr::Length( DAEDALUS_GUI_LINE ) ) == 0;
}

// a value as plain numbers ("1, 0.85, 0.3, 1"); false for an expression or a game value
static bool Numbers( const GuiDoc::setting_t* s, float* out, int count )
{
	if( s == NULL )
	{
		return false;
	}
	idStr v = s->value;
	v.StripQuotes();
	for( int i = 0; i < v.Length(); i++ )
	{
		const char c = v[i];
		if( !( ( c >= '0' && c <= '9' ) || c == '.' || c == ',' || c == ' ' || c == '-' || c == '\t' ) )
		{
			return false;
		}
	}
	idLexer src( v.c_str(), v.Length(), "guicheck", LEXFL_NOERRORS | LEXFL_NOWARNINGS );
	for( int i = 0; i < count; i++ )
	{
		idToken t;
		if( !src.ReadToken( &t ) )
		{
			return false;
		}
		if( t == "," && !src.ReadToken( &t ) )
		{
			return false;
		}
		bool negative = false;
		if( t == "-" )
		{
			negative = true;
			if( !src.ReadToken( &t ) )
			{
				return false;
			}
		}
		if( t.type != TT_NUMBER )
		{
			return false;
		}
		out[i] = negative ? -t.GetFloatValue() : t.GetFloatValue();
	}
	return true;
}

static float Luminance( const float* c )
{
	float l[3];
	for( int i = 0; i < 3; i++ )
	{
		const float v = idMath::ClampFloat( 0.0f, 1.0f, c[i] );
		l[i] = v <= 0.03928f ? v / 12.92f : idMath::Pow( ( v + 0.055f ) / 1.055f, 2.4f );
	}
	return 0.2126f * l[0] + 0.7152f * l[1] + 0.0722f * l[2];
}

static idStr ColourWords( const float* c )
{
	return va( "%g, %g, %g", c[0], c[1], c[2] );
}

static bool HasText( const GuiDoc::doc_t& doc, int w )
{
	const GuiDoc::setting_t* text = GuiDoc::Effective( doc, w, "text" );
	if( text == NULL )
	{
		return false;
	}
	idStr v = text->value;
	v.StripQuotes();
	v.StripTrailingWhitespace();
	return v.Length() > 0;
}

// what's behind a window's text: its own backcolor when solid enough, else the nearest window it's in that
// has one. false when a picture or the game itself is behind it (nothing to compare with)
static bool Behind( const GuiDoc::doc_t& doc, int w, float* colour )
{
	for( int at = w; at >= 0; at = doc.windows[at].parent )
	{
		float c[4];
		if( Numbers( GuiDoc::Effective( doc, at, "backcolor" ), c, 4 ) && c[3] >= 0.5f )
		{
			colour[0] = c[0];
			colour[1] = c[1];
			colour[2] = c[2];
			return true;
		}
		if( GuiDoc::Effective( doc, at, "background" ) != NULL )
		{
			return false;
		}
	}
	return false;
}

// the GUI's own scripts set it (set "gui::name" ...)
static bool SetHere( const GuiDoc::doc_t& doc, const char* name )
{
	idStr text = doc.text;
	text.ToLower();
	idStr n = name;
	n.ToLower();
	return text.Find( va( "set \"gui::%s\"", n.c_str() ) ) >= 0 || text.Find( va( "set gui::%s", n.c_str() ) ) >= 0 ||
		   text.Find( va( "set \t\"gui::%s\"", n.c_str() ) ) >= 0;
}

// something moves it or shows it: it may be off the screen on purpose (it slides in)
static bool MovedBySomething( const GuiDoc::doc_t& doc, const idStr& window )
{
	idStr text = doc.text;
	text.ToLower();
	idStr n = window;
	n.ToLower();
	return text.Find( va( "%s::rect", n.c_str() ) ) >= 0 || text.Find( va( "%s::visible", n.c_str() ) ) >= 0;
}

// a negative width or height mirrors the picture (DOOM 3 does it for shadows and corners): the same place
static bool Inside( const idVec4& r )
{
	return r.x + idMath::Fabs( r.z ) > 0.0f && r.y + idMath::Fabs( r.w ) > 0.0f && r.x < 640.0f && r.y < 480.0f;
}

static issue_t& Add( idList<issue_t>& out, Problems::severity_t severity, const char* code, const GuiDoc::window_t* w )
{
	issue_t& i = out.Alloc();
	i = issue_t();
	i.severity = severity;
	i.code = code;
	if( w != NULL )
	{
		i.window = w->name;
		i.line = w->line;
	}
	return i;
}

void Check( const GuiDoc::doc_t& doc, idWindow* desktop, bool onWall, idList<issue_t>& out )
{
	out.Clear();
	if( doc.windows.Num() == 0 )
	{
		return;
	}
	const bool daedalus = IsDaedalus( doc );
	const Problems::severity_t advice = daedalus ? Problems::SEV_WARNING : Problems::SEV_NOTE;
	idList<Gui::font_t> fonts;
	Gui::Fonts( fonts );
	for( int w = 0; w < doc.windows.Num(); w++ )
	{
		const GuiDoc::window_t& win = doc.windows[w];
		if( GuiDoc::IsAnimWindow( doc, w ) )
		{
			continue;
		}
		// text too small
		if( !onWall && HasText( doc, w ) )
		{
			float scale = 0.35f;
			const GuiDoc::setting_t* s = GuiDoc::Effective( doc, w, "textscale" );
			if( s == NULL || Numbers( s, &scale, 1 ) )
			{
				if( scale > 0.0f && scale < SMALL_TEXT )
				{
					issue_t& i = Add( out, advice, "small_text", &win );
					i.text = va( "%s's text is small (textscale %g): hard to read on a TV or a Steam Deck.", win.name.c_str(), scale );
					i.next = va( "Make it %g or more.", SMALL_TEXT + 0.02f );
				}
			}
		}
		// text on what's behind it
		if( HasText( doc, w ) )
		{
			float fore[4] = { 1, 1, 1, 1 };
			float back[3];
			const GuiDoc::setting_t* f = GuiDoc::Effective( doc, w, "forecolor" );
			if( ( f == NULL || Numbers( f, fore, 4 ) ) && fore[3] > 0.05f && Behind( doc, w, back ) )
			{
				// a see-through colour is mixed with what's behind it
				float mixed[3];
				for( int c = 0; c < 3; c++ )
				{
					mixed[c] = fore[c] * fore[3] + back[c] * ( 1.0f - fore[3] );
				}
				const float a = Luminance( mixed ), b = Luminance( back );
				const float ratio = ( Max( a, b ) + 0.05f ) / ( Min( a, b ) + 0.05f );
				if( ratio < LOW_CONTRAST )
				{
					issue_t& i = Add( out, advice, "low_contrast", &win );
					i.text = va( "%s's text (%s) is hard to make out on what's behind it (%s): %.1f to 1.", win.name.c_str(), ColourWords( fore ).c_str(), ColourWords( back ).c_str(), ratio );
					i.next = "Make one lighter and the other darker: 3 to 1 at least, 4.5 to 1 is better.";
				}
			}
		}
		// off the screen (the outermost only; not one something moves or shows)
		// (a window of no size holds others, drawing nothing of its own: DOOM 3 uses them so)
		if( w > 0 && win.rectKnown && !win.arranged && win.absolute.z != 0.0f && win.absolute.w != 0.0f && !Inside( win.absolute ) )
		{
			const int parent = win.parent;
			const bool parentOff = parent > 0 && doc.windows[parent].rectKnown && !Inside( doc.windows[parent].absolute );
			float visible = 1.0f;
			Numbers( GuiDoc::Effective( doc, w, "visible" ), &visible, 1 );
			if( !parentOff && visible != 0.0f && !MovedBySomething( doc, win.name ) )
			{
				issue_t& i = Add( out, advice, "off_screen", &win );
				i.text = va( "%s is off the screen (at %g, %g): nobody sees it.", win.name.c_str(), win.absolute.x, win.absolute.y );
				i.next = "Move it onto the screen, or take it away if it isn't needed.";
			}
		}
		// fonts and pictures that aren't there
		const GuiDoc::setting_t* font = GuiDoc::FindSetting( win, "font" );
		if( font != NULL )
		{
			idStr name = font->value;
			name.StripQuotes();
			name.BackSlashesToSlashes();
			name.StripLeading( "fonts/" );
			bool found = name.Length() == 0 || name.Find( "::" ) >= 0;
			for( int i = 0; i < fonts.Num() && !found; i++ )
			{
				found = fonts[i].name.Icmp( name ) == 0;
			}
			if( !found )
			{
				issue_t& i = Add( out, Problems::SEV_WARNING, "missing_font", &win );
				i.text = va( "%s uses the font %s, which isn't here: the game draws it in the usual font.", win.name.c_str(), name.c_str() );
				i.next = "Pick a font it has (Inter, or one you brought in), or bring that one in.";
			}
		}
		const GuiDoc::setting_t* picture = GuiDoc::FindSetting( win, "background" );
		if( picture != NULL )
		{
			idStr name = picture->value;
			name.StripQuotes();
			name.BackSlashesToSlashes();
			if( name.Length() > 0 && name.Find( "::" ) < 0 && name.Find( '$' ) < 0 && name.Find( ' ' ) < 0 &&
					declManager->FindType( DECL_MATERIAL, name, false ) == NULL && !Problems::ImageFileExists( name ) )
			{
				issue_t& i = Add( out, Problems::SEV_WARNING, "missing_picture", &win );
				i.text = va( "%s's picture %s isn't there: it shows as nothing.", win.name.c_str(), name.c_str() );
				i.next = "Pick a picture it has, or bring that one in.";
			}
		}
	}
	// values nothing sets (Daedalus GUIs: DOOM 3's read many the game sets in ways a file can't say)
	if( daedalus )
	{
		idStrList names;
		GuiDoc::ReadValues( doc, names );
		for( int n = 0; n < names.Num(); n++ )
		{
			if( IsGameValue( names[n] ) || idStr::Icmpn( names[n], "gui_parm", 8 ) == 0 || SetHere( doc, names[n] ) )
			{
				continue;
			}
			issue_t& i = Add( out, Problems::SEV_NOTE, "unset_value", NULL );
			i.text = va( "Nothing here sets gui::%s: not the game, not this GUI's own events. It's empty (or 0) when played.", names[n].c_str() );
			i.next = "Set it in an event (When pressed, or a named event), or from the level's script; a pretend value is only for the preview.";
		}
	}
	// buttons the gamepad can't get to
	if( daedalus && desktop != NULL )
	{
		idStrList away;
		desktop->PadUnreachable( away );
		for( int a = 0; a < away.Num(); a++ )
		{
			const int w = GuiDoc::FindWindow( doc, away[a] );
			issue_t& i = Add( out, Problems::SEV_WARNING, "pad_unreachable", w >= 0 ? &doc.windows[w] : NULL );
			i.window = away[a];
			i.text = va( "The gamepad can't get to %s from where its focus starts.", away[a].c_str() );
			i.next = "Move it in line with the others, or give a button beside it a way to it (Gamepad, in its settings).";
		}
	}
}

/*
-------------------------------------------------------------------------------
	files and the level
-------------------------------------------------------------------------------
*/

struct checked_t
{
	idStr			path;
	bool			onWall = false;
	idStr			text;			// what it held when checked
	int				readAt = 0;		// Sys_Milliseconds when it was last read
	idList<issue_t>	issues;
};
static idList<checked_t> checked;

void CheckFile( const char* path, bool onWall, idList<issue_t>& out )
{
	out.Clear();
	// read again at most every few seconds (Problems looks twice a second; a DOOM 3 level has many Screens)
	const int now = Sys_Milliseconds();
	for( int i = 0; i < checked.Num(); i++ )
	{
		if( checked[i].path.Icmp( path ) == 0 && checked[i].onWall == onWall && now - checked[i].readAt < 3000 )
		{
			out = checked[i].issues;
			return;
		}
	}
	void* buffer = NULL;
	const int length = fileSystem->ReadFile( path, &buffer );
	if( length < 0 || buffer == NULL )
	{
		return;
	}
	idStr text;
	text.Append( ( const char* )buffer, length );
	fileSystem->FreeFile( buffer );
	// checked already, as it is now (a file saved twice in a second keeps its time: its text tells)
	int slot = -1;
	for( int i = 0; i < checked.Num() && slot < 0; i++ )
	{
		if( checked[i].path.Icmp( path ) == 0 && checked[i].onWall == onWall )
		{
			slot = i;
		}
	}
	if( slot >= 0 && checked[slot].text.Cmp( text ) == 0 )
	{
		checked[slot].readAt = now;
		out = checked[slot].issues;
		return;
	}
	GuiDoc::doc_t doc;
	doc.path = path;
	GuiDoc::Parse( doc, text );
	// the engine's own copy, for the gamepad
	idUserInterface* gui = uiManager->Alloc();
	uiManager->ForgetFile( path );
	idWindow* desktop = gui->InitFromFile( path, true, false ) ? static_cast<idUserInterfaceLocal*>( gui )->GetDesktop() : NULL;
	Check( doc, desktop, onWall, out );
	uiManager->DeAlloc( gui );
	checked_t& c = slot >= 0 ? checked[slot] : checked.Alloc();
	c.path = path;
	c.onWall = onWall;
	c.text = text;
	c.readAt = now;
	c.issues = out;
}

void Forget( const char* path )
{
	for( int i = checked.Num() - 1; i >= 0; i-- )
	{
		if( checked[i].path.Icmp( path ) == 0 )
		{
			checked.RemoveIndex( i );
		}
	}
}

void AddLevelProblems( const idMapFile* map, idList<Problems::problem_t>& out )
{
	if( map == NULL || map->GetNumEntities() == 0 )
	{
		return;
	}
	struct use_t
	{
		idStr	path;
		int		entity;
	};
	idList<use_t> uses;
	const char* hud = map->GetEntity( 0 )->epairs.GetString( "hud" );
	if( hud[0] != '\0' )
	{
		use_t& u = uses.Alloc();
		u.path = hud;
		u.entity = -1;
	}
	static const char* const keys[] = { "gui", "gui2", "gui3", NULL };
	for( int e = 1; e < map->GetNumEntities(); e++ )
	{
		for( int k = 0; keys[k] != NULL; k++ )
		{
			const char* path = map->GetEntity( e )->epairs.GetString( keys[k] );
			if( path[0] != '\0' )
			{
				use_t& u = uses.Alloc();
				u.path = path;
				u.entity = e;
			}
		}
	}
	idStrList done;
	for( int u = 0; u < uses.Num(); u++ )
	{
		// one GUI on many Screens: its problems once
		const idStr key = va( "%s|%d", uses[u].path.c_str(), uses[u].entity < 0 ? 0 : 1 );
		if( done.FindIndex( key ) >= 0 )
		{
			continue;
		}
		done.Append( key );
		idList<issue_t> issues;
		CheckFile( uses[u].path, uses[u].entity >= 0, issues );
		for( int i = 0; i < issues.Num(); i++ )
		{
			Problems::problem_t& p = out.Alloc();
			p = Problems::problem_t();
			p.severity = issues[i].severity;
			p.code = va( "gui_%s", issues[i].code.c_str() );
			p.text = va( "%s %s: %s", uses[u].entity < 0 ? "The HUD," : "A Screen's GUI,", uses[u].path.c_str(), issues[i].text.c_str() );
			p.next = issues[i].next;
			p.where = Selection( uses[u].entity );
			p.subject = va( "%s|%s", uses[u].path.c_str(), issues[i].window.c_str() );
			p.fix = Problems::FIX_OPEN_GUI;
		}
	}
}

}
}

#endif
