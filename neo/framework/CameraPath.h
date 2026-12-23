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
	starts slow, "out" ends slow, "inout" does both.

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

// from the cutscene's own place and facing to the level's, and back
key_t			ToWorld( const key_t& key, const idVec3& origin, const idMat3& axis );
key_t			FromWorld( const key_t& key, const idVec3& origin, const idMat3& axis );

// a recorded move cut down to the views that matter: what's left stays within
// distance units and degrees of it
void			Simplify( idList<key_t>& keys, float distance, float degrees );

}

#endif
