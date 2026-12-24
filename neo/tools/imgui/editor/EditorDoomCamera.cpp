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
#include "EditorIcons.h"
#include "EditorRules.h"
#include "EditorTheme.h"

/*
===============================================================================

	DOOM 3's own cameras (3.11c): func_cameraanim plays an animation (.md5camera) made in
	another program, func_cameraview is a camera that stays where it is. Both are shown in
	the level and can be watched here; an animation can become a cutscene in its place, under
	its own name, so the level's script and triggers go on using it.

===============================================================================
*/

namespace DaedalusEditor
{
namespace Cutscene
{

enum doomCamera_t
{
	DOOM_NONE,
	DOOM_ANIM,
	DOOM_VIEW
};

static doomCamera_t KindOf( const idMapEntity* ent )
{
	const char* classname = ent != NULL ? ent->epairs.GetString( "classname" ) : "";
	if( classname[0] == '\0' )
	{
		return DOOM_NONE;
	}
	const idDeclEntityDef* def = static_cast<const idDeclEntityDef*>( declManager->FindType( DECL_ENTITYDEF, classname, false ) );
	const char* spawnclass = def != NULL ? def->dict.GetString( "spawnclass" ) : "";
	if( idStr::Icmp( spawnclass, "idCameraAnim" ) == 0 )
	{
		return DOOM_ANIM;
	}
	return idStr::Icmp( spawnclass, "idCameraView" ) == 0 ? DOOM_VIEW : DOOM_NONE;
}

// a setting from the level, else from its definition: DOOM 3 has a class for each of its camera animations
static const char* KeyOf( const idMapEntity* ent, const char* key, const char* otherwise )
{
	const idDeclEntityDef* def = static_cast<const idDeclEntityDef*>( declManager->FindType( DECL_ENTITYDEF, ent->epairs.GetString( "classname" ), false ) );
	return ent->epairs.GetString( key, def != NULL ? def->dict.GetString( key, otherwise ) : otherwise );
}

static idStr AnimFile( const idMapEntity* ent )
{
	const idStr anim = KeyOf( ent, "anim", "" );
	idStr file = KeyOf( ent, va( "anim %s", anim.c_str() ), "" );
	if( file.IsEmpty() )
	{
		file = KeyOf( ent, va( "anim.%s", anim.c_str() ), "" );
	}
	return file;
}

// the last one read: a card asks every frame
static idList<CameraPath::key_t>	frames;
static idStr						framesOf;
static idStr						framesError;

static bool Load( const idMapEntity* ent )
{
	const idVec3 origin = ent->epairs.GetVector( "origin", "0 0 0" );
	idVec3 offset = vec3_origin;
	if( ent->epairs.GetVector( "old_origin", "0 0 0", offset ) )
	{
		offset = origin - offset;		// as idCameraAnim::Spawn
	}
	const idStr file = AnimFile( ent );
	const idStr key = file + "|" + offset.ToString( 2 );
	if( key.Icmp( framesOf ) != 0 )
	{
		framesOf = key;
		framesError.Clear();
		if( file.IsEmpty() )
		{
			frames.Clear();
			framesError = "It has no animation";
		}
		else
		{
			CameraPath::ReadMD5Camera( file, offset, frames, framesError );
		}
	}
	return frames.Num() > 0;
}

static int Shots()
{
	int shots = 1;
	for( int i = 0; i < frames.Num(); i++ )
	{
		shots += frames[i].ease == CameraPath::EASE_STEP ? 1 : 0;
	}
	return shots;
}

// watching one: the editor's view is the camera's until it's over
static idList<CameraPath::key_t>	watched;
static int							watchFrom = 0;
static EditorCamera					watchKept;

static void Show( const CameraPath::key_t& at )
{
	view.camera.origin = at.origin;
	view.camera.pitch = at.angles.pitch;
	view.camera.yaw = at.angles.yaw;
	view.camera.roll = at.angles.roll;
	view.camera.fov = at.fov;
}

void StopWatching()
{
	if( watched.Num() > 0 )
	{
		watched.Clear();
		view.camera = watchKept;
	}
}

static void Watch( const idList<CameraPath::key_t>& keys )
{
	StopWatching();
	watchKept = view.camera;
	watched = keys;
	watchFrom = Sys_Milliseconds();
}

// makes a cutscene of an animation, in its place: the same name, set off and waited for by the same things
static bool MakeCutscene( idMapEntity* ent )
{
	if( !Load( ent ) )
	{
		return false;
	}
	idList<CameraPath::key_t> views = frames;
	const int length = frames[frames.Num() - 1].time;
	CameraPath::SimplifyShots( views, 1.0f, 0.5f );
	const idVec3 origin = ent->epairs.GetVector( "origin", "0 0 0" );
	idMat3 axis;
	if( !EntityAxis( ent, axis ) )
	{
		axis = mat3_identity;
	}
	for( int i = 0; i < views.Num(); i++ )
	{
		views[i] = CameraPath::FromWorld( views[i], origin, axis );
	}
	document.BeginChange( "Make a cutscene of it" );
	idList<Rules::do_t> dos;
	Rules::Read( ent, dos );
	ent->epairs.Set( "classname", CLASS_NAME );
	for( int i = ent->epairs.GetNumKeyVals() - 1; i >= 0; i-- )
	{
		const idStr key = ent->epairs.GetKeyVal( i )->GetKey();
		if( key.Icmp( "anim" ) == 0 || key.IcmpPrefix( "anim " ) == 0 || key.IcmpPrefix( "anim." ) == 0 || key.Icmp( "cycle" ) == 0 || key.Icmp( "old_origin" ) == 0 )
		{
			ent->epairs.Delete( key );
		}
	}
	CameraPath::Write( ent->epairs, views );
	// an animation sets off its targets when it's over; a cutscene's lines have a time
	for( int i = 0; i < dos.Num(); i++ )
	{
		Rules::do_t d = dos[i];
		d.after += length / 1000.0f;
		Rules::Replace( ent, dos[i], d );
	}
	ent->epairs.SetFloat( "length", length / 1000.0f );
	// it goes on as DOOM 3's do: every time, without bars, and with the rest standing still
	ent->epairs.Set( "once", "0" );
	ent->epairs.Set( "bars", "0" );
	ent->epairs.Set( "world_goes", "0" );
	ent->epairs.Set( "ignore_enemies", "0" );
	document.EndChange();
	return true;
}

static int IndexOf( const idMapEntity* ent )
{
	const idMapFile* map = document.Map();
	for( int i = 1; map != NULL && i < map->GetNumEntities(); i++ )
	{
		if( map->GetEntity( i ) == ent )
		{
			return i;
		}
	}
	return -1;
}

static const idMapEntity* Named( const char* name )
{
	const idMapFile* map = document.Map();
	return map != NULL && name[0] != '\0' ? map->FindEntity( name ) : NULL;
}

// a thing's name in one of the camera's settings, from a list
static void PickThing( idMapEntity* ent, const char* label, const char* key, const char* none, const char* with, const char* tip )
{
	const idStr now = KeyOf( ent, key, "" );
	UI::FieldLabel( label );
	if( ImGui::BeginCombo( va( "##%s", key ), now.IsEmpty() ? none : va( with, now.c_str() ), ImGuiComboFlags_HeightLarge ) )
	{
		idStr picked;
		bool changed = ImGui::Selectable( none, now.IsEmpty() );
		ImGui::Separator();
		const idMapFile* map = document.Map();
		for( int i = 1; i < map->GetNumEntities(); i++ )
		{
			const char* name = map->GetEntity( i )->epairs.GetString( "name" );
			if( name[0] != '\0' && map->GetEntity( i ) != ent && ImGui::Selectable( name, now.Icmp( name ) == 0 ) )
			{
				picked = name;
				changed = true;
			}
		}
		ImGui::EndCombo();
		if( changed && picked.Icmp( now ) != 0 )
		{
			document.BeginChange( label );
			if( picked.IsEmpty() )
			{
				ent->epairs.Delete( key );
			}
			else
			{
				ent->epairs.Set( key, picked );
			}
			document.EndChange();
		}
	}
	UI::Tip( tip );
}

// what a camera that stays put sees: as idCameraView::GetViewParms
static CameraPath::key_t ViewOf( const idMapEntity* ent )
{
	CameraPath::key_t key;
	idMat3 axis;
	key.origin = ent->epairs.GetVector( "origin", "0 0 0" );
	if( EntityAxis( ent, axis ) )
	{
		key.angles = axis.ToAngles();
	}
	const idMapEntity* on = Named( KeyOf( ent, "attachedTo", "" ) );
	if( on != NULL )
	{
		key.origin = on->epairs.GetVector( "origin", "0 0 0" );
		key.angles = EntityAxis( on, axis ) ? axis.ToAngles() : ang_zero;
	}
	const idMapEntity* at = Named( KeyOf( ent, "attachedView", "" ) );
	if( at != NULL )
	{
		idVec3 dir = at->epairs.GetVector( "origin", "0 0 0" ) - key.origin;
		if( dir.Normalize() > 0.0f )
		{
			key.angles = dir.ToAngles();
		}
	}
	key.fov = atof( KeyOf( ent, "fov", KeyOf( ent, "scanFov", "90" ) ) );		// a security camera has the second
	return key;
}

bool CameraView( const char* name, renderView_t& rv )
{
	const idMapEntity* ent = Named( name );
	if( ent == NULL )
	{
		return false;
	}
	const CameraPath::key_t key = ViewOf( ent );
	const float tall = idMath::Tan( DEG2RAD( rv.fov_y * 0.5f ) ) / idMath::Tan( DEG2RAD( rv.fov_x * 0.5f ) );
	rv.vieworg = key.origin;
	rv.vieworg_weapon = key.origin;
	rv.viewaxis = key.angles.ToMat3();
	rv.fov_x = idMath::ClampFloat( 1.0f, 170.0f, key.fov );
	rv.fov_y = 2.0f * RAD2DEG( idMath::ATan( tall * idMath::Tan( DEG2RAD( rv.fov_x * 0.5f ) ) ) );
	return true;
}

idStr NewCamera()
{
	if( !document.IsOpen() )
	{
		return "";
	}
	idDict keys;
	keys.Set( "rotation", idAngles( view.camera.pitch, view.camera.yaw, 0.0f ).ToMat3().ToString( 6 ) );
	const int index = document.AddEntity( "daedalus_camera", view.camera.origin, &keys );
	return index >= 0 ? document.Map()->GetEntity( index )->epairs.GetString( "name" ) : "";
}

static bool CanBeWatched( const idMapEntity* ent )
{
	const idDeclEntityDef* def = static_cast<const idDeclEntityDef*>( declManager->FindType( DECL_ENTITYDEF, ent->epairs.GetString( "classname" ), false ) );
	return KindOf( ent ) == DOOM_VIEW || ( def != NULL && idStr::Icmp( def->dict.GetString( "spawnclass" ), "idSecurityCamera" ) == 0 );
}

bool PickCamera( const char* id, const char* none, idStr& name )
{
	bool wantsNew = false;
	const bool gone = name.Length() > 0 && Named( name ) == NULL;
	if( gone )
	{
		ImGui::PushStyleColor( ImGuiCol_Text, UI::Warn() );
	}
	const bool opened = ImGui::BeginCombo( id, name.Length() == 0 ? none : gone ? va( "%s (nothing has that name)", name.c_str() ) : name.c_str(), ImGuiComboFlags_HeightLarge );
	if( gone )
	{
		ImGui::PopStyleColor();
	}
	if( opened )
	{
		if( ImGui::Selectable( none, name.Length() == 0 ) )
		{
			name.Clear();
		}
		ImGui::Separator();
		const idMapFile* map = document.Map();
		for( int i = 1; map != NULL && i < map->GetNumEntities(); i++ )
		{
			const char* other = map->GetEntity( i )->epairs.GetString( "name" );
			if( other[0] != '\0' && CanBeWatched( map->GetEntity( i ) ) && ImGui::Selectable( va( ICON_EYE "  %s", other ), name.Icmp( other ) == 0 ) )
			{
				name = other;
			}
		}
		if( ImGui::Selectable( ICON_PLUS "  A new camera, where I am" ) )
		{
			wantsNew = true;
		}
		UI::Tip( "Fly to what the screen should show first. The camera's own card moves it later" );
		ImGui::EndCombo();
	}
	return wantsNew;
}

bool DrawDoomCard( idMapEntity* ent )
{
	const doomCamera_t kind = KindOf( ent );
	if( kind == DOOM_NONE )
	{
		return false;
	}
	bool made = false;
	if( UI::BeginCard( kind == DOOM_ANIM ? "doomcamera" : "camera", ICON_EYE, "Camera", kind == DOOM_ANIM ? "A camera animation made in another program, as DOOM 3's cutscenes use." : "A camera that stays where it is, for the player to look through for a while." ) )
	{
		if( kind == DOOM_ANIM && !Load( ent ) )
		{
			UI::Hint( va( "%s.", framesError.c_str() ) );
		}
		else if( kind == DOOM_ANIM )
		{
			const int shots = Shots();
			ImGui::TextDisabled( "%.1f seconds, %d shot%s", frames[frames.Num() - 1].time / 1000.0f, shots, shots == 1 ? "" : "s" );
			if( ImGui::Button( watched.Num() > 0 ? ICON_STOP "  Stop" : ICON_PLAY "  Watch it" ) )
			{
				if( watched.Num() > 0 )
				{
					StopWatching();
				}
				else
				{
					Watch( frames );
				}
			}
			UI::Tip( "Plays it here, in the view" );
			if( ImGui::Button( ICON_EYE "  Make a cutscene of it" ) )
			{
				StopWatching();
				made = MakeCutscene( ent );
			}
			UI::Tip( "Then its views can be changed in the Cutscene panel. It keeps its name, so the level's script and triggers go on using it. Undo brings the animation back" );
		}
		else
		{
			if( ImGui::Button( ICON_EYE "  Look through it" ) )
			{
				Show( ViewOf( ent ) );
				view.camera.roll = 0.0f;
				view.camera.fov = 90.0f;
			}
			UI::Tip( "Takes you to where it is" );
			if( ImGui::Button( ICON_PICK "  Put it where I am" ) )
			{
				document.BeginChange( "Place the camera" );
				ent->epairs.Set( "origin", view.camera.origin.ToString( 2 ) );
				ent->epairs.Delete( "angle" );
				ent->epairs.Set( "rotation", idAngles( view.camera.pitch, view.camera.yaw, 0.0f ).ToMat3().ToString( 6 ) );
				document.EndChange();
			}
			UI::Tip( "Fly to what the player should see, then press this" );
			float fov = atof( KeyOf( ent, "fov", "90" ) );
			UI::FieldLabel( "Lens" );
			if( ImGui::DragFloat( "##fov", &fov, 0.5f, 5.0f, 150.0f, "%.0f degrees" ) )
			{
				ent->epairs.SetFloat( "fov", fov );
				document.EndChange();
			}
			if( ImGui::IsItemActivated() )
			{
				document.BeginChange( "Camera lens" );
			}
			if( ImGui::IsItemDeactivated() && !ImGui::IsItemDeactivatedAfterEdit() && document.IsChangeOpen() )
			{
				document.CancelChange();
			}
			UI::Tip( "How much it sees, in degrees across: low zooms in, high shows it all" );
			// without this, setting it off does nothing: only a script can use it
			bool trigger = atoi( KeyOf( ent, "trigger", "0" ) ) != 0;
			if( ImGui::Checkbox( "Shows when it's set off", &trigger ) )
			{
				document.BeginChange( "Shows when it's set off" );
				ent->epairs.Set( "trigger", trigger ? "1" : "0" );
				document.EndChange();
			}
			UI::Tip( "A button, a trigger zone or a rule shows it to the player, and setting it off again gives them their own view back. Off: only a script can show it" );
			if( UI::Depth() >= 1 )
			{
				PickThing( ent, "Looks at", "attachedView", "Where it faces", "Looks at %s", "Turns to keep a thing in the middle of the picture" );
				PickThing( ent, "Moves with", "attachedTo", "Stays where it is", "Is on %s", "The camera is where that thing is, and goes along with it" );
			}
		}
	}
	UI::EndCard();
	return made;
}

// the way of the selected animation; and the view, while one's watched
void DrawDoomInView( void ( *line )( const idVec3& a, const idVec3& b, unsigned int color, float thickness ) )
{
	if( watched.Num() > 0 )
	{
		const int now = Sys_Milliseconds() - watchFrom;
		CameraPath::key_t at;
		if( now > watched[watched.Num() - 1].time || document.selection.Num() == 0 || !CameraPath::At( watched, now, at ) )
		{
			StopWatching();
		}
		else
		{
			Show( at );
		}
		return;
	}
	const idMapFile* map = document.Map();
	for( int i = 0; map != NULL && i < document.selection.Num(); i++ )
	{
		const int e = document.selection[i].entity;
		if( e <= 0 || e >= map->GetNumEntities() || KindOf( map->GetEntity( e ) ) != DOOM_ANIM || !Load( map->GetEntity( e ) ) )
		{
			continue;
		}
		const int step = Max( 1, frames.Num() / 400 );
		for( int f = step; f < frames.Num(); f += step )
		{
			bool cut = false;
			for( int c = f - step + 1; c <= f; c++ )
			{
				cut |= frames[c].ease == CameraPath::EASE_STEP;
			}
			if( !cut )
			{
				line( frames[f - step].origin, frames[f].origin, UI::AccentU32( 0.8f ), 2.0f );
			}
		}
		return;		// one at a time: a big level's are long
	}
}

void AddDoomProblems( const idMapFile* map, idList<Problems::problem_t>& out )
{
	for( int e = 1; map != NULL && e < map->GetNumEntities(); e++ )
	{
		const idMapEntity* ent = map->GetEntity( e );
		const char* watches = ent->epairs.GetString( "cameraTarget" );
		if( watches[0] != '\0' && map->FindEntity( watches ) == NULL )
		{
			Problems::problem_t& p = out.Alloc();
			p = Problems::problem_t();
			p.code = "screen_no_camera";
			p.where = Selection( e );
			p.subject = watches;
			p.text = va( "%s shows what the camera %s sees, and there's no such camera.", ent->epairs.GetString( "name" ), watches );
			p.next = "Pick another camera in its Screen card. Until then it's dark.";
		}
		if( KindOf( ent ) != DOOM_ANIM )
		{
			continue;
		}
		idStr file = AnimFile( ent );
		file.SetFileExtension( ".md5camera" );
		// one inside a glTF file is named by "anim" alone
		if( AnimFile( ent ).Length() > 0 && fileSystem->GetTimestamp( file ) == FILE_NOT_FOUND_TIMESTAMP )
		{
			Problems::problem_t& p = out.Alloc();
			p = Problems::problem_t();
			p.code = "camera_missing_file";
			p.where = Selection( e );
			p.subject = file;
			p.text = va( "The camera %s plays %s, which isn't in the project.", ent->epairs.GetString( "name" ), file.c_str() );
			p.next = "Put the file back, or make a cutscene for it instead (Logic > Cutscene). The level won't start without it.";
		}
	}
}

/*
	editorDoomCamera [name] [cutscene | at <ms>]: what a DOOM 3 camera does, for tests. all: reads every
	animation in the level, and says how well a cutscene follows each
*/
void EditorDoomCamera_f( const idCmdArgs& args )
{
	idMapFile* map = document.Map();
	const bool all = args.Argc() >= 2 && idStr::Icmp( args.Argv( 1 ), "all" ) == 0;
	for( int e = 1; map != NULL && e < map->GetNumEntities(); e++ )
	{
		idMapEntity* ent = map->GetEntity( e );
		const char* name = ent->epairs.GetString( "name" );
		const doomCamera_t kind = KindOf( ent );
		if( kind == DOOM_NONE || !( all || ( args.Argc() >= 2 && idStr::Icmp( args.Argv( 1 ), name ) == 0 ) ) )
		{
			continue;
		}
		if( kind == DOOM_VIEW )
		{
			const CameraPath::key_t key = ViewOf( ent );
			common->Printf( "camera %s: stays at %s, angles %s, lens %.0f%s\n", name, key.origin.ToString( 0 ), key.angles.ToString( 0 ), key.fov,
							atoi( KeyOf( ent, "trigger", "0" ) ) != 0 ? "" : ", only for scripts" );
			continue;
		}
		if( !Load( ent ) )
		{
			common->Printf( "camera %s: %s\n", name, framesError.c_str() );
			continue;
		}
		idList<CameraPath::key_t> views = frames;
		CameraPath::SimplifyShots( views, 1.0f, 0.5f );
		float off = 0.0f;
		float turn = 0.0f;
		for( int i = 0; i < frames.Num(); i++ )
		{
			// a shot's last frame is at the same moment as the next one's first
			CameraPath::key_t at;
			if( i + 1 < frames.Num() && frames[i + 1].ease == CameraPath::EASE_STEP )
			{
				continue;
			}
			CameraPath::At( views, frames[i].time, at );
			off = Max( off, ( at.origin - frames[i].origin ).Length() );
			const float together = idMath::ClampFloat( -1.0f, 1.0f, at.angles.ToForward() * frames[i].angles.ToForward() );
			turn = Max( turn, RAD2DEG( idMath::ACos( together ) ) );
		}
		common->Printf( "camera %s: %.2f s, %d frames, %d shots; as a cutscene %d views, within %.1f units and %.1f degrees\n", name,
						frames[frames.Num() - 1].time / 1000.0f, frames.Num(), Shots(), views.Num(), off, turn );
		if( args.Argc() >= 4 && idStr::Icmp( args.Argv( 2 ), "at" ) == 0 )
		{
			CameraPath::key_t at;
			CameraPath::At( frames, atoi( args.Argv( 3 ) ), at );
			common->Printf( "camera %s at %d ms: %s, angles %s, lens %.0f\n", name, atoi( args.Argv( 3 ) ), at.origin.ToString( 1 ), at.angles.ToString( 1 ), at.fov );
		}
		if( args.Argc() >= 3 && idStr::Icmp( args.Argv( 2 ), "cutscene" ) == 0 && MakeCutscene( ent ) )
		{
			document.selection.Set( Selection( IndexOf( ent ) ) );
			common->Printf( "camera %s: is a cutscene now\n", name );
		}
	}
}

} // namespace Cutscene
} // namespace DaedalusEditor

#endif // DAEDALUS_EDITOR
