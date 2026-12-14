/*
===========================================================================

Daedalus GPL Source Code
Copyright (C) 2026 Daedalus contributors

This file is part of Daedalus.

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

#include "EditorTimeline.h"
#include "EditorTheme.h"
#include "EditorIcons.h"
#include "../../../libs/imgui/imgui.h"

namespace DaedalusEditor
{
namespace Timeline
{

static const char* const easeWords[EASE_NUM] = { "Step", "Even", "Ease in", "Ease out", "Ease in and out" };
static const char* const easeArgs[EASE_NUM] = { "step", "linear", "in", "out", "inout" };
static const float easeShares[EASE_NUM][2] = { { 0, 0 }, { 0, 0 }, { 0.5f, 0 }, { 0, 0.5f }, { 0.5f, 0.5f } };

const char* EaseWord( ease_t ease )
{
	return ease >= 0 && ease < EASE_NUM ? easeWords[ease] : "";
}

const char* EaseArg( ease_t ease )
{
	return ease >= 0 && ease < EASE_NUM ? easeArgs[ease] : "";
}

ease_t EaseFromArg( const char* word )
{
	for( int i = 0; i < EASE_NUM; i++ )
	{
		if( idStr::Icmp( word, easeArgs[i] ) == 0 )
		{
			return ( ease_t )i;
		}
	}
	return EASE_NUM;
}

void EaseShares( ease_t ease, float& accel, float& decel )
{
	accel = ease >= 0 && ease < EASE_NUM ? easeShares[ease][0] : 0.0f;
	decel = ease >= 0 && ease < EASE_NUM ? easeShares[ease][1] : 0.0f;
}

ease_t EaseFromShares( float accel, float decel )
{
	const bool a = accel > 0.01f;
	const bool d = decel > 0.01f;
	return a && d ? EASE_INOUT : a ? EASE_IN : d ? EASE_OUT : EASE_LINEAR;
}

int ValueNumbers( const char* value, idVec4& out )
{
	out.Zero();
	int count = 0;
	const char* c = value;
	while( *c != '\0' && count < 4 )
	{
		while( *c == ' ' || *c == '\t' || *c == ',' )
		{
			c++;
		}
		if( *c == '\0' )
		{
			break;
		}
		char* end = NULL;
		const double v = strtod( c, &end );
		if( end == c )
		{
			return 0;	// words
		}
		out[count++] = ( float )v;
		c = end;
		if( *c != '\0' && *c != ' ' && *c != '\t' && *c != ',' )
		{
			return 0;
		}
	}
	while( *c == ' ' || *c == '\t' )
	{
		c++;
	}
	return *c == '\0' ? count : 0;
}

idStr NumbersText( const idVec4& v, int count )
{
	idStr out;
	for( int i = 0; i < count; i++ )
	{
		if( i > 0 )
		{
			out += " ";
		}
		const float f = v[i];
		out += idMath::Fabs( f - idMath::Rint( f ) ) < 0.0005f ? va( "%d", ( int )idMath::Rint( f ) ) : va( "%g", idMath::Rint( f * 1000.0f ) / 1000.0f );
	}
	return out;
}

idStr ValueAt( const track_t& track, int time )
{
	const int n = track.keys.Num();
	if( n == 0 )
	{
		return "";
	}
	if( time <= track.keys[0].time )
	{
		return track.keys[0].value;
	}
	for( int i = 1; i < n; i++ )
	{
		const key_t& to = track.keys[i];
		if( time >= to.time )
		{
			continue;
		}
		const key_t& from = track.keys[i - 1];
		if( track.words || to.ease == EASE_STEP || to.time <= from.time )
		{
			return from.value;
		}
		idVec4 a, b;
		const int na = ValueNumbers( from.value, a );
		const int nb = ValueNumbers( to.value, b );
		if( na == 0 || na != nb )
		{
			return from.value;
		}
		// as DOOM 3's transition works it out
		float accel, decel;
		EaseShares( to.ease, accel, decel );
		const int duration = to.time - from.time;
		idInterpolateAccelDecelLinear<idVec4> interp;
		interp.Init( from.time, ( int )( accel * duration ), ( int )( decel * duration ), duration, a, b );
		return NumbersText( interp.GetCurrentValue( time ), na );
	}
	return track.keys[n - 1].value;
}

void SortKeys( track_t& track )
{
	// a stable insertion sort: few keys
	for( int i = 1; i < track.keys.Num(); i++ )
	{
		for( int j = i; j > 0 && track.keys[j - 1].time > track.keys[j].time; j-- )
		{
			const key_t swap = track.keys[j - 1];
			track.keys[j - 1] = track.keys[j];
			track.keys[j] = swap;
		}
	}
	for( int i = track.keys.Num() - 1; i > 0; i-- )
	{
		if( track.keys[i - 1].time == track.keys[i].time )
		{
			track.keys.RemoveIndex( i - 1 );
		}
	}
}

int LastTime( const idList<track_t>& tracks )
{
	int last = 0;
	for( int i = 0; i < tracks.Num(); i++ )
	{
		for( int k = 0; k < tracks[i].keys.Num(); k++ )
		{
			last = Max( last, tracks[i].keys[k].time );
		}
	}
	return last;
}

bool Advance( view_t& view, const idList<track_t>& tracks, bool loops )
{
	if( !view.playing )
	{
		return false;
	}
	const int end = Max( LastTime( tracks ), 1 );
	int t = Sys_Milliseconds() - view.playFrom;
	if( t > end )
	{
		if( loops )
		{
			t %= end;
		}
		else
		{
			t = end;
			view.playing = false;
		}
	}
	const bool moved = t != view.playhead;
	view.playhead = t;
	return moved;
}

static int Snap( int t )
{
	if( ImGui::GetIO().KeyShift )
	{
		return Max( 0, t );
	}
	return Max( 0, ( t + SNAP_MS / 2 ) / SNAP_MS * SNAP_MS );
}

edit_t Draw( view_t& view, const idList<track_t>& tracks, float height )
{
	edit_t edit;
	const float rowH = ImGui::GetFrameHeight();
	if( view.labelWidth <= 0.0f )
	{
		view.labelWidth = ImGui::GetFontSize() * 11.0f;
	}

	// play and where the playhead is
	if( ImGui::SmallButton( view.playing ? ICON_PAUSE "  Stop" : ICON_PLAY "  Play" ) )
	{
		view.playing = !view.playing;
		view.playFrom = Sys_Milliseconds() - ( view.playing && view.playhead < LastTime( tracks ) ? view.playhead : 0 );
		edit.kind = EDIT_PLAY;
	}
	ImGui::SameLine();
	ImGui::TextDisabled( "%.2f s", view.playhead / 1000.0f );
	if( view.track >= 0 && view.track < tracks.Num() && view.key >= 0 && view.key < tracks[view.track].keys.Num() )
	{
		const key_t& k = tracks[view.track].keys[view.key];
		ImGui::SameLine();
		ImGui::TextDisabled( "  key at %.2f s: %s", k.time / 1000.0f, k.value.c_str() );
		if( !tracks[view.track].words && view.key > 0 )
		{
			ImGui::SameLine();
			ImGui::SetNextItemWidth( ImGui::GetFontSize() * 8.0f );
			int ease = k.ease;
			if( ImGui::Combo( "##ease", &ease, easeWords, EASE_NUM ) && ease != k.ease )
			{
				edit.kind = EDIT_EASE;
				edit.track = view.track;
				edit.key = view.key;
				edit.ease = ( ease_t )ease;
			}
			UI::Tip( "How it gets here from the key before: Even, easing in or out, or at once (Step)" );
		}
		ImGui::SameLine();
		if( ImGui::SmallButton( ICON_DELETE "##removekey" ) || ( ImGui::IsWindowFocused( ImGuiFocusedFlags_RootAndChildWindows ) && ImGui::IsKeyPressed( ImGuiKey_Delete, false ) && !ImGui::GetIO().WantTextInput ) )
		{
			edit.kind = EDIT_REMOVE;
			edit.track = view.track;
			edit.key = view.key;
		}
		UI::Tip( "Take this key away (Delete)" );
	}

	ImDrawList* draw = ImGui::GetWindowDrawList();
	const ImVec2 origin = ImGui::GetCursorScreenPos();
	const float width = ImGui::GetContentRegionAvail().x;
	// every track has its row: a short strip scrolls
	const float areaH = Max( Max( height - rowH * 1.5f, rowH * 3.0f ), rowH * ( tracks.Num() + 1.4f ) );
	const float x0 = origin.x + view.labelWidth;
	const float x1 = origin.x + width - 8.0f;
	const int length = Max( Max( view.length, LastTime( tracks ) + 500 ), 1000 );
	const float perMs = ( x1 - x0 ) / ( float )length;
	auto XOf = [&]( int t )
	{
		return x0 + t * perMs;
	};
	auto TimeOf = [&]( float x )
	{
		return ( int )( ( x - x0 ) / perMs );
	};

	ImGui::InvisibleButton( "##timeline", ImVec2( width, areaH ) );
	const bool hovered = ImGui::IsItemHovered();
	const ImVec2 mouse = ImGui::GetIO().MousePos;
	draw->AddRectFilled( origin, ImVec2( origin.x + width, origin.y + areaH ), UI::CardBg(), 4.0f );

	// the ruler: a mark every 100 ms, numbered each second (or half)
	const float rulerH = rowH;
	const int step = perMs * 100.0f >= 6.0f ? 100 : 500;
	for( int t = 0; t <= length; t += step )
	{
		const bool whole = t % 1000 == 0;
		const float x = XOf( t );
		draw->AddLine( ImVec2( x, origin.y + rulerH - ( whole ? 8.0f : 4.0f ) ), ImVec2( x, origin.y + rulerH ), ImGui::GetColorU32( ImGuiCol_TextDisabled ) );
		if( whole || ( t % 500 == 0 && perMs * 500.0f > 40.0f ) )
		{
			draw->AddText( ImVec2( x + 2.0f, origin.y + 1.0f ), ImGui::GetColorU32( ImGuiCol_TextDisabled ), va( "%gs", t / 1000.0f ) );
		}
	}

	// a row per track
	const float rowsY = origin.y + rulerH + 2.0f;
	int overTrack = -1, overKey = -1;
	for( int i = 0; i < tracks.Num(); i++ )
	{
		const float y = rowsY + i * rowH;
		if( i % 2 == 1 )
		{
			draw->AddRectFilled( ImVec2( origin.x, y ), ImVec2( origin.x + width, y + rowH ), UI::RaisedBg() );
		}
		draw->PushClipRect( ImVec2( origin.x, y ), ImVec2( x0 - 4.0f, y + rowH ), true );
		draw->AddText( ImVec2( origin.x + 6.0f, y + ( rowH - ImGui::GetFontSize() ) * 0.5f ), ImGui::GetColorU32( ImGuiCol_Text ), tracks[i].label );
		draw->PopClipRect();
		const idList<key_t>& keys = tracks[i].keys;
		// eased spans between keys
		for( int k = 1; k < keys.Num(); k++ )
		{
			if( !tracks[i].words && keys[k].ease != EASE_STEP )
			{
				draw->AddLine( ImVec2( XOf( keys[k - 1].time ), y + rowH * 0.5f ), ImVec2( XOf( keys[k].time ), y + rowH * 0.5f ), UI::AccentU32( 0.45f ), 2.0f );
			}
		}
		for( int k = 0; k < keys.Num(); k++ )
		{
			const float x = XOf( keys[k].time );
			const float r = rowH * 0.28f;
			const ImVec2 c( x, y + rowH * 0.5f );
			const bool picked = i == view.track && k == view.key;
			const bool over = hovered && idMath::Fabs( mouse.x - x ) <= r + 2.0f && mouse.y >= y && mouse.y < y + rowH;
			if( over )
			{
				overTrack = i;
				overKey = k;
			}
			const ImU32 fill = picked ? UI::AccentU32() : over ? ImGui::GetColorU32( ImGuiCol_Text ) : ImGui::GetColorU32( ImGuiCol_TextDisabled );
			if( keys[k].ease == EASE_STEP || tracks[i].words )
			{
				draw->AddRectFilled( ImVec2( c.x - r * 0.8f, c.y - r * 0.8f ), ImVec2( c.x + r * 0.8f, c.y + r * 0.8f ), fill );
			}
			else
			{
				draw->AddQuadFilled( ImVec2( c.x, c.y - r ), ImVec2( c.x + r, c.y ), ImVec2( c.x, c.y + r ), ImVec2( c.x - r, c.y ), fill );
			}
		}
	}
	if( tracks.Num() == 0 )
	{
		draw->AddText( ImVec2( origin.x + 8.0f, rowsY + 4.0f ), ImGui::GetColorU32( ImGuiCol_TextDisabled ),
					   "Nothing moves yet. Turn on Record, pick the time, then move, size or colour a window." );
	}

	// the playhead
	const float px = XOf( view.playhead );
	draw->AddLine( ImVec2( px, origin.y ), ImVec2( px, origin.y + areaH ), UI::AccentU32(), 2.0f );
	draw->AddTriangleFilled( ImVec2( px - 5.0f, origin.y ), ImVec2( px + 5.0f, origin.y ), ImVec2( px, origin.y + 7.0f ), UI::AccentU32() );

	// the mouse: the ruler scrubs, a key is picked and dragged, a double-click in a row adds a key
	if( hovered && ImGui::IsMouseClicked( ImGuiMouseButton_Left ) )
	{
		if( overKey >= 0 )
		{
			view.track = overTrack;
			view.key = overKey;
			view.dragging = true;
			view.dragFrom = tracks[overTrack].keys[overKey].time;
			edit.kind = EDIT_PICK;
			edit.track = overTrack;
			edit.key = overKey;
		}
		else if( mouse.x >= x0 )
		{
			view.dragging = false;
			view.playing = false;
			view.playhead = Snap( TimeOf( mouse.x ) );
			edit.kind = EDIT_SCRUB;
			const int row = ( int )( ( mouse.y - rowsY ) / rowH );
			if( mouse.y >= rowsY && row >= 0 && row < tracks.Num() && ImGui::IsMouseDoubleClicked( ImGuiMouseButton_Left ) )
			{
				edit.kind = EDIT_ADD;
				edit.track = row;
				edit.time = view.playhead;
			}
		}
	}
	else if( ImGui::IsItemActive() && ImGui::IsMouseDragging( ImGuiMouseButton_Left, 2.0f ) && mouse.x >= x0 - 8.0f )
	{
		if( !view.dragging )
		{
			view.playing = false;
			view.playhead = Snap( TimeOf( mouse.x ) );
			edit.kind = EDIT_SCRUB;
		}
	}
	else if( view.dragging && ImGui::IsMouseReleased( ImGuiMouseButton_Left ) )
	{
		view.dragging = false;
		const int t = Snap( TimeOf( mouse.x ) );
		if( view.track >= 0 && view.track < tracks.Num() && view.key >= 0 && view.key < tracks[view.track].keys.Num() && t != view.dragFrom )
		{
			edit.kind = EDIT_MOVE;
			edit.track = view.track;
			edit.key = view.key;
			edit.time = t;
		}
	}
	if( view.dragging && ImGui::IsMouseDown( ImGuiMouseButton_Left ) )
	{
		// where it would land
		const float x = XOf( Snap( TimeOf( mouse.x ) ) );
		draw->AddLine( ImVec2( x, origin.y + rulerH ), ImVec2( x, origin.y + areaH ), UI::AccentU32( 0.5f ), 1.0f );
	}
	if( hovered && overKey >= 0 )
	{
		const key_t& k = tracks[overTrack].keys[overKey];
		ImGui::SetTooltip( "%.2f s: %s\n%s. Drag to move it; Delete takes it away", k.time / 1000.0f, k.value.c_str(), tracks[overTrack].words || overKey == 0 ? "At once" : EaseWord( k.ease ) );
	}
	return edit;
}

}
}

#endif
