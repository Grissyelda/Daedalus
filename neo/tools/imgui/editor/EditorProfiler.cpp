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

#include "EditorProfiler.h"
#include "../../../framework/Common_local.h"

idCVar editor_budget( "editor_budget", "0", CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_INTEGER | CVAR_NOCHEAT, "the budget the Performance panel measures against: 0 Steam Deck, 1 this PC at 60 fps, 2 this PC at 120 fps", 0, 2 );

namespace DaedalusEditor
{
namespace Profiler
{

// rough guides until each is measured on the machine itself. The Steam Deck's are in what's drawn
// only: this PC's time says nothing about the Deck's
static const budget_t budgets[] =
{
	{ "Steam Deck", "What the Steam Deck can draw at 60 frames a second: counts only, since time on this PC says little about the Deck", 0.0f, 1500, 1000000, 12, 400 },
	{ "This PC, 60 fps", "60 frames a second on this PC: each frame in 16.7 ms", 1000.0f / 60.0f, 4000, 4000000, 32, 1000 },
	{ "This PC, 120 fps", "120 frames a second on this PC: each frame in 8.3 ms", 1000.0f / 120.0f, 4000, 4000000, 32, 1000 },
};

static const int HISTORY = 240;				// about four seconds at 60 fps
static const int AVERAGE = 60;				// the average: about a second
static const int SMOOTH = 15;				// a heavy place is over budget for a quarter of a second, not one frame
static const int MAX_HEAVY = 8;
static const float HEAVY_APART = 192.0f;	// closer than this, it's the same place
static const int SETTLE_MS = 2000;			// the first moments of Play are loading, not playing

static sample_t history[HISTORY];
static int historyCount = 0;
static int historyNext = 0;
static sample_t last;
static sample_t average;
static sample_t worst;
static uint64 lastTime = 0;
static idList<heavy_t> heavy;
static int playStart = 0;
static bool playing = false;

int BudgetCount()
{
	return sizeof( budgets ) / sizeof( budgets[0] );
}

const budget_t& Budget( int index )
{
	return budgets[idMath::ClampInt( 0, BudgetCount() - 1, index )];
}

const budget_t& CurrentBudget()
{
	return Budget( editor_budget.GetInteger() );
}

const sample_t& Last()
{
	return last;
}

const sample_t& Average()
{
	return average;
}

const sample_t& Worst()
{
	return worst;
}

const idList<heavy_t>& HeavyPlaces()
{
	return heavy;
}

void StartPlay()
{
	heavy.Clear();
	playStart = Sys_Milliseconds();
	playing = true;
}

static float Ms( uint64 microseconds )
{
	return microseconds * 0.001f;
}

static uint64 Since( uint64 start, uint64 end )
{
	return end > start ? end - start : 0;
}

idStr Over( const sample_t& s, const budget_t& b )
{
	idStr over;
	const auto add = [&over]( const char* text )
	{
		if( over.Length() > 0 )
		{
			over += ", ";
		}
		over += text;
	};
	if( b.frameMs > 0.0f && s.frameMs > b.frameMs )
	{
		add( va( "%.1f ms a frame (%.1f)", s.frameMs, b.frameMs ) );
	}
	if( s.draws > b.draws )
	{
		add( va( "%d draws (%d)", s.draws, b.draws ) );
	}
	if( s.triangles > b.triangles )
	{
		add( va( "%d triangles (%d)", s.triangles, b.triangles ) );
	}
	if( s.lights > b.lights )
	{
		add( va( "%d lights in view (%d)", s.lights, b.lights ) );
	}
	if( s.things > b.things )
	{
		add( va( "%d things in view (%d)", s.things, b.things ) );
	}
	return over;
}

// how far over the budget, as the worst of the ratios: 1.0 is at the budget
static float Load( const sample_t& s, const budget_t& b )
{
	float load = Max( Max( s.draws / float( b.draws ), s.triangles / float( b.triangles ) ), Max( s.lights / float( b.lights ), s.things / float( b.things ) ) );
	if( b.frameMs > 0.0f )
	{
		load = Max( load, s.frameMs / b.frameMs );
	}
	return load;
}

static const sample_t& Back( int framesAgo )
{
	return history[( historyNext - 1 - framesAgo + HISTORY * 2 ) % HISTORY];
}

// the mean of the last n samples (the worst when 'worstOf')
static sample_t Combine( int n, bool worstOf )
{
	sample_t r;
	n = Min( n, historyCount );
	if( n == 0 )
	{
		return r;
	}
	for( int i = 0; i < n; i++ )
	{
		const sample_t& s = Back( i );
		if( worstOf )
		{
			r.frameMs = Max( r.frameMs, s.frameMs );
			r.gameMs = Max( r.gameMs, s.gameMs );
			r.viewMs = Max( r.viewMs, s.viewMs );
			r.sendMs = Max( r.sendMs, s.sendMs );
			r.gpuMs = Max( r.gpuMs, s.gpuMs );
			r.draws = Max( r.draws, s.draws );
			r.triangles = Max( r.triangles, s.triangles );
			r.shadowDraws = Max( r.shadowDraws, s.shadowDraws );
			r.lights = Max( r.lights, s.lights );
			r.things = Max( r.things, s.things );
			r.views = Max( r.views, s.views );
		}
		else
		{
			r.frameMs += s.frameMs;
			r.gameMs += s.gameMs;
			r.viewMs += s.viewMs;
			r.sendMs += s.sendMs;
			r.gpuMs += s.gpuMs;
			r.draws += s.draws;
			r.triangles += s.triangles;
			r.shadowDraws += s.shadowDraws;
			r.lights += s.lights;
			r.things += s.things;
			r.views += s.views;
		}
		r.gpuMemoryMB = Max( r.gpuMemoryMB, s.gpuMemoryMB );
	}
	if( !worstOf )
	{
		r.frameMs /= n;
		r.gameMs /= n;
		r.viewMs /= n;
		r.sendMs /= n;
		r.gpuMs /= n;
		r.draws /= n;
		r.triangles /= n;
		r.shadowDraws /= n;
		r.lights /= n;
		r.things /= n;
		r.views /= n;
	}
	return r;
}

static void NoteHeavy( const sample_t& s, const idVec3& eye, const idAngles& angles )
{
	const budget_t& b = CurrentBudget();
	const float load = Load( s, b );
	if( load <= 1.0f )
	{
		return;
	}
	int found = -1;
	for( int i = 0; i < heavy.Num(); i++ )
	{
		if( ( heavy[i].eye - eye ).LengthSqr() < HEAVY_APART * HEAVY_APART )
		{
			found = i;
			break;
		}
	}
	if( found >= 0 && Load( heavy[found].at, b ) >= load )
	{
		return;
	}
	heavy_t h;
	h.eye = eye;
	h.angles = angles;
	h.at = s;
	h.over = Over( s, b );
	h.seconds = ( Sys_Milliseconds() - playStart ) * 0.001f;
	if( found >= 0 )
	{
		heavy[found] = h;
	}
	else
	{
		heavy.Append( h );
	}
	// the worst first, and only the worst few
	for( int i = 1; i < heavy.Num(); i++ )
	{
		for( int j = i; j > 0 && Load( heavy[j].at, b ) > Load( heavy[j - 1].at, b ); j-- )
		{
			const heavy_t keep = heavy[j];
			heavy[j] = heavy[j - 1];
			heavy[j - 1] = keep;
		}
	}
	while( heavy.Num() > MAX_HEAVY )
	{
		heavy.RemoveIndex( heavy.Num() - 1 );
	}
}

void Sample( bool nowPlaying, const idVec3& eye, const idAngles& angles )
{
	const uint64 now = Sys_Microseconds();
	sample_t s;
	s.frameMs = lastTime != 0 ? Ms( Since( lastTime, now ) ) : 0.0f;
	lastTime = now;

	const frameTiming_t& t = commonLocal.mainFrameTiming;
	s.gameMs = Ms( Since( t.startGameTime, t.finishGameTime ) );
	s.viewMs = Ms( Since( t.finishGameTime, t.finishDrawTime ) );
	s.sendMs = Ms( commonLocal.GetRendererBackEndMicroseconds() );
	s.gpuMs = Ms( commonLocal.GetRendererGPUMicroseconds() );

	const backEndCounters_t& back = commonLocal.GetBackEndCounters();
	const performanceCounters_t& front = commonLocal.GetFrontEndCounters();
	s.draws = back.c_drawElements + back.c_shadowElements;
	s.triangles = ( back.c_drawIndexes + back.c_shadowIndexes ) / 3;
	s.shadowDraws = back.c_shadowElements;
	s.lights = front.c_viewLights;
	s.things = front.c_visibleViewEntities;
	s.views = front.c_numViews;
	s.gpuMemoryMB = int( commonLocal.GetRendererGpuMemoryMB() );

	// a frame of over a second is a load or a breakpoint, not the level
	if( s.frameMs > 1000.0f )
	{
		return;
	}
	last = s;
	history[historyNext] = s;
	historyNext = ( historyNext + 1 ) % HISTORY;
	historyCount = Min( historyCount + 1, HISTORY );
	average = Combine( AVERAGE, false );
	worst = Combine( HISTORY, true );

	if( !nowPlaying )
	{
		playing = false;
	}
	else if( playing && Sys_Milliseconds() - playStart > SETTLE_MS )
	{
		NoteHeavy( Combine( SMOOTH, false ), eye, angles );
	}
}

void History( idList<float>& frameMs )
{
	frameMs.Clear();
	for( int i = historyCount - 1; i >= 0; i-- )
	{
		frameMs.Append( Back( i ).frameMs );
	}
}

} // namespace Profiler
} // namespace DaedalusEditor

#endif
