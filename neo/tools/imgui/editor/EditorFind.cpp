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

#include "../../../libs/imgui/imgui.h"
#include "../../../libs/imgui/imgui_internal.h"
#include "EditorIcons.h"
#include "EditorTheme.h"
#include "EditorFind.h"

namespace DaedalusEditor
{
namespace Find
{
static const int		MAX_SHOWN = 60;
static const int		MAX_RECENT = 6;

struct hit_t
{
	int					item = 0;
	int					score = 0;
};

static source_t			source = NULL;
static void				( *sayStatus )( const char* text ) = NULL;
static idList<item_t>	items;
static idList<hit_t>	hits;
static idStrList		recent;			// "<kind>|<label>", newest first
static char				typed[128] = {};
static bool				openRequest = false;
static int				chosen = 0;

class idSort_Hit : public idSort_Quick< hit_t, idSort_Hit >
{
public:
	int Compare( const hit_t& a, const hit_t& b ) const
	{
		if( a.score != b.score )
		{
			return b.score - a.score;
		}
		const int byLength = items[a.item].label.Length() - items[b.item].label.Length();
		return byLength != 0 ? byLength : items[a.item].label.Icmp( items[b.item].label );
	}
};

// where a word is in a text: 3 the text starts with it, 2 a word in it does, 1 inside a word, 0 not there
static int Where( const char* text, const char* word )
{
	const int length = idStr::Length( word );
	int best = 0;
	for( int from = 0;; )
	{
		const int at = idStr::FindText( text, word, false, from );
		if( at < 0 )
		{
			return best;
		}
		if( at == 0 )
		{
			return 3;
		}
		const char before = text[at - 1];
		if( !idStr::CharIsAlpha( before ) && !idStr::CharIsNumeric( before ) )
		{
			return 2;
		}
		best = 1;
		from = at + length;
	}
}

// how well one typed word fits an item; 0 when it doesn't
static int ScoreWord( const item_t& item, const char* word )
{
	static const int inLabel[4] = { 0, 40, 80, 100 };
	static const int inWords[4] = { 0, 12, 60, 60 };
	int score = inLabel[ Where( item.label, word ) ];
	score = Max( score, inWords[ Where( item.words, word ) ] );
	if( score == 0 && idStr::Length( word ) >= 3 && Where( item.text, word ) >= 2 )
	{
		score = 8;
	}
	return score;
}

// the words that say what's wanted: "how do I make a door?" is "make door"
static void Split( const char* text, idStrList& words )
{
	static const char* const filler[] = { "how", "do", "does", "i", "a", "an", "the", "to", "my", "can", "is", "where", "what", "of", "in", "for", "on", "with", "you", "want", "need", "make", "add", "create", "put" };
	idStrList all;
	idStr word;
	for( const char* c = text;; c++ )
	{
		// other languages' letters are above 127: part of a word
		const bool letter = *c != '\0' && ( idStr::CharIsAlpha( *c ) || idStr::CharIsNumeric( *c ) || *c == '_' || *c == '/' || ( unsigned char )*c > 127 );
		if( letter )
		{
			word += *c;
			continue;
		}
		if( word.Length() > 0 )
		{
			// "doors" finds Door
			if( word.Length() > 3 && idStr::ToLower( word[word.Length() - 1] ) == 's' && idStr::ToLower( word[word.Length() - 2] ) != 's' )
			{
				word.CapLength( word.Length() - 1 );
			}
			all.Append( word );
			word.Clear();
		}
		if( *c == '\0' )
		{
			break;
		}
	}
	for( int i = 0; i < all.Num(); i++ )
	{
		bool skip = false;
		for( int f = 0; f < ( int )( sizeof( filler ) / sizeof( filler[0] ) ); f++ )
		{
			skip |= all[i].Icmp( filler[f] ) == 0;
		}
		if( !skip )
		{
			words.Append( all[i] );
		}
	}
	if( words.Num() == 0 )
	{
		words = all;		// only small words: they're what's looked for
	}
}

static idStr RecentKey( const item_t& item )
{
	return va( "%s|%s", item.kind, item.label.c_str() );
}

static void Search( const char* text )
{
	hits.Clear();
	idStrList words;
	Split( text, words );
	if( words.Num() == 0 )
	{
		// nothing typed: what was picked last, then a few things to start with
		for( int r = 0; r < recent.Num(); r++ )
		{
			for( int i = 0; i < items.Num(); i++ )
			{
				if( recent[r].Icmp( RecentKey( items[i] ) ) == 0 )
				{
					hit_t& hit = hits.Alloc();
					hit.item = i;
					hit.score = 1000 - r;
					break;
				}
			}
		}
		for( int i = 0; i < items.Num(); i++ )
		{
			if( items[i].starter && recent.FindIndex( RecentKey( items[i] ) ) < 0 )
			{
				hit_t& hit = hits.Alloc();
				hit.item = i;
				hit.score = items[i].weight;
			}
		}
	}
	idStr said;
	for( int w = 0; w < words.Num(); w++ )
	{
		said += w > 0 ? " " : "";
		said += words[w];
	}
	// everything with all the words; failing that, with any of them
	for( int pass = 0; pass < 2 && words.Num() > 0 && hits.Num() == 0; pass++ )
	{
		for( int i = 0; i < items.Num(); i++ )
		{
			int score = 0;
			bool all = true;
			for( int w = 0; w < words.Num(); w++ )
			{
				const int s = ScoreWord( items[i], words[w] );
				all &= s > 0;
				score += s;
			}
			if( score == 0 || ( pass == 0 && !all ) )
			{
				continue;
			}
			hit_t& hit = hits.Alloc();
			hit.item = i;
			hit.score = score * 4 / words.Num() + items[i].weight + ( items[i].label.Icmp( said ) == 0 ? 200 : 0 );
		}
	}
	hits.SortWithTemplate( idSort_Hit() );
}

static void Collect()
{
	items.Clear();
	if( source != NULL )
	{
		source( items );
	}
}

static bool Run( int hit )
{
	if( hit < 0 || hit >= hits.Num() )
	{
		return false;
	}
	const item_t item = items[ hits[hit].item ];		// what it does may ask for the list again
	if( item.cant != NULL )
	{
		sayStatus( item.cant );
		return false;
	}
	const idStr key = RecentKey( item );
	recent.Remove( key );
	recent.Insert( key, 0 );
	if( recent.Num() > MAX_RECENT )
	{
		recent.SetNum( MAX_RECENT );
	}
	item.run( item.arg );
	return true;
}

void Open()
{
	openRequest = true;
}

void Draw()
{
	const float scale = UI::Scale();
	const char* const POPUP = "##find_anything";
	bool fresh = false;
	if( openRequest )
	{
		openRequest = false;
		if( !ImGui::IsPopupOpen( "", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel ) )
		{
			typed[0] = '\0';
			chosen = 0;
			Collect();
			Search( "" );
			ImGui::OpenPopup( POPUP );
			fresh = true;
		}
	}
	const ImGuiViewport* viewport = ImGui::GetMainViewport();
	const float width = Min( 640.0f * scale, viewport->Size.x * 0.9f );
	ImGui::SetNextWindowPos( ImVec2( viewport->Pos.x + ( viewport->Size.x - width ) * 0.5f, viewport->Pos.y + viewport->Size.y * 0.14f ), ImGuiCond_Always );
	ImGui::SetNextWindowSize( ImVec2( width, 0.0f ), ImGuiCond_Always );
	if( !ImGui::BeginPopup( POPUP, ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings ) )
	{
		if( items.Num() > 0 && !fresh )
		{
			items.Clear();		// a big game's list isn't kept while the box is closed
			hits.Clear();
		}
		return;
	}
	if( fresh )
	{
		ImGui::SetKeyboardFocusHere();
	}
	if( UI::SearchField( "##find_words", typed, sizeof( typed ), "Find anything: a tool, a thing, a setting, how to do something", -FLT_MIN ) )
	{
		Search( typed );
		chosen = 0;
	}
	bool moved = false;
	if( ImGui::IsKeyPressed( ImGuiKey_DownArrow ) )
	{
		chosen++;
		moved = true;
	}
	if( ImGui::IsKeyPressed( ImGuiKey_UpArrow ) )
	{
		chosen--;
		moved = true;
	}
	const int shown = Min( hits.Num(), MAX_SHOWN );
	chosen = shown > 0 ? ( chosen + shown ) % shown : 0;
	int pick = -1;
	if( ImGui::IsKeyPressed( ImGuiKey_Enter, false ) || ImGui::IsKeyPressed( ImGuiKey_KeypadEnter, false ) )
	{
		pick = shown > 0 ? chosen : -1;
	}

	ImGui::Spacing();
	const float rowHeight = ImGui::GetFrameHeight();
	const float spacing = ImGui::GetStyle().ItemSpacing.y;
	ImGui::BeginChild( "##find_rows", ImVec2( 0.0f, idMath::ClampInt( 1, 11, shown ) * ( rowHeight + spacing ) ), false );
	if( shown == 0 )
	{
		ImGui::AlignTextToFramePadding();
		ImGui::TextDisabled( "Nothing called that. Try another word for it." );
	}
	for( int i = 0; i < shown; i++ )
	{
		const item_t& item = items[ hits[i].item ];
		ImGui::PushID( i );
		const ImVec2 at = ImGui::GetCursorScreenPos();
		const float rowWidth = ImGui::GetContentRegionAvail().x;
		if( ImGui::Selectable( "##row", i == chosen, ImGuiSelectableFlags_DontClosePopups, ImVec2( 0.0f, rowHeight ) ) )
		{
			pick = i;
		}
		if( item.cant != NULL && ImGui::IsItemHovered() )
		{
			ImGui::SetTooltip( "%s", item.cant );
		}
		if( i == chosen && moved )
		{
			ImGui::SetScrollHereY( 0.5f );
		}
		ImDrawList* draw = ImGui::GetWindowDrawList();
		const float y = at.y + ( rowHeight - ImGui::GetFontSize() ) * 0.5f;
		const ImU32 quiet = ImGui::GetColorU32( ImGuiCol_TextDisabled );
		const ImU32 ink = item.cant != NULL ? quiet : ImGui::GetColorU32( ImGuiCol_Text );
		const idStr right = item.key[0] != '\0' ? idStr( va( "%s    %s", item.key, item.kind ) ) : idStr( item.kind );
		const float rightWidth = ImGui::CalcTextSize( right ).x;
		const float rightAt = at.x + rowWidth - rightWidth - 8.0f * scale;
		draw->AddText( ImVec2( at.x + 8.0f * scale, y ), ink, item.icon );
		draw->PushClipRect( at, ImVec2( rightAt - 8.0f * scale, at.y + rowHeight ), true );
		draw->AddText( ImVec2( at.x + 34.0f * scale, y ), ink, item.label );
		draw->PopClipRect();
		draw->AddText( ImVec2( rightAt, y ), quiet, right );
		ImGui::PopID();
	}
	ImGui::EndChild();
	if( hits.Num() > MAX_SHOWN )
	{
		ImGui::TextDisabled( "%d more. Type another word to narrow it down.", hits.Num() - MAX_SHOWN );
	}
	if( pick >= 0 )
	{
		const char* cant = items[ hits[pick].item ].cant;
		if( cant == NULL )
		{
			ImGui::CloseCurrentPopup();
		}
		Run( pick );
	}
	ImGui::EndPopup();
}

// editorFind [run] <words>: what the box would show, or do the first of them
static void EditorFind_f( const idCmdArgs& args )
{
	const bool run = args.Argc() > 2 && idStr::Icmp( args.Argv( 1 ), "run" ) == 0;
	idStr text = args.Args( run ? 2 : 1 );
	Collect();
	Search( text );
	common->Printf( "find '%s': %d found\n", text.c_str(), hits.Num() );
	for( int i = 0; i < Min( hits.Num(), 6 ); i++ )
	{
		const item_t& item = items[ hits[i].item ];
		common->Printf( "find %d: [%s] %s%s%s\n", i + 1, item.kind, item.label.c_str(), item.cant != NULL ? "  - " : "", item.cant != NULL ? item.cant : "" );
	}
	if( run )
	{
		common->Printf( Run( 0 ) ? "find: done\n" : "find: not done\n" );
	}
}

static void EditorFindOpen_f( const idCmdArgs& args )
{
	Open();
}

void Init( source_t from, void ( *status )( const char* text ) )
{
	source = from;
	sayStatus = status;
	cmdSystem->AddCommand( "editorFind", EditorFind_f, CMD_FL_SYSTEM, "what Find anything finds: editorFind [run] <words> (run: does the first)" );
	cmdSystem->AddCommand( "editorFindOpen", EditorFindOpen_f, CMD_FL_SYSTEM, "opens the Find anything box" );
}
}
}

#endif
