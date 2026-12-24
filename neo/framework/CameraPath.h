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

#ifndef __CAMERAPATH_H__
#define __CAMERAPATH_H__

/*
===============================================================================

	A cutscene's camera: views over time, and the way between them. The game plays it
	(idCutscene, d3xp/Camera.cpp) and the Cutscene panel shows and edits it, on this one code.

	Each view is one key on the cutscene, in time order:

		"camera1" "0 0 0 64 10 90 0 90 linear"
		           time (ms), place (x y z), pitch yaw roll, field of view, ease

	The place and the angles are from the cutscene's own place and facing, so moving or
	turning it moves the whole camera path, in a piece too. The ease says how a view is
	reached from the one before: "step" cuts to it, "linear" flows through it, "in"
	starts slow, "out" ends slow, "inout" does both. A name after the ease is a thing (or
	the player) the camera keeps looking at, wherever both of them are. One with an @ is a
	thing it rides on: the view is written as it is with that thing where it stands in the
	level, and goes along when the thing moves or turns.

	Other things change over time in the same way, each on a track of its own:

		"thing1"   "lift_a"								a thing that moves
		"thing1_1" "2000 0 0 128 0 90 0 inout"			time, how far from where it stands, its turn, ease
		"light1"   "lamp_a"								a light that changes colour
		"light1_1" "3000 1 0.2 0.1 linear"				time, red green blue, ease
		"sound1"   "imported/theme"						a sound or music, heard everywhere
		"sound1_1" "500 0.8 linear"						time it starts, how loud (0 to 1), ease; the next
														ones change how loud it is
		"fade1"    "0 0 0 0 1 linear"					time, red green blue, how much of it covers the picture

===============================================================================
*/

namespace CameraPath
{

enum ease_t
{
	EASE_STEP,
	EASE_LINEAR,
	EASE_IN,
	EASE_OUT,
	EASE_INOUT,
	EASE_NUM
};

struct key_t
{
	int			time = 0;				// ms from the start
	idVec3		origin = vec3_zero;
	idAngles	angles = ang_zero;
	float		fov = 90.0f;
	ease_t		ease = EASE_LINEAR;
	idStr		look;					// a view: the thing it looks at ("" for its own angles)
	idStr		ride;					// a view: the thing it moves with ("" for none)
};

enum trackKind_t
{
	TRACK_THING,		// origin and angles, from where the thing stands
	TRACK_LIGHT,		// origin is its colour
	TRACK_SOUND,		// thing is the sound, origin.x how loud
	TRACK_FADE,			// origin is the colour, angles.pitch how much of it there is
	TRACK_NUM
};

struct track_t
{
	trackKind_t		kind = TRACK_THING;
	idStr			thing;
	idList<key_t>	keys;
};

const char*		EaseName( ease_t ease );
ease_t			EaseFromName( const char* name );		// EASE_LINEAR when it isn't one

idStr			Format( const key_t& key );
bool			Parse( const char* text, key_t& key );

// every "camera<n>" key, by time
void			Read( const idDict& dict, idList<key_t>& keys );
// puts them in time order and writes them as camera1, camera2... in place of the ones there
void			Write( idDict& dict, idList<key_t>& keys );

// the camera at a time: before the first view the first, after the last the last. False with no views
bool			At( const idList<key_t>& keys, int time, key_t& out );

// where a thing a view looks at is, now; false when there's no such thing
typedef bool ( *findPlace_t )( const char* thing, idVec3& at );
// how far a thing a view rides on has gone: about its pivot, turned, then moved; false when there's no such thing
typedef bool ( *findMove_t )( const char* thing, idVec3& pivot, idVec3& moved, idMat3& turned );
bool			AtLooking( const idList<key_t>& keys, int time, findPlace_t find, findMove_t move, key_t& out );
// a view as it is once what it rides on has moved, and back
key_t			Ride( const key_t& key, const idVec3& pivot, const idVec3& moved, const idMat3& turned );
key_t			Unride( const key_t& key, const idVec3& pivot, const idVec3& moved, const idMat3& turned );

// how loud a sound's row is at a time, in dB over the sound's own; false before it starts
bool			SoundAt( const track_t& track, int time, float& decibels );

void			ReadTracks( const idDict& dict, idList<track_t>& tracks );
void			WriteTracks( idDict& dict, idList<track_t>& tracks );
// a track at a time; until its first key it goes there from start (the thing as it is, NULL for a fade)
bool			TrackAt( const track_t& track, int time, const key_t* start, key_t& out );
int				LastTime( const idList<key_t>& views, const idList<track_t>& tracks );
// adds a key in its place. The whole move starts and ends gently, and flows through what's between
void			AddKey( idList<key_t>& keys, key_t key, bool gently );

// from the cutscene's own place and facing to the level's, and back
key_t			ToWorld( const key_t& key, const idVec3& origin, const idMat3& axis );
key_t			FromWorld( const key_t& key, const idVec3& origin, const idMat3& axis );

// a recorded move cut down to the views that matter: what's left stays within
// distance units and degrees of it
void			Simplify( idList<key_t>& keys, float distance, float degrees );

// a DOOM 3 camera animation (.md5camera): each of its frames as a view, a cut as EASE_STEP. False says why in error
bool			ReadMD5Camera( const char* filename, const idVec3& offset, idList<key_t>& keys, idStr& error );
// that many views cut down shot by shot, so it can be worked on
void			SimplifyShots( idList<key_t>& keys, float distance, float degrees );

}

#endif
