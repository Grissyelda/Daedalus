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

#ifndef __EDITOR_TIMELINE_H__
#define __EDITOR_TIMELINE_H__

/*
===============================================================================

	The shared timeline (A29): tracks of keys over time, eased between, and the strip
	that shows and edits them. The GUI editor's animations use it first (3.9d4);
	cameras and cutscenes (3.10) use the same keys, eases and strip.

	A key holds its value as written ("1 0.5 0 1", "Ready"). Numbers ease from the key
	before to this one, as DOOM 3's transitions do (a share of the time speeding up, a
	share slowing down); words, and a key marked Step, change at once.

===============================================================================
*/

namespace DaedalusEditor
{
namespace Timeline
{

enum ease_t
{
	EASE_STEP,		// changes at its time
	EASE_LINEAR,
	EASE_IN,		// starts slow
	EASE_OUT,		// ends slow
	EASE_INOUT,
	EASE_NUM
};

const char*		EaseWord( ease_t ease );		// "Ease in"
const char*		EaseArg( ease_t ease );			// "in", for commands
ease_t			EaseFromArg( const char* word );	// EASE_NUM when it isn't one
// DOOM 3's transition shares: how much of the time it speeds up and slows down
void			EaseShares( ease_t ease, float& accel, float& decel );
ease_t			EaseFromShares( float accel, float decel );

struct key_t
{
	int			time = 0;		// ms from the start
	idStr		value;			// as written: numbers apart by spaces, or words
	ease_t		ease = EASE_LINEAR;	// how it's reached from the key before
};

struct track_t
{
	idStr			label;		// "Panel  rect"
	bool			words = false;	// can't ease: every key is a step
	idList<key_t>	keys;		// by time
};

// numbers in a value ("1 0.5 0 1"); how many were read (0: words)
int				ValueNumbers( const char* value, idVec4& out );
idStr			NumbersText( const idVec4& v, int count );
// the value at a time: before the first key the first, after the last the last
idStr			ValueAt( const track_t& track, int time );
// keys put in time order; two at one time: the later in the list wins
void			SortKeys( track_t& track );
int				LastTime( const idList<track_t>& tracks );

// the strip's state, kept by whoever shows it
struct view_t
{
	int			playhead = 0;		// ms
	int			length = 2000;		// the ruler shows at least this
	int			track = -1;			// the key picked
	int			key = -1;
	bool		playing = false;
	int			playFrom = 0;		// Sys_Milliseconds() when play started
	bool		dragging = false;
	int			dragFrom = 0;
	float		labelWidth = 0.0f;
};

enum editKind_t
{
	EDIT_NONE,
	EDIT_SCRUB,		// the playhead moved
	EDIT_PICK,		// a key was picked
	EDIT_MOVE,		// a key moved to time
	EDIT_ADD,		// a key wanted on track at time
	EDIT_REMOVE,	// the key picked goes
	EDIT_EASE,		// the key picked eases as ease
	EDIT_PLAY,		// play started or stopped (view.playing)
};

struct edit_t
{
	editKind_t	kind = EDIT_NONE;
	int			track = -1;
	int			key = -1;
	int			time = 0;
	ease_t		ease = EASE_LINEAR;
};

// times snap to this (Shift: no snapping)
const int		SNAP_MS = 50;

// the strip: play, the ruler, the playhead and a row of keys per track, height high. Changes nothing
// itself: says what was asked
edit_t			Draw( view_t& view, const idList<track_t>& tracks, float height );
// moves the playhead while playing; true when it moved
bool			Advance( view_t& view, const idList<track_t>& tracks, bool loops );

}
}

#endif
