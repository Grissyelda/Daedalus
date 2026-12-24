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
#include "EditorSounds.h"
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
static int					previewRevision = -1;	// things are shown where they'd be, in this revision of the level

// a thing being put where it should be at a time: it goes back to its place in the level afterwards
struct pose_t
{
	idStr					thing;			// "" when there's none
	int						time = 0;
	idDict					keys;			// as it was
	idList<idMapPrimitive*>	prims;
};
static pose_t				pose;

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
	for( int i = 0; i < document.selection.Num() && !Posing(); i++ )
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
	idList<CameraPath::track_t> tracks;
	CameraPath::ReadTracks( ent->epairs, tracks );
	return Max( Max( last, CameraPath::LastTime( views, tracks ) ), ( int )SEC2MS( ent->epairs.GetFloat( "length" ) ) );
}

static int ThingIndex( const char* name )
{
	const idMapFile* map = document.Map();
	for( int i = 1; map != NULL && name[0] != '\0' && i < map->GetNumEntities(); i++ )
	{
		if( idStr::Icmp( map->GetEntity( i )->epairs.GetString( "name" ), name ) == 0 )
		{
			return i;
		}
	}
	return -1;
}

static bool IsLight( const idMapEntity* ent )
{
	return idStr::Icmp( ent->epairs.GetString( "classname" ), "light" ) == 0;
}

static idVec3 Pivot( const idMapEntity* ent )
{
	idVec3 origin = ent->epairs.GetVector( "origin", "0 0 0" );
	idBounds bounds;
	if( ent->epairs.FindKey( "origin" ) == NULL && EntityBounds( ent, bounds ) )
	{
		origin = bounds.GetCenter();
	}
	return origin;
}

static CameraPath::key_t StartOf( const CameraPath::track_t& track )
{
	CameraPath::key_t start;
	const int e = ThingIndex( track.thing );
	if( track.kind == CameraPath::TRACK_LIGHT && e > 0 )
	{
		start.origin = document.Map()->GetEntity( e )->epairs.GetVector( "_color", "1 1 1" );
	}
	return start;
}

// where a thing a view looks at is, at the panel's time
static bool LookPlace( const char* thing, idVec3& at )
{
	const idMapFile* map = document.Map();
	if( idStr::Icmp( thing, "player" ) == 0 )
	{
		for( int i = 1; map != NULL && i < map->GetNumEntities(); i++ )
		{
			if( idStr::Icmp( map->GetEntity( i )->epairs.GetString( "classname" ), "info_player_start" ) == 0 )
			{
				at = map->GetEntity( i )->epairs.GetVector( "origin" ) + idVec3( 0.0f, 0.0f, 68.0f );
				return true;
			}
		}
		return false;
	}
	const int e = ThingIndex( thing );
	if( e < 0 )
	{
		return false;
	}
	idBounds bounds;
	at = EntityBounds( map->GetEntity( e ), bounds ) ? bounds.GetCenter() : Pivot( map->GetEntity( e ) );
	const int c = FindIndex( current );
	if( c > 0 )
	{
		idList<CameraPath::track_t> tracks;
		CameraPath::ReadTracks( map->GetEntity( c )->epairs, tracks );
		for( int i = 0; i < tracks.Num(); i++ )
		{
			const CameraPath::key_t start = StartOf( tracks[i] );
			CameraPath::key_t now;
			if( tracks[i].kind == CameraPath::TRACK_THING && tracks[i].thing.Icmp( thing ) == 0 && CameraPath::TrackAt( tracks[i], strip.playhead, &start, now ) )
			{
				at += now.origin;
			}
		}
	}
	return true;
}

// how far a thing a view rides on has gone by a time (the panel's, unless moveTime says another)
static int moveTime = -1;

static bool MovePlace( const char* thing, idVec3& pivot, idVec3& moved, idMat3& turned )
{
	const int e = ThingIndex( thing );
	if( e < 0 )
	{
		return false;
	}
	pivot = Pivot( document.Map()->GetEntity( e ) );
	moved.Zero();
	turned.Identity();
	const int c = FindIndex( current );
	idList<CameraPath::track_t> tracks;
	if( c > 0 )
	{
		CameraPath::ReadTracks( document.Map()->GetEntity( c )->epairs, tracks );
	}
	for( int i = 0; i < tracks.Num(); i++ )
	{
		const CameraPath::key_t start;
		CameraPath::key_t now;
		if( tracks[i].kind == CameraPath::TRACK_THING && tracks[i].thing.Icmp( thing ) == 0 && CameraPath::TrackAt( tracks[i], moveTime >= 0 ? moveTime : strip.playhead, &start, now ) )
		{
			moved = now.origin;
			turned = now.angles.ToMat3();
		}
	}
	return true;
}

// a view as it's seen at its own time, with what it rides on where it is then; and the way back, to be kept
static CameraPath::key_t Seen( const CameraPath::key_t& key, bool back = false )
{
	idVec3 pivot, moved;
	idMat3 turned;
	moveTime = key.time;
	const bool rides = key.ride.Length() > 0 && MovePlace( key.ride, pivot, moved, turned );
	moveTime = -1;
	if( !rides )
	{
		return key;
	}
	return back ? CameraPath::Unride( key, pivot, moved, turned ) : CameraPath::Ride( key, pivot, moved, turned );
}

// one undo step
static void SetTracks( idMapEntity* ent, idList<CameraPath::track_t>& tracks, const char* label )
{
	document.BeginChange( label );
	CameraPath::WriteTracks( ent->epairs, tracks );
	document.EndChange();
}

static CameraPath::track_t& TrackFor( idList<CameraPath::track_t>& tracks, CameraPath::trackKind_t kind, const char* thing )
{
	for( int i = 0; i < tracks.Num(); i++ )
	{
		if( tracks[i].kind == kind && tracks[i].thing.Icmp( thing ) == 0 )
		{
			return tracks[i];
		}
	}
	CameraPath::track_t& track = tracks.Alloc();
	track = CameraPath::track_t();
	track.kind = kind;
	track.thing = thing;
	return track;
}

static int KeyAt( const idList<CameraPath::key_t>& keys, int time )
{
	for( int i = 0; i < keys.Num(); i++ )
	{
		if( abs( keys[i].time - time ) < Timeline::SNAP_MS / 2 )
		{
			return i;
		}
	}
	return -1;
}

// a key at a time, in place of one that's there
static void PutKey( idList<CameraPath::key_t>& keys, CameraPath::key_t key, bool gently )
{
	const int there = KeyAt( keys, key.time );
	if( there >= 0 )
	{
		key.time = keys[there].time;
		key.ease = keys[there].ease;
		keys[there] = key;
		return;
	}
	CameraPath::AddKey( keys, key, gently );
}

static void PutThing( idMapEntity* ent, const char* thing, int time, const idVec3& moved, const idAngles& turned )
{
	idList<CameraPath::track_t> tracks;
	CameraPath::ReadTracks( ent->epairs, tracks );
	CameraPath::key_t key;
	key.time = Max( time, 0 );
	key.origin = moved;
	key.angles = turned;
	PutKey( TrackFor( tracks, CameraPath::TRACK_THING, thing ).keys, key, true );
	SetTracks( ent, tracks, "Move a thing in a cutscene" );
	Help::Event( "cutscene.thing" );
}

static void PutLight( idMapEntity* ent, const char* thing, int time, const idVec3& color )
{
	idList<CameraPath::track_t> tracks;
	CameraPath::ReadTracks( ent->epairs, tracks );
	CameraPath::key_t key;
	key.time = Max( time, 0 );
	key.origin = color;
	PutKey( TrackFor( tracks, CameraPath::TRACK_LIGHT, thing ).keys, key, false );
	SetTracks( ent, tracks, "Change a light in a cutscene" );
	Help::Event( "cutscene.light" );
}

// a sound starts here; one that's in it already gets this loud here
static void PutSound( idMapEntity* ent, const char* shader, int time, float loud )
{
	idList<CameraPath::track_t> tracks;
	CameraPath::ReadTracks( ent->epairs, tracks );
	CameraPath::key_t key;
	key.time = Max( time, 0 );
	key.origin.x = loud;
	PutKey( TrackFor( tracks, CameraPath::TRACK_SOUND, shader ).keys, key, false );
	SetTracks( ent, tracks, "Sound in a cutscene" );
	Help::Event( "cutscene.sound" );
}

// two seconds of getting quieter, from here
static void FadeSoundOut( idMapEntity* ent, const char* shader, int time )
{
	idList<CameraPath::track_t> tracks;
	CameraPath::ReadTracks( ent->epairs, tracks );
	idList<CameraPath::key_t>& keys = TrackFor( tracks, CameraPath::TRACK_SOUND, shader ).keys;
	CameraPath::key_t key;
	if( !CameraPath::At( keys, time, key ) )
	{
		return;
	}
	key.time = Max( time, keys[0].time );
	key.ease = CameraPath::EASE_LINEAR;
	for( int i = keys.Num() - 1; i >= 0; i-- )
	{
		if( keys[i].time > key.time )
		{
			keys.RemoveIndex( i );		// what it did later makes way
		}
	}
	PutKey( keys, key, false );
	key.time += 2000;
	key.origin.x = 0.0f;
	PutKey( keys, key, false );
	SetTracks( ent, tracks, "Fade a sound out" );
}

/*
===============================================================================

	What's heard while the panel plays: each sound from its start, on an emitter of our own

===============================================================================
*/

static idSoundEmitter*		emitter = NULL;
static idStrList			heard;			// the sounds playing on it, by channel

static void Quiet()
{
	if( emitter != NULL )
	{
		emitter->StopSound( SCHANNEL_ANY );
	}
	heard.Clear();
}

static void Hear( const idMapEntity* ent )
{
	idSoundWorld* world = common->MenuSW();
	if( !strip.playing || world == NULL )
	{
		if( heard.Num() > 0 )
		{
			Quiet();
		}
		return;
	}
	idList<CameraPath::track_t> tracks;
	CameraPath::ReadTracks( ent->epairs, tracks );
	for( int i = 0; i < tracks.Num(); i++ )
	{
		float decibels;
		if( tracks[i].kind != CameraPath::TRACK_SOUND || !CameraPath::SoundAt( tracks[i], strip.playhead, decibels ) )
		{
			continue;
		}
		const idSoundShader* shader = declManager->FindSound( tracks[i].thing );
		int channel = heard.FindIndex( tracks[i].thing );
		if( channel < 0 )
		{
			// there's no starting in the middle of one: it's heard when the time goes past its start
			if( shader == NULL || strip.playhead > tracks[i].keys[0].time + 250 )
			{
				continue;
			}
			if( emitter == NULL )
			{
				emitter = world->AllocSoundEmitter();
			}
			channel = heard.Append( tracks[i].thing );
			emitter->StartSound( shader, SCHANNEL_ONE + channel, 0.0f, SSF_GLOBAL );
		}
		if( shader != NULL )
		{
			emitter->FadeSound( SCHANNEL_ONE + channel, shader->GetParms()->volume + decibels, 0.0f );
		}
	}
}

// a second of fading, to black or back from it
static void PutFade( idMapEntity* ent, int time, bool out )
{
	idList<CameraPath::track_t> tracks;
	CameraPath::ReadTracks( ent->epairs, tracks );
	idList<CameraPath::key_t>& keys = TrackFor( tracks, CameraPath::TRACK_FADE, "" ).keys;
	CameraPath::key_t key;
	key.time = Max( time, 0 );
	key.angles.pitch = out ? 0.0f : 1.0f;
	PutKey( keys, key, false );
	key.time += 1000;
	key.angles.pitch = out ? 1.0f : 0.0f;
	PutKey( keys, key, false );
	SetTracks( ent, tracks, out ? "Fade to black" : "Fade in" );
	Help::Event( "cutscene.fade" );
}

// things and lights as they are at the playhead
static void ShowThings( const idMapEntity* ent )
{
	idList<CameraPath::track_t> tracks;
	CameraPath::ReadTracks( ent->epairs, tracks );
	for( int i = 0; i < tracks.Num(); i++ )
	{
		const int e = ThingIndex( tracks[i].thing );
		const CameraPath::key_t start = StartOf( tracks[i] );
		CameraPath::key_t now;
		if( e < 0 || tracks[i].kind == CameraPath::TRACK_FADE || tracks[i].kind == CameraPath::TRACK_SOUND || !CameraPath::TrackAt( tracks[i], strip.playhead, &start, now ) )
		{
			continue;
		}
		// a light that moves and changes colour has two tracks: both at once
		CameraPath::key_t moved;
		idVec3 color;
		bool colored = false;
		for( int t = 0; t < tracks.Num(); t++ )
		{
			if( tracks[t].thing.Icmp( tracks[i].thing ) == 0 )
			{
				const CameraPath::key_t from = StartOf( tracks[t] );
				CameraPath::key_t at;
				CameraPath::TrackAt( tracks[t], strip.playhead, &from, at );
				if( tracks[t].kind == CameraPath::TRACK_LIGHT )
				{
					color = at.origin;
					colored = true;
				}
				else if( tracks[t].kind == CameraPath::TRACK_THING )
				{
					moved = at;
				}
			}
		}
		view.Preview( e, Pivot( document.Map()->GetEntity( e ) ), moved.origin, moved.angles.ToMat3(), colored ? &color : NULL );
		previewRevision = document.Revision();
	}
}

static void HideThings()
{
	if( previewRevision == document.Revision() )
	{
		view.ClearPreview();
	}
	previewRevision = -1;
}

/*
===============================================================================

	Putting a thing where it should be at a time: it's moved with the ordinary tools,
	and what's kept is how far it went. The level gets it back as it was

===============================================================================
*/

static void ForgetPose()
{
	pose.prims.DeleteContents( true );
	pose = pose_t();
}

static void PutBack( idMapEntity* thing )
{
	thing->epairs = pose.keys;
	for( int i = 0; i < pose.prims.Num() && i < thing->GetNumPrimitives(); i++ )
	{
		if( pose.prims[i]->GetType() == idMapPrimitive::TYPE_PATCH )
		{
			document.SetPatchGeometry( ThingIndex( pose.thing ), i, static_cast<const idMapPatch*>( pose.prims[i] ) );
		}
		else if( pose.prims[i]->GetType() == idMapPrimitive::TYPE_BRUSH )
		{
			document.SetBrushGeometry( ThingIndex( pose.thing ), i, static_cast<const idMapBrush*>( pose.prims[i] ) );
		}
	}
}

// brush things are stored already turned: how two of a brush's faces went says how far
static idMat3 TurnOf( const idMapEntity* thing )
{
	if( thing->GetNumPrimitives() == 0 )
	{
		idMat3 before, after;
		idMapEntity was;
		was.epairs = pose.keys;
		EntityAxis( &was, before );
		EntityAxis( thing, after );
		return before.Transpose() * after;
	}
	for( int p = 0; p < pose.prims.Num() && p < thing->GetNumPrimitives(); p++ )
	{
		if( pose.prims[p]->GetType() != idMapPrimitive::TYPE_BRUSH || thing->GetPrimitive( p )->GetType() != idMapPrimitive::TYPE_BRUSH )
		{
			continue;
		}
		const idMapBrush* was = static_cast<const idMapBrush*>( pose.prims[p] );
		const idMapBrush* now = static_cast<const idMapBrush*>( thing->GetPrimitive( p ) );
		for( int s = 1; s < was->GetNumSides() && was->GetNumSides() == now->GetNumSides(); s++ )
		{
			const idMapBrush* brushes[2] = { was, now };
			idMat3 frames[2];
			bool good = true;
			for( int b = 0; b < 2; b++ )
			{
				frames[b][0] = brushes[b]->GetSide( 0 )->GetPlane().Normal();
				frames[b][2] = frames[b][0].Cross( brushes[b]->GetSide( s )->GetPlane().Normal() );
				good &= frames[b][2].Normalize() > 0.1f;
				frames[b][1] = frames[b][2].Cross( frames[b][0] );
			}
			if( good )
			{
				return frames[0].Transpose() * frames[1];
			}
		}
	}
	return mat3_identity;
}

static void StartPose( idMapEntity* ent, int thingIndex, int time )
{
	idMapEntity* thing = document.Map()->GetEntity( thingIndex );
	if( thing->epairs.GetString( "name" )[0] == '\0' )
	{
		document.BeginChange( "Name it" );
		thing->epairs.Set( "name", document.Map()->GetUniqueEntityName( thing->epairs.GetString( "classname" ) ) );
		document.EndChange();
	}
	HideThings();
	ForgetPose();
	document.BeginSteps();
	pose.thing = thing->epairs.GetString( "name" );
	pose.time = Max( time, 0 );
	pose.keys = thing->epairs;
	for( int i = 0; i < thing->GetNumPrimitives(); i++ )
	{
		pose.prims.Append( CopyPrimitive( thing->GetPrimitive( i ) ) );
	}
	strip.playing = false;
	strip.playhead = pose.time;
	document.selection.Set( Selection( thingIndex ) );
	// it starts from where it is at that time
	idList<CameraPath::track_t> tracks;
	CameraPath::ReadTracks( ent->epairs, tracks );
	for( int i = 0; i < tracks.Num(); i++ )
	{
		const CameraPath::key_t start = StartOf( tracks[i] );
		CameraPath::key_t now;
		if( tracks[i].kind == CameraPath::TRACK_THING && tracks[i].thing.Icmp( pose.thing ) == 0 && CameraPath::TrackAt( tracks[i], pose.time, &start, now )
				&& ( !now.origin.Compare( vec3_origin, 0.01f ) || !now.angles.Compare( ang_zero, 0.01f ) ) )
		{
			const idVec3 pivot = Pivot( thing );
			// MulPoint's matrices are the other way round from a row vector's
			const idMat3 axis = now.angles.ToMat3();
			document.BeginChange( "Place it for a cutscene" );
			TransformEntityBy( thing, axis.Transpose(), pivot + now.origin - axis * pivot, document.textureLock );
			document.EndChange();
		}
	}
}

static void EndPose( idMapEntity* ent, bool keep )
{
	// undone past where it began, or another level: there's nothing to put back
	const int e = document.InSteps() ? ThingIndex( pose.thing ) : -1;
	if( e > 0 )
	{
		idMapEntity* thing = document.Map()->GetEntity( e );
		idMapEntity was;
		was.epairs = pose.keys;
		const idVec3 moved = Pivot( thing ) - Pivot( &was );
		idAngles turned = TurnOf( thing ).ToAngles();
		turned.Normalize180();
		document.BeginChange( keep ? "Move a thing in a cutscene" : "Put it back" );
		PutBack( thing );
		if( keep )
		{
			idList<CameraPath::track_t> tracks;
			CameraPath::ReadTracks( ent->epairs, tracks );
			CameraPath::key_t key;
			key.time = pose.time;
			key.origin = moved;
			key.angles = turned;
			PutKey( TrackFor( tracks, CameraPath::TRACK_THING, pose.thing ).keys, key, true );
			CameraPath::WriteTracks( ent->epairs, tracks );
			Help::Event( "cutscene.thing" );
		}
		document.EndChange();
		document.EndSteps( "Move a thing in a cutscene" );
	}
	document.selection.Set( Selection( FindIndex( current ) ) );
	ForgetPose();
}

bool Posing()
{
	return pose.thing.Length() > 0 && document.InSteps();
}

void FinishPose()
{
	const int e = FindIndex( current );
	if( Posing() && e > 0 )
	{
		EndPose( document.Map()->GetEntity( e ), true );
	}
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
	const int cutscene = FindIndex( current );
	if( cutscene > 0 )
	{
		ShowThings( document.Map()->GetEntity( cutscene ) );
	}
	if( !CameraPath::AtLooking( views, strip.playhead, LookPlace, MovePlace, at ) )
	{
		return;
	}
	view.camera.origin = at.origin;
	view.camera.pitch = at.angles.pitch;
	view.camera.yaw = at.angles.yaw;
	view.camera.roll = at.angles.roll;
	view.camera.fov = at.fov;
}

static void EndPose( idMapEntity* ent, bool keep );

void Leave()
{
	if( Posing() && FindIndex( current ) > 0 )
	{
		EndPose( document.Map()->GetEntity( FindIndex( current ) ), false );
	}
	view.camera.roll = 0.0f;
	view.camera.fov = 90.0f;
	Quiet();
	StopWatching();
	HideThings();
	ForgetPose();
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
	CameraPath::AddKey( views, key, views.Num() > 0 );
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
	key.look = views[index].look;
	key.ride = views[index].ride;
	views[index] = Seen( key, true );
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

// a sound as the Content panel calls it
static idStr SoundWords( const char* shader )
{
	idStr name = shader;
	name.StripLeadingOnce( "imported/" );
	return name;
}

static idStr TrackWords( const CameraPath::track_t& track )
{
	if( track.kind == CameraPath::TRACK_SOUND )
	{
		return idStr( va( "Sound: %s", SoundWords( track.thing ).c_str() ) );
	}
	return track.kind == CameraPath::TRACK_FADE ? idStr( "Fade" ) : idStr( va( track.kind == CameraPath::TRACK_LIGHT ? "%s's colour" : "%s moves", track.thing.c_str() ) );
}

// a thing's row begins with where it starts, which isn't a key of its own
static bool ShowsStart( const CameraPath::track_t& track )
{
	return ( track.kind == CameraPath::TRACK_THING || track.kind == CameraPath::TRACK_LIGHT ) && track.keys.Num() > 0 && track.keys[0].time > 0;
}

static void Tracks( const idList<CameraPath::key_t>& views, const idList<CameraPath::track_t>& things, const idList<Rules::do_t>& dos, idList<Timeline::track_t>& tracks )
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
	for( int i = 0; i < things.Num(); i++ )
	{
		Timeline::track_t& track = tracks.Alloc();
		track = Timeline::track_t();
		track.label = TrackWords( things[i] );
		Timeline::key_t key;
		if( ShowsStart( things[i] ) )
		{
			key.value = "as it is in the level";
			track.keys.Append( key );
		}
		for( int k = 0; k < things[i].keys.Num(); k++ )
		{
			const CameraPath::key_t& from = things[i].keys[k];
			key.time = from.time;
			key.ease = ( Timeline::ease_t )from.ease;
			if( things[i].kind == CameraPath::TRACK_FADE )
			{
				key.value = va( "%d%% covered", idMath::Ftoi( from.angles.pitch * 100.0f + 0.5f ) );
			}
			else if( things[i].kind == CameraPath::TRACK_SOUND )
			{
				key.value = va( "%s, %d%% loud", k == 0 ? "starts" : "then", idMath::Ftoi( from.origin.x * 100.0f + 0.5f ) );
			}
			else if( things[i].kind == CameraPath::TRACK_LIGHT )
			{
				key.value = va( "red %.2f green %.2f blue %.2f", from.origin.x, from.origin.y, from.origin.z );
			}
			else
			{
				key.value = va( "moved %.0f %.0f %.0f", from.origin.x, from.origin.y, from.origin.z );
				if( !from.angles.Compare( ang_zero, 0.01f ) )
				{
					key.value += va( ", turned %.0f", from.angles.yaw );
				}
			}
			track.keys.Append( key );
		}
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

// what was done on a thing's, a light's or the fade's row
static void ApplyTrack( idMapEntity* ent, const Timeline::edit_t& edit, const idList<CameraPath::key_t>& views, idList<CameraPath::track_t>& tracks, int index )
{
	CameraPath::track_t& track = tracks[index];
	const int k = edit.key - ( ShowsStart( track ) ? 1 : 0 );
	if( edit.kind == Timeline::EDIT_ADD )
	{
		// as it is at that time, to change from there
		const CameraPath::key_t start = StartOf( track );
		CameraPath::key_t key;
		if( KeyAt( track.keys, edit.time ) < 0 && CameraPath::TrackAt( track, edit.time, track.kind == CameraPath::TRACK_FADE || track.kind == CameraPath::TRACK_SOUND ? NULL : &start, key ) )
		{
			key.time = edit.time;
			CameraPath::AddKey( track.keys, key, track.kind == CameraPath::TRACK_THING );
			SetTracks( ent, tracks, "Add key" );
		}
		return;
	}
	if( edit.kind == Timeline::EDIT_PICK )
	{
		strip.playhead = k >= 0 && k < track.keys.Num() ? track.keys[k].time : 0;
		Look( views );
		return;
	}
	if( k < 0 || k >= track.keys.Num() )
	{
		return;
	}
	if( edit.kind == Timeline::EDIT_MOVE )
	{
		track.keys[k].time = Max( edit.time, 0 );
		strip.playhead = track.keys[k].time;
		strip.key = -1;
		SetTracks( ent, tracks, "Move in time" );
	}
	else if( edit.kind == Timeline::EDIT_REMOVE )
	{
		track.keys.RemoveIndex( k );
		strip.key = -1;
		SetTracks( ent, tracks, "Delete key" );
	}
	else if( edit.kind == Timeline::EDIT_EASE )
	{
		track.keys[k].ease = ( CameraPath::ease_t )edit.ease;
		SetTracks( ent, tracks, "Ease" );
	}
}

static void Apply( idMapEntity* ent, const Timeline::edit_t& edit, idList<CameraPath::key_t>& views, idList<CameraPath::track_t>& things, const idList<Rules::do_t>& dos )
{
	if( edit.track > 0 && edit.track <= things.Num() && edit.kind != Timeline::EDIT_SCRUB )
	{
		ApplyTrack( ent, edit, views, things, edit.track - 1 );
		return;
	}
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
	const int d = edit.track - 1 - things.Num();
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

// a view rides on a thing (or on none), and looks the same as before at its own time
static void SetRide( idMapEntity* ent, idList<CameraPath::key_t>& views, int index, const char* ride )
{
	CameraPath::key_t seen = Seen( views[index] );
	seen.ride = ride;
	views[index] = Seen( seen, true );
	SetViews( ent, views, "Moves with" );
	Look( views );
	Help::Event( "cutscene.ride" );
}

// the next control beside the last, or below when it doesn't fit there
static void OnSameLine( float width )
{
	if( ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + width <= ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x )
	{
		ImGui::SameLine();
	}
}

// the settings of the view under the playhead
static void DrawViewSettings( idMapEntity* ent, idList<CameraPath::key_t>& views, int index )
{
	CameraPath::key_t& key = views[index];
	const float width = ImGui::GetFontSize() * 6.0f;
	if( index > 0 )
	{
		OnSameLine( width * 1.4f );
		bool cut = key.ease == CameraPath::EASE_STEP;
		if( ImGui::Checkbox( "Cut to it", &cut ) )
		{
			key.ease = cut ? CameraPath::EASE_STEP : CameraPath::EASE_INOUT;
			SetViews( ent, views, "Cut" );
		}
		UI::Tip( "Jump to this view, instead of moving there from the one before" );
	}
	OnSameLine( width * 1.8f );
	ImGui::SetNextItemWidth( width * 1.8f );
	const idStr looks = key.look.IsEmpty() ? idStr( "Looks where you did" ) : idStr( va( "Looks at %s", key.look.Icmp( "player" ) == 0 ? "the player" : key.look.c_str() ) );
	if( ImGui::BeginCombo( "##look", looks, ImGuiComboFlags_HeightLarge ) )
	{
		idStr picked = key.look;
		if( ImGui::Selectable( "Looks where you did", key.look.IsEmpty() ) )
		{
			picked = "";
		}
		if( ImGui::Selectable( "Looks at the player", key.look.Icmp( "player" ) == 0 ) )
		{
			picked = "player";
		}
		ImGui::Separator();
		const idMapFile* map = document.Map();
		for( int i = 1; i < map->GetNumEntities(); i++ )
		{
			const char* name = map->GetEntity( i )->epairs.GetString( "name" );
			if( name[0] != '\0' && !IsCutscene( map->GetEntity( i ) ) && ImGui::Selectable( name, key.look.Icmp( name ) == 0 ) )
			{
				picked = name;
			}
		}
		ImGui::EndCombo();
		if( picked.Icmp( key.look ) != 0 )
		{
			key.look = picked;
			SetViews( ent, views, "Look at" );
			Look( views );
		}
	}
	UI::Tip( "Keeps something in the middle of the picture, wherever it and the camera go" );
	if( UI::Depth() < 1 )
	{
		return;
	}
	OnSameLine( width * 1.8f );
	ImGui::SetNextItemWidth( width * 1.8f );
	const idStr rides = key.ride.IsEmpty() ? idStr( "Stays where you put it" ) : idStr( va( "Moves with %s", key.ride.c_str() ) );
	if( ImGui::BeginCombo( "##ride", rides, ImGuiComboFlags_HeightLarge ) )
	{
		bool picked = ImGui::Selectable( "Stays where you put it", key.ride.IsEmpty() );
		idStr ride;
		ImGui::Separator();
		const idMapFile* map = document.Map();
		for( int i = 1; i < map->GetNumEntities(); i++ )
		{
			const char* name = map->GetEntity( i )->epairs.GetString( "name" );
			if( name[0] != '\0' && !IsCutscene( map->GetEntity( i ) ) && idStr::Icmp( map->GetEntity( i )->epairs.GetString( "classname" ), "info_player_start" ) != 0
					&& ImGui::Selectable( name, key.ride.Icmp( name ) == 0 ) )
			{
				ride = name;
				picked = true;
			}
		}
		ImGui::EndCombo();
		if( picked && ride.Icmp( key.ride ) != 0 )
		{
			SetRide( ent, views, index, ride );
		}
	}
	UI::Tip( "The camera goes along with a thing, as if it were fixed to it: a lift, a door, a cart. Give the next view the same one, and it rides all the way between them" );
	// drags try the value out in the view, and keep it when let go. On a line of their own when there's no room
	OnSameLine( width * ( UI::Depth() >= 2 ? 6.7f : 2.1f ) );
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

static void Bracket( const char* label )
{
	if( ImGui::IsItemActivated() )
	{
		document.BeginChange( label );
	}
	if( ImGui::IsItemDeactivated() && !ImGui::IsItemDeactivatedAfterEdit() && document.IsChangeOpen() )
	{
		document.CancelChange();
	}
}

// the settings of the key picked on a thing's, a light's or the fade's row
static void DrawKeySettings( idMapEntity* ent, idList<CameraPath::track_t>& tracks, int index, int k )
{
	CameraPath::track_t& track = tracks[index];
	CameraPath::key_t& key = track.keys[k];
	const float width = ImGui::GetFontSize() * 9.0f;
	const char* label = "Change a key";
	bool changed = false;
	ImGui::PushID( index * 1000 + k );
	if( track.kind == CameraPath::TRACK_THING )
	{
		if( ImGui::Button( va( ICON_MOVE "  Change where %s is", track.thing.c_str() ) ) && ThingIndex( track.thing ) > 0 )
		{
			StartPose( ent, ThingIndex( track.thing ), key.time );
			ImGui::PopID();
			return;
		}
		if( UI::Depth() >= 1 )
		{
			ImGui::SameLine();
			ImGui::SetNextItemWidth( width * 1.6f );
			changed |= ImGui::DragFloat3( "##moved", key.origin.ToFloatPtr(), 1.0f, 0.0f, 0.0f, "%.0f" );
			Bracket( label );
			UI::Tip( "How far it is from its place in the level" );
			ImGui::SameLine();
			ImGui::SetNextItemWidth( width * ( UI::Depth() >= 2 ? 1.6f : 0.8f ) );
			if( UI::Depth() >= 2 )
			{
				changed |= ImGui::DragFloat3( "##turned", &key.angles.pitch, 1.0f, -360.0f, 360.0f, "%.0f deg" );
			}
			else
			{
				changed |= ImGui::DragFloat( "##turned", &key.angles.yaw, 1.0f, -360.0f, 360.0f, "Turned %.0f" );
			}
			Bracket( label );
			UI::Tip( "How far it's turned from how it stands in the level" );
		}
	}
	else if( track.kind == CameraPath::TRACK_LIGHT )
	{
		ImGui::SetNextItemWidth( width * 1.6f );
		changed |= ImGui::ColorEdit3( "##colour", key.origin.ToFloatPtr(), ImGuiColorEditFlags_Float | ImGuiColorEditFlags_HDR | ( UI::Depth() == 0 ? ImGuiColorEditFlags_NoInputs : 0 ) );
		Bracket( label );
		UI::Tip( "The light's colour then. Black is off" );
		ImGui::SameLine();
		if( ImGui::Button( "Off" ) )
		{
			key.origin.Zero();
			SetTracks( ent, tracks, "Light off" );
		}
	}
	else if( track.kind == CameraPath::TRACK_SOUND )
	{
		ImGui::SetNextItemWidth( width );
		float percent = key.origin.x * 100.0f;
		if( ImGui::SliderFloat( "##loud", &percent, 0.0f, 100.0f, "%.0f%% loud" ) )
		{
			key.origin.x = percent / 100.0f;
			changed = true;
		}
		Bracket( label );
		UI::Tip( k == 0 ? "How loud it starts" : "How loud it is by then. It changes evenly from the mark before" );
		OnSameLine( ImGui::GetFontSize() * 10.0f );
		if( ImGui::Button( "Fade out from here" ) )
		{
			const idStr shader = track.thing;
			FadeSoundOut( ent, shader, key.time );
			ImGui::PopID();
			return;
		}
	}
	else
	{
		changed |= ImGui::ColorEdit3( "##colour", key.origin.ToFloatPtr(), ImGuiColorEditFlags_Float | ImGuiColorEditFlags_NoInputs );
		Bracket( label );
		UI::Tip( "The colour it fades to" );
		ImGui::SameLine();
		ImGui::SetNextItemWidth( width );
		float percent = key.angles.pitch * 100.0f;
		if( ImGui::SliderFloat( "##covered", &percent, 0.0f, 100.0f, "%.0f%% covered" ) )
		{
			key.angles.pitch = percent / 100.0f;
			changed = true;
		}
		Bracket( label );
	}
	if( changed )
	{
		CameraPath::WriteTracks( ent->epairs, tracks );
		document.EndChange();
	}
	ImGui::PopID();
}

// "Something else": what can change besides the camera
static void DrawAddMenu( idMapEntity* ent )
{
	if( ImGui::Button( ICON_PLUS "  Something else" ) )
	{
		ImGui::OpenPopup( "cutscene_more" );
	}
	UI::Mark( "cutscene_more" );
	UI::Tip( "Move a thing, change a light, play a sound, or fade the picture, at this time" );
	if( !ImGui::BeginPopup( "cutscene_more" ) )
	{
		return;
	}
	const idMapFile* map = document.Map();
	const int time = strip.playhead;
	ImGui::TextDisabled( "At %.2f s", time / 1000.0f );
	if( ImGui::BeginMenu( ICON_MOVE "  Move a thing" ) )
	{
		for( int i = 1; i < map->GetNumEntities(); i++ )
		{
			const idMapEntity* thing = map->GetEntity( i );
			const char* name = thing->epairs.GetString( "name" );
			if( name[0] != '\0' && !IsCutscene( thing ) && idStr::Icmp( thing->epairs.GetString( "classname" ), "info_player_start" ) != 0 && ImGui::MenuItem( name ) )
			{
				StartPose( ent, i, time );
				break;
			}
		}
		ImGui::EndMenu();
	}
	if( ImGui::BeginMenu( ICON_LIGHT "  Change a light" ) )
	{
		for( int i = 1; i < map->GetNumEntities(); i++ )
		{
			const idMapEntity* thing = map->GetEntity( i );
			const char* name = thing->epairs.GetString( "name" );
			if( name[0] != '\0' && IsLight( thing ) && ImGui::MenuItem( name ) )
			{
				PutLight( ent, name, time, thing->epairs.GetVector( "_color", "1 1 1" ) );
				break;
			}
		}
		ImGui::EndMenu();
	}
	if( ImGui::BeginMenu( ICON_PLAY "  Play a sound or music" ) )
	{
		const idList<Sounds::sound_t>& sounds = Sounds::List();
		for( int i = 0; i < sounds.Num(); i++ )
		{
			if( ImGui::MenuItem( sounds[i].name ) )
			{
				PutSound( ent, Sounds::ShaderName( sounds[i].name ), time, 1.0f );
				break;
			}
		}
		if( sounds.Num() == 0 )
		{
			ImGui::TextDisabled( "No sounds of your own yet: drop a .wav or .ogg on the window" );
		}
		// the game's own, by name
		if( UI::Depth() >= 1 )
		{
			static char filter[64] = "";
			ImGui::Separator();
			ImGui::SetNextItemWidth( ImGui::GetFontSize() * 14.0f );
			ImGui::InputTextWithHint( "##find", "Find any sound by name", filter, sizeof( filter ) );
			int found = 0;
			for( int i = 0; filter[0] != '\0' && i < declManager->GetNumDecls( DECL_SOUND ) && found < 20; i++ )
			{
				const idDecl* decl = declManager->DeclByIndex( DECL_SOUND, i, false );
				if( decl != NULL && idStr::FindText( decl->GetName(), filter, false ) >= 0 )
				{
					found++;
					if( ImGui::MenuItem( decl->GetName() ) )
					{
						PutSound( ent, decl->GetName(), time, 1.0f );
						filter[0] = '\0';
						break;
					}
				}
			}
		}
		ImGui::EndMenu();
	}
	{
		idList<CameraPath::track_t> tracks;
		CameraPath::ReadTracks( ent->epairs, tracks );
		for( int i = 0; i < tracks.Num(); i++ )
		{
			if( tracks[i].kind == CameraPath::TRACK_SOUND && tracks[i].keys.Num() > 0 && time > tracks[i].keys[0].time
					&& ImGui::MenuItem( va( ICON_PLAY "  Fade out %s", SoundWords( tracks[i].thing ).c_str() ) ) )
			{
				FadeSoundOut( ent, tracks[i].thing, time );
			}
		}
	}
	if( ImGui::MenuItem( ICON_EYE_OFF "  Fade to black" ) )
	{
		PutFade( ent, time, true );
	}
	if( ImGui::MenuItem( ICON_EYE "  Fade in from black" ) )
	{
		PutFade( ent, time, false );
	}
	ImGui::Separator();
	ImGui::TextDisabled( "Words, doors, monsters: Do... on its When / Do card" );
	ImGui::EndPopup();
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

	if( pose.thing.Length() > 0 )
	{
		if( !Posing() || ThingIndex( pose.thing ) < 0 )
		{
			ForgetPose();		// it was deleted or undone meanwhile
		}
		else
		{
			ImGui::SameLine();
			ImGui::AlignTextToFramePadding();
			ImGui::Text( "Put %s where it should be at %.2f s, then", pose.thing.c_str(), pose.time / 1000.0f );
			OnSameLine( ImGui::GetFontSize() * 11.0f );		// Keep it and Cancel, together
			const bool keep = UI::ColorButton( ICON_OK "  Keep it", UI::Accent() );
			UI::Mark( "cutscene_keep" );
			ImGui::SameLine();
			if( ImGui::Button( "Cancel" ) || keep )
			{
				EndPose( ent, keep );
			}
			ImGui::PushTextWrapPos( 0.0f );
			ImGui::TextDisabled( "Move or turn it in the level as usual. In the level itself it stays where it was: this is only for the cutscene." );
			ImGui::PopTextWrapPos();
			ImGui::End();
			return;
		}
	}

	// a click anywhere else, and things are back where they are in the level
	if( previewRevision >= 0 && !strip.playing && ImGui::IsMouseClicked( ImGuiMouseButton_Left ) && !ImGui::IsWindowHovered( ImGuiHoveredFlags_RootAndChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByPopup | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem ) )
	{
		HideThings();
	}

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
		OnSameLine( ImGui::GetFontSize() * 8.0f );
		if( ImGui::Button( va( "Change view %d", here + 1 ) ) )
		{
			ChangeView( ent, here );
			Views( ent, views );
		}
		UI::Tip( "This view is taken again, from where you're looking now" );
	}
	ImGui::EndDisabled();
	OnSameLine( ImGui::GetFontSize() * 7.0f );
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
	OnSameLine( ImGui::GetFontSize() * 5.0f );
	if( ImGui::Button( ICON_PLAY "  Try it" ) )
	{
		cmdSystem->BufferCommandText( CMD_EXEC_APPEND, va( "editorCutscene try %s\n", current.c_str() ) );
	}
	UI::Tip( "Plays the level and sets the cutscene off, with everything that happens in it" );
	OnSameLine( ImGui::GetFontSize() * 9.0f );
	DrawAddMenu( ent );
	if( pose.thing.Length() > 0 )
	{
		ImGui::End();
		return;
	}
	idList<CameraPath::track_t> things;
	CameraPath::ReadTracks( ent->epairs, things );
	const int row = strip.track - 1;
	const int rowKey = row >= 0 && row < things.Num() ? strip.key - ( ShowsStart( things[row] ) ? 1 : 0 ) : -1;
	const int still = ViewAt( views, strip.playhead );
	if( rowKey >= 0 && rowKey < things[row].keys.Num() && !recording && !strip.playing )
	{
		DrawKeySettings( ent, things, row, rowKey );
		if( pose.thing.Length() > 0 )
		{
			ImGui::End();
			return;
		}
	}
	else if( still >= 0 && !recording && !strip.playing )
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
	Tracks( views, things, dos, tracks );
	strip.length = Max( LengthOf( ent, views ), 4000 );
	if( recording )
	{
		strip.length = Max( strip.length, strip.playhead + 2000 );
	}
	if( Timeline::Advance( strip, tracks, false ) )
	{
		Look( views );
	}
	Hear( ent );
	const Timeline::edit_t edit = Timeline::Draw( strip, tracks, ImGui::GetContentRegionAvail().y );
	if( !recording )
	{
		Apply( ent, edit, views, things, dos );
	}
	ImGui::End();
}

// the fade, over the view while the panel plays
static void DrawPicture( const idMapEntity* ent )
{
	idList<CameraPath::track_t> tracks;
	CameraPath::ReadTracks( ent->epairs, tracks );
	for( int i = 0; i < tracks.Num(); i++ )
	{
		CameraPath::key_t at;
		if( tracks[i].kind == CameraPath::TRACK_FADE && CameraPath::TrackAt( tracks[i], strip.playhead, NULL, at ) )
		{
			ImGui::GetBackgroundDrawList()->AddRectFilled( ImVec2( 0.0f, 0.0f ), ImGui::GetIO().DisplaySize,
					ImGui::ColorConvertFloat4ToU32( ImVec4( at.origin.x, at.origin.y, at.origin.z, idMath::ClampFloat( 0.0f, 1.0f, at.angles.pitch ) ) ) );
		}
	}
}

// the camera's way as a line, and a little frame where each view is
void DrawInView( void ( *line )( const idVec3& a, const idVec3& b, ImU32 color, float thickness ) )
{
	const idMapFile* map = document.Map();
	if( map != NULL && strip.playing && FindIndex( current ) > 0 )
	{
		DrawPicture( map->GetEntity( FindIndex( current ) ) );
	}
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
			moveTime = views[i - 1].time;
			CameraPath::AtLooking( views, moveTime, NULL, MovePlace, a );
			for( int s = 1; s <= steps; s++ )
			{
				moveTime = views[i - 1].time + span * s / steps;
				CameraPath::AtLooking( views, moveTime, NULL, MovePlace, b );
				line( a.origin, b.origin, UI::AccentU32( 0.8f ), 2.0f );
				a = b;
			}
		}
		moveTime = -1;
		for( int i = 0; i < views.Num(); i++ )
		{
			views[i] = Seen( views[i] );
		}
		// where things go: a line, and their box at each stop
		idList<CameraPath::track_t> things;
		CameraPath::ReadTracks( ent->epairs, things );
		for( int t = 0; t < things.Num(); t++ )
		{
			const int index = ThingIndex( things[t].thing );
			idBounds bounds;
			if( things[t].kind != CameraPath::TRACK_THING || index < 0 || pose.thing.Length() > 0 || !EntityBounds( map->GetEntity( index ), bounds ) )
			{
				continue;
			}
			const CameraPath::key_t start;
			const idVec3 pivot = Pivot( map->GetEntity( index ) );
			const idVec3 middle = bounds.GetCenter();
			const int last = things[t].keys[things[t].keys.Num() - 1].time;
			CameraPath::TrackAt( things[t], 0, &start, a );
			const int steps = Max( 24, things[t].keys.Num() * 12 );
			for( int s = 1; s <= steps; s++ )
			{
				CameraPath::TrackAt( things[t], last * s / steps, &start, b );
				line( ( middle - pivot ) * a.angles.ToMat3() + pivot + a.origin, ( middle - pivot ) * b.angles.ToMat3() + pivot + b.origin, IM_COL32( 255, 200, 40, 200 ), 2.0f );
				a = b;
			}
			static const int edges[12][2] = { {0, 1}, {2, 3}, {4, 5}, {6, 7}, {0, 2}, {1, 3}, {4, 6}, {5, 7}, {0, 4}, {1, 5}, {2, 6}, {3, 7} };
			for( int k = 0; k < things[t].keys.Num(); k++ )
			{
				idVec3 corners[8];
				for( int c = 0; c < 8; c++ )
				{
					corners[c].Set( bounds[c & 1].x, bounds[( c >> 1 ) & 1].y, bounds[( c >> 2 ) & 1].z );
					corners[c] = ( corners[c] - pivot ) * things[t].keys[k].angles.ToMat3() + pivot + things[t].keys[k].origin;
				}
				for( int l = 0; l < 12; l++ )
				{
					line( corners[edges[l][0]], corners[edges[l][1]], IM_COL32( 255, 200, 40, 140 ), 1.0f );
				}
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
		if( views.Num() == 0 && ent->epairs.MatchPrefix( "thing" ) == NULL && ent->epairs.MatchPrefix( "light" ) == NULL && ent->epairs.MatchPrefix( "sound" ) == NULL )
		{
			Problems::problem_t& p = out.Alloc();
			p = Problems::problem_t();
			p.code = "cutscene_no_views";
			p.where = Selection( e );
			p.text = va( "The cutscene %s has no views, so there's nothing to watch.", name );
			p.next = "Open the Cutscene panel from its card, look where the camera should start, and press Add this view.";
		}
		// what it moves, lights or looks at, gone or renamed
		idList<CameraPath::track_t> things;
		CameraPath::ReadTracks( ent->epairs, things );
		idStrList named;
		for( int i = 0; i < things.Num(); i++ )
		{
			if( things[i].kind != CameraPath::TRACK_SOUND )
			{
				named.AddUnique( things[i].thing );
			}
			else if( declManager->FindType( DECL_SOUND, things[i].thing, false ) == NULL )
			{
				Problems::problem_t& p = out.Alloc();
				p = Problems::problem_t();
				p.code = "cutscene_missing_sound";
				p.where = Selection( e );
				p.subject = things[i].thing;
				p.text = va( "The cutscene %s plays %s, which isn't in the project.", name, things[i].thing.c_str() );
				p.next = "Bring the sound in again under that name, or take its row out in the Cutscene panel (pick its marks and press Delete).";
			}
		}
		for( int i = 0; i < views.Num(); i++ )
		{
			named.AddUnique( views[i].look );
			named.AddUnique( views[i].ride );
		}
		for( int i = 0; i < named.Num(); i++ )
		{
			bool found = named[i].IsEmpty() || named[i].Icmp( "player" ) == 0;
			for( int o = 1; o < map->GetNumEntities() && !found; o++ )
			{
				found = named[i].Icmp( map->GetEntity( o )->epairs.GetString( "name" ) ) == 0;
			}
			if( !found )
			{
				Problems::problem_t& p = out.Alloc();
				p = Problems::problem_t();
				p.code = "cutscene_missing_thing";
				p.where = Selection( e );
				p.subject = named[i];
				p.text = va( "The cutscene %s uses %s, which isn't in the level.", name, named[i].c_str() );
				p.next = "It was deleted or renamed. Take its row out in the Cutscene panel (pick its marks and press Delete), or give a thing that name.";
			}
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
	idList<CameraPath::track_t> things;
	CameraPath::ReadTracks( ent->epairs, things );
	idList<Timeline::track_t> rows;
	Tracks( views, things, dos, rows );
	for( int i = 0; i < things.Num(); i++ )
	{
		for( int k = 0; k < rows[i + 1].keys.Num(); k++ )
		{
			const Timeline::key_t& key = rows[i + 1].keys[k];
			common->Printf( "cutscene row %s: %.2f s: %s (%s)\n", rows[i + 1].label.c_str(), key.time / 1000.0f, key.value.c_str(), Timeline::EaseArg( key.ease ) );
		}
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
	else if( what.Icmp( "look" ) == 0 && valid && args.Argc() >= 4 )
	{
		views[index].look = args.Argv( 3 );
		SetViews( ent, views, "Look at" );
	}
	else if( what.Icmp( "ride" ) == 0 && valid && args.Argc() >= 4 )
	{
		SetRide( ent, views, index, idStr::Icmp( args.Argv( 3 ), "none" ) == 0 ? "" : args.Argv( 3 ) );
	}
	else if( what.Icmp( "sound" ) == 0 && args.Argc() >= 4 )
	{
		if( args.Argc() >= 5 && idStr::Icmp( args.Argv( 4 ), "out" ) == 0 )
		{
			FadeSoundOut( ent, args.Argv( 2 ), atoi( args.Argv( 3 ) ) );
		}
		else
		{
			PutSound( ent, args.Argv( 2 ), atoi( args.Argv( 3 ) ), args.Argc() >= 5 ? atof( args.Argv( 4 ) ) : 1.0f );
		}
	}
	else if( what.Icmp( "light" ) == 0 && args.Argc() >= 7 )
	{
		PutLight( ent, args.Argv( 2 ), atoi( args.Argv( 3 ) ), idVec3( atof( args.Argv( 4 ) ), atof( args.Argv( 5 ) ), atof( args.Argv( 6 ) ) ) );
	}
	else if( what.Icmp( "thing" ) == 0 && args.Argc() >= 7 )
	{
		PutThing( ent, args.Argv( 2 ), atoi( args.Argv( 3 ) ), idVec3( atof( args.Argv( 4 ) ), atof( args.Argv( 5 ) ), atof( args.Argv( 6 ) ) ), idAngles( 0.0f, args.Argc() >= 8 ? atof( args.Argv( 7 ) ) : 0.0f, 0.0f ) );
	}
	else if( what.Icmp( "fade" ) == 0 && args.Argc() >= 4 )
	{
		PutFade( ent, number, idStr::Icmp( args.Argv( 3 ), "out" ) == 0 );
	}
	else if( what.Icmp( "pose" ) == 0 && args.Argc() >= 4 && ThingIndex( args.Argv( 2 ) ) > 0 )
	{
		StartPose( ent, ThingIndex( args.Argv( 2 ) ), atoi( args.Argv( 3 ) ) );
		return;
	}
	else if( ( what.Icmp( "keep" ) == 0 || what.Icmp( "cancel" ) == 0 ) && pose.thing.Length() > 0 )
	{
		EndPose( ent, what.Icmp( "keep" ) == 0 );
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
		common->Printf( "usage: editorCutscene [pick <name> | add [ms] | change <view> | remove <view> | ease <view> <step|linear|in|out|inout> | move <view> <ms> | look <view> <thing> | ride <view> <thing|none> | sound <name> <ms> [loud 0 to 1|out] | thing <name> <ms> <x y z> [turn] | light <name> <ms> <r g b> | fade <ms> <in|out> | pose <thing> <ms> | keep | cancel | movedo <line> <ms> | at <ms> | record [ms] | try]\n" );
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
