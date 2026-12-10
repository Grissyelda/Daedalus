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

#ifndef __SCRIPT_DEBUG_H__
#define __SCRIPT_DEBUG_H__

/*
===============================================================================

	The script debugger, inside the game: breakpoints on lines of script files, a script thread
	held where it stopped (the editor pauses Play meanwhile), and stepping a line at a time.

	A held thread stays as it was: its interpreter backs up to the statement it stopped before and
	returns as if it were waiting, so nothing it does is lost. The editor reads the held thread's
	call stack and values, then continues it, or steps into, over or out of the line.

===============================================================================
*/

class idInterpreter;

class idScriptDebug
{
public:
	enum step_t
	{
		STEP_RUN,		// to the next breakpoint
		STEP_INTO,		// to the next line, in this function or one it calls
		STEP_OVER,		// to the next line in this function (or the one that called it)
		STEP_OUT		// back to the function that called this one
	};

	// files as the game names them (maps/x.script); a line counts from 1
	static void			SetBreakpoints( const idStrList& files, const idList<int>& lines );
	static int			NumBreakpoints();

	// the interpreter is about to run statement 'st'; true to hold it there
	static bool			Arrive( idInterpreter* interpreter, const statement_t& st );
	// a held interpreter does nothing until it's continued
	static bool			IsHeld( const idInterpreter* interpreter )
	{
		return held != NULL && held == interpreter;
	}
	static bool			Active()
	{
		return active;
	}

	static idInterpreter* Held()
	{
		return held;
	}
	// where the held thread is: false when none is held
	static bool			Where( idStr& file, int& line, idStr& thread, idStr& reason );
	static void			Continue( step_t step );
	// the interpreter is gone or done: forget it
	static void			Forget( const idInterpreter* interpreter );
	// a new program: file numbers change
	static void			ProgramChanged();
	// play stopped: let go of everything but the breakpoints
	static void			Stop();

	// a file of the program, as relative as it can be said
	static idStr		FileName( int fileIndex );

private:
	static void			Hold( idInterpreter* interpreter, const statement_t& st, const char* reason );
	static bool			FileHasBreakpoint( int fileIndex, int line );

	static idInterpreter* held;
	static bool			active;
};

#endif /* !__SCRIPT_DEBUG_H__ */
