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

#ifndef __DAEDALUS_EDITOR_ANIM_H__
#define __DAEDALUS_EDITOR_ANIM_H__

#include "EditorProblems.h"

/*
===============================================================================

	Animations (3.12): what a thing's model can play, and what happens on their frames.

	They come from the game's own model definitions ("model <name> { mesh, anim walk ... }"),
	DOOM 3's or the ones the importer writes. An event is a "frame 12 sound ..." line in
	the definition, and is written there: a definition from a game's own files is saved in
	the project, over the game's. The thing itself shows the animation, in the level.

===============================================================================
*/

namespace DaedalusEditor
{
namespace Anims
{

struct event_t
{
	int			frame = 1;		// from 1, as the definitions count
	idStr		line;			// what happens: "sound monster_step", "footstep"
	int			start = 0;		// where it is in the definition's text
	int			end = 0;
};

struct anim_t
{
	idStr			name;
	int				frames = 0;
	int				ms = 0;
	idStr			owner;		// the definition it's written in: the model's, or one that it inherits
	idList<event_t>	events;
};

// the definition with a thing's animations, "" when it has none; and those animations
idStr				DefOf( const idMapEntity* ent );
bool				List( const char* def, idList<anim_t>& anims );
bool				Has( const char* def, const char* anim );
void				SoundsOf( const idMapEntity* ent, idStrList& shaders );	// what its animations' events play

// how a thing with animations stands before anyone picks: its idle, "" when it has none by that name
idStr				IdleOf( const idStrList& anims );

// a model that came in with animations stands still as a func_static; this makes it one that can play them
void				MakePlayable( idMapEntity* ent );

// a choice of a thing's animations; none is what the empty choice says. True when it changed
bool				Pick( const char* id, const idMapEntity* ent, const char* none, idStr& name );

// the pose of a thing's model at a time in an animation, into joints made with Mem_Alloc16; false when it can't
bool				Pose( const char* def, const char* anim, int ms, const idRenderModel* model, idJointMat* joints, idBounds& bounds );

// the Inspector's card (true when its button to open the panel was pressed), and the panel
bool				DrawCard( idMapEntity* ent );
void				Draw( const char* title, bool* open );
// once a frame: the animation that's being watched moves on
void				Update();
void				Stop();

void				FilesRestored( const idStrList& paths );	// undo put definitions back
void				AddProblems( const idMapFile* map, idList<Problems::problem_t>& out );
void				RegisterCommands();

// the shell plays a sound shader for the panel
extern void			( *previewSound )( const char* shader );
extern void			( *practiceFigure )();		// brings in Daedalus' own, for who has no character yet

} // namespace Anims
} // namespace DaedalusEditor

#endif
