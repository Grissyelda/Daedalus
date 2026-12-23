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

#include "../../imgui/BFGimgui.h"
#include "../../../framework/CameraPath.h"
#include "EditorDocument.h"
#include "EditorView.h"
#include "EditorProblems.h"
#include "EditorCutscene.h"
#include "EditorHelp.h"
#include "EditorIcons.h"
#include "EditorRules.h"
#include "EditorTheme.h"
#include "EditorTimeline.h"

namespace DaedalusEditor
{
namespace Cutscene
{

const char* const CLASS_NAME = "daedalus_cutscene";

static idStr				current;			// the cutscene in the panel, by name
static Timeline::view_t		strip;
static bool					recording = false;
static int					recordFrom = 0;		// Sys_Milliseconds() at time 0 of the recording
static int					recordStart = 0;	// ms into the cutscene
static idList<CameraPath::key_t> recorded;		// in the level's space
static bool					shown = false;		// the panel was drawn this frame

static const int			NEXT_VIEW_MS = 2000;	// a view added after the last one comes this much later

bool IsCutscene( const idMapEntity* ent )
{
	return ent != NULL && idStr::Icmp( ent->epairs.GetString( "classname" ), CLASS_NAME ) == 0;
}

static int FindIndex( const char* name )
{
	const idMapFile* map = document.Map();
	for( int i = 1; map != NULL && name[0] != '\0' && i < map->GetNumEntities(); i++ )
	{
		if( IsCutscene( map->GetEntity( i ) ) && idStr::Icmp( map->GetEntity( i )->epairs.GetString( "name" ), name ) == 0 )
		{
			return i;
		}
	}
	return -1;
}

static void Pick( const char* name )
{
	if( current.Icmp( name ) != 0 )
	{
		current = name;
		strip = Timeline::view_t();
		recording = false;
	}
}

// the cutscene in the panel: the one picked in the level, else the last one, else the first
static idMapEntity* Current()
{
	idMapFile* map = document.Map();
	if( map == NULL )
	{
		return NULL;
	}
	for( int i = 0; i < document.selection.Num(); i++ )
	{
		const int e = document.selection[i].entity;
		if( e > 0 && e < map->GetNumEntities() && IsCutscene( map->GetEntity( e ) ) )
		{
			Pick( map->GetEntity( e )->epairs.GetString( "name" ) );
			break;
		}
	}
	int index = FindIndex( current );
	for( int i = 1; index < 0 && i < map->GetNumEntities(); i++ )
	{
		if( IsCutscene( map->GetEntity( i ) ) )
		{
			index = i;
			Pick( map->GetEntity( i )->epairs.GetString( "name" ) );
		}
	}
	return index > 0 ? map->GetEntity( index ) : NULL;
}

static void Place( const idMapEntity* ent, idVec3& origin, idMat3& axis )
{
	origin = ent->epairs.GetVector( "origin", "0 0 0" );
	if( !EntityAxis( ent, axis ) )
	{
		axis = mat3_identity;
	}
}

// its views, in the level's space
static void Views( const idMapEntity* ent, idList<CameraPath::key_t>& views )
{
	idVec3 origin;
	idMat3 axis;
	Place( ent, origin, axis );
	CameraPath::Read( ent->epairs, views );
	for( int i = 0; i < views.Num(); i++ )
	{
		views[i] = CameraPath::ToWorld( views[i], origin, axis );
	}
}

// one undo step
static void SetViews( idMapEntity* ent, const idList<CameraPath::key_t>& views, const char* label )
{
	idVec3 origin;
	idMat3 axis;
	Place( ent, origin, axis );
	idList<CameraPath::key_t> own = views;
	for( int i = 0; i < own.Num(); i++ )
	{
		own[i] = CameraPath::FromWorld( own[i], origin, axis );
	}
	document.BeginChange( label );
	CameraPath::Write( ent->epairs, own );
	document.EndChange();
}

static int LengthOf( const idMapEntity* ent, const idList<CameraPath::key_t>& views )
{
	const int last = views.Num() > 0 ? views[views.Num() - 1].time : 0;
	return Max( last, ( int )SEC2MS( ent->epairs.GetFloat( "length" ) ) );
}

static CameraPath::key_t FromView( int time )
{
	CameraPath::key_t key;
	key.time = time;
	key.origin = view.camera.origin;
	key.angles = idAngles( view.camera.pitch, view.camera.yaw, view.camera.roll );
	key.fov = view.camera.fov;
	return key;
}

// the view shows what the cutscene's camera sees at the playhead
static void Look( const idList<CameraPath::key_t>& views )
{
	CameraPath::key_t at;
	if( !CameraPath::At( views, strip.playhead, at ) )
	{
		return;
	}
	view.camera.origin = at.origin;
	view.camera.pitch = at.angles.pitch;
	view.camera.yaw = at.angles.yaw;
	view.camera.roll = at.angles.roll;
	view.camera.fov = at.fov;
}

void Leave()
{
	view.camera.roll = 0.0f;
	view.camera.fov = 90.0f;
	strip.playing = false;
	recording = false;
}

static int ViewAt( const idList<CameraPath::key_t>& views, int time )
{
	for( int i = 0; i < views.Num(); i++ )
	{
		if( abs( views[i].time - time ) < Timeline::SNAP_MS / 2 )
		{
			return i;
		}
	}
	return -1;
}

// where the editor's camera is becomes a view: at the playhead, or after the last one when
// the playhead is on a view already
static void AddView( idMapEntity* ent, int time )
{
	idList<CameraPath::key_t> views;
	Views( ent, views );
	if( ViewAt( views, time ) >= 0 )
	{
		time = views[views.Num() - 1].time + NEXT_VIEW_MS;
	}
	CameraPath::key_t key = FromView( time );
	const int last = views.Num() - 1;
	if( last >= 0 && time > views[last].time )
	{
		// the whole move starts and ends gently, and flows through the views between
		if( views[last].ease == CameraPath::EASE_INOUT )
		{
			views[last].ease = CameraPath::EASE_IN;
		}
		else if( views[last].ease == CameraPath::EASE_OUT )
		{
			views[last].ease = CameraPath::EASE_LINEAR;
		}
		key.ease = last == 0 || views[last].ease == CameraPath::EASE_STEP ? CameraPath::EASE_INOUT : CameraPath::EASE_OUT;
	}
	views.Append( key );
	SetViews( ent, views, "Add view" );
	strip.playhead = time;
	strip.playing = false;
	Help::Event( va( "cutscene.view:%d", views.Num() ) );
}

static void ChangeView( idMapEntity* ent, int index )
{
	idList<CameraPath::key_t> views;
	Views( ent, views );
	if( index < 0 || index >= views.Num() )
	{
		return;
	}
	CameraPath::key_t key = FromView( views[index].time );
	key.ease = views[index].ease;
	views[index] = key;
	SetViews( ent, views, "Change view" );
}

/*
===============================================================================

	Recording: fly, and the camera does the same

===============================================================================
*/

static void StartRecording( int time )
{
	recording = true;
	recorded.Clear();
	recordStart = time;
	recordFrom = Sys_Milliseconds() - time;
	strip.playing = false;
}

static void Record( int time )
{
	if( recorded.Num() == 0 || time >= recorded[recorded.Num() - 1].time + 30 )
	{
		recorded.Append( FromView( time ) );
	}
}

static void StopRecording( idMapEntity* ent )
{
	recording = false;
	if( recorded.Num() < 2 )
	{
		return;
	}
	const int end = recorded[recorded.Num() - 1].time;
	const int samples = recorded.Num();
	CameraPath::Simplify( recorded, 4.0f, 1.5f );
	idList<CameraPath::key_t> views, kept;
	Views( ent, views );
	// what was there at those times makes way
	for( int i = 0; i < views.Num(); i++ )
	{
		if( views[i].time < recordStart || views[i].time > end )
		{
			kept.Append( views[i] );
		}
	}
	const bool cuts = kept.Num() > 0 && kept[0].time < recordStart;
	for( int i = 0; i < recorded.Num(); i++ )
	{
		kept.Append( recorded[i] );
		if( i == 0 && cuts )
		{
			kept[kept.Num() - 1].ease = CameraPath::EASE_STEP;		// a new shot
		}
	}
	SetViews( ent, kept, "Record camera" );
	strip.playhead = recordStart;
	common->Printf( "cutscene %s: recorded %d views from %d\n", current.c_str(), recorded.Num(), samples );
	Help::Event( "cutscene.recorded" );
}

/*
===============================================================================

	The strip: the camera's views, then a row for each line of its When/Do card

===============================================================================
*/

static idStr DoWords( Rules::do_t d )
{
	d.after = 0.0f;		// its place in the row says when
	return Rules::Sentence( d );
}

static void Tracks( const idList<CameraPath::key_t>& views, const idList<Rules::do_t>& dos, idList<Timeline::track_t>& tracks )
{
	tracks.Clear();
	Timeline::track_t& camera = tracks.Alloc();
	camera = Timeline::track_t();
	camera.label = "Camera";
	for( int i = 0; i < views.Num(); i++ )
	{
		Timeline::key_t key;
		key.time = views[i].time;
		key.value = va( "view %d", i + 1 );
		key.ease = ( Timeline::ease_t )views[i].ease;		// the same five, in the same order
		camera.keys.Append( key );
	}
	for( int i = 0; i < dos.Num(); i++ )
	{
		Timeline::track_t& track = tracks.Alloc();
		track = Timeline::track_t();
		track.words = true;
		track.label = DoWords( dos[i] );
		Timeline::key_t key;
		key.time = idMath::Ftoi( dos[i].after * 1000.0f + 0.5f );
		key.value = track.label;
		key.ease = Timeline::EASE_STEP;
		track.keys.Append( key );
	}
}

static void MoveDo( idMapEntity* ent, const Rules::do_t& old, int time )
{
	Rules::do_t d = old;
	d.after = Max( time, 0 ) / 1000.0f;
	document.BeginChange( "Move in time" );
	Rules::Replace( ent, old, d );
	document.EndChange();
}

static void Apply( idMapEntity* ent, const Timeline::edit_t& edit, idList<CameraPath::key_t>& views, const idList<Rules::do_t>& dos )
{
	if( edit.kind == Timeline::EDIT_SCRUB )
	{
		Look( views );
		return;
	}
	if( edit.track == 0 )
	{
		const bool valid = edit.key >= 0 && edit.key < views.Num();
		if( edit.kind == Timeline::EDIT_PICK && valid )
		{
			strip.playhead = views[edit.key].time;
			Look( views );
		}
		else if( edit.kind == Timeline::EDIT_ADD )
		{
			AddView( ent, edit.time );
		}
		else if( edit.kind == Timeline::EDIT_MOVE && valid )
		{
			views[edit.key].time = Max( edit.time, 0 );
			strip.playhead = views[edit.key].time;
			strip.key = -1;
			SetViews( ent, views, "Move view in time" );
		}
		else if( edit.kind == Timeline::EDIT_REMOVE && valid )
		{
			views.RemoveIndex( edit.key );
			strip.key = -1;
			SetViews( ent, views, "Delete view" );
		}
		else if( edit.kind == Timeline::EDIT_EASE && valid )
		{
			views[edit.key].ease = ( CameraPath::ease_t )edit.ease;
			SetViews( ent, views, "Ease" );
		}
		return;
	}
	const int d = edit.track - 1;
	if( d < 0 || d >= dos.Num() )
	{
		return;
	}
	if( edit.kind == Timeline::EDIT_PICK )
	{
		strip.playhead = idMath::Ftoi( dos[d].after * 1000.0f + 0.5f );
		Look( views );
	}
	else if( edit.kind == Timeline::EDIT_MOVE )
	{
		MoveDo( ent, dos[d], edit.time );
		strip.track = -1;
		strip.key = -1;
	}
	else if( edit.kind == Timeline::EDIT_REMOVE )
	{
		document.BeginChange( "Delete rule" );
		Rules::Remove( ent, dos[d] );
		document.EndChange();
		strip.track = -1;
		strip.key = -1;
	}
}

float TimeForNewDo( const idMapEntity* ent )
{
	if( !IsCutscene( ent ) || current.Icmp( ent->epairs.GetString( "name" ) ) != 0 )
	{
		return 0.0f;
	}
	return strip.playhead / 1000.0f;
}

static void SetSetting( idMapEntity* ent, const char* key, bool on, const char* label )
{
	document.BeginChange( label );
	ent->epairs.SetBool( key, on );
	document.EndChange();
}

static bool Setting( const idMapEntity* ent, const char* key )
{
	const idDeclEntityDef* def = static_cast<const idDeclEntityDef*>( declManager->FindType( DECL_ENTITYDEF, CLASS_NAME, false ) );
	return ent->epairs.GetBool( key, def != NULL ? def->dict.GetString( key, "0" ) : "0" );
}

// the settings of the view under the playhead
static void DrawViewSettings( idMapEntity* ent, idList<CameraPath::key_t>& views, int index )
{
	CameraPath::key_t& key = views[index];
	if( index > 0 )
	{
		ImGui::SameLine();
		bool cut = key.ease == CameraPath::EASE_STEP;
		if( ImGui::Checkbox( "Cut to it", &cut ) )
		{
			key.ease = cut ? CameraPath::EASE_STEP : CameraPath::EASE_INOUT;
			SetViews( ent, views, "Cut" );
		}
		UI::Tip( "Jump to this view, instead of moving there from the one before" );
	}
	if( UI::Depth() < 1 )
	{
		return;
	}
	// drags try the value out in the view, and keep it when let go. On a line of their own when there's no room
	const float width = ImGui::GetFontSize() * 6.0f;
	ImGui::SameLine();
	if( ImGui::GetContentRegionAvail().x < width * ( UI::Depth() >= 2 ? 7.0f : 2.2f ) )
	{
		ImGui::NewLine();
	}
	ImGui::SetNextItemWidth( width );
	ImGui::DragFloat( "##zoom", &view.camera.fov, 0.5f, 5.0f, 150.0f, "Lens %.0f" );
	bool done = ImGui::IsItemDeactivatedAfterEdit();
	UI::Tip( "How much it sees, in degrees across: low zooms in, high shows it all" );
	ImGui::SameLine();
	ImGui::SetNextItemWidth( width );
	ImGui::DragFloat( "##tilt", &view.camera.roll, 0.5f, -180.0f, 180.0f, "Tilt %.0f" );
	done |= ImGui::IsItemDeactivatedAfterEdit();
	UI::Tip( "Leans the picture to one side" );
	if( UI::Depth() >= 2 )
	{
		ImGui::SameLine();
		ImGui::SetNextItemWidth( width * 2.5f );
		ImGui::DragFloat3( "##place", view.camera.origin.ToFloatPtr(), 1.0f, 0.0f, 0.0f, "%.0f" );
		done |= ImGui::IsItemDeactivatedAfterEdit();
		UI::Tip( "Where the camera is" );
		ImGui::SameLine();
		ImGui::SetNextItemWidth( width );
		ImGui::DragFloat( "##pitch", &view.camera.pitch, 0.5f, -89.0f, 89.0f, "Down %.0f" );
		done |= ImGui::IsItemDeactivatedAfterEdit();
		ImGui::SameLine();
		ImGui::SetNextItemWidth( width );
		ImGui::DragFloat( "##yaw", &view.camera.yaw, 0.5f, -360.0f, 360.0f, "Facing %.0f" );
		done |= ImGui::IsItemDeactivatedAfterEdit();
	}
	if( done )
	{
		ChangeView( ent, index );
	}
}

void Draw( const char* title, bool* open )
{
	shown = false;
	const bool visible = ImGui::Begin( title, open );
	UI::Mark( "cutscene_panel" );
	if( !visible || !*open )
	{
		ImGui::End();
		if( !*open )
		{
			Leave();
		}
		return;
	}
	idMapEntity* ent = Current();
	if( ent == NULL )
	{
		ImGui::PushTextWrapPos( 0.0f );
		ImGui::TextDisabled( "No cutscene in this level yet. Logic > Cutscene in the dock adds one." );
		ImGui::PopTextWrapPos();
		ImGui::End();
		return;
	}
	shown = true;

	// which one
	const idMapFile* map = document.Map();
	ImGui::SetNextItemWidth( ImGui::GetFontSize() * 11.0f );
	if( ImGui::BeginCombo( "##which", current ) )
	{
		for( int i = 1; i < map->GetNumEntities(); i++ )
		{
			const char* name = map->GetEntity( i )->epairs.GetString( "name" );
			if( IsCutscene( map->GetEntity( i ) ) && ImGui::Selectable( name, current.Icmp( name ) == 0 ) )
			{
				document.selection.Set( Selection( i ) );
			}
		}
		ImGui::EndCombo();
	}

	idList<CameraPath::key_t> views;
	Views( ent, views );
	const int here = ViewAt( views, strip.playhead );

	ImGui::SameLine();
	ImGui::BeginDisabled( recording );
	if( UI::ColorButton( ICON_PLUS "  Add this view", UI::Accent() ) )
	{
		AddView( ent, strip.playhead );
		Views( ent, views );
	}
	UI::Mark( "cutscene_add" );
	UI::Tip( "Where you're looking from now becomes the camera's next view. Fly somewhere else and add another: it moves from one to the next" );
	if( here >= 0 )
	{
		ImGui::SameLine();
		if( ImGui::Button( va( "Change view %d", here + 1 ) ) )
		{
			ChangeView( ent, here );
			Views( ent, views );
		}
		UI::Tip( "This view is taken again, from where you're looking now" );
	}
	ImGui::EndDisabled();
	ImGui::SameLine();
	if( ImGui::Button( recording ? ICON_STOP "  Stop recording" : ICON_EYE "  Record" ) )
	{
		if( recording )
		{
			StopRecording( ent );
			Views( ent, views );
		}
		else
		{
			StartRecording( strip.playhead );
		}
	}
	UI::Mark( "cutscene_record" );
	UI::Tip( "Fly through the level, and the camera does the same: hold the right mouse button and use WASD" );
	ImGui::SameLine();
	if( ImGui::Button( ICON_PLAY "  Try it" ) )
	{
		cmdSystem->BufferCommandText( CMD_EXEC_APPEND, va( "editorCutscene try %s\n", current.c_str() ) );
	}
	UI::Tip( "Plays the level and sets the cutscene off, with everything that happens in it" );
	const int still = ViewAt( views, strip.playhead );
	if( still >= 0 && !recording && !strip.playing )
	{
		DrawViewSettings( ent, views, still );
	}

	if( recording )
	{
		strip.playhead = Sys_Milliseconds() - recordFrom;
		Record( strip.playhead );
	}

	idList<Rules::do_t> dos;
	Rules::Read( ent, dos );
	idList<Timeline::track_t> tracks;
	Tracks( views, dos, tracks );
	strip.length = Max( LengthOf( ent, views ), 4000 );
	if( recording )
	{
		strip.length = Max( strip.length, strip.playhead + 2000 );
	}
	if( Timeline::Advance( strip, tracks, false ) )
	{
		Look( views );
	}
	const Timeline::edit_t edit = Timeline::Draw( strip, tracks, ImGui::GetContentRegionAvail().y );
	if( !recording )
	{
		Apply( ent, edit, views, dos );
	}
	ImGui::End();
}

// the camera's way as a line, and a little frame where each view is
void DrawInView( void ( *line )( const idVec3& a, const idVec3& b, ImU32 color, float thickness ) )
{
	const idMapFile* map = document.Map();
	if( map == NULL || strip.playing || recording )
	{
		return;
	}
	for( int e = 1; e < map->GetNumEntities(); e++ )
	{
		const idMapEntity* ent = map->GetEntity( e );
		if( !IsCutscene( ent ) || !( document.selection.Contains( Selection( e ) ) || ( shown && current.Icmp( ent->epairs.GetString( "name" ) ) == 0 ) ) )
		{
			continue;
		}
		idList<CameraPath::key_t> views;
		Views( ent, views );
		CameraPath::key_t a, b;
		for( int i = 1; i < views.Num(); i++ )
		{
			if( views[i].ease == CameraPath::EASE_STEP )
			{
				continue;
			}
			const int steps = 16;
			const int span = views[i].time - views[i - 1].time;
			CameraPath::At( views, views[i - 1].time, a );
			for( int s = 1; s <= steps; s++ )
			{
				CameraPath::At( views, views[i - 1].time + span * s / steps, b );
				line( a.origin, b.origin, UI::AccentU32( 0.8f ), 2.0f );
				a = b;
			}
		}
		for( int i = 0; i < views.Num(); i++ )
		{
			if( ( views[i].origin - view.camera.origin ).Length() < 24.0f )
			{
				continue;		// looking through it
			}
			const idMat3 axis = views[i].angles.ToMat3();
			const float ahead = 20.0f;
			const float half = Min( ahead * tanf( DEG2RAD( views[i].fov * 0.5f ) ), 40.0f );
			const idVec3 middle = views[i].origin + axis[0] * ahead;
			const idVec3 corners[4] =
			{
				middle + axis[1] * half + axis[2] * half * 0.56f, middle - axis[1] * half + axis[2] * half * 0.56f,
				middle - axis[1] * half - axis[2] * half * 0.56f, middle + axis[1] * half - axis[2] * half * 0.56f
			};
			const ImU32 color = shown && strip.track == 0 && strip.key == i ? IM_COL32( 255, 255, 255, 230 ) : UI::AccentU32();
			for( int c = 0; c < 4; c++ )
			{
				line( views[i].origin, corners[c], color, 1.0f );
				line( corners[c], corners[( c + 1 ) % 4], color, 1.5f );
			}
		}
	}
}

bool DrawCard( idMapEntity* ent )
{
	bool wantsPanel = false;
	if( UI::BeginCard( "cutscene", ICON_EYE, "Cutscene", "The player watches while its camera moves through its views and its When/Do lines go off. Something has to set it off: a trigger zone, or the player start for one at the beginning." ) )
	{
		idList<CameraPath::key_t> views;
		Views( ent, views );
		if( views.Num() == 0 )
		{
			UI::Hint( "No views yet, so nothing is shown. Open the panel, look where the camera should start, and add the view." );
		}
		else
		{
			ImGui::TextDisabled( "%d views, %.1f seconds", views.Num(), LengthOf( ent, views ) / 1000.0f );
		}
		wantsPanel = ImGui::Button( ICON_EYE "  Open the Cutscene panel" );
		UI::Mark( "cutscene_open" );
		bool on = Setting( ent, "once" );
		if( ImGui::Checkbox( "Only the first time", &on ) )
		{
			SetSetting( ent, "once", on, "Only once" );
		}
		UI::Tip( "Setting it off again does nothing" );
		on = Setting( ent, "bars" );
		if( ImGui::Checkbox( "Black bars", &on ) )
		{
			SetSetting( ent, "bars", on, "Black bars" );
		}
		UI::Tip( "Above and below the picture, as in a film" );
		if( UI::Depth() >= 1 )
		{
			on = Setting( ent, "from_player" );
			if( ImGui::Checkbox( "Starts from the player's eyes", &on ) )
			{
				SetSetting( ent, "from_player", on, "From the player" );
			}
			UI::Tip( "The time before the first view moves there from where the player is looking. Give the first view a time after 0" );
			on = Setting( ent, "to_player" );
			if( ImGui::Checkbox( "Ends at the player's eyes", &on ) )
			{
				SetSetting( ent, "to_player", on, "To the player" );
			}
			UI::Tip( "The time after the last view moves back to where the player is looking. Make it last longer than its views" );
			on = Setting( ent, "world_goes" );
			if( ImGui::Checkbox( "Doors and movers go on", &on ) )
			{
				SetSetting( ent, "world_goes", on, "The world goes on" );
			}
			UI::Tip( "Otherwise everything stands still but what has \"cinematic\" set, as in DOOM 3" );
			on = !Setting( ent, "ignore_enemies" );
			if( ImGui::Checkbox( "Takes away monsters that are fighting", &on ) )
			{
				SetSetting( ent, "ignore_enemies", !on, "Monsters in cutscenes" );
			}
			UI::Tip( "As DOOM 3 does. Otherwise they wait where they are" );
			float length = LengthOf( ent, views ) / 1000.0f;
			UI::FieldLabel( "Lasts" );
			if( ImGui::DragFloat( "##length", &length, 0.1f, 0.0f, 600.0f, "%.1f s" ) )
			{
				ent->epairs.SetFloat( "length", idMath::Rint( length * 10.0f ) / 10.0f );
				document.EndChange();
			}
			if( ImGui::IsItemActivated() )
			{
				document.BeginChange( "Cutscene length" );
			}
			if( ImGui::IsItemDeactivated() && !ImGui::IsItemDeactivatedAfterEdit() && document.IsChangeOpen() )
			{
				document.CancelChange();
			}
			UI::Tip( "At least until its last view" );
		}
	}
	UI::EndCard();
	return wantsPanel;
}

void AddProblems( const idMapFile* map, idList<Problems::problem_t>& out )
{
	for( int e = 1; map != NULL && e < map->GetNumEntities(); e++ )
	{
		const idMapEntity* ent = map->GetEntity( e );
		if( !IsCutscene( ent ) )
		{
			continue;
		}
		const char* name = ent->epairs.GetString( "name" );
		idList<CameraPath::key_t> views;
		CameraPath::Read( ent->epairs, views );
		if( views.Num() == 0 )
		{
			Problems::problem_t& p = out.Alloc();
			p = Problems::problem_t();
			p.code = "cutscene_no_views";
			p.where = Selection( e );
			p.text = va( "The cutscene %s has no views, so there's nothing to watch.", name );
			p.next = "Open the Cutscene panel from its card, look where the camera should start, and press Add this view.";
		}
		idStrList acting;
		Rules::ActingOn( map, name, acting );
		if( acting.Num() == 0 )
		{
			Problems::problem_t& p = out.Alloc();
			p = Problems::problem_t();
			p.severity = Problems::SEV_NOTE;
			p.code = "cutscene_not_started";
			p.where = Selection( e );
			p.text = va( "Nothing sets off the cutscene %s.", name );
			p.next = "On the player start's When/Do card (or a trigger zone's), add Set off and click the cutscene. Fine if a script does it.";
		}
	}
}

/*
===============================================================================

	Commands, for tests and the console

===============================================================================
*/

static void Print( const idMapEntity* ent )
{
	idList<CameraPath::key_t> views;
	Views( ent, views );
	idList<Rules::do_t> dos;
	Rules::Read( ent, dos );
	common->Printf( "cutscene %s: %d views, %.2f s, %d lines\n", current.c_str(), views.Num(), LengthOf( ent, views ) / 1000.0f, dos.Num() );
	for( int i = 0; i < views.Num(); i++ )
	{
		common->Printf( "cutscene view %d: %s\n", i + 1, CameraPath::Format( views[i] ).c_str() );
	}
	for( int i = 0; i < dos.Num(); i++ )
	{
		common->Printf( "cutscene at %.2f s: %s\n", dos[i].after, DoWords( dos[i] ).c_str() );
	}
}

static void EditorCutscene_f( const idCmdArgs& args )
{
	const idStr what = args.Argc() >= 2 ? args.Argv( 1 ) : "";
	if( args.Argc() >= 3 && FindIndex( args.Argv( 2 ) ) > 0 && ( what.Icmp( "pick" ) == 0 || what.Icmp( "try" ) == 0 ) )
	{
		document.selection.Set( Selection( FindIndex( args.Argv( 2 ) ) ) );
	}
	idMapEntity* ent = Current();
	if( ent == NULL )
	{
		common->Printf( "cutscene: none in this level\n" );
		return;
	}
	idList<CameraPath::key_t> views;
	Views( ent, views );
	const int index = args.Argc() >= 3 ? atoi( args.Argv( 2 ) ) - 1 : -1;
	const int number = args.Argc() >= 3 ? atoi( args.Argv( 2 ) ) : 0;
	const bool valid = index >= 0 && index < views.Num();
	if( what.Icmp( "add" ) == 0 )
	{
		AddView( ent, args.Argc() >= 3 ? number : strip.playhead );
	}
	else if( what.Icmp( "change" ) == 0 && valid )
	{
		ChangeView( ent, index );
	}
	else if( what.Icmp( "remove" ) == 0 && valid )
	{
		views.RemoveIndex( index );
		SetViews( ent, views, "Delete view" );
	}
	else if( what.Icmp( "ease" ) == 0 && valid && args.Argc() >= 4 )
	{
		views[index].ease = CameraPath::EaseFromName( args.Argv( 3 ) );
		SetViews( ent, views, "Ease" );
	}
	else if( what.Icmp( "move" ) == 0 && valid && args.Argc() >= 4 )
	{
		views[index].time = Max( atoi( args.Argv( 3 ) ), 0 );
		SetViews( ent, views, "Move view in time" );
	}
	else if( what.Icmp( "movedo" ) == 0 && args.Argc() >= 4 )
	{
		idList<Rules::do_t> dos;
		Rules::Read( ent, dos );
		if( index >= 0 && index < dos.Num() )
		{
			MoveDo( ent, dos[index], atoi( args.Argv( 3 ) ) );
		}
	}
	else if( what.Icmp( "at" ) == 0 )
	{
		strip.playhead = Max( number, 0 );
		Look( views );
		common->Printf( "cutscene at %d ms: camera at %s, angles %s, lens %.1f\n", strip.playhead, view.camera.origin.ToString( 1 ),
						idAngles( view.camera.pitch, view.camera.yaw, view.camera.roll ).ToString( 1 ), view.camera.fov );
		return;
	}
	else if( what.Icmp( "record" ) == 0 )
	{
		// a made-up flight: along x for two seconds, then a turn on the spot for one
		StartRecording( Max( number, 0 ) );
		const EditorCamera kept = view.camera;
		for( int t = 0; t <= 3000; t += 33 )
		{
			view.camera.origin = kept.origin + idVec3( Min( t, 2000 ) * 0.1f, 0.0f, 0.0f );
			view.camera.yaw = kept.yaw + Max( t - 2000, 0 ) * 0.09f;
			Record( recordStart + t );
		}
		view.camera = kept;
		StopRecording( ent );
	}
	else if( what.Icmp( "try" ) == 0 )
	{
		cmdSystem->BufferCommandText( CMD_EXEC_APPEND, va( "editorWhenPlaying trigger %s\neditorPlay\n", current.c_str() ) );
		return;
	}
	else if( what.Length() > 0 && what.Icmp( "pick" ) != 0 )
	{
		common->Printf( "usage: editorCutscene [pick <name> | add [ms] | change <view> | remove <view> | ease <view> <step|linear|in|out|inout> | move <view> <ms> | movedo <line> <ms> | at <ms> | record [ms] | try]\n" );
		return;
	}
	Print( ent );
}

void RegisterCommands()
{
	cmdSystem->AddCommand( "editorCutscene", EditorCutscene_f, CMD_FL_SYSTEM, "the level's cutscene: its camera's views, and what happens when" );
}

} // namespace Cutscene
} // namespace DaedalusEditor

#endif
