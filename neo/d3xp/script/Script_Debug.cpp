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

#include "../Game_local.h"

idInterpreter*	idScriptDebug::held = NULL;
bool			idScriptDebug::active = false;

namespace
{
// breakpoints, by file name as the editor gave it
idStrList		breakFiles;
idList<int>		breakLines;

// for each of the program's files, which of breakFiles it is (-1 none); rebuilt when the program changes
idList<int>		fileBreaks;
int				fileBreaksFor = -1;		// the number of files it was built for

// stepping: which interpreter, how, and from where
idScriptDebug::step_t	step = idScriptDebug::STEP_RUN;
const idInterpreter*	stepping = NULL;
int						stepDepth = 0;
const function_t*		stepFunction = NULL;
int						stepLine = 0;

// where the held thread stopped
int				heldThread = -1;
idStr			heldThreadName;
idStr			heldFile;
int				heldLine = 0;
idStr			heldReason;

bool SameFile( const char* programFile, const char* file )
{
	idStr a = programFile;
	idStr b = file;
	a.BackSlashesToSlashes();
	b.BackSlashesToSlashes();
	if( a.Icmp( b ) == 0 )
	{
		return true;
	}
	// the program may name it by its full path
	return a.Length() > b.Length() && a[a.Length() - b.Length() - 1] == '/' && idStr::Icmp( a.c_str() + a.Length() - b.Length(), b ) == 0;
}
}

void idScriptDebug::SetBreakpoints( const idStrList& files, const idList<int>& lines )
{
	breakFiles.Clear();
	breakLines.Clear();
	for( int i = 0; i < files.Num() && i < lines.Num(); i++ )
	{
		breakFiles.Append( files[i] );
		breakLines.Append( lines[i] );
	}
	fileBreaksFor = -1;
	active = breakFiles.Num() > 0 || stepping != NULL;
}

int idScriptDebug::NumBreakpoints()
{
	return breakFiles.Num();
}

idStr idScriptDebug::FileName( int fileIndex )
{
	// as the program has it, which may be a full path: the editor finds its own name for it
	idStr name = gameLocal.program.GetFilename( fileIndex );
	name.BackSlashesToSlashes();
	return name;
}

bool idScriptDebug::FileHasBreakpoint( int fileIndex, int line )
{
	const int numFiles = gameLocal.program.NumFilenames();
	if( fileBreaksFor != numFiles )
	{
		fileBreaksFor = numFiles;
		fileBreaks.SetNum( numFiles );
		for( int f = 0; f < numFiles; f++ )
		{
			fileBreaks[f] = 0;
			for( int b = 0; b < breakFiles.Num(); b++ )
			{
				if( SameFile( gameLocal.program.GetFilename( f ), breakFiles[b] ) )
				{
					fileBreaks[f] = 1;
					break;
				}
			}
		}
	}
	if( fileIndex < 0 || fileIndex >= fileBreaks.Num() || fileBreaks[fileIndex] == 0 )
	{
		return false;
	}
	const char* programFile = gameLocal.program.GetFilename( fileIndex );
	for( int b = 0; b < breakFiles.Num(); b++ )
	{
		if( breakLines[b] == line && SameFile( programFile, breakFiles[b] ) )
		{
			return true;
		}
	}
	return false;
}

bool idScriptDebug::Arrive( idInterpreter* interpreter, const statement_t& st )
{
	if( held != NULL )
	{
		return false;	// one held thread at a time: the others run on until Play pauses
	}
	const function_t* function = interpreter->GetCurrentFunction();
	const int line = st.linenumber;
	if( line == interpreter->debugLine && function == interpreter->debugFunction )
	{
		return false;	// still on the same line
	}
	interpreter->debugLine = line;
	interpreter->debugFunction = function;

	if( stepping == interpreter )
	{
		const int depth = interpreter->GetCallstackDepth();
		bool stop = false;
		switch( step )
		{
			case STEP_INTO:
				stop = true;
				break;
			case STEP_OVER:
				stop = depth < stepDepth || ( depth == stepDepth && ( function != stepFunction || line != stepLine ) );
				break;
			case STEP_OUT:
				stop = depth < stepDepth;
				break;
			default:
				break;
		}
		if( stop )
		{
			Hold( interpreter, st, "step" );
			return true;
		}
	}
	if( breakFiles.Num() > 0 && FileHasBreakpoint( st.file, line ) )
	{
		Hold( interpreter, st, "breakpoint" );
		return true;
	}
	return false;
}

void idScriptDebug::Hold( idInterpreter* interpreter, const statement_t& st, const char* reason )
{
	held = interpreter;
	stepping = NULL;
	step = STEP_RUN;
	idThread* thread = interpreter->GetThread();
	heldThread = thread != NULL ? thread->GetThreadNum() : -1;
	heldThreadName = thread != NULL ? thread->GetThreadName() : "";
	heldFile = FileName( st.file );
	heldLine = st.linenumber;
	heldReason = reason;
	active = true;
	// a full path (as Windows has it) is said from the project's own maps/ or script/ folder
	idStr said = heldFile;
	if( said.Find( ':' ) >= 0 || said[0] == '/' )
	{
		const char* const folders[] = { "/maps/", "/scripts/", "/script/" };
		int from = -1;
		for( int i = 0; i < 3; i++ )
		{
			for( int at = said.Find( folders[i], false ); at >= 0; at = said.Find( folders[i], false, at + 1 ) )
			{
				from = Max( from, at );
			}
		}
		if( from >= 0 )
		{
			said = said.c_str() + from + 1;
		}
	}
	gameLocal.Printf( "script: stopped at %s line %d (%s, thread '%s')\n", said.c_str(), heldLine, reason, heldThreadName.c_str() );
}

bool idScriptDebug::Where( idStr& file, int& line, idStr& thread, idStr& reason )
{
	if( held == NULL )
	{
		return false;
	}
	file = heldFile;
	line = heldLine;
	thread = heldThreadName;
	reason = heldReason;
	return true;
}

void idScriptDebug::Continue( step_t how )
{
	if( held == NULL )
	{
		return;
	}
	idInterpreter* interpreter = held;
	held = NULL;
	if( how != STEP_RUN )
	{
		stepping = interpreter;
		step = how;
		stepDepth = interpreter->GetCallstackDepth();
		stepFunction = interpreter->GetCurrentFunction();
		stepLine = heldLine;
	}
	active = breakFiles.Num() > 0 || stepping != NULL;

	// it returned as if waiting: run it again (a thread its owner runs every frame needs nothing)
	idThread* thread = heldThread >= 0 ? idThread::GetThread( heldThread ) : NULL;
	if( thread != NULL && !thread->IsManualControl() )
	{
		thread->PostEventMS( &EV_Thread_Execute, 0 );
	}
}

void idScriptDebug::Forget( const idInterpreter* interpreter )
{
	if( held == interpreter )
	{
		held = NULL;
	}
	if( stepping == interpreter )
	{
		stepping = NULL;
		step = STEP_RUN;
	}
	active = held != NULL || breakFiles.Num() > 0 || stepping != NULL;
}

void idScriptDebug::ProgramChanged()
{
	fileBreaksFor = -1;
	held = NULL;
	stepping = NULL;
	step = STEP_RUN;
	active = breakFiles.Num() > 0;
}

void idScriptDebug::Stop()
{
	ProgramChanged();
}
