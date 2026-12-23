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

#include "EditorScript.h"
#include "EditorCodeView.h"
#include "EditorDocument.h"
#include "EditorRules.h"
#include "EditorGraph.h"
#include "EditorTheme.h"
#include "EditorIcons.h"
#include "EditorHelp.h"
#include "../../../libs/imgui/imgui_internal.h"

namespace DaedalusEditor
{
namespace Script
{

enum tabKind_t
{
	TAB_LEVEL,
	TAB_RULES,
	TAB_INCLUDE
};

struct tab_t
{
	idStr				path;
	tabKind_t			kind = TAB_INCLUDE;
	bool				fresh = false;		// started from the template, not on disk yet
	CodeView::view_t	view;
};

static idList<tab_t*>	tabs;
static int				current = -1;
static int				selectTab = -1;		// the tab bar picks this one next frame
static bool				showOutline = true;
static check_t			lastCheck;
static int				checkedRevision = -1;
static idStr			levelPath;
static idStr			openLevel;			// the level the tabs belong to
static bool				focused = false;
static char				newFunction[64] = {};
static void ( *selectThing )( const char* name ) = NULL;
static bool				newFunctionOpen = false;

// what completes: the game's events (once), the level's things (when the level changes)
static idList<CodeView::word_t>	eventWords;
static bool				eventsRead = false;
static int				thingsRevision = -1;
static idList<CodeView::word_t>	thingWords;

/*
===============================================================================

	Events, with plain words for the ones used most

===============================================================================
*/

struct eventHelp_t
{
	const char*	name;
	const char*	help;
};

static const eventHelp_t eventHelp[] =
{
	{ "wait", "sys.wait( 2 ); waits 2 seconds, then carries on" },
	{ "waitFrame", "sys.waitFrame(); waits until the next frame" },
	{ "waitFor", "sys.waitFor( $door ); waits until a mover or door has stopped" },
	{ "trigger", "sys.trigger( $door ); sets a thing off, as a trigger zone or button would" },
	{ "getEntity", "sys.getEntity( \"door\" ) is the thing named door, as $door is" },
	{ "random", "sys.random( 10 ) is a number from 0 up to (not quite) 10" },
	{ "print", "sys.print( \"words\" ); writes in the console (no new line)" },
	{ "println", "sys.println( \"words\" ); writes a line in the console" },
	{ "warning", "sys.warning( \"words\" ); a warning in the console" },
	{ "error", "sys.error( \"words\" ); stops the game with an error" },
	{ "killthread", "sys.killthread( \"name\" ); stops every thread of that name" },
	{ "terminate", "sys.terminate( thread ); stops a thread" },
	{ "getTime", "sys.getTime() is how many seconds the level has been playing" },
	{ "getTicsPerSecond", "sys.getTicsPerSecond() is how many game frames there are in a second" },
	{ "fadeIn", "sys.fadeIn( '0 0 0', 2 ); the screen fades in from black over 2 seconds" },
	{ "fadeOut", "sys.fadeOut( '0 0 0', 2 ); the screen fades out to black over 2 seconds" },
	{ "fadeTo", "sys.fadeTo( '1 0 0', 0.5, 1 ); the screen fades to red, half covered, over 1 second" },
	{ "setCamera", "sys.setCamera( $camera ); looks through a camera, for a cutscene" },
	{ "firstPerson", "sys.firstPerson(); back to the player's own eyes after a camera" },
	{ "music", "sys.music( \"shader\" ); plays music" },
	{ "spawn", "sys.spawn( \"classname\" ) makes a new thing (set its keys first with sys.setSpawnArg)" },
	{ "setSpawnArg", "sys.setSpawnArg( \"key\", \"value\" ); a key for the next sys.spawn" },
	{ "getcvar", "sys.getcvar( \"name\" ) is a console setting's value" },
	{ "setcvar", "sys.setcvar( \"name\", \"value\" ); changes a console setting" },
	{ "sin", "sys.sin( degrees )" },
	{ "cos", "sys.cos( degrees )" },
	{ "sqrt", "sys.sqrt( number )" },
	{ "vecLength", "sys.vecLength( v ) is how long a vector is" },
	{ "vecNormalize", "sys.vecNormalize( v ) is v made 1 long" },
	{ "strLength", "sys.strLength( \"words\" ) is how many letters" },
	{ "strLeft", "sys.strLeft( \"words\", 3 ) is the first 3 letters" },
	{ "strRight", "sys.strRight( \"words\", 3 ) is the last 3 letters" },
	{ "strMid", "sys.strMid( \"words\", 1, 3 ) is 3 letters from the 2nd" },
	{ "strToFloat", "sys.strToFloat( \"2.5\" ) is the number 2.5" },
	{ "playerHas", "sys.playerHas( \"key_red\" ) is 1 when the player carries it (Daedalus)" },
	{ "playLog", "sys.playLog( \"who\", \"what\" ); a line in the play log (Daedalus)" },
	{ "show", "$thing.show(); shows a hidden thing" },
	{ "hide", "$thing.hide(); hides a thing (it's still there)" },
	{ "remove", "$thing.remove(); takes a thing out of the level for good" },
	{ "activate", "$thing.activate( $player1 ); sets a thing off, as if by that one" },
	{ "getKey", "$thing.getKey( \"key\" ) is one of its keys" },
	{ "getIntKey", "$thing.getIntKey( \"key\" ) is a key as a whole number" },
	{ "getFloatKey", "$thing.getFloatKey( \"key\" ) is a key as a number" },
	{ "setKey", "$thing.setKey( \"key\", \"value\" ); changes one of its keys" },
	{ "getName", "$thing.getName() is its name" },
	{ "setName", "$thing.setName( \"name\" ); renames it" },
	{ "getOrigin", "$thing.getOrigin() is where it is" },
	{ "setOrigin", "$thing.setOrigin( '0 0 64' ); puts it there" },
	{ "getWorldOrigin", "$thing.getWorldOrigin() is where it is in the level, bound or not" },
	{ "getAngles", "$thing.getAngles() is how it's turned" },
	{ "setAngles", "$thing.setAngles( '0 90 0' ); turns it" },
	{ "distanceTo", "$thing.distanceTo( $player1 ) is how far apart they are" },
	{ "bind", "$thing.bind( $mover ); it moves with the mover" },
	{ "unbind", "$thing.unbind(); it stops moving with what it was bound to" },
	{ "setColor", "$thing.setColor( 1, 0.5, 0 ); its colour (lights too)" },
	{ "setShaderParm", "$thing.setShaderParm( 4, 1 ); a material parameter" },
	{ "setGuiParm", "$thing.setGuiParm( \"name\", \"value\" ); a value on its screen" },
	{ "startSound", "$thing.startSound( \"snd_name\", SND_CHANNEL_ANY, false ); plays one of its sounds" },
	{ "startSoundShader", "$thing.startSoundShader( \"shader\", SND_CHANNEL_ANY ); plays a sound" },
	{ "stopSound", "$thing.stopSound( SND_CHANNEL_ANY, false ); stops its sound" },
	{ "triggerParticles", "$thing.triggerParticles( \"joint\" ); sets off its particles" },
	{ "moveTo", "$mover.moveTo( $target ); moves a mover to a thing's place" },
	{ "move", "$mover.move( 90, 128 ); moves a mover 128 units, at an angle" },
	{ "rotateTo", "$mover.rotateTo( '0 90 0' ); turns a mover to there" },
	{ "rotate", "$mover.rotate( '0 45 0' ); turns a mover so many degrees a second, on and on" },
	{ "time", "$mover.time( 2 ); its next move takes 2 seconds" },
	{ "speed", "$mover.speed( 64 ); its next move goes 64 units a second" },
	{ "accelTime", "$mover.accelTime( 0.5 ); speeds up over half a second" },
	{ "decelTime", "$mover.decelTime( 0.5 ); slows down over half a second" },
	{ "stopMoving", "$mover.stopMoving();" },
	{ "stopRotating", "$mover.stopRotating();" },
	{ "open", "$door.open();" },
	{ "close", "$door.close();" },
	{ "lock", "$door.lock( 1 ); locks it (0 unlocks)" },
	{ "isOpen", "$door.isOpen() is 1 when it's open" },
	{ "isLocked", "$door.isLocked() is 1 when it's locked" },
	{ "On", "$light.On(); switches a light on" },
	{ "Off", "$light.Off(); switches a light off" },
	{ "fadeInLight", "$light.fadeInLight( 2 ); a light comes up over 2 seconds" },
	{ "fadeOutLight", "$light.fadeOutLight( 2 ); a light goes down over 2 seconds" },
	{ "setLightParm", "$light.setLightParm( 3, 1 ); a light's material parameter" },
	{ "getHealth", "$thing.getHealth() is how much health it has" },
	{ "setHealth", "$thing.setHealth( 50 );" },
	{ "kill", "$monster.kill();" },
	{ "setNeverDormant", "$thing.setNeverDormant( 1 ); keeps it thinking out of sight" },
	{ NULL, NULL }
};

static void ReadEvents()
{
	if( eventsRead || gameEdit == NULL )
	{
		return;
	}
	eventsRead = true;
	idStrList lines;
	gameEdit->ScriptEvents( lines );
	for( int i = 0; i < lines.Num(); i++ )
	{
		idStrList parts;
		const char* c = lines[i].c_str();
		idStr part;
		for( ; *c != '\0'; c++ )
		{
			if( *c == '\t' )
			{
				parts.Append( part );
				part.Clear();
				continue;
			}
			part += *c;
		}
		parts.Append( part );
		if( parts.Num() < 3 )
		{
			continue;
		}
		CodeView::word_t& w = eventWords.Alloc();
		w.word = parts[0];
		w.kind = CodeView::WORD_EVENT;
		w.detail = parts[1];
		w.help = va( "on %s", parts[2].c_str() );
		for( int h = 0; eventHelp[h].name != NULL; h++ )
		{
			if( w.word.Cmp( eventHelp[h].name ) == 0 )
			{
				w.help = va( "%s\non %s", eventHelp[h].help, parts[2].c_str() );
				break;
			}
		}
	}
	common->Printf( "script: %d events\n", eventWords.Num() );
}

static void ReadThings()
{
	const idMapFile* map = document.Map();
	if( map == NULL || thingsRevision == document.Revision() )
	{
		return;
	}
	thingsRevision = document.Revision();
	thingWords.Clear();
	for( int e = 1; e < map->GetNumEntities(); e++ )
	{
		const idMapEntity* ent = map->GetEntity( e );
		const char* name = ent->epairs.GetString( "name" );
		if( name[0] == '\0' )
		{
			continue;
		}
		CodeView::word_t& w = thingWords.Alloc();
		w.word = name;
		w.kind = CodeView::WORD_THING;
		w.detail = ent->epairs.GetString( "classname" );
		w.help = "a thing in this level: $" + w.word + " in script";
	}
}

static void FillWords( tab_t& tab )
{
	ReadEvents();
	ReadThings();
	tab.view.words = eventWords;
	tab.view.words.Append( thingWords );
}

/*
===============================================================================

	Files

===============================================================================
*/

const char* LevelPath()
{
	levelPath = document.IsOpen() ? va( "maps/%s.script", document.Name() ) : "";
	return levelPath.c_str();
}

idStr LevelNamespace()
{
	idStr file = document.Name();
	file.StripPath();
	idStr out = "map_";
	for( int i = 0; i < file.Length(); i++ )
	{
		const char c = file[i];
		out += ( idStr::CharIsAlpha( c ) || idStr::CharIsNumeric( c ) || c == '_' ) ? idStr::ToLower( c ) : '_';
	}
	return out;
}

static idStr Template()
{
	idStr level = document.Name();
	level.StripPath();
	const idStr space = LevelNamespace();
	idStr out;
	out += va( "// %s's own script, in Doom Script.\n", level.c_str() );
	out += "// The game runs main() when the level starts. A card's \"Run my script\" runs\n";
	out += "// any function here that takes nothing, as " + space + "::its_name.\n";
	out += "// Daedalus never changes this file: it's yours.\n\n";
	out += "namespace " + space + "\n{\n";
	out += "\tvoid main()\n\t{\n";
	out += "\t\t// what happens when the level starts\n";
	out += "\t}\n";
	out += "}\n";
	return out;
}

static idStr ReadScriptFile( const char* path, bool& found )
{
	void* buffer = NULL;
	const int length = fileSystem->ReadFile( path, &buffer );
	found = length >= 0 && buffer != NULL;
	idStr text;
	if( found )
	{
		text.Append( ( const char* )buffer, length );
		fileSystem->FreeFile( buffer );
	}
	return text;
}

static int FindTab( const char* path )
{
	for( int i = 0; i < tabs.Num(); i++ )
	{
		if( tabs[i]->path.Icmp( path ) == 0 )
		{
			return i;
		}
	}
	return -1;
}

static void CloseTab( int index )
{
	if( index < 0 || index >= tabs.Num() )
	{
		return;
	}
	delete tabs[index];
	tabs.RemoveIndex( index );
	current = Min( current, tabs.Num() - 1 );
}

void LevelChanged()
{
	while( tabs.Num() > 0 )
	{
		CloseTab( 0 );
	}
	current = -1;
	lastCheck = check_t();
	checkedRevision = -1;
	thingsRevision = -1;
	openLevel = document.IsOpen() ? document.Name() : "";
}

static void KeepToLevel()
{
	const idStr name = document.IsOpen() ? document.Name() : "";
	if( name.Icmp( openLevel ) != 0 )
	{
		LevelChanged();
	}
}

static void ShowMarks();

static tab_t* Open( const char* path, tabKind_t kind, int line )
{
	KeepToLevel();
	int index = FindTab( path );
	if( index < 0 )
	{
		tab_t* tab = new tab_t;
		tab->path = path;
		tab->kind = kind;
		bool found = false;
		const idStr text = ReadScriptFile( path, found );
		if( !found && kind == TAB_LEVEL )
		{
			CodeView::SetText( tab->view, Template() );
			tab->fresh = true;
			tab->view.changed = true;
		}
		else
		{
			CodeView::SetText( tab->view, text );
		}
		tab->view.readOnly = kind == TAB_RULES || UI::Depth() < 2;
		FillWords( *tab );
		index = tabs.Append( tab );
	}
	current = index;
	selectTab = index;
	tab_t* tab = tabs[index];
	tab->view.readOnly = tab->kind == TAB_RULES || UI::Depth() < 2;
	if( line > 0 )
	{
		CodeView::GoTo( tab->view, line - 1, 0, true );
	}
	else
	{
		tab->view.wantFocus = true;
	}
	ShowMarks();
	return tab;
}

void OpenLevel( int line )
{
	if( !document.IsOpen() )
	{
		return;
	}
	tab_t* tab = Open( LevelPath(), TAB_LEVEL, line );
	if( tab->fresh && line <= 0 )
	{
		// into main()
		CodeView::GoTo( tab->view, 9, 2 );
	}
	Help::Event( "script.open" );
}

void OpenRules( int line )
{
	if( !document.IsOpen() )
	{
		return;
	}
	const idStr path = va( "maps/%s.rules.script", document.Name() );
	Open( path, TAB_RULES, line );
}

void OpenFile( const char* path, int line )
{
	idStr p = path;
	p.BackSlashesToSlashes();
	if( p.Icmp( LevelPath() ) == 0 )
	{
		OpenLevel( line );
		return;
	}
	if( p.Find( ".rules.script" ) >= 0 )
	{
		Open( p, TAB_RULES, line );
		return;
	}
	Open( p, TAB_INCLUDE, line );
}

static tab_t* Current()
{
	return ( current >= 0 && current < tabs.Num() ) ? tabs[current] : NULL;
}

static tab_t* LevelTab()
{
	const int index = FindTab( LevelPath() );
	return index >= 0 ? tabs[index] : NULL;
}

// whether the files are there, looked for once a second, not every frame
static bool FileThere( const char* path, bool& cached, idStr& cachedPath, int& cachedMs )
{
	const int now = Sys_Milliseconds();
	if( cachedPath.Icmp( path ) != 0 || now - cachedMs > 1000 )
	{
		cachedPath = path;
		cachedMs = now;
		cached = fileSystem->ReadFile( path, NULL, NULL ) > 0;
	}
	return cached;
}

bool LevelHasScript()
{
	const tab_t* tab = LevelTab();
	if( tab != NULL )
	{
		return true;
	}
	static bool there = false;
	static idStr where;
	static int when = 0;
	return document.IsOpen() && FileThere( LevelPath(), there, where, when );
}

static bool RulesScriptThere()
{
	static bool there = false;
	static idStr where;
	static int when = 0;
	if( !document.IsOpen() )
	{
		return false;
	}
	const idStr path = va( "maps/%s.rules.script", document.Name() );
	return FileThere( path, there, where, when );
}

static idStr LevelText( bool& found )
{
	const tab_t* tab = LevelTab();
	if( tab != NULL )
	{
		found = true;
		return CodeView::GetText( tab->view );
	}
	if( !document.IsOpen() )
	{
		found = false;
		return "";
	}
	return ReadScriptFile( LevelPath(), found );
}

static bool SaveTab( tab_t& tab )
{
	if( tab.kind == TAB_RULES )
	{
		return true;
	}
	const idStr text = CodeView::GetText( tab.view );
	idFile* f = fileSystem->OpenFileWrite( tab.path, "fs_basepath" );
	if( f == NULL )
	{
		common->Warning( "Editor: couldn't save %s", tab.path.c_str() );
		return false;
	}
	f->Write( text.c_str(), text.Length() );
	// a file ends with a new line
	if( text.Length() == 0 || text[text.Length() - 1] != '\n' )
	{
		f->Write( "\n", 1 );
	}
	fileSystem->CloseFile( f );
	CodeView::MarkSaved( tab.view );
	tab.fresh = false;
	common->Printf( "Editor: saved %s\n", tab.path.c_str() );
	return true;
}

void Unsaved( idStrList& paths, idStrList& texts )
{
	for( int i = 0; i < tabs.Num(); i++ )
	{
		if( tabs[i]->view.changed && tabs[i]->kind != TAB_RULES )
		{
			paths.Append( tabs[i]->path );
			texts.Append( CodeView::GetText( tabs[i]->view ) );
		}
	}
}

bool AnyUnsaved()
{
	for( int i = 0; i < tabs.Num(); i++ )
	{
		if( tabs[i]->view.changed && tabs[i]->kind != TAB_RULES )
		{
			return true;
		}
	}
	return false;
}

bool SaveAll()
{
	bool ok = true;
	for( int i = 0; i < tabs.Num(); i++ )
	{
		if( tabs[i]->view.changed && tabs[i]->kind != TAB_RULES )
		{
			ok = SaveTab( *tabs[i] ) && ok;
		}
	}
	Check();
	return ok;
}

/*
===============================================================================

	Checking

===============================================================================
*/

/*
===============================================================================

	The debugger's state on the editor's side

===============================================================================
*/

struct breakpoint_t
{
	idStr	path;
	int		line = 0;		// from 0, as the view counts
};
static idList<breakpoint_t>	breakpoints;
static int					breakpointsRevision = 0;
static int					breakpointsSent = -1;

struct debug_t
{
	bool		held = false;
	idStr		file;
	int			line = 0;			// from 1
	idStr		thread;
	idStr		reason;
	idStrList	frames;				// "function<TAB>file<TAB>line", innermost first
	int			frame = 0;			// the one the values are for
	idStrList	values;				// "name<TAB>type<TAB>value"
	idStrList	watches;			// names to keep an eye on (kept between stops)
	char		watchName[64] = {};
};
static debug_t	debug;
static void ( *resumePlay )() = NULL;

static void ShowMarks()
{
	for( int i = 0; i < tabs.Num(); i++ )
	{
		tab_t& tab = *tabs[i];
		tab.view.marks.Clear();
		if( lastCheck.checked && !lastCheck.ok && lastCheck.line > 0 && lastCheck.file.Icmp( tab.path ) == 0 )
		{
			CodeView::mark_t& m = tab.view.marks.Alloc();
			m.line = lastCheck.line - 1;
			m.kind = CodeView::MARK_ERROR;
			m.text = lastCheck.error;
		}
		for( int b = 0; b < breakpoints.Num(); b++ )
		{
			if( breakpoints[b].path.Icmp( tab.path ) == 0 )
			{
				CodeView::mark_t& m = tab.view.marks.Alloc();
				m.line = breakpoints[b].line;
				m.kind = CodeView::MARK_BREAK;
				m.text = "Breakpoint: a script that gets here stops, and Play pauses";
			}
		}
		if( debug.held && debug.frame < debug.frames.Num() )
		{
			idStr frame = debug.frames[debug.frame];
			const int tab1 = frame.Find( '\t' );
			const int tab2 = tab1 >= 0 ? frame.Find( '\t', tab1 + 1 ) : -1;
			if( tab2 > tab1 && frame.Mid( tab1 + 1, tab2 - tab1 - 1 ).Icmp( tab.path ) == 0 )
			{
				CodeView::mark_t& m = tab.view.marks.Alloc();
				m.line = atoi( frame.c_str() + tab2 + 1 ) - 1;
				m.kind = CodeView::MARK_CURRENT;
				m.text = debug.frame == 0 ? va( "Stopped here (%s)", debug.reason.c_str() ) : "Waiting here for the function it called";
			}
		}
	}
}

// a full path ("C:/..." or "/home/..."), not one the game's folders are searched for
static bool IsOSPath( const char* path )
{
	return path[0] == '/' || ( path[0] != '\0' && path[1] == ':' );
}

static bool EndsWithPath( const idStr& full, const char* path )
{
	const int n = idStr::Length( path );
	return n > 0 && full.Length() > n && full[full.Length() - n - 1] == '/' && idStr::Icmp( full.c_str() + full.Length() - n, path ) == 0;
}

// the game's name for a file the compiler or the game named by its full path: the open tabs and
// the level's scripts first, then from its last maps/ or script/ folder on
static idStr GamePath( const char* path )
{
	idStr p = path;
	p.BackSlashesToSlashes();
	if( !IsOSPath( p ) )
	{
		return p;
	}
	if( EndsWithPath( p, LevelPath() ) )
	{
		return LevelPath();
	}
	for( int i = 0; i < tabs.Num(); i++ )
	{
		if( EndsWithPath( p, tabs[i]->path ) )
		{
			return tabs[i]->path;
		}
	}
	static const char* const folders[] = { "/maps/", "/script/", "/scripts/" };
	int best = -1;
	for( int i = 0; i < 3; i++ )
	{
		const int at = p.Find( folders[i], false );
		int last = at;
		while( at >= 0 && last >= 0 )
		{
			const int next = p.Find( folders[i], false, last + 1 );
			if( next < 0 )
			{
				break;
			}
			last = next;
		}
		best = Max( best, last );
	}
	if( best >= 0 )
	{
		return p.c_str() + best + 1;
	}
	return p;
}

const check_t& Check()
{
	lastCheck = check_t();
	bool found = false;
	const idStr text = LevelText( found );
	if( !found || gameEdit == NULL )
	{
		lastCheck.checked = found;
		ShowMarks();
		return lastCheck;
	}
	idStr error;
	int line = 0;
	const bool ok = gameEdit->ScriptCheck( LevelPath(), text, error, line );
	if( !ok && error == "playing" )
	{
		// the level's script is already in the game: nothing to say until it stops
		common->Printf( "script: not checked while playing\n" );
		return lastCheck;
	}
	lastCheck.checked = true;
	lastCheck.ok = ok;
	if( !ok )
	{
		// "Error: file <os path>, line N: words"
		idStr words = error;
		const int file = words.Find( "file " );
		const int comma = words.Find( ", line " );
		if( file >= 0 && comma > file )
		{
			lastCheck.file = GamePath( words.Mid( file + 5, comma - file - 5 ) );
		}
		else
		{
			lastCheck.file = LevelPath();
		}
		const int colon = words.Find( ": ", true, comma >= 0 ? comma : 0 );
		if( colon >= 0 )
		{
			words = words.c_str() + colon + 2;
		}
		lastCheck.line = line;
		lastCheck.error = words;
		common->Printf( "script: error in %s line %d: %s\n", lastCheck.file.c_str(), line, words.c_str() );
	}
	else
	{
		common->Printf( "script: %s compiles\n", LevelPath() );
	}
	ShowMarks();
	return lastCheck;
}

const check_t& LastCheck()
{
	return lastCheck;
}

bool NoteGameError( const char* message )
{
	idStr text = message;
	text.StripTrailingWhitespace();
	idStr path;
	int line = 0;
	idStr words;
	const int file = text.Find( "file " );
	const int comma = text.Find( ", line " );
	if( idStr::Icmpn( text, "Error: file ", 12 ) == 0 && comma > file )
	{
		// the compiler's
		path = text.Mid( file + 5, comma - file - 5 );
		line = atoi( text.c_str() + comma + 7 );
		const int colon = text.Find( ": ", true, comma );
		words = colon >= 0 ? text.c_str() + colon + 2 : text.c_str();
	}
	else
	{
		// a running script's: "maps/x.script(12): Thread 'main': words"
		const int thread = text.Find( "): Thread '" );
		int open = thread - 1;
		while( open >= 0 && text[open] != '(' )
		{
			open--;
		}
		if( thread < 0 || open < 0 )
		{
			return false;
		}
		path = text.Left( open );
		line = atoi( text.c_str() + open + 1 );
		const int close = text.Find( "': ", true, thread + 11 );
		words = close >= 0 ? text.c_str() + close + 3 : text.c_str() + thread + 3;
		words = idStr( "running " ) + words;
	}
	lastCheck = check_t();
	lastCheck.checked = true;
	lastCheck.ok = false;
	lastCheck.playing = true;
	lastCheck.file = GamePath( path );
	lastCheck.line = line;
	lastCheck.error = words;
	common->Printf( "script: the game stopped on %s line %d: %s\n", lastCheck.file.c_str(), line, words.c_str() );
	ShowMarks();
	return true;
}

/*
===============================================================================

	Functions

===============================================================================
*/

void Functions( idList<function_t>& out )
{
	out.Clear();
	bool found = false;
	const idStr text = LevelText( found );
	if( !found )
	{
		return;
	}
	idList<CodeView::outline_t> outline;
	CodeView::Outline( text, outline );
	// a function's full name: the namespaces it's in
	idStrList spaces;
	idList<int> spaceDepth;
	for( int i = 0; i < outline.Num(); i++ )
	{
		const CodeView::outline_t& o = outline[i];
		while( spaceDepth.Num() > 0 && spaceDepth[spaceDepth.Num() - 1] >= o.depth )
		{
			spaces.RemoveIndex( spaces.Num() - 1 );
			spaceDepth.RemoveIndex( spaceDepth.Num() - 1 );
		}
		if( o.kind == "namespace" )
		{
			spaces.Append( o.name );
			spaceDepth.Append( o.depth );
			continue;
		}
		if( o.kind != "function" )
		{
			continue;
		}
		function_t& f = out.Alloc();
		idStr full;
		for( int s = 0; s < spaces.Num(); s++ )
		{
			full += spaces[s] + "::";
		}
		f.name = full + o.name;
		f.signature = o.signature;
		f.line = o.line + 1;
		f.takesNothing = o.signature.Find( "()" ) >= 0 || o.signature.Find( "( )" ) >= 0;
	}
}

bool HasFunction( const char* name )
{
	idList<function_t> list;
	Functions( list );
	for( int i = 0; i < list.Num(); i++ )
	{
		if( list[i].name.Cmp( name ) == 0 )
		{
			return true;
		}
	}
	return false;
}

static bool ValidName( const char* name )
{
	if( name == NULL || !( idStr::CharIsAlpha( name[0] ) || name[0] == '_' ) )
	{
		return false;
	}
	for( const char* c = name; *c != '\0'; c++ )
	{
		if( !idStr::CharIsAlpha( *c ) && !idStr::CharIsNumeric( *c ) && *c != '_' )
		{
			return false;
		}
	}
	return !CodeView::IsKeyword( name ) && !CodeView::IsType( name );
}

idStr AddFunction( const char* name )
{
	if( !ValidName( name ) || UI::Depth() < 2 )
	{
		return "";
	}
	OpenLevel();
	tab_t* tab = LevelTab();
	if( tab == NULL )
	{
		return "";
	}
	const idStr space = LevelNamespace();
	const idStr full = space + "::" + name;
	if( HasFunction( full ) )
	{
		// it's there: go to it
		idList<function_t> list;
		Functions( list );
		for( int i = 0; i < list.Num(); i++ )
		{
			if( list[i].name.Cmp( full ) == 0 )
			{
				CodeView::GoTo( tab->view, list[i].line - 1, 0 );
			}
		}
		return full;
	}
	// before the namespace's closing brace, or a namespace of its own at the end
	idList<CodeView::outline_t> outline;
	CodeView::Outline( tab->view, outline );
	int spaceLine = -1;
	for( int i = 0; i < outline.Num(); i++ )
	{
		if( outline[i].kind == "namespace" && outline[i].name == space && outline[i].depth == 0 )
		{
			spaceLine = outline[i].line;
		}
	}
	const idStrList& lines = tab->view.lines;
	int closing = -1;
	if( spaceLine >= 0 )
	{
		// its closing brace: count braces from its line
		int depth = 0;
		bool opened = false;
		for( int line = spaceLine; line < lines.Num() && closing < 0; line++ )
		{
			for( int c = 0; c < lines[line].Length(); c++ )
			{
				if( lines[line][c] == '{' )
				{
					depth++;
					opened = true;
				}
				else if( lines[line][c] == '}' )
				{
					depth--;
					if( opened && depth == 0 )
					{
						closing = line;
						break;
					}
				}
			}
		}
	}
	idStr stub;
	int bodyLine;
	if( closing >= 0 )
	{
		CodeView::GoTo( tab->view, closing, 0 );
		stub = va( "\n\tvoid %s()\n\t{\n\t\t\n\t}\n", name );
		CodeView::Insert( tab->view, stub );
		bodyLine = closing + 3;
	}
	else
	{
		CodeView::GoTo( tab->view, lines.Num() - 1, lines[lines.Num() - 1].Length() );
		stub = va( "\n\nnamespace %s\n{\n\tvoid %s()\n\t{\n\t\t\n\t}\n}\n", space.c_str(), name );
		CodeView::Insert( tab->view, stub );
		bodyLine = tab->view.lines.Num() - 4;
	}
	CodeView::GoTo( tab->view, bodyLine, 2 );
	common->Printf( "script: added %s\n", full.c_str() );
	return full;
}

/*
===============================================================================

	Commands and tests

===============================================================================
*/

void Insert( const char* text )
{
	tab_t* tab = Current();
	if( tab != NULL )
	{
		CodeView::Insert( tab->view, text );
	}
}

void GoToLine( int line )
{
	tab_t* tab = Current();
	if( tab != NULL )
	{
		CodeView::GoTo( tab->view, line - 1, 0 );
	}
}

bool Find( const char* text )
{
	tab_t* tab = Current();
	return tab != NULL && CodeView::FindNext( tab->view, text, false, false );
}

bool Undo()
{
	tab_t* tab = Current();
	return tab != NULL && CodeView::Undo( tab->view );
}

idStr Text()
{
	const tab_t* tab = Current();
	return tab != NULL ? CodeView::GetText( tab->view ) : idStr();
}

idStr CurrentPath()
{
	const tab_t* tab = Current();
	return tab != NULL ? tab->path : idStr();
}

bool HasFocus()
{
	return focused;
}

void SetSelectThing( void ( *select )( const char* name ) )
{
	selectThing = select;
}

/*
===============================================================================

	Problems

===============================================================================
*/

void AddProblems( const idMapFile* map, idList<Problems::problem_t>& out )
{
	if( map == NULL || map != document.Map() )
	{
		return;
	}
	KeepToLevel();
	if( lastCheck.checked && !lastCheck.ok )
	{
		Problems::problem_t& p = out.Alloc();
		p = Problems::problem_t();
		p.severity = Problems::SEV_ERROR;
		p.code = "script_error";
		const char* what = lastCheck.playing ? "The game stopped on a script error" : "The level's script won't compile";
		p.text = lastCheck.line > 0 ? va( "%s: %s (%s, line %d).", what, lastCheck.error.c_str(), lastCheck.file.c_str(), lastCheck.line ) :
				 va( "%s: %s.", what, lastCheck.error.c_str() );
		p.next = lastCheck.playing ? "Open the script at that line and put it right, then play again." :
				 "Open the script at that line and put it right; the level won't start until it compiles.";
		p.subject = va( "%s|%d", lastCheck.file.c_str(), lastCheck.line );
		p.fix = Problems::FIX_OPEN_SCRIPT;
	}
	// cards and graph nodes that run a function the script doesn't have
	idList<function_t> functions;
	Functions( functions );
	const bool hasScript = LevelHasScript();
	auto known = [&]( const idStr& name ) -> bool
	{
		for( int i = 0; i < functions.Num(); i++ )
		{
			if( functions[i].name.Cmp( name ) == 0 )
			{
				return true;
			}
		}
		return false;
	};
	for( int e = 1; e < map->GetNumEntities(); e++ )
	{
		const idMapEntity* ent = map->GetEntity( e );
		idList<Rules::do_t> dos;
		Rules::Read( ent, dos );
		idStrList calls;
		for( int i = 0; i < dos.Num(); i++ )
		{
			if( dos[i].kind == Rules::DO_SCRIPT && dos[i].arg.Length() > 0 )
			{
				calls.AddUnique( dos[i].arg );
			}
		}
		if( Graph::HasNodes( ent ) )
		{
			Graph::graph_t graph;
			Graph::Load( ent, graph );
			for( int n = 0; n < graph.nodes.Num(); n++ )
			{
				const Graph::node_t& node = graph.nodes[n];
				if( node.kind == Graph::NODE_DO && node.act.kind == Rules::DO_SCRIPT && node.act.arg.Length() > 0 )
				{
					calls.AddUnique( node.act.arg );
				}
			}
		}
		for( int c = 0; c < calls.Num(); c++ )
		{
			// DOOM 3's own scripts (the game's) can have it: only the level's own namespace is checked
			if( known( calls[c] ) || ( hasScript && calls[c].Find( "::" ) >= 0 && idStr::Icmpn( calls[c], LevelNamespace(), LevelNamespace().Length() ) != 0 ) )
			{
				continue;
			}
			if( !hasScript && calls[c].Find( "::" ) >= 0 && idStr::Icmpn( calls[c], "map_", 4 ) != 0 )
			{
				continue;
			}
			const char* name = ent->epairs.GetString( "name" );
			Problems::problem_t& p = out.Alloc();
			p = Problems::problem_t();
			p.severity = Problems::SEV_WARNING;
			p.code = "missing_function";
			p.where = Selection( e );
			p.text = hasScript ? va( "\"%s\" runs %s, which the level's script doesn't have.", name, calls[c].c_str() ) :
					 va( "\"%s\" runs %s, but the level has no script yet.", name, calls[c].c_str() );
			p.next = "Make the function in the level's script (the card's \"New function\" starts one), or pick one it has.";
			p.subject = calls[c];
			p.fix = Problems::FIX_ADD_FUNCTION;
		}
	}
}

/*
===============================================================================

	The panel

===============================================================================
*/

// which things' cards and graphs run each function, by its full name (kept until the level changes)
static idStrList	callNames;
static idStrList	callers;
static int			callsRevision = -1;

static void ReadCalls()
{
	const idMapFile* map = document.Map();
	if( map == NULL || callsRevision == document.Revision() )
	{
		return;
	}
	callsRevision = document.Revision();
	callNames.Clear();
	callers.Clear();
	auto add = [&]( const idStr& function, const char* thing )
	{
		int index = callNames.FindIndex( function );
		if( index < 0 )
		{
			index = callNames.Append( function );
			callers.Append( "" );
		}
		if( callers[index].Find( thing ) < 0 )
		{
			callers[index] += callers[index].Length() > 0 ? ", " : "";
			callers[index] += thing;
		}
	};
	for( int e = 1; e < map->GetNumEntities(); e++ )
	{
		const idMapEntity* ent = map->GetEntity( e );
		const char* name = ent->epairs.GetString( "name" );
		idList<Rules::do_t> dos;
		Rules::Read( ent, dos );
		for( int i = 0; i < dos.Num(); i++ )
		{
			if( dos[i].kind == Rules::DO_SCRIPT && dos[i].arg.Length() > 0 )
			{
				add( dos[i].arg, name );
			}
		}
		if( Graph::HasNodes( ent ) )
		{
			Graph::graph_t graph;
			Graph::Load( ent, graph );
			for( int n = 0; n < graph.nodes.Num(); n++ )
			{
				const Graph::node_t& node = graph.nodes[n];
				if( node.kind == Graph::NODE_DO && node.act.kind == Rules::DO_SCRIPT && node.act.arg.Length() > 0 )
				{
					add( node.act.arg, name );
				}
			}
		}
		// DOOM 3's own way: a "call" key on worldspawn or a trigger
		for( const idKeyValue* kv = ent->epairs.MatchPrefix( "call" ); kv != NULL; kv = ent->epairs.MatchPrefix( "call", kv ) )
		{
			add( kv->GetValue(), e == 0 ? "the level" : name );
		}
	}
}

static void DrawOutline( tab_t& tab, float width )
{
	ImGui::BeginChild( "##outline", ImVec2( width, 0 ), true );
	idList<CodeView::outline_t> outline;
	CodeView::Outline( tab.view, outline );
	ReadCalls();
	if( outline.Num() == 0 )
	{
		ImGui::TextDisabled( "No functions yet" );
	}
	// full names, as cards call them
	idStrList spaces;
	idList<int> spaceDepth;
	for( int i = 0; i < outline.Num(); i++ )
	{
		const CodeView::outline_t& o = outline[i];
		while( spaceDepth.Num() > 0 && spaceDepth[spaceDepth.Num() - 1] >= o.depth )
		{
			spaces.RemoveIndex( spaces.Num() - 1 );
			spaceDepth.RemoveIndex( spaceDepth.Num() - 1 );
		}
		idStr full;
		for( int s = 0; s < spaces.Num(); s++ )
		{
			full += spaces[s] + "::";
		}
		full += o.name;
		if( o.kind == "namespace" )
		{
			spaces.Append( o.name );
			spaceDepth.Append( o.depth );
		}
		const int called = o.kind == "function" ? callNames.FindIndex( full ) : -1;
		const bool runsAtStart = o.kind == "function" && o.name == "main" && full == LevelNamespace() + "::main";

		ImGui::PushID( i );
		ImGui::Indent( o.depth * 10.0f + 1.0f );
		const char* icon = o.kind == "namespace" ? ICON_GRID : ( o.kind == "variable" ? ICON_INSPECTOR : ( o.kind == "object" ? ICON_ADVANCED : ICON_CHEVRON_RIGHT ) );
		const bool here = tab.view.cursor.line >= o.line && ( i + 1 >= outline.Num() || tab.view.cursor.line < outline[i + 1].line );
		if( called >= 0 || runsAtStart )
		{
			ImGui::PushStyleColor( ImGuiCol_Text, UI::Accent() );
		}
		if( ImGui::Selectable( va( "%s  %s", icon, o.name.c_str() ), here ) )
		{
			CodeView::GoTo( tab.view, o.line, 0 );
		}
		if( called >= 0 || runsAtStart )
		{
			ImGui::PopStyleColor();
		}
		if( ImGui::IsItemHovered() )
		{
			idStr tip = o.signature.Length() > 0 ? o.signature : o.name;
			tip += va( "\nline %d", o.line + 1 );
			if( runsAtStart )
			{
				tip += "\nRuns when the level starts";
			}
			else if( called >= 0 )
			{
				tip += "\nRun by " + callers[called];
			}
			else if( o.kind == "function" )
			{
				tip += "\nNo card or graph runs it: only script does";
			}
			ImGui::SetTooltip( "%s", tip.c_str() );
		}
		ImGui::Unindent( o.depth * 10.0f + 1.0f );
		ImGui::PopID();
	}
	ImGui::EndChild();
}

/*
===============================================================================

	The debugger

===============================================================================
*/

static void FrameParts( const idStr& frame, idStr& function, idStr& file, int& line )
{
	const int tab1 = frame.Find( '\t' );
	const int tab2 = tab1 >= 0 ? frame.Find( '\t', tab1 + 1 ) : -1;
	function = tab1 >= 0 ? frame.Left( tab1 ) : frame;
	file = tab2 > tab1 ? frame.Mid( tab1 + 1, tab2 - tab1 - 1 ) : "";
	line = tab2 > tab1 ? atoi( frame.c_str() + tab2 + 1 ) : 0;
}

static void ForgetHold()
{
	debug.held = false;
	debug.frames.Clear();
	debug.values.Clear();
	debug.frame = 0;
	ShowMarks();
}

void SetResume( void ( *resume )() )
{
	resumePlay = resume;
}

bool DebugHeld()
{
	return debug.held;
}

const char* DebugFile()
{
	return debug.file;
}

int DebugLine()
{
	return debug.line;
}

int NumBreakpoints()
{
	return breakpoints.Num();
}

bool ToggleBreakpoint( const char* path, int line )
{
	idStr p = path;
	p.BackSlashesToSlashes();
	for( int i = 0; i < breakpoints.Num(); i++ )
	{
		if( breakpoints[i].line == line - 1 && breakpoints[i].path.Icmp( p ) == 0 )
		{
			breakpoints.RemoveIndex( i );
			breakpointsRevision++;
			ShowMarks();
			common->Printf( "script: breakpoint off at %s line %d\n", p.c_str(), line );
			return false;
		}
	}
	breakpoint_t& b = breakpoints.Alloc();
	b.path = p;
	b.line = line - 1;
	breakpointsRevision++;
	ShowMarks();
	common->Printf( "script: breakpoint on at %s line %d\n", p.c_str(), line );
	return true;
}

// lines added or taken away above a breakpoint move it with its line
static void MoveBreakpoints( const idStr& path, int fromLine, int delta )
{
	bool moved = false;
	for( int i = 0; i < breakpoints.Num(); i++ )
	{
		if( breakpoints[i].path.Icmp( path ) != 0 || breakpoints[i].line <= fromLine )
		{
			continue;
		}
		breakpoints[i].line = Max( fromLine, breakpoints[i].line + delta );
		moved = true;
	}
	if( moved )
	{
		// two on one line are one
		for( int i = 0; i < breakpoints.Num(); i++ )
		{
			for( int j = breakpoints.Num() - 1; j > i; j-- )
			{
				if( breakpoints[j].line == breakpoints[i].line && breakpoints[j].path.Icmp( breakpoints[i].path ) == 0 )
				{
					breakpoints.RemoveIndex( j );
				}
			}
		}
		breakpointsRevision++;
	}
}

static void ReadValues()
{
	debug.values.Clear();
	if( debug.held )
	{
		gameEdit->ScriptLocals( debug.frame, debug.values );
	}
}

static void SelectFrame( int frame )
{
	if( frame < 0 || frame >= debug.frames.Num() )
	{
		return;
	}
	debug.frame = frame;
	ReadValues();
	idStr function, file;
	int line = 0;
	FrameParts( debug.frames[frame], function, file, line );
	if( file.Length() > 0 )
	{
		OpenFile( file, line );
	}
	ShowMarks();
}

void DebugStep( int how )
{
	if( !debug.held )
	{
		return;
	}
	static const char* const words[] = { "carries on", "steps into", "steps over", "steps out" };
	common->Printf( "script: %s from %s line %d\n", words[idMath::ClampInt( 0, 3, how )], debug.file.c_str(), debug.line );
	gameEdit->ScriptContinue( how );
	ForgetHold();
	if( resumePlay != NULL )
	{
		resumePlay();
	}
}

void DebugPlayResumed()
{
	if( debug.held )
	{
		gameEdit->ScriptContinue( 0 );
		ForgetHold();
	}
}

void DebugStopped()
{
	if( debug.held )
	{
		ForgetHold();
	}
	gameEdit->ScriptDebugStop();
}

bool DebugUpdate( bool playing )
{
	if( breakpointsSent != breakpointsRevision )
	{
		breakpointsSent = breakpointsRevision;
		idStrList files;
		idList<int> lines;
		for( int i = 0; i < breakpoints.Num(); i++ )
		{
			files.Append( breakpoints[i].path );
			lines.Append( breakpoints[i].line + 1 );
		}
		gameEdit->ScriptBreakpoints( files, lines );
	}
	if( !playing )
	{
		if( debug.held )
		{
			ForgetHold();
		}
		return false;
	}
	idStr file, thread, reason;
	int line = 0;
	if( !gameEdit->ScriptHeld( file, line, thread, reason ) )
	{
		if( debug.held )
		{
			ForgetHold();
		}
		return false;
	}
	if( debug.held )
	{
		// the keys a debugger has
		if( !ImGui::GetIO().WantTextInput )
		{
			if( ImGui::IsKeyPressed( ImGuiKey_F5, false ) )
			{
				DebugStep( 0 );
			}
			else if( ImGui::IsKeyPressed( ImGuiKey_F10, false ) )
			{
				DebugStep( 2 );
			}
			else if( ImGui::IsKeyPressed( ImGuiKey_F11, false ) )
			{
				DebugStep( ImGui::GetIO().KeyShift ? 3 : 1 );
			}
		}
		return false;
	}
	// it has just stopped
	debug.held = true;
	debug.file = GamePath( file );
	debug.line = line;
	debug.thread = thread;
	debug.reason = reason;
	gameEdit->ScriptFrames( debug.frames );
	for( int i = 0; i < debug.frames.Num(); i++ )
	{
		idStr function, frameFile;
		int frameLine = 0;
		FrameParts( debug.frames[i], function, frameFile, frameLine );
		debug.frames[i] = va( "%s\t%s\t%d", function.c_str(), GamePath( frameFile ).c_str(), frameLine );
	}
	debug.frame = 0;
	ReadValues();
	ShowMarks();
	return true;
}

idStr DebugValue( const char* name )
{
	idStr value;
	if( !gameEdit->ScriptValue( debug.held ? debug.frame : 0, name, value ) )
	{
		return value.Length() > 0 ? "(" + value + ")" : idStr( "(none)" );
	}
	return value;
}

void DebugPrint()
{
	if( !debug.held )
	{
		common->Printf( "debug: running, %d breakpoint%s\n", breakpoints.Num(), breakpoints.Num() == 1 ? "" : "s" );
		return;
	}
	common->Printf( "debug: stopped at %s line %d (%s, thread '%s')\n", debug.file.c_str(), debug.line, debug.reason.c_str(), debug.thread.c_str() );
	for( int i = 0; i < debug.frames.Num(); i++ )
	{
		idStr function, file;
		int line = 0;
		FrameParts( debug.frames[i], function, file, line );
		common->Printf( "debug frame %d: %s %s line %d\n", i, function.c_str(), file.c_str(), line );
	}
	for( int i = 0; i < debug.values.Num(); i++ )
	{
		idStr v = debug.values[i];
		v.Replace( "\t", " " );
		common->Printf( "debug value: %s\n", v.c_str() );
	}
	for( int i = 0; i < debug.watches.Num(); i++ )
	{
		common->Printf( "debug watch: %s = %s\n", debug.watches[i].c_str(), DebugValue( debug.watches[i] ).c_str() );
	}
}

static bool HoverValue( const char* name, idStr& value )
{
	return debug.held && gameEdit->ScriptValue( debug.frame, name, value );
}

// below the code while a script is stopped: where, the way on, the call stack, values, watches
static void DrawDebug()
{
	ImGui::Separator();
	ImGui::PushStyleColor( ImGuiCol_Text, UI::Accent() );
	ImGui::TextUnformatted( va( ICON_PAUSE "  Stopped at line %d of %s", debug.line, debug.file.c_str() ) );
	ImGui::PopStyleColor();
	ImGui::SameLine();
	ImGui::TextDisabled( "%s, in '%s'", debug.reason == "step" ? "a step" : "a breakpoint", debug.thread.c_str() );

	if( ImGui::Button( ICON_PLAY "  Continue" ) )
	{
		DebugStep( 0 );
		return;
	}
	if( ImGui::IsItemHovered() )
	{
		ImGui::SetTooltip( "On to the next breakpoint (F5)" );
	}
	ImGui::SameLine();
	if( ImGui::Button( "Step over" ) )
	{
		DebugStep( 2 );
		return;
	}
	if( ImGui::IsItemHovered() )
	{
		ImGui::SetTooltip( "Run this line, functions it calls and all, and stop at the next (F10)" );
	}
	ImGui::SameLine();
	if( ImGui::Button( "Step into" ) )
	{
		DebugStep( 1 );
		return;
	}
	if( ImGui::IsItemHovered() )
	{
		ImGui::SetTooltip( "Go into the function this line calls, or on to the next line (F11)" );
	}
	ImGui::SameLine();
	if( ImGui::Button( "Step out" ) )
	{
		DebugStep( 3 );
		return;
	}
	if( ImGui::IsItemHovered() )
	{
		ImGui::SetTooltip( "Finish this function and stop where it was called from (Shift+F11)" );
	}

	if( !ImGui::BeginTable( "##debug", 3, ImGuiTableFlags_Resizable | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollY, ImGui::GetContentRegionAvail() ) )
	{
		return;
	}
	ImGui::TableSetupColumn( "Inside" );
	ImGui::TableSetupColumn( "Values" );
	ImGui::TableSetupColumn( "Watch" );
	ImGui::TableHeadersRow();
	ImGui::TableNextRow();

	// the functions it's inside, innermost first
	ImGui::TableSetColumnIndex( 0 );
	for( int i = 0; i < debug.frames.Num(); i++ )
	{
		idStr function, file;
		int line = 0;
		FrameParts( debug.frames[i], function, file, line );
		if( ImGui::Selectable( va( "%s  line %d##frame%d", function.c_str(), line, i ), debug.frame == i ) )
		{
			SelectFrame( i );
		}
		if( ImGui::IsItemHovered() )
		{
			ImGui::SetTooltip( "%s, line %d%s", file.c_str(), line, i == 0 ? "\nWhere it stopped" : "\nWaiting for the function it called" );
		}
	}

	// the chosen function's parameters and variables
	ImGui::TableSetColumnIndex( 1 );
	if( debug.values.Num() == 0 )
	{
		ImGui::TextDisabled( "No variables of its own" );
	}
	for( int i = 0; i < debug.values.Num(); i++ )
	{
		const idStr& v = debug.values[i];
		const int tab1 = v.Find( '\t' );
		const int tab2 = tab1 >= 0 ? v.Find( '\t', tab1 + 1 ) : -1;
		if( tab2 < 0 )
		{
			continue;
		}
		ImGui::TextUnformatted( v.Left( tab1 ) );
		if( ImGui::IsItemHovered() )
		{
			ImGui::SetTooltip( "a %s", v.Mid( tab1 + 1, tab2 - tab1 - 1 ).c_str() );
		}
		ImGui::SameLine( ImGui::GetColumnWidth() * 0.45f );
		ImGui::TextUnformatted( v.c_str() + tab2 + 1 );
	}

	// names to keep an eye on: variables, the level's globals, $things
	ImGui::TableSetColumnIndex( 2 );
	for( int i = 0; i < debug.watches.Num(); i++ )
	{
		ImGui::PushID( i );
		if( ImGui::SmallButton( ICON_CLOSE ) )
		{
			debug.watches.RemoveIndex( i );
			ImGui::PopID();
			break;
		}
		ImGui::SameLine();
		ImGui::TextUnformatted( debug.watches[i] );
		ImGui::SameLine( ImGui::GetColumnWidth() * 0.45f );
		ImGui::TextUnformatted( DebugValue( debug.watches[i] ) );
		ImGui::PopID();
	}
	ImGui::SetNextItemWidth( -1 );
	if( ImGui::InputTextWithHint( "##watch", "A name, or a $thing", debug.watchName, sizeof( debug.watchName ), ImGuiInputTextFlags_EnterReturnsTrue ) && debug.watchName[0] != '\0' )
	{
		debug.watches.AddUnique( debug.watchName );
		debug.watchName[0] = '\0';
		ImGui::SetKeyboardFocusHere( -1 );
	}
	ImGui::EndTable();
}

static void DrawToolbar( tab_t* tab )
{
	const bool control = UI::Depth() >= 2;
	if( UI::IconButton( "script_level", ICON_MAP_FILE, LevelHasScript() ? "The level's own script" : "Start the level's own script" ) )
	{
		OpenLevel();
	}
	ImGui::SameLine();
	const bool hasRules = RulesScriptThere();
	if( UI::IconButton( "script_rules", ICON_MODE_LOGIC, "The rules script saving makes from the graphs (read-only)", false, hasRules ) )
	{
		OpenRules();
	}
	ImGui::SameLine();
	UI::IconToggle( "script_outline", ICON_INSPECTOR, ICON_INSPECTOR, &showOutline, "The outline: namespaces, functions and globals" );
	ImGui::SameLine();
	ImGui::TextDisabled( "|" );
	ImGui::SameLine();
	const bool canEdit = tab != NULL && !tab->view.readOnly;
	if( UI::IconButton( "script_save", ICON_SAVE, "Save the script and check it (Ctrl+S)", false, control && AnyUnsaved() ) )
	{
		SaveAll();
	}
	ImGui::SameLine();
	if( UI::IconButton( "script_check", ICON_OK, "Check: the game's compiler reads the level's script", false, LevelHasScript() ) )
	{
		Check();
	}
	ImGui::SameLine();
	if( UI::IconButton( "script_find", ICON_SEARCH, "Find (Ctrl+F)", false, tab != NULL ) && tab != NULL )
	{
		tab->view.findOpen = true;
		tab->view.findFocus = true;
	}
	ImGui::SameLine();
	if( UI::IconButton( "script_new", ICON_PLUS, "A new function in the level's namespace", false, control ) )
	{
		newFunctionOpen = true;
		newFunction[0] = '\0';
	}
	if( newFunctionOpen )
	{
		ImGui::SameLine();
		ImGui::SetNextItemWidth( 200.0f );
		if( !ImGui::IsAnyItemActive() )
		{
			ImGui::SetKeyboardFocusHere();
		}
		const bool enter = ImGui::InputTextWithHint( "##newfunction", "open_the_doors", newFunction, sizeof( newFunction ), ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CharsNoBlank );
		ImGui::SameLine();
		const bool valid = ValidName( newFunction );
		if( ( enter || ImGui::Button( "Add" ) ) && valid )
		{
			AddFunction( newFunction );
			newFunctionOpen = false;
		}
		if( newFunction[0] != '\0' && !valid )
		{
			ImGui::SameLine();
			ImGui::TextColored( UI::Warn(), "Letters, numbers and _ only, not starting with a number" );
		}
		if( ImGui::IsKeyPressed( ImGuiKey_Escape, false ) )
		{
			newFunctionOpen = false;
		}
	}
	// where things stand
	ImGui::SameLine();
	ImGui::TextDisabled( "|" );
	ImGui::SameLine();
	if( tab != NULL )
	{
		ImGui::TextDisabled( "Line %d, column %d", tab->view.cursor.line + 1, CodeView::HasSelection( tab->view ) ? idMath::Abs( tab->view.cursor.col - tab->view.anchor.col ) : tab->view.cursor.col + 1 );
		ImGui::SameLine();
	}
	if( lastCheck.checked )
	{
		if( lastCheck.ok )
		{
			ImGui::TextColored( UI::Good(), ICON_OK "  Compiles" );
		}
		else
		{
			ImGui::TextColored( UI::Bad(), ICON_WARNING "  Line %d: %s", lastCheck.line, lastCheck.error.c_str() );
			if( ImGui::IsItemHovered() )
			{
				ImGui::SetTooltip( "%s, line %d\nClick to go there", lastCheck.file.c_str(), lastCheck.line );
			}
			if( ImGui::IsItemClicked() )
			{
				OpenFile( lastCheck.file, lastCheck.line );
			}
		}
	}
	if( tab != NULL && tab->view.readOnly )
	{
		ImGui::SameLine();
		ImGui::TextDisabled( tab->kind == TAB_RULES ? ICON_LOCK "  Made by saving" : ICON_LOCK "  Read-only below Control" );
	}
	( void )canEdit;
}

void Draw( const char* title, bool* open )
{
	focused = false;
	KeepToLevel();
	if( !ImGui::Begin( title, open ) )
	{
		ImGui::End();
		return;
	}
	if( !document.IsOpen() )
	{
		ImGui::TextDisabled( "Open a level to see its script." );
		ImGui::End();
		return;
	}
	if( tabs.Num() == 0 )
	{
		DrawToolbar( NULL );
		ImGui::Separator();
		ImGui::Spacing();
		if( LevelHasScript() )
		{
			OpenLevel();
		}
		else
		{
			ImGui::TextWrapped( "This level has no script of its own yet. Cards and graphs do most things without one; a script is for what they can't." );
			ImGui::Spacing();
			if( UI::Depth() >= 2 )
			{
				if( ImGui::Button( ICON_PLUS "  Start the level's script" ) )
				{
					OpenLevel();
				}
			}
			else
			{
				ImGui::TextDisabled( "Writing script is at Control." );
			}
		}
		ImGui::End();
		return;
	}

	// depth changes what can be written
	for( int i = 0; i < tabs.Num(); i++ )
	{
		tabs[i]->view.readOnly = tabs[i]->kind == TAB_RULES || UI::Depth() < 2;
	}

	DrawToolbar( Current() );

	if( ImGui::BeginTabBar( "##scripttabs", ImGuiTabBarFlags_AutoSelectNewTabs | ImGuiTabBarFlags_FittingPolicyScroll ) )
	{
		for( int i = 0; i < tabs.Num(); i++ )
		{
			tab_t& tab = *tabs[i];
			idStr label = tab.path;
			label.StripPath();
			const ImGuiTabItemFlags flags = ( tab.view.changed && tab.kind != TAB_RULES ? ImGuiTabItemFlags_UnsavedDocument : 0 ) | ( selectTab == i ? ImGuiTabItemFlags_SetSelected : 0 );
			bool keep = true;
			if( ImGui::BeginTabItem( va( "%s###%s", label.c_str(), tab.path.c_str() ), &keep, flags ) )
			{
				if( selectTab < 0 || selectTab == i )
				{
					current = i;
				}
				ImGui::EndTabItem();
			}
			if( ImGui::IsItemHovered() )
			{
				ImGui::SetTooltip( "%s%s", tab.path.c_str(), tab.fresh ? "\nNot saved yet" : "" );
			}
			if( !keep )
			{
				if( tab.view.changed && tab.kind != TAB_RULES )
				{
					// closing keeps what was written
					SaveTab( tab );
				}
				CloseTab( i );
				i--;
			}
		}
		ImGui::EndTabBar();
	}
	selectTab = -1;

	tab_t* tab = Current();
	if( tab == NULL )
	{
		ImGui::End();
		return;
	}
	if( tab->view.words.Num() == 0 || thingsRevision != document.Revision() )
	{
		FillWords( *tab );
	}
	if( showOutline )
	{
		DrawOutline( *tab, Max( 140.0f, ImGui::GetContentRegionAvail().x * 0.18f ) );
		ImGui::SameLine();
	}
	ImGui::BeginGroup();
	const int revision = tab->view.revision;
	const int linesBefore = tab->view.lines.Num();
	const int editLine = Min( tab->view.cursor.line, tab->view.anchor.line );
	tab->view.breakpoints = UI::Depth() >= 1;
	tab->view.hoverValue = HoverValue;
	const float debugHeight = debug.held ? Max( 160.0f, ImGui::GetContentRegionAvail().y * 0.38f ) : 0.0f;
	CodeView::Draw( tab->view, tab->path, ImVec2( 0, -debugHeight ) );
	if( tab->view.revision != revision && tab->view.lines.Num() != linesBefore )
	{
		MoveBreakpoints( tab->path, editLine, tab->view.lines.Num() - linesBefore );
		ShowMarks();
	}
	if( tab->view.toggleBreak >= 0 )
	{
		ToggleBreakpoint( tab->path, tab->view.toggleBreak + 1 );
		tab->view.toggleBreak = -1;
	}
	if( debug.held )
	{
		DrawDebug();
	}
	ImGui::EndGroup();
	// Ctrl+click or F12 on an #include or a $thing
	if( tab->view.followFile.Length() > 0 )
	{
		const idStr path = tab->view.followFile;
		tab->view.followFile.Clear();
		bool found = false;
		ReadScriptFile( path, found );
		if( found )
		{
			OpenFile( path );
		}
		else
		{
			common->Printf( "script: no %s\n", path.c_str() );
		}
	}
	if( tab->view.followThing.Length() > 0 )
	{
		const idStr name = tab->view.followThing;
		tab->view.followThing.Clear();
		if( selectThing != NULL )
		{
			selectThing( name );
		}
	}
	focused = tab->view.focused;
	if( focused && ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed( ImGuiKey_S, false ) )
	{
		SaveAll();
	}
	ImGui::End();
}

}
}

#endif
