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
#include "EditorTheme.h"
#include "EditorIcons.h"
#include "../../../ui/UserInterface.h"

namespace DaedalusEditor
{
namespace Gui
{

static const char* const PREVIEW_FILE	= "guis/_daedalus_preview.gui";
static const char* const PREVIEW_IMAGE	= "_daedalusGuiPreview";

static GuiDoc::doc_t	doc;
static bool				open = false;
static idStr			savedText;			// as it was on disk
static int				selected = -1;
static bool				focused = false;
static int				revision = 0;		// goes up with every change

// undo: whole-text snapshots
static idStrList		undoText;
static idStrList		redoText;

// the engine's own drawing of the GUI
static idUserInterface*	preview = NULL;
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
	DRAG_RESIZE
};
static drag_t			dragging = DRAG_NONE;
static int				dragCorner = 0;		// 0 top-left .. 3 bottom-left
static idVec4			dragFrom;
static ImVec2			dragMouse;
static bool				snap = true;

// the open dialog
static idStrList		guiFiles;
static int				guiFilesMs = -100000;
static char				filter[64] = {};
static char				newKey[64] = {};
static char				newValue[256] = {};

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
}

bool IsDirty()
{
	return open && doc.text != savedText;
}

bool HasFocus()
{
	return focused;
}

static void Changed()
{
	revision++;
	if( selected >= doc.windows.Num() )
	{
		selected = doc.windows.Num() - 1;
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
	Changed();
	if( ok )
	{
		common->Printf( "gui: opened %s (%d windows)\n", doc.path.c_str(), doc.windows.Num() );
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
	return true;
}

static bool Edit( int window, const char* key, const char* value )
{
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
	return GuiDoc::SetValue( doc, window, "rect", GuiDoc::RectText( rect ) );
}

/*
===============================================================================

	The engine's drawing

===============================================================================
*/

void RenderOffscreen()
{
	const bool wanted = previewWanted;
	previewWanted = false;
	if( !wanted || !open || uiManager == NULL )
	{
		return;
	}
	// the text as it stands, read by the game's own GUI code (at most ten times a second)
	const int now = Sys_Milliseconds();
	if( previewRevision != revision && now - previewWritten > 100 )
	{
		idFile* f = fileSystem->OpenFileWrite( PREVIEW_FILE, "fs_savepath" );
		if( f != NULL )
		{
			f->Write( doc.text.c_str(), doc.text.Length() );
			fileSystem->CloseFile( f );
			if( preview == NULL )
			{
				preview = uiManager->Alloc();
			}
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
	// drawn into a corner of the frame, copied out, and cleared before the frame draws there
	previewWidth = Min( 1024, renderSystem->GetWidth() );
	previewHeight = Min( previewWidth * 3 / 4, renderSystem->GetHeight() );
	previewWidth = previewHeight * 4 / 3;
	renderSystem->CropRenderSize( previewWidth, previewHeight );
	preview->Redraw( now - previewStart );
	renderSystem->CaptureRenderToImage( PREVIEW_IMAGE, true );
	renderSystem->UnCrop();
	previewDrawn = true;
	previewsDrawn++;
	if( previewMaterial == NULL )
	{
		previewMaterial = declManager->FindMaterial( PREVIEW_IMAGE );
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

static void DrawToolbar()
{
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
	if( ImGui::Button( ICON_SAVE "  Save" ) )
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
	ImGui::SameLine();
	ImGui::TextDisabled( "%s%s", doc.path.c_str(), IsDirty() ? "  (not saved)" : "" );
	if( doc.error.Length() > 0 )
	{
		ImGui::PushStyleColor( ImGuiCol_Text, ImVec4( 0.95f, 0.45f, 0.4f, 1.0f ) );
		ImGui::TextWrapped( ICON_ERROR "  Line %d can't be read: %s. What comes after it isn't shown.", doc.errorLine, doc.error.c_str() );
		ImGui::PopStyleColor();
	}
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
	const bool nodeOpen = ImGui::TreeNodeEx( va( "%s##w%d", w.name.c_str(), index ), flags );
	if( hidden )
	{
		ImGui::PopStyleColor();
	}
	if( ImGui::IsItemClicked() )
	{
		selected = index;
	}
	if( ImGui::IsItemHovered() )
	{
		ImGui::SetTooltip( "%s, line %d%s", w.kind.c_str(), w.line, hidden ? "\nHidden until something shows it" : "" );
	}
	if( nodeOpen )
	{
		for( int c = 0; c < w.children.Num(); c++ )
		{
			DrawTreeNode( w.children[c] );
		}
		ImGui::TreePop();
	}
}

static void DrawTree( float width )
{
	ImGui::BeginChild( "##guitree", ImVec2( width, 0 ), true );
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

static void DrawCanvas( const ImVec2& size )
{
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
		if( !ImGui::IsMouseDown( ImGuiMouseButton_Left ) )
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

static void DrawSettings( float width )
{
	ImGui::BeginChild( "##guisettings", ImVec2( width, 0 ), true );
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
	DrawToolbar();
	if( !open )
	{
		ImGui::Spacing();
		ImGui::TextWrapped( "Open a GUI to see it as the game draws it: a HUD, a menu, or a screen in the world." );
		ImGui::End();
		return;
	}
	ImGui::Separator();
	const float width = ImGui::GetContentRegionAvail().x;
	const float treeWidth = Max( 150.0f, width * 0.18f );
	const float settingsWidth = Max( 240.0f, width * 0.26f );
	DrawTree( treeWidth );
	ImGui::SameLine();
	DrawCanvas( ImVec2( Max( 100.0f, width - treeWidth - settingsWidth - ImGui::GetStyle().ItemSpacing.x * 2.0f ), 0 ) );
	ImGui::SameLine();
	DrawSettings( settingsWidth );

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
		const bool read = check->InitFromFile( doc.path, true, false );
		uiManager->DeAlloc( check );
		common->Printf( "gui: the game %s %s\n", read ? "reads" : "can't read", doc.path.c_str() );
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
}

}
}

#endif
