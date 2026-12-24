/*
===========================================================================

Doom 3 BFG Edition GPL Source Code
Copyright (C) 1993-2012 id Software LLC, a ZeniMax Media company.

This file is part of the Doom 3 BFG Edition GPL Source Code ("Doom 3 BFG Edition Source Code").

Doom 3 BFG Edition Source Code is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

Doom 3 BFG Edition Source Code is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Doom 3 BFG Edition Source Code.  If not, see <http://www.gnu.org/licenses/>.

In addition, the Doom 3 BFG Edition Source Code is also subject to certain additional terms. You should have received a copy of these additional terms immediately following the terms and conditions of the GNU General Public License which accompanied the Doom 3 BFG Edition Source Code.  If not, please request a copy in writing from id Software at the address below.

If you have questions concerning this license or the applicable additional terms, you may contact in writing id Software LLC, c/o ZeniMax Media Inc., Suite 120, Rockville, Maryland 20850 USA.

===========================================================================
*/

#ifndef __GAME_CAMERA_H__
#define __GAME_CAMERA_H__


/*
===============================================================================

Camera providing an alternative view of the level.

===============================================================================
*/

class idCamera : public idEntity
{
public:
	ABSTRACT_PROTOTYPE( idCamera );

	void					Spawn();
	virtual void			GetViewParms( renderView_t* view ) = 0;
	virtual renderView_t* 	GetRenderView();
	virtual void			Stop() {} ;
};

/*
===============================================================================

idCameraView

===============================================================================
*/

class idCameraView : public idCamera
{
public:
	CLASS_PROTOTYPE( idCameraView );
	idCameraView();

	// save games
	void					Save( idSaveGame* savefile ) const;				// archives object for save game file
	void					Restore( idRestoreGame* savefile );				// unarchives object from save game file

	void					Spawn();
	virtual void			GetViewParms( renderView_t* view );
	virtual void			Stop();

protected:
	void					Event_Activate( idEntity* activator );
	void					Event_SetAttachments();
	void					SetAttachment( idEntity** e, const char* p );
	float					fov;
	idEntity*				attachedTo;
	idEntity*				attachedView;
};



/*
===============================================================================

A camera which follows a path defined by an animation.

===============================================================================
*/

typedef struct
{
	idCQuat				q;
	idVec3				t;
	float				fov;
} cameraFrame_t;

class idCameraAnim : public idCamera
{
public:
	CLASS_PROTOTYPE( idCameraAnim );

	idCameraAnim();
	~idCameraAnim();

	// save games
	void					Save( idSaveGame* savefile ) const;				// archives object for save game file
	void					Restore( idRestoreGame* savefile );				// unarchives object from save game file

	void					Spawn();
	virtual void			GetViewParms( renderView_t* view );

private:
	int						threadNum;
	idVec3					offset;
	int						frameRate;
	int						starttime;
	int						cycle;
	idList<int>				cameraCuts;
	idList<cameraFrame_t>	camera;
	idEntityPtr<idEntity>	activator;

	void					Start();
	void					Stop();
	void					Think();

	void					LoadAnim();
	void					Event_Start();
	void					Event_Stop();
	void					Event_SetCallback();
	void					Event_Activate( idEntity* activator );

	void					gltfLoadAnim( idStr gltfFileName, idStr animName );
	void					WriteBinaryCamAnim( idFile* file, ID_TIME_T* _timeStamp = NULL );
	bool					LoadBinaryCamAnim( idFile* file, const ID_TIME_T sourceTimeStamp );
};

/*
===============================================================================

Daedalus: a cutscene made in the Cutscene panel. Setting it off shows its camera path
(framework/CameraPath.h) and sets off its targets, whose waits place them in time; when
it's over the player gets their view back.

"length"		seconds; it lasts at least as long as its camera
"once"			only the first time
"from_player"	the time before the first view goes from the player's eyes to it
"to_player"		the time after the last view goes back to the player's eyes
"bars"			black bars, as in a film
"world_goes"	doors, movers and the rest go on; characters that aren't in it wait

===============================================================================
*/

#include "../framework/CameraPath.h"

class idCutscene : public idCamera
{
public:
	CLASS_PROTOTYPE( idCutscene );

	void					Save( idSaveGame* savefile ) const;
	void					Restore( idRestoreGame* savefile );

	void					Spawn();
	virtual void			Think();
	virtual void			GetViewParms( renderView_t* view );
	virtual void			Stop();

	// the colour over the picture now; false when there's none
	bool					Fade( idVec4& color ) const;

private:
	void					Event_Activate( idEntity* activator );
	// as DOOM 3's camera animations answer a script: start, stop, and sys.waitFor
	void					Event_Start();
	void					Event_Stop();
	void					Event_SetCallback();
	int						Length() const;		// ms
	void					PlaySounds( int now );
	void					ReadPaths();
	void					MoveThings();		// where they are now

	struct mover_t
	{
		idEntityPtr<idEntity>	thing;
		idVec3					origin;			// where it stood at the start
		idMat3					axis;
		idVec3					color;			// a light's
		bool					playing = false;	// a sound's: it has started
	};
	idList<CameraPath::track_t>	tracks;
	idList<mover_t>				movers;			// one for each track

	idList<CameraPath::key_t>	views;			// in the level's space, not the cutscene's own
	int						starttime = 0;
	bool					running = false;
	bool					played = false;
	int						waitingThread = 0;
};

#endif /* !__GAME_CAMERA_H__ */
