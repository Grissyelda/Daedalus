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

#include "EditorGui.h"
#include "EditorGuiKit.h"
#include "EditorDocument.h"
#include "EditorRules.h"
#include "EditorShell.h"
#include "EditorTheme.h"
#include "EditorIcons.h"
#include "EditorSounds.h"	// NameFromFile
#include "../../../ui/UserInterface.h"
#include "../../../ui/Window.h"	// anchors
#include "../../../ui/UserInterfaceLocal.h"	// the canvas's windows, for editorGuiProbe
#include "../../../ui/SimpleWindow.h"
#include "EditorTimeline.h"
#include "EditorGuiWidgets.h"
#include "EditorGuiCheck.h"
#include "EditorHelp.h"	// lessons: what was done
#include "renderer/RenderCommon.h"	// EDITOR_CAPTURE_WIDTH

namespace DaedalusEditor
{
namespace Gui
{

static const char* const PREVIEW_FILE	= "guis/_daedalus_preview.gui";
static const char* const PREVIEW_IMAGE	= EDITOR_CAPTURE_IMAGE;

static GuiDoc::doc_t	doc;
static bool				open = false;
static idStr			savedText;			// as it was on disk
static int				selected = -1;
static int				selectedStyle = -1;	// 3.9c5: a style shown in the settings, in place of a window
static int				shownWindow = -1;	// 3.9d2: a window the preview shows in a state (shownState: hover...)
static idStr			shownState;
static bool				focused = false;
static int				revision = 0;		// goes up with every change

// undo: whole-text snapshots
static idStrList		undoText;
static idStrList		redoText;

// the engine's own drawing of the GUI
static idUserInterface*	preview = NULL;
static bool				padShown = false;
// 3.9f1: the screen the canvas shows the GUI on
struct previewShape_t
{
	const char*	label;
	const char*	word;		// for editorGuiScreen
	float		aspect;
	float		safe;		// a share of each side kept clear (hud_titlesafe), as on a TV
	const char*	help;
};
static const previewShape_t previewShapes[] =
{
	{ "4:3", "4:3", 4.0f / 3.0f, 0.0f, "DOOM 3's own screen, 640 x 480: where windows are moved and sized" },
	{ "16:9", "16:9", 16.0f / 9.0f, 0.0f, "Most monitors and TVs" },
	{ "16:10, Steam Deck", "16:10", 16.0f / 10.0f, 0.0f, "The Steam Deck (1280 x 800) and many laptops" },
	{ "21:9", "21:9", 21.0f / 9.0f, 0.0f, "Ultrawide monitors" },
	{ "TV, 16:9 safe", "tv", 16.0f / 9.0f, 0.05f, "A TV that cuts off its edges: windows kept inside the safe area stay clear of the outer 5%" },
};
static int				previewShape = 0;	// 3.9d5: every gamepad arrow on the canvas, not only the picked button's
static int				previewRevision = -1;
static int				previewWritten = 0;		// ms
static int				previewStart = 0;		// its clock starts here
static bool				previewWanted = false;	// the panel showed last frame
static bool				previewDrawn = false;
static int				previewsDrawn = 0;
static int				previewWidth = 0;
static int				previewHeight = 0;
static const idMaterial* previewMaterial = NULL;

// dragging on the canvas
enum drag_t
{
	DRAG_NONE,
	DRAG_MOVE,
	DRAG_RESIZE,
	DRAG_ORDER		// a window in a container: dragged to another place in its order
};
static drag_t			dragging = DRAG_NONE;
static int				dragCorner = 0;		// 0 top-left .. 3 bottom-left
static idVec4			dragFrom;
static ImVec2			dragMouse;
static bool				snap = true;
static float			Snapped( float v );
// 3.9d4: the timeline (below)
static bool				RecordKey( int window, const char* key, const char* value, bool remember );
static idStr			PreviewText( idStr& key );

// the open dialog
static idStrList		guiFiles;
static int				guiFilesMs = -100000;
static char				filter[64] = {};
static char				newKey[64] = {};
static char				newValue[256] = {};

// making: a new file from a kind, stamps, a button's Dos
static int				newKind = GuiKit::KIND_SCREEN;
static char				newName[64] = {};
static idStr			landName;				// the stamp that just landed, and when
static int				landMs = 0;
static char				doArg[128] = {};
static const char* const STAMP_PAYLOAD = "DAEDALUS_GUI_STAMP";

// live: while Play runs or is paused, each change is saved and the game reads it again
static int				pushedRevision = -1;
static int				pushedMs = 0;
static int				pushedCount = 0;

/*
===============================================================================

	The document

===============================================================================
*/

bool IsOpen()
{
	return open;
}

const GuiDoc::doc_t& Doc()
{
	return doc;
}

int Selected()
{
	return selected;
}

void Select( int window )
{
	selected = ( window >= 0 && window < doc.windows.Num() ) ? window : -1;
	selectedStyle = -1;
}

void SelectStyle( int style )
{
	selectedStyle = ( style >= 0 && style < doc.styles.Num() ) ? style : -1;
}

bool IsDirty()
{
	return open && doc.text != savedText;
}

bool HasFocus()
{
	return focused;
}

static void NoteWidgetOverrides();
static bool widgetsSynced = true;	// false while a GUI is opened, until its copies follow their widgets

static void Changed()
{
	NoteWidgetOverrides();
	revision++;
	if( selected >= doc.windows.Num() )
	{
		selected = doc.windows.Num() - 1;
	}
	if( selectedStyle >= doc.styles.Num() )
	{
		selectedStyle = -1;
	}
}

// before a change: one step back
static void Remember()
{
	undoText.Append( doc.text );
	if( undoText.Num() > 200 )
	{
		undoText.RemoveIndex( 0 );
	}
	redoText.Clear();
}

static bool Undo()
{
	if( undoText.Num() == 0 )
	{
		return false;
	}
	const idStr selectedName = selected >= 0 ? doc.windows[selected].name : "";
	redoText.Append( doc.text );
	GuiDoc::Parse( doc, undoText[undoText.Num() - 1] );
	undoText.RemoveIndex( undoText.Num() - 1 );
	selected = GuiDoc::FindWindow( doc, selectedName );
	Changed();
	return true;
}

static bool Redo()
{
	if( redoText.Num() == 0 )
	{
		return false;
	}
	const idStr selectedName = selected >= 0 ? doc.windows[selected].name : "";
	undoText.Append( doc.text );
	GuiDoc::Parse( doc, redoText[redoText.Num() - 1] );
	redoText.RemoveIndex( redoText.Num() - 1 );
	selected = GuiDoc::FindWindow( doc, selectedName );
	Changed();
	return true;
}

static int SyncWidgets( bool remember );

bool Open( const char* path )
{
	void* buffer = NULL;
	const int length = fileSystem->ReadFile( path, &buffer );
	if( length < 0 || buffer == NULL )
	{
		common->Printf( "gui: no %s\n", path );
		return false;
	}
	idStr text;
	text.Append( ( const char* )buffer, length );
	fileSystem->FreeFile( buffer );
	doc = GuiDoc::doc_t();
	doc.path = path;
	doc.path.BackSlashesToSlashes();
	const bool ok = GuiDoc::Parse( doc, text );
	savedText = doc.text;
	open = true;
	selected = doc.windows.Num() > 0 ? 0 : -1;
	undoText.Clear();
	redoText.Clear();
	previewStart = Sys_Milliseconds();
	widgetsSynced = false;
	Changed();
	// copies of widgets follow what changed in them (3.9e1): until then, what differs is the widget's change
	const int synced = SyncWidgets( false );
	widgetsSynced = true;
	if( ok )
	{
		common->Printf( "gui: opened %s (%d windows)\n", doc.path.c_str(), doc.windows.Num() );
		if( synced > 0 )
		{
			common->Printf( "gui: %d copies of widgets brought up to date (not saved yet)\n", synced );
		}
	}
	else
	{
		common->Printf( "gui: opened %s, but line %d can't be read: %s\n", doc.path.c_str(), doc.errorLine, doc.error.c_str() );
	}
	return true;
}

bool Save( const char* path )
{
	if( !open )
	{
		return false;
	}
	idStr to = path != NULL && path[0] != '\0' ? path : doc.path.c_str();
	to.BackSlashesToSlashes();
	idFile* f = fileSystem->OpenFileWrite( to, "fs_basepath" );
	if( f == NULL )
	{
		common->Warning( "Editor: couldn't save %s", to.c_str() );
		return false;
	}
	f->Write( doc.text.c_str(), doc.text.Length() );
	fileSystem->CloseFile( f );
	doc.path = to;
	savedText = doc.text;
	common->Printf( "Editor: saved %s\n", to.c_str() );
	GuiCheck::Forget( to );	// its problems, read afresh
	Help::Event( "gui.saved" );
	if( GuiWidgets::IsWidgetPath( to ) )
	{
		GuiWidgets::Forget();	// its copies follow it when their GUIs are opened
	}
	return true;
}

static bool Edit( int window, const char* key, const char* value )
{
	if( RecordKey( window, key, value, true ) )
	{
		return true;	// a key at the playhead: the window stays
	}
	Remember();
	if( !GuiDoc::SetValue( doc, window, key, value ) )
	{
		undoText.RemoveIndex( undoText.Num() - 1 );
		return false;
	}
	Changed();
	return true;
}

static bool SetRect( int window, const idVec4& rect )
{
	if( RecordKey( window, "rect", GuiDoc::RectText( rect ), false ) )
	{
		return true;	// a key at the playhead: the window stays
	}
	// a bar that fills with a game value keeps doing so, at its new size
	const GuiDoc::setting_t* old = GuiDoc::FindSetting( doc.windows[window], "rect" );
	GuiDoc::binding_t b;
	if( old != NULL && GuiDoc::ReadBinding( "rect", old->value, b ) && b.kind == GuiDoc::BIND_FILL )
	{
		b.full = rect;
		return GuiDoc::SetValue( doc, window, "rect", GuiDoc::BindingText( b ) );
	}
	return GuiDoc::SetValue( doc, window, "rect", GuiDoc::RectText( rect ) );
}

/*
===============================================================================

	Classic or Daedalus GUI (3.9c): a file whose first line is DAEDALUS_GUI_LINE may use anchors,
	safe areas and the rest; any other is classic, what stock DOOM 3 reads

===============================================================================
*/

static const char* const daedalusKeys[] = { "anchor", "safe", "layout", "gap", "padding", "columns", "align", "justify", "grow", "corners", "slice", "slicescale", "style", "mask", "statetime", "focusup", "focusdown", "focusleft", "focusright", "focusfirst", "widget", "overrides", NULL };

// where the first line starts, past a byte-order mark and blank lines
static int FirstLineStart( const idStr& text )
{
	int at = 0;
	while( at < text.Length() && ( text[at] == ' ' || text[at] == '\t' || text[at] == '\r' || text[at] == '\n' || ( byte )text[at] >= 0xBB ) )
	{
		at++;
	}
	return at;
}

bool IsDaedalusFile()
{
	return open && idStr::Icmpn( doc.text.c_str() + FirstLineStart( doc.text ), DAEDALUS_GUI_LINE, idStr::Length( DAEDALUS_GUI_LINE ) ) == 0;
}

// "Health: anchor; Ammo: safe", what a classic file couldn't have
static idStr DaedalusKeysUsed()
{
	idStr used;
	for( int w = 0; w < doc.windows.Num(); w++ )
	{
		for( int k = 0; daedalusKeys[k] != NULL; k++ )
		{
			if( GuiDoc::FindSetting( doc.windows[w], daedalusKeys[k] ) != NULL )
			{
				if( used.Length() )
				{
					used += "; ";
				}
				used += va( "%s: %s", doc.windows[w].name.c_str(), daedalusKeys[k] );
			}
		}
		// a TrueType font (Inter, or one brought in): stock DOOM 3 can't read it
		const GuiDoc::setting_t* font = GuiDoc::FindSetting( doc.windows[w], "font" );
		if( font != NULL )
		{
			idStr name = font->value;
			name.StripQuotes();
			name.StripLeading( "fonts/" );
			idStr path;
			if( idFont::TrueTypeSource( name, path ) )
			{
				if( used.Length() )
				{
					used += "; ";
				}
				used += va( "%s: the font %s", doc.windows[w].name.c_str(), name.c_str() );
			}
		}
	}
	for( int s = 0; s < doc.styles.Num(); s++ )
	{
		if( used.Length() )
		{
			used += "; ";
		}
		used += va( "the style %s", doc.styles[s].name.c_str() );
	}
	for( int l = 0; l < doc.looks.Num(); l++ )
	{
		if( used.Length() )
		{
			used += "; ";
		}
		const int parent = doc.looks[l].parent;
		used += va( "%s: state %s", parent >= 0 && parent < doc.windows.Num() ? doc.windows[parent].name.c_str() : "?", doc.looks[l].name.c_str() );
	}
	return used;
}

static void SetText( const idStr& text )
{
	const idStr selectedName = selected >= 0 && selected < doc.windows.Num() ? doc.windows[selected].name : "";
	Remember();
	GuiDoc::Parse( doc, text );
	selected = GuiDoc::FindWindow( doc, selectedName );
	Changed();
}

// classic: what stock DOOM 3 reads. Refused while the file uses what only a Daedalus GUI has
bool SetClassic( bool classic )
{
	if( !open || classic == !IsDaedalusFile() )
	{
		return true;
	}
	if( classic )
	{
		const idStr used = DaedalusKeysUsed();
		if( used.Length() )
		{
			common->Warning( "gui: it can't be classic while it uses %s", used.c_str() );
			return false;
		}
		const int start = FirstLineStart( doc.text );
		int end = start;
		while( end < doc.text.Length() && doc.text[end] != '\n' )
		{
			end++;
		}
		if( end < doc.text.Length() )
		{
			end++;
		}
		idStr text = doc.text;
		text = idStr( text.c_str(), 0, start ) + idStr( text.c_str() + end );
		SetText( text );
		common->Printf( "gui: %s is classic\n", doc.path.c_str() );
	}
	else
	{
		const int start = FirstLineStart( doc.text );
		const idStr eol = doc.text.Find( "\r\n" ) >= 0 ? "\r\n" : "\n";
		SetText( idStr( doc.text.c_str(), 0, start ) + DAEDALUS_GUI_LINE + eol + idStr( doc.text.c_str() + start ) );
		common->Printf( "gui: %s is a Daedalus GUI\n", doc.path.c_str() );
	}
	return true;
}

// where a window dragged inside its container would go: the place among its parent's children
// before the first arranged child the point is ahead of (row: left of its middle; column and grid:
// above its middle, or level with it and left of its middle)
static int OrderAt( int window, float gx, float gy )
{
	const GuiDoc::window_t& w = doc.windows[window];
	const GuiDoc::window_t& p = doc.windows[w.parent];
	const int layout = GuiDoc::ArrangeOf( p ).layout;
	for( int i = 0; i < p.children.Num(); i++ )
	{
		const GuiDoc::window_t& c = doc.windows[p.children[i]];
		if( !c.arranged || p.children[i] == window )
		{
			continue;
		}
		const float mx = c.absolute.x + c.absolute.z * 0.5f;
		const float my = c.absolute.y + c.absolute.w * 0.5f;
		bool ahead;
		if( layout == idWindow::LAYOUT_ROW )
		{
			ahead = gx < mx;
		}
		else if( layout == idWindow::LAYOUT_COLUMN )
		{
			ahead = gy < my;
		}
		else
		{
			ahead = gy < c.absolute.y || ( gy < c.absolute.y + c.absolute.w && gx < mx );
		}
		if( ahead )
		{
			const int from = p.children.FindIndex( window );
			return from < i ? i - 1 : i;
		}
	}
	return p.children.Num() - 1;
}

bool SetOrder( int window, int position )
{
	if( window <= 0 || window >= doc.windows.Num() )
	{
		return false;
	}
	const idStr name = doc.windows[window].name;
	Remember();
	if( !GuiDoc::MoveWindowOrder( doc, window, position ) )
	{
		undoText.RemoveIndex( undoText.Num() - 1 );
		return false;
	}
	selected = GuiDoc::FindWindow( doc, name );
	Changed();
	return true;
}

// a container's setting; value "" takes it off (the engine's default)
bool SetArrange( int window, const char* key, const char* value )
{
	if( window < 0 || window >= doc.windows.Num() || !IsDaedalusFile() )
	{
		return false;
	}
	Remember();
	bool done = true;
	if( value == NULL || value[0] == '\0' )
	{
		GuiDoc::RemoveSetting( doc, window, key );
	}
	else
	{
		done = GuiDoc::SetValue( doc, window, key, value );
	}
	if( idStr::Icmp( key, "layout" ) == 0 && ( value == NULL || value[0] == '\0' ) )
	{
		// no longer a container: its settings go with it
		static const char* const containerKeys[] = { "gap", "padding", "columns", "align", "justify" };
		for( int i = 0; i < 5; i++ )
		{
			GuiDoc::RemoveSetting( doc, window, containerKeys[i] );
		}
	}
	Changed();
	return done;
}

// the window's anchor as written ("left top" when there's none, DOOM 3's way)
static int WindowAnchor( int window )
{
	const GuiDoc::setting_t* s = GuiDoc::FindSetting( doc.windows[window], "anchor" );
	if( s == NULL )
	{
		return 0;
	}
	idStr words = s->value;
	words.StripLeading( '"' );
	words.StripTrailing( '"' );
	return idWindow::AnchorFromWords( words );
}

bool SetAnchor( int window, int bits )
{
	if( window <= 0 || window >= doc.windows.Num() || !IsDaedalusFile() )
	{
		return false;
	}
	Remember();
	bool done = true;
	if( bits == 0 || bits == ( idWindow::ANCHOR_LEFT | idWindow::ANCHOR_TOP ) )
	{
		GuiDoc::RemoveSetting( doc, window, "anchor" );	// DOOM 3's way needs no key
	}
	else
	{
		done = GuiDoc::SetValue( doc, window, "anchor", va( "\"%s\"", idWindow::AnchorWords( bits ).c_str() ) );
	}
	Changed();
	return done;
}

static bool SetSafe( int window, bool safe )
{
	if( window <= 0 || window >= doc.windows.Num() || !IsDaedalusFile() )
	{
		return false;
	}
	Remember();
	if( safe )
	{
		GuiDoc::SetValue( doc, window, "safe", "1" );
	}
	else
	{
		GuiDoc::RemoveSetting( doc, window, "safe" );
	}
	Changed();
	return true;
}

/*
===============================================================================

	Making (3.9b): new files from kinds, stamps, the level's HUD and Screens

===============================================================================
*/

// "guis/<name>.gui", or with a number when that's taken
static idStr FreeFile( const char* name )
{
	idStr base = name != NULL && name[0] != '\0' ? name : "my_gui";
	for( int i = 0; i < base.Length(); i++ )
	{
		if( !idStr::CharIsAlpha( base[i] ) && !idStr::CharIsNumeric( base[i] ) && base[i] != '_' && base[i] != '/' )
		{
			base[i] = '_';
		}
	}
	idStr path = va( "guis/%s.gui", base.c_str() );
	for( int n = 2; fileSystem->ReadFile( path, NULL, NULL ) >= 0 && n < 1000; n++ )
	{
		path = va( "guis/%s%d.gui", base.c_str(), n );
	}
	return path;
}

static bool IsWorldKind( int kind )
{
	return kind != GuiKit::KIND_HUD && kind != GuiKit::KIND_PDA;
}

bool IsLevelHud()
{
	if( !open || !document.IsOpen() || document.Map()->GetNumEntities() == 0 )
	{
		return false;
	}
	return doc.path.Icmp( document.Map()->GetEntity( 0 )->epairs.GetString( "hud" ) ) == 0;
}

bool UseAsLevelHud()
{
	if( !open || !document.IsOpen() || document.Map()->GetNumEntities() == 0 )
	{
		return false;
	}
	if( IsDirty() )
	{
		Save();
	}
	document.BeginChange( "Level HUD" );
	document.Map()->GetEntity( 0 )->epairs.Set( "hud", doc.path );
	document.EndChange();
	common->Printf( "gui: %s is the level's HUD\n", doc.path.c_str() );
	Help::Event( "gui.hud" );
	return true;
}

// a GUI with the list of PDAs in it is one the game can open as the PDA
static bool IsPda()
{
	return doc.text.Find( "\"listPDA\"", false ) >= 0;
}

static bool IsLevelPda()
{
	return open && document.IsOpen() && document.Map()->GetNumEntities() > 0 && doc.path.Icmp( document.Map()->GetEntity( 0 )->epairs.GetString( "pda_gui" ) ) == 0;
}

bool UseAsLevelPda()
{
	if( !open || !document.IsOpen() || document.Map()->GetNumEntities() == 0 )
	{
		return false;
	}
	if( IsDirty() )
	{
		Save();
	}
	document.BeginChange( "Level PDA" );
	document.Map()->GetEntity( 0 )->epairs.Set( "pda_gui", doc.path );
	document.EndChange();
	common->Printf( "gui: %s is the level's PDA\n", doc.path.c_str() );
	return true;
}

bool PutOnWall( const idVec3* point, const idVec3* normal )
{
	if( !open || !document.IsOpen() )
	{
		return false;
	}
	if( IsDirty() )
	{
		Save();
	}
	if( !PlaceScreen( doc.path, point, normal ) )
	{
		common->Printf( "gui: couldn't put %s on a wall\n", doc.path.c_str() );
		return false;
	}
	common->Printf( "gui: %s is on %s\n", doc.path.c_str(), document.SelectedEntity()->epairs.GetString( "name" ) );
	return true;
}

// how: 0 the file only, 1 put to use (a HUD for the level, anything else on a wall)
bool New( int kind, const char* name, int how )
{
	if( kind < 0 || kind >= GuiKit::KIND_NUM )
	{
		return false;
	}
	const idStr path = FreeFile( name );
	const idStr text = GuiKit::KindText( ( GuiKit::kind_t )kind );
	idFile* f = fileSystem->OpenFileWrite( path, "fs_basepath" );
	if( f == NULL )
	{
		common->Warning( "Editor: couldn't make %s", path.c_str() );
		return false;
	}
	f->Write( text.c_str(), text.Length() );
	fileSystem->CloseFile( f );
	guiFilesMs = -100000;
	if( !Open( path ) )
	{
		return false;
	}
	common->Printf( "gui: made %s from the %s template\n", path.c_str(), GuiKit::KindWord( ( GuiKit::kind_t )kind ) );
	Help::Event( va( "gui.new:%s", GuiKit::KindName( ( GuiKit::kind_t )kind ) ) );
	if( how == 1 && document.IsOpen() )
	{
		IsWorldKind( kind ) ? PutOnWall( NULL, NULL ) : kind == GuiKit::KIND_PDA ? UseAsLevelPda() : UseAsLevelHud();
	}
	return true;
}

// a window that holds others: not a widget (no words, nothing to press, a plain windowDef)
static bool IsHolder( int index )
{
	const GuiDoc::window_t& w = doc.windows[index];
	return index == 0 || ( w.kind.Icmp( "windowDef" ) == 0 && GuiDoc::FindSetting( w, "text" ) == NULL && GuiDoc::FindEvent( w, "onAction" ) < 0 && w.rectKnown );
}

// the innermost holder at a point on the 640x480 screen
static int HolderAt( float x, float y )
{
	int found = 0;
	for( int i = 1; i < doc.windows.Num(); i++ )
	{
		const GuiDoc::window_t& w = doc.windows[i];
		const GuiDoc::setting_t* visible = GuiDoc::FindSetting( w, "visible" );
		if( !IsHolder( i ) || ( visible != NULL && visible->value == "0" ) )
		{
			continue;
		}
		if( x >= w.absolute.x && y >= w.absolute.y && x < w.absolute.x + w.absolute.z && y < w.absolute.y + w.absolute.w )
		{
			found = i;
		}
	}
	return found;
}

// a stamp put in parent, centred on a point of the 640x480 screen; returns the new window
int Stamp( int stamp, int parent, float x, float y )
{
	if( !open || stamp < 0 || stamp >= GuiKit::STAMP_NUM || doc.windows.Num() == 0 )
	{
		return -1;
	}
	if( parent < 0 || parent >= doc.windows.Num() )
	{
		parent = HolderAt( x, y );
	}
	const GuiDoc::window_t& p = doc.windows[parent];
	const idVec4 at = p.rectKnown ? p.absolute : idVec4( 0, 0, 640, 480 );
	const idVec2 size = GuiKit::StampSize( ( GuiKit::stamp_t )stamp );
	// inside what holds it, where it fits
	const float left = idMath::ClampFloat( 0.0f, Max( 0.0f, at.z - size.x ), x - at.x - size.x * 0.5f );
	const float top = idMath::ClampFloat( 0.0f, Max( 0.0f, at.w - size.y ), y - at.y - size.y * 0.5f );
	idVec4 rect( Snapped( left ), Snapped( top ), size.x, size.y );
	// "Model view" makes ModelView
	idStr base;
	bool upper = true;
	for( const char* c = GuiKit::StampWord( ( GuiKit::stamp_t )stamp ); *c != '\0'; c++ )
	{
		if( *c == ' ' )
		{
			upper = true;
			continue;
		}
		base += upper ? idStr::ToUpper( *c ) : *c;
		upper = false;
	}
	const idStr name = GuiDoc::FreeName( doc, base );
	const idStr parentName = p.name;
	Remember();
	const int made = GuiDoc::InsertWindows( doc, parent, GuiKit::StampText( ( GuiKit::stamp_t )stamp, name, rect ), name );
	if( made < 0 )
	{
		undoText.RemoveIndex( undoText.Num() - 1 );
		common->Printf( "gui: can't stamp a %s\n", GuiKit::StampWord( ( GuiKit::stamp_t )stamp ) );
		return -1;
	}
	selected = made;
	landName = name;
	landMs = Sys_Milliseconds();
	Changed();
	common->Printf( "gui: stamped %s %s in %s\n", GuiKit::StampWord( ( GuiKit::stamp_t )stamp ), name.c_str(), parentName.c_str() );
	Help::Event( va( "gui.stamp:%s", GuiKit::StampName( ( GuiKit::stamp_t )stamp ) ) );
	return made;
}

/*
===============================================================================

	A button's Dos

===============================================================================
*/

static bool IsButton( int window )
{
	return window >= 0 && window < doc.windows.Num() && GuiDoc::FindEvent( doc.windows[window], "onAction" ) >= 0;
}

static void ReadButtonDos( int window, idList<GuiKit::do_t>& dos )
{
	dos.Clear();
	if( IsButton( window ) )
	{
		GuiKit::ReadDos( GuiDoc::EventBody( doc, window, GuiDoc::FindEvent( doc.windows[window], "onAction" ) ), dos );
	}
}

static bool WriteButtonDos( int window, const idList<GuiKit::do_t>& dos )
{
	idStrList statements;
	for( int i = 0; i < dos.Num(); i++ )
	{
		statements.Append( GuiKit::Statement( dos[i] ) );
	}
	// an onAction with nothing in it stays: it's what makes the window a button
	if( statements.Num() == 0 )
	{
		statements.Append( "" );
	}
	Remember();
	if( !GuiDoc::SetEvent( doc, window, "onAction", statements ) )
	{
		undoText.RemoveIndex( undoText.Num() - 1 );
		return false;
	}
	Changed();
	return true;
}

static idMapEntity* FindRelay( const char* name )
{
	if( !document.IsOpen() || name == NULL || name[0] == '\0' )
	{
		return NULL;
	}
	return document.Map()->FindEntity( name );
}

// the level's relay for a button, made by a Set off Do: where the first thing showing this GUI is
static idMapEntity* MakeRelay( const char* name, int window )
{
	idMapEntity* relay = FindRelay( name );
	if( relay != NULL || !document.IsOpen() )
	{
		return relay;
	}
	idVec3 origin = vec3_origin;
	for( int i = 1; i < document.Map()->GetNumEntities(); i++ )
	{
		const idMapEntity* ent = document.Map()->GetEntity( i );
		if( doc.path.Icmp( ent->epairs.GetString( "gui" ) ) == 0 )
		{
			idBounds bounds;
			origin = EntityBounds( ent, bounds ) ? bounds.GetCenter() : ent->epairs.GetVector( "origin" );
			origin.z -= 24.0f;
			break;
		}
	}
	idDict keys;
	keys.Set( "name", name );
	// not "gui..." keys: the game loads every one of those as a GUI to show
	keys.Set( "button_gui", doc.path );
	keys.Set( "button_window", doc.windows[window].name );
	const SelectionSet before = document.selection;
	const int made = document.AddEntity( "trigger_relay", origin, &keys );
	document.selection = before;
	return made >= 0 ? document.Map()->GetEntity( made ) : NULL;
}

static bool AddDo( int window, GuiKit::doKind_t kind, const char* arg )
{
	if( !IsButton( window ) )
	{
		return false;
	}
	idList<GuiKit::do_t> dos;
	ReadButtonDos( window, dos );
	GuiKit::do_t d;
	d.kind = kind;
	d.arg = arg != NULL ? arg : "";
	if( kind == GuiKit::GDO_LEVEL )
	{
		for( int i = 0; i < dos.Num(); i++ )
		{
			if( dos[i].kind == GuiKit::GDO_LEVEL )
			{
				return true;	// one relay a button: its card holds every Do
			}
		}
		if( d.arg.Length() == 0 )
		{
			d.arg = GuiKit::RelayName( doc.path, doc.windows[window].name );
		}
		MakeRelay( d.arg, window );
	}
	if( kind == GuiKit::GDO_SCRIPT )
	{
		d.text = d.arg;
	}
	dos.Append( d );
	return WriteButtonDos( window, dos );
}

static bool RemoveDo( int window, int index )
{
	idList<GuiKit::do_t> dos;
	ReadButtonDos( window, dos );
	if( index < 0 || index >= dos.Num() )
	{
		return false;
	}
	dos.RemoveIndex( index );
	return WriteButtonDos( window, dos );
}

/*
===============================================================================

	Live: the running game shows each change

===============================================================================
*/

static void PushLive()
{
	if( !open || !IsPlayingLevel() || pushedRevision == revision || !IsDirty() || uiManager == NULL )
	{
		return;
	}
	const int now = Sys_Milliseconds();
	if( now - pushedMs < 250 )
	{
		return;
	}
	pushedMs = now;
	pushedRevision = revision;
	if( doc.error.Length() > 0 )
	{
		return;		// the game would read only part of it
	}
	Save();
	pushedCount = uiManager->ReloadFile( doc.path );
	common->Printf( "gui: shown in the game (%d)\n", pushedCount );
}

/*
===============================================================================

	The engine's drawing

===============================================================================
*/

void RenderOffscreen()
{
	PushLive();
	const bool wanted = previewWanted;
	previewWanted = false;
	if( !wanted || !open || uiManager == NULL )
	{
		return;
	}
	// loading a level deletes the guis nothing holds, this one too: it's made again
	if( preview != NULL && !uiManager->IsKept( preview ) )
	{
		preview = NULL;
		previewRevision = -1;
		previewWritten = 0;
	}
	// the text as it stands, read by the game's own GUI code (at most ten times a second)
	const int now = Sys_Milliseconds();
	static idStr previewKey;
	idStr key;
	const idStr text = PreviewText( key );
	if( ( previewRevision != revision || previewKey != key ) && now - previewWritten > 100 )
	{
		previewKey = key;
		idFile* f = fileSystem->OpenFileWrite( PREVIEW_FILE, "fs_savepath" );
		if( f != NULL )
		{
			f->Write( text.c_str(), text.Length() );
			fileSystem->CloseFile( f );
			if( preview == NULL )
			{
				preview = uiManager->Alloc();
			}
			uiManager->ForgetFile( PREVIEW_FILE );	// the file changed: tokenize it again
			preview->InitFromFile( PREVIEW_FILE, true, false );
			preview->Activate( true, now - previewStart );
		}
		previewRevision = revision;
		previewWritten = now;
	}
	if( preview == NULL )
	{
		return;
	}
	// 3.9d2: the state being looked at, shown on its window (look_<window> = hover...)
	{
		static idStr shownOn;
		const idStr on = shownState.Length() > 0 && shownWindow >= 0 && shownWindow < doc.windows.Num() ? doc.windows[shownWindow].name : "";
		if( shownOn.Length() > 0 && shownOn.Icmp( on ) != 0 )
		{
			preview->SetStateString( va( "look_%s", shownOn.c_str() ), "" );
		}
		if( on.Length() > 0 )
		{
			preview->SetStateString( va( "look_%s", on.c_str() ), shownState );
		}
		shownOn = on;
	}
	// 3.9d1: the pretend game values, every frame (over what the GUI's own scripts set)
	if( doc.pretend.Num() > 0 )
	{
		const GuiDoc::window_t& p = doc.pretend[0];
		for( int i = 0; i < p.settings.Num(); i++ )
		{
			idStr value = p.settings[i].value;
			value.StripQuotes();
			preview->SetStateString( p.settings[i].key, value );
		}
		preview->StateChanged( now );
	}
	// drawn into an image of its own, the whole GUI screen (640 x 480) filling it
	previewWidth = EDITOR_CAPTURE_WIDTH;
	previewHeight = EDITOR_CAPTURE_HEIGHT;
	// at the screen chosen (3.9f1): a Daedalus GUI is laid out as wide as it; the safe margin as the game's
	const previewShape_t& shape = previewShapes[previewShape];
	preview->SetAspect( shape.aspect );
	const float titleSafe = cvarSystem->GetCVarFloat( "hud_titlesafe" );
	cvarSystem->SetCVarFloat( "hud_titlesafe", shape.safe );
	renderSystem->BeginGuiToImage();
	preview->Redraw( now - previewStart );
	renderSystem->EndGuiToImage();
	cvarSystem->SetCVarFloat( "hud_titlesafe", titleSafe );
	previewDrawn = true;
	previewsDrawn++;
	if( previewMaterial == NULL )
	{
		previewMaterial = declManager->FindMaterial( va( "editorpic/%s", PREVIEW_IMAGE ) );	// drawn flat
	}
}

/*
===============================================================================

	The panel

===============================================================================
*/

static void ReadGuiFiles()
{
	if( Sys_Milliseconds() - guiFilesMs < 5000 )
	{
		return;
	}
	guiFilesMs = Sys_Milliseconds();
	guiFiles.Clear();
	idFileList* list = fileSystem->ListFilesTree( "guis", ".gui", true );
	if( list != NULL )
	{
		for( int i = 0; i < list->GetNumFiles(); i++ )
		{
			const char* name = list->GetFile( i );
			if( idStr::Icmp( name, PREVIEW_FILE ) != 0 )
			{
				guiFiles.AddUnique( name );
			}
		}
		fileSystem->FreeFileList( list );
	}
}

// a new GUI from a kind: tiles, a name, and where it goes
static void DrawNewPopup()
{
	if( !ImGui::BeginPopup( "##newGui" ) )
	{
		return;
	}
	ImGui::TextUnformatted( "What are you making?" );
	ImGui::Spacing();
	for( int k = 0; k < GuiKit::KIND_NUM; k++ )
	{
		if( k > 0 )
		{
			ImGui::SameLine();
		}
		if( UI::ToolTile( va( "guikind%d", k ), GuiKit::KindIcon( ( GuiKit::kind_t )k ), GuiKit::KindWord( ( GuiKit::kind_t )k ), newKind == k, GuiKit::KindHelp( ( GuiKit::kind_t )k ) ) )
		{
			newKind = k;
		}
	}
	ImGui::Spacing();
	ImGui::PushTextWrapPos( 460.0f * UI::Scale() );
	ImGui::TextDisabled( "%s", GuiKit::KindHelp( ( GuiKit::kind_t )newKind ) );
	ImGui::PopTextWrapPos();
	ImGui::SetNextItemWidth( 260.0f * UI::Scale() );
	ImGui::InputTextWithHint( "##newname", va( "Its name: my_%s", GuiKit::KindName( ( GuiKit::kind_t )newKind ) ), newName, sizeof( newName ) );
	const idStr name = newName[0] != '\0' ? idStr( newName ) : idStr( va( "my_%s", GuiKit::KindName( ( GuiKit::kind_t )newKind ) ) );
	const bool world = IsWorldKind( newKind );
	if( document.IsOpen() )
	{
		const bool make = ImGui::Button( world ? ICON_PLUS "  Make it and put it on a wall" : ICON_PLUS "  Make it the level's HUD" );
		UI::Mark( "gui:make" );
		if( make )
		{
			New( newKind, name, 1 );
			newName[0] = '\0';
			ImGui::CloseCurrentPopup();
		}
		UI::Tip( world ? "A Screen showing it goes where the middle of the view points" : "Play shows it over the game" );
		ImGui::SameLine();
	}
	if( ImGui::Button( document.IsOpen() ? "Only the file" : ICON_PLUS "  Make it" ) )
	{
		New( newKind, name, 0 );
		newName[0] = '\0';
		ImGui::CloseCurrentPopup();
	}
	ImGui::EndPopup();
}

static void DrawToolbar()
{
	const bool newPressed = ImGui::Button( ICON_NEW "  New" );
	UI::Mark( "gui:new" );
	if( newPressed )
	{
		ImGui::OpenPopup( "##newGui" );
	}
	UI::Mark( "gui_new" );
	DrawNewPopup();
	ImGui::SameLine();
	if( ImGui::Button( ICON_OPEN "  Open" ) )
	{
		guiFilesMs = -100000;
		ImGui::OpenPopup( "##openGui" );
	}
	if( ImGui::BeginPopup( "##openGui" ) )
	{
		ReadGuiFiles();
		ImGui::SetNextItemWidth( 320.0f * UI::Scale() );
		ImGui::InputTextWithHint( "##filter", "Find a GUI", filter, sizeof( filter ) );
		ImGui::BeginChild( "##guifiles", ImVec2( 420.0f * UI::Scale(), 320.0f * UI::Scale() ) );
		for( int i = 0; i < guiFiles.Num(); i++ )
		{
			if( filter[0] != '\0' && guiFiles[i].Find( filter, false ) < 0 )
			{
				continue;
			}
			if( ImGui::Selectable( guiFiles[i] ) )
			{
				Open( guiFiles[i] );
				ImGui::CloseCurrentPopup();
			}
		}
		if( guiFiles.Num() == 0 )
		{
			ImGui::TextDisabled( "No GUIs in this project or its game yet." );
		}
		ImGui::EndChild();
		ImGui::EndPopup();
	}
	if( !open )
	{
		return;
	}
	ImGui::SameLine();
	ImGui::BeginDisabled( !IsDirty() );
	const bool savePressed = ImGui::Button( ICON_SAVE "  Save" );
	UI::Mark( "gui:save" );
	if( savePressed )
	{
		Save();
	}
	ImGui::EndDisabled();
	ImGui::SameLine();
	ImGui::BeginDisabled( undoText.Num() == 0 );
	if( ImGui::Button( ICON_UNDO ) )
	{
		Undo();
	}
	ImGui::EndDisabled();
	ImGui::SameLine();
	ImGui::BeginDisabled( redoText.Num() == 0 );
	if( ImGui::Button( ICON_REDO ) )
	{
		Redo();
	}
	ImGui::EndDisabled();
	ImGui::SameLine();
	ImGui::Checkbox( "Snap", &snap );
	if( ImGui::IsItemHovered() )
	{
		ImGui::SetTooltip( "Moving and resizing keep to steps of 8" );
	}
	if( open )
	{
		ImGui::SameLine();
		ImGui::SetNextItemWidth( ImGui::GetFontSize() * 9.0f );
		const bool screenOpen = ImGui::BeginCombo( "##screen", previewShapes[previewShape].label );
		UI::Mark( "gui:screen" );
		if( screenOpen )
		{
			for( int i = 0; i < ( int )( sizeof( previewShapes ) / sizeof( previewShapes[0] ) ); i++ )
			{
				if( ImGui::Selectable( previewShapes[i].label, previewShape == i ) )
				{
					previewShape = i;
					Help::Event( va( "gui.screen:%s", previewShapes[i].word ) );
				}
				UI::Tip( previewShapes[i].help );
			}
			ImGui::EndCombo();
		}
		UI::Tip( "The screen the canvas shows it on. A Daedalus GUI is laid out as wide as the screen (its anchors and safe areas); windows are moved and sized at 4:3" );
	}
	if( open && IsDaedalusFile() )
	{
		ImGui::SameLine();
		ImGui::Checkbox( "Gamepad", &padShown );
		if( ImGui::IsItemHovered() )
		{
			ImGui::SetTooltip( "Shows where the D-pad goes from every button. A picked button always shows its own" );
		}
	}
	if( open )
	{
		ImGui::SameLine();
		bool classic = !IsDaedalusFile();
		if( ImGui::Checkbox( "Classic", &classic ) )
		{
			SetClassic( classic );
		}
		if( ImGui::IsItemHovered() )
		{
			const idStr used = DaedalusKeysUsed();
			ImGui::SetTooltip( "%s", classic ? "Classic: only what stock DOOM 3 reads. Turn it off for anchors, safe areas and more" :
							   used.Length() ? va( "A Daedalus GUI. To make it classic, first take away: %s", used.c_str() ) :
							   "A Daedalus GUI: anchors, safe areas and more. Turn on to keep to what stock DOOM 3 reads" );
		}
	}
	if( document.IsOpen() )
	{
		ImGui::SameLine();
		if( IsLevelHud() )
		{
			ImGui::TextColored( UI::Accent(), ICON_PLAYER "  The level's HUD" );
		}
		else if( IsLevelPda() )
		{
			ImGui::TextColored( UI::Accent(), ICON_BOOK "  The level's PDA" );
		}
		else if( IsPda() )
		{
			if( ImGui::Button( ICON_BOOK "  Use as the level's PDA" ) )
			{
				UseAsLevelPda();
			}
			UI::Tip( "Tab opens it in Play. One called pda is every level's" );
		}
		else
		{
			if( ImGui::Button( ICON_PLAYER "  Use as the level's HUD" ) )
			{
				UseAsLevelHud();
			}
			UI::Tip( "Play draws it over the game, with the player's health, armour and ammo" );
		}
		ImGui::SameLine();
		if( ImGui::Button( ICON_VIEW_3D "  Put on a wall" ) )
		{
			PutOnWall();
		}
		UI::Tip( "A Screen showing this GUI, where the middle of the view points" );
	}
	ImGui::SameLine();
	ImGui::TextDisabled( "%s%s", doc.path.c_str(), IsPlayingLevel() ? "  (playing: changes are saved and shown in the game)" : ( IsDirty() ? "  (not saved)" : "" ) );
	if( doc.error.Length() > 0 )
	{
		ImGui::PushStyleColor( ImGuiCol_Text, ImVec4( 0.95f, 0.45f, 0.4f, 1.0f ) );
		ImGui::TextWrapped( ICON_ERROR "  Line %d can't be read: %s. What comes after it isn't shown.", doc.errorLine, doc.error.c_str() );
		ImGui::PopStyleColor();
	}
}

/*
===============================================================================

	Widgets of your own (3.9e1): see EditorGuiWidgets.h

===============================================================================
*/

static idStrList		widgetNames;		// the project's widgets, for Yours
static int				widgetNamesMs = -100000;
static const char* const WIDGET_PAYLOAD = "DAEDALUS_GUI_WIDGET";
static char				widgetNewName[64] = "";

static void ReadWidgetNames( bool now = false )
{
	if( !now && Sys_Milliseconds() - widgetNamesMs < 5000 )
	{
		return;
	}
	widgetNamesMs = Sys_Milliseconds();
	GuiWidgets::ListWidgets( widgetNames );
}

// a copy of a widget put in parent (or what's under x, y), centred there
int StampWidget( const char* name, int parent, float x, float y )
{
	if( !open || doc.windows.Num() == 0 )
	{
		return -1;
	}
	if( !IsDaedalusFile() )
	{
		common->Printf( "gui: widgets are a Daedalus GUI's: turn Classic off first\n" );
		return -1;
	}
	if( parent < 0 || parent >= doc.windows.Num() )
	{
		parent = HolderAt( x, y );
	}
	const idStr parentName = doc.windows[parent].name;
	Remember();
	idStr why;
	const int made = GuiWidgets::StampWidget( doc, parent, name, x, y, why );
	if( made < 0 )
	{
		GuiDoc::Parse( doc, undoText[undoText.Num() - 1] );
		undoText.RemoveIndex( undoText.Num() - 1 );
		common->Printf( "gui: %s\n", why.c_str() );
		return -1;
	}
	selected = made;
	landName = doc.windows[made].name;
	landMs = Sys_Milliseconds();
	Changed();
	common->Printf( "gui: stamped the widget %s as %s in %s\n", name, doc.windows[made].name.c_str(), parentName.c_str() );
	return made;
}

static bool MakeWidget( int window, const char* name )
{
	if( !open || !IsDaedalusFile() )
	{
		common->Printf( "gui: widgets are a Daedalus GUI's: turn Classic off first\n" );
		return false;
	}
	const idStr windowName = window >= 0 && window < doc.windows.Num() ? doc.windows[window].name : "";
	Remember();
	idStr why;
	if( !GuiWidgets::MakeWidget( doc, window, name, why ) )
	{
		GuiDoc::Parse( doc, undoText[undoText.Num() - 1] );
		undoText.RemoveIndex( undoText.Num() - 1 );
		common->Printf( "gui: can't make a widget: %s\n", why.c_str() );
		return false;
	}
	selected = GuiDoc::FindWindow( doc, windowName );
	ReadWidgetNames( true );
	Changed();
	common->Printf( "gui: made the widget %s (%s) from %s\n", name, GuiWidgets::WidgetPath( name ).c_str(), windowName.c_str() );
	return true;
}

static bool RevertWidgetEntry( int copy, const char* entry )
{
	const idStr name = doc.windows[copy].name;
	const idStr selectedName = selected >= 0 && selected < doc.windows.Num() ? doc.windows[selected].name : "";
	Remember();
	if( !GuiWidgets::Revert( doc, copy, entry ) )
	{
		undoText.RemoveIndex( undoText.Num() - 1 );
		return false;
	}
	selected = GuiDoc::FindWindow( doc, selectedName );
	Changed();
	return true;
}

static bool UnlinkWidget( int copy )
{
	Remember();
	if( !GuiWidgets::Unlink( doc, copy ) )
	{
		undoText.RemoveIndex( undoText.Num() - 1 );
		return false;
	}
	Changed();
	return true;
}

// every copy in the file made again from its widget, keeping what each changed
static int SyncWidgets( bool remember )
{
	if( !open || !IsDaedalusFile() )
	{
		return 0;
	}
	GuiWidgets::Forget();
	const idStr before = doc.text;
	const idStr selectedName = selected >= 0 && selected < doc.windows.Num() ? doc.windows[selected].name : "";
	idStr report;
	const int changed = GuiWidgets::SyncAll( doc, report );
	if( report.Length() )
	{
		common->Printf( "%s", report.c_str() );
	}
	if( doc.text != before )
	{
		if( remember )
		{
			undoText.Append( before );
			redoText.Clear();
		}
		selected = GuiDoc::FindWindow( doc, selectedName );
		Changed();
	}
	return changed;
}

// Yours: the project's widgets, stamped as the built-in ones are
static void DrawYours()
{
	if( !IsDaedalusFile() )
	{
		return;
	}
	ReadWidgetNames();
	if( widgetNames.Num() == 0 )
	{
		return;
	}
	ImGui::SameLine();
	ImGui::TextDisabled( "|" );
	for( int i = 0; i < widgetNames.Num(); i++ )
	{
		// on the next line when it doesn't fit
		const idStr label = va( ICON_CARDS "  %s", widgetNames[i].c_str() );
		const float width = ImGui::CalcTextSize( label ).x + ImGui::GetStyle().FramePadding.x * 2.0f;
		ImGui::SameLine();
		if( ImGui::GetContentRegionAvail().x < width )
		{
			ImGui::NewLine();
		}
		ImGui::PushID( i );
		if( ImGui::Button( label ) )
		{
			int parent = selected >= 0 && IsHolder( selected ) ? selected : ( selected > 0 ? doc.windows[selected].parent : 0 );
			parent = parent >= 0 ? parent : 0;
			const GuiDoc::window_t& p = doc.windows[parent];
			const idVec4 at = p.rectKnown ? p.absolute : idVec4( 0, 0, 640, 480 );
			StampWidget( widgetNames[i], parent, at.x + at.z * 0.5f, at.y + at.w * 0.5f );
		}
		if( ImGui::BeginDragDropSource() )
		{
			ImGui::SetDragDropPayload( WIDGET_PAYLOAD, &i, sizeof( i ) );
			ImGui::Text( ICON_CARDS "  %s", widgetNames[i].c_str() );
			ImGui::EndDragDropSource();
		}
		UI::Tip( va( "Your widget %s.\nClick to put one in the middle of what's picked, or drag it onto the screen. Change the widget and every copy follows, except what a copy changed.", widgetNames[i].c_str() ) );
		ImGui::PopID();
	}
}

// in a window's settings: the widget it's a copy of and what it changed, or making one from it
static bool DrawWidget( int window )
{
	if( !IsDaedalusFile() || window <= 0 || GuiDoc::IsAnimWindow( doc, window ) )
	{
		return false;
	}
	const int copy = GuiWidgets::CopyOf( doc, window );
	if( copy < 0 )
	{
		if( UI::Depth() < 1 && !IsButton( window ) && doc.windows[window].children.Num() == 0 )
		{
			return false;
		}
		if( ImGui::SmallButton( ICON_CARDS "  Make a widget..." ) )
		{
			idStr::Copynz( widgetNewName, doc.windows[window].name, sizeof( widgetNewName ) );
			ImGui::OpenPopup( "##makeWidget" );
		}
		UI::Tip( "Keep this, with what's in it, as a widget of your own: it joins the stamps under Yours, in every GUI of the project. Change the widget and every copy follows" );
		bool made = false;
		if( ImGui::BeginPopup( "##makeWidget" ) )
		{
			ImGui::TextUnformatted( "Call it" );
			ImGui::SetNextItemWidth( ImGui::GetFontSize() * 12.0f );
			if( ImGui::IsWindowAppearing() )
			{
				ImGui::SetKeyboardFocusHere();
			}
			const bool enter = ImGui::InputText( "##name", widgetNewName, sizeof( widgetNewName ), ImGuiInputTextFlags_EnterReturnsTrue );
			ImGui::SameLine();
			if( ( ImGui::Button( "Make" ) || enter ) && widgetNewName[0] != '\0' )
			{
				made = MakeWidget( window, widgetNewName );
				ImGui::CloseCurrentPopup();
			}
			ImGui::EndPopup();
		}
		return made;
	}
	const idStr widget = GuiWidgets::WidgetOf( doc, copy );
	ImGui::Spacing();
	ImGui::TextColored( UI::Accent(), ICON_CARDS "  %s", copy == window ? va( "A %s", widget.c_str() ) : va( "In %s, a %s", doc.windows[copy].name.c_str(), widget.c_str() ) );
	UI::Tip( "A copy of your widget: it follows the widget, except what's changed here" );
	if( ImGui::SmallButton( "Change the widget" ) )
	{
		const idStr path = GuiWidgets::WidgetPath( widget );
		if( Open( path ) )
		{
			return true;
		}
	}
	UI::Tip( "Opens the widget's own file. Every copy follows what you change there, in each GUI, when it's opened" );
	if( copy == window )
	{
		ImGui::SameLine();
		if( ImGui::SmallButton( "Unlink" ) && UnlinkWidget( copy ) )
		{
			return true;
		}
		UI::Tip( "It keeps what it is, and no longer follows the widget" );
	}
	idStrList entries;
	GuiWidgets::OverridesOf( doc, window, entries );
	for( int i = 0; i < entries.Num(); i++ )
	{
		ImGui::PushID( i );
		ImGui::TextDisabled( "Changed here: %s", GuiWidgets::EntryWords( entries[i] ).c_str() );
		ImGui::SameLine();
		if( ImGui::SmallButton( "As the widget" ) && RevertWidgetEntry( copy, entries[i] ) )
		{
			ImGui::PopID();
			return true;
		}
		ImGui::PopID();
	}
	return false;
}

// editorGuiWidgetMake <window> <name>
static void EditorGuiWidgetMake_f( const idCmdArgs& args )
{
	if( args.Argc() != 3 || !open )
	{
		common->Printf( "usage: editorGuiWidgetMake <window> <name>\n" );
		return;
	}
	MakeWidget( GuiDoc::FindWindow( doc, args.Argv( 1 ) ), args.Argv( 2 ) );
}

// editorGuiWidgetStamp <name> [x y] [parent]
static void EditorGuiWidgetStamp_f( const idCmdArgs& args )
{
	if( args.Argc() < 2 || !open )
	{
		common->Printf( "usage: editorGuiWidgetStamp <name> [x y] [parent]\n" );
		return;
	}
	const float x = args.Argc() >= 4 ? atof( args.Argv( 2 ) ) : 320.0f;
	const float y = args.Argc() >= 4 ? atof( args.Argv( 3 ) ) : 240.0f;
	const int parent = args.Argc() >= 5 ? GuiDoc::FindWindow( doc, args.Argv( 4 ) ) : -1;
	StampWidget( args.Argv( 1 ), parent, x, y );
}

// editorGuiWidgets: the project's widgets, and the copies in the open GUI with what each changed
static void EditorGuiWidgets_f( const idCmdArgs& args )
{
	ReadWidgetNames( true );
	for( int i = 0; i < widgetNames.Num(); i++ )
	{
		common->Printf( "gui widget %s: %s\n", widgetNames[i].c_str(), GuiWidgets::WidgetPath( widgetNames[i] ).c_str() );
	}
	int copies = 0;
	for( int w = 1; open && w < doc.windows.Num(); w++ )
	{
		const idStr widget = GuiWidgets::WidgetOf( doc, w );
		if( widget.Length() == 0 )
		{
			continue;
		}
		copies++;
		idStrList entries;
		GuiWidgets::Overrides( doc, w, entries );
		idStr changed;
		for( int i = 0; i < entries.Num(); i++ )
		{
			changed += va( "%s%s", i > 0 ? "; " : "", entries[i].c_str() );
		}
		common->Printf( "gui copy %s of %s: %s\n", doc.windows[w].name.c_str(), widget.c_str(), changed.Length() ? changed.c_str() : "as the widget" );
	}
	common->Printf( "%d widgets, %d copies\n", widgetNames.Num(), copies );
}

// editorGuiWidgetSync: every copy made again from its widget
static void EditorGuiWidgetSync_f( const idCmdArgs& args )
{
	common->Printf( "gui: %d copies brought up to date\n", SyncWidgets( true ) );
}

// editorGuiWidgetRevert <window> <entry>: as the widget again
static void EditorGuiWidgetRevert_f( const idCmdArgs& args )
{
	const int window = args.Argc() == 3 && open ? GuiDoc::FindWindow( doc, args.Argv( 1 ) ) : -1;
	const int copy = window >= 0 ? GuiWidgets::CopyOf( doc, window ) : -1;
	if( copy < 0 )
	{
		common->Printf( "usage: editorGuiWidgetRevert <copy> <entry> (as editorGuiWidgets lists them)\n" );
		return;
	}
	const idStr name = args.Argv( 1 );
	const idStr entry = args.Argv( 2 );
	common->Printf( RevertWidgetEntry( copy, entry ) ? "gui: %s's %s is as the widget again\n" : "gui: %s hasn't changed %s\n", name.c_str(), entry.c_str() );
}

// editorGuiWidgetUnlink <copy>
static void EditorGuiWidgetUnlink_f( const idCmdArgs& args )
{
	const int window = args.Argc() == 2 && open ? GuiDoc::FindWindow( doc, args.Argv( 1 ) ) : -1;
	if( window < 0 || !UnlinkWidget( window ) )
	{
		common->Printf( "usage: editorGuiWidgetUnlink <copy>\n" );
		return;
	}
	common->Printf( "gui: %s no longer follows its widget\n", args.Argv( 1 ) );
}

static void NoteWidgetOverrides()
{
	// what differs in a copy from its widget is the copy's own from now on
	if( widgetsSynced && open && doc.windows.Num() > 1 && IsDaedalusFile() && doc.text.Find( "widget" ) >= 0 )
	{
		GuiWidgets::NoteOverrides( doc );
	}
}

// the widgets to stamp in: click for the middle of what's picked, or drag onto the screen
static void DrawPalette()
{
	for( int s = 0; s < GuiKit::STAMP_NUM; s++ )
	{
		if( s > 0 )
		{
			ImGui::SameLine();
		}
		const GuiKit::stamp_t stamp = ( GuiKit::stamp_t )s;
		const bool stampPressed = ImGui::Button( va( "%s  %s", GuiKit::StampIcon( stamp ), GuiKit::StampWord( stamp ) ) );
		UI::Mark( va( "gui:stamp:%s", GuiKit::StampName( stamp ) ) );
		if( stampPressed )
		{
			int parent = selected >= 0 && IsHolder( selected ) ? selected : ( selected > 0 ? doc.windows[selected].parent : 0 );
			parent = parent >= 0 ? parent : 0;
			const GuiDoc::window_t& p = doc.windows[parent];
			const idVec4 at = p.rectKnown ? p.absolute : idVec4( 0, 0, 640, 480 );
			Stamp( s, parent, at.x + at.z * 0.5f, at.y + at.w * 0.5f );
		}
		if( ImGui::BeginDragDropSource() )
		{
			ImGui::SetDragDropPayload( STAMP_PAYLOAD, &s, sizeof( s ) );
			ImGui::Text( "%s  %s", GuiKit::StampIcon( stamp ), GuiKit::StampWord( stamp ) );
			ImGui::EndDragDropSource();
		}
		UI::Tip( va( "%s\nClick to put one in the middle of what's picked, or drag it onto the screen.", GuiKit::StampHelp( stamp ) ) );
	}
	DrawYours();
}

static void DrawTreeNode( int index )
{
	const GuiDoc::window_t& w = doc.windows[index];
	ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_DefaultOpen;
	if( w.children.Num() == 0 )
	{
		flags |= ImGuiTreeNodeFlags_Leaf;
	}
	if( selected == index )
	{
		flags |= ImGuiTreeNodeFlags_Selected;
	}
	const GuiDoc::setting_t* visible = GuiDoc::FindSetting( w, "visible" );
	const bool hidden = visible != NULL && visible->value == "0";
	if( hidden )
	{
		ImGui::PushStyleColor( ImGuiCol_Text, ImGui::GetStyleColorVec4( ImGuiCol_TextDisabled ) );
	}
	const bool nodeOpen = ImGui::TreeNodeEx( va( "%s%s##w%d", w.name.c_str(), GuiWidgets::WidgetOf( doc, index ).Length() ? "  " ICON_CARDS : "", index ), flags );
	if( hidden )
	{
		ImGui::PopStyleColor();
	}
	if( ImGui::IsItemClicked() )
	{
		selected = index;
		selectedStyle = -1;
	}
	if( ImGui::IsItemHovered() )
	{
		ImGui::SetTooltip( "%s, line %d%s", w.kind.c_str(), w.line, hidden ? "\nHidden until something shows it" : "" );
	}
	if( nodeOpen )
	{
		for( int c = 0; c < w.children.Num(); c++ )
		{
			if( !GuiDoc::IsAnimWindow( doc, w.children[c] ) )	// on the timeline
			{
				DrawTreeNode( w.children[c] );
			}
		}
		ImGui::TreePop();
	}
}

static void DrawStyleList()
{
	if( !IsDaedalusFile() )
	{
		return;
	}
	const bool show = ImGui::TreeNodeEx( "Styles##styles", ImGuiTreeNodeFlags_SpanAvailWidth | ( doc.styles.Num() > 0 ? ImGuiTreeNodeFlags_DefaultOpen : 0 ) );
	UI::Tip( "Looks that windows share: change a style and every window that uses it follows" );
	if( !show )
	{
		return;
	}
	for( int i = 0; i < doc.styles.Num(); i++ )
	{
		const int users = GuiDoc::StyleUsers( doc, i );
		if( ImGui::Selectable( va( ICON_PAINT " %s##style%d", doc.styles[i].name.c_str(), i ), selectedStyle == i ) )
		{
			selectedStyle = i;
		}
		if( ImGui::IsItemHovered() )
		{
			ImGui::SetTooltip( "%d %s, line %d", users, users == 1 ? "window uses it" : "windows use it", doc.styles[i].line );
		}
	}
	if( ImGui::SmallButton( ICON_PLUS " New style" ) )
	{
		const int style = NewStyle( GuiDoc::FreeStyleName( doc, "Style" ), selected > 0 ? selected : -1 );
		if( style >= 0 )
		{
			selectedStyle = style;
		}
	}
	UI::Tip( selected > 0 ? "A style with the selected window's look, which it then uses" : "An empty style" );
	ImGui::TreePop();
	ImGui::Separator();
}

/*
===============================================================================

	Pretend game values (3.9d1)

===============================================================================
*/

// what the game sets, in plain words, and a number's usual range
struct gameValue_t
{
	const char*	name;
	const char*	words;
	float		low, high;	// both 0: words, not a number
};
static const gameValue_t gameValues[] =
{
	{ "player_health", "Health", 0, 100 },
	{ "player_maxhealth", "Most health", 0, 200 },
	{ "player_armor", "Armor", 0, 100 },
	{ "player_maxarmor", "Most armor", 0, 200 },
	{ "player_stamina", "Stamina (0 to 100)", 0, 100 },
	{ "player_ammo", "Ammo in the weapon", 0, 60 },
	{ "player_clips", "Ammo's clips", 0, 10 },
	{ "player_totalammo", "All the weapon's ammo", 0, 300 },
	{ "player_allammo", "Ammo, as the game writes it (\"12/48\")", 0, 0 },
	{ "player_clip_low", "Clip low (1 or 0)", 0, 1 },
	{ "player_clip_empty", "Clip empty (1 or 0)", 0, 1 },
	{ "player_ammo_empty", "Out of ammo (1 or 0)", 0, 1 },
	{ "player_hr", "Heart rate", 40, 180 },
	{ "player_powerup", "A power-up's on (1 or 0)", 0, 1 },
	{ "player_poweruptime", "Power-up's time left", 0, 30 },
	{ "message", "A message", 0, 0 },
	{ "pda_name", "PDA: whose it is", 0, 0 },
	{ "pda_title", "PDA: their job", 0, 0 },
	{ "pda_id", "PDA: their number", 0, 0 },
	{ "pda_icon", "PDA: their picture", 0, 0 },
	{ "pda_location", "PDA: where they work, or where the player is", 0, 0 },
	{ "pda_personal", "PDA: the player's own (1 or 0)", 0, 1 },
	{ "pda_none", "PDA: none yet (1 or 0)", 0, 1 },
	{ "pda_emails", "PDA: how many messages", 0, 20 },
	{ "pda_videos", "PDA: how many videos", 0, 20 },
	{ "audioLogCount", "PDA: how many audio logs", 0, 20 },
	{ "pda_playing", "PDA: playing (1 a log, 2 a video)", 0, 2 },
	{ "PDASecurityClearance", "PDA: clearance", 0, 0 },
	{ "PDAEmailTitle", "Message: subject", 0, 0 },
	{ "PDAEmailText", "Message: its words", 0, 0 },
	{ "PDAEmailFrom", "Message: who from", 0, 0 },
	{ "PDAEmailTo", "Message: who to", 0, 0 },
	{ "PDAEmailDate", "Message: date", 0, 0 },
	{ "PDAAudioTitle", "Audio log: name", 0, 0 },
	{ "PDAAudioInfo", "Audio log: its words", 0, 0 },
	{ "PDAVideoTitle", "Video: name", 0, 0 },
	{ "PDAVideoInfo", "Video: its words", 0, 0 },
	{ "PDAVideoIcon", "Video: its still", 0, 0 },
	{ "PDAVideoVid", "Video: the moving picture", 0, 0 },
	{ "missionobjective", "The mission", 0, 0 },
	{ "objective1", "Objective 1 (1 or 0)", 0, 1 },
	{ "objectivetitle1", "Objective 1", 0, 0 },
	{ "objectivetext1", "Objective 1: more about it", 0, 0 },
	{ "objectiveshot1", "Objective 1: its picture", 0, 0 },
	{ "objectivetitle2", "Objective 2", 0, 0 },
	{ "objectivetext2", "Objective 2: more about it", 0, 0 },
	{ "objectivetitle3", "Objective 3", 0, 0 },
	{ "objectivetext3", "Objective 3: more about it", 0, 0 },
	{ "inv_count", "How many things they carry", 0, 16 },
	{ "inv_name_0", "Carried: the first thing", 0, 0 },
	{ "inv_name_1", "Carried: the second thing", 0, 0 },
	{ "inv_name_2", "Carried: the third thing", 0, 0 },
	{ "inv_name_3", "Carried: the fourth thing", 0, 0 },
	{ NULL, NULL, 0, 0 }
};

static const gameValue_t* GameValue( const char* name )
{
	for( int i = 0; gameValues[i].name != NULL; i++ )
	{
		if( idStr::Icmp( name, gameValues[i].name ) == 0 )
		{
			return &gameValues[i];
		}
	}
	return NULL;
}

}	// namespace Gui

bool GuiCheck::IsGameValue( const char* name )
{
	return Gui::GameValue( name ) != NULL;
}

namespace Gui
{

bool SetPretend( const char* name, const char* value )
{
	if( !open )
	{
		return false;
	}
	Remember();
	const bool done = GuiDoc::SetPretend( doc, name, value );
	Changed();
	if( done && value != NULL && value[0] != '\0' )
	{
		Help::Event( va( "gui.pretend:%s", name ) );
	}
	return done;
}

static char pretendNewName[64];

// 3.9f2: what would trouble a player, for the open file
static idList<GuiCheck::issue_t> issues;
static int issuesChecked = -1000;
static int issuesRevision = -1;

static idWindow* PreviewDesktop();

// a Screen in the level shows it (read up close)
static bool OnAWall()
{
	const idMapFile* map = document.Map();
	for( int e = 1; map != NULL && e < map->GetNumEntities(); e++ )
	{
		const idDict& keys = map->GetEntity( e )->epairs;
		if( doc.path.Icmp( keys.GetString( "gui" ) ) == 0 || doc.path.Icmp( keys.GetString( "gui2" ) ) == 0 || doc.path.Icmp( keys.GetString( "gui3" ) ) == 0 )
		{
			return true;
		}
	}
	return false;
}

static void UpdateIssues()
{
	const int now = Sys_Milliseconds();
	static int changedAt = 0;
	if( issuesRevision != revision )
	{
		changedAt = now;
	}
	// just changed: again soon, as the canvas catches up; then now and then (a picture or font brought in)
	if( !open || ( issuesRevision == revision && now - issuesChecked < ( now - changedAt < 1500 ? 500 : 5000 ) ) )
	{
		return;
	}
	issuesChecked = now;
	issuesRevision = revision;
	GuiCheck::Check( doc, PreviewDesktop(), !IsLevelHud() && OnAWall(), issues );
}

static void DrawIssues()
{
	UpdateIssues();
	if( issues.Num() == 0 )
	{
		return;
	}
	int warnings = 0;
	for( int i = 0; i < issues.Num(); i++ )
	{
		warnings += issues[i].severity >= Problems::SEV_WARNING ? 1 : 0;
	}
	ImGui::PushStyleColor( ImGuiCol_Text, warnings > 0 ? ImVec4( 0.95f, 0.75f, 0.3f, 1.0f ) : ImGui::GetStyleColorVec4( ImGuiCol_Text ) );
	const bool show = ImGui::TreeNodeEx( va( "%s  Problems (%d)##guiissues", ICON_WARNING, issues.Num() ), ImGuiTreeNodeFlags_SpanAvailWidth | ( warnings > 0 ? ImGuiTreeNodeFlags_DefaultOpen : 0 ) );
	ImGui::PopStyleColor();
	UI::Tip( "What would trouble a player: small or hard-to-read text, buttons the gamepad can't get to, values nothing sets, windows off the screen, fonts and pictures that aren't there. Click one to pick its window" );
	if( !show )
	{
		return;
	}
	for( int i = 0; i < issues.Num(); i++ )
	{
		const GuiCheck::issue_t& is = issues[i];
		ImGui::PushID( i );
		ImGui::PushTextWrapPos( 0.0f );
		const ImVec4 colour = is.severity >= Problems::SEV_WARNING ? ImVec4( 0.95f, 0.75f, 0.3f, 1.0f ) : ImGui::GetStyleColorVec4( ImGuiCol_TextDisabled );
		ImGui::TextColored( colour, "%s", is.severity >= Problems::SEV_WARNING ? ICON_WARNING : ICON_INFO );
		ImGui::SameLine();
		ImGui::TextUnformatted( is.text );
		ImGui::PopTextWrapPos();
		if( ImGui::IsItemHovered() )
		{
			ImGui::SetTooltip( "%s", is.next.c_str() );
		}
		if( ImGui::IsItemClicked() && is.window.Length() > 0 )
		{
			const int w = GuiDoc::FindWindow( doc, is.window );
			if( w >= 0 )
			{
				selected = w;
				selectedStyle = -1;
			}
		}
		ImGui::PopID();
	}
	ImGui::TreePop();
}

static void DrawPretend()
{
	idStrList names;
	GuiDoc::ReadValues( doc, names );
	ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_SpanAvailWidth | ( doc.pretend.Num() > 0 ? ImGuiTreeNodeFlags_DefaultOpen : 0 );
	const bool show = ImGui::TreeNodeEx( va( "Pretend values (%d)##pretend", names.Num() ), flags );
	UI::Mark( "gui:pretend" );
	UI::Tip( "Game values the GUI reads, pretended so you can see it as it would look: health at 10 for the low-health HUD. Saved with the GUI for previews only: the game never reads them" );
	if( !show )
	{
		return;
	}
	for( int i = 0; i < names.Num(); i++ )
	{
		ImGui::PushID( i );
		const gameValue_t* known = GameValue( names[i] );
		const idStr value = GuiDoc::PretendValue( doc, names[i] );
		const bool pretending = GuiDoc::PretendValue( doc, names[i] ).Length() > 0 || ( doc.pretend.Num() > 0 && GuiDoc::FindSetting( doc.pretend[0], names[i] ) != NULL );
		ImGui::TextUnformatted( known != NULL ? known->words : names[i].c_str() );
		if( ImGui::IsItemHovered() )
		{
			ImGui::SetTooltip( "gui::%s", names[i].c_str() );
		}
		ImGui::SetNextItemWidth( -ImGui::GetFrameHeight() - 4.0f );
		bool changed = false;
		if( known != NULL && known->high > known->low )
		{
			float v = pretending ? ( float )atof( value ) : known->low;
			const bool whole = known->high - known->low >= 1.0f;
			ImGui::SliderFloat( "##v", &v, known->low, known->high, pretending ? ( whole ? "%.0f" : "%.2f" ) : "as the game sets it" );
			if( ImGui::IsItemDeactivatedAfterEdit() )
			{
				changed = SetPretend( names[i], whole ? va( "%d", ( int )idMath::Floor( v + 0.5f ) ) : va( "%g", v ) );
			}
		}
		else
		{
			char text[256];
			idStr::Copynz( text, value, sizeof( text ) );
			if( ImGui::InputTextWithHint( "##v", "as the game sets it", text, sizeof( text ), ImGuiInputTextFlags_EnterReturnsTrue ) )
			{
				changed = SetPretend( names[i], text );
			}
		}
		if( !changed && pretending )
		{
			ImGui::SameLine();
			if( ImGui::SmallButton( ICON_CLOSE ) )
			{
				changed = SetPretend( names[i], "" );
			}
			UI::Tip( "Stop pretending: as the game sets it" );
		}
		ImGui::PopID();
		if( changed )
		{
			break;	// read again next frame
		}
	}
	// one the file doesn't read yet (a script may build its name)
	ImGui::SetNextItemWidth( -1 );
	if( ImGui::BeginCombo( "##pretendnew", "Pretend another" ) )
	{
		for( int i = 0; gameValues[i].name != NULL; i++ )
		{
			if( names.FindIndex( gameValues[i].name ) < 0 && ImGui::Selectable( gameValues[i].words ) )
			{
				SetPretend( gameValues[i].name, gameValues[i].high > gameValues[i].low ? va( "%g", gameValues[i].high * 0.5f ) : "text" );
			}
		}
		ImGui::Separator();
		ImGui::SetNextItemWidth( -1 );
		if( ImGui::InputTextWithHint( "##pretendname", "or a name: gui::...", pretendNewName, sizeof( pretendNewName ), ImGuiInputTextFlags_EnterReturnsTrue ) )
		{
			idStr name = pretendNewName;
			name.StripLeading( "gui::" );
			if( SetPretend( name, "1" ) )
			{
				pretendNewName[0] = '\0';
			}
		}
		ImGui::EndCombo();
	}
	ImGui::TreePop();
	ImGui::Separator();
}

static void DrawTree( float width )
{
	ImGui::BeginChild( "##guitree", ImVec2( width, 0 ), true );
	DrawIssues();
	DrawPretend();
	DrawStyleList();
	if( doc.windows.Num() > 0 )
	{
		DrawTreeNode( 0 );
		for( int i = 1; i < doc.windows.Num(); i++ )
		{
			if( doc.windows[i].parent < 0 )
			{
				DrawTreeNode( i );
			}
		}
	}
	ImGui::EndChild();
}

static float Snapped( float v )
{
	return snap ? idMath::Rint( v / 8.0f ) * 8.0f : idMath::Rint( v );
}

static int WindowArg( const char* name );

// ---------------------------------------------------------------------------
// 3.9d5: the gamepad. The D-pad (and stick, and arrow keys) move the focus between buttons, A presses the one
// focused, B goes back. Each way goes to the nearest button that way (idWindow::PadNeighbour) unless the
// button names one (focusup/down/left/right); the menu starts on focusfirst, or the top left one. The canvas
// draws the arrows the game follows: read from the canvas's own GUI, so they're never a guess
// ---------------------------------------------------------------------------

static idWindow* PreviewDesktop()
{
	if( preview != NULL && !uiManager->IsKept( preview ) )
	{
		preview = NULL;		// a level load freed it; the canvas makes another when it next draws
	}
	return preview != NULL ? static_cast<idUserInterfaceLocal*>( preview )->GetDesktop() : NULL;
}

static void ReadPadMap( idList<idWindow::padLink_t>& links, idStr& start, idStr& focused )
{
	links.Clear();
	start.Clear();
	focused.Clear();
	idWindow* desktop = PreviewDesktop();
	if( desktop != NULL && IsDaedalusFile() )
	{
		desktop->PadMap( links, start, focused );
	}
}

// what the gamepad can move to: a button, or a text field, slider, choice, list or key binding
static bool IsPadWindow( int window )
{
	if( window <= 0 || window >= doc.windows.Num() || GuiDoc::IsAnimWindow( doc, window ) )
	{
		return false;
	}
	static const char* const kinds[] = { "editDef", "choiceDef", "sliderDef", "listDef", "bindDef", NULL };
	for( int i = 0; kinds[i] != NULL; i++ )
	{
		if( doc.windows[window].kind.Icmp( kinds[i] ) == 0 )
		{
			return true;
		}
	}
	return IsButton( window );
}

static int PadDirArg( const char* word )
{
	for( int d = 0; d < idWindow::PAD_DIRS; d++ )
	{
		if( idStr::Icmp( word, idWindow::PadDirWord( d ) ) == 0 )
		{
			return d;
		}
	}
	return -1;
}

static idStr PadNamedOf( int window, const char* key )
{
	const GuiDoc::setting_t* s = window >= 0 && window < doc.windows.Num() ? GuiDoc::FindSetting( doc.windows[window], key ) : NULL;
	if( s == NULL )
	{
		return "";
	}
	idStr v = s->value;
	v.StripQuotes();
	return v;
}

// a way the gamepad goes from a window ("" : the nearest), or where it starts (window 0, key focusfirst)
static bool SetPadKey( int window, const char* key, const char* target )
{
	if( window < 0 || window >= doc.windows.Num() || !IsDaedalusFile() )
	{
		return false;
	}
	if( target != NULL && target[0] != '\0' && !IsPadWindow( GuiDoc::FindWindow( doc, target ) ) )
	{
		common->Printf( "gui: %s isn't a button the gamepad can go to\n", target );
		return false;
	}
	Remember();
	bool done = true;
	if( target == NULL || target[0] == '\0' )
	{
		done = GuiDoc::RemoveSetting( doc, window, key ) || true;
	}
	else
	{
		done = GuiDoc::SetValue( doc, window, key, va( "\"%s\"", target ) );
	}
	if( !done )
	{
		undoText.RemoveIndex( undoText.Num() - 1 );
		return false;
	}
	Changed();
	return true;
}

static void DrawPadArrow( ImDrawList* draw, const ImVec2& origin, float scale, const idWindow::padLink_t& l, ImU32 colour, float thick )
{
	static const ImVec2 ways[idWindow::PAD_DIRS] = { ImVec2( 0, -1 ), ImVec2( 0, 1 ), ImVec2( -1, 0 ), ImVec2( 1, 0 ) };
	const ImVec2 way = ways[l.dir];
	auto side = [&]( const idVec4& r, float sign )
	{
		// the middle of the side facing way (sign 1) or away from it (-1)
		return ImVec2( origin.x + ( r.x + r.z * 0.5f + way.x * sign * r.z * 0.5f ) * scale,
					   origin.y + ( r.y + r.w * 0.5f + way.y * sign * r.w * 0.5f ) * scale );
	};
	// there and back again side by side, not on top of each other
	const float shift = ( l.dir == idWindow::PAD_DOWN || l.dir == idWindow::PAD_RIGHT ? 1.0f : -1.0f ) * 4.0f * UI::Scale();
	const ImVec2 across( -way.y * shift, way.x * shift );
	ImVec2 a = side( l.fromRect, 1.0f );
	ImVec2 b = side( l.toRect, -1.0f );
	a = ImVec2( a.x + across.x, a.y + across.y );
	b = ImVec2( b.x + across.x, b.y + across.y );
	const float reach = Max( 12.0f * UI::Scale(), idMath::Sqrt( ( b.x - a.x ) * ( b.x - a.x ) + ( b.y - a.y ) * ( b.y - a.y ) ) * 0.4f );
	const ImVec2 c1( a.x + way.x * reach, a.y + way.y * reach );
	const ImVec2 c2( b.x - way.x * reach, b.y - way.y * reach );
	const float head = 7.0f * UI::Scale();
	const ImVec2 tip = b;
	const ImVec2 back( b.x - way.x * head, b.y - way.y * head );
	draw->AddBezierCubic( a, c1, c2, back, colour, thick );
	draw->AddTriangleFilled( tip, ImVec2( back.x - way.y * head * 0.55f, back.y + way.x * head * 0.55f ), ImVec2( back.x + way.y * head * 0.55f, back.y - way.x * head * 0.55f ), colour );
	draw->AddCircleFilled( a, 2.5f * UI::Scale(), colour );
}

// on the canvas: where the gamepad goes from the picked button (from every one with Gamepad on), and where it starts
static void DrawPadArrows( ImDrawList* draw, const ImVec2& origin, float scale )
{
	if( !IsDaedalusFile() || ( !padShown && !IsPadWindow( selected ) ) )
	{
		return;
	}
	idList<idWindow::padLink_t> links;
	idStr start, focused;
	ReadPadMap( links, start, focused );
	const ImVec4 accent = UI::Accent();
	const idStr pickedName = selected >= 0 && selected < doc.windows.Num() ? doc.windows[selected].name : "";
	for( int i = 0; i < links.Num(); i++ )
	{
		const idWindow::padLink_t& l = links[i];
		const bool mine = l.from.Icmp( pickedName ) == 0;
		if( !padShown && !mine )
		{
			continue;
		}
		// one picked: a named way in the accent, the nearest in white; the rest fainter
		const float alpha = mine || pickedName.Length() == 0 || !IsPadWindow( selected ) ? 0.95f : 0.45f;
		const ImVec4 c = l.named ? ImVec4( accent.x, accent.y, accent.z, alpha ) : ImVec4( 0.92f, 0.94f, 0.97f, alpha * 0.85f );
		DrawPadArrow( draw, origin, scale, l, ImGui::GetColorU32( c ), ( mine ? 2.5f : 1.5f ) * UI::Scale() );
	}
	// where it starts
	for( int i = 0; i < links.Num() && start.Length() > 0; i++ )
	{
		if( links[i].from.Icmp( start ) == 0 )
		{
			const idVec4& r = links[i].fromRect;
			const ImVec2 at( origin.x + r.x * scale, origin.y + r.y * scale );
			const char* label = "Start";
			const ImVec2 size = ImGui::CalcTextSize( label );
			const float pad = 3.0f * UI::Scale();
			const ImVec2 lo( at.x, at.y - size.y - pad * 2.0f );
			draw->AddRectFilled( lo, ImVec2( lo.x + size.x + pad * 2.0f, at.y ), ImGui::GetColorU32( accent ), 3.0f * UI::Scale() );
			draw->AddText( ImVec2( lo.x + pad, lo.y + pad ), IM_COL32( 10, 14, 18, 255 ), label );
			break;
		}
	}
}

// the picked button's ways, or (the top window) where the menu starts
static bool DrawGamepad( int window )
{
	if( !IsDaedalusFile() || ( window != 0 && !IsPadWindow( window ) ) )
	{
		return false;
	}
	idList<int> buttons;
	for( int i = 1; i < doc.windows.Num(); i++ )
	{
		if( IsPadWindow( i ) )
		{
			buttons.Append( i );
		}
	}
	if( window == 0 && buttons.Num() == 0 )
	{
		return false;
	}
	ImGui::Spacing();
	ImGui::TextColored( UI::Accent(), ICON_MOVE "  Gamepad" );
	UI::Tip( "The D-pad, the stick and the arrow keys move between buttons; A or Enter presses the one picked, B goes back (its Do for Escape). Each way goes to the nearest button that way, or to one you choose. Gamepad on the toolbar shows every way" );
	idList<idWindow::padLink_t> links;
	idStr start, focused;
	ReadPadMap( links, start, focused );
	const char* const dirLabels[idWindow::PAD_DIRS] = { "Up", "Down", "Left", "Right" };
	const int count = window == 0 ? 1 : idWindow::PAD_DIRS;
	for( int d = 0; d < count; d++ )
	{
		const char* key = window == 0 ? "focusfirst" : va( "focus%s", idWindow::PadDirWord( d ) );
		const idStr named = PadNamedOf( window, key );
		// what it does without one named
		idStr nearest;
		for( int i = 0; i < links.Num() && window != 0; i++ )
		{
			if( links[i].dir == d && links[i].from.Icmp( doc.windows[window].name ) == 0 && !links[i].named )
			{
				nearest = links[i].to;
			}
		}
		const idStr automatic = window == 0 ? ( start.Length() && named.Length() == 0 ? va( "The top left one (%s)", start.c_str() ) : "The top left one" ) :
								nearest.Length() ? va( "Nearest (%s)", nearest.c_str() ) : named.Length() ? "Nearest" : "Nearest (none: stays)";
		ImGui::PushID( d );
		ImGui::TextUnformatted( window == 0 ? "Starts on" : dirLabels[d] );
		ImGui::SameLine( ImGui::GetFontSize() * 5.0f );
		ImGui::SetNextItemWidth( -1.0f );
		bool changed = false;
		if( ImGui::BeginCombo( "##way", named.Length() ? named.c_str() : automatic.c_str() ) )
		{
			if( ImGui::Selectable( automatic.c_str(), named.Length() == 0 ) && named.Length() )
			{
				changed = SetPadKey( window, key, "" );
			}
			for( int i = 0; i < buttons.Num() && !changed; i++ )
			{
				const idStr& name = doc.windows[buttons[i]].name;
				if( buttons[i] == window )
				{
					continue;
				}
				if( ImGui::Selectable( name.c_str(), named.Icmp( name ) == 0 ) && named.Icmp( name ) != 0 )
				{
					changed = SetPadKey( window, key, name );
				}
			}
			ImGui::EndCombo();
		}
		ImGui::PopID();
		if( changed )
		{
			return true;	// the windows were read again
		}
	}
	return false;
}

// editorGuiPad: every way the gamepad goes in the canvas's GUI, where it starts and where the focus is
static void EditorGuiPad_f( const idCmdArgs& args )
{
	if( !open || PreviewDesktop() == NULL )
	{
		common->Printf( "usage: editorGuiPad (a GUI open, with the GUI panel shown)\n" );
		return;
	}
	if( args.Argc() == 2 )
	{
		// editorGuiPad show|hide: every arrow on the canvas, as the toolbar's Gamepad
		padShown = idStr::Icmp( args.Argv( 1 ), "show" ) == 0;
	}
	idList<idWindow::padLink_t> links;
	idStr start, focused;
	ReadPadMap( links, start, focused );
	if( !IsDaedalusFile() )
	{
		common->Printf( "gui pad: a classic GUI, as stock DOOM 3: no gamepad focus\n" );
		return;
	}
	common->Printf( "gui pad starts on %s\n", start.Length() ? start.c_str() : "(no buttons)" );
	for( int i = 0; i < links.Num(); i++ )
	{
		const idWindow::padLink_t& l = links[i];
		common->Printf( "gui pad: %s %s -> %s%s\n", l.from.c_str(), idWindow::PadDirWord( l.dir ), l.to.c_str(), l.named ? " (named)" : "" );
	}
	common->Printf( "gui pad focus: %s\n", focused.Length() ? focused.c_str() : "(none)" );
}

// editorGuiPadSet <window> <up|down|left|right|first> <window|nearest>
static void EditorGuiPadSet_f( const idCmdArgs& args )
{
	const int window = args.Argc() == 4 ? WindowArg( args.Argv( 1 ) ) : -1;
	const bool first = args.Argc() == 4 && idStr::Icmp( args.Argv( 2 ), "first" ) == 0;
	const int dir = args.Argc() == 4 ? PadDirArg( args.Argv( 2 ) ) : -1;
	if( window < 0 || ( dir < 0 && !first ) )
	{
		common->Printf( "usage: editorGuiPadSet <window> <up|down|left|right> <window|nearest>, or editorGuiPadSet Desktop first <window|topleft>\n" );
		return;
	}
	if( !IsDaedalusFile() )
	{
		common->Printf( "gui: a classic GUI has no gamepad focus (stock DOOM 3): turn Classic off first\n" );
		return;
	}
	if( first ? window != 0 : !IsPadWindow( window ) )
	{
		common->Printf( first ? "gui: where it starts is the top window's\n" : "gui: %s isn't a button the gamepad can go to\n", doc.windows[window].name.c_str() );
		return;
	}
	const char* target = args.Argv( 3 );
	const bool automatic = idStr::Icmp( target, "nearest" ) == 0 || idStr::Icmp( target, "topleft" ) == 0;
	if( SetPadKey( window, first ? "focusfirst" : va( "focus%s", idWindow::PadDirWord( dir ) ), automatic ? "" : target ) )
	{
		common->Printf( "gui: %s %s: %s\n", doc.windows[window].name.c_str(), first ? "starts on" : idWindow::PadDirWord( dir ), automatic ? "the nearest" : target );
	}
}

// editorGuiPadPress <up|down|left|right|a|b|enter>: the gamepad (or key) pressed on the canvas's GUI, as the game sends it
static void EditorGuiPadPress_f( const idCmdArgs& args )
{
	static const char* const words[] = { "up", "down", "left", "right", "a", "b", "enter", "keyup", "keydown", NULL };
	static const int keys[] = { K_JOY_DPAD_UP, K_JOY_DPAD_DOWN, K_JOY_DPAD_LEFT, K_JOY_DPAD_RIGHT, K_JOY1, K_JOY2, K_ENTER, K_UPARROW, K_DOWNARROW };
	int key = -1;
	for( int i = 0; words[i] != NULL && args.Argc() == 2; i++ )
	{
		if( idStr::Icmp( args.Argv( 1 ), words[i] ) == 0 )
		{
			key = keys[i];
		}
	}
	if( key < 0 || PreviewDesktop() == NULL )
	{
		common->Printf( "usage: editorGuiPadPress <up|down|left|right|a|b|enter|keyup|keydown> (with the GUI panel shown)\n" );
		return;
	}
	sysEvent_t ev;
	memset( &ev, 0, sizeof( ev ) );
	ev.evType = SE_KEY;
	ev.evValue = key;
	ev.evValue2 = 1;
	const char* ret = preview->HandleEvent( &ev, Sys_Milliseconds() );
	ev.evValue2 = 0;
	preview->HandleEvent( &ev, Sys_Milliseconds() );
	idList<idWindow::padLink_t> links;
	idStr start, focused;
	ReadPadMap( links, start, focused );
	common->Printf( "gui pad pressed %s: focus %s%s%s\n", args.Argv( 1 ), focused.Length() ? focused.c_str() : "(none)", ret != NULL && ret[0] ? ", the game is told: " : "", ret != NULL ? ret : "" );
}

// 3.9f1: the canvas at a screen other than 4:3: a look at the GUI as the game lays it out there. Windows are
// picked where the engine puts them; moving and sizing stay at 4:3, where the rects are written
static bool PreviewScreenRect( int window, idVec4& r )
{
	idWindow* desktop = PreviewDesktop();
	if( desktop == NULL || window < 0 || window >= doc.windows.Num() )
	{
		return false;
	}
	// laid out as it's drawn: at the screen's shape, with its safe margin
	const previewShape_t& shape = previewShapes[previewShape];
	preview->SetAspect( shape.aspect );
	const float titleSafe = cvarSystem->GetCVarFloat( "hud_titlesafe" );
	cvarSystem->SetCVarFloat( "hud_titlesafe", shape.safe );
	const bool found = desktop->ScreenRectOf( doc.windows[window].name, r );
	cvarSystem->SetCVarFloat( "hud_titlesafe", titleSafe );
	return found;
}

static void DrawCanvasLook( const ImVec2& size )
{
	ImGui::BeginChild( "##guicanvas", size, true, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse );
	previewWanted = true;
	const previewShape_t& shape = previewShapes[previewShape];
	const bool daedalus = IsDaedalusFile();
	const float wide = 480.0f * shape.aspect;	// the screen in GUI units
	const ImVec2 avail = ImGui::GetContentRegionAvail();
	const float scale = Max( 0.1f, Min( avail.x / wide, avail.y / 480.0f ) );
	const ImVec2 screen( wide * scale, 480.0f * scale );
	const ImVec2 cursor = ImGui::GetCursorScreenPos();
	const ImVec2 origin( cursor.x + ( avail.x - screen.x ) * 0.5f, cursor.y + ( avail.y - screen.y ) * 0.5f );
	ImDrawList* draw = ImGui::GetWindowDrawList();
	const ImVec2 end( origin.x + screen.x, origin.y + screen.y );
	draw->AddRectFilled( origin, end, IM_COL32( 0, 0, 0, 255 ) );
	// a classic GUI stays 640 x 480 in the middle, as stock DOOM 3 draws it
	const float imageX = daedalus ? 0.0f : ( wide - 640.0f ) * 0.5f;
	const ImVec2 imageLo( origin.x + imageX * scale, origin.y );
	const ImVec2 imageHi( daedalus ? end.x : imageLo.x + 640.0f * scale, end.y );
	if( previewDrawn && previewMaterial != NULL )
	{
		draw->AddImage( ( ImTextureID )previewMaterial, imageLo, imageHi );
	}
	draw->AddRect( origin, end, IM_COL32( 90, 98, 110, 255 ) );
	const ImVec4 accent = UI::Accent();
	// the 4:3 middle the rects are written for, and the safe area
	if( daedalus )
	{
		const float x = ( wide - 640.0f ) * 0.5f * scale;
		draw->AddRect( ImVec2( origin.x + x, origin.y ), ImVec2( end.x - x, end.y ), IM_COL32( 255, 255, 255, 40 ) );
	}
	if( shape.safe > 0.0f )
	{
		const ImVec2 inset( screen.x * shape.safe, screen.y * shape.safe );
		draw->AddRect( ImVec2( origin.x + inset.x, origin.y + inset.y ), ImVec2( end.x - inset.x, end.y - inset.y ), IM_COL32( 240, 190, 80, 200 ), 0.0f, 0, 1.5f );
		draw->AddText( ImVec2( origin.x + inset.x + 4.0f, end.y - inset.y - ImGui::GetTextLineHeight() - 2.0f ), IM_COL32( 240, 190, 80, 220 ), "Safe area" );
	}
	auto toScreen = [&]( const idVec4& r, float offsetX )
	{
		return std::make_pair( ImVec2( origin.x + ( r.x + offsetX ) * scale, origin.y + r.y * scale ), ImVec2( origin.x + ( r.x + offsetX + r.z ) * scale, origin.y + ( r.y + r.w ) * scale ) );
	};
	ImGui::SetCursorScreenPos( origin );
	ImGui::InvisibleButton( "##screen", screen );
	const bool hovered = ImGui::IsItemHovered();
	const ImGuiIO& io = ImGui::GetIO();
	const float gx = ( io.MousePos.x - origin.x ) / scale - imageX;
	const float gy = ( io.MousePos.y - origin.y ) / scale;
	// what's under the mouse, as laid out here: the last (innermost, topmost) that holds the point
	int under = -1;
	for( int i = 1; hovered && i < doc.windows.Num(); i++ )
	{
		idVec4 r;
		if( !GuiDoc::IsAnimWindow( doc, i ) && PreviewScreenRect( i, r ) && gx >= r.x && gy >= r.y && gx < r.x + r.z && gy < r.y + r.w )
		{
			under = i;
		}
	}
	idVec4 r;
	if( under >= 0 && under != selected && PreviewScreenRect( under, r ) )
	{
		const auto box = toScreen( r, imageX );
		draw->AddRect( box.first, box.second, ImGui::GetColorU32( ImVec4( accent.x, accent.y, accent.z, 0.5f ) ) );
	}
	if( selected > 0 && PreviewScreenRect( selected, r ) )
	{
		const auto box = toScreen( r, imageX );
		draw->AddRect( box.first, box.second, ImGui::GetColorU32( accent ), 0.0f, 0, 2.0f );
	}
	if( hovered && ImGui::IsMouseClicked( ImGuiMouseButton_Left ) )
	{
		selected = under >= 0 ? under : 0;
		selectedStyle = -1;
	}
	if( hovered && ImGui::IsMouseDoubleClicked( ImGuiMouseButton_Left ) )
	{
		previewShape = 0;	// back to 4:3 to move it
	}
	DrawPadArrows( draw, ImVec2( origin.x + imageX * scale, origin.y ), scale );
	// what this is
	const char* note = daedalus ? va( "%s: as the game lays it out. Move and size at 4:3 (double-click)", shape.label ) :
					   va( "%s: a classic GUI stays 4:3 in the middle", shape.label );
	draw->AddText( ImVec2( cursor.x + 4.0f, cursor.y + 2.0f ), IM_COL32( 200, 205, 215, 200 ), note );
	ImGui::EndChild();
}

static void DrawCanvas( const ImVec2& size )
{
	if( previewShape != 0 )
	{
		DrawCanvasLook( size );
		return;
	}
	ImGui::BeginChild( "##guicanvas", size, true, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse );
	previewWanted = true;
	const ImVec2 avail = ImGui::GetContentRegionAvail();
	// 640x480, as big as fits
	const float scale = Max( 0.1f, Min( avail.x / 640.0f, avail.y / 480.0f ) );
	const ImVec2 screen( 640.0f * scale, 480.0f * scale );
	const ImVec2 cursor = ImGui::GetCursorScreenPos();
	const ImVec2 origin( cursor.x + ( avail.x - screen.x ) * 0.5f, cursor.y + ( avail.y - screen.y ) * 0.5f );
	ImDrawList* draw = ImGui::GetWindowDrawList();
	const ImVec2 end( origin.x + screen.x, origin.y + screen.y );
	draw->AddRectFilled( origin, end, IM_COL32( 0, 0, 0, 255 ) );
	if( previewDrawn && previewMaterial != NULL )
	{
		draw->AddImage( ( ImTextureID )previewMaterial, origin, end );
	}
	draw->AddRect( origin, end, IM_COL32( 90, 98, 110, 255 ) );

	auto toScreen = [&]( float x, float y )
	{
		return ImVec2( origin.x + x * scale, origin.y + y * scale );
	};

	ImGui::SetCursorScreenPos( origin );
	ImGui::InvisibleButton( "##screen", screen );
	const bool hovered = ImGui::IsItemHovered();
	const ImGuiIO& io = ImGui::GetIO();
	const float gx = ( io.MousePos.x - origin.x ) / scale;
	const float gy = ( io.MousePos.y - origin.y ) / scale;
	if( ImGui::BeginDragDropTarget() )
	{
		// where it would land
		const int holder = HolderAt( gx, gy );
		if( holder >= 0 && doc.windows[holder].rectKnown )
		{
			const idVec4& a = doc.windows[holder].absolute;
			draw->AddRect( toScreen( a.x, a.y ), toScreen( a.x + a.z, a.y + a.w ), ImGui::GetColorU32( UI::Accent() ), 0.0f, 0, 2.0f );
		}
		if( const ImGuiPayload* payload = ImGui::AcceptDragDropPayload( STAMP_PAYLOAD ) )
		{
			Stamp( *( const int* )payload->Data, -1, gx, gy );
		}
		if( const ImGuiPayload* payload = ImGui::AcceptDragDropPayload( WIDGET_PAYLOAD ) )
		{
			const int which = *( const int* )payload->Data;
			if( which >= 0 && which < widgetNames.Num() )
			{
				StampWidget( widgetNames[which], -1, gx, gy );
			}
		}
		ImGui::EndDragDropTarget();
	}

	// a stamp that just landed: a ring that settles onto it
	const int landed = landName.Length() > 0 ? GuiDoc::FindWindow( doc, landName ) : -1;
	const float landT = ( Sys_Milliseconds() - landMs ) / 450.0f;
	if( landed >= 0 && landT < 1.0f && doc.windows[landed].rectKnown )
	{
		const idVec4& a = doc.windows[landed].absolute;
		const float grow = ( 1.0f - landT ) * ( 1.0f - landT ) * 18.0f * UI::Scale();
		const ImVec4 accent = UI::Accent();
		const ImVec2 lo = toScreen( a.x, a.y );
		const ImVec2 hi = toScreen( a.x + a.z, a.y + a.w );
		draw->AddRectFilled( lo, hi, ImGui::GetColorU32( ImVec4( accent.x, accent.y, accent.z, 0.25f * ( 1.0f - landT ) ) ) );
		draw->AddRect( ImVec2( lo.x - grow, lo.y - grow ), ImVec2( hi.x + grow, hi.y + grow ), ImGui::GetColorU32( ImVec4( accent.x, accent.y, accent.z, 1.0f - landT ) ), 3.0f * UI::Scale(), 0, 2.0f );
	}

	// a selected container shows where its children go, with its gaps
	if( selected >= 0 && doc.windows[selected].rectKnown && GuiDoc::ArrangeOf( doc.windows[selected] ).layout != idWindow::LAYOUT_NONE && IsDaedalusFile() )
	{
		const GuiDoc::window_t& c = doc.windows[selected];
		for( int i = 0; i < c.children.Num(); i++ )
		{
			const GuiDoc::window_t& child = doc.windows[c.children[i]];
			if( !child.arranged )
			{
				continue;
			}
			const idVec4& a = child.absolute;
			const ImVec4 accent = UI::Accent();
			draw->AddRectFilled( toScreen( a.x, a.y ), toScreen( a.x + a.z, a.y + a.w ), ImGui::GetColorU32( ImVec4( accent.x, accent.y, accent.z, 0.10f ) ) );
			draw->AddText( toScreen( a.x + 2.0f, a.y + 1.0f ), ImGui::GetColorU32( ImVec4( accent.x, accent.y, accent.z, 0.8f ) ), va( "%d", i + 1 ) );
		}
	}
	// where the gamepad goes (3.9d5)
	DrawPadArrows( draw, origin, scale );
	// dragging inside a container: a bar where it would go
	if( dragging == DRAG_ORDER && selected > 0 )
	{
		const GuiDoc::window_t& w = doc.windows[selected];
		const GuiDoc::window_t& p = doc.windows[w.parent];
		const int to = OrderAt( selected, gx, gy );
		const int layout = GuiDoc::ArrangeOf( p ).layout;
		const int target = p.children[to];
		if( target != selected && doc.windows[target].arranged )
		{
			const idVec4& a = doc.windows[target].absolute;
			const bool after = to > p.children.FindIndex( selected );
			const ImU32 bar = ImGui::GetColorU32( UI::Accent() );
			if( layout == idWindow::LAYOUT_COLUMN )
			{
				const float y = after ? a.y + a.w : a.y;
				draw->AddLine( toScreen( a.x, y ), toScreen( a.x + a.z, y ), bar, 3.0f );
			}
			else
			{
				const float x = after ? a.x + a.z : a.x;
				draw->AddLine( toScreen( x, a.y ), toScreen( x, a.y + a.w ), bar, 3.0f );
			}
		}
	}

	// the selected window's outline and handles
	const float handle = 4.0f * UI::Scale();
	int hoverCorner = -1;
	if( selected >= 0 && doc.windows[selected].rectKnown )
	{
		const idVec4& a = doc.windows[selected].absolute;
		const ImVec2 corners[4] = { toScreen( a.x, a.y ), toScreen( a.x + a.z, a.y ), toScreen( a.x + a.z, a.y + a.w ), toScreen( a.x, a.y + a.w ) };
		draw->AddRect( corners[0], corners[2], ImGui::GetColorU32( UI::Accent() ), 0.0f, 0, 2.0f );
		for( int c = 0; c < 4; c++ )
		{
			const bool nearCorner = idMath::Fabs( io.MousePos.x - corners[c].x ) <= handle * 2 && idMath::Fabs( io.MousePos.y - corners[c].y ) <= handle * 2;
			if( nearCorner )
			{
				hoverCorner = c;
			}
			draw->AddRectFilled( ImVec2( corners[c].x - handle, corners[c].y - handle ), ImVec2( corners[c].x + handle, corners[c].y + handle ), nearCorner ? IM_COL32_WHITE : ImGui::GetColorU32( UI::Accent() ) );
		}
		draw->AddText( ImVec2( corners[0].x, corners[0].y - ImGui::GetFontSize() - 2.0f ), ImGui::GetColorU32( UI::Accent() ), doc.windows[selected].name );
	}
	else if( selected >= 0 )
	{
		draw->AddText( ImVec2( origin.x + 6.0f, origin.y + 6.0f ), ImGui::GetColorU32( UI::Muted() ), va( "%s's place is worked out while it runs, so it can't be dragged", doc.windows[selected].name.c_str() ) );
	}

	// the innermost window under the mouse
	int under = -1;
	if( hovered )
	{
		for( int i = 0; i < doc.windows.Num(); i++ )
		{
			const GuiDoc::window_t& w = doc.windows[i];
			const GuiDoc::setting_t* visible = GuiDoc::FindSetting( w, "visible" );
			if( !w.rectKnown || ( visible != NULL && visible->value == "0" ) )
			{
				continue;
			}
			if( gx >= w.absolute.x && gy >= w.absolute.y && gx < w.absolute.x + w.absolute.z && gy < w.absolute.y + w.absolute.w )
			{
				under = i;	// later ones are drawn on top
			}
		}
		if( under >= 0 && under != selected && dragging == DRAG_NONE )
		{
			const idVec4& a = doc.windows[under].absolute;
			draw->AddRect( toScreen( a.x, a.y ), toScreen( a.x + a.z, a.y + a.w ), IM_COL32( 200, 200, 210, 120 ) );
			ImGui::SetTooltip( "%s", doc.windows[under].name.c_str() );
		}
	}

	// pick, move, resize
	if( hovered && ImGui::IsMouseClicked( ImGuiMouseButton_Left ) )
	{
		if( hoverCorner >= 0 && selected > 0 )
		{
			dragging = DRAG_RESIZE;
			dragCorner = hoverCorner;
		}
		else
		{
			selected = under >= 0 ? under : selected;
			dragging = selected > 0 && doc.windows[selected].rectKnown ? DRAG_MOVE : DRAG_NONE;
			if( dragging == DRAG_MOVE && doc.windows[selected].arranged && IsDaedalusFile() )
			{
				dragging = DRAG_ORDER;	// its container places it: dragging changes its order
			}
		}
		if( dragging != DRAG_NONE )
		{
			dragFrom = doc.windows[selected].rect;
			dragMouse = io.MousePos;
			Remember();
		}
	}
	if( dragging != DRAG_NONE )
	{
		if( !ImGui::IsMouseDown( ImGuiMouseButton_Left ) && dragging == DRAG_ORDER )
		{
			dragging = DRAG_NONE;
			if( undoText.Num() > 0 && undoText[undoText.Num() - 1] == doc.text )
			{
				undoText.RemoveIndex( undoText.Num() - 1 );
			}
			const float moved = idMath::Fabs( io.MousePos.x - dragMouse.x ) + idMath::Fabs( io.MousePos.y - dragMouse.y );
			const int from = doc.windows[selected].parent >= 0 ? doc.windows[doc.windows[selected].parent].children.FindIndex( selected ) : -1;
			const int to = OrderAt( selected, gx, gy );
			if( moved > 4.0f && to != from )
			{
				SetOrder( selected, to );
			}
		}
		else if( dragging == DRAG_ORDER )
		{
			// nothing moves until it's let go
		}
		else if( !ImGui::IsMouseDown( ImGuiMouseButton_Left ) )
		{
			dragging = DRAG_NONE;
			if( undoText.Num() > 0 && undoText[undoText.Num() - 1] == doc.text )
			{
				undoText.RemoveIndex( undoText.Num() - 1 );		// it didn't move
			}
		}
		else if( selected > 0 )
		{
			const float dx = ( io.MousePos.x - dragMouse.x ) / scale;
			const float dy = ( io.MousePos.y - dragMouse.y ) / scale;
			idVec4 r = dragFrom;
			if( dragging == DRAG_MOVE )
			{
				r.x = Snapped( dragFrom.x + dx );
				r.y = Snapped( dragFrom.y + dy );
			}
			else
			{
				float left = dragFrom.x, top = dragFrom.y, right = dragFrom.x + dragFrom.z, bottom = dragFrom.y + dragFrom.w;
				if( dragCorner == 0 || dragCorner == 3 )
				{
					left = Snapped( left + dx );
				}
				else
				{
					right = Snapped( right + dx );
				}
				if( dragCorner == 0 || dragCorner == 1 )
				{
					top = Snapped( top + dy );
				}
				else
				{
					bottom = Snapped( bottom + dy );
				}
				r.Set( Min( left, right - 1.0f ), Min( top, bottom - 1.0f ), Max( 1.0f, right - left ), Max( 1.0f, bottom - top ) );
			}
			if( r != doc.windows[selected].rect )
			{
				SetRect( selected, r );
				Changed();
			}
		}
	}
	ImGui::EndChild();
}

// common settings for a new one, in plain words
static const char* const commonKeys[][2] =
{
	{ "rect", "Where and how big: x, y, width, height (on a 640 by 480 screen)" },
	{ "anchor", "How it follows a wider screen: left, right, hcenter, top, bottom, vcenter (left and right together stretch). Daedalus GUIs only" },
	{ "safe", "1 keeps it inside the safe area, away from the screen's edges. Daedalus GUIs only" },
	{ "layout", "Arranges the windows inside it: row, column or grid. Daedalus GUIs only" },
	{ "gap", "The space between the windows a row, column or grid arranges" },
	{ "padding", "The space inside a row's, column's or grid's edges" },
	{ "columns", "How many columns a grid has" },
	{ "align", "Where each child sits across a row or column, or in its grid cell: start, center, end or stretch" },
	{ "justify", "Where a row's or column's children sit together when there's room to spare: start, center or end" },
	{ "grow", "In a row or column: its share of the room to spare (0 keeps its own size)" },
	{ "corners", "Rounds its corners: the radius. Daedalus GUIs only" },
	{ "slice", "Its picture's edges that keep their size: left, top, right, bottom, in the picture's pixels. Daedalus GUIs only" },
	{ "slicescale", "How big those edges are drawn: GUI units a pixel (1 as they are)" },
	{ "statetime", "How long its states (hover, pressed...) take to fade in and out, in ms. Daedalus GUIs only" },
	{ "focusup", "Where the gamepad's D-pad goes up from this button (a window's name). Without it, the nearest that way. Daedalus GUIs only" },
	{ "focusdown", "Where the gamepad's D-pad goes down from this button (a window's name). Without it, the nearest that way. Daedalus GUIs only" },
	{ "focusleft", "Where the gamepad's D-pad goes left from this button (a window's name). Without it, the nearest that way. Daedalus GUIs only" },
	{ "focusright", "Where the gamepad's D-pad goes right from this button (a window's name). Without it, the nearest that way. Daedalus GUIs only" },
	{ "focusfirst", "On the top window: the button the gamepad starts on. Without it, the top left one. Daedalus GUIs only" },
	{ "mask", "1: its text and the windows inside it are cut to its shape (its rounded corners too); a picture: and to where the picture is solid (on the screen). Daedalus GUIs only" },
	{ "visible", "1 shows it, 0 hides it until something shows it" },
	{ "backcolor", "The colour behind it: red, green, blue, see-through (0 to 1)" },
	{ "forecolor", "The colour of its text" },
	{ "bordercolor", "The colour of its border" },
	{ "bordersize", "How thick its border is" },
	{ "background", "A picture or material behind it" },
	{ "matcolor", "Tints the background picture" },
	{ "text", "Words to show" },
	{ "font", "The font for its text" },
	{ "textscale", "How big its text is" },
	{ "textalign", "0 left, 1 centre, 2 right" },
	{ "noevents", "1: the mouse goes through it" },
	{ "notime", "1: its timed events don't run" },
	{ "rotate", "Turns it, in degrees" },
	{ "comment", "A note for whoever reads the file" },
	{ "style", "A style it shares with other windows: its looks, which its own settings win over. Daedalus GUIs only" },
	{ "hovercolor", "The colour of its text while the mouse is over it" },
	{ "textalignx", "Moves its text across" },
	{ "textaligny", "Moves its text down" },
	{ NULL, NULL }
};

static const char* KeyHelp( const char* key )
{
	for( int i = 0; commonKeys[i][0] != NULL; i++ )
	{
		if( idStr::Icmp( key, commonKeys[i][0] ) == 0 )
		{
			return commonKeys[i][1];
		}
	}
	return NULL;
}

// what a button does: its Dos as cards; the level's are the relay's own When/Do cards
/*
===============================================================================

	Breakpoints on GUI events (3.9e3). A GUI's script runs all at once, inside a frame, so the game
	stops just after the event: Play pauses and the panel shows the event, what it does, and every
	value it changed, before and after. Kept by the editor, given to the engine (idWindow)

===============================================================================
*/

struct guiBreak_t
{
	idStr	file;
	idStr	window;
	idStr	event;
};
static idList<guiBreak_t>	guiBreaks;
static idWindow::guiHit_t	guiStop;
static bool					guiStopped = false;
static void ( *guiResume )() = NULL;

static void SendGuiBreaks()
{
	idStrList keys;
	for( int i = 0; i < guiBreaks.Num(); i++ )
	{
		keys.Append( va( "%s|%s|%s", guiBreaks[i].file.c_str(), guiBreaks[i].window.c_str(), guiBreaks[i].event.c_str() ) );
	}
	idWindow::SetGuiBreakpoints( keys );
}

static int FindGuiBreak( const char* file, const char* window, const char* event )
{
	for( int i = 0; i < guiBreaks.Num(); i++ )
	{
		if( guiBreaks[i].file.Icmp( file ) == 0 && guiBreaks[i].window.Icmp( window ) == 0 && guiBreaks[i].event.Icmp( event ) == 0 )
		{
			return i;
		}
	}
	return -1;
}

static bool HasGuiBreak( int window, const char* event )
{
	return open && window >= 0 && window < doc.windows.Num() && FindGuiBreak( doc.path, doc.windows[window].name, event ) >= 0;
}

// on or off; returns whether it's on now
static bool ToggleGuiBreak( int window, const char* event )
{
	if( !open || window < 0 || window >= doc.windows.Num() )
	{
		return false;
	}
	const int at = FindGuiBreak( doc.path, doc.windows[window].name, event );
	if( at >= 0 )
	{
		guiBreaks.RemoveIndex( at );
	}
	else
	{
		guiBreak_t& b = guiBreaks.Alloc();
		b.file = doc.path;
		b.window = doc.windows[window].name;
		b.event = event;
	}
	SendGuiBreaks();
	return at < 0;
}

// the event's name as the engine says it ("onNamedEvent open"): words collapsed to one space
static idStr EventKey( const char* name )
{
	idStr out;
	bool space = false;
	for( const char* c = name; *c != '\0'; c++ )
	{
		if( *c == ' ' || *c == '\t' )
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

void SetDebugResume( void ( *resume )() )
{
	guiResume = resume;
}

bool DebugUpdate( bool playing )
{
	idWindow::guiHit_t hit;
	if( !idWindow::TakeGuiHit( hit ) )
	{
		return false;
	}
	if( !playing )
	{
		return false;	// the canvas's own presses don't stop anything
	}
	guiStop = hit;
	guiStopped = true;
	// the GUI it's in, with its window picked (a GUI with unsaved changes stays open)
	if( !open || ( doc.path.Icmp( hit.file ) != 0 && savedText == doc.text ) )
	{
		Open( hit.file );
	}
	if( open && doc.path.Icmp( hit.file ) == 0 )
	{
		selected = GuiDoc::FindWindow( doc, hit.window );
		selectedStyle = -1;
	}
	common->Printf( "gui: stopped after %s's %s in %s\n", hit.window.c_str(), hit.event.c_str(), hit.file.c_str() );
	return true;
}

void DebugResumed()
{
	guiStopped = false;
}

const char* DebugStopText()
{
	return guiStopped ? va( "%s's %s in %s", guiStop.window.c_str(), guiStop.event.c_str(), guiStop.file.c_str() ) : "";
}

// at the top of the panel while stopped: the event, what it does, and what it changed
static void DrawStopped()
{
	if( !guiStopped )
	{
		return;
	}
	// a group with its background drawn behind it once its size is known
	ImDrawList* draw = ImGui::GetWindowDrawList();
	draw->ChannelsSplit( 2 );
	draw->ChannelsSetCurrent( 1 );
	ImGui::BeginGroup();
	ImGui::TextColored( ImVec4( 1.0f, 0.7f, 0.55f, 1.0f ), ICON_PAUSE "  The game stopped just after %s's %s", guiStop.window.c_str(), guiStop.event.c_str() );
	if( guiStop.count > 1 )
	{
		ImGui::SameLine();
		ImGui::TextDisabled( "(%d times this frame)", guiStop.count );
	}
	// what it does, in words, from the file
	const int w = open && doc.path.Icmp( guiStop.file ) == 0 ? GuiDoc::FindWindow( doc, guiStop.window ) : -1;
	const int ev = w >= 0 ? GuiDoc::FindEvent( doc.windows[w], guiStop.event ) : -1;
	if( ev >= 0 )
	{
		idList<GuiKit::do_t> dos;
		GuiKit::ReadDos( GuiDoc::EventBody( doc, w, ev ), dos );
		for( int i = 0; i < dos.Num(); i++ )
		{
			ImGui::BulletText( "%s", GuiKit::Sentence( dos[i] ).c_str() );
		}
	}
	if( guiStop.changes.Num() == 0 )
	{
		ImGui::TextDisabled( "It changed nothing the GUI shows." );
	}
	for( int i = 0; i < guiStop.changes.Num(); i++ )
	{
		ImGui::Text( "%s", guiStop.changes[i].c_str() );
	}
	if( guiStop.told.Length() )
	{
		ImGui::Text( "The game was told: %s", guiStop.told.c_str() );
	}
	if( ImGui::Button( ICON_PLAY "  Carry on" ) )
	{
		guiStopped = false;
		if( guiResume != NULL )
		{
			guiResume();
		}
	}
	UI::Tip( "Play goes on. The breakpoint stays: take it off where you put it" );
	ImGui::EndGroup();
	const ImVec2 lo = ImGui::GetItemRectMin();
	const ImVec2 hi( ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x, ImGui::GetItemRectMax().y );
	draw->ChannelsSetCurrent( 0 );
	const float pad = 4.0f * UI::Scale();
	draw->AddRectFilled( ImVec2( lo.x - pad, lo.y - pad ), ImVec2( hi.x, hi.y + pad ), IM_COL32( 90, 40, 30, 150 ), 4.0f * UI::Scale() );
	draw->AddRect( ImVec2( lo.x - pad, lo.y - pad ), ImVec2( hi.x, hi.y + pad ), IM_COL32( 230, 120, 90, 200 ), 4.0f * UI::Scale() );
	draw->ChannelsMerge();
	ImGui::Dummy( ImVec2( 0, pad ) );
}

// editorGuiBreak <window> <event...>: a breakpoint on a window's event on or off ("onAction", "onNamedEvent open")
static void EditorGuiBreak_f( const idCmdArgs& args )
{
	const int window = args.Argc() >= 3 && open ? GuiDoc::FindWindow( doc, args.Argv( 1 ) ) : -1;
	if( window < 0 )
	{
		common->Printf( "usage: editorGuiBreak <window> <event> (onAction, onNamedEvent name, onTime ms...)\n" );
		return;
	}
	const idStr event = EventKey( args.Args( 2, -1 ) );
	if( GuiDoc::FindEvent( doc.windows[window], event ) < 0 && !HasGuiBreak( window, event ) )
	{
		common->Printf( "gui: %s has no %s\n", doc.windows[window].name.c_str(), event.c_str() );
		return;
	}
	const bool on = ToggleGuiBreak( window, event );
	common->Printf( "gui: breakpoint %s at %s's %s\n", on ? "on" : "off", doc.windows[window].name.c_str(), event.c_str() );
}

// editorGuiBreaks: every breakpoint, and what the game last stopped on
static void EditorGuiBreaks_f( const idCmdArgs& args )
{
	for( int i = 0; i < guiBreaks.Num(); i++ )
	{
		common->Printf( "gui breakpoint: %s's %s in %s\n", guiBreaks[i].window.c_str(), guiBreaks[i].event.c_str(), guiBreaks[i].file.c_str() );
	}
	common->Printf( "%d gui breakpoints\n", guiBreaks.Num() );
	if( guiStopped )
	{
		common->Printf( "gui stopped after %s's %s in %s\n", guiStop.window.c_str(), guiStop.event.c_str(), guiStop.file.c_str() );
		for( int i = 0; i < guiStop.changes.Num(); i++ )
		{
			common->Printf( "gui changed: %s\n", guiStop.changes[i].c_str() );
		}
		if( guiStop.told.Length() )
		{
			common->Printf( "gui told the game: %s\n", guiStop.told.c_str() );
		}
	}
}

// editorGuiCarryOn: as the stopped panel's Carry on
static void EditorGuiCarryOn_f( const idCmdArgs& args )
{
	if( !guiStopped )
	{
		common->Printf( "gui: nothing stopped\n" );
		return;
	}
	guiStopped = false;
	if( guiResume != NULL )
	{
		guiResume();
	}
	common->Printf( "gui: carrying on\n" );
}

// editorGuiEventSet <window> <event> <statement | statement ...>: a window's event written (` for "); none takes it away
static void EditorGuiEventSet_f( const idCmdArgs& args )
{
	const int window = args.Argc() >= 3 && open ? GuiDoc::FindWindow( doc, args.Argv( 1 ) ) : -1;
	if( window < 0 )
	{
		common->Printf( "usage: editorGuiEventSet <window> <event> [statement | statement ...] (` for \")\n" );
		return;
	}
	idStr event = args.Argv( 2 );
	idStr rest = args.Args( 3, -1 );
	// "onNamedEvent name": the name is the next word
	if( ( event.Icmp( "onNamedEvent" ) == 0 || event.Icmp( "onTime" ) == 0 ) && args.Argc() >= 4 )
	{
		event = va( "%s %s", args.Argv( 2 ), args.Argv( 3 ) );
		rest = args.Args( 4, -1 );
	}
	rest.Replace( "`", "\"" );
	idStrList statements;
	int at = 0;
	while( at < rest.Length() )
	{
		int end = rest.Find( '|', at );
		if( end < 0 )
		{
			end = rest.Length();
		}
		idStr s = rest.Mid( at, end - at );
		s.StripLeading( ' ' );
		s.StripTrailing( ' ' );
		if( s.Length() )
		{
			statements.Append( s + " ;" );
		}
		at = end + 1;
	}
	Remember();
	if( !GuiDoc::SetEvent( doc, window, event, statements ) )
	{
		undoText.RemoveIndex( undoText.Num() - 1 );
		common->Printf( "gui: couldn't write %s's %s\n", doc.windows[window].name.c_str(), event.c_str() );
		return;
	}
	Changed();
	common->Printf( "gui: %s's %s has %d statements\n", args.Argv( 1 ), event.c_str(), statements.Num() );
}

static bool DrawWhenPressed( int windowIndex )
{
	idList<GuiKit::do_t> dos;
	ReadButtonDos( windowIndex, dos );
	const int depth = UI::Depth();
	ImGui::Spacing();
	ImGui::TextColored( UI::Accent(), ICON_PLAY "  When pressed" );
	if( depth >= 1 )
	{
		ImGui::SameLine();
		bool stop = HasGuiBreak( windowIndex, "onAction" );
		if( ImGui::Checkbox( "Stop the game here", &stop ) )
		{
			ToggleGuiBreak( windowIndex, "onAction" );
		}
		UI::Tip( "A breakpoint: while playing, pressing it pauses the game just after, and this panel shows what it changed" );
	}
	for( int i = 0; i < dos.Num(); i++ )
	{
		const GuiKit::do_t& d = dos[i];
		if( d.kind == GuiKit::GDO_SCRIPT && depth < 2 )
		{
			continue;	// Control shows gui script
		}
		ImGui::PushID( i );
		if( ImGui::SmallButton( ICON_CLOSE ) )
		{
			RemoveDo( windowIndex, i );
			ImGui::PopID();
			return true;
		}
		UI::Tip( "Take this Do away" );
		ImGui::SameLine();
		if( d.kind == GuiKit::GDO_LEVEL )
		{
			ImGui::TextUnformatted( ICON_MODE_LOGIC "  Set off in the level" );
			if( depth >= 2 && ImGui::IsItemHovered() )
			{
				ImGui::SetTooltip( "%s\nThe level's %s (a relay) does these", GuiKit::Statement( d ).c_str(), d.arg.c_str() );
			}
			idMapEntity* relay = FindRelay( d.arg );
			ImGui::Indent();
			if( relay != NULL )
			{
				DrawRulesFor( relay, "When pressed" );
			}
			else if( document.IsOpen() )
			{
				ImGui::TextDisabled( "This level has no %s yet.", d.arg.c_str() );
				if( ImGui::SmallButton( "Make it here" ) )
				{
					MakeRelay( d.arg, windowIndex );
				}
			}
			else
			{
				ImGui::PushTextWrapPos( 0.0f );
				ImGui::TextDisabled( "Open the level this GUI is in to choose what it sets off." );
				ImGui::PopTextWrapPos();
			}
			ImGui::Unindent();
		}
		else
		{
			ImGui::TextWrapped( "%s", GuiKit::Sentence( d ).c_str() );
			if( ImGui::IsItemHovered() )
			{
				ImGui::SetTooltip( "%s%s%s", GuiKit::DoHelp( d.kind ), depth >= 2 ? "\n" : "", depth >= 2 ? GuiKit::Statement( d ).c_str() : "" );
			}
		}
		ImGui::PopID();
	}
	if( dos.Num() == 0 )
	{
		ImGui::TextDisabled( "Nothing yet." );
	}
	if( ImGui::Button( ICON_PLUS "  Do" ) )
	{
		doArg[0] = '\0';
		ImGui::OpenPopup( "##adddo" );
	}
	UI::Mark( "gui_add_do" );
	UI::Tip( "What pressing it does" );
	bool changed = false;
	if( ImGui::BeginPopup( "##adddo" ) )
	{
		if( ImGui::MenuItem( ICON_MODE_LOGIC "  Set off in the level" ) )
		{
			changed = AddDo( windowIndex, GuiKit::GDO_LEVEL, NULL );
		}
		UI::Tip( GuiKit::DoHelp( GuiKit::GDO_LEVEL ) );
		for( int show = 0; show < 2; show++ )
		{
			if( ImGui::BeginMenu( show == 0 ? ICON_EYE "  Show" : ICON_EYE_OFF "  Hide" ) )
			{
				for( int w = 1; w < doc.windows.Num(); w++ )
				{
					if( w != windowIndex && !GuiDoc::IsAnimWindow( doc, w ) && ImGui::MenuItem( doc.windows[w].name ) )
					{
						changed = AddDo( windowIndex, show == 0 ? GuiKit::GDO_SHOW : GuiKit::GDO_HIDE, doc.windows[w].name );
					}
				}
				ImGui::EndMenu();
			}
		}
		{
			idList<GuiDoc::anim_t> anims;
			GuiDoc::Animations( doc, anims );
			if( anims.Num() > 0 && ImGui::BeginMenu( ICON_PLAY "  Play an animation" ) )
			{
				for( int i = 0; i < anims.Num(); i++ )
				{
					if( ImGui::MenuItem( anims[i].name ) )
					{
						changed = AddDo( windowIndex, GuiKit::GDO_ANIMATE, anims[i].name );
					}
				}
				ImGui::EndMenu();
			}
		}
		const GuiKit::doKind_t typed[3] = { GuiKit::GDO_SOUND, GuiKit::GDO_FUNCTION, GuiKit::GDO_SCRIPT };
		const char* hints[3] = { "a sound shader", "a script function", "set \"gui::x\" \"1\" ;" };
		for( int t = 0; t < 3; t++ )
		{
			if( depth < ( t == 0 ? 1 : 2 ) )
			{
				continue;
			}
			if( ImGui::BeginMenu( GuiKit::DoWord( typed[t] ) ) )
			{
				ImGui::SetNextItemWidth( 260.0f * UI::Scale() );
				if( ImGui::InputTextWithHint( "##doarg", hints[t], doArg, sizeof( doArg ), ImGuiInputTextFlags_EnterReturnsTrue ) && doArg[0] != '\0' )
				{
					changed = AddDo( windowIndex, typed[t], doArg );
					ImGui::CloseCurrentPopup();
				}
				ImGui::EndMenu();
			}
		}
		ImGui::EndPopup();
	}
	return changed;
}

// how the window follows a wider screen: across and down, and the safe area
static bool DrawFollows( int window )
{
	ImGui::Spacing();
	ImGui::TextColored( UI::Accent(), ICON_MOVE "  On a wider screen" );
	const bool daedalus = IsDaedalusFile();
	if( daedalus && doc.windows[window].arranged )
	{
		const GuiDoc::window_t& p = doc.windows[doc.windows[window].parent];
		ImGui::TextDisabled( "%s places it (a %s), so it follows %s.", p.name.c_str(), idWindow::LayoutWord( GuiDoc::ArrangeOf( p ).layout ), p.name.c_str() );
		return false;
	}
	ImGui::BeginDisabled( !daedalus );
	const int bits = WindowAnchor( window );
	static const char* const across[] = { "Left", "Middle", "Right", "Stretch" };
	static const int acrossBits[] = { idWindow::ANCHOR_LEFT, idWindow::ANCHOR_HCENTER, idWindow::ANCHOR_RIGHT, idWindow::ANCHOR_LEFT | idWindow::ANCHOR_RIGHT };
	static const char* const down[] = { "Top", "Middle", "Bottom", "Stretch" };
	static const int downBits[] = { idWindow::ANCHOR_TOP, idWindow::ANCHOR_VCENTER, idWindow::ANCHOR_BOTTOM, idWindow::ANCHOR_TOP | idWindow::ANCHOR_BOTTOM };
	const int hMask = idWindow::ANCHOR_LEFT | idWindow::ANCHOR_RIGHT | idWindow::ANCHOR_HCENTER;
	const int vMask = idWindow::ANCHOR_TOP | idWindow::ANCHOR_BOTTOM | idWindow::ANCHOR_VCENTER;
	const int h = ( bits & hMask ) != 0 ? ( bits & hMask ) : idWindow::ANCHOR_LEFT;
	const int v = ( bits & vMask ) != 0 ? ( bits & vMask ) : idWindow::ANCHOR_TOP;
	bool changed = false;
	ImGui::TextDisabled( "Across" );
	for( int i = 0; i < 4; i++ )
	{
		ImGui::SameLine();
		if( ImGui::RadioButton( va( "%s##a", across[i] ), h == acrossBits[i] ) && h != acrossBits[i] )
		{
			changed = SetAnchor( window, acrossBits[i] | v );
		}
	}
	ImGui::TextDisabled( "Down  " );
	for( int i = 0; i < 4; i++ )
	{
		ImGui::SameLine();
		if( ImGui::RadioButton( va( "%s##d", down[i] ), v == downBits[i] ) && v != downBits[i] && !changed )
		{
			changed = SetAnchor( window, h | downBits[i] );
		}
	}
	bool safe = GuiDoc::FindSetting( doc.windows[window], "safe" ) != NULL;
	if( ImGui::Checkbox( "Stay inside the safe area", &safe ) && !changed )
	{
		changed = SetSafe( window, safe );
	}
	UI::Tip( "Away from the edges a TV or the Steam Deck may cut off" );
	ImGui::EndDisabled();
	if( !daedalus )
	{
		ImGui::TextDisabled( "A classic file keeps the 640 by 480 screen. Turn Classic off to use these." );
	}
	return changed;
}

// a window that arranges its children: none, a row, a column or a grid, and its spacing
static bool DrawArrange( int window )
{
	const bool daedalus = IsDaedalusFile();
	if( !daedalus )
	{
		return false;
	}
	const GuiDoc::window_t& w = doc.windows[window];
	ImGui::Spacing();
	ImGui::TextColored( UI::Accent(), ICON_GRID "  Children" );
	UI::Tip( "Puts the windows inside this one in a row, a column or a grid, in order, so they keep their spacing on any screen" );
	const idWindow::arrange_t a = GuiDoc::ArrangeOf( w );
	static const char* const layouts[] = { "Free", "Row", "Column", "Grid" };
	static const char* const layoutTips[] =
	{
		"Each one where you put it",
		"Side by side, left to right",
		"One under another, top to bottom",
		"In columns of equal width, row by row"
	};
	bool changed = false;
	for( int i = 0; i < 4 && !changed; i++ )
	{
		if( i > 0 )
		{
			ImGui::SameLine();
		}
		if( ImGui::RadioButton( va( "%s##layout", layouts[i] ), a.layout == i ) && a.layout != i )
		{
			changed = SetArrange( window, "layout", i == 0 ? "" : va( "\"%s\"", idWindow::LayoutWord( i ) ) );
		}
		UI::Tip( layoutTips[i] );
	}
	if( changed || a.layout == idWindow::LAYOUT_NONE )
	{
		return changed;
	}
	const float field = 6.0f * ImGui::GetFontSize();
	float gap = a.gap, padding = a.padding;
	ImGui::SetNextItemWidth( field );
	ImGui::DragFloat( "Gap##arrange", &gap, 0.5f, 0.0f, 200.0f, "%g" );
	if( ImGui::IsItemDeactivatedAfterEdit() )
	{
		changed = SetArrange( window, "gap", gap > 0.0f ? va( "%g", gap ) : "" );
	}
	UI::Tip( "The space between children" );
	ImGui::SameLine();
	ImGui::SetNextItemWidth( field );
	ImGui::DragFloat( "Padding##arrange", &padding, 0.5f, 0.0f, 200.0f, "%g" );
	if( ImGui::IsItemDeactivatedAfterEdit() && !changed )
	{
		changed = SetArrange( window, "padding", padding > 0.0f ? va( "%g", padding ) : "" );
	}
	UI::Tip( "The space inside this window's edges" );
	if( a.layout == idWindow::LAYOUT_GRID && !changed )
	{
		int columns = a.columns;
		ImGui::SetNextItemWidth( field );
		if( ImGui::InputInt( "Columns##arrange", &columns ) && columns >= 1 && columns != a.columns )
		{
			changed = SetArrange( window, "columns", va( "%d", columns ) );
		}
	}
	if( UI::Depth() >= 1 && !changed )
	{
		static const char* const places[] = { "Start", "Middle", "End", "Fill" };
		const char* alignLabel = a.layout == idWindow::LAYOUT_ROW ? "Down" : ( a.layout == idWindow::LAYOUT_COLUMN ? "Across" : "In cells" );
		ImGui::TextDisabled( "%-8s", alignLabel );
		for( int i = 0; i < 4 && !changed; i++ )
		{
			ImGui::SameLine();
			if( ImGui::RadioButton( va( "%s##align", places[i] ), a.align == i ) && a.align != i )
			{
				changed = SetArrange( window, "align", i == idWindow::PLACE_STRETCH ? "" : va( "\"%s\"", idWindow::PlaceWord( i ) ) );
			}
		}
		UI::Tip( "Where each child sits across the row, column or cell; Fill stretches it" );
		const char* justifyLabel = a.layout == idWindow::LAYOUT_ROW ? "Along" : "Down";
		ImGui::TextDisabled( "%-8s", justifyLabel );
		for( int i = 0; i < 3 && !changed; i++ )
		{
			ImGui::SameLine();
			if( ImGui::RadioButton( va( "%s##justify", places[i] ), a.justify == i ) && a.justify != i )
			{
				changed = SetArrange( window, "justify", i == idWindow::PLACE_START ? "" : va( "\"%s\"", idWindow::PlaceWord( i ) ) );
			}
		}
		UI::Tip( "Where the children sit together when there's room to spare (a child that grows takes the room instead)" );
	}
	return changed;
}

/*
===============================================================================

	Styles (3.9c5)

===============================================================================
*/

// what a style can hold: how a window looks, not where it is or what it does
static const char* const styleKeys[] = { "backcolor", "forecolor", "bordercolor", "bordersize", "hovercolor", "background", "matcolor",
										 "font", "textscale", "textalign", "textalignx", "textaligny", "corners", "slice", "slicescale", NULL
									   };

bool IsStyleKey( const char* key )
{
	for( int i = 0; styleKeys[i] != NULL; i++ )
	{
		if( idStr::Icmp( key, styleKeys[i] ) == 0 )
		{
			return true;
		}
	}
	return false;
}

// the window's own look settings, as written
static void OwnLook( int window, idStrList& keys, idStrList& values )
{
	keys.Clear();
	values.Clear();
	const GuiDoc::window_t& w = doc.windows[window];
	for( int i = 0; i < w.settings.Num(); i++ )
	{
		if( IsStyleKey( w.settings[i].key ) )
		{
			keys.Append( w.settings[i].key );
			values.Append( w.settings[i].value );
		}
	}
}

int NewStyle( const char* name, int window )
{
	if( !open || !IsDaedalusFile() || ( window >= doc.windows.Num() ) )
	{
		return -1;
	}
	const idStr windowName = window >= 0 ? doc.windows[window].name : "";
	Remember();
	int style = GuiDoc::AddStyle( doc, name );
	if( style >= 0 && window >= 0 )
	{
		window = GuiDoc::FindWindow( doc, windowName );
		idStrList keys, values;
		OwnLook( window, keys, values );
		for( int i = 0; i < keys.Num(); i++ )
		{
			GuiDoc::SetStyleValue( doc, GuiDoc::FindStyle( doc, name ), keys[i], values[i] );
			GuiDoc::RemoveSetting( doc, GuiDoc::FindWindow( doc, windowName ), keys[i] );
		}
		GuiDoc::SetFirst( doc, GuiDoc::FindWindow( doc, windowName ), "style", va( "\"%s\"", name ) );
		style = GuiDoc::FindStyle( doc, name );
	}
	Changed();
	return style;
}

bool UseStyle( int window, const char* style )
{
	if( window < 0 || window >= doc.windows.Num() || !IsDaedalusFile() )
	{
		return false;
	}
	const bool none = style == NULL || style[0] == '\0' || idStr::Icmp( style, "none" ) == 0;
	if( !none && GuiDoc::FindStyle( doc, style ) < 0 )
	{
		return false;
	}
	Remember();
	const bool done = none ? ( GuiDoc::RemoveSetting( doc, window, "style" ) || true ) : GuiDoc::SetFirst( doc, window, "style", va( "\"%s\"", doc.styles[GuiDoc::FindStyle( doc, style )].name.c_str() ) );
	Changed();
	return done;
}

bool UpdateStyleFrom( int window )
{
	const int style = GuiDoc::StyleOf( doc, window );
	if( style < 0 )
	{
		return false;
	}
	const idStr windowName = doc.windows[window].name;
	const idStr styleName = doc.styles[style].name;
	idStrList keys, values;
	OwnLook( window, keys, values );
	if( keys.Num() == 0 )
	{
		return false;
	}
	Remember();
	for( int i = 0; i < keys.Num(); i++ )
	{
		GuiDoc::SetStyleValue( doc, GuiDoc::FindStyle( doc, styleName ), keys[i], values[i] );
		GuiDoc::RemoveSetting( doc, GuiDoc::FindWindow( doc, windowName ), keys[i] );
	}
	Changed();
	return true;
}

int ClearOverrides( int window )
{
	const int style = GuiDoc::StyleOf( doc, window );
	if( style < 0 )
	{
		return 0;
	}
	const idStr windowName = doc.windows[window].name;
	idStrList keys, values;
	OwnLook( window, keys, values );
	int cleared = 0;
	for( int i = 0; i < keys.Num(); i++ )
	{
		if( GuiDoc::FindSetting( doc.styles[GuiDoc::StyleOf( doc, GuiDoc::FindWindow( doc, windowName ) )], keys[i] ) != NULL )
		{
			if( cleared == 0 )
			{
				Remember();
			}
			GuiDoc::RemoveSetting( doc, GuiDoc::FindWindow( doc, windowName ), keys[i] );
			cleared++;
		}
	}
	if( cleared > 0 )
	{
		Changed();
	}
	return cleared;
}

// the window's own settings its style also has: they win over the style's
static int Overrides( int window )
{
	const int style = GuiDoc::StyleOf( doc, window );
	int n = 0;
	for( int i = 0; style >= 0 && i < doc.windows[window].settings.Num(); i++ )
	{
		const GuiDoc::setting_t& s = doc.windows[window].settings[i];
		n += IsStyleKey( s.key ) && GuiDoc::FindSetting( doc.styles[style], s.key ) != NULL ? 1 : 0;
	}
	return n;
}

// Look's first line: the style it uses
static bool DrawStylePicker( int window )
{
	const idStr current = GuiDoc::StyleNameOf( doc, window );
	const int style = GuiDoc::StyleOf( doc, window );
	bool changed = false;
	ImGui::SetNextItemWidth( 14.0f * ImGui::GetFontSize() );
	const idStr shown = current.Length() == 0 ? idStr( "None" ) : style < 0 ? idStr( va( "%s (missing)", current.c_str() ) ) : current;
	if( ImGui::BeginCombo( "Style##look", shown ) )
	{
		if( ImGui::Selectable( "None", current.Length() == 0 ) && current.Length() > 0 )
		{
			changed = UseStyle( window, "" );
		}
		for( int i = 0; i < doc.styles.Num() && !changed; i++ )
		{
			if( ImGui::Selectable( va( "%s##s%d", doc.styles[i].name.c_str(), i ), i == style ) && i != style )
			{
				changed = UseStyle( window, doc.styles[i].name );
			}
		}
		ImGui::Separator();
		if( !changed && ImGui::Selectable( ICON_PLUS " New style from this window" ) )
		{
			changed = NewStyle( GuiDoc::FreeStyleName( doc, va( "%sStyle", doc.windows[window].name.c_str() ) ), window ) >= 0;
		}
		ImGui::EndCombo();
	}
	UI::Tip( "A look it shares with other windows: change the style and they all follow. Its own settings win over the style's" );
	if( changed || style < 0 )
	{
		return changed;
	}
	const int overrides = Overrides( window );
	idStrList keys, values;
	OwnLook( window, keys, values );
	if( keys.Num() > 0 )
	{
		ImGui::TextDisabled( overrides > 0 ? "%d of its own looks win over %s" : "It adds %d looks of its own", overrides > 0 ? overrides : keys.Num(), doc.styles[style].name.c_str() );
		if( ImGui::SmallButton( "Update style" ) )
		{
			return UpdateStyleFrom( window );
		}
		UI::Tip( va( "Its own looks go into %s, so every window that uses it looks like this one", doc.styles[style].name.c_str() ) );
		if( overrides > 0 )
		{
			ImGui::SameLine();
			if( ImGui::SmallButton( "Use the style's" ) )
			{
				return ClearOverrides( window ) > 0;
			}
			UI::Tip( va( "Takes away its own looks that %s has, so it looks like the style", doc.styles[style].name.c_str() ) );
		}
	}
	ImGui::SameLine();
	if( ImGui::SmallButton( "Edit style" ) )
	{
		selectedStyle = style;
	}
	return false;
}

static char styleNewKey[64];
static char styleNewValue[256];
static char styleRename[64];
static int styleRenameFor = -1;

// a style in the settings: its name, its looks, who uses it
static void DrawStyleSettings( float width )
{
	const int style = selectedStyle;
	const GuiDoc::window_t& s = doc.styles[style];
	ImGui::TextColored( UI::Accent(), ICON_PAINT "  Style" );
	ImGui::SameLine();
	ImGui::TextDisabled( "line %d", s.line );
	if( styleRenameFor != style )
	{
		idStr::Copynz( styleRename, s.name, sizeof( styleRename ) );
		styleRenameFor = style;
	}
	ImGui::SetNextItemWidth( -1 );
	if( ImGui::InputText( "##stylename", styleRename, sizeof( styleRename ), ImGuiInputTextFlags_EnterReturnsTrue ) && s.name != styleRename )
	{
		Remember();
		if( !GuiDoc::RenameStyle( doc, style, styleRename ) )
		{
			idStr::Copynz( styleRename, doc.styles[style].name, sizeof( styleRename ) );
		}
		Changed();
		return;
	}
	UI::Tip( "Its name: a letter first, then letters, numbers or _. The windows that use it follow a new name" );
	const int users = GuiDoc::StyleUsers( doc, style );
	ImGui::TextDisabled( "%d %s", users, users == 1 ? "window uses it" : "windows use it" );
	for( int i = 0; i < doc.windows.Num(); i++ )
	{
		if( GuiDoc::StyleOf( doc, i ) == style )
		{
			ImGui::SameLine();
			if( ImGui::SmallButton( va( "%s##u%d", doc.windows[i].name.c_str(), i ) ) )
			{
				Select( i );
				return;
			}
		}
	}
	ImGui::Separator();
	for( int i = 0; i < s.settings.Num(); i++ )
	{
		const GuiDoc::setting_t& set = s.settings[i];
		ImGui::PushID( i );
		ImGui::TextUnformatted( set.key );
		const char* help = KeyHelp( set.key );
		if( help != NULL && ImGui::IsItemHovered() )
		{
			ImGui::SetTooltip( "%s", help );
		}
		ImGui::SameLine( width * 0.38f );
		char value[512];
		idStr::Copynz( value, set.value, sizeof( value ) );
		ImGui::SetNextItemWidth( -ImGui::GetFrameHeight() - 4.0f );
		if( ImGui::InputText( "##v", value, sizeof( value ), ImGuiInputTextFlags_EnterReturnsTrue ) && set.value != value )
		{
			const idStr key = set.key;
			Remember();
			GuiDoc::SetStyleValue( doc, style, key, value );
			Changed();
			ImGui::PopID();
			return;
		}
		ImGui::SameLine();
		if( ImGui::SmallButton( ICON_CLOSE ) )
		{
			const idStr key = set.key;
			Remember();
			GuiDoc::RemoveStyleSetting( doc, style, key );
			Changed();
			ImGui::PopID();
			return;
		}
		ImGui::PopID();
	}
	ImGui::Spacing();
	ImGui::SetNextItemWidth( width * 0.34f );
	if( ImGui::BeginCombo( "##stylenewkey", styleNewKey[0] != '\0' ? styleNewKey : "Add a look" ) )
	{
		for( int i = 0; styleKeys[i] != NULL; i++ )
		{
			if( GuiDoc::FindSetting( s, styleKeys[i] ) == NULL && ImGui::Selectable( styleKeys[i] ) )
			{
				idStr::Copynz( styleNewKey, styleKeys[i], sizeof( styleNewKey ) );
			}
			const char* help = KeyHelp( styleKeys[i] );
			if( help != NULL && ImGui::IsItemHovered() )
			{
				ImGui::SetTooltip( "%s", help );
			}
		}
		ImGui::EndCombo();
	}
	ImGui::SameLine();
	ImGui::SetNextItemWidth( -1 );
	if( ImGui::InputTextWithHint( "##stylenewvalue", "its value", styleNewValue, sizeof( styleNewValue ), ImGuiInputTextFlags_EnterReturnsTrue ) && styleNewKey[0] != '\0' && styleNewValue[0] != '\0' )
	{
		Remember();
		GuiDoc::SetStyleValue( doc, style, styleNewKey, styleNewValue );
		Changed();
		styleNewKey[0] = styleNewValue[0] = '\0';
		return;
	}
	ImGui::Spacing();
	if( ImGui::Button( ICON_DELETE " Delete style" ) )
	{
		Remember();
		GuiDoc::RemoveStyle( doc, style );
		selectedStyle = -1;
		Changed();
		return;
	}
	UI::Tip( "The windows that use it keep their own settings and lose the style's" );
}

/*
===============================================================================

	Fonts (3.9c4)

===============================================================================
*/

bool IsFontFile( const char* path )
{
	idStr ext;
	idStr( path ).ExtractFileExtension( ext );
	return ext.Icmp( "ttf" ) == 0 || ext.Icmp( "otf" ) == 0;
}

bool ImportFont( const char* osPath, idStr& message )
{
	idStr shown = osPath;
	shown.BackSlashesToSlashes();
	shown.StripPath();
	if( !IsFontFile( osPath ) )
	{
		message = va( "%s isn't a font file (.ttf or .otf).", shown.c_str() );
		return false;
	}
	idFile* f = fileSystem->OpenExplicitFileRead( osPath );
	if( f == NULL )
	{
		message = va( "Couldn't read %s.", shown.c_str() );
		return false;
	}
	idList<byte> bytes;
	bytes.SetNum( f->Length() );
	const int read = bytes.Num() > 0 ? f->Read( bytes.Ptr(), bytes.Num() ) : 0;
	fileSystem->CloseFile( f );
	// a font starts with its version: 0x00010000 or "true" (TrueType), "OTTO" (OpenType), "ttcf" (a collection)
	if( read != bytes.Num() || bytes.Num() < 12 ||
			!( ( bytes[0] == 0 && bytes[1] == 1 && bytes[2] == 0 && bytes[3] == 0 ) || memcmp( bytes.Ptr(), "true", 4 ) == 0 ||
			   memcmp( bytes.Ptr(), "OTTO", 4 ) == 0 || memcmp( bytes.Ptr(), "ttcf", 4 ) == 0 ) )
	{
		message = va( "%s isn't a font Daedalus can read.", shown.c_str() );
		return false;
	}
	const idStr name = Sounds::NameFromFile( osPath );
	idStr ext;
	idStr( osPath ).ExtractFileExtension( ext );
	ext.ToLower();
	const idStr to = va( "fonts/%s.%s", name.c_str(), ext.c_str() );
	idStr other = to;
	other.SetFileExtension( ext == "ttf" ? "otf" : "ttf" );
	fileSystem->RemoveFile( other );	// one file a name
	const bool existed = fileSystem->ReadFile( to, NULL, NULL ) > 0;
	if( fileSystem->WriteFile( to, bytes.Ptr(), bytes.Num(), "fs_basepath" ) != bytes.Num() )
	{
		message = va( "Couldn't write %s.", to.c_str() );
		return false;
	}
	// a font already in use is made again from the new file the next time the game starts
	message = va( "%s the font %s: pick it under Look in a GUI window's settings.", existed ? "Updated" : "Brought in", name.c_str() );
	return true;
}

// DOOM 3's own fonts (fonts/english/<name>), when the player's install has them
static const char* const doom3Fonts[][2] = { { "an", "DOOM 3 (an)" }, { "bank", "DOOM 3 bank" }, { "micro", "DOOM 3 micro" } };

void Fonts( idList<font_t>& fonts )
{
	fonts.Clear();
	font_t f;
	f.classic = false;
	f.name = "inter";
	f.label = "Inter";
	fonts.Append( f );
	f.name = "inter_semibold";
	f.label = "Inter SemiBold";
	fonts.Append( f );
	const char* const exts[] = { ".ttf", ".otf" };
	for( int e = 0; e < 2; e++ )
	{
		idFileList* list = fileSystem->ListFiles( "fonts", exts[e], true );
		for( int i = 0; i < list->GetNumFiles(); i++ )
		{
			idStr name = list->GetFile( i );
			name.StripFileExtension();
			f.name = name;
			f.label = name + " (yours)";
			fonts.Append( f );
		}
		fileSystem->FreeFileList( list );
	}
	for( int i = 0; i < ( int )( sizeof( doom3Fonts ) / sizeof( doom3Fonts[0] ) ); i++ )
	{
		if( fileSystem->ReadFile( va( "fonts/english/%s/fontImage_48.dat", doom3Fonts[i][0] ), NULL, NULL ) > 0 )
		{
			f.name = doom3Fonts[i][0];
			f.label = doom3Fonts[i][1];
			f.classic = true;
			fonts.Append( f );
		}
	}
}

bool SetFont( int window, const char* font )
{
	if( window < 0 || window >= doc.windows.Num() )
	{
		return false;
	}
	Remember();
	bool done = true;
	// a Daedalus GUI's own font needs no key
	if( font == NULL || font[0] == '\0' || ( IsDaedalusFile() && idStr::Icmp( font, "inter" ) == 0 ) )
	{
		GuiDoc::RemoveSetting( doc, window, "font" );
	}
	else
	{
		done = GuiDoc::SetValue( doc, window, "font", va( "\"fonts/%s\"", font ) );
	}
	Changed();
	return done;
}

// the window's font as written (no key: Inter in a Daedalus GUI)
static idStr WindowFont( int window )
{
	const GuiDoc::setting_t* s = GuiDoc::Effective( doc, window, "font" );
	if( s == NULL )
	{
		return IsDaedalusFile() ? "inter" : "";
	}
	idStr v = s->value;
	v.StripLeading( '"' );
	v.StripTrailing( '"' );
	v.StripLeading( "fonts/" );
	return v;
}

static bool DrawFont( int window )
{
	static idList<font_t> fonts;
	static int fontsFrame = -1000;
	if( ImGui::GetFrameCount() - fontsFrame > 120 )
	{
		Fonts( fonts );	// now and then: a font brought in shows up
		fontsFrame = ImGui::GetFrameCount();
	}
	const bool daedalus = IsDaedalusFile();
	const idStr current = WindowFont( window );
	idStr shown = current.Length() > 0 ? current : idStr( "the game's own" );
	for( int i = 0; i < fonts.Num(); i++ )
	{
		if( fonts[i].name.Icmp( current ) == 0 )
		{
			shown = fonts[i].label;
		}
	}
	bool changed = false;
	ImGui::SetNextItemWidth( 14.0f * ImGui::GetFontSize() );
	if( ImGui::BeginCombo( "Font##look", shown ) )
	{
		for( int i = 0; i < fonts.Num(); i++ )
		{
			if( !daedalus && !fonts[i].classic )
			{
				continue;	// a classic file: only what stock DOOM 3 has
			}
			if( ImGui::Selectable( fonts[i].label, fonts[i].name.Icmp( current ) == 0 ) && fonts[i].name.Icmp( current ) != 0 )
			{
				changed = SetFont( window, fonts[i].name );
			}
		}
		ImGui::EndCombo();
	}
	UI::Tip( daedalus ? "Inter unless you pick another: sharp at any size. Drop a .ttf or .otf on the editor to bring in your own. DOOM 3's fonts come from your DOOM 3, when it's set up" :
			 "A classic file can use DOOM 3's own fonts" );
	return changed;
}

// rounded corners, and a picture whose edges keep their size (nine-slice)
static bool DrawLook( int window )
{
	const GuiDoc::window_t& w = doc.windows[window];
	ImGui::Spacing();
	ImGui::TextColored( UI::Accent(), ICON_PAINT "  Look" );
	if( IsDaedalusFile() && DrawStylePicker( window ) )
	{
		return true;
	}
	if( DrawFont( window ) )
	{
		return true;
	}
	if( !IsDaedalusFile() )
	{
		return false;
	}
	bool changed = false;
	const int style = GuiDoc::StyleOf( doc, window );
	const GuiDoc::setting_t* s = GuiDoc::Effective( doc, window, "corners" );
	float corners = s != NULL ? ( float )atof( s->value ) : 0.0f;
	ImGui::SetNextItemWidth( 10.0f * ImGui::GetFontSize() );
	ImGui::SliderFloat( "Corners##look", &corners, 0.0f, 64.0f, corners > 0.0f ? "%.0f" : "Square" );
	if( ImGui::IsItemDeactivatedAfterEdit() )
	{
		corners = idMath::Floor( corners + 0.5f );
		// square over a style's rounded corners is written down
		const bool styleRounds = style >= 0 && GuiDoc::FindSetting( doc.styles[style], "corners" ) != NULL;
		changed = SetArrange( window, "corners", corners > 0.0f ? va( "%g", corners ) : styleRounds ? "0" : "" );
	}
	UI::Tip( "Rounds its colour, picture and border" );
	if( !changed )
	{
		const GuiDoc::setting_t* m = GuiDoc::Effective( doc, window, "mask" );
		idStr picture = m != NULL ? m->value : "";
		picture.StripQuotes();
		const bool isPicture = picture.Length() > 0 && !idStr::CharIsNumeric( picture[0] );
		bool masked = isPicture || ( m != NULL && atoi( m->value ) != 0 );
		if( ImGui::Checkbox( "Cut what's inside to its shape##look", &masked ) )
		{
			changed = SetArrange( window, "mask", masked ? "1" : "" );
		}
		UI::Tip( "Its text and the windows inside it show only inside it, rounded corners and all: a round picture, a list that scrolls inside a panel" );
		if( masked && !changed && UI::Depth() >= 1 )
		{
			static char maskPicture[256];
			static int maskPictureFor = -1;
			static int maskPictureRevision = -1;
			if( maskPictureFor != window || maskPictureRevision != revision )
			{
				idStr::Copynz( maskPicture, isPicture ? picture.c_str() : "", sizeof( maskPicture ) );
				maskPictureFor = window;
				maskPictureRevision = revision;
			}
			ImGui::SetNextItemWidth( 14.0f * ImGui::GetFontSize() );
			if( ImGui::InputTextWithHint( "And to a picture##look", "guis/assets/...", maskPicture, sizeof( maskPicture ), ImGuiInputTextFlags_EnterReturnsTrue ) )
			{
				idStr typed = maskPicture;
				typed.BackSlashesToSlashes();
				typed.StripFileExtension();
				changed = SetArrange( window, "mask", typed.Length() > 0 ? va( "\"%s\"", typed.c_str() ) : "1" );
			}
			UI::Tip( "Only where this picture is solid: a star, a keyhole, a soft-edged frame. Works on the HUD and in menus; on a screen in the world, only its shape cuts" );
		}
	}
	if( GuiDoc::Effective( doc, window, "background" ) != NULL && !changed && UI::Depth() >= 1 )
	{
		const GuiDoc::setting_t* sl = GuiDoc::Effective( doc, window, "slice" );
		idStr words = sl != NULL ? sl->value : "";
		words.StripLeading( '"' );
		words.StripTrailing( '"' );
		float v[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
		sscanf( words.c_str(), "%f , %f , %f , %f", &v[0], &v[1], &v[2], &v[3] );
		if( words.Length() > 0 && words.Find( ',' ) < 0 )
		{
			v[1] = v[2] = v[3] = v[0];
		}
		ImGui::SetNextItemWidth( 14.0f * ImGui::GetFontSize() );
		ImGui::DragFloat4( "Keep edges##look", v, 0.5f, 0.0f, 512.0f, "%.0f" );
		if( ImGui::IsItemDeactivatedAfterEdit() )
		{
			const bool none = v[0] <= 0.0f && v[1] <= 0.0f && v[2] <= 0.0f && v[3] <= 0.0f;
			changed = SetArrange( window, "slice", none ? "" : va( "\"%g, %g, %g, %g\"", v[0], v[1], v[2], v[3] ) );
		}
		UI::Tip( "Its picture's left, top, right and bottom edges (in the picture's pixels) keep their size, and only the middle stretches: a frame or a panel that looks right at any size" );
	}
	return changed;
}

/*
===============================================================================

	States (3.9d2)

===============================================================================
*/

// what a state can change, in the order the panel shows them
static const char* const lookKeys[][2] =
{
	{ "backcolor", "Colour" },
	{ "forecolor", "Text colour" },
	{ "bordercolor", "Border colour" },
	{ "matcolor", "Picture tint" },
	{ "textscale", "Text size" },
	{ NULL, NULL }
};

bool SetState( int window, const char* look, const char* key, const char* value )
{
	if( window < 0 || window >= doc.windows.Num() || !IsDaedalusFile() || idWindow::LookFromWord( look ) < 0 )
	{
		return false;
	}
	Remember();
	const bool done = GuiDoc::SetLookValue( doc, window, look, key, value );
	Changed();
	return done;
}

void ShowState( int window, const char* look )
{
	shownWindow = window;
	shownState = look != NULL && idWindow::LookFromWord( look ) >= 0 ? look : "";
}

static bool DrawStates( int window )
{
	if( !IsDaedalusFile() )
	{
		return false;
	}
	ImGui::Spacing();
	ImGui::TextDisabled( "When it's" );
	UI::Tip( "How it looks while the mouse is over it, while it's pressed, while it has the gamepad's or keyboard's focus, or while it can't be pressed. The canvas shows the one you pick" );
	static const char* const words[] = { "Normal", "Hover", "Pressed", "Focused", "Can't press" };
	static const char* const looks[] = { "", "hover", "pressed", "focused", "disabled" };
	int current = 0;
	for( int i = 1; i < 5; i++ )
	{
		if( shownWindow == window && shownState.Icmp( looks[i] ) == 0 )
		{
			current = i;
		}
	}
	for( int i = 0; i < 5; i++ )
	{
		if( i > 0 )
		{
			ImGui::SameLine();
		}
		const bool has = i > 0 && GuiDoc::FindLook( doc, window, looks[i] ) >= 0;
		if( ImGui::RadioButton( va( "%s%s##state%d", words[i], has ? "*" : "", i ), current == i ) )
		{
			ShowState( window, looks[i] );
			current = i;
		}
	}
	bool changed = false;
	if( current > 0 )
	{
		const int look = GuiDoc::FindLook( doc, window, looks[current] );
		for( int k = 0; lookKeys[k][0] != NULL && !changed; k++ )
		{
			ImGui::PushID( k );
			const GuiDoc::setting_t* own = look >= 0 ? GuiDoc::FindSetting( doc.looks[look], lookKeys[k][0] ) : NULL;
			const GuiDoc::setting_t* normal = GuiDoc::Effective( doc, window, lookKeys[k][0] );
			const char* from = own != NULL ? own->value.c_str() : normal != NULL ? normal->value.c_str() : "";
			idStr words = from;
			words.StripQuotes();
			if( idStr::Icmp( lookKeys[k][0], "textscale" ) == 0 )
			{
				float v = words.Length() ? ( float )atof( words ) : 0.25f;
				ImGui::SetNextItemWidth( 10.0f * ImGui::GetFontSize() );
				ImGui::SliderFloat( lookKeys[k][1], &v, 0.1f, 2.0f, own != NULL ? "%.2f" : "as normal" );
				if( ImGui::IsItemDeactivatedAfterEdit() )
				{
					changed = SetState( window, looks[current], lookKeys[k][0], va( "%g", v ) );
				}
			}
			else
			{
				float c[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
				if( words.Length() )
				{
					sscanf( words.c_str(), "%f , %f , %f , %f", &c[0], &c[1], &c[2], &c[3] );
				}
				if( own == NULL )
				{
					ImGui::PushStyleVar( ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * 0.5f );
				}
				ImGui::ColorEdit4( lookKeys[k][1], c, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar );
				if( own == NULL )
				{
					ImGui::PopStyleVar();
				}
				if( ImGui::IsItemDeactivatedAfterEdit() )
				{
					changed = SetState( window, looks[current], lookKeys[k][0], va( "%g, %g, %g, %g", c[0], c[1], c[2], c[3] ) );
				}
			}
			if( own != NULL && !changed )
			{
				ImGui::SameLine();
				if( ImGui::SmallButton( ICON_CLOSE ) )
				{
					changed = SetState( window, looks[current], lookKeys[k][0], "" );
				}
				UI::Tip( "As it normally is" );
			}
			ImGui::PopID();
		}
		if( !changed && current == 4 )
		{
			const GuiDoc::setting_t* ne = GuiDoc::Effective( doc, window, "noevents" );
			bool off = ne != NULL && ne->value == "1";
			if( ImGui::Checkbox( "Can't be pressed now", &off ) )
			{
				changed = SetArrange( window, "noevents", off ? "1" : "" );
			}
			UI::Tip( "Turns it off (noevents 1). At Understand, its noevents can follow a game value, so it turns off by itself: no ammo, nothing to buy" );
		}
	}
	if( !changed && GuiDoc::FindLook( doc, window, "hover" ) + GuiDoc::FindLook( doc, window, "pressed" ) + GuiDoc::FindLook( doc, window, "focused" ) + GuiDoc::FindLook( doc, window, "disabled" ) > -4 )
	{
		const GuiDoc::setting_t* st = GuiDoc::Effective( doc, window, "statetime" );
		int ms = st != NULL ? atoi( st->value ) : 0;
		ImGui::SetNextItemWidth( 10.0f * ImGui::GetFontSize() );
		ImGui::SliderInt( "Fade##statetime", &ms, 0, 500, ms > 0 ? "%d ms" : "At once" );
		if( ImGui::IsItemDeactivatedAfterEdit() )
		{
			changed = SetArrange( window, "statetime", ms > 0 ? va( "%d", ms ) : "" );
		}
		UI::Tip( "How long its colours and text size take to change between states" );
	}
	return changed;
}

// a window a container places: its share of spare room, and its place in the order
static bool DrawArranged( int window )
{
	const GuiDoc::window_t& w = doc.windows[window];
	if( !w.arranged || w.parent < 0 )
	{
		return false;
	}
	const GuiDoc::window_t& p = doc.windows[w.parent];
	const int layout = GuiDoc::ArrangeOf( p ).layout;
	ImGui::Spacing();
	ImGui::TextColored( UI::Accent(), ICON_GRID "  In %s", p.name.c_str() );
	bool changed = false;
	const int at = p.children.FindIndex( window );
	ImGui::BeginDisabled( at <= 0 );
	if( ImGui::Button( layout == idWindow::LAYOUT_ROW ? "Earlier##order" : "Up##order" ) )
	{
		changed = SetOrder( window, at - 1 );
	}
	ImGui::EndDisabled();
	ImGui::SameLine();
	ImGui::BeginDisabled( at >= p.children.Num() - 1 );
	if( ImGui::Button( layout == idWindow::LAYOUT_ROW ? "Later##order" : "Down##order" ) && !changed )
	{
		changed = SetOrder( window, at + 1 );
	}
	ImGui::EndDisabled();
	UI::Tip( "Its place in the order (or drag it on the screen)" );
	if( layout != idWindow::LAYOUT_GRID && !changed )
	{
		const GuiDoc::setting_t* s = GuiDoc::FindSetting( w, "grow" );
		float grow = s != NULL ? ( float )atof( s->value ) : 0.0f;
		ImGui::SameLine();
		ImGui::SetNextItemWidth( 5.0f * ImGui::GetFontSize() );
		ImGui::DragFloat( "Grow##arranged", &grow, 0.05f, 0.0f, 10.0f, "%g" );
		if( ImGui::IsItemDeactivatedAfterEdit() )
		{
			changed = SetArrange( window, "grow", grow > 0.0f ? va( "%g", grow ) : "" );
		}
		UI::Tip( "Its share of the room to spare: 1 takes it all, two at 1 share it equally, 0 keeps its own size" );
	}
	return changed;
}

/*
===============================================================================

	Bindings (3.9d3): text that shows a game value, a bar that fills with one, a window shown when
	one is on, above or below a number, a colour that fades with one. Picked from a list, never
	written; Understand shows the expression each writes

===============================================================================
*/

static idStr BindNumber( float v )
{
	return idMath::Fabs( v - idMath::Rint( v ) ) < 0.001f ? idStr( va( "%d", ( int )idMath::Rint( v ) ) ) : idStr( va( "%g", v ) );
}

static const char* const fillWays[] = { "left to right", "right to left", "bottom up", "top down" };
static const char* const fillWayArgs[] = { "right", "left", "up", "down" };
static const char* const shownTests[] = { "is on", "is above", "is below" };
static const char* const shownTestArgs[] = { "on", "above", "below" };

static idStr ValueWords( const char* name )
{
	const gameValue_t* known = GameValue( name );
	return known != NULL ? idStr( known->words ) : idStr( name );
}

// a number, or a game value's words
static idStr OutOfWords( const idStr& outOf )
{
	return ( outOf.Length() > 0 && ( idStr::CharIsNumeric( outOf[0] ) || outOf[0] == '.' || outOf[0] == '-' ) ) ? outOf : ValueWords( outOf );
}

static idStr BindWords( const GuiDoc::binding_t& b )
{
	switch( b.kind )
	{
		case GuiDoc::BIND_TEXT:
			return va( "Its text shows %s", ValueWords( b.value ).c_str() );
		case GuiDoc::BIND_FILL:
			return va( "Fills %s with %s, out of %s", fillWays[idMath::ClampInt( 0, 3, b.way )], ValueWords( b.value ).c_str(), OutOfWords( b.outOf ).c_str() );
		case GuiDoc::BIND_SHOWN:
			return b.test == GuiDoc::SHOWN_ON ? idStr( va( "Shown when %s is on", ValueWords( b.value ).c_str() ) ) :
				   idStr( va( "Shown when %s %s %g", ValueWords( b.value ).c_str(), shownTests[idMath::ClampInt( 0, 2, b.test )], b.than ) );
		case GuiDoc::BIND_FADE:
			return va( "Its %s fades with %s, out of %s", b.key.c_str(), ValueWords( b.value ).c_str(), OutOfWords( b.outOf ).c_str() );
		case GuiDoc::BIND_OWN:
			return va( "Its %s reads game values its own way", b.key.c_str() );
		default:
			return "";
	}
}

// the colour a fade uses: a picture's, else words', else the back's
static const char* FadeKey( int window )
{
	const GuiDoc::window_t& w = doc.windows[window];
	if( GuiDoc::Effective( doc, window, "background" ) != NULL )
	{
		return "matcolor";
	}
	if( GuiDoc::FindSetting( w, "text" ) != NULL )
	{
		return "forecolor";
	}
	return "backcolor";
}

static bool Bind( int window, const GuiDoc::binding_t& b )
{
	Remember();
	if( !GuiDoc::SetBinding( doc, window, b ) )
	{
		undoText.RemoveIndex( undoText.Num() - 1 );
		return false;
	}
	Changed();
	Help::Event( va( "gui.bind:%s", b.value.c_str() ) );
	return true;
}

static bool UnbindKey( int window, const char* key )
{
	idList<GuiDoc::binding_t> list;
	GuiDoc::Bindings( doc, window, list );
	idStr words;
	for( int i = 0; i < list.Num(); i++ )
	{
		if( list[i].key.Icmp( key ) == 0 && list[i].kind == GuiDoc::BIND_TEXT )
		{
			// the words it showed: what's pretended, else what the value is
			words = GuiDoc::PretendValue( doc, list[i].value );
			if( words.Length() == 0 )
			{
				words = ValueWords( list[i].value );
			}
		}
	}
	Remember();
	if( !GuiDoc::Unbind( doc, window, key, words ) )
	{
		undoText.RemoveIndex( undoText.Num() - 1 );
		return false;
	}
	Changed();
	return true;
}

// a new binding of a kind, with a value that suits it (one the GUI reads already, if one does)
static GuiDoc::binding_t NewBinding( int window, GuiDoc::bindKind_t kind )
{
	GuiDoc::binding_t b;
	b.kind = kind;
	static const char* const keys[] = { "", "text", "rect", "visible", "", "" };
	static const char* const values[] = { "", "player_ammo", "player_health", "player_clip_low", "player_stamina", "" };
	b.key = kind == GuiDoc::BIND_FADE ? FadeKey( window ) : keys[kind];
	b.value = values[kind];
	const gameValue_t* known = GameValue( b.value );
	b.outOf = known != NULL && known->high > known->low ? BindNumber( known->high ) : idStr( "100" );
	if( kind == GuiDoc::BIND_FILL )
	{
		b.full = doc.windows[window].rect;
	}
	if( kind == GuiDoc::BIND_FADE )
	{
		b.full.Set( 1, 1, 1, 1 );
		const GuiDoc::setting_t* c = GuiDoc::Effective( doc, window, b.key );
		idVec4 colour;
		if( c != NULL && GuiDoc::ParseRect( c->value, colour ) )
		{
			b.full = colour;
		}
	}
	if( kind == GuiDoc::BIND_SHOWN )
	{
		b.test = GuiDoc::SHOWN_ON;
	}
	return b;
}

// picks a game value: one the GUI reads, one the game sets, or a name typed
static char bindName[64];

static bool PickValue( const char* id, idStr& value, bool numbersOnly )
{
	bool picked = false;
	if( ImGui::BeginCombo( id, ValueWords( value ) ) )
	{
		idStrList names;
		GuiDoc::ReadValues( doc, names );
		for( int i = 0; gameValues[i].name != NULL; i++ )
		{
			names.AddUnique( gameValues[i].name );
		}
		for( int i = 0; i < names.Num(); i++ )
		{
			const gameValue_t* known = GameValue( names[i] );
			if( numbersOnly && known != NULL && known->high <= known->low )
			{
				continue;	// words, not a number
			}
			if( ImGui::Selectable( va( "%s##%s", ValueWords( names[i] ).c_str(), names[i].c_str() ), names[i].Icmp( value ) == 0 ) )
			{
				value = names[i];
				picked = true;
			}
			if( ImGui::IsItemHovered() )
			{
				ImGui::SetTooltip( "gui::%s%s", names[i].c_str(), known == NULL ? ", the GUI's own (a script sets it)" : "" );
			}
		}
		ImGui::Separator();
		ImGui::SetNextItemWidth( -1 );
		if( ImGui::InputTextWithHint( "##bindname", "or a name: gui::...", bindName, sizeof( bindName ), ImGuiInputTextFlags_EnterReturnsTrue ) )
		{
			idStr name = bindName;
			name.StripLeading( "gui::" );
			if( name.Length() > 0 )
			{
				value = name;
				picked = true;
				bindName[0] = '\0';
				ImGui::CloseCurrentPopup();
			}
		}
		ImGui::EndCombo();
	}
	return picked;
}

// "out of": a number, or a game value's name
static bool PickOutOf( idStr& outOf )
{
	char text[64];
	idStr::Copynz( text, outOf, sizeof( text ) );
	ImGui::SetNextItemWidth( ImGui::GetFontSize() * 7.0f );
	bool picked = false;
	if( ImGui::InputTextWithHint( "##outof", "100", text, sizeof( text ), ImGuiInputTextFlags_EnterReturnsTrue ) && text[0] != '\0' )
	{
		idStr v = text;
		v.StripLeading( "gui::" );
		outOf = v;
		picked = true;
	}
	UI::Tip( "Full at this number, or at a game value: type its name (player_maxhealth)" );
	return picked;
}

static bool DrawBindings( int window )
{
	ImGui::Spacing();
	ImGui::TextColored( UI::Accent(), ICON_PLAY "  Follows the game" );
	UI::Tip( "Words that show a game value, a bar that fills with one, a window shown only when one is on, a colour that fades with one. The game sets them as it plays; Pretend values shows them here" );
	idList<GuiDoc::binding_t> list;
	GuiDoc::Bindings( doc, window, list );
	bool changed = false;
	bool has[GuiDoc::BIND_OWN + 1] = {};
	bool fadeBound = false;
	const char* fadeKey = FadeKey( window );
	for( int i = 0; i < list.Num() && !changed; i++ )
	{
		GuiDoc::binding_t b = list[i];
		has[b.kind] = true;
		if( b.key.Icmp( "rect" ) == 0 )
		{
			has[GuiDoc::BIND_FILL] = true;
		}
		if( b.key.Icmp( "text" ) == 0 )
		{
			has[GuiDoc::BIND_TEXT] = true;
		}
		if( b.key.Icmp( "visible" ) == 0 )
		{
			has[GuiDoc::BIND_SHOWN] = true;
		}
		if( b.key.Icmp( fadeKey ) == 0 )
		{
			fadeBound = true;
		}
		ImGui::PushID( i );
		if( b.kind == GuiDoc::BIND_OWN )
		{
			ImGui::TextWrapped( "%s", BindWords( b ).c_str() );
			UI::Tip( "Written by hand: change it in its settings (Understand) or the text (Control)" );
			if( UI::Depth() >= 1 )
			{
				ImGui::TextDisabled( "%s %s", b.key.c_str(), b.expression.c_str() );
			}
			ImGui::PopID();
			continue;
		}
		static const char* const lead[] = { "", "Its text shows", "Fills with", "Shown when", "Fades with", "" };
		ImGui::TextUnformatted( lead[b.kind] );
		ImGui::SameLine();
		ImGui::SetNextItemWidth( ImGui::GetFontSize() * 9.0f );
		if( PickValue( "##value", b.value, b.kind != GuiDoc::BIND_TEXT ) )
		{
			changed = Bind( window, b );
		}
		if( b.kind == GuiDoc::BIND_FILL || b.kind == GuiDoc::BIND_FADE )
		{
			ImGui::SameLine();
			ImGui::TextUnformatted( "out of" );
			ImGui::SameLine();
			if( PickOutOf( b.outOf ) && !changed )
			{
				changed = Bind( window, b );
			}
		}
		if( !changed )
		{
			ImGui::SameLine();
			if( ImGui::SmallButton( ICON_CLOSE ) )
			{
				changed = UnbindKey( window, b.key );
			}
			UI::Tip( b.kind == GuiDoc::BIND_FILL ? "Stop following: the bar stays full" : b.kind == GuiDoc::BIND_SHOWN ? "Stop following: always shown" : "Stop following the game" );
		}
		if( b.kind == GuiDoc::BIND_FILL && !changed )
		{
			ImGui::SetNextItemWidth( ImGui::GetFontSize() * 9.0f );
			int way = idMath::ClampInt( 0, 3, b.way );
			if( ImGui::Combo( "##way", &way, fillWays, 4 ) && way != b.way )
			{
				b.way = way;
				changed = Bind( window, b );
			}
			UI::Tip( "Which way it fills. Its size on the screen is the bar when full" );
		}
		if( b.kind == GuiDoc::BIND_SHOWN && !changed )
		{
			ImGui::SetNextItemWidth( ImGui::GetFontSize() * 6.0f );
			int test = idMath::ClampInt( 0, 2, b.test );
			if( ImGui::Combo( "##test", &test, shownTests, 3 ) && test != b.test )
			{
				b.test = test;
				changed = Bind( window, b );
			}
			UI::Tip( "Is on: anything but 0. Above or below a number: health below 25 for a warning" );
			if( b.test != GuiDoc::SHOWN_ON && !changed )
			{
				ImGui::SameLine();
				ImGui::SetNextItemWidth( ImGui::GetFontSize() * 5.0f );
				float than = b.than;
				ImGui::InputFloat( "##than", &than, 0.0f, 0.0f, "%g" );
				if( ImGui::IsItemDeactivatedAfterEdit() && than != b.than )
				{
					b.than = than;
					changed = Bind( window, b );
				}
			}
		}
		if( UI::Depth() >= 1 && !changed )
		{
			ImGui::PushStyleColor( ImGuiCol_Text, ImGui::GetStyleColorVec4( ImGuiCol_TextDisabled ) );
			ImGui::TextWrapped( "%s %s", b.key.c_str(), b.expression.c_str() );
			ImGui::PopStyleColor();
			UI::Tip( "What it writes: the engine's own expression, which DOOM 3 reads too" );
		}
		ImGui::PopID();
	}
	if( changed )
	{
		return true;
	}
	// a new one, of a kind it doesn't have yet
	const GuiDoc::window_t& w = doc.windows[window];
	const bool canFill = window > 0 && w.rectKnown && !w.arranged;
	const bool bindOpen = ImGui::BeginCombo( "##bindnew", "Follow a game value" );
	UI::Mark( "gui:bind" );
	if( bindOpen )
	{
		GuiDoc::bindKind_t pick = GuiDoc::BIND_NONE;
		if( !has[GuiDoc::BIND_TEXT] && ImGui::Selectable( "Its text shows a value" ) )
		{
			pick = GuiDoc::BIND_TEXT;
		}
		if( canFill && !has[GuiDoc::BIND_FILL] && ImGui::Selectable( "It fills with a value (a bar)" ) )
		{
			pick = GuiDoc::BIND_FILL;
		}
		if( !has[GuiDoc::BIND_SHOWN] && ImGui::Selectable( "It's shown when a value is on" ) )
		{
			pick = GuiDoc::BIND_SHOWN;
		}
		if( !fadeBound && ImGui::Selectable( "It fades with a value" ) )
		{
			pick = GuiDoc::BIND_FADE;
		}
		ImGui::EndCombo();
		if( pick != GuiDoc::BIND_NONE )
		{
			changed = Bind( window, NewBinding( window, pick ) );
		}
	}
	return changed;
}

/*
===============================================================================

	Animations on the timeline (3.9d4, A29): pick an animation, Record, pick a time and move,
	size or colour windows: each change is a key at that time. The canvas shows the GUI at the
	playhead; Play plays it as the game does

===============================================================================
*/

static bool					timelineShown = false;
static idStr				animName;				// the animation open on the timeline
static bool					recording = false;
static Timeline::view_t		timelineView;
static char					animNewName[64];
static bool					shownRects = false;		// the windows' rects are the playhead's, in memory only

static bool OpenAnim( GuiDoc::anim_t& out )
{
	if( !open || animName.Length() == 0 )
	{
		return false;
	}
	idList<GuiDoc::anim_t> anims;
	GuiDoc::Animations( doc, anims );
	const int i = GuiDoc::FindAnimation( anims, animName );
	if( i < 0 )
	{
		return false;
	}
	out = anims[i];
	return true;
}

static bool WriteAnim( const GuiDoc::anim_t& a, bool remember )
{
	if( remember )
	{
		Remember();
	}
	if( !GuiDoc::SetAnimation( doc, a ) )
	{
		if( remember )
		{
			undoText.RemoveIndex( undoText.Num() - 1 );
		}
		return false;
	}
	Changed();
	return true;
}

// a window's value of a key, as a key holds it ("1 0.5 0 1", "Ready")
static idStr KeyValueOf( int window, const char* key )
{
	const GuiDoc::setting_t* s = GuiDoc::Effective( doc, window, key );
	if( idStr::Icmp( key, "rect" ) == 0 )
	{
		return Timeline::NumbersText( doc.windows[window].rect, 4 );
	}
	if( s == NULL )
	{
		if( idStr::Icmp( key, "visible" ) == 0 )
		{
			return "1";
		}
		if( idStr::Icmp( key, "textscale" ) == 0 )
		{
			return "0.35";
		}
		if( idStr::Icmp( key, "text" ) == 0 )
		{
			return "";
		}
		return idStr::Icmp( key, "rotate" ) == 0 ? "0" : "1 1 1 1";
	}
	idStr v = s->value;
	v.StripQuotes();
	idVec4 n;
	idStr commas = v;
	commas.Replace( ",", " " );
	const int count = Timeline::ValueNumbers( commas, n );
	return count > 0 ? Timeline::NumbersText( n, count ) : v;
}

// a key at time, made or changed: false when the key can't be animated
static bool PutAnimKey( GuiDoc::anim_t& a, int window, const char* key, int time, const char* value )
{
	bool words = false;
	if( window <= 0 || window >= doc.windows.Num() || GuiDoc::IsAnimWindow( doc, window ) || !GuiDoc::AnimatableKey( key, words ) )
	{
		return false;
	}
	GuiDoc::animTrack_t* track = NULL;
	for( int i = 0; i < a.tracks.Num(); i++ )
	{
		if( a.tracks[i].window.Icmp( doc.windows[window].name ) == 0 && a.tracks[i].key.Icmp( key ) == 0 )
		{
			track = &a.tracks[i];
		}
	}
	if( track == NULL )
	{
		track = &a.tracks.Alloc();
		track->window = doc.windows[window].name;
		track->key = key;
		track->track.words = words;
		track->track.label = va( "%s  %s", track->window.c_str(), key );
		// a track starts where the window is now, at 0
		if( time > 0 )
		{
			Timeline::key_t first;
			first.time = 0;
			first.value = KeyValueOf( window, key );
			first.ease = Timeline::EASE_STEP;
			track->track.keys.Append( first );
		}
	}
	for( int i = 0; i < track->track.keys.Num(); i++ )
	{
		if( track->track.keys[i].time == time )
		{
			track->track.keys[i].value = value;
			return true;
		}
	}
	Timeline::key_t k;
	k.time = time;
	k.value = value;
	k.ease = words ? Timeline::EASE_STEP : Timeline::EASE_INOUT;
	track->track.keys.Append( k );
	Timeline::SortKeys( track->track );
	track->track.keys[0].ease = Timeline::EASE_STEP;
	return true;
}

// Record: a change to an animatable key becomes a key at the playhead, and the window itself stays
static bool RecordKey( int window, const char* key, const char* value, bool remember )
{
	if( !recording || !timelineShown || timelineView.playing )
	{
		return false;
	}
	GuiDoc::anim_t a;
	bool words = false;
	if( !OpenAnim( a ) || !GuiDoc::AnimatableKey( key, words ) || GuiDoc::IsAnimWindow( doc, window ) )
	{
		return false;
	}
	idStr v = value;
	v.StripQuotes();
	if( !words )
	{
		v.Replace( ",", " " );
		idVec4 n;
		const int count = Timeline::ValueNumbers( v, n );
		if( count == 0 )
		{
			return false;	// an expression: not a key
		}
		v = Timeline::NumbersText( n, count );
	}
	if( !PutAnimKey( a, window, key, timelineView.playhead, v ) )
	{
		return false;
	}
	return WriteAnim( a, remember );
}

// the windows where the playhead has them, so the canvas drags what it shows (the text is unchanged)
static void ShowRectsAtPlayhead()
{
	GuiDoc::anim_t a;
	const bool want = timelineShown && !timelineView.playing && OpenAnim( a );
	if( !want )
	{
		if( shownRects )
		{
			const idStr path = doc.path;
			GuiDoc::Parse( doc, doc.text );
			doc.path = path;
			shownRects = false;
		}
		return;
	}
	for( int i = 0; i < a.tracks.Num(); i++ )
	{
		const int w = GuiDoc::FindWindow( doc, a.tracks[i].window );
		if( w < 0 || a.tracks[i].key.Icmp( "rect" ) != 0 || doc.windows[w].arranged || !doc.windows[w].rectKnown )
		{
			continue;
		}
		idVec4 n;
		if( Timeline::ValueNumbers( Timeline::ValueAt( a.tracks[i].track, timelineView.playhead ), n ) == 4 )
		{
			doc.windows[w].rect = n;
		}
	}
	for( int i = 0; i < doc.windows.Num(); i++ )
	{
		GuiDoc::window_t& w = doc.windows[i];
		w.absolute = w.rect;
		if( w.parent >= 0 )
		{
			w.absolute.x += doc.windows[w.parent].absolute.x;
			w.absolute.y += doc.windows[w.parent].absolute.y;
		}
	}
	shownRects = true;
}

// what the preview reads, and a word for it: the text; the playhead's values; or the animation playing
static idStr PreviewText( idStr& key )
{
	GuiDoc::anim_t a;
	if( timelineShown && OpenAnim( a ) )
	{
		if( timelineView.playing )
		{
			key = va( "%d play %s %d", revision, a.name.c_str(), timelineView.playFrom );
			return GuiDoc::PlayText( doc, a );
		}
		key = va( "%d at %s %d", revision, a.name.c_str(), timelineView.playhead );
		return GuiDoc::BakeAt( doc, a, timelineView.playhead );
	}
	key = va( "%d", revision );
	return doc.text;
}

static const char* const playsWords[] = { "When it's shown", "When told" };
static const char* const playsArgs[] = { "shown", "told" };

static void DrawTimeline( float height )
{
	ImGui::BeginChild( "##guitimeline", ImVec2( 0, height ), true );
	idList<GuiDoc::anim_t> anims;
	GuiDoc::Animations( doc, anims );
	if( animName.Length() > 0 && GuiDoc::FindAnimation( anims, animName ) < 0 )
	{
		animName.Clear();
	}
	if( animName.Length() == 0 && anims.Num() > 0 )
	{
		animName = anims[0].name;
	}
	ImGui::TextColored( UI::Accent(), ICON_PLAY "  Animation" );
	ImGui::SameLine();
	ImGui::SetNextItemWidth( ImGui::GetFontSize() * 9.0f );
	if( ImGui::BeginCombo( "##anim", animName.Length() > 0 ? animName.c_str() : "None yet" ) )
	{
		for( int i = 0; i < anims.Num(); i++ )
		{
			if( ImGui::Selectable( anims[i].name, anims[i].name.Icmp( animName ) == 0 ) )
			{
				animName = anims[i].name;
				timelineView = Timeline::view_t();
			}
		}
		ImGui::Separator();
		ImGui::SetNextItemWidth( -1 );
		if( ImGui::InputTextWithHint( "##animnew", "New animation: its name", animNewName, sizeof( animNewName ), ImGuiInputTextFlags_EnterReturnsTrue ) && animNewName[0] != '\0' )
		{
			GuiDoc::anim_t a;
			a.name = animNewName;
			a.name.Replace( " ", "_" );
			if( GuiDoc::FindAnimation( anims, a.name ) < 0 && WriteAnim( a, true ) )
			{
				animName = a.name;
				timelineView = Timeline::view_t();
				recording = true;
				animNewName[0] = '\0';
				ImGui::CloseCurrentPopup();
			}
		}
		ImGui::EndCombo();
	}
	const int index = GuiDoc::FindAnimation( anims, animName );
	if( index < 0 )
	{
		ImGui::SameLine();
		ImGui::TextDisabled( "Make one to move, size, colour, show and hide windows over time: a menu sliding in, a warning that pulses." );
		ImGui::EndChild();
		return;
	}
	GuiDoc::anim_t a = anims[index];
	ImGui::SameLine();
	ImGui::SetNextItemWidth( ImGui::GetFontSize() * 9.5f );
	int plays = a.plays;
	if( ImGui::Combo( "##plays", &plays, playsWords, 2 ) && plays != a.plays )
	{
		a.plays = plays;
		WriteAnim( a, true );
		ImGui::EndChild();
		return;
	}
	UI::Tip( a.plays == GuiDoc::PLAYS_TOLD ? "Plays when a button's Play an animation tells it, or the game sends its name (Anim_<name>)" : "Plays when the GUI is shown: a HUD as the level starts, a menu as it opens" );
	ImGui::SameLine();
	bool loops = a.loops;
	if( ImGui::Checkbox( "Loops", &loops ) )
	{
		a.loops = loops;
		a.length = 0;
		WriteAnim( a, true );
		ImGui::EndChild();
		return;
	}
	ImGui::SameLine();
	if( recording )
	{
		ImGui::PushStyleColor( ImGuiCol_Button, UI::Bad() );
	}
	if( ImGui::SmallButton( recording ? "  Recording  " : "  Record  " ) )
	{
		recording = !recording;
	}
	if( recording )
	{
		ImGui::PopStyleColor();
	}
	UI::Tip( "While recording, moving, sizing, colouring, showing or hiding a window makes a key at the playhead, and the window itself stays as it was" );
	ImGui::SameLine();
	if( ImGui::SmallButton( ICON_DELETE "##animdelete" ) )
	{
		Remember();
		GuiDoc::RemoveAnimation( doc, a.name );
		Changed();
		animName.Clear();
		ImGui::EndChild();
		return;
	}
	UI::Tip( "Delete this animation" );
	if( a.own )
	{
		ImGui::SameLine();
		ImGui::TextColored( UI::Warn(), ICON_WARNING " Has script of its own: a change writes only what the timeline shows" );
	}
	// a track for the window picked
	if( selected > 0 && !GuiDoc::IsAnimWindow( doc, selected ) )
	{
		ImGui::SameLine();
		ImGui::SetNextItemWidth( ImGui::GetFontSize() * 9.0f );
		if( ImGui::BeginCombo( "##animtrack", va( "Animate %s...", doc.windows[selected].name.c_str() ) ) )
		{
			static const char* const keys[][2] = { { "rect", "Where and how big" }, { "backcolor", "Its colour" }, { "forecolor", "Its words' colour" }, { "matcolor", "Its picture's colour" },
				{ "bordercolor", "Its border's colour" }, { "textscale", "Its words' size" }, { "rotate", "Its turn" }, { "visible", "Shown or hidden" }, { "text", "Its words" }
			};
			for( int i = 0; i < ( int )( sizeof( keys ) / sizeof( keys[0] ) ); i++ )
			{
				if( ImGui::Selectable( keys[i][1] ) && PutAnimKey( a, selected, keys[i][0], timelineView.playhead, KeyValueOf( selected, keys[i][0] ) ) )
				{
					WriteAnim( a, true );
				}
			}
			ImGui::EndCombo();
		}
		UI::Tip( "A key of the window picked, at the playhead, as it is now" );
	}

	// the strip
	const idList<Timeline::track_t> tracks = GuiDoc::TracksOf( a );
	Timeline::Advance( timelineView, tracks, a.loops );
	const Timeline::edit_t edit = Timeline::Draw( timelineView, tracks, ImGui::GetContentRegionAvail().y );
	if( edit.kind == Timeline::EDIT_PLAY && timelineView.playing )
	{
		previewStart = Sys_Milliseconds();	// the preview's clock starts with it
		timelineView.playFrom = previewStart;
		timelineView.playhead = 0;
	}
	if( edit.track >= 0 && edit.track < a.tracks.Num() )
	{
		Timeline::track_t& t = a.tracks[edit.track].track;
		bool write = false;
		if( edit.kind == Timeline::EDIT_MOVE && edit.key >= 0 && edit.key < t.keys.Num() )
		{
			t.keys[edit.key].time = edit.time;
			Timeline::SortKeys( t );
			t.keys[0].ease = Timeline::EASE_STEP;
			timelineView.key = -1;
			write = true;
		}
		else if( edit.kind == Timeline::EDIT_ADD )
		{
			const int w = GuiDoc::FindWindow( doc, a.tracks[edit.track].window );
			write = w > 0 && PutAnimKey( a, w, a.tracks[edit.track].key, edit.time, Timeline::ValueAt( t, edit.time ) );
		}
		else if( edit.kind == Timeline::EDIT_REMOVE && edit.key >= 0 && edit.key < t.keys.Num() )
		{
			t.keys.RemoveIndex( edit.key );
			if( t.keys.Num() == 0 )
			{
				a.tracks.RemoveIndex( edit.track );
			}
			else
			{
				t.keys[0].ease = Timeline::EASE_STEP;
			}
			timelineView.key = -1;
			write = true;
		}
		else if( edit.kind == Timeline::EDIT_EASE && edit.key > 0 && edit.key < t.keys.Num() )
		{
			t.keys[edit.key].ease = edit.ease;
			write = true;
		}
		if( write )
		{
			WriteAnim( a, true );
		}
	}
	ImGui::EndChild();
}


/*
===============================================================================

	The code view (3.9e2): the file's text beside the canvas, at Control. It follows the
	picked window (its lines lit, scrolled to), a click on a line picks the window there,
	and Edit changes the text in place: read again when done, so the canvas, the list and
	the settings follow

===============================================================================
*/

static bool				codeShown = false;
static bool				codeEditing = false;
static idList<char>		codeBuffer;
static int				codeScrolledTo = -2;	// the picked window it last scrolled to
static int				codeRevision = -1;
static idStrList		codeLines;
static idList<bool>		codeInComment;			// whether a line starts inside a /* */ comment

static void ReadCodeLines()
{
	if( codeRevision == revision )
	{
		return;
	}
	codeRevision = revision;
	codeLines.Clear();
	codeInComment.Clear();
	idStr text = doc.text;
	text.Replace( "\r\n", "\n" );
	int at = 0;
	bool comment = false;
	while( at <= text.Length() )
	{
		int end = text.Find( '\n', at );
		if( end < 0 )
		{
			end = text.Length();
		}
		const idStr line = text.Mid( at, end - at );
		codeLines.Append( line );
		codeInComment.Append( comment );
		// does a /* */ comment run past this line?
		for( int i = 0; i + 1 < line.Length(); i++ )
		{
			if( !comment && line[i] == '/' && line[i + 1] == '/' )
			{
				break;
			}
			if( !comment && line[i] == '/' && line[i + 1] == '*' )
			{
				comment = true;
				i++;
			}
			else if( comment && line[i] == '*' && line[i + 1] == '/' )
			{
				comment = false;
				i++;
			}
		}
		if( end >= text.Length() )
		{
			break;
		}
		at = end + 1;
	}
}

// the innermost window whose block has the line (from 1); -1 for none
static int WindowAtLine( int line )
{
	int found = -1;
	for( int i = 0; i < doc.windows.Num(); i++ )
	{
		const GuiDoc::window_t& w = doc.windows[i];
		if( GuiDoc::LineOf( doc, w.start ) <= line && line <= GuiDoc::LineOf( doc, w.close ) )
		{
			found = i;	// in file order, so the later is inside the earlier
		}
	}
	return found;
}

// the text written in: read again, the picked window kept by its name; false (and why) when it can't be read
static bool ApplyCode( const char* text, idStr& why )
{
	const idStr selectedName = selected >= 0 && selected < doc.windows.Num() ? doc.windows[selected].name : "";
	// the file's own line ends kept
	idStr written = text;
	if( doc.text.Find( "\r\n" ) >= 0 && written.Find( "\r\n" ) < 0 )
	{
		written.Replace( "\n", "\r\n" );
	}
	if( written == doc.text )
	{
		return true;
	}
	Remember();
	const bool ok = GuiDoc::Parse( doc, written );
	selected = GuiDoc::FindWindow( doc, selectedName );
	if( selected < 0 && doc.windows.Num() > 0 )
	{
		selected = 0;
	}
	Changed();
	if( !ok )
	{
		why = va( "line %d: %s", doc.errorLine, doc.error.c_str() );
	}
	return ok;
}

static ImU32 CodeColour( int kind )
{
	const ImVec4 accent = UI::Accent();
	switch( kind )
	{
		case 1:
			return IM_COL32( 120, 128, 140, 255 );	// comment
		case 2:
			return IM_COL32( 152, 214, 140, 255 );	// "string"
		case 3:
			return IM_COL32( 236, 176, 110, 255 );	// number
		case 4:
			return ImGui::GetColorU32( accent );	// windowDef
		case 5:
			return IM_COL32( 130, 186, 245, 255 );	// a key
		case 6:
			return IM_COL32( 200, 150, 240, 255 );	// onAction, state
		default:
			return ImGui::GetColorU32( ImGuiCol_Text );
	}
}

// one line, coloured: comments, strings, numbers, window kinds, the line's key, events
static void DrawCodeLine( ImDrawList* draw, ImVec2 at, const idStr& line, bool inComment )
{
	const float charWidth = ImGui::CalcTextSize( "M" ).x;
	bool firstWord = true;
	int i = 0;
	auto put = [&]( int from, int to, int kind )
	{
		if( to <= from )
		{
			return;
		}
		// tabs as four spaces
		idStr piece;
		int column = 0;
		for( int k = 0; k < from; k++ )
		{
			column += line[k] == '\t' ? 4 - ( column % 4 ) : 1;
		}
		for( int k = from; k < to; k++ )
		{
			if( line[k] == '\t' )
			{
				const int spaces = 4 - ( ( column + piece.Length() ) % 4 );
				for( int s = 0; s < spaces; s++ )
				{
					piece += ' ';
				}
			}
			else
			{
				piece += line[k];
			}
		}
		draw->AddText( ImVec2( at.x + column * charWidth, at.y ), CodeColour( kind ), piece.c_str() );
	};
	if( inComment )
	{
		const int end = line.Find( "*/" );
		const int stop = end >= 0 ? end + 2 : line.Length();
		put( 0, stop, 1 );
		i = stop;
	}
	while( i < line.Length() )
	{
		const char c = line[i];
		if( c == '/' && i + 1 < line.Length() && line[i + 1] == '/' )
		{
			put( i, line.Length(), 1 );
			return;
		}
		if( c == '/' && i + 1 < line.Length() && line[i + 1] == '*' )
		{
			const int end = line.Find( "*/", true, i + 2 );
			const int stop = end >= 0 ? end + 2 : line.Length();
			put( i, stop, 1 );
			i = stop;
			continue;
		}
		if( c == '"' )
		{
			int end = i + 1;
			while( end < line.Length() && line[end] != '"' )
			{
				end++;
			}
			end = Min( end + 1, line.Length() );
			put( i, end, 2 );
			i = end;
			firstWord = false;
			continue;
		}
		if( idStr::CharIsNumeric( c ) || ( c == '-' && i + 1 < line.Length() && idStr::CharIsNumeric( line[i + 1] ) ) || ( c == '.' && i + 1 < line.Length() && idStr::CharIsNumeric( line[i + 1] ) ) )
		{
			int end = i + 1;
			while( end < line.Length() && ( idStr::CharIsNumeric( line[end] ) || line[end] == '.' ) )
			{
				end++;
			}
			put( i, end, 3 );
			i = end;
			firstWord = false;
			continue;
		}
		if( idStr::CharIsAlpha( c ) || c == '_' )
		{
			int end = i + 1;
			while( end < line.Length() && ( idStr::CharIsAlpha( line[end] ) || idStr::CharIsNumeric( line[end] ) || line[end] == '_' ) )
			{
				end++;
			}
			const idStr word = line.Mid( i, end - i );
			int kind = 0;
			if( GuiDoc::IsWindowKind( word ) || word.Icmp( "styleDef" ) == 0 || word.Icmp( "pretendDef" ) == 0 )
			{
				kind = 4;
			}
			else if( firstWord && ( word.Icmpn( "on", 2 ) == 0 || word.Icmp( "state" ) == 0 ) )
			{
				kind = 6;
			}
			else if( firstWord )
			{
				kind = 5;
			}
			put( i, end, kind );
			i = end;
			firstWord = false;
			continue;
		}
		if( c != ' ' && c != '\t' )
		{
			put( i, i + 1, 0 );
		}
		i++;
	}
}

static void StartCodeEdit()
{
	idStr text = doc.text;
	text.Replace( "\r\n", "\n" );
	codeBuffer.SetNum( text.Length() + 1 );
	memcpy( codeBuffer.Ptr(), text.c_str(), text.Length() + 1 );
	codeEditing = true;
}

// an event that starts on the line (from 1): its name, and its window
static const char* EventOnLine( int line, int& window )
{
	for( int w = 0; w < doc.windows.Num(); w++ )
	{
		for( int e = 0; e < doc.windows[w].events.Num(); e++ )
		{
			if( doc.windows[w].events[e].line == line )
			{
				window = w;
				return doc.windows[w].events[e].name.c_str();
			}
		}
	}
	return NULL;
}

static void DrawCode( const ImVec2& size )
{
	ImGui::BeginChild( "##guicode", size, true, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse );
	ReadCodeLines();
	const bool picked = selected >= 0 && selected < doc.windows.Num();
	const int firstLine = picked ? GuiDoc::LineOf( doc, doc.windows[selected].start ) : 0;
	const int lastLine = picked ? GuiDoc::LineOf( doc, doc.windows[selected].close ) : 0;
	static idStr codeWhy;
	if( codeEditing )
	{
		if( ImGui::Button( ICON_OK "  Done" ) || ( ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed( ImGuiKey_Enter, false ) ) )
		{
			idStr why;
			ApplyCode( codeBuffer.Ptr(), why );
			codeWhy = why;
			codeEditing = false;
			codeScrolledTo = -2;
		}
		UI::Tip( "Reads the text again (Ctrl+Enter): the canvas, the list and the settings follow. Undo takes it back" );
		ImGui::SameLine();
		if( ImGui::Button( "Cancel" ) )
		{
			codeEditing = false;
		}
		ImGui::InputTextMultiline( "##codeedit", codeBuffer.Ptr(), codeBuffer.Num(), ImVec2( -1.0f, -1.0f ), ImGuiInputTextFlags_AllowTabInput | ImGuiInputTextFlags_CallbackResize,
								   []( ImGuiInputTextCallbackData * data )
		{
			if( data->EventFlag == ImGuiInputTextFlags_CallbackResize )
			{
				codeBuffer.SetNum( data->BufSize );
				data->Buf = codeBuffer.Ptr();
			}
			return 0;
		} );
		ImGui::EndChild();
		return;
	}
	if( ImGui::Button( ICON_DRAW "  Edit" ) )
	{
		StartCodeEdit();
	}
	UI::Tip( "Change the text itself. Done reads it again" );
	ImGui::SameLine();
	if( picked )
	{
		ImGui::TextDisabled( "%s: lines %d to %d", doc.windows[selected].name.c_str(), firstLine, lastLine );
	}
	if( codeWhy.Length() )
	{
		ImGui::TextColored( ImVec4( 1.0f, 0.55f, 0.45f, 1.0f ), ICON_WARNING "  %s", codeWhy.c_str() );
		if( doc.error.Length() == 0 )
		{
			codeWhy.Clear();
		}
	}
	ImGui::BeginChild( "##codelines", ImVec2( 0, 0 ), false, ImGuiWindowFlags_HorizontalScrollbar );
	const float lineH = ImGui::GetTextLineHeightWithSpacing();
	const float charWidth = ImGui::CalcTextSize( "M" ).x;
	const float gutter = charWidth * 5.0f;
	// as wide as the longest line, so it scrolls across
	int longest = 0;
	for( int i = 0; i < codeLines.Num(); i++ )
	{
		longest = Max( longest, codeLines[i].Length() + 8 );
	}
	ImGui::Dummy( ImVec2( gutter + longest * charWidth, lineH * codeLines.Num() ) );
	const bool clicked = ImGui::IsItemClicked();
	if( picked && codeScrolledTo != selected )
	{
		// to the picked window, a little above it
		codeScrolledTo = selected;
		ImGui::SetScrollY( Max( 0.0f, ( firstLine - 3 ) * lineH ) );
	}
	const ImVec2 origin = ImGui::GetItemRectMin();
	ImDrawList* draw = ImGui::GetWindowDrawList();
	const float top = ImGui::GetScrollY();
	const float height = ImGui::GetWindowHeight();
	const int from = Max( 0, ( int )( top / lineH ) - 1 );
	const int to = Min( codeLines.Num(), ( int )( ( top + height ) / lineH ) + 2 );
	const ImVec4 accent = UI::Accent();
	for( int i = from; i < to; i++ )
	{
		const ImVec2 at( origin.x, origin.y + i * lineH );
		const int number = i + 1;
		if( picked && number >= firstLine && number <= lastLine )
		{
			draw->AddRectFilled( at, ImVec2( at.x + Max( ImGui::GetWindowWidth(), gutter + longest * charWidth ), at.y + lineH ), ImGui::GetColorU32( ImVec4( accent.x, accent.y, accent.z, 0.12f ) ) );
		}
		if( doc.errorLine == number && doc.error.Length() )
		{
			draw->AddRectFilled( at, ImVec2( at.x + gutter + longest * charWidth, at.y + lineH ), IM_COL32( 220, 80, 60, 60 ) );
		}
		draw->AddText( ImVec2( at.x, at.y ), IM_COL32( 100, 108, 120, 255 ), va( "%4d", number ) );
		int eventWindow = -1;
		const char* eventName = EventOnLine( number, eventWindow );
		if( eventName != NULL && HasGuiBreak( eventWindow, EventKey( eventName ) ) )
		{
			draw->AddCircleFilled( ImVec2( at.x + charWidth * 0.5f, at.y + lineH * 0.5f ), lineH * 0.3f, IM_COL32( 230, 80, 60, 255 ) );
		}
		DrawCodeLine( draw, ImVec2( at.x + gutter, at.y ), codeLines[i], codeInComment[i] );
	}
	if( clicked && ImGui::GetIO().MousePos.x < origin.x + gutter )
	{
		// the gutter by an event: a breakpoint on or off
		const int line = ( int )( ( ImGui::GetIO().MousePos.y - origin.y ) / lineH ) + 1;
		int eventWindow = -1;
		const char* eventName = EventOnLine( line, eventWindow );
		if( eventName != NULL )
		{
			ToggleGuiBreak( eventWindow, EventKey( eventName ) );
		}
	}
	else if( clicked )
	{
		// pick the window on that line
		const int line = ( int )( ( ImGui::GetIO().MousePos.y - origin.y ) / lineH ) + 1;
		const int w = WindowAtLine( line );
		if( w >= 0 )
		{
			selected = w;
			selectedStyle = -1;
			codeScrolledTo = selected;	// it's in view already
		}
	}
	if( ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked( 0 ) )
	{
		StartCodeEdit();
	}
	ImGui::EndChild();
	ImGui::EndChild();
}

// editorGuiCode [show|hide]: the code view beside the canvas (and the lines of the picked window)
static void EditorGuiCode_f( const idCmdArgs& args )
{
	if( args.Argc() == 2 )
	{
		codeShown = idStr::Icmp( args.Argv( 1 ), "show" ) == 0;
	}
	if( !open )
	{
		common->Printf( "gui: no GUI open\n" );
		return;
	}
	common->Printf( "gui code view: %s\n", codeShown ? "shown" : "hidden" );
	if( selected >= 0 && selected < doc.windows.Num() )
	{
		common->Printf( "gui code: %s is lines %d to %d\n", doc.windows[selected].name.c_str(), GuiDoc::LineOf( doc, doc.windows[selected].start ), GuiDoc::LineOf( doc, doc.windows[selected].close ) );
	}
}

// editorGuiCodeLine <n>: picks the window on that line, as a click in the code view does
static void EditorGuiCodeLine_f( const idCmdArgs& args )
{
	const int w = args.Argc() == 2 && open ? WindowAtLine( atoi( args.Argv( 1 ) ) ) : -1;
	if( w < 0 )
	{
		common->Printf( "usage: editorGuiCodeLine <line> (a line in a window)\n" );
		return;
	}
	selected = w;
	selectedStyle = -1;
	common->Printf( "gui code: line %s is in %s\n", args.Argv( 1 ), doc.windows[w].name.c_str() );
}

// editorGuiCodeLineSet <n> <text>: a line of the text changed and read again, as Edit and Done do (` for ")
static void EditorGuiCodeLineSet_f( const idCmdArgs& args )
{
	if( args.Argc() < 3 || !open )
	{
		common->Printf( "usage: editorGuiCodeLineSet <line> <text>\n" );
		return;
	}
	ReadCodeLines();
	const int n = atoi( args.Argv( 1 ) );
	if( n < 1 || n > codeLines.Num() )
	{
		common->Printf( "gui code: no line %d\n", n );
		return;
	}
	idStr line = args.Args( 2, -1 );
	line.Replace( "`", "\"" );
	idStr text;
	for( int i = 0; i < codeLines.Num(); i++ )
	{
		text += i + 1 == n ? line : codeLines[i];
		if( i + 1 < codeLines.Num() )
		{
			text += "\n";
		}
	}
	idStr why;
	if( ApplyCode( text, why ) )
	{
		common->Printf( "gui code: line %d is now %s\n", n, line.c_str() );
	}
	else
	{
		common->Printf( "gui code: line %d is now %s, but it can't be read: %s\n", n, line.c_str(), why.c_str() );
	}
}

static void DrawSettings( float width )
{
	ImGui::BeginChild( "##guisettings", ImVec2( width, 0 ), true );
	if( selectedStyle >= 0 && selectedStyle < doc.styles.Num() )
	{
		DrawStyleSettings( width );
		ImGui::EndChild();
		return;
	}
	if( selected < 0 || selected >= doc.windows.Num() )
	{
		ImGui::TextDisabled( "Pick a window on the screen or in the list." );
		ImGui::EndChild();
		return;
	}
	const GuiDoc::window_t& w = doc.windows[selected];
	ImGui::TextUnformatted( w.name );
	ImGui::SameLine();
	ImGui::TextDisabled( "%s, line %d", w.kind.c_str(), w.line );
	if( DrawWidget( selected ) )
	{
		ImGui::EndChild();
		return;	// the windows were read again
	}
	if( IsButton( selected ) && DrawWhenPressed( selected ) )
	{
		ImGui::EndChild();
		return;	// the windows were read again
	}
	if( selected > 0 && DrawFollows( selected ) )
	{
		ImGui::EndChild();
		return;
	}
	if( selected > 0 && DrawArranged( selected ) )
	{
		ImGui::EndChild();
		return;
	}
	if( UI::Depth() >= 1 && DrawArrange( selected ) )
	{
		ImGui::EndChild();
		return;
	}
	if( DrawLook( selected ) )
	{
		ImGui::EndChild();
		return;
	}
	if( DrawStates( selected ) )
	{
		ImGui::EndChild();
		return;
	}
	if( DrawBindings( selected ) )
	{
		ImGui::EndChild();
		return;
	}
	if( DrawGamepad( selected ) )
	{
		ImGui::EndChild();
		return;
	}
	if( UI::Depth() < 1 )
	{
		ImGui::Spacing();
		ImGui::TextWrapped( "Drag it on the screen to move it, or by a corner to resize it. Its settings are at Understand." );
		ImGui::EndChild();
		return;
	}
	ImGui::Separator();
	const int windowIndex = selected;
	for( int i = 0; i < w.settings.Num(); i++ )
	{
		const GuiDoc::setting_t& s = w.settings[i];
		ImGui::PushID( i );
		ImGui::TextUnformatted( s.key );
		const char* help = KeyHelp( s.key );
		if( help != NULL && ImGui::IsItemHovered() )
		{
			ImGui::SetTooltip( "%s", help );
		}
		ImGui::SameLine( width * 0.38f );
		char value[512];
		idStr::Copynz( value, s.value, sizeof( value ) );
		ImGui::SetNextItemWidth( -ImGui::GetFrameHeight() - 4.0f );
		if( ImGui::InputText( "##v", value, sizeof( value ), ImGuiInputTextFlags_EnterReturnsTrue ) && s.value != value )
		{
			const idStr key = s.key;
			Edit( windowIndex, key, value );
			ImGui::PopID();
			ImGui::EndChild();
			return;	// the windows were read again
		}
		ImGui::SameLine();
		if( ImGui::SmallButton( ICON_CLOSE ) )
		{
			const idStr key = s.key;
			Remember();
			GuiDoc::RemoveSetting( doc, windowIndex, key );
			Changed();
			ImGui::PopID();
			ImGui::EndChild();
			return;
		}
		ImGui::PopID();
	}
	// what its style gives it, greyed: its own win
	const int styleIndex = GuiDoc::StyleOf( doc, windowIndex );
	if( styleIndex >= 0 )
	{
		const GuiDoc::window_t& st = doc.styles[styleIndex];
		for( int i = 0; i < st.settings.Num(); i++ )
		{
			const GuiDoc::setting_t& s = st.settings[i];
			if( GuiDoc::FindSetting( w, s.key ) != NULL )
			{
				continue;
			}
			ImGui::PushID( 1000 + i );
			ImGui::TextDisabled( "%s", s.key.c_str() );
			ImGui::SameLine( width * 0.38f );
			ImGui::TextDisabled( "%s", s.value.c_str() );
			if( ImGui::IsItemHovered() )
			{
				ImGui::SetTooltip( "From the style %s", st.name.c_str() );
			}
			ImGui::SameLine();
			if( ImGui::SmallButton( "Own" ) )
			{
				const idStr key = s.key;
				const idStr value = s.value;
				Edit( windowIndex, key, value );
				ImGui::PopID();
				ImGui::EndChild();
				return;
			}
			UI::Tip( "Gives it a value of its own, which wins over the style's" );
			ImGui::PopID();
		}
	}
	ImGui::Spacing();
	ImGui::SetNextItemWidth( width * 0.34f );
	if( ImGui::BeginCombo( "##newkey", newKey[0] != '\0' ? newKey : "Add a setting" ) )
	{
		for( int i = 0; commonKeys[i][0] != NULL; i++ )
		{
			if( GuiDoc::FindSetting( w, commonKeys[i][0] ) == NULL && ImGui::Selectable( commonKeys[i][0] ) )
			{
				idStr::Copynz( newKey, commonKeys[i][0], sizeof( newKey ) );
			}
			if( ImGui::IsItemHovered() )
			{
				ImGui::SetTooltip( "%s", commonKeys[i][1] );
			}
		}
		ImGui::EndCombo();
	}
	ImGui::SameLine();
	ImGui::SetNextItemWidth( -1 );
	if( ImGui::InputTextWithHint( "##newvalue", "its value", newValue, sizeof( newValue ), ImGuiInputTextFlags_EnterReturnsTrue ) && newKey[0] != '\0' && newValue[0] != '\0' )
	{
		Edit( windowIndex, newKey, newValue );
		newKey[0] = newValue[0] = '\0';
		ImGui::EndChild();
		return;
	}
	if( w.events.Num() > 0 )
	{
		ImGui::Spacing();
		ImGui::TextDisabled( "What it does" );
		for( int i = 0; i < w.events.Num(); i++ )
		{
			ImGui::BulletText( "%s", w.events[i].name.c_str() );
			if( ImGui::IsItemHovered() )
			{
				ImGui::SetTooltip( "Line %d. Its script is shown at Control (in a later step)", w.events[i].line );
			}
		}
	}
	ImGui::EndChild();
}

void Draw( const char* title, bool* isOpen )
{
	focused = false;
	if( !ImGui::Begin( title, isOpen ) )
	{
		ImGui::End();
		return;
	}
	focused = ImGui::IsWindowFocused( ImGuiFocusedFlags_RootAndChildWindows );
	// lessons: the panel came up (once each time it does)
	static int lastDrawn = -10;
	if( ImGui::GetFrameCount() - lastDrawn > 1 )
	{
		Help::Event( "gui.open" );
	}
	lastDrawn = ImGui::GetFrameCount();
	DrawToolbar();
	DrawStopped();
	if( !open )
	{
		ImGui::Spacing();
		ImGui::TextWrapped( "Make a HUD, a menu or a screen in the world with New: each works as soon as it's made. Or open a GUI to see it as the game draws it." );
		ImGui::End();
		return;
	}
	DrawPalette();
	ImGui::SameLine();
	if( ImGui::Button( timelineShown ? ICON_PLAY "  Hide the timeline" : ICON_PLAY "  Timeline" ) )
	{
		timelineShown = !timelineShown;
		timelineView.playing = false;
	}
	UI::Tip( "Animations: move, size, colour, show and hide windows over time" );
	if( UI::Depth() >= 2 )
	{
		ImGui::SameLine();
		if( ImGui::Button( codeShown ? ICON_DRAW "  Hide the code" : ICON_DRAW "  Code" ) )
		{
			codeShown = !codeShown;
			codeEditing = false;
		}
		UI::Tip( "The file's text beside the canvas: the picked window's lines lit, a click on a line picks its window, Edit changes the text itself" );
	}
	ImGui::Separator();
	ShowRectsAtPlayhead();
	const float width = ImGui::GetContentRegionAvail().x;
	const float treeWidth = Max( 150.0f, width * 0.18f );
	const float settingsWidth = Max( 240.0f, width * 0.26f );
	// the timeline takes up to half, and leaves the canvas room
	const float timelineHeight = timelineShown ? Min( idMath::ClampFloat( ImGui::GetFrameHeight() * 5.5f, ImGui::GetFrameHeight() * 14.0f, ImGui::GetContentRegionAvail().y * 0.5f ),
								 Max( ImGui::GetFrameHeight() * 4.0f, ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeight() * 6.0f ) ) : 0.0f;
	ImGui::BeginChild( "##guirow", ImVec2( 0, timelineShown ? ImGui::GetContentRegionAvail().y - timelineHeight - ImGui::GetStyle().ItemSpacing.y : 0.0f ), false );
	DrawTree( treeWidth );
	ImGui::SameLine();
	const float middle = Max( 100.0f, width - treeWidth - settingsWidth - ImGui::GetStyle().ItemSpacing.x * 2.0f );
	const bool code = codeShown && UI::Depth() >= 2;
	const float codeWidth = code ? Max( 200.0f, middle * 0.48f ) : 0.0f;
	DrawCanvas( ImVec2( code ? Max( 100.0f, middle - codeWidth - ImGui::GetStyle().ItemSpacing.x ) : middle, 0 ) );
	if( code )
	{
		ImGui::SameLine();
		DrawCode( ImVec2( codeWidth, 0 ) );
	}
	ImGui::SameLine();
	DrawSettings( settingsWidth );
	ImGui::EndChild();
	if( timelineShown )
	{
		DrawTimeline( timelineHeight );
	}

	// keys while the panel has the keyboard
	if( focused && !ImGui::GetIO().WantTextInput )
	{
		const ImGuiIO& io = ImGui::GetIO();
		if( io.KeyCtrl && ImGui::IsKeyPressed( ImGuiKey_Z, false ) )
		{
			io.KeyShift ? Redo() : Undo();
		}
		else if( io.KeyCtrl && ImGui::IsKeyPressed( ImGuiKey_Y, false ) )
		{
			Redo();
		}
		else if( io.KeyCtrl && ImGui::IsKeyPressed( ImGuiKey_S, false ) )
		{
			Save();
		}
		else if( selected > 0 && doc.windows[selected].rectKnown )
		{
			// arrows nudge, Shift by 8
			const float step = io.KeyShift ? 8.0f : 1.0f;
			idVec4 r = doc.windows[selected].rect;
			bool moved = false;
			if( ImGui::IsKeyPressed( ImGuiKey_LeftArrow ) )
			{
				r.x -= step;
				moved = true;
			}
			if( ImGui::IsKeyPressed( ImGuiKey_RightArrow ) )
			{
				r.x += step;
				moved = true;
			}
			if( ImGui::IsKeyPressed( ImGuiKey_UpArrow ) )
			{
				r.y -= step;
				moved = true;
			}
			if( ImGui::IsKeyPressed( ImGuiKey_DownArrow ) )
			{
				r.y += step;
				moved = true;
			}
			if( moved )
			{
				Remember();
				SetRect( selected, r );
				Changed();
			}
		}
	}
	ImGui::End();
}

/*
===============================================================================

	Commands, for tests

===============================================================================
*/

// ` stands for " in a command's text
static idStr CommandText( const idCmdArgs& args, int from )
{
	idStr out;
	for( int i = from; i < args.Argc(); i++ )
	{
		if( i > from )
		{
			out += " ";
		}
		out += args.Argv( i );
	}
	out.Replace( "`", "\"" );
	return out;
}

static int WindowArg( const char* name )
{
	const int w = GuiDoc::FindWindow( doc, name );
	if( w < 0 )
	{
		common->Printf( "gui: no window %s\n", name );
	}
	return w;
}

static void EditorGui_f( const idCmdArgs& args )
{
	if( args.Argc() < 2 )
	{
		common->Printf( "usage: editorGui guis/<file>.gui\n" );
		return;
	}
	Open( args.Argv( 1 ) );
}

static void EditorGuiWindows_f( const idCmdArgs& args )
{
	for( int i = 0; i < doc.windows.Num(); i++ )
	{
		const GuiDoc::window_t& w = doc.windows[i];
		idStr indent;
		indent.Fill( ' ', w.depth * 2 );
		common->Printf( "gui window: %s%s %s %s, %d settings, %d events\n", indent.c_str(), w.kind.c_str(), w.name.c_str(),
						w.rectKnown ? va( "at %s", GuiDoc::RectText( w.absolute ).c_str() ) : "placed while it runs", w.settings.Num(), w.events.Num() );
	}
}

static void EditorGuiSet_f( const idCmdArgs& args )
{
	if( args.Argc() < 4 )
	{
		common->Printf( "usage: editorGuiSet <window> <key> <value>\n" );
		return;
	}
	const int w = WindowArg( args.Argv( 1 ) );
	if( w >= 0 && Edit( w, args.Argv( 2 ), CommandText( args, 3 ) ) )
	{
		const GuiDoc::setting_t* s = GuiDoc::FindSetting( doc.windows[w], args.Argv( 2 ) );
		common->Printf( "gui: %s %s = %s (line %d)\n", doc.windows[w].name.c_str(), args.Argv( 2 ), s != NULL ? s->value.c_str() : "?", s != NULL ? s->line : 0 );
	}
}

static void EditorGuiUnset_f( const idCmdArgs& args )
{
	const int w = args.Argc() > 2 ? WindowArg( args.Argv( 1 ) ) : -1;
	if( w >= 0 )
	{
		Remember();
		if( GuiDoc::RemoveSetting( doc, w, args.Argv( 2 ) ) )
		{
			Changed();
			common->Printf( "gui: %s no longer has %s\n", doc.windows[w].name.c_str(), args.Argv( 2 ) );
		}
	}
}

static void EditorGuiAdd_f( const idCmdArgs& args )
{
	if( args.Argc() < 3 )
	{
		common->Printf( "usage: editorGuiAdd <parent> <kind> [name]\n" );
		return;
	}
	const int parent = WindowArg( args.Argv( 1 ) );
	if( parent < 0 )
	{
		return;
	}
	const idStr name = GuiDoc::FreeName( doc, args.Argc() > 3 ? args.Argv( 3 ) : "Panel" );
	Remember();
	const int w = GuiDoc::AddWindow( doc, parent, args.Argv( 2 ), name, "40, 40, 160, 80" );
	if( w < 0 )
	{
		undoText.RemoveIndex( undoText.Num() - 1 );
		common->Printf( "gui: can't add a %s\n", args.Argv( 2 ) );
		return;
	}
	selected = w;
	Changed();
	common->Printf( "gui: added %s %s in %s\n", args.Argv( 2 ), name.c_str(), args.Argv( 1 ) );
}

static void EditorGuiRemove_f( const idCmdArgs& args )
{
	const int w = args.Argc() > 1 ? WindowArg( args.Argv( 1 ) ) : -1;
	if( w >= 0 )
	{
		Remember();
		if( GuiDoc::RemoveWindow( doc, w ) )
		{
			Changed();
			common->Printf( "gui: removed %s\n", args.Argv( 1 ) );
		}
	}
}

static void EditorGuiRename_f( const idCmdArgs& args )
{
	const int w = args.Argc() > 2 ? WindowArg( args.Argv( 1 ) ) : -1;
	if( w >= 0 )
	{
		Remember();
		if( GuiDoc::RenameWindow( doc, w, args.Argv( 2 ) ) )
		{
			Changed();
			common->Printf( "gui: %s is now %s\n", args.Argv( 1 ), args.Argv( 2 ) );
		}
		else
		{
			undoText.RemoveIndex( undoText.Num() - 1 );
			common->Printf( "gui: can't name it %s\n", args.Argv( 2 ) );
		}
	}
}

static void EditorGuiMove_f( const idCmdArgs& args )
{
	const int w = args.Argc() > 3 ? WindowArg( args.Argv( 1 ) ) : -1;
	if( w < 0 )
	{
		return;
	}
	if( !doc.windows[w].rectKnown )
	{
		common->Printf( "gui: %s is placed while it runs\n", args.Argv( 1 ) );
		return;
	}
	idVec4 r = doc.windows[w].rect;
	r.x += atof( args.Argv( 2 ) );
	r.y += atof( args.Argv( 3 ) );
	Remember();
	SetRect( w, r );
	Changed();
	common->Printf( "gui: %s at %s\n", args.Argv( 1 ), GuiDoc::RectText( doc.windows[w].rect ).c_str() );
}

static void EditorGuiUndo_f( const idCmdArgs& args )
{
	common->Printf( Undo() ? "gui: undone\n" : "gui: nothing to undo\n" );
}

static void EditorGuiSave_f( const idCmdArgs& args )
{
	Save( args.Argc() > 1 ? args.Argv( 1 ) : NULL );
}

static void EditorGuiText_f( const idCmdArgs& args )
{
	int number = 1;
	int from = 0;
	for( int i = 0; i <= doc.text.Length(); i++ )
	{
		if( i == doc.text.Length() || doc.text[i] == '\n' )
		{
			if( i == doc.text.Length() && from == i )
			{
				break;
			}
			idStr line = doc.text.Mid( from, i - from );
			line.StripTrailing( '\r' );
			common->Printf( "gui %d: %s\n", number++, line.c_str() );
			from = i + 1;
		}
	}
}

// editorGuiRoundTrip <file>: read and written back with nothing changed, is it the same file?
static void EditorGuiRoundTrip_f( const idCmdArgs& args )
{
	if( args.Argc() < 2 )
	{
		return;
	}
	void* buffer = NULL;
	const int length = fileSystem->ReadFile( args.Argv( 1 ), &buffer );
	if( length < 0 || buffer == NULL )
	{
		common->Printf( "gui: no %s\n", args.Argv( 1 ) );
		return;
	}
	idStr text;
	text.Append( ( const char* )buffer, length );
	fileSystem->FreeFile( buffer );
	GuiDoc::doc_t copy;
	const bool read = GuiDoc::Parse( copy, text );
	// a change made and taken back leaves it the same too
	if( copy.windows.Num() > 0 )
	{
		const GuiDoc::setting_t* rect = GuiDoc::FindSetting( copy.windows[0], "rect" );
		const idStr old = rect != NULL ? rect->value : "";
		GuiDoc::SetValue( copy, 0, "rect", "1, 2, 3, 4" );
		if( old.Length() > 0 )
		{
			GuiDoc::SetValue( copy, 0, "rect", old );
		}
		else
		{
			GuiDoc::RemoveSetting( copy, 0, "rect" );
		}
	}
	if( copy.text == text )
	{
		common->Printf( "gui: round trip exact for %s (%d windows%s)\n", args.Argv( 1 ), copy.windows.Num(), read ? "" : ", not all read" );
		return;
	}
	int at = 0;
	while( at < text.Length() && at < copy.text.Length() && text[at] == copy.text[at] )
	{
		at++;
	}
	common->Printf( "gui: round trip differs for %s at byte %d (line %d)\n", args.Argv( 1 ), at, GuiDoc::LineOf( copy, at ) );
}

// editorGuiPreview: whether the engine has drawn it, and whether the game reads the saved file
static void EditorGuiPreview_f( const idCmdArgs& args )
{
	common->Printf( "gui: preview drawn %s (%dx%d)\n", previewsDrawn > 0 ? "yes" : "no", previewWidth, previewHeight );
	if( open && uiManager != NULL )
	{
		idUserInterface* check = uiManager->Alloc();
		uiManager->ForgetFile( doc.path );
		const bool read = check->InitFromFile( doc.path, true, false );
		uiManager->DeAlloc( check );
		common->Printf( "gui: the game %s %s\n", read ? "reads" : "can't read", doc.path.c_str() );
	}
}

// editorGuiNew <kind> <name> [file|use]: hud, menu, screen, readable, pda; "use" makes a HUD the level's
// and puts anything else on a wall (at the middle of the view, or at x y z facing nx ny nz)
static void EditorGuiNew_f( const idCmdArgs& args )
{
	const GuiKit::kind_t kind = args.Argc() >= 3 ? GuiKit::KindFromName( args.Argv( 1 ) ) : GuiKit::KIND_NUM;
	if( kind == GuiKit::KIND_NUM )
	{
		common->Printf( "usage: editorGuiNew <hud|menu|screen|readable|pda> <name> [file|use [x y z nx ny nz]]\n" );
		return;
	}
	const bool use = args.Argc() >= 4 && idStr::Icmp( args.Argv( 3 ), "use" ) == 0;
	if( !New( kind, args.Argv( 2 ), 0 ) || !use )
	{
		return;
	}
	if( kind == GuiKit::KIND_HUD )
	{
		UseAsLevelHud();
	}
	else if( kind == GuiKit::KIND_PDA )
	{
		UseAsLevelPda();
	}
	else if( args.Argc() >= 10 )
	{
		const idVec3 point( atof( args.Argv( 4 ) ), atof( args.Argv( 5 ) ), atof( args.Argv( 6 ) ) );
		const idVec3 normal( atof( args.Argv( 7 ) ), atof( args.Argv( 8 ) ), atof( args.Argv( 9 ) ) );
		PutOnWall( &point, &normal );
	}
	else
	{
		PutOnWall();
	}
}

// editorGuiStamp <stamp> [x y] [parent]: text, picture, button, bar, list, slider, toggle, model
static void EditorGuiStamp_f( const idCmdArgs& args )
{
	const GuiKit::stamp_t stamp = args.Argc() >= 2 ? GuiKit::StampFromName( args.Argv( 1 ) ) : GuiKit::STAMP_NUM;
	if( stamp == GuiKit::STAMP_NUM || !open )
	{
		common->Printf( "usage: editorGuiStamp <text|picture|button|bar|list|slider|toggle|model> [x y] [parent]\n" );
		return;
	}
	const float x = args.Argc() >= 4 ? atof( args.Argv( 2 ) ) : 320.0f;
	const float y = args.Argc() >= 4 ? atof( args.Argv( 3 ) ) : 240.0f;
	const int parent = args.Argc() >= 5 ? WindowArg( args.Argv( 4 ) ) : -1;
	if( args.Argc() >= 5 && parent < 0 )
	{
		return;
	}
	const int made = Stamp( stamp, parent, x, y );
	if( made >= 0 )
	{
		common->Printf( "gui: %s at %s\n", doc.windows[made].name.c_str(), GuiDoc::RectText( doc.windows[made].absolute ).c_str() );
	}
}

// editorGuiDo <window> <level|show|hide|sound|function|script> [what]
static void EditorGuiDo_f( const idCmdArgs& args )
{
	const int w = args.Argc() >= 3 ? WindowArg( args.Argv( 1 ) ) : -1;
	if( w < 0 )
	{
		common->Printf( "usage: editorGuiDo <window> <level|show|hide|sound|animate|function|script> [what]\n" );
		return;
	}
	static const char* const kinds[GuiKit::GDO_NUM] = { "level", "show", "hide", "sound", "animate", "function", "script" };
	int kind = -1;
	for( int i = 0; i < GuiKit::GDO_NUM; i++ )
	{
		if( idStr::Icmp( args.Argv( 2 ), kinds[i] ) == 0 )
		{
			kind = i;
		}
	}
	if( kind < 0 )
	{
		common->Printf( "gui: no Do called %s\n", args.Argv( 2 ) );
		return;
	}
	if( !IsButton( w ) )
	{
		common->Printf( "gui: %s isn't a button\n", args.Argv( 1 ) );
		return;
	}
	const idStr what = CommandText( args, 3 );
	if( AddDo( w, ( GuiKit::doKind_t )kind, what ) )
	{
		common->Printf( "gui: %s does %s\n", args.Argv( 1 ), kinds[kind] );
	}
}

static void EditorGuiDoRemove_f( const idCmdArgs& args )
{
	const int w = args.Argc() >= 3 ? WindowArg( args.Argv( 1 ) ) : -1;
	if( w >= 0 && RemoveDo( w, atoi( args.Argv( 2 ) ) - 1 ) )
	{
		common->Printf( "gui: took Do %s off %s\n", args.Argv( 2 ), args.Argv( 1 ) );
	}
}

// editorGuiDos <window>: what pressing it does, the level's Dos included
static void EditorGuiDos_f( const idCmdArgs& args )
{
	const int w = args.Argc() >= 2 ? WindowArg( args.Argv( 1 ) ) : -1;
	if( w < 0 )
	{
		return;
	}
	idList<GuiKit::do_t> dos;
	ReadButtonDos( w, dos );
	common->Printf( "gui: %s %s, %d Dos\n", args.Argv( 1 ), IsButton( w ) ? "is a button" : "isn't a button", dos.Num() );
	for( int i = 0; i < dos.Num(); i++ )
	{
		common->Printf( "gui do %d: %s\n", i + 1, GuiKit::Sentence( dos[i] ).c_str() );
		idMapEntity* relay = dos[i].kind == GuiKit::GDO_LEVEL ? FindRelay( dos[i].arg ) : NULL;
		if( relay != NULL )
		{
			idList<Rules::do_t> levelDos;
			Rules::Read( relay, levelDos );
			common->Printf( "gui do %d: the level's %s (%s) does %d\n", i + 1, dos[i].arg.c_str(), relay->epairs.GetString( "classname" ), levelDos.Num() );
			for( int k = 0; k < levelDos.Num(); k++ )
			{
				common->Printf( "gui do %d: - %s\n", i + 1, Rules::Sentence( levelDos[k] ).c_str() );
			}
		}
	}
}

static void EditorGuiUseAsHud_f( const idCmdArgs& args )
{
	UseAsLevelHud();
}

// editorGuiClassic 0|1: a Daedalus GUI or classic
static void EditorGuiClassic_f( const idCmdArgs& args )
{
	if( args.Argc() < 2 )
	{
		common->Printf( "gui: %s is %s\n", doc.path.c_str(), IsDaedalusFile() ? "a Daedalus GUI" : "classic" );
		return;
	}
	SetClassic( atoi( args.Argv( 1 ) ) != 0 );
}

// editorGuiLayout [width/height]: the saved file's windows laid out at that shape (16:9 when not given)
static void EditorGuiLayout_f( const idCmdArgs& args )
{
	if( !open )
	{
		common->Printf( "gui: nothing is open\n" );
		return;
	}
	const float aspect = args.Argc() >= 2 ? ( float )atof( args.Argv( 1 ) ) : 16.0f / 9.0f;
	idUserInterface* gui = uiManager->Alloc();
	uiManager->ForgetFile( doc.path );
	if( gui->InitFromFile( doc.path, true, false ) )
	{
		gui->PrintLayout( aspect );
	}
	uiManager->DeAlloc( gui );
}

// editorGuiState <window> <hover|pressed|focused|disabled> <key> <value|none>
static void EditorGuiState_f( const idCmdArgs& args )
{
	const int window = args.Argc() > 4 ? WindowArg( args.Argv( 1 ) ) : -1;
	if( window < 0 )
	{
		common->Printf( "usage: editorGuiState <window> <hover|pressed|focused|disabled> <key> <value|none>\n" );
		return;
	}
	const idStr value = idStr::Icmp( args.Argv( 4 ), "none" ) == 0 ? idStr( "" ) : CommandText( args, 4 );
	if( !SetState( window, args.Argv( 2 ), args.Argv( 3 ), value ) )
	{
		common->Printf( "gui: %s can't have that state\n", args.Argv( 1 ) );
		return;
	}
	const int look = GuiDoc::FindLook( doc, window, args.Argv( 2 ) );
	common->Printf( "gui: %s when %s: %d settings\n", args.Argv( 1 ), args.Argv( 2 ), look >= 0 ? doc.looks[look].settings.Num() : 0 );
}

// editorGuiShowState <window> <hover|pressed|focused|disabled|normal>: what the canvas shows
static void EditorGuiShowState_f( const idCmdArgs& args )
{
	const int window = args.Argc() > 2 ? WindowArg( args.Argv( 1 ) ) : -1;
	if( window >= 0 )
	{
		ShowState( window, args.Argv( 2 ) );
		common->Printf( "gui: showing %s %s\n", args.Argv( 1 ), shownState.Length() ? shownState.c_str() : "normal" );
	}
}

// editorGuiPretend <name> <value|none>
static void EditorGuiPretend_f( const idCmdArgs& args )
{
	if( args.Argc() < 3 )
	{
		common->Printf( "usage: editorGuiPretend <name> <value|none>\n" );
		return;
	}
	idStr name = args.Argv( 1 );
	name.StripLeading( "gui::" );
	const idStr value = idStr::Icmp( args.Argv( 2 ), "none" ) == 0 ? idStr( "" ) : CommandText( args, 2 );
	if( !SetPretend( name, value ) )
	{
		common->Printf( "gui: can't pretend %s\n", name.c_str() );
		return;
	}
	common->Printf( value.Length() ? "gui: pretending %s is %s\n" : "gui: %s is as the game sets it%s\n", name.c_str(), value.c_str() );
}

static void EditorGuiValues_f( const idCmdArgs& args )
{
	idStrList names;
	GuiDoc::ReadValues( doc, names );
	for( int i = 0; i < names.Num(); i++ )
	{
		const gameValue_t* known = GameValue( names[i] );
		const idStr value = GuiDoc::PretendValue( doc, names[i] );
		common->Printf( "gui value %s (%s): %s\n", names[i].c_str(), known != NULL ? known->words : "the GUI's own", value.Length() ? va( "pretending %s", value.c_str() ) : "as the game sets it" );
	}
	common->Printf( "%d values\n", names.Num() );
}

// editorGuiBind <window> text <value> | fill <value> [outOf] [right|left|up|down] | shown <value> [on|above|below] [number]
// | fade <value> [outOf]
static void EditorGuiBind_f( const idCmdArgs& args )
{
	const int window = args.Argc() >= 4 ? WindowArg( args.Argv( 1 ) ) : -1;
	if( window < 0 )
	{
		common->Printf( "usage: editorGuiBind <window> text|fill|shown|fade <value> [...]\n" );
		return;
	}
	static const char* const kinds[] = { "", "text", "fill", "shown", "fade" };
	GuiDoc::bindKind_t kind = GuiDoc::BIND_NONE;
	for( int i = 1; i < 5; i++ )
	{
		if( idStr::Icmp( args.Argv( 2 ), kinds[i] ) == 0 )
		{
			kind = ( GuiDoc::bindKind_t )i;
		}
	}
	if( kind == GuiDoc::BIND_NONE )
	{
		common->Printf( "gui: bind as text, fill, shown or fade\n" );
		return;
	}
	GuiDoc::binding_t b = NewBinding( window, kind );
	idStr value = args.Argv( 3 );
	value.StripLeading( "gui::" );
	b.value = value;
	// an existing binding of the key keeps what isn't given
	idList<GuiDoc::binding_t> list;
	GuiDoc::Bindings( doc, window, list );
	for( int i = 0; i < list.Num(); i++ )
	{
		if( list[i].key.Icmp( b.key ) == 0 && list[i].kind == kind )
		{
			const idStr keep = b.value;
			b = list[i];
			b.value = keep;
		}
	}
	if( kind == GuiDoc::BIND_FILL || kind == GuiDoc::BIND_FADE )
	{
		if( args.Argc() > 4 )
		{
			idStr outOf = args.Argv( 4 );
			outOf.StripLeading( "gui::" );
			b.outOf = outOf;
		}
		for( int i = 0; kind == GuiDoc::BIND_FILL && i < 4 && args.Argc() > 5; i++ )
		{
			if( idStr::Icmp( args.Argv( 5 ), fillWayArgs[i] ) == 0 )
			{
				b.way = i;
			}
		}
	}
	if( kind == GuiDoc::BIND_SHOWN && args.Argc() > 4 )
	{
		int test = -1;
		for( int i = 0; i < 3; i++ )
		{
			if( idStr::Icmp( args.Argv( 4 ), shownTestArgs[i] ) == 0 )
			{
				test = i;
			}
		}
		if( test < 0 )
		{
			common->Printf( "gui: shown when a value is on, above or below\n" );
			return;
		}
		b.test = test;
		b.than = args.Argc() > 5 ? ( float )atof( args.Argv( 5 ) ) : b.than;
	}
	if( !Bind( window, b ) )
	{
		common->Printf( "gui: can't bind %s's %s to %s\n", args.Argv( 1 ), b.key.c_str(), b.value.c_str() );
		return;
	}
	GuiDoc::binding_t read;
	const GuiDoc::setting_t* s = GuiDoc::FindSetting( doc.windows[window], b.key );
	GuiDoc::ReadBinding( b.key, s != NULL ? s->value.c_str() : "", read );
	common->Printf( "gui: %s: %s\n", args.Argv( 1 ), BindWords( read ).c_str() );
}

// editorGuiUnbind <window> <key>
static void EditorGuiUnbind_f( const idCmdArgs& args )
{
	const int window = args.Argc() >= 3 ? WindowArg( args.Argv( 1 ) ) : -1;
	if( window < 0 )
	{
		common->Printf( "usage: editorGuiUnbind <window> <key>\n" );
		return;
	}
	if( !UnbindKey( window, args.Argv( 2 ) ) )
	{
		common->Printf( "gui: %s's %s follows nothing it can let go\n", args.Argv( 1 ), args.Argv( 2 ) );
		return;
	}
	const GuiDoc::setting_t* s = GuiDoc::FindSetting( doc.windows[window], args.Argv( 2 ) );
	common->Printf( "gui: %s's %s let go: %s\n", args.Argv( 1 ), args.Argv( 2 ), s != NULL ? s->value.c_str() : "(none)" );
}

// editorGuiBindings <window>: each key that follows the game, in words and as written
static void EditorGuiBindings_f( const idCmdArgs& args )
{
	const int window = args.Argc() >= 2 ? WindowArg( args.Argv( 1 ) ) : -1;
	if( window < 0 )
	{
		common->Printf( "usage: editorGuiBindings <window>\n" );
		return;
	}
	idList<GuiDoc::binding_t> list;
	GuiDoc::Bindings( doc, window, list );
	for( int i = 0; i < list.Num(); i++ )
	{
		common->Printf( "gui binding %s: %s | %s\n", list[i].key.c_str(), BindWords( list[i] ).c_str(), list[i].expression.c_str() );
	}
	common->Printf( "%d bindings\n", list.Num() );
}

// editorGuiAnim <name> [shown|told] [loop|once]: makes or changes an animation and opens it on the timeline
static void EditorGuiAnim_f( const idCmdArgs& args )
{
	if( !open || args.Argc() < 2 )
	{
		common->Printf( "usage: editorGuiAnim <name> [shown|told] [loop|once]\n" );
		return;
	}
	idList<GuiDoc::anim_t> anims;
	GuiDoc::Animations( doc, anims );
	const int i = GuiDoc::FindAnimation( anims, args.Argv( 1 ) );
	GuiDoc::anim_t a;
	if( i >= 0 )
	{
		a = anims[i];
	}
	a.name = args.Argv( 1 );
	for( int k = 2; k < args.Argc(); k++ )
	{
		for( int p = 0; p < 2; p++ )
		{
			if( idStr::Icmp( args.Argv( k ), playsArgs[p] ) == 0 )
			{
				a.plays = p;
			}
		}
		if( idStr::Icmp( args.Argv( k ), "loop" ) == 0 )
		{
			a.loops = true;
		}
		if( idStr::Icmp( args.Argv( k ), "once" ) == 0 )
		{
			a.loops = false;
		}
	}
	if( !WriteAnim( a, true ) )
	{
		common->Printf( "gui: can't make the animation %s\n", args.Argv( 1 ) );
		return;
	}
	animName = a.name;
	timelineShown = true;
	timelineView = Timeline::view_t();
	common->Printf( "gui: animation %s, plays %s%s\n", a.name.c_str(), playsWords[a.plays], a.loops ? ", loops" : "" );
}

// editorGuiKey <anim> <window> <key> <ms> <value...> [step|linear|in|out|inout]: a key (` for ")
static void EditorGuiKey_f( const idCmdArgs& args )
{
	GuiDoc::anim_t a;
	idList<GuiDoc::anim_t> anims;
	GuiDoc::Animations( doc, anims );
	const int i = args.Argc() >= 6 ? GuiDoc::FindAnimation( anims, args.Argv( 1 ) ) : -1;
	const int w = i >= 0 ? WindowArg( args.Argv( 2 ) ) : -1;
	if( w < 0 )
	{
		common->Printf( "usage: editorGuiKey <anim> <window> <key> <ms> <value...> [ease]\n" );
		return;
	}
	a = anims[i];
	int last = args.Argc();
	Timeline::ease_t ease = Timeline::EaseFromArg( args.Argv( last - 1 ) );
	if( ease != Timeline::EASE_NUM && last > 6 )
	{
		last--;
	}
	else
	{
		ease = Timeline::EASE_NUM;
	}
	idStr value;
	for( int k = 5; k < last; k++ )
	{
		value += k > 5 ? " " : "";
		value += args.Argv( k );
	}
	value.Replace( "`", "" );
	const int time = atoi( args.Argv( 4 ) );
	if( !PutAnimKey( a, w, args.Argv( 3 ), time, value ) )
	{
		common->Printf( "gui: %s's %s can't be animated\n", args.Argv( 2 ), args.Argv( 3 ) );
		return;
	}
	if( ease != Timeline::EASE_NUM )
	{
		for( int t = 0; t < a.tracks.Num(); t++ )
		{
			for( int k = 0; k < a.tracks[t].track.keys.Num(); k++ )
			{
				if( a.tracks[t].window.Icmp( args.Argv( 2 ) ) == 0 && a.tracks[t].key.Icmp( args.Argv( 3 ) ) == 0 && a.tracks[t].track.keys[k].time == time && k > 0 )
				{
					a.tracks[t].track.keys[k].ease = ease;
				}
			}
		}
	}
	if( !WriteAnim( a, true ) )
	{
		common->Printf( "gui: can't write the animation %s\n", args.Argv( 1 ) );
		return;
	}
	common->Printf( "gui: %s: %s's %s is %s at %d ms\n", args.Argv( 1 ), args.Argv( 2 ), args.Argv( 3 ), value.c_str(), time );
}

// editorGuiKeyRemove <anim> <window> <key> <ms>
static void EditorGuiKeyRemove_f( const idCmdArgs& args )
{
	idList<GuiDoc::anim_t> anims;
	GuiDoc::Animations( doc, anims );
	const int i = args.Argc() == 5 ? GuiDoc::FindAnimation( anims, args.Argv( 1 ) ) : -1;
	if( i < 0 )
	{
		common->Printf( "usage: editorGuiKeyRemove <anim> <window> <key> <ms>\n" );
		return;
	}
	GuiDoc::anim_t a = anims[i];
	for( int t = 0; t < a.tracks.Num(); t++ )
	{
		Timeline::track_t& track = a.tracks[t].track;
		for( int k = 0; k < track.keys.Num(); k++ )
		{
			if( a.tracks[t].window.Icmp( args.Argv( 2 ) ) == 0 && a.tracks[t].key.Icmp( args.Argv( 3 ) ) == 0 && track.keys[k].time == atoi( args.Argv( 4 ) ) )
			{
				track.keys.RemoveIndex( k );
				if( track.keys.Num() == 0 )
				{
					a.tracks.RemoveIndex( t );
				}
				else
				{
					track.keys[0].ease = Timeline::EASE_STEP;
				}
				WriteAnim( a, true );
				common->Printf( "gui: %s: the key at %s ms went\n", args.Argv( 1 ), args.Argv( 4 ) );
				return;
			}
		}
	}
	common->Printf( "gui: %s has no such key\n", args.Argv( 1 ) );
}

// editorGuiAnims: each animation, its tracks and keys
static void EditorGuiAnims_f( const idCmdArgs& args )
{
	idList<GuiDoc::anim_t> anims;
	GuiDoc::Animations( doc, anims );
	for( int i = 0; i < anims.Num(); i++ )
	{
		const GuiDoc::anim_t& a = anims[i];
		common->Printf( "gui animation %s: plays %s%s%s\n", a.name.c_str(), playsWords[a.plays], a.loops ? ", loops" : "", a.own ? ", has script of its own" : "" );
		for( int t = 0; t < a.tracks.Num(); t++ )
		{
			idStr keys;
			for( int k = 0; k < a.tracks[t].track.keys.Num(); k++ )
			{
				const Timeline::key_t& key = a.tracks[t].track.keys[k];
				keys += va( "%s%d: %s (%s)", k > 0 ? ", " : "", key.time, key.value.c_str(), k == 0 ? "start" : Timeline::EaseArg( key.ease ) );
			}
			common->Printf( "  %s %s: %s\n", a.tracks[t].window.c_str(), a.tracks[t].key.c_str(), keys.c_str() );
		}
	}
	common->Printf( "%d animations\n", anims.Num() );
}

// editorGuiAnimAt <anim> <ms>: the values at a time, as the canvas shows them
static void EditorGuiAnimAt_f( const idCmdArgs& args )
{
	idList<GuiDoc::anim_t> anims;
	GuiDoc::Animations( doc, anims );
	const int i = args.Argc() == 3 ? GuiDoc::FindAnimation( anims, args.Argv( 1 ) ) : -1;
	if( i < 0 )
	{
		common->Printf( "usage: editorGuiAnimAt <anim> <ms>\n" );
		return;
	}
	animName = anims[i].name;
	timelineShown = true;
	timelineView.playing = false;
	timelineView.playhead = atoi( args.Argv( 2 ) );
	for( int t = 0; t < anims[i].tracks.Num(); t++ )
	{
		common->Printf( "gui at %s ms: %s %s = %s\n", args.Argv( 2 ), anims[i].tracks[t].window.c_str(), anims[i].tracks[t].key.c_str(), Timeline::ValueAt( anims[i].tracks[t].track, timelineView.playhead ).c_str() );
	}
}

// editorGuiAnimPlay <anim>: plays it in the canvas from the start, as the game does
static void EditorGuiAnimPlay_f( const idCmdArgs& args )
{
	idList<GuiDoc::anim_t> anims;
	GuiDoc::Animations( doc, anims );
	const int i = args.Argc() == 2 ? GuiDoc::FindAnimation( anims, args.Argv( 1 ) ) : -1;
	if( i < 0 )
	{
		common->Printf( "usage: editorGuiAnimPlay <anim>\n" );
		return;
	}
	animName = anims[i].name;
	timelineShown = true;
	timelineView.playing = true;
	previewStart = Sys_Milliseconds();
	timelineView.playFrom = previewStart;
	timelineView.playhead = 0;
	common->Printf( "gui: playing %s\n", animName.c_str() );
}

// editorGuiAnimRemove <anim>
static void EditorGuiAnimRemove_f( const idCmdArgs& args )
{
	Remember();
	if( args.Argc() != 2 || !GuiDoc::RemoveAnimation( doc, args.Argv( 1 ) ) )
	{
		undoText.RemoveIndex( undoText.Num() - 1 );
		common->Printf( "gui: no animation %s\n", args.Argc() > 1 ? args.Argv( 1 ) : "" );
		return;
	}
	Changed();
	common->Printf( "gui: animation %s deleted\n", args.Argv( 1 ) );
}

// editorGuiRecord <0|1>: record changes as keys at the playhead
static void EditorGuiRecord_f( const idCmdArgs& args )
{
	recording = args.Argc() > 1 && atoi( args.Argv( 1 ) ) != 0;
	common->Printf( "gui: recording %s\n", recording ? "on" : "off" );
}


// editorGuiProblems: what would trouble a player in the open GUI
static void EditorGuiProblems_f( const idCmdArgs& args )
{
	if( !open )
	{
		common->Printf( "gui: nothing is open\n" );
		return;
	}
	issuesRevision = -1;
	UpdateIssues();
	for( int i = 0; i < issues.Num(); i++ )
	{
		common->Printf( "gui problem: %s %s: %s\n", Problems::SeverityName( issues[i].severity ), issues[i].code.c_str(), issues[i].text.c_str() );
	}
	common->Printf( "gui: %d problems\n", issues.Num() );
}

// editorGuiScreen [4:3|16:9|16:10|21:9|tv]: the screen the canvas shows the GUI on
static void EditorGuiScreen_f( const idCmdArgs& args )
{
	const int count = ( int )( sizeof( previewShapes ) / sizeof( previewShapes[0] ) );
	if( args.Argc() >= 2 )
	{
		// "16:9" comes as 16 : 9
		idStr word = args.Args( 1, -1 );
		word.Replace( " ", "" );
		int found = -1;
		for( int i = 0; i < count; i++ )
		{
			if( idStr::Icmp( word, previewShapes[i].word ) == 0 )
			{
				found = i;
			}
		}
		if( found < 0 )
		{
			common->Printf( "usage: editorGuiScreen [4:3|16:9|16:10|21:9|tv]\n" );
			return;
		}
		previewShape = found;
		Help::Event( va( "gui.screen:%s", previewShapes[found].word ) );
	}
	const previewShape_t& shape = previewShapes[previewShape];
	common->Printf( "gui screen: %s, %g x 480%s\n", shape.label, idMath::Rint( 480.0f * shape.aspect ), shape.safe > 0.0f ? va( ", %g%% kept clear at each side", shape.safe * 100.0f ) : "" );
}

// editorGuiScreenRect <window>: where the game puts it on the canvas's screen now
static void EditorGuiScreenRect_f( const idCmdArgs& args )
{
	const int window = args.Argc() == 2 && open ? GuiDoc::FindWindow( doc, args.Argv( 1 ) ) : -1;
	idVec4 r;
	if( window < 0 || !PreviewScreenRect( window, r ) )
	{
		common->Printf( "usage: editorGuiScreenRect <window> (with the GUI panel shown)\n" );
		return;
	}
	common->Printf( "gui screen rect %s at %s: %g, %g, %g, %g\n", args.Argv( 1 ), previewShapes[previewShape].word, r.x, r.y, r.z, r.w );
}

// editorGuiProbe <window> <key>: the value the game's own GUI code has for it now, in the canvas
static void EditorGuiProbe_f( const idCmdArgs& args )
{
	if( args.Argc() != 3 || PreviewDesktop() == NULL )
	{
		common->Printf( "usage: editorGuiProbe <window> <key> (with the GUI panel shown)\n" );
		return;
	}
	drawWin_t* dw = PreviewDesktop()->FindChildByName( args.Argv( 1 ) );
	idWinVar* var = dw == NULL ? NULL : dw->win != NULL ? dw->win->GetWinVarByName( args.Argv( 2 ) ) : dw->simp != NULL ? dw->simp->GetWinVarByName( args.Argv( 2 ) ) : NULL;
	common->Printf( "gui probe %s %s = %s\n", args.Argv( 1 ), args.Argv( 2 ), var != NULL ? var->c_str() : "(none)" );
}

static int StyleArg( const char* name )
{
	const int s = GuiDoc::FindStyle( doc, name );
	if( s < 0 )
	{
		common->Printf( "gui: no style %s\n", name );
	}
	return s;
}

static void PrintStyle( int style )
{
	if( style < 0 || style >= doc.styles.Num() )
	{
		return;
	}
	const GuiDoc::window_t& s = doc.styles[style];
	idStr keys;
	for( int i = 0; i < s.settings.Num(); i++ )
	{
		keys += va( "%s%s %s", i > 0 ? ", " : "", s.settings[i].key.c_str(), s.settings[i].value.c_str() );
	}
	common->Printf( "gui style %s: %d windows; %s\n", s.name.c_str(), GuiDoc::StyleUsers( doc, style ), keys.Length() ? keys.c_str() : "nothing yet" );
}

// editorGuiStyleNew <name> [window]
static void EditorGuiStyleNew_f( const idCmdArgs& args )
{
	if( args.Argc() < 2 )
	{
		common->Printf( "usage: editorGuiStyleNew <name> [window]\n" );
		return;
	}
	const int window = args.Argc() > 2 ? WindowArg( args.Argv( 2 ) ) : -1;
	if( args.Argc() > 2 && window < 0 )
	{
		return;
	}
	const int style = NewStyle( args.Argv( 1 ), window );
	if( style < 0 )
	{
		common->Printf( "gui: can't make the style %s\n", args.Argv( 1 ) );
		return;
	}
	PrintStyle( style );
}

static void EditorGuiStyle_f( const idCmdArgs& args )
{
	const int window = args.Argc() > 2 ? WindowArg( args.Argv( 1 ) ) : -1;
	if( window < 0 )
	{
		common->Printf( "usage: editorGuiStyle <window> <style|none>\n" );
		return;
	}
	if( !UseStyle( window, args.Argv( 2 ) ) )
	{
		common->Printf( "gui: %s can't use the style %s\n", args.Argv( 1 ), args.Argv( 2 ) );
		return;
	}
	const idStr name = GuiDoc::StyleNameOf( doc, window );
	common->Printf( "gui: %s's style is %s\n", args.Argv( 1 ), name.Length() ? name.c_str() : "none" );
}

static void EditorGuiStyleSet_f( const idCmdArgs& args )
{
	const int style = args.Argc() > 3 ? StyleArg( args.Argv( 1 ) ) : -1;
	if( style < 0 )
	{
		return;
	}
	if( !IsStyleKey( args.Argv( 2 ) ) )
	{
		common->Printf( "gui: a style holds looks, not %s\n", args.Argv( 2 ) );
		return;
	}
	Remember();
	GuiDoc::SetStyleValue( doc, style, args.Argv( 2 ), CommandText( args, 3 ) );
	Changed();
	PrintStyle( GuiDoc::FindStyle( doc, args.Argv( 1 ) ) );
}

static void EditorGuiStyleUnset_f( const idCmdArgs& args )
{
	const int style = args.Argc() > 2 ? StyleArg( args.Argv( 1 ) ) : -1;
	if( style >= 0 )
	{
		Remember();
		GuiDoc::RemoveStyleSetting( doc, style, args.Argv( 2 ) );
		Changed();
		PrintStyle( GuiDoc::FindStyle( doc, args.Argv( 1 ) ) );
	}
}

static void EditorGuiStyleDelete_f( const idCmdArgs& args )
{
	const int style = args.Argc() > 1 ? StyleArg( args.Argv( 1 ) ) : -1;
	if( style >= 0 )
	{
		Remember();
		GuiDoc::RemoveStyle( doc, style );
		Changed();
		common->Printf( "gui: the style %s is gone\n", args.Argv( 1 ) );
	}
}

static void EditorGuiStyleRename_f( const idCmdArgs& args )
{
	const int style = args.Argc() > 2 ? StyleArg( args.Argv( 1 ) ) : -1;
	if( style >= 0 )
	{
		Remember();
		const bool done = GuiDoc::RenameStyle( doc, style, args.Argv( 2 ) );
		Changed();
		common->Printf( done ? "gui: the style %s is now %s\n" : "gui: can't rename %s to %s\n", args.Argv( 1 ), args.Argv( 2 ) );
	}
}

static void EditorGuiStyles_f( const idCmdArgs& args )
{
	for( int i = 0; i < doc.styles.Num(); i++ )
	{
		PrintStyle( i );
	}
	common->Printf( "%d styles\n", doc.styles.Num() );
}

// editorGuiStyleUpdate <window>, editorGuiStyleClear <window>
static void EditorGuiStyleUpdate_f( const idCmdArgs& args )
{
	const int window = args.Argc() > 1 ? WindowArg( args.Argv( 1 ) ) : -1;
	if( window >= 0 )
	{
		const int style = GuiDoc::StyleOf( doc, window );
		const bool done = UpdateStyleFrom( window );
		common->Printf( done ? "gui: %s's looks went into its style\n" : "gui: %s has no looks of its own for a style\n", args.Argv( 1 ) );
		PrintStyle( style );
	}
}

static void EditorGuiStyleClear_f( const idCmdArgs& args )
{
	const int window = args.Argc() > 1 ? WindowArg( args.Argv( 1 ) ) : -1;
	if( window >= 0 )
	{
		common->Printf( "gui: %s gave up %d looks for its style's\n", args.Argv( 1 ), ClearOverrides( window ) );
	}
}

static void EditorGuiFont_f( const idCmdArgs& args )
{
	if( args.Argc() < 3 )
	{
		common->Printf( "usage: editorGuiFont <window> <font>\n" );
		return;
	}
	const int window = GuiDoc::FindWindow( doc, args.Argv( 1 ) );
	if( window < 0 || !SetFont( window, args.Argv( 2 ) ) )
	{
		common->Printf( "gui: %s can't have that font\n", args.Argv( 1 ) );
		return;
	}
	common->Printf( "gui: %s's font is %s\n", args.Argv( 1 ), WindowFont( window ).c_str() );
}

static void EditorGuiFonts_f( const idCmdArgs& args )
{
	idList<font_t> fonts;
	Fonts( fonts );
	for( int i = 0; i < fonts.Num(); i++ )
	{
		common->Printf( "font %s: %s%s\n", fonts[i].name.c_str(), fonts[i].label.c_str(), fonts[i].classic ? ", classic" : "" );
	}
	common->Printf( "%d fonts\n", fonts.Num() );
}

static void EditorImportFont_f( const idCmdArgs& args )
{
	if( args.Argc() < 2 )
	{
		common->Printf( "usage: editorImportFont <file.ttf|.otf>\n" );
		return;
	}
	idStr message;
	ImportFont( args.Args( 1, -1 ), message );
	common->Printf( "Editor: %s\n", message.c_str() );
}

// editorGuiArrange <window> <none|row|column|grid> [gap [padding [columns]]]
static void EditorGuiArrange_f( const idCmdArgs& args )
{
	if( args.Argc() < 3 )
	{
		common->Printf( "usage: editorGuiArrange <window> <none|row|column|grid> [gap [padding [columns]]]\n" );
		return;
	}
	const int window = GuiDoc::FindWindow( doc, args.Argv( 1 ) );
	if( window < 0 )
	{
		common->Printf( "gui: no window %s\n", args.Argv( 1 ) );
		return;
	}
	const int layout = idWindow::LayoutFromWord( args.Argv( 2 ) );
	bool ok = SetArrange( window, "layout", layout == idWindow::LAYOUT_NONE ? "" : va( "\"%s\"", idWindow::LayoutWord( layout ) ) );
	if( ok && layout != idWindow::LAYOUT_NONE )
	{
		if( args.Argc() > 3 )
		{
			ok = SetArrange( window, "gap", atof( args.Argv( 3 ) ) > 0.0f ? args.Argv( 3 ) : "" );
		}
		if( ok && args.Argc() > 4 )
		{
			ok = SetArrange( window, "padding", atof( args.Argv( 4 ) ) > 0.0f ? args.Argv( 4 ) : "" );
		}
		if( ok && args.Argc() > 5 )
		{
			ok = SetArrange( window, "columns", args.Argv( 5 ) );
		}
	}
	if( !ok )
	{
		common->Printf( "gui: %s can't arrange its children%s\n", args.Argv( 1 ), IsDaedalusFile() ? "" : " (a classic file: turn Classic off first)" );
		return;
	}
	common->Printf( "gui: %s arranges its children: %s\n", args.Argv( 1 ), idWindow::LayoutWord( layout ) );
}

// editorGuiOrder <window> <place>
static void EditorGuiOrder_f( const idCmdArgs& args )
{
	if( args.Argc() < 3 )
	{
		common->Printf( "usage: editorGuiOrder <window> <place, 1 first>\n" );
		return;
	}
	const int window = GuiDoc::FindWindow( doc, args.Argv( 1 ) );
	if( window <= 0 || !SetOrder( window, atoi( args.Argv( 2 ) ) - 1 ) )
	{
		common->Printf( "gui: %s can't move\n", args.Argv( 1 ) );
		return;
	}
	const int now = GuiDoc::FindWindow( doc, args.Argv( 1 ) );
	common->Printf( "gui: %s is number %d in %s\n", args.Argv( 1 ), doc.windows[doc.windows[now].parent].children.FindIndex( now ) + 1, doc.windows[doc.windows[now].parent].name.c_str() );
}

// editorGuiAnchor <window> <words...>|safe|unsafe
static void EditorGuiAnchor_f( const idCmdArgs& args )
{
	const int window = args.Argc() >= 3 ? GuiDoc::FindWindow( doc, args.Argv( 1 ) ) : -1;
	if( window <= 0 )
	{
		common->Printf( "usage: editorGuiAnchor <window> <left|right|hcenter|top|bottom|vcenter...|safe|unsafe>\n" );
		return;
	}
	if( idStr::Icmp( args.Argv( 2 ), "safe" ) == 0 || idStr::Icmp( args.Argv( 2 ), "unsafe" ) == 0 )
	{
		const bool safe = idStr::Icmp( args.Argv( 2 ), "safe" ) == 0;
		common->Printf( SetSafe( window, safe ) ? "gui: %s %s the safe area\n" : "gui: %s can't be changed (classic?)\n", args.Argv( 1 ), safe ? "stays inside" : "may leave" );
		return;
	}
	const int bits = idWindow::AnchorFromWords( args.Args( 2 ) );
	if( SetAnchor( window, bits ) )
	{
		common->Printf( "gui: %s follows %s\n", args.Argv( 1 ), bits ? idWindow::AnchorWords( bits ).c_str() : "left top" );
	}
	else
	{
		common->Printf( "gui: %s can't have an anchor (classic?)\n", args.Argv( 1 ) );
	}
}

static void EditorGuiPlace_f( const idCmdArgs& args )
{
	if( args.Argc() >= 7 )
	{
		const idVec3 point( atof( args.Argv( 1 ) ), atof( args.Argv( 2 ) ), atof( args.Argv( 3 ) ) );
		const idVec3 normal( atof( args.Argv( 4 ) ), atof( args.Argv( 5 ) ), atof( args.Argv( 6 ) ) );
		PutOnWall( &point, &normal );
	}
	else
	{
		PutOnWall();
	}
}

static void EditorGuiSelect_f( const idCmdArgs& args )
{
	const int w = args.Argc() > 1 ? WindowArg( args.Argv( 1 ) ) : -1;
	if( w >= 0 )
	{
		selected = w;
		common->Printf( "gui: picked %s\n", doc.windows[w].name.c_str() );
	}
}

void RegisterCommands()
{
	static bool registered = false;
	if( registered )
	{
		return;
	}
	registered = true;
	cmdSystem->AddCommand( "editorGui", EditorGui_f, CMD_FL_SYSTEM, "opens a .gui in the GUI panel" );
	cmdSystem->AddCommand( "editorGuiWindows", EditorGuiWindows_f, CMD_FL_SYSTEM, "lists the open GUI's windows" );
	cmdSystem->AddCommand( "editorGuiSelect", EditorGuiSelect_f, CMD_FL_SYSTEM, "picks a window in the open GUI" );
	cmdSystem->AddCommand( "editorGuiSet", EditorGuiSet_f, CMD_FL_SYSTEM, "sets a window's setting: window key value (` for \")" );
	cmdSystem->AddCommand( "editorGuiUnset", EditorGuiUnset_f, CMD_FL_SYSTEM, "takes a setting off a window" );
	cmdSystem->AddCommand( "editorGuiAdd", EditorGuiAdd_f, CMD_FL_SYSTEM, "adds a window: parent kind [name]" );
	cmdSystem->AddCommand( "editorGuiRemove", EditorGuiRemove_f, CMD_FL_SYSTEM, "removes a window" );
	cmdSystem->AddCommand( "editorGuiRename", EditorGuiRename_f, CMD_FL_SYSTEM, "renames a window" );
	cmdSystem->AddCommand( "editorGuiMove", EditorGuiMove_f, CMD_FL_SYSTEM, "moves a window: window dx dy" );
	cmdSystem->AddCommand( "editorGuiUndo", EditorGuiUndo_f, CMD_FL_SYSTEM, "undoes the last change to the open GUI" );
	cmdSystem->AddCommand( "editorGuiSave", EditorGuiSave_f, CMD_FL_SYSTEM, "saves the open GUI [as a file]" );
	cmdSystem->AddCommand( "editorGuiText", EditorGuiText_f, CMD_FL_SYSTEM, "prints the open GUI's text" );
	cmdSystem->AddCommand( "editorGuiRoundTrip", EditorGuiRoundTrip_f, CMD_FL_SYSTEM, "checks a .gui reads and writes back unchanged" );
	cmdSystem->AddCommand( "editorGuiPreview", EditorGuiPreview_f, CMD_FL_SYSTEM, "says whether the GUI was drawn and the game reads it" );
	cmdSystem->AddCommand( "editorGuiNew", EditorGuiNew_f, CMD_FL_SYSTEM, "makes a GUI from a kind: editorGuiNew <hud|menu|screen|readable|pda> <name> [file|use [x y z nx ny nz]]" );
	cmdSystem->AddCommand( "editorGuiStamp", EditorGuiStamp_f, CMD_FL_SYSTEM, "stamps a widget into the open GUI: editorGuiStamp <kind> [x y] [parent]" );
	cmdSystem->AddCommand( "editorGuiDo", EditorGuiDo_f, CMD_FL_SYSTEM, "adds what a button does: editorGuiDo <window> <level|show|hide|sound|function|script> [what]" );
	cmdSystem->AddCommand( "editorGuiDoRemove", EditorGuiDoRemove_f, CMD_FL_SYSTEM, "takes a button's Do away: editorGuiDoRemove <window> <number>" );
	cmdSystem->AddCommand( "editorGuiDos", EditorGuiDos_f, CMD_FL_SYSTEM, "lists what a button does" );
	cmdSystem->AddCommand( "editorGuiUseAsHud", EditorGuiUseAsHud_f, CMD_FL_SYSTEM, "makes the open GUI the level's HUD" );
	cmdSystem->AddCommand( "editorGuiLayout", EditorGuiLayout_f, CMD_FL_SYSTEM, "editorGuiLayout [width/height]: prints the saved GUI's windows laid out at that shape" );
	cmdSystem->AddCommand( "editorGuiClassic", EditorGuiClassic_f, CMD_FL_SYSTEM, "editorGuiClassic [0|1]: a Daedalus GUI or classic" );
	cmdSystem->AddCommand( "editorGuiState", EditorGuiState_f, CMD_FL_SYSTEM, "editorGuiState <window> <hover|pressed|focused|disabled> <key> <value|none>: its look in a state" );
	cmdSystem->AddCommand( "editorGuiShowState", EditorGuiShowState_f, CMD_FL_SYSTEM, "editorGuiShowState <window> <state|normal>: the canvas shows it in that state" );
	cmdSystem->AddCommand( "editorGuiPretend", EditorGuiPretend_f, CMD_FL_SYSTEM, "editorGuiPretend <name> <value|none>: a game value the preview pretends" );
	cmdSystem->AddCommand( "editorGuiValues", EditorGuiValues_f, CMD_FL_SYSTEM, "lists the game values the open GUI reads, and what's pretended" );
	cmdSystem->AddCommand( "editorGuiAnim", EditorGuiAnim_f, CMD_FL_SYSTEM, "editorGuiAnim <name> [shown|told] [loop|once]: makes or changes an animation" );
	cmdSystem->AddCommand( "editorGuiKey", EditorGuiKey_f, CMD_FL_SYSTEM, "editorGuiKey <anim> <window> <key> <ms> <value...> [step|linear|in|out|inout]: a key" );
	cmdSystem->AddCommand( "editorGuiKeyRemove", EditorGuiKeyRemove_f, CMD_FL_SYSTEM, "editorGuiKeyRemove <anim> <window> <key> <ms>" );
	cmdSystem->AddCommand( "editorGuiAnims", EditorGuiAnims_f, CMD_FL_SYSTEM, "lists the open GUI's animations and their keys" );
	cmdSystem->AddCommand( "editorGuiAnimAt", EditorGuiAnimAt_f, CMD_FL_SYSTEM, "editorGuiAnimAt <anim> <ms>: the canvas shows the animation at that time" );
	cmdSystem->AddCommand( "editorGuiAnimPlay", EditorGuiAnimPlay_f, CMD_FL_SYSTEM, "editorGuiAnimPlay <anim>: plays it in the canvas" );
	cmdSystem->AddCommand( "editorGuiAnimRemove", EditorGuiAnimRemove_f, CMD_FL_SYSTEM, "editorGuiAnimRemove <anim>" );
	cmdSystem->AddCommand( "editorGuiRecord", EditorGuiRecord_f, CMD_FL_SYSTEM, "editorGuiRecord <0|1>: changes become keys at the playhead" );
	cmdSystem->AddCommand( "editorGuiWidgetMake", EditorGuiWidgetMake_f, CMD_FL_SYSTEM, "editorGuiWidgetMake <window> <name>: a widget of your own from a window" );
	cmdSystem->AddCommand( "editorGuiWidgetStamp", EditorGuiWidgetStamp_f, CMD_FL_SYSTEM, "editorGuiWidgetStamp <name> [x y] [parent]: a copy of your widget" );
	cmdSystem->AddCommand( "editorGuiWidgets", EditorGuiWidgets_f, CMD_FL_SYSTEM, "editorGuiWidgets: the project's widgets, and the copies in the open GUI" );
	cmdSystem->AddCommand( "editorGuiWidgetSync", EditorGuiWidgetSync_f, CMD_FL_SYSTEM, "editorGuiWidgetSync: every copy made again from its widget" );
	cmdSystem->AddCommand( "editorGuiWidgetRevert", EditorGuiWidgetRevert_f, CMD_FL_SYSTEM, "editorGuiWidgetRevert <copy> <entry>: as the widget again" );
	cmdSystem->AddCommand( "editorGuiWidgetUnlink", EditorGuiWidgetUnlink_f, CMD_FL_SYSTEM, "editorGuiWidgetUnlink <copy>: no longer follows its widget" );
	cmdSystem->AddCommand( "editorGuiCode", EditorGuiCode_f, CMD_FL_SYSTEM, "editorGuiCode [show|hide]: the code view beside the canvas" );
	cmdSystem->AddCommand( "editorGuiCodeLine", EditorGuiCodeLine_f, CMD_FL_SYSTEM, "editorGuiCodeLine <line>: picks the window on that line" );
	cmdSystem->AddCommand( "editorGuiCodeLineSet", EditorGuiCodeLineSet_f, CMD_FL_SYSTEM, "editorGuiCodeLineSet <line> <text>: a line changed, read again (` for \")" );
	cmdSystem->AddCommand( "editorGuiBreak", EditorGuiBreak_f, CMD_FL_SYSTEM, "editorGuiBreak <window> <event>: a breakpoint on a GUI event, on or off" );
	cmdSystem->AddCommand( "editorGuiBreaks", EditorGuiBreaks_f, CMD_FL_SYSTEM, "editorGuiBreaks: the GUI breakpoints, and what the game stopped on" );
	cmdSystem->AddCommand( "editorGuiCarryOn", EditorGuiCarryOn_f, CMD_FL_SYSTEM, "editorGuiCarryOn: Play goes on after a GUI breakpoint" );
	cmdSystem->AddCommand( "editorGuiEventSet", EditorGuiEventSet_f, CMD_FL_SYSTEM, "editorGuiEventSet <window> <event> [statement | ...]: writes a window's event" );
	cmdSystem->AddCommand( "editorGuiProblems", EditorGuiProblems_f, CMD_FL_SYSTEM, "editorGuiProblems: what would trouble a player in the open GUI" );
	cmdSystem->AddCommand( "editorGuiScreen", EditorGuiScreen_f, CMD_FL_SYSTEM, "editorGuiScreen [4:3|16:9|16:10|21:9|tv]: the screen the canvas shows the GUI on" );
	cmdSystem->AddCommand( "editorGuiScreenRect", EditorGuiScreenRect_f, CMD_FL_SYSTEM, "editorGuiScreenRect <window>: where the game puts it on that screen" );
	cmdSystem->AddCommand( "editorGuiPad", EditorGuiPad_f, CMD_FL_SYSTEM, "editorGuiPad [show|hide]: where the gamepad goes from each button, and where it starts" );
	cmdSystem->AddCommand( "editorGuiPadSet", EditorGuiPadSet_f, CMD_FL_SYSTEM, "editorGuiPadSet <window> <up|down|left|right|first> <window|nearest>" );
	cmdSystem->AddCommand( "editorGuiPadPress", EditorGuiPadPress_f, CMD_FL_SYSTEM, "editorGuiPadPress <up|down|left|right|a|b|enter>: pressed on the canvas's GUI" );
	cmdSystem->AddCommand( "editorGuiProbe", EditorGuiProbe_f, CMD_FL_SYSTEM, "editorGuiProbe <window> <key>: the canvas GUI's value now" );
	cmdSystem->AddCommand( "editorGuiBind", EditorGuiBind_f, CMD_FL_SYSTEM, "editorGuiBind <window> text|fill|shown|fade <value> [...]: a key follows a game value" );
	cmdSystem->AddCommand( "editorGuiUnbind", EditorGuiUnbind_f, CMD_FL_SYSTEM, "editorGuiUnbind <window> <key>: the key stops following the game" );
	cmdSystem->AddCommand( "editorGuiBindings", EditorGuiBindings_f, CMD_FL_SYSTEM, "editorGuiBindings <window>: the keys that follow game values" );
	cmdSystem->AddCommand( "editorGuiStyleNew", EditorGuiStyleNew_f, CMD_FL_SYSTEM, "editorGuiStyleNew <name> [window]: a style, with the window's looks (which then uses it)" );
	cmdSystem->AddCommand( "editorGuiStyle", EditorGuiStyle_f, CMD_FL_SYSTEM, "editorGuiStyle <window> <style|none>: the style a window uses" );
	cmdSystem->AddCommand( "editorGuiStyleSet", EditorGuiStyleSet_f, CMD_FL_SYSTEM, "editorGuiStyleSet <style> <key> <value>" );
	cmdSystem->AddCommand( "editorGuiStyleUnset", EditorGuiStyleUnset_f, CMD_FL_SYSTEM, "editorGuiStyleUnset <style> <key>" );
	cmdSystem->AddCommand( "editorGuiStyleDelete", EditorGuiStyleDelete_f, CMD_FL_SYSTEM, "editorGuiStyleDelete <style>" );
	cmdSystem->AddCommand( "editorGuiStyleRename", EditorGuiStyleRename_f, CMD_FL_SYSTEM, "editorGuiStyleRename <style> <new name>" );
	cmdSystem->AddCommand( "editorGuiStyles", EditorGuiStyles_f, CMD_FL_SYSTEM, "lists the open GUI's styles" );
	cmdSystem->AddCommand( "editorGuiStyleUpdate", EditorGuiStyleUpdate_f, CMD_FL_SYSTEM, "editorGuiStyleUpdate <window>: its own looks go into its style" );
	cmdSystem->AddCommand( "editorGuiStyleClear", EditorGuiStyleClear_f, CMD_FL_SYSTEM, "editorGuiStyleClear <window>: takes away its own looks its style has" );
	cmdSystem->AddCommand( "editorGuiFont", EditorGuiFont_f, CMD_FL_SYSTEM, "editorGuiFont <window> <font>: its font (inter, one brought in, an, bank, micro)" );
	cmdSystem->AddCommand( "editorGuiFonts", EditorGuiFonts_f, CMD_FL_SYSTEM, "lists the fonts a GUI window can use" );
	cmdSystem->AddCommand( "editorImportFont", EditorImportFont_f, CMD_FL_SYSTEM, "editorImportFont <file.ttf|.otf>: brings a font into the project" );
	cmdSystem->AddCommand( "editorGuiArrange", EditorGuiArrange_f, CMD_FL_SYSTEM, "editorGuiArrange <window> <none|row|column|grid> [gap [padding [columns]]]: arranges its children" );
	cmdSystem->AddCommand( "editorGuiOrder", EditorGuiOrder_f, CMD_FL_SYSTEM, "editorGuiOrder <window> <place>: moves a window among its parent's children (1 first)" );
	cmdSystem->AddCommand( "editorGuiAnchor", EditorGuiAnchor_f, CMD_FL_SYSTEM, "editorGuiAnchor <window> <left right hcenter top bottom vcenter|safe|unsafe>" );
	cmdSystem->AddCommand( "editorGuiPlace", EditorGuiPlace_f, CMD_FL_SYSTEM, "puts the open GUI on a wall, on a Screen: editorGuiPlace [x y z nx ny nz]" );
}

}
}

#endif
