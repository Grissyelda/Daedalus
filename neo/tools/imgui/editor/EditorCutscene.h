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

#ifndef __EDITOR_CUTSCENE_H__
#define __EDITOR_CUTSCENE_H__

/*
===============================================================================

	The Cutscene panel (3.11): a cutscene's camera and what happens during it, over time.

	A cutscene is a thing in the level (daedalus_cutscene). Its camera is a list of views
	(framework/CameraPath.h). What happens is its When/Do card, "When it starts": each
	line's wait is its place in time, so the panel and the card are the same rules seen
	two ways. The view shows what the camera sees as the time moves.

===============================================================================
*/

namespace DaedalusEditor
{
namespace Cutscene
{

extern const char* const CLASS_NAME;

bool				IsCutscene( const idMapEntity* ent );

// the panel, and what it draws in the view: the camera's way and its views
void				Draw( const char* title, bool* open );
void				DrawInView( void ( *line )( const idVec3& a, const idVec3& b, unsigned int color, float thickness ) );
// the Inspector's card; true when its button to open the panel was pressed
bool				DrawCard( idMapEntity* ent );

// a new Do on this thing starts at the panel's time; 0 for anything but the cutscene in the panel
float				TimeForNewDo( const idMapEntity* ent );

// the panel is gone, or a level was opened: the view is the editor's own again
void				Leave();

// a thing is being put where it should be at a time, so the level isn't as it's meant to be; and that finished
bool				Posing();
void				FinishPose();

// DOOM 3's own cameras (EditorDoomCamera.cpp): their card (true when one was made into a cutscene), their
// way in the view, and what's wrong with them
bool				DrawDoomCard( idMapEntity* ent );
void				DrawDoomInView( void ( *line )( const idVec3& a, const idVec3& b, unsigned int color, float thickness ) );
void				StopWatching();
// what the camera of that name sees, over a view of the editor's own; false when nothing has the name
bool				CameraView( const char* name, renderView_t& rv );
// a new camera where the editor's own is; its name, or "" when it couldn't be made
idStr				NewCamera();
// a screen's choice of camera; true when a new one was asked for. "" for none
bool				PickCamera( const char* id, const char* none, idStr& name );
void				AddDoomProblems( const idMapFile* map, idList<Problems::problem_t>& out );
void				EditorDoomCamera_f( const idCmdArgs& args );

void				AddProblems( const idMapFile* map, idList<Problems::problem_t>& out );
void				RegisterCommands();

} // namespace Cutscene
} // namespace DaedalusEditor

#endif
