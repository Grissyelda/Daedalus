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

#ifndef __EDITOR_PROFILER_H__
#define __EDITOR_PROFILER_H__

/*
===============================================================================

	Performance (A18): how long each frame takes and what it draws, from the
	engine's own counters, against a budget for the machine the game is for.

	Time is this PC's: it says little about another machine. What is drawn
	(draws, triangles, lights, things) is the same on every machine, so the
	Steam Deck budget is in those. While playing from the editor, the heaviest
	places are kept, with where the player stood and looked.

===============================================================================
*/

namespace DaedalusEditor
{
namespace Profiler
{

struct sample_t
{
	float		frameMs = 0.0f;		// from one frame to the next
	float		gameMs = 0.0f;		// the game's own thinking (monsters, physics, scripts)
	float		viewMs = 0.0f;		// working out what's in view (the render front end)
	float		sendMs = 0.0f;		// handing it to the GPU (the render back end)
	float		gpuMs = 0.0f;		// the GPU drawing it
	int			draws = 0;			// draw calls, shadows included
	int			triangles = 0;
	int			shadowDraws = 0;
	int			lights = 0;			// lights in view
	int			things = 0;			// models in view
	int			views = 0;			// views drawn (mirrors, cameras and the editor's views add more)
	int			gpuMemoryMB = 0;
};

struct budget_t
{
	const char*	name;
	const char*	help;
	float		frameMs;			// 0: time isn't part of it
	int			draws;
	int			triangles;
	int			lights;
	int			things;
};

// a place over budget while playing
struct heavy_t
{
	idVec3		eye;
	idAngles	angles;
	sample_t	at;					// the worst moment there
	idStr		over;				// what was over: "2400 draws (1500)"
	float		seconds = 0.0f;		// since Play started
};

int				BudgetCount();
const budget_t&	Budget( int index );
const budget_t&	CurrentBudget();							// editor_budget

// each frame: what the engine counted. playing: the player's eye and view, to remember heavy places
void			Sample( bool playing, const idVec3& eye, const idAngles& angles );
void			StartPlay();								// a new Play session: forget the last one's places

const sample_t&	Last();
const sample_t&	Average();									// over the last second or so
const sample_t&	Worst();									// over the last few seconds
const idList<heavy_t>& HeavyPlaces();

// what's over the budget in a sample, in words ("" when nothing is)
idStr			Over( const sample_t& s, const budget_t& b );

// the frame times of the last few seconds, oldest first
void			History( idList<float>& frameMs );

} // namespace Profiler
} // namespace DaedalusEditor

#endif
