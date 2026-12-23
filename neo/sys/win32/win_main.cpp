/*
===========================================================================

Doom 3 BFG Edition GPL Source Code
Copyright (C) 1993-2012 id Software LLC, a ZeniMax Media company.
Copyright (C) 2012-2025 Robert Beckebans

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

#include "precompiled.h"
#pragma hdrstop

#include <errno.h>
#include <float.h>
#include <fcntl.h>
#include <direct.h>
#include <io.h>
#include <conio.h>
#include <mapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>  // for PathMatchSpecW
#include <dbghelp.h>  // Daedalus: crash reports
#include <tlhelp32.h> // Daedalus: hang reports
#pragma comment( lib, "dbghelp.lib" )

#ifndef __MRC__
	#include <sys/types.h>
	#include <sys/stat.h>
#endif

#include "../sys_local.h"
#include "win_local.h"
#include "../../renderer/RenderCommon.h"

idCVar Win32Vars_t::sys_arch( "sys_arch", "", CVAR_SYSTEM | CVAR_INIT, "" );
idCVar Win32Vars_t::sys_cpustring( "sys_cpustring", "detect", CVAR_SYSTEM | CVAR_INIT, "" );
idCVar Win32Vars_t::in_mouse( "in_mouse", "1", CVAR_SYSTEM | CVAR_BOOL, "enable mouse input" );
idCVar Win32Vars_t::win_allowAltTab( "win_allowAltTab", "0", CVAR_SYSTEM | CVAR_BOOL, "allow Alt-Tab when fullscreen" );
idCVar Win32Vars_t::win_notaskkeys( "win_notaskkeys", "0", CVAR_SYSTEM | CVAR_INTEGER, "disable windows task keys" );
idCVar Win32Vars_t::win_username( "win_username", "", CVAR_SYSTEM | CVAR_INIT, "windows user name" );
// Daedalus: for tests run beside other work (another monitor, a game being played)
idCVar win_startX( "win_startX", "-1", CVAR_SYSTEM | CVAR_INTEGER | CVAR_NOCHEAT, "where a window starts, x (on any monitor); -1 centres it on the main one" );
idCVar win_startY( "win_startY", "-1", CVAR_SYSTEM | CVAR_INTEGER | CVAR_NOCHEAT, "where a window starts, y" );
idCVar win_background( "win_background", "0", CVAR_SYSTEM | CVAR_BOOL | CVAR_NOCHEAT, "1: windows never take the keyboard or come to the front by themselves" );

idCVar Win32Vars_t::win_outputEditString( "win_outputEditString", "1", CVAR_SYSTEM | CVAR_BOOL, "" );
idCVar Win32Vars_t::win_viewlog( "win_viewlog", "0", CVAR_SYSTEM | CVAR_INTEGER, "" );
idCVar Win32Vars_t::win_timerUpdate( "win_timerUpdate", "0", CVAR_SYSTEM | CVAR_BOOL, "allows the game to be updated while dragging the window" );
idCVar Win32Vars_t::win_allowMultipleInstances( "win_allowMultipleInstances", "0", CVAR_SYSTEM | CVAR_BOOL, "allow multiple instances running concurrently" );

// RB
idCVar Win32Vars_t::sys_useSteamPath( "sys_useSteamPath", "0", CVAR_SYSTEM | CVAR_BOOL | CVAR_ARCHIVE, "Look for Steam Doom 3 BFG path instead of local installation" );
idCVar Win32Vars_t::sys_useGOGPath( "sys_useGOGPath", "0", CVAR_SYSTEM | CVAR_BOOL | CVAR_ARCHIVE, "Look for GOG Doom 3 BFG path instead of local installation" );

Win32Vars_t	win32;

static char		sys_cmdline[MAX_STRING_CHARS];

static idStr	basepath;

static sysMemoryStats_t exeLaunchMemoryStats;

static HANDLE hProcessMutex;

/*
================
Sys_GetExeLaunchMemoryStatus
================
*/
void Sys_GetExeLaunchMemoryStatus( sysMemoryStats_t& stats )
{
	stats = exeLaunchMemoryStats;
}

/*
==================
Sys_SetDPIAwareness #616

Code that tells windows we're High DPI aware so it doesn't scale our windows.
Taken from Yamagi Quake II
==================
*/
typedef enum D3_PROCESS_DPI_AWARENESS
{
	D3_PROCESS_DPI_UNAWARE = 0,
	D3_PROCESS_SYSTEM_DPI_AWARE = 1,
	D3_PROCESS_PER_MONITOR_DPI_AWARE = 2
} YQ2_PROCESS_DPI_AWARENESS;

void Sys_SetDPIAwareness()
{
	// For Vista, Win7 and Win8
	BOOL( WINAPI * SetProcessDPIAware )() = NULL;

	/* Win8.1 and later */
	HRESULT( WINAPI * SetProcessDpiAwareness )( D3_PROCESS_DPI_AWARENESS dpiAwareness ) = NULL;


	HINSTANCE userDLL = LoadLibrary( "USER32.DLL" );
	if( userDLL )
	{
		SetProcessDPIAware = ( BOOL( WINAPI* )() ) GetProcAddress( userDLL, "SetProcessDPIAware" );
	}

	HINSTANCE shcoreDLL = LoadLibrary( "SHCORE.DLL" );
	if( shcoreDLL )
	{
		SetProcessDpiAwareness = ( HRESULT( WINAPI* )( YQ2_PROCESS_DPI_AWARENESS ) ) GetProcAddress( shcoreDLL, "SetProcessDpiAwareness" );
	}

	if( SetProcessDpiAwareness )
	{
		SetProcessDpiAwareness( D3_PROCESS_PER_MONITOR_DPI_AWARE );
	}
	else if( SetProcessDPIAware )
	{
		SetProcessDPIAware();
	}
}


#pragma optimize( "", on )

#ifdef DEBUG


static unsigned int debug_total_alloc = 0;
static unsigned int debug_total_alloc_count = 0;
static unsigned int debug_current_alloc = 0;
static unsigned int debug_current_alloc_count = 0;
static unsigned int debug_frame_alloc = 0;
static unsigned int debug_frame_alloc_count = 0;

idCVar sys_showMallocs( "sys_showMallocs", "0", CVAR_SYSTEM, "" );

// _HOOK_ALLOC, _HOOK_REALLOC, _HOOK_FREE

typedef struct CrtMemBlockHeader
{
	struct _CrtMemBlockHeader* pBlockHeaderNext;	// Pointer to the block allocated just before this one:
	struct _CrtMemBlockHeader* pBlockHeaderPrev;	// Pointer to the block allocated just after this one
	char* szFileName;    // File name
	int nLine;           // Line number
	size_t nDataSize;    // Size of user block
	int nBlockUse;       // Type of block
	long lRequest;       // Allocation number
	byte		gap[4];								// Buffer just before (lower than) the user's memory:
} CrtMemBlockHeader;

#include <crtdbg.h>

/*
==================
Sys_AllocHook

	called for every malloc/new/free/delete
==================
*/
int Sys_AllocHook( int nAllocType, void* pvData, size_t nSize, int nBlockUse, long lRequest, const unsigned char* szFileName, int nLine )
{
	CrtMemBlockHeader*	pHead;
	byte*				temp;

	if( nBlockUse == _CRT_BLOCK )
	{
		return( TRUE );
	}

	// get a pointer to memory block header
	temp = ( byte* )pvData;
	temp -= 32;
	pHead = ( CrtMemBlockHeader* )temp;

	switch( nAllocType )
	{
		case	_HOOK_ALLOC:
			debug_total_alloc += nSize;
			debug_current_alloc += nSize;
			debug_frame_alloc += nSize;
			debug_total_alloc_count++;
			debug_current_alloc_count++;
			debug_frame_alloc_count++;
			break;

		case	_HOOK_FREE:
			assert( pHead->gap[0] == 0xfd && pHead->gap[1] == 0xfd && pHead->gap[2] == 0xfd && pHead->gap[3] == 0xfd );

			debug_current_alloc -= pHead->nDataSize;
			debug_current_alloc_count--;
			debug_total_alloc_count++;
			debug_frame_alloc_count++;
			break;

		case	_HOOK_REALLOC:
			assert( pHead->gap[0] == 0xfd && pHead->gap[1] == 0xfd && pHead->gap[2] == 0xfd && pHead->gap[3] == 0xfd );

			debug_current_alloc -= pHead->nDataSize;
			debug_total_alloc += nSize;
			debug_current_alloc += nSize;
			debug_frame_alloc += nSize;
			debug_total_alloc_count++;
			debug_current_alloc_count--;
			debug_frame_alloc_count++;
			break;
	}
	return( TRUE );
}

/*
==================
Sys_DebugMemory_f
==================
*/
void Sys_DebugMemory_f()
{
	common->Printf( "Total allocation %8dk in %d blocks\n", debug_total_alloc / 1024, debug_total_alloc_count );
	common->Printf( "Current allocation %8dk in %d blocks\n", debug_current_alloc / 1024, debug_current_alloc_count );
}

/*
==================
Sys_MemFrame
==================
*/
void Sys_MemFrame()
{
	if( sys_showMallocs.GetInteger() )
	{
		common->Printf( "Frame: %8dk in %5d blocks\n", debug_frame_alloc / 1024, debug_frame_alloc_count );
	}

	debug_frame_alloc = 0;
	debug_frame_alloc_count = 0;
}

#endif

/*
==================
Sys_FlushCacheMemory

On windows, the vertex buffers are write combined, so they
don't need to be flushed from the cache
==================
*/
void Sys_FlushCacheMemory( void* base, int bytes )
{
}

/*
=============
Sys_Error

Show the early console as an error dialog
=============
*/
static void ErrorReport( const char* text );

void Sys_Error( const char* error, ... )
{
	va_list		argptr;
	char		text[4096];

	va_start( argptr, error );
	idStr::vsnPrintf( text, sizeof( text ), error, argptr );
	va_end( argptr );
	text[ sizeof( text ) - 1 ] = '\0';

	Conbuf_AppendText( text );
	Conbuf_AppendText( "\n" );

	// Daedalus: the old way showed the hidden console window and waited for it to be
	// closed, which froze for good when the error came from the game thread (the main
	// thread waits on it). Say what happened, keep a report, and close.
	ErrorReport( text );

	timeEndPeriod( 1 );
	Sys_StopInputThreads();
	TerminateProcess( GetCurrentProcess(), 1 );
	exit( 1 );
}

/*
========================
Sys_Launch
========================
*/
void Sys_Launch( const char* path, idCmdArgs& args,  void* data, unsigned int dataSize )
{

	TCHAR				szPathOrig[_MAX_PATH];
	STARTUPINFO			si;
	PROCESS_INFORMATION	pi;

	ZeroMemory( &si, sizeof( si ) );
	si.cb = sizeof( si );

	strcpy( szPathOrig, va( "\"%s\" %s", Sys_EXEPath(), ( const char* )data ) );

	if( !CreateProcess( NULL, szPathOrig, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi ) )
	{
		idLib::Error( "Could not start process: '%s' ", szPathOrig );
		return;
	}
	cmdSystem->AppendCommandText( "quit\n" );
}

/*
========================
Sys_GetCmdLine
========================
*/
const char* Sys_GetCmdLine()
{
	return sys_cmdline;
}

/*
========================
Sys_ReLaunch
========================
*/
void Sys_ReLaunch()
{
	TCHAR				szPathOrig[MAX_PRINT_MSG];
	STARTUPINFO			si;
	PROCESS_INFORMATION	pi;

	ZeroMemory( &si, sizeof( si ) );
	si.cb = sizeof( si );

	// DG: we don't have function arguments in Sys_ReLaunch() anymore, everyone only passed
	//     the command-line +" +set com_skipIntroVideos 1" anyway and it was painful on POSIX systems
	//     so let's just add it here.
	idStr cmdLine = Sys_GetCmdLine();
	if( cmdLine.Find( "com_skipIntroVideos" ) < 0 )
	{
		cmdLine.Append( " +set com_skipIntroVideos 1" );
	}

	strcpy( szPathOrig, va( "\"%s\" %s", Sys_EXEPath(), cmdLine.c_str() ) );
	// DG end

	CloseHandle( hProcessMutex );

	if( !CreateProcess( NULL, szPathOrig, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi ) )
	{
		idLib::Error( "Could not start process: '%s' ", szPathOrig );
		return;
	}
	cmdSystem->AppendCommandText( "quit\n" );
}

/*
========================
Sys_ReLaunchWithArgs
========================
*/
void Sys_ReLaunchWithArgs( const char* const* extraArgs, int numExtraArgs )
{
	STARTUPINFO			si;
	PROCESS_INFORMATION	pi;

	ZeroMemory( &si, sizeof( si ) );
	si.cb = sizeof( si );

	// keep the original settings (+set ...) but not commands, which already ran
	idStr cmdLine = va( "\"%s\"", Sys_EXEPath() );
	idCmdArgs original( Sys_GetCmdLine(), true );
	bool keepGroup = false;
	for( int i = 0; i < original.Argc(); i++ )
	{
		const char* arg = original.Argv( i );
		if( arg[0] == '+' )
		{
			keepGroup = idStr::Icmpn( arg, "+set", 4 ) == 0;
		}
		if( keepGroup )
		{
			cmdLine += va( " \"%s\"", arg );
		}
	}
	for( int i = 0; i < numExtraArgs; i++ )
	{
		cmdLine += va( " \"%s\"", extraArgs[i] );
	}
	if( cmdLine.Find( "com_skipIntroVideos" ) < 0 )
	{
		cmdLine.Append( " +set com_skipIntroVideos 1" );
	}

	CloseHandle( hProcessMutex );

	idTempArray<char> buffer( cmdLine.Length() + 1 );
	memcpy( buffer.Ptr(), cmdLine.c_str(), cmdLine.Length() + 1 );
	if( !CreateProcess( NULL, buffer.Ptr(), NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi ) )
	{
		idLib::Error( "Could not start process: '%s' ", cmdLine.c_str() );
		return;
	}
	cmdSystem->AppendCommandText( "quit\n" );
}

/*
==============
Sys_Quit
==============
*/
void Sys_Quit()
{
	timeEndPeriod( 1 );
	Sys_ShutdownInput();
	Sys_DestroyConsole();
	ExitProcess( 0 );
}


/*
==============
Sys_Printf
==============
*/
#define MAXPRINTMSG 4096
void Sys_Printf( const char* fmt, ... )
{
	char		msg[MAXPRINTMSG];

	va_list argptr;
	va_start( argptr, fmt );
	idStr::vsnPrintf( msg, MAXPRINTMSG - 1, fmt, argptr );
	va_end( argptr );
	msg[sizeof( msg ) - 1] = '\0';

	OutputDebugString( msg );

	if( win32.win_outputEditString.GetBool() && idLib::IsMainThread() )
	{
		Conbuf_AppendText( msg );
	}
}

/*
==============
Sys_DebugPrintf
==============
*/
#define MAXPRINTMSG 4096
void Sys_DebugPrintf( const char* fmt, ... )
{
	char msg[MAXPRINTMSG];

	va_list argptr;
	va_start( argptr, fmt );
	idStr::vsnPrintf( msg, MAXPRINTMSG - 1, fmt, argptr );
	msg[ sizeof( msg ) - 1 ] = '\0';
	va_end( argptr );

	OutputDebugString( msg );
}

/*
==============
Sys_DebugVPrintf
==============
*/
void Sys_DebugVPrintf( const char* fmt, va_list arg )
{
	char msg[MAXPRINTMSG];

	idStr::vsnPrintf( msg, MAXPRINTMSG - 1, fmt, arg );
	msg[ sizeof( msg ) - 1 ] = '\0';

	OutputDebugString( msg );
}

/*
==============
Sys_Sleep
==============
*/
void Sys_Sleep( int msec )
{
	Sleep( msec );
}

/*
==============
Sys_ShowWindow
==============
*/
void Sys_ShowWindow( bool show )
{
	::ShowWindow( win32.hWnd, show ? SW_SHOW : SW_HIDE );
}

/*
==============
Sys_IsWindowVisible
==============
*/
bool Sys_IsWindowVisible()
{
	return ( ::IsWindowVisible( win32.hWnd ) != 0 );
}

// RB: Returns absolute path with \\?\ prefix for long path support
wchar_t* MakeWindowsLongPathW( const char* utf8Path )
{
	if( !utf8Path || !utf8Path[0] )
	{
		return NULL;
	}

	int utf16Len = MultiByteToWideChar( CP_UTF8, 0, utf8Path, -1, NULL, 0 );
	if( utf16Len == 0 )
	{
		return NULL;
	}

	// Allocate temporary buffer for initial conversion
	wchar_t* tempPath = ( wchar_t* )malloc( utf16Len * sizeof( wchar_t ) );
	if( !tempPath )
	{
		return NULL;
	}

	// Perform UTF-8 to UTF-16 conversion
	if( MultiByteToWideChar( CP_UTF8, 0, utf8Path, -1, tempPath, utf16Len ) == 0 )
	{
		free( tempPath );
		return NULL;
	}

	// Replace forward slashes with backslashes
	for( int i = 0; tempPath[i]; i++ )
	{
		if( tempPath[i] == L'/' )
		{
			tempPath[i] = L'\\';
		}
	}

	// Convert to absolute path
	wchar_t fullPath[MAX_OSPATH];
	if( GetFullPathNameW( tempPath, MAX_OSPATH, fullPath, NULL ) == 0 )
	{
		free( tempPath );
		return NULL;
	}
	free( tempPath );

	// +4 for \\?\ prefix +1 for null terminator
	size_t fullPathLen = wcslen( fullPath );
	wchar_t* wPath = ( wchar_t* )malloc( ( fullPathLen + 5 ) * sizeof( wchar_t ) );
	if( !wPath )
	{
		return NULL;
	}

	// Add \\?\ prefix for long path support
	swprintf( wPath, fullPathLen + 5, L"\\\\?\\%s", fullPath );
	//wcscpy( wPath, L"\\\\?\\" );
	//wcscat( wPath, fullPath );

	return wPath;
}
// RB end


/*
==============
Sys_Mkdir
==============
*/
void Sys_Mkdir( const char* path )
{
	// RB: support paths longer than 260 characters

	// ignore pure drive-letter paths like "C:"
	if( strlen( path ) == 2 && path[1] == ':' && isalpha( path[0] ) )
	{
		return;
	}

	wchar_t* wPath = MakeWindowsLongPathW( path );
	if( !wPath )
	{
		common->FatalError( "Failed to convert path to wide string: '%s'", path );
		return;
	}

	if( !CreateDirectoryW( wPath, NULL ) )
	{
		DWORD err = GetLastError();

		// don't fatal if directory already exists
		if( err != ERROR_ALREADY_EXISTS )
		{
			common->FatalError( "CreateDirectoryW failed (error %lu)", err );
		}
	}

	free( wPath );
	// RB end
}

/*
=================
Sys_FileTimeStamp
=================
*/
ID_TIME_T Sys_FileTimeStamp( idFileHandle fp )
{
	FILETIME writeTime;
	GetFileTime( fp, NULL, NULL, &writeTime );

	/*
		FILETIME = number of 100-nanosecond ticks since midnight
		1 Jan 1601 UTC. time_t = number of 1-second ticks since
		midnight 1 Jan 1970 UTC. To translate, we subtract a
		FILETIME representation of midnight, 1 Jan 1970 from the
		time in question and divide by the number of 100-ns ticks
		in one second.
	*/

	SYSTEMTIME base_st =
	{
		1970,   // wYear
		1,      // wMonth
		0,      // wDayOfWeek
		1,      // wDay
		0,      // wHour
		0,      // wMinute
		0,      // wSecond
		0       // wMilliseconds
	};

	FILETIME base_ft;
	SystemTimeToFileTime( &base_st, &base_ft );

	LARGE_INTEGER itime;
	itime.QuadPart = reinterpret_cast<LARGE_INTEGER&>( writeTime ).QuadPart;
	itime.QuadPart -= reinterpret_cast<LARGE_INTEGER&>( base_ft ).QuadPart;
	itime.QuadPart /= 10000000LL;
	return itime.QuadPart;
}

/*
========================
Sys_Rmdir
========================
*/
bool Sys_Rmdir( const char* path )
{
	// RB: support paths longer than 260 characters
	wchar_t* wPath = MakeWindowsLongPathW( path );
	if( !wPath )
	{
		common->FatalError( "Failed to convert path to wide string: '%s'", path );
		return false;
	}

	BOOL success = RemoveDirectoryW( wPath );
	if( success == 0 )
	{
		DWORD err = GetLastError();
		common->FatalError( "RemoveDirectoryW failed (error %lu)", err );
	}

	free( wPath );
	return success != 0;
}

/*
========================
Sys_IsFileWritable
========================
*/
bool Sys_IsFileWritable( const char* path )
{
	struct _stat st;
	if( _stat( path, &st ) == -1 )
	{
		return true;
	}
	return ( st.st_mode & S_IWRITE ) != 0;
}

/*
========================
Sys_IsFolder
========================
*/
sysFolder_t Sys_IsFolder( const char* path )
{
	wchar_t* wPath = MakeWindowsLongPathW( path );
	if( !wPath )
	{
		return FOLDER_ERROR;
	}

	struct _stat buffer;
	int result = _wstat( wPath, &buffer );
	free( wPath );

	if( result < 0 )
	{
		return FOLDER_ERROR;
	}
	return ( buffer.st_mode & _S_IFDIR ) != 0 ? FOLDER_YES : FOLDER_NO;
}

/*
==============
Sys_Cwd
==============
*/
const char* Sys_Cwd()
{
	// RB: returns the current working directory as a UTF-8 string (static buffer) using the Windows wide-character API
	static char cwd[MAX_OSPATH];
	wchar_t wbuf[MAX_OSPATH];

	DWORD len = GetCurrentDirectoryW( MAX_OSPATH, wbuf );
	if( len == 0 || len >= MAX_OSPATH )
	{
		common->FatalError( "GetCurrentDirectoryW failed (error %lu)", GetLastError() );
		return NULL;
	}

	int result = WideCharToMultiByte( CP_UTF8, 0, wbuf, -1, cwd, sizeof( cwd ), NULL, NULL );
	if( result == 0 )
	{
		common->FatalError( "WideCharToMultiByte failed (error %lu)", GetLastError() );
		return NULL;
	}

	cwd[MAX_OSPATH - 1] = 0; // Ensure null termination
	return cwd;
}

/*
==============
WidePath2ASCI

raynorpat: shamelessly ripped from dhwem3
==============
*/
static int WidePath2ASCI( char* dst, size_t size, const WCHAR* src )
{
	int len;
	BOOL default_char = FALSE;

	// test if we can convert lossless
	len = WideCharToMultiByte( CP_ACP, 0, src, -1, dst, size, NULL, &default_char );
	if( default_char )
	{
		// The following lines implement a horrible hack to connect the UTF-16 WinAPI to the ASCII doom3 strings.
		// While this should work in most cases, it'll fail if the "Windows to DOS filename translation" is switched off.
		// In that case the function will return NULL.
		WCHAR w[MAX_OSPATH];
		len = GetShortPathNameW( src, w, sizeof( w ) );
		if( len == 0 )
		{
			return 0;
		}

		// Since the DOS path contains no UTF-16 characters, convert it to the system's default code page
		len = WideCharToMultiByte( CP_ACP, 0, w, len, dst, size - 1, NULL, NULL );
	}

	if( len == 0 )
	{
		return 0;
	}

	dst[len] = 0;
	// Replace backslashes by slashes
	for( int i = 0; i < len; ++i )
	{
		if( dst[i] == '\\' )
		{
			dst[i] = '/';
		}
	}

	// cut trailing slash
	if( dst[len - 1] == '/' )
	{
		dst[len - 1] = 0;
		len--;
	}

	return len;
}

/*
==============
Sys_SteamBasePath
==============
*/
static char steamPathBuffer[MAX_OSPATH] = { 0 };

static const char* Sys_SteamBasePath()
{
#if defined(STEAMPATH_NAME) || defined(STEAMPATH_APPID)
	WCHAR wideBuffer[MAX_OSPATH] = { 0 };
	HKEY steamRegKey;
	DWORD steamRegKeyLen = MAX_OSPATH;

	// Let's try the Steam appid path first
#ifdef STEAMPATH_APPID
	if( !RegOpenKeyExW( HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Steam App " STEAMPATH_APPID, 0, KEY_QUERY_VALUE, &steamRegKey ) )
	{
		if( !RegQueryValueExW( steamRegKey, L"InstallLocation", NULL, NULL, ( LPBYTE )wideBuffer, &steamRegKeyLen ) )
		{
			// Convert our path from widechar to asci
			if( WidePath2ASCI( steamPathBuffer, steamRegKeyLen, wideBuffer ) )
			{
				if( Sys_IsFolder( steamPathBuffer ) == FOLDER_YES )
				{
					common->Printf( "^4Using Steam app id base path '%s'\n", steamPathBuffer );
					return steamPathBuffer;
				}
			}
		}

		RegCloseKey( steamRegKey );
	}
#endif

	// Let's try the Steam install path next (this only works if the user has the default steamlibrary set to match the install path)
#ifdef STEAMPATH_NAME
	if( !RegOpenKeyEx( HKEY_CURRENT_USER, "Software\\Valve\\Steam", 0, KEY_QUERY_VALUE | KEY_WOW64_32KEY, &steamRegKey ) )
	{
		steamRegKeyLen = MAX_OSPATH; // reset steamRegKeyLen to MAX_OSPATH from above
		if( !RegQueryValueEx( steamRegKey, "SteamPath", NULL, NULL, ( LPBYTE )wideBuffer, &steamRegKeyLen ) )
		{
			if( !RegQueryValueEx( steamRegKey, "InstallPath", NULL, NULL, ( LPBYTE )wideBuffer, &steamRegKeyLen ) )
			{
				// Convert our path from widechar to asci
				if( WidePath2ASCI( steamPathBuffer, steamRegKeyLen, wideBuffer ) )
				{
					idStr steamInstallPath;
					steamInstallPath = steamPathBuffer;
					steamInstallPath.AppendPath( "steamapps\\common\\" STEAMPATH_NAME );
					if( Sys_IsFolder( steamInstallPath.c_str() ) == FOLDER_YES )
					{
						common->Printf( "^4Using Steam install base path '%s'\n", steamInstallPath.c_str() );
						return steamInstallPath.c_str();
					}
				}
			}
		}
	}
#endif
#endif

	return steamPathBuffer;
}

/*
================
Sys_GogBasePath
================
*/
static char gogPathBuffer[MAX_OSPATH] = { 0 };

static const char* Sys_GogBasePath()
{
#ifdef GOGPATH_ID
	HKEY gogRegKey;
	DWORD gogRegKeyLen = MAX_OSPATH;
	WCHAR wideBuffer[MAX_OSPATH] = { 0 };

	// Let's try checking the GOG.com launcher game ID
	if( !RegOpenKeyEx( HKEY_LOCAL_MACHINE, "SOFTWARE\\GOG.com\\Games\\" GOGPATH_ID, 0, KEY_QUERY_VALUE | KEY_WOW64_32KEY, &gogRegKey ) )
	{
		if( !RegQueryValueEx( gogRegKey, "PATH", NULL, NULL, ( LPBYTE )gogPathBuffer, &gogRegKeyLen ) )
		{
			// Convert our path from widechar to asci
			if( WidePath2ASCI( gogPathBuffer, gogRegKeyLen, wideBuffer ) )
			{
				common->Printf( "^4Using GOG.com Game ID base path '%s'\n", gogPathBuffer );
				return gogPathBuffer;
			}
		}

		RegCloseKey( gogRegKey );
	}
#endif

	return gogPathBuffer;
}

/*
==============
Sys_DefaultBasePath
==============
*/
const char* Sys_DefaultBasePath()
{
	idStr testbase;

	// Try the exe path first
	basepath = Sys_EXEPath();
	if( basepath.Length() )
	{
		basepath.StripFilename();
		testbase = basepath;
		testbase += "/";
		testbase += BASE_GAMEDIR;
		if( Sys_IsFolder( testbase.c_str() ) == FOLDER_YES )
		{
			return basepath.c_str();
		}
		else
		{
			common->Printf( "no '%s' directory in exe path %s, skipping\n", BASE_GAMEDIR, basepath.c_str() );
		}
	}

	// Try the Steam path next
	basepath = Sys_SteamBasePath();
	if( basepath.Length() && win32.sys_useSteamPath.GetBool() )
	{
		testbase = basepath;
		testbase += "/";
		testbase += BASE_GAMEDIR;
		if( Sys_IsFolder( testbase.c_str() ) == FOLDER_YES )
		{
			return basepath.c_str();
		}
		else
		{
			common->Printf( "no '%s' directory in Steam path %s, skipping\n", BASE_GAMEDIR, basepath.c_str() );
		}
	}

	// Try the GOG.com path next
	basepath = Sys_GogBasePath();
	if( basepath.Length() && win32.sys_useGOGPath.GetBool() )
	{
		testbase = basepath;
		testbase += "/";
		testbase += BASE_GAMEDIR;
		if( Sys_IsFolder( testbase.c_str() ) == FOLDER_YES )
		{
			return basepath.c_str();
		}
		else
		{
			common->Printf( "no '%s' directory in GOG.com path %s, skipping\n", BASE_GAMEDIR, basepath.c_str() );
		}
	}

	// Finally, try the current working directory as a fallback
	return Sys_Cwd();
}

// Vista shit
typedef HRESULT( WINAPI* SHGetKnownFolderPath_t )( const GUID& rfid, DWORD dwFlags, HANDLE hToken, PWSTR* ppszPath );
// NOTE: FOLIDERID_SavedGames is already exported from in shell32.dll in Windows 7.  We can only detect
// the compiler version, but that doesn't doesn't tell us which version of the OS we're linking against.
// This GUID value should never change, so we name it something other than FOLDERID_SavedGames to get
// around this problem.
const GUID FOLDERID_SavedGames_IdTech5 = { 0x4c5c32ff, 0xbb9d, 0x43b0, { 0xb5, 0xb4, 0x2d, 0x72, 0xe5, 0x4e, 0xaa, 0xa4 } };

/*
==============
Sys_DefaultSavePath
==============
*/
const char* Sys_DefaultSavePath()
{
	static char savePath[ MAX_PATH ];
	memset( savePath, 0, MAX_PATH );

	HMODULE hShell = LoadLibrary( "shell32.dll" );
	if( hShell )
	{
		SHGetKnownFolderPath_t SHGetKnownFolderPath = ( SHGetKnownFolderPath_t )GetProcAddress( hShell, "SHGetKnownFolderPath" );
		if( SHGetKnownFolderPath )
		{
			wchar_t* path;

			// RB FIXME?
#if defined(__MINGW32__)
			if( SUCCEEDED( SHGetKnownFolderPath( FOLDERID_SavedGames_IdTech5, CSIDL_FLAG_CREATE, 0, &path ) ) )
#else
			if( SUCCEEDED( SHGetKnownFolderPath( FOLDERID_SavedGames_IdTech5, CSIDL_FLAG_CREATE | CSIDL_FLAG_PER_USER_INIT, 0, &path ) ) )
#endif
				// RB end
			{
				if( wcstombs( savePath, path, MAX_PATH ) > MAX_PATH )
				{
					savePath[0] = 0;
				}
				CoTaskMemFree( path );
			}
		}
		FreeLibrary( hShell );
	}

	if( savePath[0] == 0 )
	{
		// RB: looks like a bug in the shlobj.h
#if defined(__MINGW32__)
		SHGetFolderPath( NULL, CSIDL_PERSONAL | CSIDL_FLAG_CREATE, NULL, 1, savePath );
#else
		SHGetFolderPath( NULL, CSIDL_PERSONAL | CSIDL_FLAG_CREATE, NULL, SHGFP_TYPE_CURRENT, savePath );
#endif
		// RB end
		strcat( savePath, "\\My Games" );
	}

	strcat( savePath, SAVE_PATH );

	return savePath;
}

/*
==============
Sys_EXEPath
==============
*/
const char* Sys_EXEPath()
{
	static char exe[ MAX_OSPATH ];
	GetModuleFileName( NULL, exe, sizeof( exe ) - 1 );
	return exe;
}

/*
==============
Sys_ListFiles
==============
*/
static void ListFilesRecursive( const wchar_t* baseDir, const wchar_t* pattern, idStrList& list, size_t baseLen )
{
	wchar_t searchPath[MAX_OSPATH];
	swprintf( searchPath, MAX_OSPATH, L"%s\\*", baseDir );

	WIN32_FIND_DATAW findData;
	HANDLE hFind = FindFirstFileW( searchPath, &findData );
	if( hFind == INVALID_HANDLE_VALUE )
	{
		return;
	}

	do
	{
		if( wcscmp( findData.cFileName, L"." ) == 0 || wcscmp( findData.cFileName, L".." ) == 0 )
		{
			continue;
		}

		wchar_t fullPath[MAX_OSPATH];
		swprintf( fullPath, MAX_OSPATH, L"%s\\%s", baseDir, findData.cFileName );

		bool isDir = ( findData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ) != 0;

		if( isDir )
		{
			ListFilesRecursive( fullPath, pattern, list, baseLen );
		}
		else if( PathMatchSpecW( findData.cFileName, pattern ) )
		{
			char utf8Name[MAX_OSPATH];
			int len = WideCharToMultiByte( CP_UTF8, 0, fullPath + baseLen, -1, utf8Name, sizeof( utf8Name ), NULL, NULL );
			if( len > 0 )
			{
				list.Append( utf8Name );
			}
		}
	}
	while( FindNextFileW( hFind, &findData ) );

	FindClose( hFind );
}


int Sys_ListFiles( const char* directory, const char* extension, idStrList& list )
{
#if 0
	idStr		search;
	struct _finddata_t findinfo;
	// RB: 64 bit fixes, changed int to intptr_t
	intptr_t	findhandle;
	// RB end
	int			flag;

	if( !extension )
	{
		extension = "";
	}

	// passing a slash as extension will find directories
	if( extension[0] == '/' && extension[1] == 0 )
	{
		extension = "";
		flag = 0;
	}
	else
	{
		flag = _A_SUBDIR;
	}

	sprintf( search, "%s\\*%s", directory, extension );

	// search
	list.Clear();

	findhandle = _findfirst( search, &findinfo );
	if( findhandle == -1 )
	{
		return -1;
	}

	do
	{
		if( flag ^ ( findinfo.attrib & _A_SUBDIR ) )
		{
			list.Append( findinfo.name );
		}
	}
	while( _findnext( findhandle, &findinfo ) != -1 );

	_findclose( findhandle );

	return list.Num();
#else
	// RB: support paths longer than 260 characters
	wchar_t* wDir = MakeWindowsLongPathW( directory );
	if( !wDir )
	{
		common->FatalError( "Failed to convert path to wide string: '%s'", directory );
		return -1;
	}

	// Daedalus: a slash asks for the folders directly inside, as on the other platforms
	if( extension && extension[0] == '/' && extension[1] == 0 )
	{
		list.Clear();
		wchar_t searchPath[MAX_OSPATH];
		swprintf( searchPath, MAX_OSPATH, L"%s\\*", wDir );
		free( wDir );
		WIN32_FIND_DATAW findData;
		HANDLE hFind = FindFirstFileW( searchPath, &findData );
		if( hFind == INVALID_HANDLE_VALUE )
		{
			return -1;
		}
		do
		{
			if( ( findData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ) == 0 ||
					wcscmp( findData.cFileName, L"." ) == 0 || wcscmp( findData.cFileName, L".." ) == 0 )
			{
				continue;
			}
			char utf8Name[MAX_OSPATH];
			if( WideCharToMultiByte( CP_UTF8, 0, findData.cFileName, -1, utf8Name, sizeof( utf8Name ), NULL, NULL ) > 0 )
			{
				list.Append( utf8Name );
			}
		}
		while( FindNextFileW( hFind, &findData ) );
		FindClose( hFind );
		return list.Num();
	}

	idStr extPattern = "*";
	if( extension && extension[0] )
	{
		extPattern += extension;
	}

	// convert extension pattern to wide string
	int extLen = MultiByteToWideChar( CP_UTF8, 0, extPattern.c_str(), -1, NULL, 0 );
	wchar_t* wPattern = ( wchar_t* )malloc( extLen * sizeof( wchar_t ) );
	if( !wPattern )
	{
		free( wDir );
		return -1;
	}
	MultiByteToWideChar( CP_UTF8, 0, extPattern.c_str(), -1, wPattern, extLen );

	idStrList tempList;
	size_t baseLen = wcslen( wDir );
	ListFilesRecursive( wDir, wPattern, tempList, baseLen + 1 ); // +1 to skip path separator

	// convert to forward slashes to tab completion works
	for( auto& s : tempList )
	{
		s.BackSlashesToSlashes();
		list.Append( s.c_str() );
	}

	free( wDir );
	free( wPattern );
	return list.Num();
	// RB end
#endif
}


/*
================
Sys_GetClipboardData
================
*/
char* Sys_GetClipboardData()
{
	char* data = NULL;
	char* cliptext;

	if( OpenClipboard( NULL ) != 0 )
	{
		HANDLE hClipboardData;

		if( ( hClipboardData = GetClipboardData( CF_TEXT ) ) != 0 )
		{
			if( ( cliptext = ( char* )GlobalLock( hClipboardData ) ) != 0 )
			{
				data = ( char* )Mem_Alloc( GlobalSize( hClipboardData ) + 1, TAG_CRAP );
				strcpy( data, cliptext );
				GlobalUnlock( hClipboardData );

				strtok( data, "\n\r\b" );
			}
		}
		CloseClipboard();
	}
	return data;
}

/*
================
Sys_SetClipboardData
================
*/
void Sys_SetClipboardData( const char* string )
{
	HGLOBAL HMem;
	char* PMem;

	// allocate memory block
	HMem = ( char* )::GlobalAlloc( GMEM_MOVEABLE | GMEM_DDESHARE, strlen( string ) + 1 );
	if( HMem == NULL )
	{
		return;
	}
	// lock allocated memory and obtain a pointer
	PMem = ( char* )::GlobalLock( HMem );
	if( PMem == NULL )
	{
		return;
	}
	// copy text into allocated memory block
	lstrcpy( PMem, string );
	// unlock allocated memory
	::GlobalUnlock( HMem );
	// open Clipboard
	if( !OpenClipboard( 0 ) )
	{
		::GlobalFree( HMem );
		return;
	}
	// remove current Clipboard contents
	EmptyClipboard();
	// supply the memory handle to the Clipboard
	SetClipboardData( CF_TEXT, HMem );
	HMem = 0;
	// close Clipboard
	CloseClipboard();
}

/*
========================
ExecOutputFn
========================
*/
static void ExecOutputFn( const char* text )
{
	idLib::Printf( text );
}


/*
========================
Sys_Exec

if waitMsec is INFINITE, completely block until the process exits
If waitMsec is -1, don't wait for the process to exit
Other waitMsec values will allow the workFn to be called at those intervals.
========================
*/
bool Sys_Exec(	const char* appPath, const char* workingPath, const char* args,
				execProcessWorkFunction_t workFn, execOutputFunction_t outputFn, const int waitMS,
				unsigned int& exitCode )
{
	exitCode = 0;
	SECURITY_ATTRIBUTES secAttr;
	secAttr.nLength = sizeof( SECURITY_ATTRIBUTES );
	secAttr.bInheritHandle = TRUE;
	secAttr.lpSecurityDescriptor = NULL;

	HANDLE hStdOutRead;
	HANDLE hStdOutWrite;
	CreatePipe( &hStdOutRead, &hStdOutWrite, &secAttr, 0 );
	SetHandleInformation( hStdOutRead, HANDLE_FLAG_INHERIT, 0 );

	HANDLE hStdInRead;
	HANDLE hStdInWrite;
	CreatePipe( &hStdInRead, &hStdInWrite, &secAttr, 0 );
	SetHandleInformation( hStdInWrite, HANDLE_FLAG_INHERIT, 0 );

	STARTUPINFO si;
	memset( &si, 0, sizeof( si ) );
	si.cb = sizeof( si );
	si.hStdError = hStdOutWrite;
	si.hStdOutput = hStdOutWrite;
	si.hStdInput = hStdInRead;
	si.wShowWindow = FALSE;
	si.dwFlags |= STARTF_USESHOWWINDOW | STARTF_USESTDHANDLES;

	PROCESS_INFORMATION pi;
	memset( &pi, 0, sizeof( pi ) );

	if( outputFn != NULL )
	{
		outputFn( va( "^2Executing Process: ^7%s\n^2working path: ^7%s\n^2args: ^7%s\n", appPath, workingPath, args ) );
	}
	else
	{
		outputFn = ExecOutputFn;
	}

	// we duplicate args here so we can concatenate the exe name and args into a single command line
	const char* imageName = appPath;
	char* cmdLine = NULL;
	{
		// if we have any args, we need to copy them to a new buffer because CreateProcess modifies
		// the command line buffer.
		if( args != NULL )
		{
			if( appPath != NULL )
			{
				int len = idStr::Length( args ) + idStr::Length( appPath ) + 1 /* for space */ + 1 /* for NULL terminator */ + 2 /* app quotes */;
				cmdLine = ( char* )Mem_Alloc( len, TAG_TEMP );
				// note that we're putting quotes around the appPath here because when AAS2.exe gets an app path with spaces
				// in the path "w:/zion/build/win32/Debug with Inlines/AAS2.exe" it gets more than one arg for the app name,
				// which it most certainly should not, so I am assuming this is a side effect of using CreateProcess.
				idStr::snPrintf( cmdLine, len, "\"%s\" %s", appPath, args );
			}
			else
			{
				int len = idStr::Length( args ) + 1;
				cmdLine = ( char* )Mem_Alloc( len, TAG_TEMP );
				idStr::Copynz( cmdLine, args, len );
			}
			// the image name should always be NULL if we have command line arguments because it is already
			// prefixed to the command line.
			imageName = NULL;
		}
	}

	BOOL result = CreateProcess( imageName, ( LPSTR )cmdLine, NULL, NULL, TRUE, 0, NULL, workingPath, &si, &pi );

	if( result == FALSE )
	{
		TCHAR szBuf[1024];
		LPVOID lpMsgBuf;
		DWORD dw = GetLastError();

		FormatMessage(
			FORMAT_MESSAGE_ALLOCATE_BUFFER |
			FORMAT_MESSAGE_FROM_SYSTEM,
			NULL,
			dw,
			MAKELANGID( LANG_NEUTRAL, SUBLANG_DEFAULT ),
			( LPTSTR ) &lpMsgBuf,
			0, NULL );

		wsprintf( szBuf, "%d: %s", dw, lpMsgBuf );
		if( outputFn != NULL )
		{
			outputFn( szBuf );
		}
		LocalFree( lpMsgBuf );
		if( cmdLine != NULL )
		{
			Mem_Free( cmdLine );
		}
		return false;
	}
	else if( waitMS >= 0 )  	// if waitMS == -1, don't wait for process to exit
	{
		DWORD ec = 0;
		DWORD wait = 0;
		char buffer[ 4096 ];
		for( ; ; )
		{
			wait = WaitForSingleObject( pi.hProcess, waitMS );
			GetExitCodeProcess( pi.hProcess, &ec );

			DWORD bytesRead = 0;
			DWORD bytesAvail = 0;
			DWORD bytesLeft = 0;
			BOOL ok = PeekNamedPipe( hStdOutRead, NULL, 0, NULL, &bytesAvail, &bytesLeft );
			if( ok && bytesAvail != 0 )
			{
				ok = ReadFile( hStdOutRead, buffer, sizeof( buffer ) - 3, &bytesRead, NULL );
				if( ok && bytesRead > 0 )
				{
					buffer[ bytesRead ] = '\0';
					if( outputFn != NULL )
					{
						int length = 0;
						for( int i = 0; buffer[i] != '\0'; i++ )
						{
							if( buffer[i] != '\r' )
							{
								buffer[length++] = buffer[i];
							}
						}
						buffer[length++] = '\0';
						outputFn( buffer );
					}
				}
			}

			if( ec != STILL_ACTIVE )
			{
				exitCode = ec;
				break;
			}

			if( workFn != NULL )
			{
				if( !workFn() )
				{
					TerminateProcess( pi.hProcess, 0 );
					break;
				}
			}
		}
	}

	// this assumes that windows duplicates the command line string into the created process's
	// environment space.
	if( cmdLine != NULL )
	{
		Mem_Free( cmdLine );
	}

	CloseHandle( pi.hProcess );
	CloseHandle( pi.hThread );
	CloseHandle( hStdOutRead );
	CloseHandle( hStdOutWrite );
	CloseHandle( hStdInRead );
	CloseHandle( hStdInWrite );
	return true;
}

/*
========================================================================

DLL Loading

========================================================================
*/

/*
=====================
Sys_DLL_Load
=====================
*/
// RB: 64 bit fixes, changed int to intptr_t
intptr_t Sys_DLL_Load( const char* dllName )
{
	HINSTANCE libHandle = LoadLibrary( dllName );
	return ( intptr_t )libHandle;
}

/*
=====================
Sys_DLL_GetProcAddress
=====================
*/
void* Sys_DLL_GetProcAddress( intptr_t dllHandle, const char* procName )
{
	// RB: added missing cast
	return ( void* ) GetProcAddress( ( HINSTANCE )dllHandle, procName );
}

/*
=====================
Sys_DLL_Unload
=====================
*/
void Sys_DLL_Unload( intptr_t dllHandle )
{
	if( !dllHandle )
	{
		return;
	}

	if( FreeLibrary( ( HINSTANCE )dllHandle ) == 0 )
	{
		int lastError = GetLastError();
		LPVOID lpMsgBuf;
		FormatMessage(
			FORMAT_MESSAGE_ALLOCATE_BUFFER,
			NULL,
			lastError,
			MAKELANGID( LANG_NEUTRAL, SUBLANG_DEFAULT ), // Default language
			( LPTSTR ) &lpMsgBuf,
			0,
			NULL
		);

		Sys_Error( "Sys_DLL_Unload: FreeLibrary failed - %s (%d)", lpMsgBuf, lastError );
	}
}
// RB end

/*
========================================================================

EVENT LOOP

========================================================================
*/

#define	MAX_QUED_EVENTS		256
#define	MASK_QUED_EVENTS	( MAX_QUED_EVENTS - 1 )

sysEvent_t	eventQue[MAX_QUED_EVENTS];
int			eventHead = 0;
int			eventTail = 0;

/*
================
Sys_QueEvent

Ptr should either be null, or point to a block of data that can
be freed by the game later.
================
*/
void Sys_QueEvent( sysEventType_t type, int value, int value2, int ptrLength, void* ptr, int inputDeviceNum )
{
	sysEvent_t* ev = &eventQue[ eventHead & MASK_QUED_EVENTS ];

	if( eventHead - eventTail >= MAX_QUED_EVENTS )
	{
		common->Printf( "Sys_QueEvent: overflow\n" );
		// we are discarding an event, but don't leak memory
		if( ev->evPtr )
		{
			Mem_Free( ev->evPtr );
		}
		eventTail++;
	}

	eventHead++;

	ev->evType = type;
	ev->evValue = value;
	ev->evValue2 = value2;
	ev->evPtrLength = ptrLength;
	ev->evPtr = ptr;
	ev->inputDevice = inputDeviceNum;
}

/*
=============
Sys_PumpEvents

This allows windows to be moved during renderbump
=============
*/
void Sys_PumpEvents()
{
	MSG msg;

	// pump the message loop
	while( PeekMessage( &msg, NULL, 0, 0, PM_NOREMOVE ) )
	{
		if( !GetMessage( &msg, NULL, 0, 0 ) )
		{
			common->Quit();
		}

		// save the msg time, because wndprocs don't have access to the timestamp
		if( win32.sysMsgTime && win32.sysMsgTime > ( int )msg.time )
		{
			// don't ever let the event times run backwards
//			common->Printf( "Sys_PumpEvents: win32.sysMsgTime (%i) > msg.time (%i)\n", win32.sysMsgTime, msg.time );
		}
		else
		{
			win32.sysMsgTime = msg.time;
		}

		TranslateMessage( &msg );
		DispatchMessage( &msg );
	}
}

/*
================
Sys_GenerateEvents
================
*/
void Sys_GenerateEvents()
{
	static int entered = false;
	char* s;

	if( entered )
	{
		return;
	}
	entered = true;

	// pump the message loop
	Sys_PumpEvents();

	// grab or release the mouse cursor if necessary
	IN_Frame();

	// check for console commands
	s = Sys_ConsoleInput();
	if( s )
	{
		char*	b;
		int		len;

		len = strlen( s ) + 1;
		b = ( char* )Mem_Alloc( len, TAG_EVENTS );
		strcpy( b, s );
		Sys_QueEvent( SE_CONSOLE, 0, 0, len, b, 0 );
	}

	entered = false;
}

/*
================
Sys_ClearEvents
================
*/
void Sys_ClearEvents()
{
	eventHead = eventTail = 0;
}

/*
================
Sys_GetEvent
================
*/
sysEvent_t Sys_GetEvent()
{
	sysEvent_t	ev;

	// return if we have data
	if( eventHead > eventTail )
	{
		eventTail++;
		return eventQue[( eventTail - 1 ) & MASK_QUED_EVENTS ];
	}

	// return the empty event
	memset( &ev, 0, sizeof( ev ) );

	return ev;
}

//================================================================

/*
=================
Sys_In_Restart_f

Restart the input subsystem
=================
*/
void Sys_In_Restart_f( const idCmdArgs& args )
{
	Sys_ShutdownInput();
	Sys_InitInput();
}

/*
================
Sys_AlreadyRunning

returns true if there is a copy of D3 running already
================
*/
bool Sys_AlreadyRunning()
{
#ifndef DEBUG
	if( !win32.win_allowMultipleInstances.GetBool() )
	{
		hProcessMutex = ::CreateMutex( NULL, FALSE, "DOOM3" );
		if( ::GetLastError() == ERROR_ALREADY_EXISTS || ::GetLastError() == ERROR_ACCESS_DENIED )
		{
			return true;
		}
	}
#endif
	return false;
}

/*
================
Sys_Init

The cvar system must already be setup
================
*/
#define OSR2_BUILD_NUMBER 1111
#define WIN98_BUILD_NUMBER 1998

void Sys_Init()
{

	CoInitialize( NULL );

	// get WM_TIMER messages pumped every millisecond
//	SetTimer( NULL, 0, 100, NULL );

	cmdSystem->AddCommand( "in_restart", Sys_In_Restart_f, CMD_FL_SYSTEM, "restarts the input system" );

	//
	// Windows user name
	//
	win32.win_username.SetString( Sys_GetCurrentUser() );

	//
	// Windows version
	//
	win32.osversion.dwOSVersionInfoSize = sizeof( win32.osversion );

	if( !GetVersionEx( ( LPOSVERSIONINFO )&win32.osversion ) )
	{
		Sys_Error( "Couldn't get OS info" );
	}

	if( win32.osversion.dwMajorVersion < 4 )
	{
		Sys_Error( GAME_NAME " requires Windows version 4 (NT) or greater" );
	}
	if( win32.osversion.dwPlatformId == VER_PLATFORM_WIN32s )
	{
		Sys_Error( GAME_NAME " doesn't run on Win32s" );
	}

	if( win32.osversion.dwPlatformId == VER_PLATFORM_WIN32_NT )
	{
		if( win32.osversion.dwMajorVersion <= 4 )
		{
			win32.sys_arch.SetString( "WinNT (NT)" );
		}
		else if( win32.osversion.dwMajorVersion == 5 && win32.osversion.dwMinorVersion == 0 )
		{
			win32.sys_arch.SetString( "Win2K (NT)" );
		}
		else if( win32.osversion.dwMajorVersion == 5 && win32.osversion.dwMinorVersion == 1 )
		{
			win32.sys_arch.SetString( "WinXP (NT)" );
		}
		else if( win32.osversion.dwMajorVersion == 6 )
		{
			win32.sys_arch.SetString( "Vista" );
		}
		else if( win32.osversion.dwMajorVersion == 6 && win32.osversion.dwMinorVersion == 1 )
		{
			win32.sys_arch.SetString( "Win7" );
		}
		else if( win32.osversion.dwMajorVersion == 6 && win32.osversion.dwMinorVersion == 2 )
		{
			win32.sys_arch.SetString( "Win8" );
		}
		else if( win32.osversion.dwMajorVersion == 6 && win32.osversion.dwMinorVersion == 3 )
		{
			win32.sys_arch.SetString( "Win8.1" );
		}
		else
		{
			win32.sys_arch.SetString( "Unknown NT variant" );
		}
	}
	else if( win32.osversion.dwPlatformId == VER_PLATFORM_WIN32_WINDOWS )
	{
		if( win32.osversion.dwMajorVersion == 4 && win32.osversion.dwMinorVersion == 0 )
		{
			// Win95
			if( win32.osversion.szCSDVersion[1] == 'C' )
			{
				win32.sys_arch.SetString( "Win95 OSR2 (95)" );
			}
			else
			{
				win32.sys_arch.SetString( "Win95 (95)" );
			}
		}
		else if( win32.osversion.dwMajorVersion == 4 && win32.osversion.dwMinorVersion == 10 )
		{
			// Win98
			if( win32.osversion.szCSDVersion[1] == 'A' )
			{
				win32.sys_arch.SetString( "Win98SE (95)" );
			}
			else
			{
				win32.sys_arch.SetString( "Win98 (95)" );
			}
		}
		else if( win32.osversion.dwMajorVersion == 4 && win32.osversion.dwMinorVersion == 90 )
		{
			// WinMe
			win32.sys_arch.SetString( "WinMe (95)" );
		}
		else
		{
			win32.sys_arch.SetString( "Unknown 95 variant" );
		}
	}
	else
	{
		win32.sys_arch.SetString( "unknown Windows variant" );
	}

	//
	// CPU type
	//
	if( !idStr::Icmp( win32.sys_cpustring.GetString(), "detect" ) )
	{
		idStr string;

		common->Printf( "%1.0f MHz ", Sys_ClockTicksPerSecond() / 1000000.0f );

		win32.cpuid = Sys_GetCPUId();

		string.Clear();

		if( win32.cpuid & CPUID_AMD )
		{
			string += "AMD CPU";
		}
		else if( win32.cpuid & CPUID_INTEL )
		{
			string += "Intel CPU";
		}
		else if( win32.cpuid & CPUID_UNSUPPORTED )
		{
			string += "unsupported CPU";
		}
		else
		{
			string += "generic CPU";
		}

		string += " with ";
		if( win32.cpuid & CPUID_MMX )
		{
			string += "MMX & ";
		}
		if( win32.cpuid & CPUID_3DNOW )
		{
			string += "3DNow! & ";
		}
		if( win32.cpuid & CPUID_SSE )
		{
			string += "SSE & ";
		}
		if( win32.cpuid & CPUID_SSE2 )
		{
			string += "SSE2 & ";
		}
		if( win32.cpuid & CPUID_SSE3 )
		{
			string += "SSE3 & ";
		}
		if( win32.cpuid & CPUID_HTT )
		{
			string += "HTT & ";
		}
		string.StripTrailing( " & " );
		string.StripTrailing( " with " );
		win32.sys_cpustring.SetString( string );
	}
	else
	{
		common->Printf( "forcing CPU type to " );
		idLexer src( win32.sys_cpustring.GetString(), idStr::Length( win32.sys_cpustring.GetString() ), "sys_cpustring" );
		idToken token;

		int id = CPUID_NONE;
		while( src.ReadToken( &token ) )
		{
			if( token.Icmp( "generic" ) == 0 )
			{
				id |= CPUID_GENERIC;
			}
			else if( token.Icmp( "intel" ) == 0 )
			{
				id |= CPUID_INTEL;
			}
			else if( token.Icmp( "amd" ) == 0 )
			{
				id |= CPUID_AMD;
			}
			else if( token.Icmp( "mmx" ) == 0 )
			{
				id |= CPUID_MMX;
			}
			else if( token.Icmp( "3dnow" ) == 0 )
			{
				id |= CPUID_3DNOW;
			}
			else if( token.Icmp( "sse" ) == 0 )
			{
				id |= CPUID_SSE;
			}
			else if( token.Icmp( "sse2" ) == 0 )
			{
				id |= CPUID_SSE2;
			}
			else if( token.Icmp( "sse3" ) == 0 )
			{
				id |= CPUID_SSE3;
			}
			else if( token.Icmp( "htt" ) == 0 )
			{
				id |= CPUID_HTT;
			}
		}
		if( id == CPUID_NONE )
		{
			common->Printf( "WARNING: unknown sys_cpustring '%s'\n", win32.sys_cpustring.GetString() );
			id = CPUID_GENERIC;
		}
		win32.cpuid = ( cpuid_t ) id;
	}

	common->Printf( "%s\n", win32.sys_cpustring.GetString() );
	if( ( win32.cpuid & CPUID_SSE2 ) == 0 )
	{
		common->Error( "SSE2 not supported!" );
	}

	win32.g_Joystick.Init();
}

/*
================
Sys_Shutdown
================
*/
void Sys_Shutdown()
{
	basepath.Clear();

	CoUninitialize();
}

/*
================
Sys_GetProcessorId
================
*/
cpuid_t Sys_GetProcessorId()
{
	return win32.cpuid;
}

/*
================
Sys_GetProcessorString
================
*/
const char* Sys_GetProcessorString()
{
	return win32.sys_cpustring.GetString();
}

//=======================================================================

//#define SET_THREAD_AFFINITY


/*
====================
Win_Frame
====================
*/
void Win_Frame()
{
	// if "viewlog" has been modified, show or hide the log console
	if( win32.win_viewlog.IsModified() )
	{
		win32.win_viewlog.ClearModified();
	}
}

/*
====================
GetExceptionCodeInfo
====================
*/
const char* GetExceptionCodeInfo( UINT code )
{
	switch( code )
	{
		case EXCEPTION_ACCESS_VIOLATION:
			return "The thread tried to read from or write to a virtual address for which it does not have the appropriate access.";
		case EXCEPTION_ARRAY_BOUNDS_EXCEEDED:
			return "The thread tried to access an array element that is out of bounds and the underlying hardware supports bounds checking.";
		case EXCEPTION_BREAKPOINT:
			return "A breakpoint was encountered.";
		case EXCEPTION_DATATYPE_MISALIGNMENT:
			return "The thread tried to read or write data that is misaligned on hardware that does not provide alignment. For example, 16-bit values must be aligned on 2-byte boundaries; 32-bit values on 4-byte boundaries, and so on.";
		case EXCEPTION_FLT_DENORMAL_OPERAND:
			return "One of the operands in a floating-point operation is denormal. A denormal value is one that is too small to represent as a standard floating-point value.";
		case EXCEPTION_FLT_DIVIDE_BY_ZERO:
			return "The thread tried to divide a floating-point value by a floating-point divisor of zero.";
		case EXCEPTION_FLT_INEXACT_RESULT:
			return "The result of a floating-point operation cannot be represented exactly as a decimal fraction.";
		case EXCEPTION_FLT_INVALID_OPERATION:
			return "This exception represents any floating-point exception not included in this list.";
		case EXCEPTION_FLT_OVERFLOW:
			return "The exponent of a floating-point operation is greater than the magnitude allowed by the corresponding type.";
		case EXCEPTION_FLT_STACK_CHECK:
			return "The stack overflowed or underflowed as the result of a floating-point operation.";
		case EXCEPTION_FLT_UNDERFLOW:
			return "The exponent of a floating-point operation is less than the magnitude allowed by the corresponding type.";
		case EXCEPTION_ILLEGAL_INSTRUCTION:
			return "The thread tried to execute an invalid instruction.";
		case EXCEPTION_IN_PAGE_ERROR:
			return "The thread tried to access a page that was not present, and the system was unable to load the page. For example, this exception might occur if a network connection is lost while running a program over the network.";
		case EXCEPTION_INT_DIVIDE_BY_ZERO:
			return "The thread tried to divide an integer value by an integer divisor of zero.";
		case EXCEPTION_INT_OVERFLOW:
			return "The result of an integer operation caused a carry out of the most significant bit of the result.";
		case EXCEPTION_INVALID_DISPOSITION:
			return "An exception handler returned an invalid disposition to the exception dispatcher. Programmers using a high-level language such as C should never encounter this exception.";
		case EXCEPTION_NONCONTINUABLE_EXCEPTION:
			return "The thread tried to continue execution after a noncontinuable exception occurred.";
		case EXCEPTION_PRIV_INSTRUCTION:
			return "The thread tried to execute an instruction whose operation is not allowed in the current machine mode.";
		case EXCEPTION_SINGLE_STEP:
			return "A trace trap or other single-instruction mechanism signaled that one instruction has been executed.";
		case EXCEPTION_STACK_OVERFLOW:
			return "The thread used up its stack.";
		default:
			return "Unknown exception";
	}
}

/*
====================
EmailCrashReport

  emailer originally from Raven/Quake 4
====================
*/
void EmailCrashReport( LPSTR messageText )
{
	static int lastEmailTime = 0;

	if( Sys_Milliseconds() < lastEmailTime + 10000 )
	{
		return;
	}

	lastEmailTime = Sys_Milliseconds();

	HINSTANCE mapi = LoadLibrary( "MAPI32.DLL" );
	if( mapi )
	{
		LPMAPISENDMAIL	MAPISendMail = ( LPMAPISENDMAIL )GetProcAddress( mapi, "MAPISendMail" );
		if( MAPISendMail )
		{
			MapiRecipDesc toProgrammers =
			{
				0,										// ulReserved
				MAPI_TO,							// ulRecipClass
				"DOOM 3 Crash",						// lpszName
				"SMTP:programmers@idsoftware.com",	// lpszAddress
				0,									// ulEIDSize
				0									// lpEntry
			};

			MapiMessage		message = {};
			message.lpszSubject = "DOOM 3 Fatal Error";
			message.lpszNoteText = messageText;
			message.nRecipCount = 1;
			message.lpRecips = &toProgrammers;

			MAPISendMail(
				0,									// LHANDLE lhSession
				0,									// ULONG ulUIParam
				&message,							// lpMapiMessage lpMessage
				MAPI_DIALOG,						// FLAGS flFlags
				0									// ULONG ulReserved
			);
		}
		FreeLibrary( mapi );
	}
}

// RB: disabled unused FPU exception debugging
#if 0 //!defined(__MINGW32__) && !defined(_WIN64)

int Sys_FPU_PrintStateFlags( char* ptr, int ctrl, int stat, int tags, int inof, int inse, int opof, int opse );

/*
====================
_except_handler
====================
*/
EXCEPTION_DISPOSITION __cdecl _except_handler( struct _EXCEPTION_RECORD* ExceptionRecord, void* EstablisherFrame,
		struct _CONTEXT* ContextRecord, void* DispatcherContext )
{

	static char msg[ 8192 ];
	char FPUFlags[2048];

	Sys_FPU_PrintStateFlags( FPUFlags, ContextRecord->FloatSave.ControlWord,
							 ContextRecord->FloatSave.StatusWord,
							 ContextRecord->FloatSave.TagWord,
							 ContextRecord->FloatSave.ErrorOffset,
							 ContextRecord->FloatSave.ErrorSelector,
							 ContextRecord->FloatSave.DataOffset,
							 ContextRecord->FloatSave.DataSelector );


	sprintf( msg,
			 "Please describe what you were doing when DOOM 3 crashed!\n"
			 "If this text did not pop into your email client please copy and email it to programmers@idsoftware.com\n"
			 "\n"
			 "-= FATAL EXCEPTION =-\n"
			 "\n"
			 "%s\n"
			 "\n"
			 "0x%x at address 0x%08p\n"
			 "\n"
			 "%s\n"
			 "\n"
			 "EAX = 0x%08x EBX = 0x%08x\n"
			 "ECX = 0x%08x EDX = 0x%08x\n"
			 "ESI = 0x%08x EDI = 0x%08x\n"
			 "EIP = 0x%08x ESP = 0x%08x\n"
			 "EBP = 0x%08x EFL = 0x%08x\n"
			 "\n"
			 "CS = 0x%04x\n"
			 "SS = 0x%04x\n"
			 "DS = 0x%04x\n"
			 "ES = 0x%04x\n"
			 "FS = 0x%04x\n"
			 "GS = 0x%04x\n"
			 "\n"
			 "%s\n",
			 com_version.GetString(),
			 ExceptionRecord->ExceptionCode,
			 ExceptionRecord->ExceptionAddress,
			 GetExceptionCodeInfo( ExceptionRecord->ExceptionCode ),
			 ContextRecord->Eax, ContextRecord->Ebx,
			 ContextRecord->Ecx, ContextRecord->Edx,
			 ContextRecord->Esi, ContextRecord->Edi,
			 ContextRecord->Eip, ContextRecord->Esp,
			 ContextRecord->Ebp, ContextRecord->EFlags,
			 ContextRecord->SegCs,
			 ContextRecord->SegSs,
			 ContextRecord->SegDs,
			 ContextRecord->SegEs,
			 ContextRecord->SegFs,
			 ContextRecord->SegGs,
			 FPUFlags
		   );

	EmailCrashReport( msg );
	common->FatalError( msg );

	// Tell the OS to restart the faulting instruction
	return ExceptionContinueExecution;
}
#endif
// RB end

#define TEST_FPU_EXCEPTIONS	/*	FPU_EXCEPTION_INVALID_OPERATION |		*/	\
							/*	FPU_EXCEPTION_DENORMALIZED_OPERAND |	*/	\
							/*	FPU_EXCEPTION_DIVIDE_BY_ZERO |			*/	\
							/*	FPU_EXCEPTION_NUMERIC_OVERFLOW |		*/	\
							/*	FPU_EXCEPTION_NUMERIC_UNDERFLOW |		*/	\
							/*	FPU_EXCEPTION_INEXACT_RESULT |			*/	\
								0

/*
==================
WinMain
==================
*/
/*
==============
Daedalus crash reports

When the program crashes, writes two files to <Saved Games>\Daedalus\crashes:
a minidump for a debugger, and a text report with the call stack (function
names come from Daedalus.pdb when it sits next to the exe). Then tells the
person where they are.
==============
*/
static char crashFolder[ MAX_PATH ];

static void CrashSymbolsBegin( bool& haveSymbols )
{
	char exeDir[ MAX_PATH ];
	GetModuleFileNameA( NULL, exeDir, sizeof( exeDir ) );
	char* slash = strrchr( exeDir, '\\' );
	if( slash != NULL )
	{
		*slash = '\0';
	}
	SymSetOptions( SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_LOAD_LINES );
	haveSymbols = SymInitialize( GetCurrentProcess(), exeDir, TRUE ) != FALSE;
}

static void CrashSymbolsEnd( bool haveSymbols )
{
	if( haveSymbols )
	{
		SymCleanup( GetCurrentProcess() );
	}
}

// writes the call stack that starts at a thread's context
static void CrashWriteStackFrom( FILE* f, HANDLE thread, const CONTEXT* start, bool haveSymbols )
{
	HANDLE process = GetCurrentProcess();
	CONTEXT context = *start;	// StackWalk64 changes it
	STACKFRAME64 frame;
	memset( &frame, 0, sizeof( frame ) );
#if defined( _M_X64 )
	const DWORD machine = IMAGE_FILE_MACHINE_AMD64;
	frame.AddrPC.Offset = context.Rip;
	frame.AddrFrame.Offset = context.Rbp;
	frame.AddrStack.Offset = context.Rsp;
#else
	const DWORD machine = IMAGE_FILE_MACHINE_I386;
	frame.AddrPC.Offset = context.Eip;
	frame.AddrFrame.Offset = context.Ebp;
	frame.AddrStack.Offset = context.Esp;
#endif
	frame.AddrPC.Mode = AddrModeFlat;
	frame.AddrFrame.Mode = AddrModeFlat;
	frame.AddrStack.Mode = AddrModeFlat;

	for( int i = 0; i < 64; i++ )
	{
		if( !StackWalk64( machine, process, thread, &frame, &context, NULL, SymFunctionTableAccess64, SymGetModuleBase64, NULL ) || frame.AddrPC.Offset == 0 )
		{
			break;
		}
		const DWORD64 address = frame.AddrPC.Offset;

		char moduleName[ MAX_PATH ] = "?";
		const DWORD64 moduleBase = SymGetModuleBase64( process, address );
		if( moduleBase != 0 )
		{
			GetModuleFileNameA( ( HMODULE )moduleBase, moduleName, sizeof( moduleName ) );
			char* name = strrchr( moduleName, '\\' );
			if( name != NULL )
			{
				memmove( moduleName, name + 1, strlen( name + 1 ) + 1 );
			}
		}

		char symbolBuffer[ sizeof( SYMBOL_INFO ) + 256 ];
		SYMBOL_INFO* symbol = ( SYMBOL_INFO* )symbolBuffer;
		memset( symbolBuffer, 0, sizeof( symbolBuffer ) );
		symbol->SizeOfStruct = sizeof( SYMBOL_INFO );
		symbol->MaxNameLen = 255;
		DWORD64 displacement = 0;

		fprintf( f, "  %2d  %s+0x%llx", i, moduleName, ( unsigned long long )( address - moduleBase ) );
		if( haveSymbols && SymFromAddr( process, address, &displacement, symbol ) )
		{
			fprintf( f, "  %s+0x%llx", symbol->Name, ( unsigned long long )displacement );
			IMAGEHLP_LINE64 line;
			memset( &line, 0, sizeof( line ) );
			line.SizeOfStruct = sizeof( line );
			DWORD lineDisplacement = 0;
			if( SymGetLineFromAddr64( process, address, &lineDisplacement, &line ) )
			{
				fprintf( f, "  (%s:%lu)", line.FileName, line.LineNumber );
			}
		}
		fprintf( f, "\n" );
	}
}

static void CrashWriteStack( FILE* f, EXCEPTION_POINTERS* ep )
{
	bool haveSymbols;
	CrashSymbolsBegin( haveSymbols );
	fprintf( f, "\nCall stack:\n" );
	CrashWriteStackFrom( f, GetCurrentThread(), ep->ContextRecord, haveSymbols );
	CrashSymbolsEnd( haveSymbols );
}

static void CrashStamp( char* stamp, size_t size )
{
	SYSTEMTIME t;
	GetLocalTime( &t );
	_snprintf( stamp, size, "%04d-%02d-%02d_%02d-%02d-%02d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond );
}

static void CrashWriteDump( const char* dumpPath, EXCEPTION_POINTERS* ep )
{
	HANDLE dumpFile = CreateFileA( dumpPath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL );
	if( dumpFile == INVALID_HANDLE_VALUE )
	{
		return;
	}
	MINIDUMP_EXCEPTION_INFORMATION info;
	info.ThreadId = GetCurrentThreadId();
	info.ExceptionPointers = ep;
	info.ClientPointers = FALSE;
	MiniDumpWriteDump( GetCurrentProcess(), GetCurrentProcessId(), dumpFile, ( MINIDUMP_TYPE )( MiniDumpWithIndirectlyReferencedMemory | MiniDumpScanMemory ), ep != NULL ? &info : NULL, NULL, NULL );
	CloseHandle( dumpFile );
}

// where this run's log is written (qconsole.log in the project's save folder)
static void CrashLogPath( char* path, size_t size )
{
	const char* savePath = cvarSystem != NULL ? cvarSystem->GetCVarString( "fs_savepath" ) : "";
	const char* game = cvarSystem != NULL ? cvarSystem->GetCVarString( "fs_game" ) : "";
	_snprintf( path, size, "%s\\%s\\qconsole.log", savePath[0] ? savePath : Sys_DefaultSavePath(), game[0] ? game : BASE_GAMEDIR );
	path[ size - 1 ] = '\0';
	for( char* c = path; *c; c++ )
	{
		if( *c == '/' )
		{
			*c = '\\';
		}
	}
}

/*
==============
Daedalus hang reports

A watchdog thread watches the main loop. When it hasn't come round for a
minute, it writes hang_<time>.txt with where every thread is, plus a minidump,
and says so once. Daedalus is left running in case it was only slow.
==============
*/
static volatile LONG	hangHeartbeat = 0;
static DWORD			hangMainThreadId = 0;
static const DWORD		HANG_SECONDS = 60;

void Sys_HangHeartbeat()
{
	InterlockedIncrement( &hangHeartbeat );
}

static void HangWriteThreads( FILE* f )
{
	typedef HRESULT( WINAPI * GetThreadDescription_t )( HANDLE, PWSTR* );
	GetThreadDescription_t getDescription = ( GetThreadDescription_t )GetProcAddress( GetModuleHandleA( "kernel32.dll" ), "GetThreadDescription" );

	// take every other thread's registers first, each suspended only for that moment,
	// so nothing is held suspended while symbols are looked up
	struct threadShot_t
	{
		DWORD	id;
		HANDLE	handle;
		CONTEXT	context;
		bool	haveContext;
	};
	// static: CONTEXT needs 16-byte alignment, which the heap doesn't promise
	static threadShot_t shots[ 256 ];
	int numShots = 0;
	HANDLE snapshot = CreateToolhelp32Snapshot( TH32CS_SNAPTHREAD, 0 );
	if( snapshot == INVALID_HANDLE_VALUE )
	{
		fprintf( f, "Couldn't list the threads.\n" );
		return;
	}
	THREADENTRY32 entry;
	entry.dwSize = sizeof( entry );
	for( BOOL more = Thread32First( snapshot, &entry ); more; more = Thread32Next( snapshot, &entry ) )
	{
		if( entry.th32OwnerProcessID != GetCurrentProcessId() || entry.th32ThreadID == GetCurrentThreadId() )
		{
			continue;
		}
		if( numShots == sizeof( shots ) / sizeof( shots[0] ) )
		{
			break;
		}
		threadShot_t& shot = shots[ numShots++ ];
		shot.id = entry.th32ThreadID;
		shot.handle = OpenThread( THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION | THREAD_QUERY_LIMITED_INFORMATION, FALSE, shot.id );
		shot.haveContext = false;
		if( shot.handle != NULL && SuspendThread( shot.handle ) != ( DWORD ) - 1 )
		{
			memset( &shot.context, 0, sizeof( shot.context ) );
			shot.context.ContextFlags = CONTEXT_FULL;
			shot.haveContext = GetThreadContext( shot.handle, &shot.context ) != FALSE;
			ResumeThread( shot.handle );
		}
	}
	CloseHandle( snapshot );

	bool haveSymbols;
	CrashSymbolsBegin( haveSymbols );
	for( int i = 0; i < numShots; i++ )
	{
		char name[ 128 ] = "";
		if( getDescription != NULL && shots[i].handle != NULL )
		{
			PWSTR description = NULL;
			if( SUCCEEDED( getDescription( shots[i].handle, &description ) ) && description != NULL )
			{
				WideCharToMultiByte( CP_UTF8, 0, description, -1, name, sizeof( name ), NULL, NULL );
				LocalFree( description );
			}
		}
		fprintf( f, "\nThread %lu%s%s%s:\n", shots[i].id, shots[i].id == hangMainThreadId ? " (main)" : "", name[0] ? " " : "", name );
		if( shots[i].haveContext )
		{
			CrashWriteStackFrom( f, shots[i].handle, &shots[i].context, haveSymbols );
		}
		else
		{
			fprintf( f, "  (couldn't read it)\n" );
		}
		if( shots[i].handle != NULL )
		{
			CloseHandle( shots[i].handle );
		}
	}
	CrashSymbolsEnd( haveSymbols );
}

static DWORD WINAPI HangWatchdog( LPVOID )
{
	LONG lastBeat = hangHeartbeat;
	DWORD still = 0;
	bool reported = false;
	while( true )
	{
		Sleep( 1000 );
		const LONG beat = hangHeartbeat;
		if( beat != lastBeat )
		{
			lastBeat = beat;
			still = 0;
			reported = false;
			continue;
		}
		// stopped in a debugger, or already said
		if( reported || IsDebuggerPresent() || ++still < HANG_SECONDS )
		{
			continue;
		}
		reported = true;

		CreateDirectoryA( Sys_DefaultSavePath(), NULL );
		CreateDirectoryA( crashFolder, NULL );
		char stamp[ 64 ];
		CrashStamp( stamp, sizeof( stamp ) );
		char dumpPath[ MAX_PATH ], reportPath[ MAX_PATH ], logPath[ MAX_PATH ];
		_snprintf( dumpPath, sizeof( dumpPath ), "%s\\hang_%s.dmp", crashFolder, stamp );
		_snprintf( reportPath, sizeof( reportPath ), "%s\\hang_%s.txt", crashFolder, stamp );
		CrashLogPath( logPath, sizeof( logPath ) );

		FILE* f = fopen( reportPath, "w" );
		if( f != NULL )
		{
			fprintf( f, "%s hang report\n", ENGINE_VERSION );
			fprintf( f, "The main loop hasn't come round for %lu seconds (%s).\n", HANG_SECONDS, beat == 0 ? "still starting up" : "after starting" );
			fprintf( f, "Command line: %s\n", Sys_GetCmdLine() );
			fprintf( f, "Log: %s\n", logPath );
			HangWriteThreads( f );
			fclose( f );
		}
		CrashWriteDump( dumpPath, NULL );

		char message[ 2048 ];
		_snprintf( message, sizeof( message ), "Daedalus has stopped responding for a minute. A report of where it is stuck was saved to:\n\n%s\n\nThe log is:\n%s\n\nPlease send both. You can close Daedalus now (Task Manager if needed), or wait in case it is only slow.", reportPath, logPath );
		MessageBoxA( NULL, message, "Daedalus isn't responding", MB_OK | MB_ICONWARNING | MB_TOPMOST | MB_SETFOREGROUND );
	}
	return 0;
}

/*
==============
Daedalus error reports

A fatal error used to show the hidden console window and wait for it to be
closed. From the game thread that wait never ends (the main thread waits on
it), so Daedalus froze with nothing on screen. Now the error is written to
error_<time>.txt with the call stack, shown in a message box, and Daedalus
closes.
==============
*/
static void ErrorReport( const char* text )
{
	static volatile LONG entered = 0;
	if( InterlockedExchange( &entered, 1 ) != 0 )
	{
		return;
	}
	CreateDirectoryA( Sys_DefaultSavePath(), NULL );
	CreateDirectoryA( crashFolder, NULL );
	char stamp[ 64 ];
	CrashStamp( stamp, sizeof( stamp ) );
	char reportPath[ MAX_PATH ], logPath[ MAX_PATH ];
	_snprintf( reportPath, sizeof( reportPath ), "%s\\error_%s.txt", crashFolder, stamp );
	CrashLogPath( logPath, sizeof( logPath ) );

	FILE* f = fopen( reportPath, "w" );
	if( f != NULL )
	{
		fprintf( f, "%s error report\n", ENGINE_VERSION );
		fprintf( f, "Error: %s\n", text );
		fprintf( f, "Thread %lu%s\n", GetCurrentThreadId(), GetCurrentThreadId() == hangMainThreadId ? " (main)" : "" );
		fprintf( f, "Command line: %s\n", Sys_GetCmdLine() );
		fprintf( f, "Log: %s\n", logPath );
		CONTEXT context;
		RtlCaptureContext( &context );
		bool haveSymbols;
		CrashSymbolsBegin( haveSymbols );
		fprintf( f, "\nCall stack:\n" );
		CrashWriteStackFrom( f, GetCurrentThread(), &context, haveSymbols );
		CrashSymbolsEnd( haveSymbols );
		fclose( f );
	}

	char message[ 4096 ];
	_snprintf( message, sizeof( message ), "Daedalus stopped with an error:\n\n%s\n\nA report was saved to:\n%s\n\nThe log is:\n%s", text, reportPath, logPath );
	message[ sizeof( message ) - 1 ] = '\0';
	if( win_background.GetBool() )
	{
		return;		// a test on someone's PC: the report is enough, no window over what they're doing
	}
	MessageBoxA( NULL, message, "Daedalus error", MB_OK | MB_ICONERROR | MB_TOPMOST | MB_SETFOREGROUND );
}

static LONG WINAPI CrashHandler( EXCEPTION_POINTERS* ep )
{
	static volatile LONG entered = 0;
	if( InterlockedExchange( &entered, 1 ) != 0 )
	{
		return EXCEPTION_CONTINUE_SEARCH;	// crashed while reporting a crash
	}

	CreateDirectoryA( Sys_DefaultSavePath(), NULL );
	CreateDirectoryA( crashFolder, NULL );
	char stamp[ 64 ];
	CrashStamp( stamp, sizeof( stamp ) );

	char dumpPath[ MAX_PATH ], reportPath[ MAX_PATH ];
	_snprintf( dumpPath, sizeof( dumpPath ), "%s\\crash_%s.dmp", crashFolder, stamp );
	_snprintf( reportPath, sizeof( reportPath ), "%s\\crash_%s.txt", crashFolder, stamp );
	CrashWriteDump( dumpPath, ep );

	FILE* f = fopen( reportPath, "w" );
	if( f != NULL )
	{
		fprintf( f, "%s crash report\n", ENGINE_VERSION );
		fprintf( f, "Exception 0x%08lx at address %p\n", ep->ExceptionRecord->ExceptionCode, ep->ExceptionRecord->ExceptionAddress );
		if( ep->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && ep->ExceptionRecord->NumberParameters >= 2 )
		{
			fprintf( f, "Tried to %s address 0x%llx\n", ep->ExceptionRecord->ExceptionInformation[0] ? "write" : "read", ( unsigned long long )ep->ExceptionRecord->ExceptionInformation[1] );
		}
		CrashWriteStack( f, ep );
		fclose( f );
	}

	char logPath[ MAX_PATH ];
	CrashLogPath( logPath, sizeof( logPath ) );
	char message[ 2048 ];
	_snprintf( message, sizeof( message ), "Daedalus crashed. If you had unsaved work, it will offer to bring it back the next time you open it.\n\nA report was saved to:\n%s\n\nThe log is:\n%s\n\nPlease send them (and the .dmp next to the report) along with what you were doing.", reportPath, logPath );
	if( win_background.GetBool() )
	{
		TerminateProcess( GetCurrentProcess(), 1 );
	}
	MessageBoxA( NULL, message, "Daedalus crashed", MB_OK | MB_ICONERROR | MB_TOPMOST );
	return EXCEPTION_EXECUTE_HANDLER;
}

int WINAPI WinMain( HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nCmdShow )
{
	// Daedalus: crash reports go to <Saved Games>\Daedalus\crashes
	_snprintf( crashFolder, sizeof( crashFolder ), "%s\\crashes", Sys_DefaultSavePath() );
	SetUnhandledExceptionFilter( CrashHandler );
	hangMainThreadId = GetCurrentThreadId();
	CreateThread( NULL, 0, HangWatchdog, NULL, 0, NULL );


	const HCURSOR hcurSave = ::SetCursor( LoadCursor( 0, IDC_WAIT ) );

	Sys_SetPhysicalWorkMemory( 192 << 20, 1024 << 20 );

	Sys_GetCurrentMemoryStatus( exeLaunchMemoryStats );

	// DG: tell Windows 8+ we're high dpi aware, otherwise display scaling screws up the game
	Sys_SetDPIAwareness();

	// Setting memory allocators
#if USE_OPTICK
	OPTICK_SET_MEMORY_ALLOCATOR(
		[]( size_t size ) -> void* { return operator new( size ); },
		[]( void* p )
	{
		operator delete( p );
	},
	[]()
	{
		/* Do some TLS initialization here if needed */
	}
	);
#endif

#if 0
	DWORD handler = ( DWORD )_except_handler;
	__asm
	{
		// Build EXCEPTION_REGISTRATION record:
		push    handler         // Address of handler function
		push    FS:[0]          // Address of previous handler
		mov     FS:[0], ESP     // Install new EXECEPTION_REGISTRATION
	}
#endif

	win32.hInstance = hInstance;
	idStr::Copynz( sys_cmdline, lpCmdLine, sizeof( sys_cmdline ) );

	// done before Com/Sys_Init since we need this for error output
	Sys_CreateConsole();

	// no abort/retry/fail errors
	SetErrorMode( SEM_FAILCRITICALERRORS );

	for( int i = 0; i < MAX_CRITICAL_SECTIONS; i++ )
	{
		InitializeCriticalSection( &win32.criticalSections[i] );
	}

	// make sure the timer is high precision, otherwise
	// NT gets 18ms resolution
	timeBeginPeriod( 1 );

	// get the initial time base
	Sys_Milliseconds();

#ifdef DEBUG
	// disable the painfully slow MS heap check every 1024 allocs
	_CrtSetDbgFlag( 0 );
#endif

//	Sys_FPU_EnableExceptions( TEST_FPU_EXCEPTIONS );
	Sys_FPU_SetPrecision( FPU_PRECISION_DOUBLE_EXTENDED );

	common->Init( 0, NULL, lpCmdLine );

#if TEST_FPU_EXCEPTIONS != 0
	common->Printf( Sys_FPU_GetState() );
#endif

	if( win32.win_notaskkeys.GetInteger() )
	{
		DisableTaskKeys( TRUE, FALSE, /*( win32.win_notaskkeys.GetInteger() == 2 )*/ FALSE );
	}

	// hide or show the early console as necessary
	if( win32.win_viewlog.GetInteger() )
	{
		Sys_ShowConsole( 1, true );
	}
	else
	{
		Sys_ShowConsole( 0, false );
	}

#ifdef SET_THREAD_AFFINITY
	// give the main thread an affinity for the first cpu
	SetThreadAffinityMask( GetCurrentThread(), 1 );
#endif

	::SetCursor( hcurSave );

	if( !win_background.GetBool() )
	{
		::SetFocus( win32.hWnd );
	}

	// main game loop
	while( 1 )
	{
		OPTICK_FRAME( "MainThread" );

		Win_Frame();

#ifdef DEBUG
		Sys_MemFrame();
#endif

		// set exceptions, even if some crappy syscall changes them!
		Sys_FPU_EnableExceptions( TEST_FPU_EXCEPTIONS );

		// run the game
		common->Frame();
		Sys_HangHeartbeat();
	}

	// never gets here
	return 0;
}

/*
==================
idSysLocal::OpenURL
==================
*/
void idSysLocal::OpenURL( const char* url, bool doexit )
{
	static bool doexit_spamguard = false;
	HWND wnd;

	if( doexit_spamguard )
	{
		common->DPrintf( "OpenURL: already in an exit sequence, ignoring %s\n", url );
		return;
	}

	common->Printf( "Open URL: %s\n", url );

	if( !ShellExecute( NULL, "open", url, NULL, NULL, SW_RESTORE ) )
	{
		common->Error( "Could not open url: '%s' ", url );
		return;
	}

	wnd = GetForegroundWindow();
	if( wnd )
	{
		ShowWindow( wnd, SW_MAXIMIZE );
	}

	if( doexit )
	{
		doexit_spamguard = true;
		cmdSystem->BufferCommandText( CMD_EXEC_APPEND, "quit\n" );
	}
}

/*
==================
idSysLocal::StartProcess
==================
*/
void idSysLocal::StartProcess( const char* exePath, bool doexit )
{
	TCHAR				szPathOrig[_MAX_PATH];
	STARTUPINFO			si;
	PROCESS_INFORMATION	pi;

	ZeroMemory( &si, sizeof( si ) );
	si.cb = sizeof( si );

	strncpy( szPathOrig, exePath, _MAX_PATH );

	if( !CreateProcess( NULL, szPathOrig, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi ) )
	{
		common->Error( "Could not start process: '%s' ", szPathOrig );
		return;
	}

	if( doexit )
	{
		cmdSystem->BufferCommandText( CMD_EXEC_APPEND, "quit\n" );
	}
}

/*
==================
Sys_SetFatalError
==================
*/
void Sys_SetFatalError( const char* error )
{
}

/*
================
Sys_SetLanguageFromSystem
================
*/
extern idCVar sys_lang;
void Sys_SetLanguageFromSystem()
{
	sys_lang.SetString( Sys_DefaultLanguage() );
}
