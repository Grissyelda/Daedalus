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

#include "EditorShell.h"
#include "EditorDocument.h"
#include "EditorPrefabs.h"
#include "EditorImport.h"
#include "EditorProblems.h"
#include "EditorRecover.h"
#include "EditorMaterials.h"
#include "EditorSounds.h"
#include "EditorRules.h"
#include "EditorLevels.h"
#include "EditorPdas.h"
#include "EditorCutscene.h"
#include "EditorAnim.h"
#include "EditorGraph.h"
#include "EditorGraphView.h"
#include "EditorScript.h"
#include "EditorGui.h"
#include "EditorGuiCheck.h"
#include "EditorAssets.h"
#include "EditorProfiler.h"

extern idCVar com_showFPS;
extern idCVar editor_budget;
extern idCVar editor_uiScale;
#include "EditorFind.h"
#include "EditorHelp.h"
#include "EditorView.h"
#include "EditorShapes.h"
#include "EditorBrushOps.h"
#include "EditorTheme.h"
#include "framework/GameLibrary.h"

#define ICON_LAYERS_AREAS ICON_OUTLINER	// layers

#include "../../imgui/BFGimgui.h"
#include "../../libs/imgui/imgui_internal.h"	// DockBuilder API
#include "../../libs/imgui/ImGuizmo.h"
#include "renderer/RenderCommon.h"

idCVar editor( "editor", "1", CVAR_SYSTEM | CVAR_BOOL | CVAR_NOCHEAT, "start in the Daedalus editor (0 = run as the game)" );
idCVar editor_startMap( "editor_startMap", "testmaps/test_room", CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_NOCHEAT, "map the editor opens at startup" );
idCVar editor_gridSize( "editor_gridSize", "8", CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_INTEGER | CVAR_NOCHEAT, "editor grid size in units" );
idCVar editor_showWelcome( "editor_showWelcome", "1", CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_BOOL | CVAR_NOCHEAT, "show the Getting started window when the editor opens" );
idCVar editor_snap( "editor_snap", "1", CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_BOOL | CVAR_NOCHEAT, "snap moves to the editor grid" );
idCVar editor_playFrom( "editor_playFrom", "0", CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_INTEGER | CVAR_NOCHEAT, "where Play puts you: 0 = the player start, 1 = where the editor camera is", 0, 1 );

extern idCVar r_materialPath;

namespace DaedalusEditor
{
extern idCVar editor_toolSurfaces;	// EditorView.cpp
extern idCVar editor_triggerSurfaces;	// EditorView.cpp
namespace Sounds
{
extern idCVar editor_soundOgg;	// EditorSounds.cpp
extern idCVar editor_soundOggQuality;
}

/*
===============================================================================

	State

===============================================================================
*/

static bool			commandsRegistered = false;
static bool			layoutBuilt = false;
static bool			requestLayoutReset = false;
static bool			startupDone = false;

static bool			showOutliner = true;
static bool			showInspector = true;
static bool			showContentBrowser = true;
static bool			showProblems = true;
static bool			showAbout = false;
static bool			openNewProjectPopup = false;
static bool			openSaveAsPopup = false;
static bool			openNewMapPopup = false;

static idStrList	mapList;
static bool			mapListDirty = true;
static idStr		selectedLevel;				// in Content > Levels
static int			levelMoveFrom = -1;			// what was asked for while its lists were drawn
static int			levelMoveTo = 0;
static idStr		levelAdd;
static idStr		levelRemove;
static char			levelTitleBuffer[128];
static void			RefreshMapList();

static char			outlinerFilter[64] = "";
static char			materialFilter[64] = "textures/";
static char			entityFilter[64] = "";
static char			newKeyName[64] = "";
static char			newKeyValue[256] = "";
static char			mapNameBuffer[128] = "";
static char			brushMaterialBuffer[256] = "";
static int			brushMaterialFor = -1;

// the active viewport tool
enum gizmoMode_t
{
	GIZMO_MOVE,
	GIZMO_ROTATE,
	GIZMO_RESIZE,
	GIZMO_CLIP,			// cut brushes along a plane through clicked points
	GIZMO_VERTEX,		// drag brush corners
	GIZMO_BRUSH,		// draw new brushes by dragging
	GIZMO_PAINT,		// click surfaces to put the current material on them
	GIZMO_COUNT
};

// the tabs over the tool dock: each shows the tools for one kind of work
enum editMode_t
{
	MODE_BUILD,
	MODE_PAINT,
	MODE_LOGIC,
	MODE_LIGHT,
	MODE_KITS,
	MODE_COUNT
};
static editMode_t	editMode = MODE_BUILD;
static bool			paintPicking = false;		// the next paint click picks a material up instead
static gizmoMode_t	gizmoMode = GIZMO_MOVE;
static bool			gizmoDragging = false;
static unsigned int	dockspaceId = 0;
static idMat4		gizmoStart;			// the handle's matrix when the drag began
static idMat4		gizmoMatrix;		// and now

static ShapeSettings	shapeSettings;

// what new brushes are made of and look like
static int			drawShape = SHAPE_BOX;
static idStr		currentMaterial = "textures/dev/grid_wall";
static float		drawHeight = 128.0f;

// brush tool: drag a footprint, then set the height
enum drawStage_t
{
	DRAW_NONE,
	DRAW_FOOTPRINT,
	DRAW_HEIGHT
};
static drawStage_t	drawStage = DRAW_NONE;
static idVec3		drawStart;
static idVec3		drawEnd;
static float		drawBaseZ = 0.0f;
static float		drawAnchorY = 0.0f;
static float		drawAnchorHeight = 128.0f;
static float		drawUnitsPerPixel = 1.0f;
static idVec2		drawPressPos;

// a shape or thing being dragged out of the tool dock into the view
static int			draggingShape = -1;
static idStr		draggingThing;			// entity class, or "light:<preset>"

// top-down plan view
static bool			planView = false;
static idVec2		planCenter( 0, 0 );
static float		planZoom = 0.5f;		// pixels per unit
static bool			planPanning = false;
static bool			planMoving = false;
static idVec2		planMoveStart;
static idVec2		planLastMouse;

// clip tool
static idList<idVec3>	clipPoints;
static idVec3		clipFirstNormal;
static int			clipKeep = 0;			// 0 both, 1 behind the plane, 2 in front

// corner tool
struct CornerRef
{
	int			entity;
	int			primitive;
	idVec3		position;
	bool		operator==( const CornerRef& other ) const
	{
		return entity == other.entity && primitive == other.primitive && position.Compare( other.position, 0.1f );
	}
};
static idList<CornerRef>	cornerSelection;
static bool			cornerDragging = false;
static idMat4		cornerStart;
static idMat4		cornerMatrix;
struct CornerBrushStart
{
	int			entity;
	int			primitive;
	idMapPrimitive* prim;		// a copy of the brush or curve as the drag started
};
static idList<CornerBrushStart>	cornerStartBrushes;

// Open Project dialog
static bool			openProjectPopup = false;
static idStrList	projectList;
static int			faceRepeats[2] = { 1, 1 };
static idStr		statusMessage;
static int			statusTime = 0;

// New Project dialog
static char			newProjectName[64] = "MyGame";
static int			newProjectLook = -1;		// -1 = not chosen yet, 0 = stylized, 1 = PBR
static idStr		newProjectResult;
static bool			newProjectSucceeded = false;

static void ResizeSelection( const idBounds& bounds, const idVec3& size );
static void PlaceShape( shapeType_t type );
static void TurnSelection( float degrees );
static void FitSelectedFaces();

static void SwitchProject( const char* name );
static void MakePortal();
static void ForgetThumbnails();
static void BakeLighting();
static void LoadPortals( const char* mapName );
static void PlayGame( const char* project, const char* level );
static void CenterPlanOnCamera();
static void BeginCornerMove();
static void MoveCorners( const idVec3& delta );

// titles carry an icon; the part after ### is the window's ID, which stays the same
static const char* WINDOW_OUTLINER			= ICON_OUTLINER "  Outliner###Outliner";
static const char* WINDOW_INSPECTOR			= ICON_INSPECTOR "  Inspector###Inspector";
static const char* WINDOW_CONTENT_BROWSER	= ICON_CONTENT "  Content###Content Browser";
static const char* WINDOW_PROBLEMS			= ICON_PROBLEMS "  Problems###Problems";
static const char* WINDOW_MATERIAL			= ICON_MATERIAL "  Material###Material";
static const char* WINDOW_GAMES			= ICON_PLAY "  Your games###Your games";
static const char* WINDOW_PLAY_LOG			= ICON_MODE_LOGIC "  Play log###Play log";
static const char* WINDOW_PERFORMANCE		= ICON_SPARKLES "  Performance###Performance";
static const char* WINDOW_GRAPH			= ICON_MODE_LOGIC "  Graph###Graph";
static const char* WINDOW_SCRIPT		= ICON_ADVANCED "  Script###Script";
static const char* WINDOW_GUI			= ICON_GRID "  GUI###GUI";
static const char* WINDOW_CUTSCENE		= ICON_EYE "  Cutscene###Cutscene";
static const char* WINDOW_ANIMATION		= ICON_PLAY "  Animation###Animation";

static void OpenGraph( const char* owner );

// pieces (see the Pieces section)
static void SelectHit( const Selection& hit, bool toggle );
static void SyncPiecesOnOpen();
static bool IsEditingPiece();
static int PieceEditingAnchor();
enum pieceEditEnd_t
{
	PIECE_SAVE_ALL,		// into the piece: every copy changes
	PIECE_SAVE_COPY,	// into this copy only, as its own changes
	PIECE_CANCEL
};
static void FinishPieceEdit( pieceEditEnd_t end );
static bool DrawPieceInspector();
static void DrawPartCard();
static void PlacePiece( const char* name, const idVec3& point );
static void PlaceModel( const char* name, const idVec3& point );
static void PlaceSound( const char* name, const idVec3& point );
static bool ImportSound( const char* osPath, bool place, bool atMouse, idMapEntity* forEntity = NULL );
static void DrawModelCard( idMapEntity* ent );
static void DrawContentModels();
static void DrawModelTiles();
static int CountModelTiles();
static void DrawImportDialog();
static void ModelsUpdate();
static void EditorImport_f( const idCmdArgs& args );
static void EditorPracticeFigure_f( const idCmdArgs& args );
static void EditorCharacterChanged_f( const idCmdArgs& args );
static void EditorImportSound_f( const idCmdArgs& args );
static void EditorMakeThing_f( const idCmdArgs& args );
static bool DrawNeedsKey( idMapEntity* ent, const char* label, const char* tip );
static bool MakeBrushThingAt( const idDeclEntityDef* def, const idVec3& point, const idVec3& normal );
static void EditorSoundSetting_f( const idCmdArgs& args );
static void EditorListSounds_f( const idCmdArgs& args );
static void EditorImportSize_f( const idCmdArgs& args );
static void EditorImportTurn_f( const idCmdArgs& args );
static void EditorReimport_f( const idCmdArgs& args );
static void EditorPlaceModel_f( const idCmdArgs& args );
static void EditorListImports_f( const idCmdArgs& args );
static void EditorDropFile_f( const idCmdArgs& args );

// a type made of brushes (doors, movers, triggers...): Daedalus's own defs say editor_brushes,
// DOOM 3's (and Radiant's) say their size is "?" because the brushes give it
static bool IsBrushThing( const idDeclEntityDef* def )
{
	if( def->dict.GetBool( "editor_brushes" ) )
	{
		return true;
	}
	if( idStr::Icmp( def->GetName(), "worldspawn" ) == 0 )
	{
		return false;
	}
	return idStr::Cmp( def->dict.GetString( "editor_mins" ), "?" ) == 0 || idStr::Cmp( def->dict.GetString( "editor_maxs" ), "?" ) == 0;
}
static bool IsFeaturedBrushThing( const idDeclEntityDef* def );
static const idDeclEntityDef* BrushThingMenu( const char* popupId );
static void TileFlow( int index, float tile );

// quiet, wrapped hint text
static void Hint( const char* text )
{
	UI::Hint( text );
}

static void Status( const char* text )
{
	statusMessage = text;
	statusTime = Sys_Milliseconds();
	common->Printf( "Editor: %s\n", text );
}

static float GridSize()
{
	return ( float )idMath::ClampInt( 1, 512, editor_gridSize.GetInteger() );
}

static idVec3 SnapToGrid( const idVec3& v )
{
	if( !editor_snap.GetBool() )
	{
		return v;
	}
	const float g = GridSize();
	return idVec3( idMath::Rint( v.x / g ) * g, idMath::Rint( v.y / g ) * g, idMath::Rint( v.z / g ) * g );
}

/*
===============================================================================

	Play / Stop

===============================================================================
*/

static bool IsPlaying()
{
	if( session == NULL )
	{
		return false;
	}

	const idSession::sessionState_t state = session->GetState();
	return state == idSession::LOADING || state == idSession::INGAME;
}

// Play from the camera: once the level has loaded, the player is moved to where the camera was
static bool			playTeleportPending = false;
static bool			playStarting = false;		// Play was pressed and the level hasn't started loading yet
static idVec3		playTeleportEye;
static idAngles		playTeleportAngles;

/*
===============================================================================

	Build

	Compiling a level (rbdmap) runs as a separate program, so the editor keeps
	working while it does; the menu bar shows how far it has got. Play waits for
	it, and brush changes made while Play is paused rebuild before the game
	carries on. If rbdmap can't be found (or editor_buildInProcess is set) the
	level is compiled inside the editor instead, which freezes it meanwhile.

===============================================================================
*/

enum buildThen_t
{
	BUILD_THEN_NOTHING,
	BUILD_THEN_PLAY,		// start playing it
	BUILD_THEN_RELOAD,		// Play is paused: reload the level around the player
	BUILD_THEN_NEXT			// the game goes on to it: open it here too, and go
};

idCVar editor_buildInProcess( "editor_buildInProcess", "0", CVAR_SYSTEM | CVAR_BOOL | CVAR_ARCHIVE | CVAR_NOCHEAT, "compile levels inside the editor (it freezes meanwhile) instead of with the rbdmap program" );

static void*		buildProcess = NULL;
static idStr		buildMap;
static idStr		buildLogPath;			// OS path of rbdmap's output
static idStr		buildLog;				// all of it, for the log window
static idStr		buildLinePart;			// a line still being written
static int			buildStartTime = 0;
static int			buildStageTime = 0;
static float		buildStageFrom = 0.0f;
static float		buildStageTo = 0.0f;
static idStr		buildStage;
static buildThen_t	buildThen = BUILD_THEN_NOTHING;
static bool			buildHasResult = false;	// a build has finished since the editor started
static bool			buildFailed = false;
static idStr		buildResultMap;
static int			buildSeconds = 0;
static idStrList	buildProblems;			// warnings and errors of the last build
static idList<bool>	buildProblemIsError;	// which of them are errors
static ID_TIME_T	buildMapTime = FILE_NOT_FOUND_TIMESTAMP;	// when the level being built was saved
static bool			showBuildLog = false;
static bool			focusProblems = false;		// bring Problems to the front (a build failed)
static bool			buildLeaked = false;		// the last build found a leak

static void StartLevel( const char* mapName );
static void ReloadAtPlayer();
static int			modelViewRebuild = 0;			// frames left to rebuild the view after models reload
static void GoOnToLevel( const char* mapName );

static bool BuildRunning()
{
	return buildProcess != NULL;
}

// rbdmap sits next to the editor in a package, and in the build tree in a development build
static bool FindCompiler( idStr& path )
{
#ifdef _WIN32
	const char* name = "rbdmap.exe";
	const char* places[] = { "", "tools/compilers/Release/", "../tools/compilers/Release/", "tools/compilers/" };
#else
	const char* name = "rbdmap";
	const char* places[] = { "", "tools/compilers/" };
#endif
	idStr dir = Sys_EXEPath();
	dir.BackSlashesToSlashes();
	dir.StripFilename();
	for( int i = 0; i < sizeof( places ) / sizeof( places[0] ); i++ )
	{
		idStr candidate = va( "%s/%s%s", dir.c_str(), places[i], name );
		FILE* f = fopen( candidate.c_str(), "rb" );
		if( f != NULL )
		{
			fclose( f );
#ifdef _WIN32
			candidate.SlashesToBackSlashes();
#endif
			path = candidate;
			return true;
		}
	}
	return false;
}

// the level has never been compiled, or was saved since
static bool LevelNeedsBuild( const char* mapName )
{
	ID_TIME_T mapTime = FILE_NOT_FOUND_TIMESTAMP;
	ID_TIME_T procTime = FILE_NOT_FOUND_TIMESTAMP;
	fileSystem->ReadFile( va( "maps/%s.map", mapName ), NULL, &mapTime );
	fileSystem->ReadFile( va( "maps/%s.proc", mapName ), NULL, &procTime );
	return procTime == FILE_NOT_FOUND_TIMESTAMP || ( mapTime != FILE_NOT_FOUND_TIMESTAMP && mapTime > procTime );
}

// the level was saved again after the running build read it
static bool LevelNeedsBuildSince()
{
	ID_TIME_T mapTime = FILE_NOT_FOUND_TIMESTAMP;
	fileSystem->ReadFile( va( "maps/%s.map", buildMap.c_str() ), NULL, &mapTime );
	return mapTime != buildMapTime;
}

static void BuildSetStage( const char* label, float from, float to )
{
	buildStage = label;
	buildStageFrom = Max( from, buildStageFrom );
	buildStageTo = Max( to, buildStageFrom );
	buildStageTime = Sys_Milliseconds();
}

// how far the build has got: the stage it's in, creeping on towards the next one
static float BuildProgress()
{
	const float t = ( Sys_Milliseconds() - buildStageTime ) * 0.001f;
	return buildStageFrom + ( buildStageTo - buildStageFrom ) * ( 1.0f - idMath::Exp( -t / 6.0f ) );
}

static void BuildReadLine( const char* line )
{
	struct stage_t
	{
		const char* marker;
		const char* label;
		float		from, to;
	};
	static const stage_t stages[] =
	{
		{ "Initializing File System",	"Starting",					0.02f, 0.05f },
		{ "Initializing Decls",			"Loading materials",		0.05f, 0.12f },
		{ "--- LoadDMapFile ---",		"Reading the level",		0.12f, 0.35f },
		{ "--- FloodEntities ---",		"Checking it's sealed",		0.35f, 0.42f },
		{ "--- FillOutside ---",		"Cutting away the outside",	0.42f, 0.50f },
		{ "--- FloodAreas ---",			"Splitting it into areas",	0.50f, 0.75f },
		{ "----- WriteOutputFile -----", "Writing the level",		0.75f, 0.82f },
		{ "collision map",				"Building collision",		0.82f, 0.92f },
		{ "compiling AAS",				"Building AI navigation",	0.92f, 0.98f },
	};
	for( int i = 0; i < sizeof( stages ) / sizeof( stages[0] ); i++ )
	{
		if( strstr( line, stages[i].marker ) != NULL )
		{
			BuildSetStage( stages[i].label, stages[i].from, stages[i].to );
			break;
		}
	}

	const bool warning = idStr::Cmpn( line, "WARNING: ", 9 ) == 0;
	const bool error = idStr::Cmpn( line, "ERROR: ", 7 ) == 0 || idStr::Cmpn( line, "FATAL ERROR: ", 13 ) == 0;
	if( !warning && !error )
	{
		return;
	}
	idStr text = strchr( line, ':' ) + 1;
	text.StripLeading( ' ' );
	text.StripTrailingWhitespace();
	if( strstr( line, "Couldn't load image" ) != NULL )
	{
		return;		// rbdmap has no renderer; images are the game's business
	}
	if( strstr( line, "leaked" ) != NULL )
	{
		buildLeaked = true;
		text = "The level leaks: there's a gap somewhere between the inside and the void outside, so it can't be built.";
	}
	buildProblems.Append( text );
	buildProblemIsError.Append( error || strstr( line, "leaked" ) != NULL );
}

// pick up what rbdmap has printed since last time
static void BuildReadLog()
{
	char data[4096];
	int got;
	while( buildProcess != NULL && ( got = Sys_ProcessReadOutput( buildProcess, data, sizeof( data ) - 1 ) ) > 0 )
	{
		data[got] = '\0';
		if( buildLog.Length() < 512 * 1024 )
		{
			buildLog += data;
		}
		buildLinePart += data;
		int start = 0;
		for( int i = 0; i < buildLinePart.Length(); i++ )
		{
			if( buildLinePart[i] == '\n' )
			{
				idStr line = buildLinePart.Mid( start, i - start );
				line.StripTrailing( '\r' );
				BuildReadLine( line.c_str() );
				start = i + 1;
			}
		}
		buildLinePart = buildLinePart.Right( buildLinePart.Length() - start );
	}
}

static void CancelBuild()
{
	if( buildProcess != NULL )
	{
		Sys_ProcessKill( buildProcess );
		Sys_ProcessFree( buildProcess );
		buildProcess = NULL;
		common->Printf( "Editor: build of %s cancelled\n", buildMap.c_str() );
	}
	if( buildThen == BUILD_THEN_PLAY )
	{
		playStarting = false;
	}
	buildThen = BUILD_THEN_NOTHING;
}

// compile a level in the background; 'then' says what happens once it has built
static void StartBuild( const char* mapName, buildThen_t then )
{
	if( BuildRunning() )
	{
		if( buildMap.Icmp( mapName ) == 0 && !LevelNeedsBuildSince() )
		{
			buildThen = then;	// already on it
			return;
		}
		CancelBuild();
	}

	buildMap = mapName;
	buildThen = then;
	buildProblems.Clear();
	buildProblemIsError.Clear();
	buildLeaked = false;
	view.leakPath.Clear();
	buildLog.Clear();
	buildLinePart.Clear();
	buildStage = "Starting";
	buildStageFrom = buildStageTo = 0.0f;
	BuildSetStage( "Starting", 0.0f, 0.05f );
	buildStartTime = Sys_Milliseconds();
	fileSystem->ReadFile( va( "maps/%s.map", mapName ), NULL, &buildMapTime );

	idStr compiler;
	if( editor_buildInProcess.GetBool() || !FindCompiler( compiler ) )
	{
		// the old way: dmap runs inside the editor, which waits for it
		common->Printf( "Editor: compiling %s inside the editor\n", mapName );
		// going on to it happens at once, so then it has to be built by now
		cmdSystem->BufferCommandText( then == BUILD_THEN_NEXT ? CMD_EXEC_NOW : CMD_EXEC_APPEND, va( "dmap %s\n", mapName ) );
		buildThen = BUILD_THEN_NOTHING;
		if( then == BUILD_THEN_PLAY )
		{
			StartLevel( mapName );
		}
		else if( then == BUILD_THEN_RELOAD )
		{
			ReloadAtPlayer();
		}
		else if( then == BUILD_THEN_NEXT )
		{
			GoOnToLevel( mapName );
		}
		return;
	}

	// the log goes next to the project's saved files
	idStr logName = mapName;
	logName.Replace( "/", "_" );
	logName = va( "build/%s.log", logName.c_str() );
	fileSystem->WriteFile( logName.c_str(), "", 0, "fs_savepath" );	// creates the folder
	buildLogPath = fileSystem->RelativePathToOSPath( logName.c_str(), "fs_savepath" );

	idStrList args;
	args.Append( "-nogui" );
	const char* cvars[] = { "fs_basepath", "fs_savepath", "fs_game", "fs_game_base" };
	for( int i = 0; i < sizeof( cvars ) / sizeof( cvars[0] ); i++ )
	{
		const char* value = cvarSystem->GetCVarString( cvars[i] );
		if( value != NULL && value[0] != '\0' )
		{
			args.Append( "+set" );
			args.Append( cvars[i] );
			args.Append( value );
		}
	}
	args.Append( mapName );
	idList<const char*> argv;
	for( int i = 0; i < args.Num(); i++ )
	{
		argv.Append( args[i].c_str() );
	}

	common->Printf( "Editor: building %s with %s\n", mapName, compiler.c_str() );
	buildProcess = Sys_ProcessStart( compiler.c_str(), argv.Ptr(), argv.Num(), cvarSystem->GetCVarString( "fs_basepath" ), buildLogPath.c_str() );
	if( buildProcess == NULL )
	{
		// couldn't start it: fall back to building inside the editor
		editor_buildInProcess.SetBool( true );
		StartBuild( mapName, then );
		editor_buildInProcess.SetBool( false );
	}
}

// the play log ("why did that happen?"): each rule that went off and each thing set off while
// playing from the editor, read from the game (g_playLog) and kept after Play stops
struct playLogLine_t
{
	float		seconds = 0.0f;		// since the level began
	idStr		who;				// the thing it's about; "" for a line of the editor's own
	idStr		what;
	int			arrived = 0;		// Sys_Milliseconds when it came in
};
static idList<playLogLine_t> playLog;
static int		playLogRead = 0;		// how many lines of the game's log have been read
static int		playNodeRead = 0;		// and of the graph nodes that went off
static bool		playLogNew = false;		// lines came in this Play session
static bool		showPlayLog = false;
static bool		focusPlayLog = false;
idCVar editor_playLogFeed( "editor_playLogFeed", "1", CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_BOOL | CVAR_NOCHEAT, "while playing from the editor, show the play log's latest lines at the bottom left" );

static bool		showPerformance = false;
static bool		showGraph = false;
static bool		showScriptPanel = false;
static bool		showGuiPanel = false;
static bool		showCutscene = false;
static bool		showAnimation = false;
static void		OpenScriptPanel( const char* path, int line );
static void		EditorGuiPanel_f( const idCmdArgs& args );
static bool		focusPerformance = false;
static idStr	heavyLevel;				// the level the Performance panel's heavy places are in

static void PlayLogStart()
{
	playLog.Clear();
	playLogRead = 0;
	playNodeRead = 0;
	playLogNew = false;
	cvarSystem->SetCVarBool( "g_playLog", true );
}

static void StartLevel( const char* mapName )
{
	// a held F5 repeats: start loading once
	static int lastStart = -100000;
	if( Sys_Milliseconds() - lastStart < 3000 && !IsPlaying() )
	{
		return;
	}
	lastStart = Sys_Milliseconds();
	common->Printf( "Editor: playing %s (Esc pauses to edit, F10 stops)\n", mapName );
	PlayLogStart();
	Profiler::StartPlay();
	heavyLevel = mapName;
	cmdSystem->BufferCommandText( CMD_EXEC_APPEND, va( "map %s\n", mapName ) );
}

// Problems (defined near the end, after everything they use)
static void			RefreshProblems( bool force );
static int			EntityProblemSeverity( int entity );			// worst warning or error, -1 for none
static int			WorldProblemSeverity( int primitive );
static void			RowTypeProblem( const char* label, const char* text, int severity, int entity, int primitive = -1 );
static int			LevelErrorCount();								// errors Play would run into
static void			RequestPlayWithErrors( bool fromCamera );
static void			DrawSelectionProblems();
static void			DrawProblemMarkers( const ImGuiDockNode* central );
static void			DrawLiveBanner( const ImGuiDockNode* central );
static void			DrawLiveSelection();
static bool			playWithErrors = false;		// Play anyway: skip the question once
static void			RegisterProblemCommands();
// Materials (defined near the end)
static bool			showMaterialPanel = false;
static bool			showGames = false;
static bool			gamesFocus = false;
static void			OpenMaterialPanel( const char* declName );
static void			RequestNewMaterial();
static bool			DrawMaterialThumb( const char* declName, float size, bool selected = false );
static void			MaterialsUpdate();
static void			MaterialFilesRestored();
static void			RegisterMaterialCommands();
static void			RegisterGameCommands();
static void			OpenGames();
static bool			MaterialListed( const char* declName );

// build the level when it needs it, then play it
static void Play( const char* mapName )
{
	if( mapName == NULL || mapName[0] == '\0' )
	{
		common->Warning( "Play: no map open" );
		return;
	}
	if( LevelNeedsBuild( mapName ) || ( BuildRunning() && buildMap.Icmp( mapName ) == 0 ) )
	{
		StartBuild( mapName, BUILD_THEN_PLAY );
		return;
	}
	StartLevel( mapName );
}


static void PlayDocument( bool fromCamera );

// Play the open level, from where editor_playFrom says (Shift flips it for one go)
static void PlayDocument()
{
	bool fromCamera = editor_playFrom.GetInteger() == 1;
	if( ImGui::GetIO().KeyShift )
	{
		fromCamera = !fromCamera;
	}
	PlayDocument( fromCamera );
}

// Play the open level: save it first so the game sees exactly what's in the editor
static void PlayDocument( bool fromCamera )
{
	if( !playWithErrors && document.IsOpen() && !IsPlaying() && LevelErrorCount() > 0 )
	{
		RequestPlayWithErrors( fromCamera );
		return;
	}
	playWithErrors = false;
	playTeleportPending = fromCamera;
	playStarting = true;
	playTeleportEye = view.camera.origin;
	playTeleportAngles = idAngles( view.camera.pitch, view.camera.yaw, 0.0f );
	if( !document.IsOpen() )
	{
		return;
	}
	if( IsEditingPiece() )
	{
		FinishPieceEdit( PIECE_SAVE_ALL );	// play what's there, piece included
	}
	Help::Event( "play.start" );
	if( document.IsDirty() && !document.Save() )
	{
		Status( "Couldn't save the level, so it can't be played" );
		return;
	}
	mapListDirty = true;
	Play( document.Name() );
}

// File > Build: save and compile the open level, without playing it
static void BuildDocument()
{
	if( !document.IsOpen() )
	{
		return;
	}
	if( document.IsDirty() && !document.Save() )
	{
		Status( "Couldn't save the level, so it can't be built" );
		return;
	}
	mapListDirty = true;
	StartBuild( document.Name(), ( BuildRunning() && buildThen != BUILD_THEN_NOTHING ) ? buildThen : BUILD_THEN_NOTHING );
}

static void Stop()
{
	if( IsPlaying() )
	{
		Help::Event( "play.stop" );
	}
	if( buildThen == BUILD_THEN_RELOAD )
	{
		buildThen = BUILD_THEN_NOTHING;		// the build carries on; nothing to reload into
	}
	if( IsPlaying() )
	{
		cmdSystem->BufferCommandText( CMD_EXEC_APPEND, "disconnect\n" );
	}
	Script::DebugStopped();
}

/*
===============================================================================

	Live edits

	Esc during Play pauses the game and brings the editor back; the game stays
	loaded underneath. Edits made then go straight into the running game:
	lights change in place, other things are respawned with their new settings,
	things added or removed appear or go. Brush geometry is compiled into the
	level, so changes to it wait for a rebuild (see the Build section).

	The game side of a level is the map as it was when Play started (the editor
	saves it first); after every change the document is compared with that.

===============================================================================
*/

static bool			playPaused = false;
idCVar editor_debugLive( "editor_debugLive", "0", CVAR_SYSTEM | CVAR_BOOL | CVAR_NOCHEAT, "print what live edits do to the running game" );

static void LiveLog( const char* what, const char* name )
{
	if( editor_debugLive.GetBool() )
	{
		common->Printf( "Live: %s %s\n", what, name );
	}
}

struct liveEntity_t
{
	idStr			name;
	idDict			args;
	unsigned int	geometryHash;		// 0 = no brushes or patches
};
static idList<liveEntity_t>	liveBase;
static idStr		liveWorldKeys;
static int			liveRevision = -1;
static bool			liveGeometryChanged = false;		// brushes changed since Play started: a rebuild is needed
static bool			liveSessionActive = false;

// what each change made while paused did: shown over the view and in the Inspector, summed up on resume
enum liveTag_t
{
	LIVE_IN_GAME,			// already in the running game
	LIVE_NEXT_PLAY,			// saved, but only matters when Play starts again (the player start)
	LIVE_REBUILD			// brushes or level settings: the level is rebuilt and reloaded on resume
};
struct liveChange_t
{
	idStr			name;
	idStr			what;
	liveTag_t		tag;
};
static idList<liveChange_t>	liveChanges;
static bool			liveChangesOpen = false;
static idStr		whenPlayingCommand;		// editorWhenPlaying: run once the game is up

static const char* LiveTagLabel( liveTag_t tag )
{
	switch( tag )
	{
		case LIVE_IN_GAME:
			return "In the game";
		case LIVE_NEXT_PLAY:
			return "Next time you play";
		default:
			return "Rebuilds when you resume";
	}
}

static const char* LiveTagCode( liveTag_t tag )
{
	return tag == LIVE_IN_GAME ? "in_game" : ( tag == LIVE_NEXT_PLAY ? "next_play" : "rebuild" );
}

static const char* LiveTagIcon( liveTag_t tag )
{
	return tag == LIVE_IN_GAME ? ICON_OK : ( tag == LIVE_NEXT_PLAY ? ICON_PLAYER : ICON_BUILD );
}

static ImVec4 LiveTagColor( liveTag_t tag )
{
	return tag == LIVE_IN_GAME ? UI::Good() : ( tag == LIVE_NEXT_PLAY ? UI::Accent() : UI::Warn() );
}

// one thing's latest change; a rebuild, once needed, stays needed
static void LiveNote( const char* name, const char* what, liveTag_t tag )
{
	for( int i = 0; i < liveChanges.Num(); i++ )
	{
		if( liveChanges[i].name.Cmp( name ) == 0 )
		{
			liveChanges[i].what = what;
			liveChanges[i].tag = ( liveTag_t )Max( ( int )liveChanges[i].tag, ( int )tag );
			return;
		}
	}
	liveChange_t& change = liveChanges.Alloc();
	change.name = name;
	change.what = what;
	change.tag = tag;
}

static const liveChange_t* FindLiveChange( const char* name )
{
	for( int i = 0; i < liveChanges.Num(); i++ )
	{
		if( liveChanges[i].name.Cmp( name ) == 0 )
		{
			return &liveChanges[i];
		}
	}
	return NULL;
}

static void LiveCounts( int& inGame, int& nextPlay, int& rebuild )
{
	inGame = nextPlay = rebuild = 0;
	for( int i = 0; i < liveChanges.Num(); i++ )
	{
		( liveChanges[i].tag == LIVE_IN_GAME ? inGame : ( liveChanges[i].tag == LIVE_NEXT_PLAY ? nextPlay : rebuild ) )++;
	}
}

static bool IsPlayerStart( const idDict& args )
{
	return idStr::Icmp( args.GetString( "classname" ), "info_player_start" ) == 0;
}

static unsigned int GeometryHash( const idMapEntity* ent )
{
	unsigned int hash = 0;
	for( int p = 0; p < ent->GetNumPrimitives(); p++ )
	{
		const idMapPrimitive* prim = ent->GetPrimitive( p );
		hash = hash * 31 + 7;
		if( prim->GetType() == idMapPrimitive::TYPE_BRUSH )
		{
			const idMapBrush* brush = static_cast<const idMapBrush*>( prim );
			for( int i = 0; i < brush->GetNumSides(); i++ )
			{
				const idMapBrushSide* side = brush->GetSide( i );
				const idPlane& plane = side->GetPlane();
				for( int k = 0; k < 4; k++ )
				{
					hash = hash * 31 + ( unsigned int )idMath::Ftoi( plane[k] * 64.0f );
				}
				idVec3 texMat[2];
				const_cast<idMapBrushSide*>( side )->GetTextureMatrix( texMat[0], texMat[1] );
				for( int k = 0; k < 2; k++ )
				{
					for( int j = 0; j < 3; j++ )
					{
						hash = hash * 31 + ( unsigned int )idMath::Ftoi( texMat[k][j] * 4096.0f );
					}
				}
				hash = hash * 31 + ( unsigned int )idStr::Hash( side->GetMaterial() );
			}
		}
		else
		{
			const idMapPatch* patch = static_cast<const idMapPatch*>( prim );
			for( int i = 0; i < patch->GetNumVertices(); i++ )
			{
				const idVec3& v = ( *patch )[i].xyz;
				hash = hash * 31 + ( unsigned int )idMath::Ftoi( v.x * 16.0f + v.y * 32.0f + v.z * 64.0f );
			}
			hash = hash * 31 + ( unsigned int )idStr::Hash( patch->GetMaterial() );
		}
	}
	return ent->GetNumPrimitives() > 0 ? ( hash | 1u ) : 0u;
}

static idStr DictText( const idDict& dict )
{
	idStr text;
	for( int i = 0; i < dict.GetNumKeyVals(); i++ )
	{
		const idKeyValue* kv = dict.GetKeyVal( i );
		text += kv->GetKey() + "\x1f" + kv->GetValue() + "\x1e";
	}
	return text;
}

// the game's copy of the level: the document as it was when Play started
static void LiveCaptureBase()
{
	liveBase.Clear();
	liveWorldKeys.Clear();
	liveGeometryChanged = false;
	liveChanges.Clear();
	const idMapFile* map = document.Map();
	if( map == NULL )
	{
		return;
	}
	for( int i = 0; i < map->GetNumEntities(); i++ )
	{
		const idMapEntity* ent = map->GetEntity( i );
		if( i > 0 && IsPrefabAnchor( ent ) )
		{
			continue;	// editor-only: the game never spawns piece anchors
		}
		if( i == 0 )
		{
			liveWorldKeys = DictText( ent->epairs );
		}
		liveEntity_t& live = liveBase.Alloc();
		live.name = i == 0 ? "worldspawn" : ent->epairs.GetString( "name" );
		live.args = ent->epairs;
		live.geometryHash = GeometryHash( ent );
	}
	liveRevision = document.Revision();
}

static int FindLive( const char* name )
{
	for( int i = 0; i < liveBase.Num(); i++ )
	{
		if( liveBase[i].name.Icmp( name ) == 0 )
		{
			return i;
		}
	}
	return -1;
}

// a game entity made again from the editor's settings
static bool LiveRespawn( const char* name, const idDict& args )
{
	idEntity* old = gameEdit->FindEntity( name );
	if( old != NULL )
	{
		gameEdit->EntityDelete( old );
	}
	idEntity* spawned = NULL;
	gameEdit->SpawnEntityDef( args, &spawned );
	LiveLog( spawned != NULL ? "respawned" : "couldn't respawn", name );
	return spawned != NULL;
}

static void LiveUpdateLight( const char* name, const idDict& oldArgs, const idDict& args )
{
	idEntity* ent = gameEdit->FindEntity( name );
	if( ent == NULL )
	{
		LiveRespawn( name, args );
		return;
	}
	// keys that went away are passed as empty, which removes them
	idDict change = args;
	for( int i = 0; i < oldArgs.GetNumKeyVals(); i++ )
	{
		if( args.FindKey( oldArgs.GetKeyVal( i )->GetKey() ) == NULL )
		{
			change.Set( oldArgs.GetKeyVal( i )->GetKey(), "" );
		}
	}
	gameEdit->EntityChangeSpawnArgs( ent, &change );
	gameEdit->EntityUpdateChangeableSpawnArgs( ent, NULL );
	gameEdit->EntityUpdateVisuals( ent );
	if( editor_debugLive.GetBool() )
	{
		idVec3 origin;
		gameEdit->EntityGetOrigin( ent, origin );
		common->Printf( "Live: updated light %s, now at %s\n", name, origin.ToString( 0 ) );
	}
}

// called every frame while paused: pass on what changed since last time
static void LiveSync()
{
	const idMapFile* map = document.Map();
	if( map == NULL || document.Revision() == liveRevision || gameEdit == NULL || game == NULL || !game->IsInGame() )
	{
		return;
	}
	liveRevision = document.Revision();

	idList<bool> seen;
	seen.AssureSize( liveBase.Num(), false );

	for( int i = 0; i < map->GetNumEntities(); i++ )
	{
		const idMapEntity* ent = map->GetEntity( i );
		if( i > 0 && IsPrefabAnchor( ent ) )
		{
			continue;
		}
		const idStr name = i == 0 ? idStr( "worldspawn" ) : idStr( ent->epairs.GetString( "name" ) );
		const unsigned int geometry = GeometryHash( ent );
		const int index = FindLive( name );

		if( index < 0 )
		{
			// new: point things appear at once; brush things need the rebuild
			liveEntity_t& live = liveBase.Alloc();
			seen.Append( true );
			live.name = name;
			live.args = ent->epairs;
			live.geometryHash = geometry;
			if( geometry != 0 )
			{
				liveGeometryChanged = true;
				LiveLog( "new brushes (rebuild needed):", name );
				LiveNote( name, "added (made of brushes)", LIVE_REBUILD );
			}
			else
			{
				idEntity* spawned = NULL;
				gameEdit->SpawnEntityDef( ent->epairs, &spawned );
				LiveLog( "spawned", name );
				if( spawned == NULL )
				{
					// it couldn't be made in the running game: the reload will have it
					liveGeometryChanged = true;
					LiveNote( name, "added, but the running game couldn't make it", LIVE_REBUILD );
				}
				else
				{
					LiveNote( name, "added", IsPlayerStart( ent->epairs ) ? LIVE_NEXT_PLAY : LIVE_IN_GAME );
				}
			}
			continue;
		}

		seen[index] = true;
		liveEntity_t& live = liveBase[index];
		const bool argsChanged = DictText( live.args ) != DictText( ent->epairs );
		if( geometry != live.geometryHash )
		{
			liveGeometryChanged = true;
			LiveLog( "brushes changed (rebuild needed):", name );
			LiveNote( name, i == 0 ? "the level's brushes changed" : "its brushes changed", LIVE_REBUILD );
		}
		else if( argsChanged )
		{
			if( i == 0 )
			{
				// level settings are read when the level loads
				liveGeometryChanged = true;
				LiveNote( name, "level settings changed", LIVE_REBUILD );
			}
			else if( idStr::Icmp( ent->epairs.GetString( "classname" ), "light" ) == 0 && idStr::Icmp( live.args.GetString( "classname" ), "light" ) == 0 )
			{
				LiveUpdateLight( name, live.args, ent->epairs );
				LiveNote( name, "light changed", LIVE_IN_GAME );
			}
			else if( LiveRespawn( name, ent->epairs ) )
			{
				LiveNote( name, IsPlayerStart( ent->epairs ) ? "moved or changed; you start there next time" : "made again with its new settings",
						  IsPlayerStart( ent->epairs ) ? LIVE_NEXT_PLAY : LIVE_IN_GAME );
			}
			else
			{
				liveGeometryChanged = true;
				LiveNote( name, "changed, but the running game couldn't remake it", LIVE_REBUILD );
			}
		}
		live.args = ent->epairs;
		live.geometryHash = geometry;
	}

	// gone from the level: gone from the game
	for( int i = liveBase.Num() - 1; i >= 0; i-- )
	{
		if( seen[i] )
		{
			continue;
		}
		if( liveBase[i].geometryHash != 0 )
		{
			liveGeometryChanged = true;
		}
		LiveNote( liveBase[i].name, "removed", liveBase[i].geometryHash != 0 ? LIVE_REBUILD : ( IsPlayerStart( liveBase[i].args ) ? LIVE_NEXT_PLAY : LIVE_IN_GAME ) );
		idEntity* ent = gameEdit->FindEntity( liveBase[i].name );
		if( ent != NULL )
		{
			gameEdit->EntityDelete( ent );
		}
		LiveLog( "removed", liveBase[i].name );
		liveBase.RemoveIndex( i );
	}
}

static void PausePlay()
{
	if( !IsPlaying() || playPaused || game == NULL || !game->IsInGame() )
	{
		return;
	}
	playPaused = true;
	Help::Event( "play.pause" );

	// the editor camera takes over where the player was looking
	if( gameEdit->PlayerIsValid() )
	{
		idVec3 eye;
		idAngles angles;
		gameEdit->PlayerGetEyePosition( eye );
		gameEdit->PlayerGetViewAngles( angles );
		view.camera.origin = eye;
		view.camera.yaw = angles.yaw;
		view.camera.pitch = idMath::ClampFloat( -89.0f, 89.0f, angles.pitch );
	}
	Status( "Paused. Edit away: changes go into the game. Play resumes, Stop ends." );
}

// the game wants the keyboard: take it back from any panel window
static void FocusGame()
{
	if( Sys_MainWindowHandle() != NULL )
	{
		Sys_ExtraWindowFocus( Sys_MainWindowHandle() );
	}
}

static bool			playReloading = false;		// the level is being reloaded around the player
static int			playReloadTime = 0;

// brushes changed while paused: load the rebuilt level and put the player back where they were
static void ReloadAtPlayer()
{
	if( !IsPlaying() || !document.IsOpen() )
	{
		return;
	}
	if( gameEdit->PlayerIsValid() )
	{
		gameEdit->PlayerGetEyePosition( playTeleportEye );
		gameEdit->PlayerGetViewAngles( playTeleportAngles );
		playTeleportAngles.roll = 0.0f;
		playTeleportPending = true;
	}
	playStarting = true;
	playPaused = false;
	playReloading = true;
	playReloadTime = Sys_Milliseconds();
	liveSessionActive = false;		// the reloaded level is the new base
	liveGeometryChanged = false;
	view.ClearOutlines();
	FocusGame();
	common->Printf( "Editor: reloading %s around the player\n", document.Name() );
	cmdSystem->BufferCommandText( CMD_EXEC_APPEND, va( "map %s\n", document.Name() ) );
}

// on resume: one line about what the changes made while paused did
static void LiveSummary()
{
	int inGame, nextPlay, rebuild;
	LiveCounts( inGame, nextPlay, rebuild );
	common->Printf( "Editor: resumed: %d in the game, %d next time you play, %d rebuilt\n", inGame, nextPlay, rebuild );
	if( liveChanges.Num() == 0 )
	{
		return;
	}
	idStr text;
	if( rebuild > 0 )
	{
		text = va( "Rebuilding for %d change%s", rebuild, rebuild == 1 ? "" : "s" );
		if( inGame > 0 )
		{
			text += va( "; %d already in the game", inGame );
		}
		text += ". The game carries on when it's done.";
	}
	else
	{
		text = va( "Resumed with %d change%s in the game", inGame, inGame == 1 ? "" : "s" );
		if( nextPlay > 0 )
		{
			text += va( "; %d take%s effect next time you play", nextPlay, nextPlay == 1 ? "s" : "" );
		}
		text += ".";
	}
	Status( text );
}

static void ResumePlay()
{
	if( !playPaused )
	{
		return;
	}
	if( BuildRunning() && buildThen == BUILD_THEN_RELOAD )
	{
		return;		// already rebuilding; the game carries on when it's done
	}
	LiveSync();
	LiveSummary();
	if( liveGeometryChanged )
	{
		// brushes are compiled into the level: rebuild it, then reload around the player
		if( document.IsDirty() && !document.Save() )
		{
			Status( "Couldn't save the level, so the brush changes can't be built" );
			return;
		}
		mapListDirty = true;
		if( LevelNeedsBuild( document.Name() ) )
		{
			StartBuild( document.Name(), BUILD_THEN_RELOAD );
		}
		else
		{
			ReloadAtPlayer();
		}
		return;
	}
	Script::DebugPlayResumed();		// a script stopped at a breakpoint carries on
	Gui::DebugResumed();
	playPaused = false;
	liveChanges.Clear();		// they're in the game now
	liveChangesOpen = false;
	view.ClearOutlines();
	FocusGame();
	Help::Event( "play.resume" );
}

// a background build has finished (or is still going): deal with it
static void BuildUpdate()
{
	if( buildProcess == NULL )
	{
		return;
	}
	BuildReadLog();
	int exitCode = 0;
	if( !Sys_ProcessFinished( buildProcess, exitCode ) )
	{
		return;
	}
	BuildReadLog();
	if( buildLinePart.Length() > 0 )
	{
		BuildReadLine( buildLinePart.c_str() );
		buildLinePart.Clear();
	}
	Sys_ProcessFree( buildProcess );
	buildProcess = NULL;

	buildHasResult = true;
	buildFailed = exitCode != 0;
	if( !buildFailed )
	{
		// it can stop early without saying it failed: make sure it wrote the level
		ID_TIME_T procTime = FILE_NOT_FOUND_TIMESTAMP;
		fileSystem->ReadFile( va( "maps/%s.proc", buildMap.c_str() ), NULL, &procTime );
		if( procTime == FILE_NOT_FOUND_TIMESTAMP || ( buildMapTime != FILE_NOT_FOUND_TIMESTAMP && procTime < buildMapTime ) )
		{
			buildFailed = true;
			if( buildProblems.Num() == 0 )
			{
				buildProblems.Append( "The level compiler finished without writing the level. The build log may say why." );
				buildProblemIsError.Append( true );
			}
		}
	}
	buildResultMap = buildMap;
	buildSeconds = ( Sys_Milliseconds() - buildStartTime + 500 ) / 1000;
	if( buildFailed && buildProblems.Num() == 0 )
	{
		buildProblems.Append( va( "rbdmap stopped with exit code %d before it finished.", exitCode ) );
		buildProblemIsError.Append( true );
	}
	common->Printf( "Editor: build of %s %s in %d s\n", buildMap.c_str(), buildFailed ? "FAILED" : "finished", buildSeconds );

	const buildThen_t then = buildThen;
	buildThen = BUILD_THEN_NOTHING;
	Help::Event( buildLeaked ? "build.leak" : buildFailed ? "build.failed" : "build.done" );
	if( !buildFailed )
	{
		LoadPortals( buildResultMap );
	}
	if( buildFailed )
	{
		if( then == BUILD_THEN_PLAY )
		{
			playStarting = false;
		}
		showProblems = true;
		focusProblems = true;
		Status( "The level didn't build. Problems says why." );
		return;
	}

	if( then == BUILD_THEN_PLAY )
	{
		if( !IsPlaying() && document.IsOpen() && buildMap.Icmp( document.Name() ) == 0 )
		{
			if( LevelNeedsBuildSince() )
			{
				StartBuild( buildMap, BUILD_THEN_PLAY );	// saved again while it was building
			}
			else
			{
				StartLevel( buildMap );
			}
		}
		else
		{
			playStarting = false;
		}
	}
	else if( then == BUILD_THEN_RELOAD )
	{
		if( IsPlaying() && playPaused && document.IsOpen() && buildMap.Icmp( document.Name() ) == 0 )
		{
			ReloadAtPlayer();
		}
	}
	else if( then == BUILD_THEN_NEXT )
	{
		if( IsPlaying() )
		{
			GoOnToLevel( buildMap );
		}
	}
	else
	{
		Status( buildProblems.Num() > 0 ? "Built, with warnings (see Problems)" : va( "Built in %d s", buildSeconds ) );
	}
}

static void EditorPause_f( const idCmdArgs& args )
{
	PausePlay();
}

static void EditorResume_f( const idCmdArgs& args )
{
	ResumePlay();
}

static void OpenMap( const char* mapName )
{
	if( IsEditingPiece() )
	{
		FinishPieceEdit( PIECE_SAVE_ALL );	// keep what was being done to the piece
	}
	if( document.IsDirty() && document.IsOpen() )
	{
		// never lose work silently: save what's open before switching
		document.Save();
	}
	if( document.Load( mapName ) )
	{
		Problems::ForgetFiles();	// look for the level's pictures and models afresh
		Cutscene::Leave();
		Anims::Stop();
		view.leakPath.Clear();
		const idMapFile* map = document.Map();
		for( int i = 0; i < map->GetNumEntities(); i++ )
		{
			if( idStr::Icmp( map->GetEntity( i )->epairs.GetString( "classname" ), "info_player_start" ) == 0 )
			{
				view.camera.origin = map->GetEntity( i )->epairs.GetVector( "origin" ) + idVec3( 0, 0, 64 );
				view.camera.yaw = map->GetEntity( i )->epairs.GetFloat( "angle" );
				view.camera.pitch = 0.0f;
				break;
			}
		}
		if( idStr::Icmpn( mapName, PREFAB_FOLDER "/", idStr::Length( PREFAB_FOLDER ) + 1 ) == 0 )
		{
			// a piece on its own: look at its origin, where copies are placed from
			view.camera.origin.Set( -224.0f, -224.0f, 176.0f );
			view.camera.yaw = 45.0f;
			view.camera.pitch = 25.0f;
		}
		SyncPiecesOnOpen();
		Status( va( "Opened %s", mapName ) );
	}
	else
	{
		Status( va( "Couldn't open %s", mapName ) );
	}
}

/*
	Playing on to the next level

	When the level being played sends the player to another one, the editor opens that one
	too, so Pause, live edits and Problems are about the level on screen. One that hasn't been
	built is built first, with the game paused.
*/

static void GoOnToLevel( const char* mapName )
{
	const idStr name = mapName;		// may be the build's own copy, which opening changes
	OpenMap( name );
	if( !document.IsOpen() || name.Icmp( document.Name() ) != 0 )
	{
		return;
	}
	common->Printf( "Editor: playing on to %s\n", name.c_str() );
	playStarting = true;
	playPaused = false;
	playReloading = true;
	playReloadTime = Sys_Milliseconds();
	playTeleportPending = false;
	liveSessionActive = false;
	liveGeometryChanged = false;
	liveChanges.Clear();
	heavyLevel = name;
	Profiler::StartPlay();
	view.ClearOutlines();
	FocusGame();
	Help::Event( "play.next" );
	cmdSystem->BufferCommandText( CMD_EXEC_INSERT, va( "moveToMap %s\n", name.c_str() ) );
}

// "editorNextLevel <level>": what GoingToLevel asks for, between frames
static void EditorNextLevel_f( const idCmdArgs& args )
{
	if( args.Argc() != 2 || !IsPlaying() )
	{
		common->Printf( "usage: editorNextLevel <level>, while playing\n" );
		return;
	}
	const idStr name = args.Argv( 1 );
	if( !Levels::Exists( name ) )
	{
		PausePlay();
		common->Printf( "Editor: the game goes on to %s, which isn't there\n", name.c_str() );
		Status( va( "The game goes on to the level %s, which isn't there. Paused here instead.", name.c_str() ) );
		return;
	}
	if( LevelNeedsBuild( name ) )
	{
		PausePlay();
		StartBuild( name, BUILD_THEN_NEXT );
		Status( va( "Building %s, the next level. The game goes on when it's done.", Levels::Name( name ).c_str() ) );
		return;
	}
	GoOnToLevel( name );
}

bool GoingToLevel( const char* map )
{
	// only the level that's open and played from here; anything else is the game's own business
	if( !IsEditorMode() || !document.IsOpen() || heavyLevel.Icmp( document.Name() ) != 0 || IsEditingPiece() )
	{
		return false;
	}
	idStr name = map;
	name.BackSlashesToSlashes();
	name.StripLeadingOnce( "maps/" );
	name.StripFileExtension();
	cmdSystem->BufferCommandText( CMD_EXEC_INSERT, va( "editorNextLevel \"%s\"\n", name.c_str() ) );
	return true;
}

void GameOver()
{
	if( IsEditorMode() )
	{
		common->Printf( "Editor: the game was played to its end\n" );
		Status( "That was the last level: the game is over. Players go back to the menu here." );
		Help::Event( "play.over" );
	}
}

// the whole game, from its first level
static void PlayWholeGame()
{
	if( IsPlaying() )
	{
		return;
	}
	const idList<LevelOrder::level_t>& order = Levels::Order();
	if( order.Num() == 0 || !Levels::Exists( order[0].map ) )
	{
		Status( order.Num() == 0 ? "No levels in your game yet: add one in Content > Levels" : va( "The first level, %s, isn't there", order[0].map.c_str() ) );
		return;
	}
	const idStr first = order[0].map;
	if( !document.IsOpen() || first.Icmp( document.Name() ) != 0 )
	{
		OpenMap( first );
	}
	if( document.IsOpen() && first.Icmp( document.Name() ) == 0 )
	{
		PlayDocument( false );
	}
}

static void EditorPlay_f( const idCmdArgs& args )
{
	if( args.Argc() > 1 && idStr::Icmp( args.Argv( 1 ), "game" ) == 0 )
	{
		PlayWholeGame();
	}
	else if( args.Argc() > 1 && idStr::Icmp( args.Argv( 1 ), "anyway" ) == 0 )
	{
		playWithErrors = true;
		PlayDocument();
	}
	else if( args.Argc() > 1 )
	{
		Play( args.Argv( 1 ) );
	}
	else
	{
		PlayDocument();
	}
}

static void EditorStop_f( const idCmdArgs& args )
{
	Stop();
}

static void EditorOpen_f( const idCmdArgs& args )
{
	if( args.Argc() != 2 )
	{
		common->Printf( "usage: editorOpen <map, e.g. testmaps/test_room>\n" );
		return;
	}
	OpenMap( args.Argv( 1 ) );
}

static void EditorSave_f( const idCmdArgs& args )
{
	if( args.Argc() == 2 )
	{
		document.SaveAs( args.Argv( 1 ) );
	}
	else
	{
		document.Save();
	}
	mapListDirty = true;
}

static void EditorUndo_f( const idCmdArgs& args )
{
	document.Undo();
}

static void EditorRedo_f( const idCmdArgs& args )
{
	document.Redo();
}

// an entity by its number, or by its name
static Selection SelectionFromArgs( const idCmdArgs& args )
{
	int entity = atoi( args.Argv( 1 ) );
	const idMapFile* map = document.Map();
	if( map != NULL && !idStr::IsNumeric( args.Argv( 1 ) ) )
	{
		entity = -1;
		for( int i = 0; i < map->GetNumEntities(); i++ )
		{
			if( idStr::Icmp( map->GetEntity( i )->epairs.GetString( "name" ), args.Argv( 1 ) ) == 0 )
			{
				entity = i;
			}
		}
	}
	return Selection( entity, args.Argc() > 2 ? atoi( args.Argv( 2 ) ) : -1, args.Argc() > 3 ? atoi( args.Argv( 3 ) ) : -1 );
}

// lets tests and scripts drive the editor: editorSelect <entity> [primitive] [face]
static void EditorSelect_f( const idCmdArgs& args )
{
	document.selection.Clear();
	if( args.Argc() >= 2 )
	{
		document.selection.Set( SelectionFromArgs( args ) );
		document.ValidateSelection();
	}
}

static void EditorSelectAdd_f( const idCmdArgs& args )
{
	if( args.Argc() >= 2 )
	{
		document.selection.Add( SelectionFromArgs( args ) );
		document.ValidateSelection();
	}
}

static void EditorRotate_f( const idCmdArgs& args )
{
	idBounds bounds;
	if( args.Argc() != 2 || !document.CanTransformSelection() || !document.SelectionBounds( bounds ) )
	{
		common->Printf( "usage: editorRotate <degrees> (turns the selection about its centre)\n" );
		return;
	}
	TurnSelection( atof( args.Argv( 1 ) ) );
}

static void EditorResize_f( const idCmdArgs& args )
{
	idBounds bounds;
	if( args.Argc() != 4 || !document.CanTransformSelection() || !document.SelectionBounds( bounds ) )
	{
		common->Printf( "usage: editorResize <x> <y> <z> (new size of the selection)\n" );
		return;
	}
	document.BeginChange( "Resize" );
	ResizeSelection( bounds, idVec3( atof( args.Argv( 1 ) ), atof( args.Argv( 2 ) ), atof( args.Argv( 3 ) ) ) );
	document.EndChange();
}

static void EditorShape_f( const idCmdArgs& args )
{
	for( int i = 0; i < SHAPE_COUNT; i++ )
	{
		if( args.Argc() >= 2 && idStr::Icmp( args.Argv( 1 ), ShapeName( ( shapeType_t )i ) ) == 0 )
		{
			PlaceShape( ( shapeType_t )i );
			return;
		}
	}
	common->Printf( "usage: editorShape <box|room|ramp|cylinder|cone|stairs|arch|pipe|tunnel|bend|sheet>\n" );
}

// editorAddShape <name> <x1 y1 z1> <x2 y2 z2>: a shape filling exactly that box
static void EditorAddShape_f( const idCmdArgs& args )
{
	if( args.Argc() != 8 )
	{
		common->Printf( "usage: editorAddShape <box|room|ramp|cylinder|cone|stairs|arch|pipe|tunnel|bend|sheet> <x1> <y1> <z1> <x2> <y2> <z2>\n" );
		return;
	}
	for( int i = 0; i < SHAPE_COUNT; i++ )
	{
		if( idStr::Icmp( args.Argv( 1 ), ShapeName( ( shapeType_t )i ) ) != 0 )
		{
			continue;
		}
		idBounds box;
		box.Clear();
		box.AddPoint( idVec3( atof( args.Argv( 2 ) ), atof( args.Argv( 3 ) ), atof( args.Argv( 4 ) ) ) );
		box.AddPoint( idVec3( atof( args.Argv( 5 ) ), atof( args.Argv( 6 ) ), atof( args.Argv( 7 ) ) ) );
		idList<idMapPrimitive*> prims;
		if( MakeShapePrimitives( ( shapeType_t )i, shapeSettings, box, "textures/dev/grid_wall", prims ) )
		{
			document.AddPrimitives( prims, va( "Add %s", ShapeName( ( shapeType_t )i ) ) );
			Help::Event( "shape.added" );
		}
		return;
	}
	common->Printf( "unknown shape '%s'\n", args.Argv( 1 ) );
}

static void EditorMaterial_f( const idCmdArgs& args )
{
	if( args.Argc() != 2 )
	{
		common->Printf( "usage: editorMaterial <material> (on the selected brushes or faces)\n" );
		return;
	}
	document.SetMaterial( args.Argv( 1 ) );
}

static void EditorCarve_f( const idCmdArgs& args )
{
	common->Printf( "Editor: carve made %d pieces\n", document.SubtractSelection() );
}

// editorClip <nx> <ny> <nz> <dist> [keep]: cut the selection with the plane n . p = dist
static void EditorClip_f( const idCmdArgs& args )
{
	if( args.Argc() < 5 )
	{
		common->Printf( "usage: editorClip <nx> <ny> <nz> <dist> [keep: 0 both, 1 behind, 2 in front]\n" );
		return;
	}
	idVec3 normal( atof( args.Argv( 1 ) ), atof( args.Argv( 2 ) ), atof( args.Argv( 3 ) ) );
	normal.Normalize();
	const idPlane plane( normal, atof( args.Argv( 4 ) ) );
	common->Printf( "Editor: clip made %d pieces\n", document.ClipSelection( plane, args.Argc() > 5 ? atoi( args.Argv( 5 ) ) : 0 ) );
}

static void EditorGroup_f( const idCmdArgs& args )
{
	if( args.Argc() != 2 )
	{
		common->Printf( "usage: editorGroup <classname> (selected level brushes become that entity)\n" );
		return;
	}
	common->Printf( "Editor: made entity %d\n", document.GroupSelection( args.Argv( 1 ) ) );
}

static void EditorUngroup_f( const idCmdArgs& args )
{
	document.UngroupSelection();
}

/*
===============================================================================

	Curves (patches): changes to every selected curve, one undo step each

===============================================================================
*/

template< typename Change >
static int ChangeSelectedCurves( const char* label, Change change )
{
	idList<Selection> patches;
	document.SelectedPatches( patches );
	if( patches.Num() == 0 )
	{
		return 0;
	}
	document.BeginChange( label );
	for( int i = 0; i < patches.Num(); i++ )
	{
		const idMapPrimitive* prim = document.Map()->GetEntity( patches[i].entity )->GetPrimitive( patches[i].primitive );
		idMapPatch copy( *static_cast<const idMapPatch*>( prim ) );
		change( copy );
		document.SetPatchGeometry( patches[i].entity, patches[i].primitive, &copy );
	}
	document.EndChange();
	return patches.Num();
}

static void FlipSelectedCurves()
{
	ChangeSelectedCurves( "Flip curve", []( idMapPatch & patch )
	{
		FlipPatch( &patch );
	} );
}

static void FitSelectedCurves()
{
	ChangeSelectedCurves( "Fit texture", []( idMapPatch & patch )
	{
		NaturalPatchTexture( &patch );
	} );
}

// 0: smoothed automatically, as finely as it needs; otherwise that many steps per curved piece
static void SetSelectedCurvesSmoothness( int steps )
{
	ChangeSelectedCurves( "Smoothness", [steps]( idMapPatch & patch )
	{
		patch.SetExplicitlySubdivided( steps > 0 );
		patch.SetHorzSubdivisions( Max( steps, 0 ) );
		patch.SetVertSubdivisions( Max( steps, 0 ) );
	} );
}

// which way the middle of a curve faces (its front, the side that's drawn)
static idVec3 CurveFacing( const idMapPatch* patch )
{
	if( patch->GetWidth() < 2 || patch->GetHeight() < 2 )
	{
		return vec3_zero;
	}
	idSurface_Patch surface( *patch );
	TessellatePatch( patch, surface, true );
	const int w = surface.GetWidth();
	const int h = surface.GetHeight();
	return surface[( h / 2 ) * w + w / 2].GetNormal();
}

// editorCurve flip | fit | smooth <steps, 0 automatic> | move <x y z> <dx dy dz>: on the selected curves
static void EditorCurve_f( const idCmdArgs& args )
{
	const char* what = args.Argv( 1 );
	idList<Selection> patches;
	document.SelectedPatches( patches );
	if( patches.Num() == 0 )
	{
		common->Printf( "editorCurve: no curve selected\n" );
		return;
	}
	if( idStr::Icmp( what, "flip" ) == 0 )
	{
		FlipSelectedCurves();
	}
	else if( idStr::Icmp( what, "fit" ) == 0 )
	{
		FitSelectedCurves();
	}
	else if( idStr::Icmp( what, "smooth" ) == 0 && args.Argc() == 3 )
	{
		SetSelectedCurvesSmoothness( atoi( args.Argv( 2 ) ) );
	}
	else if( idStr::Icmp( what, "move" ) == 0 && args.Argc() == 8 )
	{
		const idVec3 point( atof( args.Argv( 2 ) ), atof( args.Argv( 3 ) ), atof( args.Argv( 4 ) ) );
		cornerSelection.Clear();
		for( int i = 0; i < patches.Num(); i++ )
		{
			const CornerRef ref = { patches[i].entity, patches[i].primitive, point };
			cornerSelection.Append( ref );
		}
		document.BeginChange( "Move points" );
		BeginCornerMove();
		MoveCorners( idVec3( atof( args.Argv( 5 ) ), atof( args.Argv( 6 ) ), atof( args.Argv( 7 ) ) ) );
		for( int i = 0; i < cornerStartBrushes.Num(); i++ )
		{
			delete cornerStartBrushes[i].prim;
		}
		cornerStartBrushes.Clear();
		cornerSelection.Clear();
		document.EndChange();
	}
	else
	{
		common->Printf( "usage: editorCurve flip | fit | smooth <steps, 0 automatic> | move <x y z> <dx dy dz>\n" );
	}
}

static float Tidy( float v )
{
	return idMath::Fabs( v ) < 0.05f ? 0.0f : v;
}

// editorCurveInfo: the selected curves' size, box, smoothness and facing
static void EditorCurveInfo_f( const idCmdArgs& args )
{
	idList<Selection> patches;
	document.SelectedPatches( patches );
	for( int i = 0; i < patches.Num(); i++ )
	{
		const idMapPatch* patch = static_cast<const idMapPatch*>( document.Map()->GetEntity( patches[i].entity )->GetPrimitive( patches[i].primitive ) );
		idBounds box;
		PrimitiveBounds( patch, box );
		const idVec3 facing = CurveFacing( patch );
		const idVec2 st = ( *patch )[patch->GetWidth() * patch->GetHeight() - 1].GetTexCoord();
		common->Printf( "curve: %d x %d points, box [%.0f %.0f %.0f] [%.0f %.0f %.0f], smooth %d, faces [%.1f %.1f %.1f], last texture [%.2f %.2f]\n",
						patch->GetWidth(), patch->GetHeight(), box[0].x, box[0].y, box[0].z, box[1].x, box[1].y, box[1].z,
						patch->GetExplicitlySubdivided() ? patch->GetHorzSubdivisions() : 0,
						Tidy( facing.x ), Tidy( facing.y ), Tidy( facing.z ), Tidy( st.x ), Tidy( st.y ) );
	}
	if( patches.Num() == 0 )
	{
		common->Printf( "curve: none selected\n" );
	}
}

// editorMoveCorner <entity> <primitive> <x y z> <dx dy dz>
static void EditorMoveCorner_f( const idCmdArgs& args )
{
	if( args.Argc() != 9 )
	{
		common->Printf( "usage: editorMoveCorner <entity> <primitive> <x> <y> <z> <dx> <dy> <dz>\n" );
		return;
	}
	cornerSelection.Clear();
	CornerRef ref = { atoi( args.Argv( 1 ) ), atoi( args.Argv( 2 ) ), idVec3( atof( args.Argv( 3 ) ), atof( args.Argv( 4 ) ), atof( args.Argv( 5 ) ) ) };
	cornerSelection.Append( ref );
	document.BeginChange( "Move corners" );
	BeginCornerMove();
	MoveCorners( idVec3( atof( args.Argv( 6 ) ), atof( args.Argv( 7 ) ), atof( args.Argv( 8 ) ) ) );
	for( int i = 0; i < cornerStartBrushes.Num(); i++ )
	{
		delete cornerStartBrushes[i].prim;
	}
	cornerStartBrushes.Clear();
	cornerSelection.Clear();
	document.EndChange();
}

static void SetTool( gizmoMode_t mode );
static void SetMode( editMode_t mode );
static void CollectFind( idList<Find::item_t>& out );
static void DragOut( int shape, const char* classname );
static void PlaceThing( const char* classname );

// editorTool <brush|move|rotate|resize|clip|corners|paint> [top|3d]
static void EditorTool_f( const idCmdArgs& args )
{
	static const char* names[GIZMO_COUNT] = { "move", "rotate", "resize", "clip", "corners", "brush", "paint" };
	for( int i = 0; i < GIZMO_COUNT && args.Argc() > 1; i++ )
	{
		if( idStr::Icmp( args.Argv( 1 ), names[i] ) == 0 )
		{
			SetTool( ( gizmoMode_t )i );
		}
	}
	if( args.Argc() > 2 )
	{
		planView = idStr::Icmp( args.Argv( 2 ), "top" ) == 0;
		if( planView )
		{
			CenterPlanOnCamera();
		}
	}
}

static void EditorOpenProject_f( const idCmdArgs& args )
{
	SwitchProject( args.Argc() > 1 ? args.Argv( 1 ) : "" );
}

static void EditorFitTexture_f( const idCmdArgs& args )
{
	FitSelectedFaces();
}

static void EditorMove_f( const idCmdArgs& args )
{
	if( args.Argc() != 4 || !document.CanTransformSelection() )
	{
		common->Printf( "usage: editorMove <x> <y> <z> (moves the selection)\n" );
		return;
	}
	document.BeginChange( "Move" );
	document.TranslateSelection( idVec3( atof( args.Argv( 1 ) ), atof( args.Argv( 2 ) ), atof( args.Argv( 3 ) ) ) );
	document.EndChange();
}

static void EditorCamera_f( const idCmdArgs& args )
{
	if( args.Argc() < 4 )
	{
		common->Printf( "camera at %s yaw %.1f pitch %.1f\nusage: editorCamera <x> <y> <z> [yaw] [pitch]\n", view.camera.origin.ToString( 1 ), view.camera.yaw, view.camera.pitch );
		return;
	}
	view.camera.origin.Set( atof( args.Argv( 1 ) ), atof( args.Argv( 2 ) ), atof( args.Argv( 3 ) ) );
	if( args.Argc() > 4 )
	{
		view.camera.yaw = atof( args.Argv( 4 ) );
	}
	if( args.Argc() > 5 )
	{
		view.camera.pitch = atof( args.Argv( 5 ) );
	}
}

static void EditorWireframe_f( const idCmdArgs& args )
{
	view.wireframe = !view.wireframe;
}

static bool IsValidProjectName( const char* name );
static bool CreateProject( const char* name, int look, idStr& result );

static void EditorNewProject_f( const idCmdArgs& args )
{
	if( args.Argc() != 3 || ( idStr::Icmp( args.Argv( 2 ), "stylized" ) != 0 && idStr::Icmp( args.Argv( 2 ), "pbr" ) != 0 ) )
	{
		common->Printf( "usage: editorNewProject <name> <stylized|pbr>\n" );
		return;
	}

	if( !IsValidProjectName( args.Argv( 1 ) ) )
	{
		common->Warning( "editorNewProject: use letters, numbers, - and _ only, and not an engine folder name" );
		return;
	}

	idStr result;
	if( !CreateProject( args.Argv( 1 ), idStr::Icmp( args.Argv( 2 ), "stylized" ) == 0 ? 0 : 1, result ) )
	{
		common->Warning( "editorNewProject: %s", result.c_str() );
	}
}

static void EditorMakePiece_f( const idCmdArgs& args );
static void EditorPlacePiece_f( const idCmdArgs& args );
static void EditorSelectPiece_f( const idCmdArgs& args );
static void EditorEditPiece_f( const idCmdArgs& args );
static void EditorPiecePart_f( const idCmdArgs& args );
static void EditorListPieces_f( const idCmdArgs& args );
static void EditorDelete_f( const idCmdArgs& args );
static void EditorHelp_f( const idCmdArgs& args );
static void EditorHelpSearch_f( const idCmdArgs& args );
static void EditorHelpCheck_f( const idCmdArgs& args );
static void EditorHelpAbout_f( const idCmdArgs& args );
static void EditorPanel_f( const idCmdArgs& args );
static void EditorShowMe_f( const idCmdArgs& args );
static void EditorDuplicate_f( const idCmdArgs& args );

static void RegisterCommands()
{
	if( commandsRegistered )
	{
		return;
	}
	Gui::RegisterCommands();
	cmdSystem->AddCommand( "editorGuiPanel", EditorGuiPanel_f, CMD_FL_SYSTEM, "shows the GUI panel" );
	commandsRegistered = true;
	RegisterProblemCommands();
	RegisterGameCommands();
	RegisterMaterialCommands();

	cmdSystem->AddCommand( "editorPlay", EditorPlay_f, CMD_FL_SYSTEM, "plays the open level (or the given map) in the editor window" );
	cmdSystem->AddCommand( "editorStop", EditorStop_f, CMD_FL_SYSTEM, "stops playing and returns to the editor" );
	cmdSystem->AddCommand( "editorPause", EditorPause_f, CMD_FL_SYSTEM, "pauses Play and brings the editor back; edits go into the running game" );
	cmdSystem->AddCommand( "editorResume", EditorResume_f, CMD_FL_SYSTEM, "carries on playing after editorPause" );
	cmdSystem->AddCommand( "editorOpen", EditorOpen_f, CMD_FL_SYSTEM, "opens a map in the editor: editorOpen <map>" );
	cmdSystem->AddCommand( "editorSave", EditorSave_f, CMD_FL_SYSTEM, "saves the open level: editorSave [new map name]" );
	cmdSystem->AddCommand( "editorUndo", EditorUndo_f, CMD_FL_SYSTEM, "undoes the last edit" );
	cmdSystem->AddCommand( "editorRedo", EditorRedo_f, CMD_FL_SYSTEM, "redoes the last undone edit" );
	cmdSystem->AddCommand( "editorSelect", EditorSelect_f, CMD_FL_SYSTEM, "selects an entity (and optionally one of its brushes): editorSelect <entity> [brush]" );
	cmdSystem->AddCommand( "editorMove", EditorMove_f, CMD_FL_SYSTEM, "moves the selection: editorMove <x> <y> <z>" );
	cmdSystem->AddCommand( "editorSelectAdd", EditorSelectAdd_f, CMD_FL_SYSTEM, "adds to the selection: editorSelectAdd <entity> [primitive] [face]" );
	cmdSystem->AddCommand( "editorRotate", EditorRotate_f, CMD_FL_SYSTEM, "turns the selection: editorRotate <degrees>" );
	cmdSystem->AddCommand( "editorResize", EditorResize_f, CMD_FL_SYSTEM, "resizes the selection: editorResize <x> <y> <z>" );
	cmdSystem->AddCommand( "editorShape", EditorShape_f, CMD_FL_SYSTEM, "places a shape: editorShape <name>" );
	cmdSystem->AddCommand( "editorMaterial", EditorMaterial_f, CMD_FL_SYSTEM, "sets the material of the selection: editorMaterial <name>" );
	cmdSystem->AddCommand( "editorFitTexture", EditorFitTexture_f, CMD_FL_SYSTEM, "fits the texture to the selected faces" );
	cmdSystem->AddCommand( "editorAddShape", EditorAddShape_f, CMD_FL_SYSTEM, "adds a shape filling a box: editorAddShape <name> <x1 y1 z1> <x2 y2 z2>" );
	cmdSystem->AddCommand( "editorCarve", EditorCarve_f, CMD_FL_SYSTEM, "carves the selected brushes out of the brushes they overlap" );
	cmdSystem->AddCommand( "editorClip", EditorClip_f, CMD_FL_SYSTEM, "cuts the selection: editorClip <nx> <ny> <nz> <dist> [keep]" );
	cmdSystem->AddCommand( "editorGroup", EditorGroup_f, CMD_FL_SYSTEM, "selected level brushes become an entity: editorGroup <classname>" );
	cmdSystem->AddCommand( "editorUngroup", EditorUngroup_f, CMD_FL_SYSTEM, "a brush entity's brushes go back to the level" );
	cmdSystem->AddCommand( "editorCurve", EditorCurve_f, CMD_FL_SYSTEM, "changes the selected curves: editorCurve flip | fit | smooth <steps> | move <x y z> <dx dy dz>" );
	cmdSystem->AddCommand( "editorCurveInfo", EditorCurveInfo_f, CMD_FL_SYSTEM, "prints the selected curves' size, box, smoothness and facing" );
	cmdSystem->AddCommand( "editorMoveCorner", EditorMoveCorner_f, CMD_FL_SYSTEM, "moves a brush corner: editorMoveCorner <entity> <primitive> <x y z> <dx dy dz>" );
	cmdSystem->AddCommand( "editorTool", EditorTool_f, CMD_FL_SYSTEM, "picks a tool and view: editorTool <brush|move|rotate|resize|clip|corners> [top|3d]" );
	cmdSystem->AddCommand( "editorOpenProject", EditorOpenProject_f, CMD_FL_SYSTEM, "restarts into a project: editorOpenProject [name]" );
	cmdSystem->AddCommand( "editorCamera", EditorCamera_f, CMD_FL_SYSTEM, "shows or sets the editor camera: editorCamera <x> <y> <z> [yaw] [pitch]" );
	cmdSystem->AddCommand( "editorWireframe", EditorWireframe_f, CMD_FL_SYSTEM, "toggles brush outlines in the editor view" );
	cmdSystem->AddCommand( "editorNewProject", EditorNewProject_f, CMD_FL_SYSTEM, "creates a project from the template: editorNewProject <name> <stylized|pbr>" );
	cmdSystem->AddCommand( "editorMakePiece", EditorMakePiece_f, CMD_FL_SYSTEM, "makes a piece from the selection: editorMakePiece <name>" );
	cmdSystem->AddCommand( "editorPlacePiece", EditorPlacePiece_f, CMD_FL_SYSTEM, "adds a copy of a piece: editorPlacePiece <name> <x> <y> <z> [yaw]" );
	cmdSystem->AddCommand( "editorSelectPiece", EditorSelectPiece_f, CMD_FL_SYSTEM, "selects a copy of a piece, or one part: editorSelectPiece <copy> [part]" );
	cmdSystem->AddCommand( "editorEditPiece", EditorEditPiece_f, CMD_FL_SYSTEM, "edits a piece in place: editorEditPiece <copy> | done (every copy) | copy (this copy only) | cancel" );
	cmdSystem->AddCommand( "editorPiecePart", EditorPiecePart_f, CMD_FL_SYSTEM, "the selected part of a copy: editorPiecePart revert | apply" );
	cmdSystem->AddCommand( "editorListPieces", EditorListPieces_f, CMD_FL_SYSTEM, "lists copies of pieces and their overrides" );
	cmdSystem->AddCommand( "editorDelete", EditorDelete_f, CMD_FL_SYSTEM, "deletes the selection" );
	cmdSystem->AddCommand( "editorShowMe", EditorShowMe_f, CMD_FL_SYSTEM, "makes a control glow, as a lesson's Show me does: editorShowMe [tab/]control" );
	cmdSystem->AddCommand( "editorPanel", EditorPanel_f, CMD_FL_SYSTEM, "opens a panel: editorPanel <its name in the View menu>" );
	cmdSystem->AddCommand( "editorHelpSearch", EditorHelpSearch_f, CMD_FL_SYSTEM, "the Help pages words find, best first: editorHelpSearch <words>" );
	cmdSystem->AddCommand( "editorHelpCheck", EditorHelpCheck_f, CMD_FL_SYSTEM, "what's wrong in the Help pages: links and pictures that aren't there" );
	cmdSystem->AddCommand( "editorHelpAbout", EditorHelpAbout_f, CMD_FL_SYSTEM, "the Help pages for what's selected and in hand" );
	cmdSystem->AddCommand( "editorHelp", EditorHelp_f, CMD_FL_SYSTEM, "opens the Help panel, on a page if given: editorHelp [page]" );
	cmdSystem->AddCommand( "editorLesson", []( const idCmdArgs& args )
	{
		Help::PrintLesson();
	}, CMD_FL_SYSTEM, "prints the lesson under way (editor_lesson) and which of its steps are done" );
	cmdSystem->AddCommand( "editorDuplicate", EditorDuplicate_f, CMD_FL_SYSTEM, "duplicates the selection: editorDuplicate <dx> <dy> <dz>" );
	cmdSystem->AddCommand( "editorImport", EditorImport_f, CMD_FL_SYSTEM, "brings a model file in (.glb, .gltf, .fbx, .obj): editorImport <file> [place]" );
	cmdSystem->AddCommand( "editorImportSize", EditorImportSize_f, CMD_FL_SYSTEM, "what a model was made in: editorImportSize <model> <meters|centimeters|units|scale>" );
	cmdSystem->AddCommand( "editorImportTurn", EditorImportTurn_f, CMD_FL_SYSTEM, "turns a model itself: editorImportTurn <model> <degrees>" );
	cmdSystem->AddCommand( "editorReimport", EditorReimport_f, CMD_FL_SYSTEM, "brings a model in again from its file: editorReimport <model>" );
	cmdSystem->AddCommand( "editorCharacterChanged", EditorCharacterChanged_f, CMD_FL_SYSTEM, "after a model with a skeleton reloads: reads its animations and definitions again" );
	cmdSystem->AddCommand( "editorPracticeFigure", EditorPracticeFigure_f, CMD_FL_SYSTEM, "brings in the practice figure, which has animations to try, and adds it to the level" );
	cmdSystem->AddCommand( "editorPlaceModel", EditorPlaceModel_f, CMD_FL_SYSTEM, "adds a model to the level: editorPlaceModel <model> [x y z]" );
	cmdSystem->AddCommand( "editorListImports", EditorListImports_f, CMD_FL_SYSTEM, "lists the models brought in" );
	cmdSystem->AddCommand( "editorMakeThing", EditorMakeThing_f, CMD_FL_SYSTEM, "adds a brush thing (trigger zone, mover, button) of its first size: editorMakeThing <classname> <x> <y> <z> [<nx> <ny> <nz>]" );
	cmdSystem->AddCommand( "editorImportSound", EditorImportSound_f, CMD_FL_SYSTEM, "brings a sound in (.wav, .ogg): editorImportSound <file> [place [x y z]]" );
	cmdSystem->AddCommand( "editorSoundSetting", EditorSoundSetting_f, CMD_FL_SYSTEM, "changes a brought-in sound: editorSoundSetting <sound> subtitle <words...> | stereo <0|1>" );
	cmdSystem->AddCommand( "editorListSounds", EditorListSounds_f, CMD_FL_SYSTEM, "lists the sounds brought in" );
	cmdSystem->AddCommand( "editorDropFile", EditorDropFile_f, CMD_FL_SYSTEM, "acts as if a file was dropped on the window: editorDropFile <file>" );

	// F10 always gets back to the editor while playing
	cmdSystem->BufferCommandText( CMD_EXEC_APPEND, "bind F10 editorStop\n" );
}

/*
===============================================================================

	Content

===============================================================================
*/

static void RefreshMapList()
{
	mapList.Clear();

	idFileList* files = fileSystem->ListFilesTree( "maps", ".map", true );
	if( files != NULL )
	{
		for( int i = 0; i < files->GetNumFiles(); i++ )
		{
			idStr name = files->GetFile( i );
			name.StripLeadingOnce( "maps/" );
			name.StripFileExtension();
			if( name.Icmpn( PREFAB_FOLDER "/", idStr::Length( PREFAB_FOLDER ) + 1 ) == 0 )
			{
				continue;	// pieces live in Kits > My pieces
			}
			mapList.Append( name );
		}
		fileSystem->FreeFileList( files );
	}


	mapListDirty = false;
}

/*
===============================================================================

	New Project

===============================================================================
*/

static bool IsValidProjectName( const char* name )
{
	if( name == NULL || name[0] == '\0' )
	{
		return false;
	}

	for( const char* c = name; *c; c++ )
	{
		const bool ok = ( *c >= 'a' && *c <= 'z' ) || ( *c >= 'A' && *c <= 'Z' ) || ( *c >= '0' && *c <= '9' ) || *c == '_' || *c == '-';
		if( !ok )
		{
			return false;
		}
	}

	// these folder names belong to the engine
	return idStr::Icmp( name, BASE_GAMEDIR ) != 0 && idStr::Icmp( name, "template" ) != 0 && idStr::Icmp( name, "base" ) != 0;
}

// copies every file below srcOS into dstOS, keeping the folder structure
static int CopyFolder( const idStr& srcOS, const idStr& dstOS )
{
	int copied = 0;

	idStrList files;
	if( Sys_ListFiles( srcOS.c_str(), "", files ) > 0 )
	{
		for( int i = 0; i < files.Num(); i++ )
		{
			const idStr& name = files[i];
			// Windows lists files below subfolders too; those are copied with their folder
			if( name == "." || name == ".." || name.Find( '/' ) >= 0 || name.Find( '\\' ) >= 0 )
			{
				continue;
			}

			idStr from = srcOS;
			from.AppendPath( name );
			if( Sys_IsFolder( from.c_str() ) == FOLDER_YES )
			{
				continue;
			}

			idStr to = dstOS;
			to.AppendPath( name );
			fileSystem->CopyFile( from.c_str(), to.c_str() );
			copied++;
		}
	}

	idStrList folders;
	if( Sys_ListFiles( srcOS.c_str(), "/", folders ) > 0 )
	{
		for( int i = 0; i < folders.Num(); i++ )
		{
			const idStr& name = folders[i];
			if( name == "." || name == ".." )
			{
				continue;
			}

			idStr from = srcOS;
			from.AppendPath( name );
			idStr to = dstOS;
			to.AppendPath( name );
			copied += CopyFolder( from, to );
		}
	}

	return copied;
}

static bool CreateProject( const char* name, int look, idStr& result )
{
	const char* basePath = cvarSystem->GetCVarString( "fs_basepath" );

	idStr templateOS = basePath;
	templateOS.AppendPath( "template" );

	idStr projectOS = basePath;
	projectOS.AppendPath( name );

	if( Sys_IsFolder( templateOS.c_str() ) != FOLDER_YES )
	{
		result = va( "The project template is missing (expected a folder named \"template\" next to \"%s\").", BASE_GAMEDIR );
		return false;
	}

	if( Sys_IsFolder( projectOS.c_str() ) == FOLDER_YES )
	{
		result = va( "A project called \"%s\" already exists. Choose another name.", name );
		return false;
	}

	fileSystem->CreateOSPath( projectOS.c_str() );
	const int copied = CopyFolder( templateOS, projectOS );

	const char* lookName = ( look == 0 ) ? "stylized" : "pbr";

	// project description, read by the editor
	idStr projectFile = projectOS;
	projectFile.AppendPath( "project.daedalus" );
	idFile* f = fileSystem->OpenExplicitFileWrite( projectFile.c_str() );
	if( f == NULL )
	{
		result = va( "Could not write %s.", projectFile.c_str() );
		return false;
	}
	f->Printf( "// Daedalus project\n" );
	f->Printf( "name \"%s\"\n", name );
	f->Printf( "look \"%s\"\n", lookName );
	f->Printf( "engine \"%s\"\n", ENGINE_VERSION );
	f->Printf( "format %d\n", Assets::CurrentFormat() );
	fileSystem->CloseFile( f );

	// settings applied whenever the project is opened
	idStr autoexec = projectOS;
	autoexec.AppendPath( "autoexec.cfg" );
	f = fileSystem->OpenExplicitFileWrite( autoexec.c_str() );
	if( f != NULL )
	{
		f->Printf( "// Daedalus project settings (written by New Project)\n" );
		f->Printf( "seta r_materialPath \"%s\"\n", lookName );
		fileSystem->CloseFile( f );
	}

	common->Printf( "Editor: created project %s with the %s look (%d template files)\n", projectOS.c_str(), lookName, copied );
	result = projectOS;
	return true;
}

// small painted previews so the choice isn't made from words alone
static void DrawLookPreview( int look, float size )
{
	ImDrawList* draw = ImGui::GetWindowDrawList();
	const ImVec2 p = ImGui::GetCursorScreenPos();
	const ImVec2 c( p.x + size * 0.5f, p.y + size * 0.5f );
	const float r = size * 0.36f;

	draw->AddRectFilled( p, ImVec2( p.x + size, p.y + size ), IM_COL32( 40, 44, 52, 255 ), 6.0f );

	if( look == 0 )
	{
		// stylized: flat colour bands, a hard terminator and an ink outline
		draw->AddCircleFilled( c, r, IM_COL32( 196, 120, 72, 255 ), 48 );
		draw->AddCircleFilled( ImVec2( c.x - r * 0.18f, c.y - r * 0.18f ), r * 0.78f, IM_COL32( 226, 156, 96, 255 ), 48 );
		draw->AddCircleFilled( ImVec2( c.x - r * 0.38f, c.y - r * 0.38f ), r * 0.30f, IM_COL32( 250, 214, 160, 255 ), 32 );
		draw->AddCircle( c, r, IM_COL32( 30, 20, 16, 255 ), 48, 3.0f );
	}
	else
	{
		// PBR: smooth falloff and a tight specular highlight
		const int steps = 24;
		for( int i = 0; i < steps; i++ )
		{
			const float t = ( float )i / ( float )( steps - 1 );
			const float rr = r * ( 1.0f - t * 0.92f );
			const float off = r * 0.32f * t;
			const int v = ( int )( 50 + 150 * t );
			draw->AddCircleFilled( ImVec2( c.x - off, c.y - off ), rr, IM_COL32( v, ( int )( v * 0.92f ), ( int )( v * 0.86f ), 255 ), 48 );
		}
		draw->AddCircleFilled( ImVec2( c.x - r * 0.40f, c.y - r * 0.42f ), r * 0.08f, IM_COL32( 255, 255, 255, 230 ), 16 );
	}

	ImGui::Dummy( ImVec2( size, size ) );
}

// projects are folders next to the engine with a project.daedalus in them
static void RefreshProjectList()
{
	projectList.Clear();
	const char* basePath = cvarSystem->GetCVarString( "fs_basepath" );
	idStrList folders;
	Sys_ListFiles( basePath, "/", folders );
	for( int i = 0; i < folders.Num(); i++ )
	{
		if( folders[i] == "." || folders[i] == ".." )
		{
			continue;
		}
		idStr projectFile = basePath;
		projectFile.AppendPath( folders[i] );
		projectFile.AppendPath( "project.daedalus" );
		idFile* f = fileSystem->OpenExplicitFileRead( projectFile.c_str() );
		if( f != NULL )
		{
			fileSystem->CloseFile( f );
			projectList.Append( folders[i] );
		}
	}
	projectList.SortWithTemplate( idSort_PathStr() );
}

// the engine reads its content folders once at startup, so switching restarts it
static void SwitchProject( const char* name )
{
	if( document.IsDirty() && document.IsOpen() )
	{
		document.Save();
	}
	// the editor again, even if this process was started as the game (later settings win)
	const char* args[6] = { "+set", "fs_game", name, "+set", "editor", "1" };
	common->Printf( "Editor: restarting into project '%s'\n", name[0] ? name : "(engine content)" );
	Sys_ReLaunchWithArgs( args, 6 );
}

// a game's mod project as the game itself, without the editor
static void PlayGame( const char* project, const char* level )
{
	if( document.IsDirty() && document.IsOpen() )
	{
		document.Save();
	}
	common->Printf( "Editor: restarting as the game, project '%s'\n", project );
	if( level != NULL && level[0] )
	{
		const char* args[8] = { "+set", "fs_game", project, "+set", "editor", "0", "+map", level };
		Sys_ReLaunchWithArgs( args, 8 );
	}
	else
	{
		const char* args[6] = { "+set", "fs_game", project, "+set", "editor", "0" };
		Sys_ReLaunchWithArgs( args, 6 );
	}
}

static void DrawOpenProjectDialog()
{
	if( openProjectPopup )
	{
		ImGui::OpenPopup( "Open Project" );
		openProjectPopup = false;
		RefreshProjectList();
	}

	ImGui::SetNextWindowSize( ImVec2( 460, 0 ), ImGuiCond_Appearing );
	if( !ImGui::BeginPopupModal( "Open Project", NULL, ImGuiWindowFlags_NoResize ) )
	{
		return;
	}

	const char* current = cvarSystem->GetCVarString( "fs_game" );
	Hint( "Daedalus restarts to open a project. Unsaved changes to the open map are saved first." );
	ImGui::Separator();

	if( projectList.Num() == 0 )
	{
		ImGui::TextDisabled( "No projects yet. Use File > New Project to make one." );
	}
	for( int i = 0; i < projectList.Num(); i++ )
	{
		const bool isCurrent = projectList[i].Icmp( current ) == 0;
		ImGui::BeginDisabled( isCurrent );
		if( ImGui::Selectable( va( "%s%s", projectList[i].c_str(), isCurrent ? "   (open)" : "" ) ) )
		{
			SwitchProject( projectList[i].c_str() );
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndDisabled();
	}

	ImGui::Separator();
	if( current[0] != '\0' && ImGui::Button( "Engine content only" ) )
	{
		SwitchProject( "" );
		ImGui::CloseCurrentPopup();
	}
	if( current[0] != '\0' )
	{
		ImGui::SameLine();
	}
	if( ImGui::Button( "Cancel" ) )
	{
		ImGui::CloseCurrentPopup();
	}
	ImGui::EndPopup();
}

static void DrawNewProjectDialog()
{
	if( openNewProjectPopup )
	{
		ImGui::OpenPopup( "New Project" );
		openNewProjectPopup = false;
		newProjectResult.Clear();
		newProjectSucceeded = false;
		newProjectLook = -1;
	}

	ImGui::SetNextWindowSize( ImVec2( 560, 0 ), ImGuiCond_Appearing );
	if( !ImGui::BeginPopupModal( "New Project", NULL, ImGuiWindowFlags_NoResize ) )
	{
		return;
	}

	if( newProjectSucceeded )
	{
		ImGui::TextWrapped( "Your project was created at:" );
		ImGui::TextWrapped( "%s", newProjectResult.c_str() );
		ImGui::Spacing();
		ImGui::TextWrapped( "Open it now? Daedalus restarts into the new project. You can also open it later from File > Open Project." );
		if( ImGui::Button( "Open it now" ) )
		{
			SwitchProject( newProjectName );
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if( ImGui::Button( "Close" ) )
		{
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
		return;
	}

	ImGui::Text( "Project name" );
	ImGui::SetNextItemWidth( -1 );
	ImGui::InputText( "##name", newProjectName, sizeof( newProjectName ), ImGuiInputTextFlags_CharsNoBlank );
	if( !IsValidProjectName( newProjectName ) )
	{
		ImGui::TextColored( ImVec4( 1.0f, 0.6f, 0.3f, 1.0f ), "Use letters, numbers, - and _ only." );
	}

	ImGui::Spacing();
	ImGui::Text( "Which look should this project start with?" );
	Hint( "You can change it later in the project settings, and per material." );
	ImGui::Spacing();

	const float cardWidth = 250.0f;
	const char* titles[2] = { "Stylized", "PBR" };
	const char* blurbs[2] =
	{
		"Painted colour, banded light and inked edges. Forgiving for hand-made art.",
		"Physically based materials: roughness, metalness and realistic light."
	};

	for( int look = 0; look < 2; look++ )
	{
		if( look > 0 )
		{
			ImGui::SameLine();
		}

		ImGui::BeginGroup();
		ImGui::PushID( look );
		DrawLookPreview( look, 120.0f );
		if( ImGui::RadioButton( titles[look], newProjectLook == look ) )
		{
			newProjectLook = look;
		}
		ImGui::PushTextWrapPos( ImGui::GetCursorPosX() + cardWidth - 16.0f );
		ImGui::TextDisabled( "%s", blurbs[look] );
		ImGui::PopTextWrapPos();
		ImGui::PopID();
		ImGui::EndGroup();
	}

	ImGui::Spacing();
	if( newProjectResult.Length() > 0 )
	{
		ImGui::TextColored( ImVec4( 1.0f, 0.45f, 0.4f, 1.0f ), "%s", newProjectResult.c_str() );
	}

	ImGui::Separator();

	const bool canCreate = IsValidProjectName( newProjectName ) && newProjectLook >= 0;
	ImGui::BeginDisabled( !canCreate );
	if( ImGui::Button( "Create project" ) )
	{
		newProjectSucceeded = CreateProject( newProjectName, newProjectLook, newProjectResult );
	}
	ImGui::EndDisabled();
	if( !canCreate && newProjectLook < 0 )
	{
		ImGui::SameLine();
		ImGui::TextDisabled( "Pick a look to continue." );
	}

	ImGui::SameLine( ImGui::GetWindowWidth() - 80.0f );
	if( ImGui::Button( "Cancel" ) )
	{
		ImGui::CloseCurrentPopup();
	}

	ImGui::EndPopup();
}


/*
===============================================================================

	Map name dialogs (New Map, Save As)

===============================================================================
*/

static bool IsValidMapName( const char* name )
{
	if( name == NULL || name[0] == '\0' || name[0] == '/' )
	{
		return false;
	}
	for( const char* c = name; *c; c++ )
	{
		const bool ok = ( *c >= 'a' && *c <= 'z' ) || ( *c >= 'A' && *c <= 'Z' ) || ( *c >= '0' && *c <= '9' ) || *c == '_' || *c == '-' || *c == '/';
		if( !ok )
		{
			return false;
		}
	}
	return strstr( name, ".." ) == NULL;
}

static bool mapInGame = false;

static void DrawMapNameDialog( const char* title, bool& openRequest, bool isNewMap )
{
	if( openRequest )
	{
		ImGui::OpenPopup( title );
		openRequest = false;
		idStr::Copynz( mapNameBuffer, isNewMap ? "mymap" : document.Name(), sizeof( mapNameBuffer ) );
		// a project's levels are its game's; a mod adds to a game that has its own, so it's asked for
		const char* project = cvarSystem->GetCVarString( "fs_game" );
		mapInGame = project[0] != '\0' && ( Levels::Order().Num() > 0 || GameLibrary::ProjectGame( project ) == GAME_KIND_COUNT );
	}

	ImGui::SetNextWindowSize( ImVec2( 420, 0 ), ImGuiCond_Appearing );
	if( !ImGui::BeginPopupModal( title, NULL, ImGuiWindowFlags_NoResize ) )
	{
		return;
	}

	ImGui::Text( "Map name" );
	Hint( "Saved in the project's maps folder. Use / for sub-folders, e.g. levels/harbour." );
	ImGui::SetNextItemWidth( -1 );
	if( ImGui::IsWindowAppearing() )
	{
		ImGui::SetKeyboardFocusHere();
	}
	ImGui::InputText( "##mapname", mapNameBuffer, sizeof( mapNameBuffer ), ImGuiInputTextFlags_CharsNoBlank );

	const bool valid = IsValidMapName( mapNameBuffer );
	if( !valid )
	{
		ImGui::TextColored( ImVec4( 1.0f, 0.6f, 0.3f, 1.0f ), "Use letters, numbers, -, _ and / only." );
	}
	if( isNewMap )
	{
		ImGui::Checkbox( "Part of the game", &mapInGame );
		UI::Tip( "Players come to it after your other levels. Change the order in Content > Levels." );
	}

	ImGui::Separator();
	ImGui::BeginDisabled( !valid );
	if( ImGui::Button( isNewMap ? "Create" : "Save" ) )
	{
		if( isNewMap )
		{
			if( document.IsDirty() )
			{
				document.Save();
			}
			document.New( mapNameBuffer );
			document.Save();
			view.camera.origin.Set( -384, 0, 160 );
			view.camera.yaw = 0.0f;
			view.camera.pitch = 15.0f;
			if( mapInGame )
			{
				Levels::Add( mapNameBuffer, -1, false );
			}
			Status( va( "Created %s", mapNameBuffer ) );
		}
		else if( document.SaveAs( mapNameBuffer ) )
		{
			Status( va( "Saved as %s", mapNameBuffer ) );
		}
		mapListDirty = true;
		ImGui::CloseCurrentPopup();
	}
	ImGui::EndDisabled();
	ImGui::SameLine();
	if( ImGui::Button( "Cancel" ) )
	{
		ImGui::CloseCurrentPopup();
	}

	ImGui::EndPopup();
}

/*
===============================================================================

	Panels

===============================================================================
*/

// the panels beside the view grow and shrink with the text, so as much fits in them as before
static void ScalePanels( float by )
{
	const char* const sides[] = { WINDOW_OUTLINER, WINDOW_INSPECTOR };
	const float most = ImGui::GetMainViewport()->Size.x * 0.32f;
	for( int i = 0; i < 2; i++ )
	{
		const ImGuiWindow* window = ImGui::FindWindowByName( sides[i] );
		ImGuiDockNode* node = window != NULL ? window->DockNode : NULL;
		while( node != NULL && node->ParentNode != NULL && node->ParentNode->SplitAxis != ImGuiAxis_X )
		{
			node = node->ParentNode;
		}
		if( node != NULL && node->ParentNode != NULL && !node->IsCentralNode() )
		{
			ImGui::DockBuilderSetNodeSize( node->ID, ImVec2( Min( idMath::Rint( node->Size.x * by ), Max( most, node->Size.x ) ), node->Size.y ) );
		}
	}
}

static void BuildDefaultLayout( ImGuiID dockId )
{
	const float large = Max( 1.0f, UI::Scale() );
	ImGui::DockBuilderRemoveNodeChildNodes( dockId );

	ImGuiID center = dockId;
	ImGuiID left = ImGui::DockBuilderSplitNode( center, ImGuiDir_Left, Min( 0.18f * large, 0.28f ), NULL, &center );
	ImGuiID right = ImGui::DockBuilderSplitNode( center, ImGuiDir_Right, Min( 0.24f * large, 0.38f ), NULL, &center );
	ImGuiID bottom = ImGui::DockBuilderSplitNode( center, ImGuiDir_Down, 0.26f, NULL, &center );

	ImGui::DockBuilderDockWindow( WINDOW_OUTLINER, left );
	ImGui::DockBuilderDockWindow( WINDOW_INSPECTOR, right );
	ImGui::DockBuilderDockWindow( WINDOW_PROBLEMS, bottom );
	ImGui::DockBuilderDockWindow( WINDOW_CONTENT_BROWSER, bottom );
	ImGui::DockBuilderFinish( dockId );
}

static idStr EntityLabel( const idMapEntity* ent, int index )
{
	const char* classname = ent->epairs.GetString( "classname", "?" );
	const char* name = ent->epairs.GetString( "name" );
	if( name[0] != '\0' )
	{
		return va( "%s  (%s)", name, classname );
	}
	return va( "%s %d", classname, index );
}

static const char* ThingIcon( const idDeclEntityDef* def );
static const char* ThingLabel( const idDeclEntityDef* def );

static void FocusSelection()
{
	idBounds bounds;
	if( document.SelectionBounds( bounds ) )
	{
		view.camera.Focus( bounds );
	}
}

// a click in a list: Ctrl adds or removes, otherwise it replaces the selection
static void ClickSelect( const Selection& sel )
{
	SelectHit( sel, ImGui::GetIO().KeyCtrl );
}

// a row's type, right-aligned and quiet
static void RowType( const char* text )
{
	const float width = ImGui::CalcTextSize( text ).x;
	ImGui::SameLine( Max( ImGui::GetCursorPosX(), ImGui::GetWindowContentRegionMax().x - width - 4.0f * UI::Scale() ) );
	ImGui::TextDisabled( "%s", text );
}

static void DrawOutliner()
{
	if( !ImGui::Begin( WINDOW_OUTLINER, &showOutliner ) )
	{
		ImGui::End();
		return;
	}

	const idMapFile* map = document.Map();
	if( map == NULL )
	{
		Hint( "No level open. Use File > New Map, or double-click a map in Content." );
		ImGui::End();
		return;
	}

	UI::SearchField( "##filter", outlinerFilter, sizeof( outlinerFilter ), "Search the level", ImGui::GetContentRegionAvail().x - ImGui::GetFrameHeight() - ImGui::GetStyle().ItemSpacing.x );
	ImGui::SameLine();
	UI::HelpButton( "panels/outliner", "About the Outliner" );
	ImGui::Spacing();

	ImGui::BeginChild( "outliner_list" );

	// the level's own brushes
	const idMapEntity* world = map->GetEntity( 0 );
	if( outlinerFilter[0] == '\0' )
	{
		const bool open = ImGui::TreeNodeEx( "Level geometry", ImGuiTreeNodeFlags_SpanAvailWidth, ICON_BRUSH "  Level geometry" );
		RowTypeProblem( ICON_BRUSH "      Level geometry", va( "%d", world->GetNumPrimitives() ), WorldProblemSeverity( -1 ), 0 );
		if( open )
		{
			for( int p = 0; p < world->GetNumPrimitives(); p++ )
			{
				const bool isBrush = world->GetPrimitive( p )->GetType() == idMapPrimitive::TYPE_BRUSH;
				const bool selected = document.selection.Contains( Selection( 0, p ) );
				const idStr label = va( "%s  %s %d##prim%d", isBrush ? ICON_BRUSH : ICON_PATCH, isBrush ? "Brush" : "Patch", p, p );
				if( ImGui::Selectable( label, selected, ImGuiSelectableFlags_AllowDoubleClick ) )
				{
					ClickSelect( Selection( 0, p ) );
					if( ImGui::IsMouseDoubleClicked( ImGuiMouseButton_Left ) )
					{
						FocusSelection();
					}
				}
				RowTypeProblem( label, "", WorldProblemSeverity( p ), 0, p );
			}
			ImGui::TreePop();
		}
	}

	// everything else, in file order
	for( int i = 1; i < map->GetNumEntities(); i++ )
	{
		const idMapEntity* ent = map->GetEntity( i );
		const idStr searchLabel = EntityLabel( ent, i );
		if( outlinerFilter[0] != '\0' && searchLabel.Find( outlinerFilter, false ) < 0 )
		{
			continue;
		}
		if( FindAnchor( map, ent->epairs.GetString( KEY_OWNER ) ) >= 0 && !( IsEditingPiece() && TopAnchorOf( map, Selection( i ) ) == PieceEditingAnchor() ) )
		{
			continue;	// part of a piece copy: the copy has the row (unless it's the piece being edited)
		}
		if( IsPrefabAnchor( ent ) )
		{
			const bool selected = document.selection.Contains( Selection( i ) );
			const idStr label = va( ICON_MODE_KITS "  %s##ent%d", ent->epairs.GetString( "name" ), i );
			if( ImGui::Selectable( label, selected, ImGuiSelectableFlags_AllowDoubleClick ) )
			{
				SelectHit( Selection( i ), ImGui::GetIO().KeyCtrl );
				if( ImGui::IsMouseDoubleClicked( ImGuiMouseButton_Left ) )
				{
					FocusSelection();
				}
			}
			RowTypeProblem( label, va( "Piece: %s", ent->epairs.GetString( KEY_PREFAB ) ), EntityProblemSeverity( i ), i );
			continue;
		}
		const char* classname = ent->epairs.GetString( "classname", "?" );
		const idDeclEntityDef* def = static_cast<const idDeclEntityDef*>( declManager->FindType( DECL_ENTITYDEF, classname, false ) );
		const char* name = ent->epairs.GetString( "name", classname );
		const bool selected = document.selection.Contains( Selection( i ) );
		const idStr label = va( "%s  %s##ent%d", def != NULL ? ThingIcon( def ) : ICON_ENTITY, name, i );
		if( ImGui::Selectable( label, selected, ImGuiSelectableFlags_AllowDoubleClick ) )
		{
			ClickSelect( Selection( i ) );
			if( ImGui::IsMouseDoubleClicked( ImGuiMouseButton_Left ) )
			{
				FocusSelection();
			}
		}
		RowTypeProblem( label, def != NULL ? ThingLabel( def ) : classname, EntityProblemSeverity( i ), i );
	}

	ImGui::EndChild();
	ImGui::End();
}

// records undo when a widget starts editing and drops the step if nothing changed
static void UndoBracket( const char* label )
{
	if( ImGui::IsItemActivated() )
	{
		document.BeginChange( label );
	}
	if( ImGui::IsItemDeactivated() && !ImGui::IsItemDeactivatedAfterEdit() && document.IsChangeOpen() )
	{
		document.CancelChange();
	}
}

static bool IsVectorKey( const char* key )
{
	static const char* vectorKeys[] = { "origin", "light_radius", "light_center", "light_target", "light_up", "light_right", "light_start", "light_end", "editor_mins", "editor_maxs" };
	for( int i = 0; i < ( int )( sizeof( vectorKeys ) / sizeof( vectorKeys[0] ) ); i++ )
	{
		if( idStr::Icmp( key, vectorKeys[i] ) == 0 )
		{
			return true;
		}
	}
	return false;
}

static bool IsColorKey( const char* key, const idDeclEntityDef* def )
{
	if( idStr::Icmp( key, "_color" ) == 0 )
	{
		return true;
	}
	return def != NULL && def->dict.FindKey( va( "editor_color %s", key ) ) != NULL;
}

static const char* ThingIcon( const idDeclEntityDef* def );
static const char* ThingLabel( const idDeclEntityDef* def );
static idStr ShortMaterialName( const char* name );

// the door's settings in plain terms; the raw keys are under Advanced
static void DrawDoorCard( idMapEntity* ent, const idDeclEntityDef* def )
{
	if( UI::BeginCard( "door", ICON_DOOR, "Door", "The violet arrow in the view shows where the door slides to. It opens when the player comes near, unless it's locked." ) )
	{
		idDict args;
		if( def != NULL )
		{
			args.Copy( def->dict );
		}
		args.Copy( ent->epairs );

		static const char* directions[] = { "Up", "Down", "East (+X)", "North (+Y)", "West (-X)", "South (-Y)" };
		static const float dirValues[] = { -1, -2, 0, 90, 180, 270 };
		const float current = args.GetFloat( "movedir", args.GetString( "angle", "0" ) );
		int dirIndex = 0;
		for( int i = 0; i < 6; i++ )
		{
			if( idMath::Fabs( current - dirValues[i] ) < 0.5f )
			{
				dirIndex = i;
			}
		}
		UI::FieldLabel( "Opens" );
		if( ImGui::Combo( "##opens", &dirIndex, directions, 6 ) )
		{
			document.BeginChange( "Door direction" );
			ent->epairs.SetFloat( "movedir", dirValues[dirIndex] );
			ent->epairs.Delete( "angle" );
			document.EndChange();
		}

		float speed = args.GetFloat( "speed", "160" );
		UI::FieldLabel( "Speed" );
		if( ImGui::SliderFloat( "##speed", &speed, 20.0f, 800.0f, "%.0f units/s" ) )
		{
			ent->epairs.SetFloat( "speed", idMath::Rint( speed ) );
			document.EndChange();
		}
		UndoBracket( "Door speed" );

		float wait = args.GetFloat( "wait", "3" );
		bool staysOpen = wait < 0.0f;
		if( !staysOpen )
		{
			UI::FieldLabel( "Closes after" );
			if( ImGui::SliderFloat( "##closes", &wait, 0.5f, 30.0f, "%.1f s" ) )
			{
				ent->epairs.SetFloat( "wait", idMath::Rint( wait * 10.0f ) / 10.0f );
				document.EndChange();
			}
			UndoBracket( "Door wait" );
		}
		if( ImGui::Checkbox( "Stays open", &staysOpen ) )
		{
			document.BeginChange( "Door wait" );
			ent->epairs.SetFloat( "wait", staysOpen ? -1.0f : 3.0f );
			document.EndChange();
		}
		ImGui::SameLine();
		bool startOpen = args.GetBool( "start_open" );
		if( ImGui::Checkbox( "Starts open", &startOpen ) )
		{
			document.BeginChange( "Door start open" );
			ent->epairs.SetBool( "start_open", startOpen );
			document.EndChange();
		}
		ImGui::SameLine();
		bool locked = args.GetInt( "locked" ) != 0;
		if( ImGui::Checkbox( "Locked", &locked ) )
		{
			document.BeginChange( "Door locked" );
			ent->epairs.SetInt( "locked", locked ? 1 : 0 );
			document.EndChange();
		}
		DrawNeedsKey( ent, "Opens for", "Only a player carrying this key gets through, as DOOM 3's key card doors" );
	}
	UI::EndCard();
}

// colour, reach and shadows of a point light
// a spot light: DOOM 3's projected lights, a pyramid from the light along its target.
// Turning the light (E) aims it. A point light lights every way, as far as its reach.
static bool IsSpotLight( const idMapEntity* ent )
{
	return ent->epairs.FindKey( "light_target" ) != NULL;
}

static void SetLightKind( idMapEntity* ent, bool spot )
{
	if( spot == IsSpotLight( ent ) )
	{
		return;
	}
	if( spot )
	{
		const idVec3 radius = ent->epairs.GetVector( "light_radius", "300 300 300" );
		const float length = Max( 64.0f, Max( radius.x, Max( radius.y, radius.z ) ) );
		ent->epairs.Set( "light_target", idVec3( 0, 0, -length ).ToString( 0 ) );
		ent->epairs.Set( "light_right", idVec3( length * 0.5f, 0, 0 ).ToString( 0 ) );
		ent->epairs.Set( "light_up", idVec3( 0, length * 0.5f, 0 ).ToString( 0 ) );
	}
	else
	{
		const float length = ent->epairs.GetVector( "light_target" ).Length();
		ent->epairs.Delete( "light_target" );
		ent->epairs.Delete( "light_right" );
		ent->epairs.Delete( "light_up" );
		ent->epairs.Delete( "light_start" );
		ent->epairs.Delete( "light_end" );
		if( ent->epairs.FindKey( "light_radius" ) == NULL )
		{
			const float reach = Max( 16.0f, length );
			ent->epairs.Set( "light_radius", idVec3( reach, reach, reach ).ToString( 0 ) );
		}
	}
}

// the light patterns a game has: DOOM 3 keeps them under lights/ (flickers, grates, fog)
static const idStrList& LightPatterns()
{
	static idStrList patterns;
	static int builtCount = -1;
	const int count = declManager->GetNumDecls( DECL_MATERIAL );
	if( count != builtCount )
	{
		builtCount = count;
		patterns.Clear();
		for( int i = 0; i < count; i++ )
		{
			const idDecl* decl = declManager->DeclByIndex( DECL_MATERIAL, i, false );
			if( decl != NULL && ( idStr::Icmpn( decl->GetName(), "lights/", 7 ) == 0 || idStr::Icmpn( decl->GetName(), "fogs/", 5 ) == 0 ) )
			{
				patterns.Append( decl->GetName() );
			}
		}
		patterns.SortWithTemplate( idSort_Str() );
	}
	return patterns;
}

static char lightPatternFilter[64] = "";

static void DrawLightCard( idMapEntity* ent )
{
	if( UI::BeginCard( "light", ICON_LIGHT, "Light", "How the light looks. The reach is how far it lights in each direction." ) )
	{
		idVec3 color = ent->epairs.GetVector( "_color", "1 1 1" );
		UI::FieldLabel( "Colour" );
		if( ImGui::ColorEdit3( "##color", color.ToFloatPtr(), ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel ) )
		{
			ent->epairs.Set( "_color", color.ToString( 3 ) );
			document.EndChange();
		}
		UndoBracket( "Light colour" );

		// point or spot
		{
			int kind = IsSpotLight( ent ) ? 1 : 0;
			UI::FieldLabel( "Kind" );
			const bool pointPicked = ImGui::RadioButton( "Point", &kind, 0 );
			UI::Tip( "Lights every way, as far as its reach" );
			ImGui::SameLine();
			const bool spotPicked = ImGui::RadioButton( "Spot", &kind, 1 );
			UI::Tip( "Lights a cone in one direction, like a lamp or a torch beam. Turn the light (E) to aim it." );
			if( pointPicked || spotPicked )
			{
				document.BeginChange( kind == 1 ? "Spot light" : "Point light" );
				SetLightKind( ent, kind == 1 );
				document.EndChange();
			}
		}

		if( !IsSpotLight( ent ) )
		{
			idVec3 radius = ent->epairs.GetVector( "light_radius", "300 300 300" );
			float reach = Max( radius.x, Max( radius.y, radius.z ) );
			const bool even = idMath::Fabs( radius.x - radius.y ) < 0.5f && idMath::Fabs( radius.y - radius.z ) < 0.5f;
			UI::FieldLabel( "Reach" );
			if( even )
			{
				if( ImGui::SliderFloat( "##reach", &reach, 16.0f, 2048.0f, "%.0f units", ImGuiSliderFlags_Logarithmic ) )
				{
					reach = idMath::Rint( reach );
					ent->epairs.Set( "light_radius", idVec3( reach, reach, reach ).ToString( 0 ) );
					document.EndChange();
				}
				UndoBracket( "Light reach" );
			}
			else
			{
				if( ImGui::DragFloat3( "##reach3", radius.ToFloatPtr(), 2.0f, 1.0f, 8192.0f, "%.0f" ) )
				{
					ent->epairs.Set( "light_radius", radius.ToString( 0 ) );
					document.EndChange();
				}
				UndoBracket( "Light reach" );
				UI::Tip( "Reach along x, y and z" );
			}
		}
		else
		{
			idVec3 target = ent->epairs.GetVector( "light_target" );
			const idVec3 right = ent->epairs.GetVector( "light_right" );
			const idVec3 up = ent->epairs.GetVector( "light_up" );
			float length = target.Length();
			float width = Max( right.Length(), up.Length() ) * 2.0f;
			UI::FieldLabel( "Length" );
			if( ImGui::SliderFloat( "##spotlength", &length, 16.0f, 2048.0f, "%.0f units", ImGuiSliderFlags_Logarithmic ) && target.Length() > 0.001f )
			{
				ent->epairs.Set( "light_target", ( target * ( idMath::Rint( length ) / target.Length() ) ).ToString( 0 ) );
				document.EndChange();
			}
			UndoBracket( "Spot length" );
			UI::FieldLabel( "Width" );
			if( ImGui::SliderFloat( "##spotwidth", &width, 8.0f, 4096.0f, "%.0f units", ImGuiSliderFlags_Logarithmic ) )
			{
				// how wide the beam is at its far end
				const float half = idMath::Rint( width * 0.5f );
				if( right.Length() > 0.001f )
				{
					ent->epairs.Set( "light_right", ( right * ( half / right.Length() ) ).ToString( 0 ) );
				}
				if( up.Length() > 0.001f )
				{
					ent->epairs.Set( "light_up", ( up * ( half / up.Length() ) ).ToString( 0 ) );
				}
				document.EndChange();
			}
			UndoBracket( "Spot width" );
			UI::Tip( "How wide the beam is where it ends" );
		}

		// the light's pattern: plain, or one of the game's (flicker, grate, fog...)
		{
			const char* pattern = ent->epairs.GetString( "texture" );
			UI::FieldLabel( "Pattern" );
			idStr shown = pattern[0] != '\0' ? idStr( pattern ) : idStr( "Plain" );
			shown.StripLeadingOnce( "lights/" );
			if( ImGui::Button( va( "%s##pattern", shown.c_str() ), ImVec2( -FLT_MIN, 0 ) ) )
			{
				lightPatternFilter[0] = '\0';
				ImGui::OpenPopup( "lightpattern" );
			}
			UI::Tip( "What the light looks like: plain, or a pattern from the game, such as a flicker, a grate's shadow or a fog" );
			if( ImGui::BeginPopup( "lightpattern" ) )
			{
				UI::SearchField( "##patternfilter", lightPatternFilter, sizeof( lightPatternFilter ), "Find a pattern" );
				ImGui::BeginChild( "patterns", ImVec2( 320.0f * UI::Scale(), 320.0f * UI::Scale() ) );
				if( ImGui::Selectable( "Plain", pattern[0] == '\0' ) )
				{
					document.BeginChange( "Light pattern" );
					ent->epairs.Delete( "texture" );
					document.EndChange();
					ImGui::CloseCurrentPopup();
				}
				const idStrList& patterns = LightPatterns();
				for( int i = 0; i < patterns.Num(); i++ )
				{
					if( lightPatternFilter[0] != '\0' && idStr::FindText( patterns[i], lightPatternFilter, false ) < 0 )
					{
						continue;
					}
					idStr label = patterns[i];
					label.StripLeadingOnce( "lights/" );
					if( ImGui::Selectable( label.c_str(), patterns[i].Icmp( pattern ) == 0 ) )
					{
						document.BeginChange( "Light pattern" );
						ent->epairs.Set( "texture", patterns[i] );
						document.EndChange();
						ImGui::CloseCurrentPopup();
					}
				}
				if( patterns.Num() == 0 )
				{
					ImGui::TextDisabled( "This project has no light patterns (materials under lights/)." );
				}
				ImGui::EndChild();
				ImGui::EndPopup();
			}
		}

		bool shadows = !ent->epairs.GetBool( "noshadows" );
		if( ImGui::Checkbox( "Casts shadows", &shadows ) )
		{
			document.BeginChange( "Light shadows" );
			if( shadows )
			{
				ent->epairs.Delete( "noshadows" );
			}
			else
			{
				ent->epairs.SetBool( "noshadows", true );
			}
			document.EndChange();
		}
	}
	UI::EndCard();
}

// every key and value, for when the friendly cards don't cover something
static void DrawAdvancedCard( idMapEntity* ent, const idDeclEntityDef* def )
{
	if( UI::BeginCardAt( 1, "advanced", ICON_ADVANCED, "Advanced", "Every setting this thing has, as the raw keys and values the game reads.", false ) )
	{
		int deleteIndex = -1;
		const bool isWorld = document.selection.Primary().entity == 0;

		if( ImGui::BeginTable( "keys", 3, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg ) )
		{
			ImGui::TableSetupColumn( "Key", ImGuiTableColumnFlags_WidthStretch, 0.4f );
			ImGui::TableSetupColumn( "Value", ImGuiTableColumnFlags_WidthStretch, 0.6f );
			ImGui::TableSetupColumn( "", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFrameHeight() );

			for( int i = 0; i < ent->epairs.GetNumKeyVals(); i++ )
			{
				const idKeyValue* kv = ent->epairs.GetKeyVal( i );
				const idStr key = kv->GetKey();
				const idStr value = kv->GetValue();

				ImGui::PushID( i );
				ImGui::TableNextRow();
				ImGui::TableNextColumn();
				ImGui::AlignTextToFramePadding();
				ImGui::TextDisabled( "%s", key.c_str() );
				if( def != NULL && ImGui::IsItemHovered() )
				{
					const char* help = def->dict.GetString( va( "editor_var %s", key.c_str() ) );
					if( help[0] == '\0' )
					{
						help = def->dict.GetString( va( "editor_color %s", key.c_str() ) );
					}
					if( help[0] != '\0' )
					{
						ImGui::SetTooltip( "%s", help );
					}
				}

				ImGui::TableNextColumn();
				ImGui::SetNextItemWidth( -FLT_MIN );

				if( key.Icmp( "classname" ) == 0 && isWorld )
				{
					ImGui::TextDisabled( "%s", value.c_str() );
				}
				else if( IsColorKey( key, def ) )
				{
					idVec3 color = ent->epairs.GetVector( key );
					if( ImGui::ColorEdit3( "##v", color.ToFloatPtr(), ImGuiColorEditFlags_Float ) )
					{
						ent->epairs.Set( key, color.ToString( 3 ) );
						document.EndChange();
					}
					UndoBracket( va( "Edit %s", key.c_str() ) );
				}
				else if( IsVectorKey( key ) )
				{
					idVec3 v = ent->epairs.GetVector( key );
					if( ImGui::DragFloat3( "##v", v.ToFloatPtr(), 1.0f ) )
					{
						if( key.Icmp( "origin" ) == 0 )
						{
							// move the brushes with the origin so the entity stays in one piece
							document.TranslateSelection( v - ent->epairs.GetVector( "origin" ) );
							ent->epairs.Set( "origin", v.ToString( 2 ) );
						}
						else
						{
							ent->epairs.Set( key, v.ToString( 2 ) );
						}
						document.EndChange();
					}
					UndoBracket( va( "Edit %s", key.c_str() ) );
				}
				else
				{
					char buffer[1024];
					idStr::Copynz( buffer, value.c_str(), sizeof( buffer ) );
					if( ImGui::InputText( "##v", buffer, sizeof( buffer ) ) )
					{
						// a brush entity's model is named after it, so renaming moves the model name too
						if( key.Icmp( "name" ) == 0 && ent->GetNumPrimitives() > 0 && value.Icmp( ent->epairs.GetString( "model" ) ) == 0 )
						{
							ent->epairs.Set( "model", buffer );
						}
						ent->epairs.Set( key, buffer );
						document.EndChange();
					}
					UndoBracket( va( "Edit %s", key.c_str() ) );
				}

				ImGui::TableNextColumn();
				if( key.Icmp( "classname" ) != 0 && UI::IconButton( "remove", ICON_CLOSE, va( "Remove %s", key.c_str() ) ) )
				{
					deleteIndex = i;
				}
				ImGui::PopID();
			}
			ImGui::EndTable();
		}

		if( deleteIndex >= 0 )
		{
			const idStr key = ent->epairs.GetKeyVal( deleteIndex )->GetKey();
			document.BeginChange( va( "Remove %s", key.c_str() ) );
			ent->epairs.Delete( key );
			document.EndChange();
		}

		// add a key
		ImGui::Spacing();
		UI::SectionLabel( "Add a setting" );
		const float buttonWidth = ImGui::GetFrameHeight();
		ImGui::SetNextItemWidth( ( ImGui::GetContentRegionAvail().x - buttonWidth ) * 0.4f );
		ImGui::InputTextWithHint( "##newkey", "key", newKeyName, sizeof( newKeyName ), ImGuiInputTextFlags_CharsNoBlank );
		ImGui::SameLine();
		ImGui::SetNextItemWidth( ImGui::GetContentRegionAvail().x - buttonWidth - ImGui::GetStyle().ItemSpacing.x );
		ImGui::InputTextWithHint( "##newvalue", "value", newKeyValue, sizeof( newKeyValue ) );
		ImGui::SameLine();
		if( UI::IconButton( "add", ICON_PLUS, "Add this setting", false, newKeyName[0] != '\0' ) )
		{
			document.BeginChange( va( "Add %s", newKeyName ) );
			ent->epairs.Set( newKeyName, newKeyValue );
			document.EndChange();
			newKeyName[0] = '\0';
			newKeyValue[0] = '\0';
		}

		// settings the definition documents but the entity doesn't set yet
		if( def != NULL )
		{
			bool header = false;
			for( int i = 0; i < def->dict.GetNumKeyVals(); i++ )
			{
				const idKeyValue* kv = def->dict.GetKeyVal( i );
				idStr key = kv->GetKey();
				if( !key.StripLeadingOnce( "editor_var " ) || ent->epairs.FindKey( key ) != NULL )
				{
					continue;
				}
				if( !header )
				{
					ImGui::Spacing();
					UI::SectionLabel( "Also available" );
					header = true;
				}
				ImGui::PushID( key.c_str() );
				if( UI::IconButton( "addvar", ICON_PLUS, va( "Add %s: %s", key.c_str(), kv->GetValue().c_str() ) ) )
				{
					document.BeginChange( va( "Add %s", key.c_str() ) );
					ent->epairs.Set( key, def->dict.GetString( key ) );
					document.EndChange();
				}
				ImGui::SameLine();
				ImGui::AlignTextToFramePadding();
				ImGui::TextUnformatted( key.c_str() );
				UI::Tip( kv->GetValue().c_str() );
				ImGui::PopID();
			}
		}
	}
	UI::EndCard();
}

// Resizes about the bottom centre, so things stay on the floor they stand on.
// No undo step of its own: callers wrap it.
static void ResizeSelection( const idBounds& bounds, const idVec3& size )
{
	const idVec3 oldSize = bounds[1] - bounds[0];
	idVec3 scale;
	for( int i = 0; i < 3; i++ )
	{
		scale[i] = ( oldSize[i] > 0.01f && size[i] >= 1.0f ) ? size[i] / oldSize[i] : 1.0f;
	}
	if( scale.Compare( idVec3( 1, 1, 1 ), 0.0001f ) )
	{
		return;
	}

	const idVec3 anchor( ( bounds[0].x + bounds[1].x ) * 0.5f, ( bounds[0].y + bounds[1].y ) * 0.5f, bounds[0].z );
	const idMat3 linear( scale.x, 0, 0, 0, scale.y, 0, 0, 0, scale.z );
	const idVec3 translation( anchor.x - anchor.x * scale.x, anchor.y - anchor.y * scale.y, anchor.z - anchor.z * scale.z );
	document.TransformSelection( linear, translation );
}

// position and size of the selection, and which way a lone point entity faces
static void DrawPlacementCard()
{
	idBounds bounds;
	if( !document.CanTransformSelection() || !document.SelectionBounds( bounds ) )
	{
		return;
	}

	if( UI::BeginCard( "placement", ICON_MOVE, "Placement", "Where it is and how big. Position is the bottom centre, where things stand. Drag a number or click it to type." ) )
	{
		const float grid = editor_snap.GetBool() ? GridSize() : 1.0f;

		idVec3 position( ( bounds[0].x + bounds[1].x ) * 0.5f, ( bounds[0].y + bounds[1].y ) * 0.5f, bounds[0].z );
		const idVec3 oldPosition = position;
		UI::FieldLabel( "Position" );
		// these drags are bracketed by UndoBracket: one undo step per drag
		if( ImGui::DragFloat3( "##position", position.ToFloatPtr(), grid * 0.25f, 0, 0, "%.0f" ) )
		{
			document.TranslateSelection( position - oldPosition );
			document.EndChange();
		}
		UndoBracket( "Move" );

		const bool pointEntity = document.selection.Num() == 1 && document.selection.Primary().primitive < 0 &&
								 document.selection.Primary().entity != 0 && document.SelectedEntity()->GetNumPrimitives() == 0;
		if( !pointEntity )
		{
			idVec3 size = bounds[1] - bounds[0];
			UI::FieldLabel( "Size" );
			if( ImGui::DragFloat3( "##size", size.ToFloatPtr(), grid * 0.25f, 1.0f, 65536.0f, "%.0f" ) )
			{
				ResizeSelection( bounds, size );
				document.EndChange();
			}
			UndoBracket( "Resize" );
			UI::Tip( "Width, depth and height" );
		}
		else
		{
			// which way it faces, as a compass angle
			idMapEntity* ent = document.SelectedEntity();
			idMat3 axis;
			EntityAxis( ent, axis );
			float yaw = RAD2DEG( atan2( axis[0].y, axis[0].x ) );
			UI::FieldLabel( "Facing" );
			ImGui::SetNextItemWidth( ImGui::GetContentRegionAvail().x - ( ImGui::GetFrameHeight() + ImGui::GetStyle().ItemSpacing.x ) * 2.0f );
			if( ImGui::DragFloat( "##facing", &yaw, 1.0f, -360.0f, 360.0f, "%.0f deg" ) )
			{
				yaw = idMath::AngleNormalize360( idMath::Rint( yaw ) );
				ent->epairs.Delete( "rotation" );
				ent->epairs.SetFloat( "angle", yaw );
				document.EndChange();
			}
			UndoBracket( "Facing" );
			UI::Tip( "0 faces east (+X), 90 north (+Y). The arrow in the view shows it." );
			ImGui::SameLine();
			if( UI::IconButton( "turnl", ICON_TURN_LEFT, "Turn 90 degrees left (,)" ) )
			{
				TurnSelection( 90.0f );
			}
			ImGui::SameLine();
			if( UI::IconButton( "turnr", ICON_TURN_RIGHT, "Turn 90 degrees right (.)" ) )
			{
				TurnSelection( -90.0f );
			}
		}
	}
	UI::EndCard();
}

static void DrawMaterialField( const char* current, int key )
{
	if( brushMaterialFor != key )
	{
		idStr::Copynz( brushMaterialBuffer, current, sizeof( brushMaterialBuffer ) );
		brushMaterialFor = key;
	}

	DrawMaterialThumb( current, ImGui::GetFrameHeight() * 2.0f + ImGui::GetStyle().ItemSpacing.y );
	ImGui::SameLine();
	ImGui::BeginGroup();
	ImGui::PushFont( UI::Font( UI::FONT_BOLD ) );
	ImGui::TextUnformatted( ShortMaterialName( current ).c_str() );
	ImGui::PopFont();
	ImGui::TextDisabled( "%s", current );
	ImGui::EndGroup();

	const float buttonWidth = ImGui::GetFrameHeight();
	ImGui::SetNextItemWidth( ImGui::GetContentRegionAvail().x - ( buttonWidth + ImGui::GetStyle().ItemSpacing.x ) * 3.0f );
	const bool entered = ImGui::InputTextWithHint( "##material", "material name", brushMaterialBuffer, sizeof( brushMaterialBuffer ), ImGuiInputTextFlags_EnterReturnsTrue );
	ImGui::SameLine();
	if( UI::IconButton( "apply", ICON_OK, "Use the material typed here (Enter)" ) || entered )
	{
		document.SetMaterial( brushMaterialBuffer );
	}
	ImGui::SameLine();
	if( UI::IconButton( "usecurrent", ICON_PAINT, va( "Use the paint material (%s)", currentMaterial.c_str() ) ) )
	{
		document.SetMaterial( currentMaterial );
		idStr::Copynz( brushMaterialBuffer, currentMaterial.c_str(), sizeof( brushMaterialBuffer ) );
	}
	ImGui::SameLine();
	if( UI::IconButton( "editmaterial", ICON_SETTINGS, "Open this material in the Material panel" ) )
	{
		OpenMaterialPanel( current );
	}
}

static void FitSelectedFaces()
{
	if( !document.selection.IsFaces() )
	{
		return;
	}
	document.BeginChange( "Fit texture" );
	for( int i = 0; i < document.selection.Num(); i++ )
	{
		const Selection& sel = document.selection[i];
		idMapBrush* brush = static_cast<idMapBrush*>( document.Map()->GetEntity( sel.entity )->GetPrimitive( sel.primitive ) );
		FitTexture( brush, sel.side, ( float )faceRepeats[0], ( float )faceRepeats[1] );
	}
	document.EndChange();
}

// applies an edit to every selected face; live edits (drags) get their undo step from UndoBracket
template< typename func_t >
static void EditFaces( const char* label, func_t edit, bool live = false )
{
	if( !live )
	{
		document.BeginChange( label );
	}
	for( int i = 0; i < document.selection.Num(); i++ )
	{
		const Selection& sel = document.selection[i];
		idMapBrush* brush = static_cast<idMapBrush*>( document.Map()->GetEntity( sel.entity )->GetPrimitive( sel.primitive ) );
		idMapBrushSide* side = brush->GetSide( sel.side );
		TextureAlign align = GetTextureAlign( side );
		edit( align );
		SetTextureAlign( side, align );
	}
	document.EndChange();
}

static void DrawFaceInspector()
{
	idMapBrushSide* face = document.SelectedFace();
	const Selection primary = document.selection.Primary();

	if( UI::BeginCard( "facematerial", ICON_PAINT, "Material", "What the selected faces are made of. The Paint tab (2) paints faces by clicking them." ) )
	{
		DrawMaterialField( face->GetMaterial(), ( primary.entity * 1000 + primary.primitive ) * 100 + primary.side + 50000000 );
	}
	UI::EndCard();

	if( UI::BeginCard( "texture", ICON_FIT, "Texture", "How the material's texture lies on the face: shift it, change how big it repeats, or turn it." ) )
	{
		const TextureAlign align = GetTextureAlign( face );
		const float grid = GridSize();

		idVec2 offset = align.offset;
		UI::FieldLabel( "Offset" );
		if( ImGui::DragFloat2( "##offset", offset.ToFloatPtr(), 1.0f, 0, 0, "%.1f" ) )
		{
			const idVec2 delta = offset - align.offset;
			EditFaces( "Texture offset", [&]( TextureAlign & a )
			{
				a.offset += delta;
			}, true );
		}
		UndoBracket( "Texture offset" );

		idVec2 tile = align.tile;
		UI::FieldLabel( "Tile size" );
		if( ImGui::DragFloat2( "##tile", tile.ToFloatPtr(), 1.0f, -4096.0f, 4096.0f, "%.1f" ) )
		{
			EditFaces( "Texture size", [&]( TextureAlign & a )
			{
				a.tile = tile;
			}, true );
		}
		UndoBracket( "Texture size" );
		UI::Tip( "Map units covered by one copy of the texture. Negative flips it." );

		float rotation = align.rotation;
		UI::FieldLabel( "Rotation" );
		if( ImGui::DragFloat( "##rotation", &rotation, 1.0f, -360.0f, 360.0f, "%.1f deg" ) )
		{
			EditFaces( "Texture rotation", [&]( TextureAlign & a )
			{
				a.rotation = rotation;
			}, true );
		}
		UndoBracket( "Texture rotation" );

		// nudges by the grid, for lining up without dragging
		UI::FieldLabel( "Nudge" );
		ImGui::Dummy( ImVec2( 0, 0 ) );
		ImGui::SameLine( 0.0f, 0.0f );
		if( ImGui::ArrowButton( "##left", ImGuiDir_Left ) )
		{
			EditFaces( "Texture offset", [&]( TextureAlign & a )
			{
				a.offset.x -= grid;
			} );
		}
		ImGui::SameLine();
		if( ImGui::ArrowButton( "##right", ImGuiDir_Right ) )
		{
			EditFaces( "Texture offset", [&]( TextureAlign & a )
			{
				a.offset.x += grid;
			} );
		}
		ImGui::SameLine();
		if( ImGui::ArrowButton( "##up", ImGuiDir_Up ) )
		{
			EditFaces( "Texture offset", [&]( TextureAlign & a )
			{
				a.offset.y -= grid;
			} );
		}
		ImGui::SameLine();
		if( ImGui::ArrowButton( "##down", ImGuiDir_Down ) )
		{
			EditFaces( "Texture offset", [&]( TextureAlign & a )
			{
				a.offset.y += grid;
			} );
		}
		ImGui::SameLine();
		if( UI::IconButton( "turn90", ICON_TURN_RIGHT, "Turn the texture 90 degrees" ) )
		{
			EditFaces( "Texture rotation", [&]( TextureAlign & a )
			{
				a.rotation = idMath::AngleNormalize180( a.rotation + 90.0f );
			} );
		}

		ImGui::Spacing();
		if( ImGui::Button( "Flip across" ) )
		{
			EditFaces( "Flip texture", [&]( TextureAlign & a )
			{
				a.tile.x = -a.tile.x;
			} );
		}
		ImGui::SameLine();
		if( ImGui::Button( "Flip up-down" ) )
		{
			EditFaces( "Flip texture", [&]( TextureAlign & a )
			{
				a.tile.y = -a.tile.y;
			} );
		}
		ImGui::SameLine();
		if( ImGui::Button( "Reset" ) )
		{
			EditFaces( "Reset texture", [&]( TextureAlign & a )
			{
				a.offset.Zero();
				a.tile.Set( 128.0f, 128.0f );
				a.rotation = 0.0f;
			} );
		}
		UI::Tip( "Straight, unshifted, one copy per 128 units" );

		if( ImGui::Button( ICON_FIT "  Fit" ) )
		{
			FitSelectedFaces();
		}
		UI::Tip( "Stretch the texture to cover the face exactly this many times across and up" );
		ImGui::SameLine();
		ImGui::SetNextItemWidth( ImGui::GetContentRegionAvail().x );
		ImGui::InputInt2( "##times", faceRepeats );
		faceRepeats[0] = idMath::ClampInt( 1, 64, faceRepeats[0] );
		faceRepeats[1] = idMath::ClampInt( 1, 64, faceRepeats[1] );

		ImGui::Checkbox( "Texture lock", &document.textureLock );
		UI::Tip( "Keep textures in place on surfaces when you move, turn or resize brushes." );
	}
	UI::EndCard();
}

// carve, cut, corners, and turning level brushes into doors and other brush things
static void DrawShapeCard()
{
	idList<Selection> brushes;
	document.SelectedBrushes( brushes );
	if( brushes.Num() == 0 )
	{
		return;
	}

	if( UI::BeginCard( "shape", ICON_CORNERS, "Shape", "Ways to reshape brushes. Carve cuts the selection out of whatever it overlaps: put a box through a wall and carve it for a doorway." ) )
	{
		if( ImGui::Button( ICON_CARVE "  Carve" ) )
		{
			const int pieces = document.SubtractSelection();
			Status( pieces > 0 ? va( "Carved out; %d pieces left around it.", pieces ) : "Nothing to carve: the selection doesn't overlap any other brush." );
			UI::EndCard();
			return;
		}
		UI::Tip( "Cut the selected brushes out of every brush they overlap, then remove them. For doorways, windows and alcoves." );
		ImGui::SameLine();
		if( ImGui::Button( ICON_CLIP "  Cut" ) )
		{
			SetTool( GIZMO_CLIP );
		}
		UI::Tip( "Cut the selected brushes in two along a line you click (C)" );
		ImGui::SameLine();
		if( ImGui::Button( ICON_CORNERS "  Corners" ) )
		{
			SetTool( GIZMO_VERTEX );
		}
		UI::Tip( "Drag the corners of the selected brushes (V)" );

		// only the level's own brushes can be turned into something
		bool allLevel = true;
		for( int i = 0; i < document.selection.Num(); i++ )
		{
			allLevel &= ( document.selection[i].entity == 0 );
		}
		if( allLevel )
		{
			ImGui::Spacing();
			UI::SectionLabel( "Turn into" );
			const int count = declManager->GetNumDecls( DECL_ENTITYDEF );
			int shown = 0;
			for( int i = 0; i < count; i++ )
			{
				const idDeclEntityDef* def = static_cast<const idDeclEntityDef*>( declManager->DeclByIndex( DECL_ENTITYDEF, i, true ) );
				if( def == NULL || !IsBrushThing( def ) || !IsFeaturedBrushThing( def ) )
				{
					continue;
				}
				const char* buttonText = va( "%s  %s", ThingIcon( def ), ThingLabel( def ) );
				TileFlow( shown++, ImGui::CalcTextSize( buttonText ).x + ImGui::GetStyle().FramePadding.x * 2.0f );
				if( ImGui::Button( buttonText ) )
				{
					if( document.GroupSelection( def->GetName() ) >= 0 )
					{
						Status( va( "Made a %s.", ThingLabel( def ) ) );
					}
				}
				UI::Tip( def->dict.GetString( "editor_usage" ) );
			}
			TileFlow( shown, ImGui::CalcTextSize( ICON_SEARCH "  More types" ).x + ImGui::GetStyle().FramePadding.x * 2.0f );
			if( ImGui::Button( ICON_SEARCH "  More types" ) )
			{
				ImGui::OpenPopup( "turninto_more" );
			}
			UI::Tip( "Every type that's made of brushes: movers, triggers, and the game's own" );
			if( const idDeclEntityDef* def = BrushThingMenu( "turninto_more" ) )
			{
				if( document.GroupSelection( def->GetName() ) >= 0 )
				{
					Status( va( "Made a %s.", ThingLabel( def ) ) );
				}
			}
		}
	}
	UI::EndCard();
}

// the selected curves: their points, which side shows, the texture and how smooth they are
static void DrawCurveCard()
{
	idList<Selection> patches;
	document.SelectedPatches( patches );
	if( patches.Num() == 0 )
	{
		return;
	}
	const idMapPatch* first = static_cast<const idMapPatch*>( document.Map()->GetEntity( patches[0].entity )->GetPrimitive( patches[0].primitive ) );

	if( UI::BeginCard( "curve", ICON_PATCH, "Curve", "A smooth surface shaped by a grid of points: pipes, arches, rounded corners, terrain. Curves are thin: they don't seal the level, so keep brushes behind them." ) )
	{
		if( ImGui::Button( ICON_CORNERS "  Points" ) )
		{
			SetTool( GIZMO_VERTEX );
		}
		UI::Tip( "Drag the curve's points to bend it (V). Each point pulls the surface toward it." );
		ImGui::SameLine();
		if( ImGui::Button( ICON_TURN_LEFT "  Flip" ) )
		{
			FlipSelectedCurves();
			Status( "Flipped: the curve now shows on its other side." );
		}
		UI::Tip( "Curves show from one side only. Flip turns them to face the other way." );
		ImGui::SameLine();
		if( ImGui::Button( ICON_FIT "  Fit" ) )
		{
			FitSelectedCurves();
			Status( "The texture is spread evenly over the curve again, at its own size." );
		}
		UI::Tip( "Spread the texture evenly over the curve at the material's own size, after bending it." );

		if( UI::Depth() >= 1 )
		{
			ImGui::Spacing();
			UI::FieldLabel( "Smoothness", 120.0f * UI::Scale() );
			static const char* levels[] = { "Automatic", "Low", "Medium", "High" };
			static const int steps[] = { 0, 2, 4, 8 };
			const int current = first->GetExplicitlySubdivided() ? first->GetHorzSubdivisions() : 0;
			int pick = 0;
			for( int i = 0; i < 4; i++ )
			{
				if( steps[i] == current )
				{
					pick = i;
				}
			}
			ImGui::SetNextItemWidth( -1.0f );
			if( ImGui::Combo( "##smoothness", &pick, levels, 4 ) )
			{
				SetSelectedCurvesSmoothness( steps[pick] );
			}
			UI::Tip( "How finely the curve is cut into triangles. Automatic follows the bend; a fixed number keeps big curves light (patchDef3)." );
			ImGui::TextDisabled( "%d x %d points", first->GetWidth(), first->GetHeight() );
		}
	}
	UI::EndCard();
}

static void DrawPrimitiveInspector( idMapPrimitive* prim )
{
	const bool isBrush = prim->GetType() == idMapPrimitive::TYPE_BRUSH;
	DrawPlacementCard();
	DrawShapeCard();
	DrawCurveCard();

	if( UI::BeginCard( "look", ICON_PAINT, "Material", isBrush ? "What the brush is made of. Shift+click a single face in the view to change just that face; the Paint tab (2) paints by clicking." : "What the curve is made of. The Paint tab (2) paints by clicking." ) )
	{
		const Selection primary = document.selection.Primary();
		const char* current = isBrush ? static_cast<idMapBrush*>( prim )->GetSide( 0 )->GetMaterial() : static_cast<idMapPatch*>( prim )->GetMaterial();
		DrawMaterialField( current, primary.entity * 100000 + primary.primitive );

		if( isBrush )
		{
			idMapBrush* brush = static_cast<idMapBrush*>( prim );
			if( ImGui::TreeNode( "Faces", "Faces (%d)", brush->GetNumSides() ) )
			{
				for( int s = 0; s < brush->GetNumSides(); s++ )
				{
					if( ImGui::Selectable( va( "%d   %s##face%d", s, ShortMaterialName( brush->GetSide( s )->GetMaterial() ).c_str(), s ) ) )
					{
						document.selection.Set( Selection( primary.entity, primary.primitive, s ) );
					}
					UI::Tip( brush->GetSide( s )->GetMaterial() );
				}
				ImGui::TreePop();
			}
		}
	}
	UI::EndCard();
}

// play the level just long enough to bake its bounced light (light grid) and reflections (probes)
static void BakeLighting()
{
	if( !document.IsOpen() )
	{
		return;
	}
	whenPlayingCommand = "bakeLightGrids; bakeEnvironmentProbes; editorStop; editorBakeDone";
	Status( "Baking the lighting: the level plays for a moment while it works..." );
	cmdSystem->BufferCommandText( CMD_EXEC_APPEND, "editorPlay\n" );
}

// worldspawn: how bright the level is where no light reaches
static void DrawLevelLightingCard( idMapEntity* ent )
{
	if( UI::BeginCard( "levellight", ICON_LIGHT, "Lighting", "Fill light is how bright the level is where none of your lights reach. Keep it low so your lights stand out; baking lighting replaces it with light bounced from your lights." ) )
	{
		float fill = ent->epairs.GetFloat( "fill_light", "0.12" );
		UI::FieldLabel( "Fill light" );
		if( ImGui::SliderFloat( "##fill", &fill, 0.0f, 1.0f, fill <= 0.0f ? "None: pitch dark" : "%.2f" ) )
		{
			ent->epairs.Set( "fill_light", va( "%.2f", fill ) );
			document.EndChange();
		}
		UndoBracket( "Fill light" );
		UI::Tip( "0 is pitch dark away from lights; 1 lights everything evenly" );

		// looks: a starting point for the whole level's mood
		struct look_t
		{
			const char*	name;
			float		fill;
			const char*	tip;
		};
		static const look_t looks[] =
		{
			{ "Bright",		0.30f,	"Everything easy to see; lights add highlights" },
			{ "Normal",		0.12f,	"Shapes show in the dark; lights set the mood" },
			{ "Moody",		0.05f,	"Dark corners; light pools where you place lights" },
			{ "Pitch dark",	0.00f,	"Only your lights (and a flashlight) show anything" },
		};
		UI::FieldLabel( "Look" );
		for( int i = 0; i < ( int )( sizeof( looks ) / sizeof( looks[0] ) ); i++ )
		{
			if( i > 0 )
			{
				ImGui::SameLine();
			}
			const bool active = idMath::Fabs( fill - looks[i].fill ) < 0.005f;
			if( active )
			{
				ImGui::PushStyleColor( ImGuiCol_Button, UI::Accent( 0.35f ) );
			}
			if( ImGui::SmallButton( looks[i].name ) )
			{
				document.BeginChange( "Light look" );
				ent->epairs.Set( "fill_light", va( "%.2f", looks[i].fill ) );
				document.EndChange();
			}
			if( active )
			{
				ImGui::PopStyleColor();
			}
			UI::Tip( looks[i].tip );
		}

		ImGui::Spacing();
		if( ImGui::Button( ICON_SPARKLES "  Bake lighting", ImVec2( -FLT_MIN, 0 ) ) )
		{
			BakeLighting();
		}
		UI::Tip( "Light bounces off walls and floors into the corners, and shiny surfaces reflect the room. Baking works it out once and saves it with the level: it plays the level for a moment, bakes, and stops. Bake again after moving lights or walls." );
	}
	UI::EndCard();
}

// links: what this thing triggers, follows or is bound to, and what links to it
static bool			linkPicking = false;	// the next click in the view picks what the selection links to
static int			linkSource = -1;
static int			linkRuleKind = -1;		// picking for a rule's Do (Rules::doKind_t), or -1 for a plain link

static int EntityIndexByName( const char* name )
{
	const idMapFile* map = document.Map();
	if( map == NULL || name == NULL || name[0] == '\0' )
	{
		return -1;
	}
	for( int i = 0; i < map->GetNumEntities(); i++ )
	{
		if( idStr::Icmp( map->GetEntity( i )->epairs.GetString( "name" ), name ) == 0 )
		{
			return i;
		}
	}
	return -1;
}

// rules and links name things; call inside a change
static void EnsureName( idMapEntity* ent )
{
	if( ent->epairs.GetString( "name" )[0] == '\0' )
	{
		ent->epairs.Set( "name", document.Map()->GetUniqueEntityName( ent->epairs.GetString( "classname" ) ) );
	}
}

// links the source to what was clicked, under the first free target key
static void FinishLinkPick( const Selection& hit )
{
	linkPicking = false;
	idMapFile* map = document.Map();
	if( map == NULL || linkSource <= 0 || linkSource >= map->GetNumEntities() || hit.IsEmpty() || hit.entity <= 0 || hit.entity == linkSource )
	{
		Status( "Nothing linked: pick another thing in the view." );
		return;
	}
	idMapEntity* source = map->GetEntity( linkSource );
	idMapEntity* target = map->GetEntity( hit.entity );
	document.BeginChange( "Link" );
	if( target->epairs.GetString( "name" )[0] == '\0' )
	{
		target->epairs.Set( "name", map->GetUniqueEntityName( target->epairs.GetString( "classname" ) ) );
	}
	const idStr targetName = target->epairs.GetString( "name" );
	if( linkRuleKind >= 0 )
	{
		// a rule's Do: Set off goes in a target key, the others in a rule key
		Rules::do_t d;
		d.kind = ( Rules::doKind_t )linkRuleKind;
		d.thing = targetName;
		d.arg = Rules::DoDefaultArg( d.kind );
		d.after = Cutscene::TimeForNewDo( source );
		linkRuleKind = -1;
		idList<Rules::do_t> dos;
		Rules::Read( source, dos );
		for( int i = 0; i < dos.Num(); i++ )
		{
			if( dos[i].kind == d.kind && dos[i].thing.Icmp( d.thing ) == 0 && dos[i].after <= 0.0f )
			{
				document.EndChange();
				Status( va( "%s already does that.", source->epairs.GetString( "name" ) ) );
				return;
			}
		}
		EnsureName( source );
		const idStr ruleKey = Rules::Add( source, d );
		document.EndChange();
		Help::Event( va( "rule.added:%s", Rules::DoName( d.kind ) ) );
		document.selection.Set( Selection( linkSource ) );
		Status( va( "%s: %s (%s).", source->epairs.GetString( "name" ), Rules::Sentence( d ).c_str(), ruleKey.c_str() ) );
		return;
	}
	idStr key = "target";
	for( int n = 1; source->epairs.FindKey( key ) != NULL; n++ )
	{
		if( idStr::Icmp( source->epairs.GetString( key ), targetName ) == 0 )
		{
			document.EndChange();
			Status( va( "%s already links to %s.", source->epairs.GetString( "name" ), targetName.c_str() ) );
			return;
		}
		key = va( "target%d", n );
	}
	source->epairs.Set( key, targetName );
	document.EndChange();
	document.selection.Set( Selection( linkSource ) );
	Status( va( "%s now links to %s (%s).", source->epairs.GetString( "name" ), targetName.c_str(), key.c_str() ) );
}

// what a link does, in plain words: Create shows these, Understand and up the key itself
static const char* LinkVerb( const char* key )
{
	if( idStr::Icmp( key, "bind" ) == 0 )
	{
		return "Rides on";
	}
	if( idStr::Icmpn( key, "guitarget", 9 ) == 0 )
	{
		return "Its screen sets off";
	}
	if( idStr::Icmp( key, "cameraTarget" ) == 0 )
	{
		return "Shows what is seen by";
	}
	return "Sets off";
}

static void DrawLinksCard( idMapEntity* ent )
{
	const idMapFile* map = document.Map();
	if( map == NULL )
	{
		return;
	}
	// Links are wiring, not making: at Create they stay a quiet "More: Links" line, so a new
	// level maker isn't asked to understand targets before the When/Do cards give them a friendlier way
	if( UI::BeginCardAt( 1, "links", ICON_DETACH, "Links", "What this thing sets off or rides on, and what sets it off. The view draws links as arrows: yellow from the selection, orange to it.", true ) )
	{
		const bool showKeys = UI::Depth() >= 2;
		const idStr myName = ent->epairs.GetString( "name" );
		idStr removeKey;
		bool any = false;
		for( int i = 0; i < ent->epairs.GetNumKeyVals(); i++ )
		{
			const idKeyValue* kv = ent->epairs.GetKeyVal( i );
			if( !IsLinkKey( kv->GetKey(), kv->GetValue() ) )
			{
				continue;
			}
			any = true;
			ImGui::PushID( i );
			const int index = EntityIndexByName( kv->GetValue() );
			ImGui::AlignTextToFramePadding();
			ImGui::TextDisabled( "%s", showKeys ? kv->GetKey().c_str() : LinkVerb( kv->GetKey() ) );
			ImGui::SameLine();
			if( index < 0 )
			{
				ImGui::TextColored( ImVec4( 1.0f, 0.7f, 0.2f, 1.0f ), "%s (nothing has that name)", kv->GetValue().c_str() );
			}
			else if( ImGui::SmallButton( va( ICON_FOCUS "  %s", kv->GetValue().c_str() ) ) )
			{
				document.selection.Set( Selection( index ) );
				FocusSelection();
			}
			ImGui::SameLine();
			if( UI::IconButton( "unlink", ICON_CLOSE, va( "Remove the link (%s)", kv->GetKey().c_str() ) ) )
			{
				removeKey = kv->GetKey();
			}
			ImGui::PopID();
		}
		if( !any )
		{
			ImGui::TextDisabled( "Links to nothing." );
		}
		if( removeKey.Length() > 0 )
		{
			document.BeginChange( "Remove link" );
			ent->epairs.Delete( removeKey );
			document.EndChange();
		}

		if( linkPicking )
		{
			ImGui::TextColored( ImVec4( 1.0f, 0.85f, 0.2f, 1.0f ), "Click the thing to link to in the view." );
			ImGui::SameLine();
			if( ImGui::SmallButton( "Cancel" ) || ImGui::IsKeyPressed( ImGuiKey_Escape ) )
			{
				linkPicking = false;
			}
		}
		else if( ImGui::Button( ICON_PICK "  Link to..." ) )
		{
			linkPicking = true;
			linkRuleKind = -1;
			linkSource = document.selection.Primary().entity;
		}
		UI::Tip( showKeys ? "Then click a thing in the view: this one sets it off (adds a target key)" : "Then click a thing in the view: this one will set it off, as a switch opens a door" );

		// what links here
		if( myName.Length() > 0 )
		{
			bool header = false;
			for( int i = 1; i < map->GetNumEntities(); i++ )
			{
				const idMapEntity* other = map->GetEntity( i );
				for( int k = 0; k < other->epairs.GetNumKeyVals(); k++ )
				{
					const idKeyValue* kv = other->epairs.GetKeyVal( k );
					if( !IsLinkKey( kv->GetKey(), kv->GetValue() ) || myName.Icmp( kv->GetValue() ) != 0 )
					{
						continue;
					}
					if( !header )
					{
						ImGui::Spacing();
						UI::SectionLabel( "Set off by" );
						header = true;
					}
					ImGui::PushID( i * 64 + k );
					if( ImGui::SmallButton( va( ICON_FOCUS "  %s", other->epairs.GetString( "name" ) ) ) )
					{
						document.selection.Set( Selection( i ) );
						FocusSelection();
					}
					if( showKeys )
					{
						ImGui::SameLine();
						ImGui::TextDisabled( "(%s)", kv->GetKey().c_str() );
					}
					ImGui::PopID();
				}
			}
		}
	}
	UI::EndCard();
}

// sounds: DOOM 3's speakers (and anything with a sound set) play a sound shader
static char soundFilter[64] = "";

static void PreviewSound( const char* shader )
{
	if( shader != NULL && shader[0] != '\0' && common->MenuSW() != NULL )
	{
		common->MenuSW()->PlayShaderDirectly( shader );
	}
}

static void SoundCheckbox( idMapEntity* ent, const char* key, const char* label, const char* tip )
{
	bool value = ent->epairs.GetBool( key );
	if( ImGui::Checkbox( label, &value ) )
	{
		document.BeginChange( label );
		if( value )
		{
			ent->epairs.SetBool( key, true );
		}
		else
		{
			ent->epairs.Delete( key );
		}
		document.EndChange();
	}
	UI::Tip( tip );
}

// change a brought-in sound's settings, as one undo step
static void SaveSoundSettings( const Sounds::sound_t& snd, const char* label )
{
	idStr before, after, error;
	bool existed = false;
	const bool recordUndo = document.IsOpen() && !document.IsChangeOpen();
	if( recordUndo )
	{
		document.BeginChange( label );
	}
	const bool ok = Sounds::Save( snd, error, existed, &before, &after );
	if( recordUndo )
	{
		if( ok && before != after )
		{
			document.RecordFileWrite( Sounds::FilePath( snd.name ), existed, before, after );
			document.EndChange();
		}
		else
		{
			document.CancelChange();
		}
	}
	if( !ok )
	{
		Status( error );
	}
}

static char soundSubtitle[256] = "";
static idStr soundSubtitleFor;

static void DrawImportedSound( const Sounds::sound_t* found )
{
	Sounds::sound_t snd = *found;
	if( soundSubtitleFor != snd.name || !ImGui::IsAnyItemActive() )
	{
		idStr::Copynz( soundSubtitle, snd.subtitle.c_str(), sizeof( soundSubtitle ) );
		soundSubtitleFor = snd.name;
	}
	UI::FieldLabel( "Words on screen" );
	ImGui::SetNextItemWidth( -FLT_MIN );
	ImGui::InputTextWithHint( "##subtitle", "What it says, or [what it sounds like]", soundSubtitle, sizeof( soundSubtitle ) );
	if( ImGui::IsItemDeactivatedAfterEdit() )
	{
		snd.subtitle = soundSubtitle;
		snd.subtitle.StripLeading( ' ' );
		snd.subtitle.StripTrailingWhitespace();
		SaveSoundSettings( snd, "Words on screen" );
	}
	UI::Tip( "Shown at the bottom of the screen while it plays, for players who can't hear it (Settings > Sound > Subtitles)" );
	if( UI::Depth() >= 1 )
	{
		if( snd.channels > 1 )
		{
			bool stereo = snd.stereo;
			if( ImGui::Checkbox( "Keep it stereo", &stereo ) )
			{
				snd.stereo = stereo;
				SaveSoundSettings( snd, stereo ? "Keep stereo" : "Not stereo" );
			}
			UI::Tip( "For music: both sides play as they were made, but the sound no longer comes from where the speaker stands" );
		}
		UI::FieldLabel( "Saved as" );
		int saveAs = snd.ogg ? 1 : 0;
		if( ImGui::RadioButton( "Wave##soundwave", &saveAs, 0 ) )
		{
			snd.ogg = false;
			SaveSoundSettings( snd, "Saved as wave" );
		}
		UI::Tip( "Exactly as it was brought in, and the biggest file" );
		ImGui::SameLine();
		if( ImGui::RadioButton( "Ogg##soundogg", &saveAs, 1 ) )
		{
			snd.ogg = true;
			SaveSoundSettings( snd, "Saved as Ogg" );
		}
		UI::Tip( "Ogg Vorbis: about a tenth of the size, and very close to the original. The wave stays as the exact copy" );
		if( snd.ogg )
		{
			int quality = snd.quality;
			ImGui::SetNextItemWidth( -FLT_MIN );
			ImGui::SliderInt( "##soundquality", &quality, Sounds::OGG_QUALITY_MIN, Sounds::OGG_QUALITY_MAX, "Quality %d" );
			if( ImGui::IsItemDeactivatedAfterEdit() && quality != snd.quality )
			{
				snd.quality = quality;
				SaveSoundSettings( snd, "Ogg quality" );
			}
			UI::Tip( "Lower makes a smaller file. 3 to 6 suits most game sounds; 8 and up for music" );
		}
		if( UI::Depth() >= 2 )
		{
			bool newOgg = Sounds::editor_soundOgg.GetBool();
			if( ImGui::Checkbox( "Save sounds brought in next as Ogg", &newOgg ) )
			{
				Sounds::editor_soundOgg.SetBool( newOgg );
				Sounds::editor_soundOggQuality.SetInteger( snd.quality );
			}
			UI::Tip( "For every sound brought in from now on, at this sound's quality (editor_soundOgg, editor_soundOggQuality)" );
		}
		const int bytes = Sounds::PlayedFileBytes( snd );
		ImGui::TextDisabled( "%.1f s, %s, %d KB as %s", snd.seconds, snd.channels > 1 ? "stereo" : "mono", ( bytes + 1023 ) / 1024, snd.ogg ? "Ogg" : "wave" );
	}
}

static void DrawSoundCard( idMapEntity* ent )
{
	if( UI::BeginCard( "sound", ICON_PLAY, "Sound", "What this plays, how loud and how far it carries." ) )
	{
		const char* shader = ent->epairs.GetString( "s_shader" );
		UI::FieldLabel( "Sound" );
		const float playWidth = ImGui::GetFrameHeight();
		if( ImGui::Button( va( "%s##soundpick", shader[0] != '\0' ? shader : "None" ), ImVec2( ImGui::GetContentRegionAvail().x - playWidth - ImGui::GetStyle().ItemSpacing.x, 0 ) ) )
		{
			soundFilter[0] = '\0';
			ImGui::OpenPopup( "soundpick" );
		}
		ImGui::SameLine();
		if( UI::IconButton( "preview", ICON_PLAY, "Listen", false, shader[0] != '\0' ) )
		{
			PreviewSound( shader );
		}
		if( ImGui::BeginPopup( "soundpick" ) )
		{
			if( ImGui::Button( ICON_OPEN "  Bring in a sound..." ) )
			{
				char path[MAX_OSPATH * 4];
				if( Sys_OpenFileDialog( "Bring in a sound", "Sounds (.wav .ogg)|*.wav;*.ogg", path, sizeof( path ) ) )
				{
					ImportSound( path, false, false, ent );
					ImGui::CloseCurrentPopup();
				}
				else
				{
					Status( "No file window is available here: drag the sound file onto the editor instead." );
				}
			}
			UI::Tip( "A .wav or .ogg file from anywhere: this plays it. You can also drag sound files onto the editor." );
			UI::SearchField( "##soundfilter", soundFilter, sizeof( soundFilter ), "Find a sound" );
			ImGui::BeginChild( "sounds", ImVec2( 380.0f * UI::Scale(), 340.0f * UI::Scale() ) );
			const int count = declManager->GetNumDecls( DECL_SOUND );
			int shown = 0;
			for( int i = 0; i < count && shown < 400; i++ )
			{
				const idDecl* decl = declManager->DeclByIndex( DECL_SOUND, i, false );
				if( decl == NULL || ( soundFilter[0] != '\0' && idStr::FindText( decl->GetName(), soundFilter, false ) < 0 ) )
				{
					continue;
				}
				shown++;
				ImGui::PushID( i );
				if( UI::IconButton( "listen", ICON_PLAY, "Listen" ) )
				{
					PreviewSound( decl->GetName() );
				}
				ImGui::SameLine();
				if( ImGui::Selectable( decl->GetName(), idStr::Icmp( decl->GetName(), shader ) == 0 ) )
				{
					document.BeginChange( "Sound" );
					ent->epairs.Set( "s_shader", decl->GetName() );
					document.EndChange();
					ImGui::CloseCurrentPopup();
				}
				ImGui::PopID();
			}
			if( shown >= 400 )
			{
				ImGui::TextDisabled( "Type to narrow the list down." );
			}
			else if( shown == 0 )
			{
				ImGui::TextDisabled( count == 0 ? "This project has no sounds." : "No sound has that in its name." );
			}
			ImGui::EndChild();
			ImGui::EndPopup();
		}

		const Sounds::sound_t* imported = Sounds::FindByShader( shader );
		if( imported != NULL )
		{
			DrawImportedSound( imported );
		}

		float volume = ent->epairs.GetFloat( "s_volume" );
		UI::FieldLabel( "Volume" );
		if( ImGui::SliderFloat( "##volume", &volume, -40.0f, 20.0f, "%+.0f dB" ) )
		{
			ent->epairs.SetFloat( "s_volume", idMath::Rint( volume ) );
			document.EndChange();
		}
		UndoBracket( "Sound volume" );
		UI::Tip( "Louder or quieter than the sound was made; 0 leaves it as it is" );

		SoundCheckbox( ent, "s_looping", "Loops", "Plays over and over, like a machine's hum" );
		SoundCheckbox( ent, "s_omni", "Same from every side", "Sounds the same whichever way the player faces, like a room's hum" );

		if( UI::Depth() >= 1 )
		{
			SoundCheckbox( ent, "s_waitfortrigger", "Waits until set off", "Silent until something linked to it sets it off (see Links)" );
			float range[2] = { ent->epairs.GetFloat( "s_mindistance" ), ent->epairs.GetFloat( "s_maxdistance" ) };
			UI::FieldLabel( "Range" );
			if( ImGui::DragFloat2( "##range", range, 0.25f, 0.0f, 200.0f, "%.1f" ) )
			{
				ent->epairs.SetFloat( "s_mindistance", range[0] );
				ent->epairs.SetFloat( "s_maxdistance", range[1] );
				document.EndChange();
			}
			UndoBracket( "Sound range" );
			UI::Tip( "Full volume within the first distance, silent beyond the second (s_mindistance, s_maxdistance); 0 uses the sound's own" );
		}
	}
	UI::EndCard();
}

// the names of the keys placed in the level, as doors and trigger zones ask for them
static void LevelKeyNames( idStrList& names )
{
	names.Clear();
	const idMapFile* map = document.Map();
	if( map == NULL )
	{
		return;
	}
	for( int e = 0; e < map->GetNumEntities(); e++ )
	{
		const idMapEntity* ent = map->GetEntity( e );
		const idDeclEntityDef* def = static_cast<const idDeclEntityDef*>( declManager->FindType( DECL_ENTITYDEF, ent->epairs.GetString( "classname" ), false ) );
		if( def == NULL || !def->dict.GetBool( "inv_carry" ) )
		{
			continue;
		}
		const char* name = ent->epairs.GetString( "inv_name", def->dict.GetString( "inv_name" ) );
		if( name[0] != '\0' && names.FindIndex( name ) < 0 )
		{
			names.Append( name );
		}
	}
}

// "only if the player has": anyone, or one of the level's keys (or whatever it asks for now)
static bool DrawNeedsKey( idMapEntity* ent, const char* label, const char* tip )
{
	idStrList keys;
	LevelKeyNames( keys );
	const idStr needs = ent->epairs.GetString( "requires" );
	if( needs.Length() > 0 && keys.FindIndex( needs ) < 0 )
	{
		keys.Append( needs );
	}
	UI::FieldLabel( label );
	ImGui::SetNextItemWidth( -FLT_MIN );
	bool changed = false;
	if( ImGui::BeginCombo( "##needskey", needs.Length() > 0 ? needs.c_str() : "Anyone" ) )
	{
		if( ImGui::Selectable( "Anyone", needs.Length() == 0 ) )
		{
			document.BeginChange( "Needs no key" );
			ent->epairs.Delete( "requires" );
			ent->epairs.Delete( "removeItem" );
			document.EndChange();
			changed = true;
		}
		for( int i = 0; i < keys.Num(); i++ )
		{
			if( ImGui::Selectable( va( "Only with the %s", keys[i].c_str() ), keys[i].Icmp( needs ) == 0 ) )
			{
				document.BeginChange( "Needs a key" );
				ent->epairs.Set( "requires", keys[i] );
				document.EndChange();
				changed = true;
			}
		}
		if( keys.Num() == 0 )
		{
			ImGui::TextDisabled( "Place a Key (Kits) to pick it here." );
		}
		ImGui::EndCombo();
	}
	UI::Tip( tip );
	return changed;
}

// a Do's card asked for the PDAs tab
static bool openPdaTab = false;

// the titles of the objectives rules in this level give
static void LevelObjectives( idStrList& titles )
{
	const idMapFile* map = document.Map();
	idList<Rules::do_t> dos;
	for( int e = 0; map != NULL && e < map->GetNumEntities(); e++ )
	{
		Rules::Read( map->GetEntity( e ), dos );
		for( int i = 0; i < dos.Num(); i++ )
		{
			if( dos[i].kind == Rules::DO_OBJECTIVE && dos[i].arg.Length() > 0 )
			{
				titles.AddUnique( Rules::ObjectiveTitle( dos[i].arg ) );
			}
		}
	}
}

// whose PDA a pickup is
static void DrawPdaCard( idMapEntity* ent )
{
	if( UI::BeginCard( "pda", ICON_BOOK, "PDA", "The player picks it up and reads its messages and plays its audio logs. Write them in Content > PDAs." ) )
	{
		const idStr pda = ent->epairs.GetString( "pda_name" );
		UI::FieldLabel( "Whose" );
		ImGui::SetNextItemWidth( -FLT_MIN );
		if( ImGui::BeginCombo( "##pda", pda.Length() > 0 ? Pdas::PdaWords( pda ).c_str() : "Pick one", ImGuiComboFlags_HeightLarge ) )
		{
			idStr picked;
			const idList<Pdas::pda_t> pdas = Pdas::All().pdas;
			for( int i = 0; i < pdas.Num(); i++ )
			{
				if( ImGui::Selectable( va( "%s##%s", pdas[i].name.c_str(), pdas[i].id.c_str() ), pdas[i].id.Icmp( pda ) == 0 ) )
				{
					picked = pdas[i].id;
				}
			}
			ImGui::Separator();
			if( ImGui::Selectable( ICON_PLUS "  A new one" ) )
			{
				picked = Pdas::AddPda( "Somebody" );
				Pdas::Select( picked );
				openPdaTab = true;
			}
			if( UI::Depth() >= 1 && ImGui::TreeNode( "The game's" ) )
			{
				for( int i = 0; i < declManager->GetNumDecls( DECL_PDA ); i++ )
				{
					const idDecl* decl = declManager->DeclByIndex( DECL_PDA, i, false );
					if( decl != NULL && idStr::Icmp( decl->GetFileName(), Pdas::FILE_NAME ) != 0 && ImGui::Selectable( decl->GetName(), pda.Icmp( decl->GetName() ) == 0 ) )
					{
						picked = decl->GetName();
					}
				}
				ImGui::TreePop();
			}
			ImGui::EndCombo();
			if( picked.Length() > 0 && picked.Icmp( pda ) != 0 )
			{
				document.BeginChange( "Whose PDA" );
				ent->epairs.Set( "pda_name", picked );
				document.EndChange();
			}
		}
		if( pda.Length() > 0 && ImGui::Button( ICON_BOOK "  Open it" ) )
		{
			Pdas::Select( pda );
			openPdaTab = true;
		}
		UI::Tip( "Its messages and audio logs, in Content > PDAs" );
	}
	UI::EndCard();
}

// the value of one Do: a sound, words, how much, a level, a setting, a function
static bool DrawDoValue( Rules::do_t& d, int line )
{
	bool changed = false;
	ImGui::SetNextItemWidth( -FLT_MIN );
	switch( Rules::DoArg( d.kind ) )
	{
		case Rules::ARG_SOUND:
		{
			const idList<Sounds::sound_t>& sounds = Sounds::List();
			idStr shown = d.arg;
			if( shown.IcmpPrefix( "imported/" ) == 0 )
			{
				shown = shown.Right( shown.Length() - 9 );
			}
			if( ImGui::BeginCombo( "##sound", shown.Length() > 0 ? shown.c_str() : "Pick a sound..." ) )
			{
				for( int i = 0; i < sounds.Num(); i++ )
				{
					const idStr shader = Sounds::ShaderName( sounds[i].name );
					if( ImGui::Selectable( sounds[i].name.c_str(), shader.Icmp( d.arg ) == 0 ) )
					{
						d.arg = shader;
						changed = true;
					}
				}
				if( sounds.Num() == 0 )
				{
					ImGui::TextDisabled( "No sounds brought in yet: drop a .wav or .ogg on the editor." );
				}
				ImGui::EndCombo();
			}
			break;
		}
		case Rules::ARG_AMOUNT:
		{
			static const char* amounts[] = { "a little", "a lot", "to death" };
			static const char* names[] = { "little", "lot", "death" };
			int index = 0;
			for( int i = 0; i < 3; i++ )
			{
				if( d.arg.Icmp( names[i] ) == 0 )
				{
					index = i;
				}
			}
			if( ImGui::Combo( "##amount", &index, amounts, 3 ) )
			{
				d.arg = names[index];
				changed = true;
			}
			break;
		}
		case Rules::ARG_GIVE:
		{
			idStrList keys;
			LevelKeyNames( keys );
			const bool isKey = d.arg.Icmp( "health" ) != 0 && d.arg.Icmp( "armor" ) != 0;
			if( ImGui::BeginCombo( "##give", isKey ? d.arg.c_str() : ( d.arg.Icmp( "health" ) == 0 ? "Health" : "Armor" ) ) )
			{
				if( ImGui::Selectable( "Health", d.arg.Icmp( "health" ) == 0 ) )
				{
					d.arg = "health";
					changed = true;
				}
				if( ImGui::Selectable( "Armor", d.arg.Icmp( "armor" ) == 0 ) )
				{
					d.arg = "armor";
					changed = true;
				}
				for( int i = 0; i < keys.Num(); i++ )
				{
					if( ImGui::Selectable( keys[i].c_str(), keys[i].Icmp( d.arg ) == 0 ) )
					{
						d.arg = keys[i];
						changed = true;
					}
				}
				if( keys.Num() == 0 )
				{
					ImGui::TextDisabled( "Keys you place in the level are listed here too." );
				}
				ImGui::EndCombo();
			}
			break;
		}
		case Rules::ARG_FUNCTION:
		{
			// the level script's functions that take nothing; a new one; or any name, typed
			idList<Script::function_t> functions;
			Script::Functions( functions );
			const bool missing = d.arg.Length() > 0 && !Script::HasFunction( d.arg ) && d.arg.Find( "::" ) >= 0 && idStr::Icmpn( d.arg, "map_", 4 ) == 0;
			ImGui::SetNextItemWidth( Max( 160.0f, ImGui::GetContentRegionAvail().x - 34.0f ) );
			if( missing )
			{
				ImGui::PushStyleColor( ImGuiCol_Text, UI::Warn() );
			}
			const bool opened = ImGui::BeginCombo( "##function", d.arg.Length() > 0 ? d.arg.c_str() : "Pick a function" );
			if( missing )
			{
				ImGui::PopStyleColor();
			}
			UI::Mark( "script_function" );
			if( opened )
			{
				for( int i = 0; i < functions.Num(); i++ )
				{
					if( !functions[i].takesNothing )
					{
						continue;
					}
					if( ImGui::Selectable( functions[i].name, functions[i].name.Cmp( d.arg ) == 0 ) )
					{
						d.arg = functions[i].name;
						changed = true;
					}
					if( ImGui::IsItemHovered() )
					{
						ImGui::SetTooltip( "%s\nline %d of the level's script", functions[i].signature.c_str(), functions[i].line );
					}
				}
				if( functions.Num() == 0 )
				{
					ImGui::TextDisabled( Script::LevelHasScript() ? "The level's script has no functions yet." : "The level has no script yet." );
				}
				ImGui::Separator();
				if( UI::Depth() >= 2 )
				{
					static char name[64];
					ImGui::SetNextItemWidth( 180.0f );
					const bool enter = ImGui::InputTextWithHint( "##newfunction", "new_function_name", name, sizeof( name ), ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CharsNoBlank );
					ImGui::SameLine();
					if( ( ImGui::Button( ICON_PLUS "  New function" ) || enter ) && name[0] != '\0' )
					{
						const idStr full = Script::AddFunction( name );
						if( full.Length() > 0 )
						{
							d.arg = full;
							changed = true;
							name[0] = '\0';
							showScriptPanel = true;
							ImGui::SetWindowFocus( WINDOW_SCRIPT );
							ImGui::CloseCurrentPopup();
						}
					}
					// any other name: DOOM 3's own scripts have functions the level's doesn't
					static char typed[128];
					ImGui::SetNextItemWidth( 180.0f );
					if( ImGui::InputTextWithHint( "##typedfunction", "or type one: map_x::name", typed, sizeof( typed ), ImGuiInputTextFlags_EnterReturnsTrue ) && typed[0] != '\0' )
					{
						d.arg = typed;
						changed = true;
						typed[0] = '\0';
						ImGui::CloseCurrentPopup();
					}
				}
				ImGui::EndCombo();
			}
			ImGui::SameLine();
			if( UI::IconButton( va( "openscript%d", line ), ICON_ADVANCED, "Open the level's script at this function", false, Script::LevelHasScript() || UI::Depth() >= 2 ) )
			{
				showScriptPanel = true;
				int at = 0;
				for( int i = 0; i < functions.Num(); i++ )
				{
					if( functions[i].name.Cmp( d.arg ) == 0 )
					{
						at = functions[i].line;
					}
				}
				Script::OpenLevel( at );
				ImGui::SetWindowFocus( WINDOW_SCRIPT );
			}
			if( missing )
			{
				UI::Tip( "The level's script doesn't have this function: New function makes it." );
			}
			break;
		}
		case Rules::ARG_LEVEL:
		{
			const bool next = d.arg.Icmp( Rules::NEXT_LEVEL ) == 0;
			const bool missing = !next && !Levels::Exists( d.arg );
			const idStr shown = next ? idStr( "The next level" ) : d.arg.Length() > 0 ? Levels::Name( d.arg ) : idStr( "Pick a level" );
			if( missing )
			{
				ImGui::PushStyleColor( ImGuiCol_Text, UI::Warn() );
			}
			const bool opened = ImGui::BeginCombo( "##level", shown );
			if( missing )
			{
				ImGui::PopStyleColor();
			}
			UI::Mark( "rule_level" );
			if( !opened )
			{
				if( missing && d.arg.Length() > 0 )
				{
					UI::Tip( va( "There's no level called %s.", d.arg.c_str() ) );
				}
				break;
			}
			if( mapListDirty )
			{
				RefreshMapList();
			}
			if( ImGui::Selectable( ICON_PLAY "  The next level", next ) )
			{
				d.arg = Rules::NEXT_LEVEL;
				changed = true;
			}
			UI::Tip( "Whichever level comes after this one in your game. After the last one, the game is over." );
			ImGui::Separator();
			const idList<LevelOrder::level_t>& order = Levels::Order();
			for( int i = 0; i < order.Num(); i++ )
			{
				if( ImGui::Selectable( va( "%d  %s##order%d", i + 1, Levels::Name( order[i].map ).c_str(), i ), d.arg.Icmp( order[i].map ) == 0 ) )
				{
					d.arg = order[i].map;
					changed = true;
				}
			}
			if( order.Num() > 0 )
			{
				ImGui::Separator();
			}
			for( int i = 0; i < mapList.Num(); i++ )
			{
				if( Levels::Find( mapList[i] ) >= 0 )
				{
					continue;
				}
				if( ImGui::Selectable( va( "%s##other%d", mapList[i].c_str(), i ), d.arg.Icmp( mapList[i] ) == 0 ) )
				{
					d.arg = mapList[i];
					changed = true;
				}
			}
			ImGui::EndCombo();
			break;
		}
		case Rules::ARG_MAIL:
		{
			const bool missing = d.arg.Length() > 0 && !Pdas::MessageExists( d.arg );
			if( missing )
			{
				ImGui::PushStyleColor( ImGuiCol_Text, UI::Warn() );
			}
			const bool opened = ImGui::BeginCombo( "##mail", d.arg.Length() > 0 ? Pdas::MessageWords( d.arg ).c_str() : "Pick a message", ImGuiComboFlags_HeightLarge );
			if( missing )
			{
				ImGui::PopStyleColor();
			}
			if( !opened )
			{
				break;
			}
			const idList<Pdas::message_t> messages = Pdas::All().messages;
			for( int i = 0; i < messages.Num(); i++ )
			{
				if( !Pdas::IsInAPda( messages[i].id ) && ImGui::Selectable( va( "%s##%s", Pdas::MessageWords( messages[i].id ).c_str(), messages[i].id.c_str() ), messages[i].id.Icmp( d.arg ) == 0 ) )
				{
					d.arg = messages[i].id;
					changed = true;
				}
			}
			ImGui::Separator();
			if( ImGui::Selectable( ICON_PLUS "  Write a new one" ) )
			{
				d.arg = Pdas::AddMessage( NULL );
				Pdas::Select( "*send" );
				openPdaTab = true;
				changed = d.arg.Length() > 0;
			}
			// the game's own (DOOM 3 has a hundred)
			if( UI::Depth() >= 1 && declManager->GetNumDecls( DECL_EMAIL ) > messages.Num() && ImGui::TreeNode( "The game's" ) )
			{
				for( int i = 0; i < declManager->GetNumDecls( DECL_EMAIL ); i++ )
				{
					const idDecl* decl = declManager->DeclByIndex( DECL_EMAIL, i, false );
					if( decl != NULL && idStr::Icmp( decl->GetFileName(), Pdas::FILE_NAME ) != 0 && ImGui::Selectable( decl->GetName(), d.arg.Icmp( decl->GetName() ) == 0 ) )
					{
						d.arg = decl->GetName();
						changed = true;
					}
				}
				ImGui::TreePop();
			}
			ImGui::EndCombo();
			break;
		}
		case Rules::ARG_OBJECTIVE:
		{
			// what to do in a few words, then more about it
			static char title[96];
			static char text[192];
			static int editing = -1;
			if( editing != line || !ImGui::IsAnyItemActive() )
			{
				idStr::Copynz( title, Rules::ObjectiveTitle( d.arg ), sizeof( title ) );
				idStr::Copynz( text, Rules::ObjectiveText( d.arg ), sizeof( text ) );
			}
			ImGui::InputTextWithHint( "##objective", "Find the red key", title, sizeof( title ) );
			editing = ImGui::IsItemActive() ? line : editing;
			bool done = ImGui::IsItemDeactivatedAfterEdit();
			ImGui::SetNextItemWidth( -FLT_MIN );
			ImGui::InputTextWithHint( "##objectivetext", "more about it, on the PDA", text, sizeof( text ) );
			editing = ImGui::IsItemActive() ? line : editing;
			done |= ImGui::IsItemDeactivatedAfterEdit();
			if( done )
			{
				idStr first = title;
				first.Replace( ";", "," );
				d.arg = text[0] != '\0' ? va( "%s;%s", first.c_str(), text ) : first.c_str();
				changed = true;
			}
			break;
		}
		case Rules::ARG_DONE:
		{
			// the objectives this level's Dos give; one a script gives is typed
			if( ImGui::BeginCombo( "##done", d.arg.Length() > 0 ? d.arg.c_str() : "Pick an objective" ) )
			{
				idStrList titles;
				LevelObjectives( titles );
				for( int i = 0; i < titles.Num(); i++ )
				{
					if( ImGui::Selectable( titles[i], titles[i].Icmp( d.arg ) == 0 ) )
					{
						d.arg = titles[i];
						changed = true;
					}
				}
				if( titles.Num() == 0 )
				{
					ImGui::TextDisabled( "Nothing in this level gives an objective yet." );
				}
				static char typed[96];
				ImGui::SetNextItemWidth( 260.0f * UI::Scale() );
				if( ImGui::InputTextWithHint( "##otherdone", "or one a script gives", typed, sizeof( typed ), ImGuiInputTextFlags_EnterReturnsTrue ) && typed[0] != '\0' )
				{
					d.arg = typed;
					changed = true;
					typed[0] = '\0';
					ImGui::CloseCurrentPopup();
				}
				ImGui::EndCombo();
			}
			break;
		}
		case Rules::ARG_ANIM:
		{
			// the thing's own, with whether it goes on for good
			idStr name;
			bool loop = Rules::AnimArg( d.arg, name );
			const idMapEntity* actor = NULL;
			for( int i = 1; document.Map() != NULL && i < document.Map()->GetNumEntities(); i++ )
			{
				if( d.thing.Length() > 0 && d.thing.Icmp( document.Map()->GetEntity( i )->epairs.GetString( "name" ) ) == 0 )
				{
					actor = document.Map()->GetEntity( i );
				}
			}
			if( actor != NULL && Anims::DefOf( actor ).IsEmpty() )
			{
				ImGui::TextColored( UI::Warn(), "It has no animations." );
				UI::Tip( "Characters have some, and so do models brought in from a .glb file made with animations" );
				break;
			}
			bool set = Anims::Pick( "##anim", actor, "Pick an animation...", name );
			set |= ImGui::Checkbox( "Over and over", &loop );
			UI::Tip( "It goes on until another rule has it play something else" );
			if( set )
			{
				d.arg = name.Length() > 0 && loop ? name + ";loop" : name;
				changed = true;
			}
			break;
		}
		case Rules::ARG_CAMERA:
		{
			idStr name = d.arg.Icmp( "off" ) == 0 ? "" : d.arg.c_str();
			const idStr was = name;
			if( Cutscene::PickCamera( "##camera", "Nothing: it goes dark", name ) )
			{
				Status( "Add a camera first (Logic > Camera), then pick it here." );
			}
			else if( name.Icmp( was ) != 0 )
			{
				d.arg = name.Length() > 0 ? name.c_str() : "off";
				changed = true;
			}
			break;
		}
		case Rules::ARG_TEXT:
		case Rules::ARG_KEYVAL:
		{
			// typed text is kept per line while it's typed, and goes in when the field is left
			static char buffer[256];
			static int editing = -1;
			const char* hints[] = { "", "", "Find the red key", "", "level name, as in maps/", "key;value", "map_mylevel::my_function", "" };
			if( editing != line || !ImGui::IsAnyItemActive() )
			{
				idStr::Copynz( buffer, d.arg.c_str(), sizeof( buffer ) );
			}
			ImGui::InputTextWithHint( "##value", hints[Rules::DoArg( d.kind )], buffer, sizeof( buffer ) );
			if( ImGui::IsItemActive() )
			{
				editing = line;
			}
			if( ImGui::IsItemDeactivatedAfterEdit() )
			{
				d.arg = buffer;
				changed = true;
				editing = -1;
			}
			break;
		}
		default:
			break;
	}
	return changed;
}

// a thing's rules (decision record 0006, Docs/Daedalus_Rules_Vocabulary.md): When it goes off, Do
// these. Create picks what, to what, a wait and the Nth time; Understand adds the Fade Dos; Control
// shows and edits each line's rule key and what saving makes of it, and adds settings and script
static void DrawRules( idMapEntity* ent, const char* when )
{
	const int depth = UI::Depth();
	// the thing's own place in the level: the selection's, or (the GUI panel's buttons) wherever it is
	int self = document.selection.Primary().entity;
	if( document.Map() != NULL && ( self < 0 || self >= document.Map()->GetNumEntities() || document.Map()->GetEntity( self ) != ent ) )
	{
		for( int i = 0; i < document.Map()->GetNumEntities(); i++ )
		{
			if( document.Map()->GetEntity( i ) == ent )
			{
				self = i;
				break;
			}
		}
	}
	UI::FieldLabel( va( "%s:", when ) );
	idList<Rules::do_t> dos;
	Rules::Read( ent, dos );
	int removeIndex = -1;
	int changeIndex = -1;
	Rules::do_t changed;
	for( int i = 0; i < dos.Num(); i++ )
	{
		const Rules::do_t& d = dos[i];
		Rules::do_t edit = d;
		bool lineChanged = false;
		ImGui::PushID( i );

		// what: the Dos offered at this depth (a line's own Do stays, whatever the depth)
		ImGui::SetNextItemWidth( ImGui::GetFontSize() * 8.5f );
		if( ImGui::BeginCombo( "##do", Rules::DoWord( d.kind ) ) )
		{
			for( int k = 0; k < Rules::DO_NUM; k++ )
			{
				const Rules::doKind_t kind = ( Rules::doKind_t )k;
				if( Rules::DoDepth( kind ) > depth && kind != d.kind )
				{
					continue;
				}
				// a line keeps what it acts on only when the new Do acts on a thing too
				if( Rules::DoNeedsThing( kind ) && d.thing.Length() == 0 )
				{
					continue;
				}
				if( ImGui::Selectable( Rules::DoWord( kind ), kind == d.kind ) && kind != d.kind )
				{
					edit.kind = kind;
					if( !Rules::DoNeedsThing( kind ) )
					{
						edit.thing.Clear();
					}
					if( Rules::DoArg( kind ) != Rules::DoArg( d.kind ) )
					{
						edit.arg = Rules::DoDefaultArg( kind );
					}
					lineChanged = true;
				}
				if( ImGui::IsItemHovered() )
				{
					ImGui::SetTooltip( "%s", Rules::DoHelp( kind ) );
				}
			}
			ImGui::EndCombo();
		}
		UI::Tip( Rules::DoHelp( d.kind ) );

		auto takeAway = [&]()
		{
			ImGui::SameLine( ImGui::GetContentRegionMax().x - ImGui::GetFrameHeight() );
			if( UI::IconButton( "remove", ICON_CLOSE, "Take this line away" ) )
			{
				removeIndex = i;
			}
		};

		// to what: beside the Do, or on a line of its own when that's too narrow
		const float thingWidth = Rules::DoNeedsThing( d.kind ) ? ImGui::CalcTextSize( va( ICON_FOCUS "  %s", d.thing.c_str() ) ).x + ImGui::GetStyle().FramePadding.x * 2.0f : 0.0f;
		const bool ownLine = ImGui::GetItemRectMax().x + thingWidth + ImGui::GetStyle().ItemSpacing.x * 2.0f > ImGui::GetWindowPos().x + ImGui::GetContentRegionMax().x - ImGui::GetFrameHeight();
		if( ownLine )
		{
			takeAway();
		}
		if( Rules::DoNeedsThing( d.kind ) )
		{
			if( ownLine )
			{
				ImGui::Indent();
			}
			else
			{
				ImGui::SameLine();
			}
			const int index = EntityIndexByName( d.thing );
			if( index < 0 )
			{
				ImGui::TextColored( ImVec4( 1.0f, 0.7f, 0.2f, 1.0f ), "%s (nothing has that name)", d.thing.c_str() );
			}
			else if( ImGui::SmallButton( va( ICON_FOCUS "  %s", d.thing.c_str() ) ) )
			{
				document.selection.Set( Selection( index ) );
				FocusSelection();
			}
			// Show needs something hidden at the start
			if( d.kind == Rules::DO_SHOW && index > 0 && !document.Map()->GetEntity( index )->epairs.GetBool( "hide" ) )
			{
				ImGui::SameLine();
				if( ImGui::SmallButton( "Hide it at the start" ) )
				{
					document.BeginChange( "Starts hidden" );
					document.Map()->GetEntity( index )->epairs.SetBool( "hide", true );
					document.EndChange();
				}
				UI::Tip( "It's there from the start, so showing it does nothing. This hides it until the rule shows it" );
			}
			// a screen's own GUI covers the picture
			if( d.kind == Rules::DO_CAMERA && index > 0 && document.Map()->GetEntity( index )->epairs.GetString( "cameraTarget" )[0] == '\0' )
			{
				ImGui::TextColored( UI::Warn(), "It shows its GUI, not a camera." );
				UI::Tip( "Pick a camera for it to start with, in its Screen card" );
			}
		}
		if( !ownLine )
		{
			takeAway();
		}
		else if( Rules::DoNeedsThing( d.kind ) )
		{
			ImGui::Unindent();
		}

		// its value
		if( Rules::DoArg( d.kind ) != Rules::ARG_NONE )
		{
			ImGui::Indent();
			lineChanged |= DrawDoValue( edit, i );
			ImGui::Unindent();
		}

		// when: a wait, and the Nth time
		ImGui::Indent();
		float after = d.after;
		const float half = ( ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x ) * 0.5f;
		ImGui::SetNextItemWidth( Min( ImGui::GetFontSize() * 6.0f, half ) );
		if( ImGui::DragFloat( "##after", &after, 0.1f, 0.0f, 600.0f, after > 0.0f ? "after %.1f s" : "at once" ) )
		{
			edit.after = idMath::Rint( Max( 0.0f, after ) * 10.0f ) / 10.0f;
			lineChanged = true;
		}
		UndoBracket( "Rule wait" );
		UI::Tip( "Drag to wait some seconds before doing it" );
		ImGui::SameLine();
		int times = Max( 1, d.times );
		ImGui::SetNextItemWidth( Min( ImGui::GetFontSize() * 7.5f, half ) );
		if( ImGui::DragInt( "##times", &times, 0.05f, 1, 99, times > 1 ? "only time %d" : "every time" ) )
		{
			edit.times = times > 1 ? times : 0;
			lineChanged = true;
		}
		UndoBracket( "Rule count" );
		UI::Tip( "Drag to do it only the 2nd, 3rd... time this goes off" );

		// Control: the line as it's stored, and what saving makes of it
		if( depth >= 2 )
		{
			static char raw[512];
			static int rawFor = -1;
			const bool native = d.key.IcmpPrefix( "target" ) == 0;
			if( rawFor != i || !ImGui::IsAnyItemActive() )
			{
				idStr::Copynz( raw, native ? d.thing.c_str() : Rules::Format( d ).c_str(), sizeof( raw ) );
			}
			ImGui::SetNextItemWidth( -FLT_MIN );
			ImGui::InputText( va( "##raw%d", i ), raw, sizeof( raw ) );
			if( ImGui::IsItemActive() )
			{
				rawFor = i;
			}
			if( ImGui::IsItemDeactivatedAfterEdit() )
			{
				rawFor = -1;
				if( native )
				{
					document.BeginChange( "Edit link" );
					ent->epairs.Set( d.key, raw );
					document.EndChange();
				}
				else
				{
					Rules::do_t parsed;
					if( Rules::Parse( raw, parsed ) )
					{
						document.BeginChange( "Edit rule" );
						ent->epairs.Set( d.key, raw );
						document.EndChange();
					}
					else
					{
						Status( "That isn't a rule the editor can read: it's left as it was." );
					}
				}
			}
			UI::Tip( va( "The %s key, as saved in the level", d.key.c_str() ) );
			ImGui::TextDisabled( "%s builds into %s", d.key.c_str(), Rules::BuildsInto( ent->epairs.GetString( "name" ), d ).c_str() );
		}
		ImGui::Unindent();
		ImGui::Spacing();

		if( lineChanged && changeIndex < 0 )
		{
			changeIndex = i;
			changed = edit;
		}
		ImGui::PopID();
	}
	if( changeIndex >= 0 )
	{
		// a wait being dragged is already in a change; anything else starts one
		if( !ImGui::IsAnyItemActive() )
		{
			document.BeginChange( "Change rule" );
		}
		Rules::Replace( ent, dos[changeIndex], changed );
		document.EndChange();
	}
	if( removeIndex >= 0 )
	{
		document.BeginChange( "Remove rule" );
		Rules::Remove( ent, dos[removeIndex] );
		document.EndChange();
	}
	if( linkPicking && linkSource == self )
	{
		ImGui::TextColored( ImVec4( 1.0f, 0.85f, 0.2f, 1.0f ), "Click the thing in the view." );
		ImGui::SameLine();
		if( ImGui::SmallButton( "Cancel" ) )
		{
			linkPicking = false;
			linkRuleKind = -1;
		}
		return;
	}
	ImGui::SetNextItemWidth( -FLT_MIN );
	const bool addOpen = ImGui::BeginCombo( "##add", dos.Num() > 0 ? "Do something else too..." : "Do...", ImGuiComboFlags_HeightLarge );
	UI::Mark( "rules_add" );
	if( addOpen )
	{
		for( int k = 0; k < Rules::DO_NUM; k++ )
		{
			const Rules::doKind_t kind = ( Rules::doKind_t )k;
			if( Rules::DoDepth( kind ) > depth )
			{
				continue;
			}
			if( ImGui::Selectable( va( "%s%s", Rules::DoWord( kind ), Rules::DoNeedsThing( kind ) ? "..." : "" ) ) )
			{
				if( Rules::DoNeedsThing( kind ) )
				{
					linkPicking = true;
					linkSource = self;
					linkRuleKind = k;
					Status( va( "%s: click the thing in the view.", Rules::DoWord( kind ) ) );
				}
				else
				{
					Rules::do_t d;
					d.kind = kind;
					d.arg = Rules::DoDefaultArg( kind );
					d.after = Cutscene::TimeForNewDo( ent );
					document.BeginChange( "Add rule" );
					EnsureName( ent );
					Rules::Add( ent, d );
					document.EndChange();
					Help::Event( va( "rule.added:%s", Rules::DoName( kind ) ) );
				}
			}
			if( ImGui::IsItemHovered() )
			{
				ImGui::SetTooltip( "%s", Rules::DoHelp( kind ) );
			}
		}
		ImGui::EndCombo();
	}
	UI::Tip( depth == 0 ? "Pick what to do. Understand and Control offer more" : "Pick what to do" );
}

// every thing that notices something has a When/Do card
static void DrawRulesCard( idMapEntity* ent, const idDeclEntityDef* def )
{
	idDict args;
	if( def != NULL )
	{
		args.Copy( def->dict );
	}
	args.Copy( ent->epairs );
	const idStr when = Rules::WhenWords( args );
	if( when.Length() == 0 )
	{
		return;
	}
	if( UI::BeginCard( "rules", ICON_PLAY, "When / Do", "What happens when this goes off. Each line does one thing, at once or after a wait." ) )
	{
		DrawRules( ent, when );
		// the graph: everything the cards show and more (decision record 0008)
		if( Graph::HasNodes( ent ) )
		{
			Graph::graph_t graph;
			Graph::Load( ent, graph );
			ImGui::Spacing();
			ImGui::PushTextWrapPos( 0.0f );
			ImGui::TextColored( UI::Accent(), ICON_MODE_LOGIC "  Does more than a card shows: %s", Graph::Summary( graph, when ).c_str() );
			ImGui::PopTextWrapPos();
			const bool openGraph = ImGui::Button( ICON_MODE_LOGIC "  Open the graph" );
			UI::Mark( "graph_open" );
			if( openGraph )
			{
				if( UI::Depth() < 1 )
				{
					UI::SetDepth( 1 );
				}
				OpenGraph( ent->epairs.GetString( "name" ) );
			}
			UI::Tip( "The graph shows choices, chance, repeats and numbers that a card can't. It's at Understand" );
		}
		else if( UI::Depth() >= 1 )
		{
			const bool openGraph = ImGui::SmallButton( ICON_MODE_LOGIC "  Open the graph" );
			UI::Mark( "graph_open" );
			if( openGraph )
			{
				if( ent->epairs.GetString( "name" )[0] == '\0' )
				{
					document.BeginChange( "Name it" );
					EnsureName( ent );
					document.EndChange();
				}
				OpenGraph( ent->epairs.GetString( "name" ) );
			}
			UI::Tip( "The same rules as boxes and wires, with more: choices, chance, repeats, numbers" );
		}
	}
	UI::EndCard();
}

// Understand: the lines on other things that act on this one
static void DrawActedOnCard( idMapEntity* ent )
{
	const char* name = ent->epairs.GetString( "name" );
	idStrList lines;
	Rules::ActingOn( document.Map(), name, lines );
	if( lines.Num() == 0 )
	{
		return;
	}
	if( UI::BeginCardAt( 1, "actedon", ICON_PICK, "Set off by", "Lines on other things' When/Do cards that act on this one. Click one to go to it." ) )
	{
		for( int i = 0; i < lines.Num(); i++ )
		{
			const int colon = lines[i].Find( ':' );
			const idStr owner = colon > 0 ? lines[i].Left( colon ) : lines[i];
			if( ImGui::Selectable( va( "%s##acted%d", lines[i].c_str(), i ) ) )
			{
				const int index = EntityIndexByName( owner );
				if( index >= 0 )
				{
					document.selection.Set( Selection( index ) );
					FocusSelection();
				}
			}
		}
	}
	UI::EndCard();
}

static bool IsTriggerZone( const idDeclEntityDef* def )
{
	return def != NULL && idStr::Icmp( def->dict.GetString( "spawnclass" ), "idTrigger_Multi" ) == 0;
}

static void DrawTriggerZoneCard( idMapEntity* ent, const idDeclEntityDef* def )
{
	if( !UI::BeginCard( "triggerzone", ICON_SELECT, "Trigger zone", "An invisible zone, shown in amber in the editor. When the player walks into it, it sets off what it's linked to." ) )
	{
		UI::EndCard();
		return;
	}
	idDict args;
	args.Copy( def->dict );
	args.Copy( ent->epairs );

	bool once = args.GetFloat( "wait", "0.5" ) < 0.0f;
	if( ImGui::Checkbox( "Only the first time", &once ) )
	{
		document.BeginChange( once ? "Only once" : "Every time" );
		ent->epairs.SetFloat( "wait", once ? -1.0f : 0.5f );
		document.EndChange();
	}
	UI::Tip( "Goes off once and never again, like a scare. Otherwise it goes off each time the player walks in" );
	if( UI::Depth() == 0 )
	{
		DrawNeedsKey( ent, "Goes off for", "Only a player carrying this key sets it off" );
	}

	if( UI::Depth() >= 1 )
	{
		bool anything = args.GetBool( "anyTouch" );
		if( ImGui::Checkbox( "Anything sets it off", &anything ) )
		{
			document.BeginChange( "Who sets it off" );
			if( anything )
			{
				ent->epairs.SetBool( "anyTouch", true );
			}
			else
			{
				ent->epairs.Delete( "anyTouch" );
			}
			document.EndChange();
		}
		UI::Tip( "Monsters and moving things set it off too, not only the player" );

		// a condition: what the player has to carry (typed: DOOM 3's items too)
		static char needs[128];
		static int needsFor = -1;
		const int self = document.selection.Primary().entity;
		if( needsFor != self || !ImGui::IsAnyItemActive() )
		{
			idStr::Copynz( needs, args.GetString( "requires" ), sizeof( needs ) );
			needsFor = self;
		}
		UI::FieldLabel( "Only if the player has" );
		ImGui::SetNextItemWidth( -FLT_MIN );
		ImGui::InputTextWithHint( "##requires", "anything (an item's name, like a key card)", needs, sizeof( needs ) );
		if( ImGui::IsItemDeactivatedAfterEdit() )
		{
			document.BeginChange( "Trigger needs" );
			if( needs[0] != '\0' )
			{
				ent->epairs.Set( "requires", needs );
			}
			else
			{
				ent->epairs.Delete( "requires" );
				ent->epairs.Delete( "removeItem" );
			}
			document.EndChange();
		}
		UI::Tip( "It goes off only when the player carries this item, as DOOM 3's key card doors do" );
		if( args.GetString( "requires" )[0] != '\0' )
		{
			bool takes = args.GetBool( "removeItem" );
			if( ImGui::Checkbox( "Takes it from them", &takes ) )
			{
				document.BeginChange( "Trigger takes item" );
				ent->epairs.SetBool( "removeItem", takes );
				document.EndChange();
			}
		}

		float random = args.GetFloat( "random_delay" );
		UI::FieldLabel( "Random extra wait, up to" );
		if( ImGui::SliderFloat( "##random", &random, 0.0f, 10.0f, "%.1f s" ) )
		{
			ent->epairs.SetFloat( "random_delay", idMath::Rint( random * 10.0f ) / 10.0f );
			document.EndChange();
		}
		UndoBracket( "Trigger random wait" );

		float delay = args.GetFloat( "delay" );
		UI::FieldLabel( "Waits before setting off" );
		if( ImGui::SliderFloat( "##delay", &delay, 0.0f, 30.0f, "%.1f s" ) )
		{
			ent->epairs.SetFloat( "delay", idMath::Rint( delay * 10.0f ) / 10.0f );
			document.EndChange();
		}
		UndoBracket( "Trigger delay" );
		if( !once )
		{
			float wait = args.GetFloat( "wait", "0.5" );
			UI::FieldLabel( "Ready again after" );
			if( ImGui::SliderFloat( "##wait", &wait, 0.1f, 30.0f, "%.1f s" ) )
			{
				ent->epairs.SetFloat( "wait", idMath::Rint( wait * 10.0f ) / 10.0f );
				document.EndChange();
			}
			UndoBracket( "Trigger wait" );
		}
	}
	UI::EndCard();
}

static void DrawMoverCard( idMapEntity* ent, const idDeclEntityDef* def )
{
	if( !UI::BeginCard( "mover", ICON_MOVE, "Mover", "Moves when something linked to it sets it off: a Button or a Trigger zone. Pick it from their card." ) )
	{
		UI::EndCard();
		return;
	}
	idDict args;
	args.Copy( def->dict );
	args.Copy( ent->epairs );

	static const char* directions[] = { "Up", "Down", "East (+X)", "North (+Y)", "West (-X)", "South (-Y)" };
	static const float dirValues[] = { -1, -2, 0, 90, 180, 270 };
	const float current = args.GetFloat( "movedir", "-1" );
	int dirIndex = 0;
	for( int i = 0; i < 6; i++ )
	{
		if( idMath::Fabs( current - dirValues[i] ) < 0.5f )
		{
			dirIndex = i;
		}
	}
	UI::FieldLabel( "Moves" );
	if( ImGui::Combo( "##moves", &dirIndex, directions, 6 ) )
	{
		document.BeginChange( "Mover direction" );
		ent->epairs.SetFloat( "movedir", dirValues[dirIndex] );
		document.EndChange();
	}

	float distance = args.GetFloat( "move_distance", "128" );
	UI::FieldLabel( "How far" );
	if( ImGui::DragFloat( "##distance", &distance, 1.0f, 1.0f, 4096.0f, "%.0f units" ) )
	{
		ent->epairs.SetFloat( "move_distance", idMath::Rint( Max( 1.0f, distance ) ) );
		document.EndChange();
	}
	UndoBracket( "Mover distance" );

	float time = args.GetFloat( "time", "2" );
	UI::FieldLabel( "Takes" );
	if( ImGui::SliderFloat( "##time", &time, 0.1f, 20.0f, "%.1f s" ) )
	{
		ent->epairs.SetFloat( "time", idMath::Rint( time * 10.0f ) / 10.0f );
		document.EndChange();
	}
	UndoBracket( "Mover time" );

	const bool toggle = args.GetBool( "toggle", "1" );
	int mode = toggle ? 0 : 1;
	static const char* modes[] = { "Goes to the other end", "Goes, then comes back" };
	UI::FieldLabel( "Each time it's set off" );
	if( ImGui::Combo( "##mode", &mode, modes, 2 ) )
	{
		document.BeginChange( "Mover return" );
		ent->epairs.SetBool( "toggle", mode == 0 );
		document.EndChange();
	}
	if( mode == 1 )
	{
		float wait = args.GetFloat( "wait", "2" );
		UI::FieldLabel( "Comes back after" );
		if( ImGui::SliderFloat( "##wait", &wait, 0.0f, 30.0f, "%.1f s" ) )
		{
			ent->epairs.SetFloat( "wait", idMath::Rint( wait * 10.0f ) / 10.0f );
			document.EndChange();
		}
		UndoBracket( "Mover wait" );
	}
	UI::EndCard();
}

static void DrawButtonCard( idMapEntity* ent, const idDeclEntityDef* def )
{
	if( !UI::BeginCard( "button", ICON_PLAY, "Button", "The player looks at the button's screen and clicks it. It sets off what it's linked to." ) )
	{
		UI::EndCard();
		return;
	}
	static char word[64];
	static int wordFor = -1;
	const int self = document.selection.Primary().entity;
	if( wordFor != self || !ImGui::IsAnyItemActive() )
	{
		idDict args;
		args.Copy( def->dict );
		args.Copy( ent->epairs );
		idStr::Copynz( word, args.GetString( "gui_parm1", "Press" ), sizeof( word ) );
		wordFor = self;
	}
	UI::FieldLabel( "Says" );
	ImGui::SetNextItemWidth( -FLT_MIN );
	ImGui::InputTextWithHint( "##word", "Press", word, sizeof( word ) );
	if( ImGui::IsItemDeactivatedAfterEdit() )
	{
		document.BeginChange( "Button words" );
		ent->epairs.Set( "gui_parm1", word );
		document.EndChange();
	}
	UI::Tip( "The word on the button's screen" );
	UI::EndCard();
}

// has a surface that can show what a camera sees (remoteRenderMap), or shows one already
static bool CanShowCamera( const idMapEntity* ent, const idDeclEntityDef* def )
{
	if( ent->epairs.GetString( "cameraTarget" )[0] != '\0' || ( def != NULL && idStr::Icmp( def->GetName(), "daedalus_screen" ) == 0 ) )
	{
		return true;
	}
	for( int p = 0; p < ent->GetNumPrimitives(); p++ )
	{
		if( ent->GetPrimitive( p )->GetType() != idMapPrimitive::TYPE_BRUSH )
		{
			continue;
		}
		const idMapBrush* brush = static_cast<const idMapBrush*>( ent->GetPrimitive( p ) );
		for( int s = 0; s < brush->GetNumSides(); s++ )
		{
			if( idStr::Icmp( brush->GetSide( s )->GetMaterial(), "daedalus/screen" ) == 0 )
			{
				return true;
			}
		}
	}
	return false;
}

// a screen shows a camera's picture, a new camera's, or (no name) its GUI again. The first GUI every Screen
// has is a solid panel, so it makes way for one that's clear
static void ScreenShows( int entity, const char* name, bool wantsNew )
{
	static const char* const FIRST_GUI = "guis/daedalus/screen.gui";
	static const char* const CAMERA_GUI = "guis/daedalus/camera.gui";
	const Selection screen( entity );
	const idStr made = wantsNew ? Cutscene::NewCamera() : idStr( name );
	idMapEntity* ent = document.Map()->GetEntity( entity );
	document.BeginChange( "What the screen shows" );
	const idStr gui = ent->epairs.GetString( "gui", FIRST_GUI );
	const bool isScreen = idStr::Icmp( ent->epairs.GetString( "classname" ), "daedalus_screen" ) == 0;
	if( made.Length() > 0 )
	{
		ent->epairs.Set( "cameraTarget", made );
		if( isScreen && gui.Icmp( FIRST_GUI ) == 0 )
		{
			ent->epairs.Set( "gui", CAMERA_GUI );
		}
	}
	else
	{
		ent->epairs.Delete( "cameraTarget" );
		if( gui.Icmp( CAMERA_GUI ) == 0 )
		{
			ent->epairs.Delete( "gui" );
		}
	}
	document.EndChange();
	if( wantsNew )
	{
		document.selection.Set( screen );		// stays with the screen: its picture is what's looked at
		Status( va( "It shows what the new camera %s sees. Fly somewhere else and use Put it where I am on the camera's card to move it.", made.c_str() ) );
	}
}

// editorScreenShows <camera | new | gui>: what the selected screen shows
static void EditorScreenShows_f( const idCmdArgs& args )
{
	const int entity = document.selection.Primary().entity;
	if( args.Argc() < 2 || document.SelectedEntity() == NULL || entity <= 0 )
	{
		common->Printf( "usage: editorScreenShows <camera's name> | new | gui, with a screen selected\n" );
		return;
	}
	ScreenShows( entity, idStr::Icmp( args.Argv( 1 ), "gui" ) == 0 ? "" : args.Argv( 1 ), idStr::Icmp( args.Argv( 1 ), "new" ) == 0 );
	const idMapEntity* ent = document.Map()->GetEntity( entity );
	common->Printf( "%s shows '%s' with %s\n", ent->epairs.GetString( "name" ), ent->epairs.GetString( "cameraTarget" ), ent->epairs.GetString( "gui", "its first GUI" ) );
}

// anything with a screen (a Screen, a Button, DOOM 3's wall panels): the GUI it shows, opened in the GUI panel
static void DrawScreenCard( idMapEntity* ent, const idDeclEntityDef* def )
{
	idStr gui = ent->epairs.GetString( "gui" );
	if( gui.Length() == 0 && def != NULL )
	{
		gui = def->dict.GetString( "gui" );
	}
	const bool canWatch = CanShowCamera( ent, def );
	if( gui.Length() == 0 && !canWatch )
	{
		return;
	}
	if( UI::BeginCard( "screen", ICON_VIEW_3D, "Screen", canWatch ? "It shows a .gui (change it in the GUI panel), or what a camera somewhere else sees." : "What it shows is a .gui. Change it in the GUI panel; while Play is paused, the game shows each change." ) )
	{
		if( canWatch )
		{
			idStr name = ent->epairs.GetString( "cameraTarget" );
			const idStr was = name;
			UI::FieldLabel( "Shows" );
			ImGui::SetNextItemWidth( -FLT_MIN );
			const bool wantsNew = Cutscene::PickCamera( "##screencamera", "Its GUI", name );
			UI::Mark( "screen_camera" );
			UI::Tip( "What a camera sees, live. Each such screen in sight draws the level again, so a few in one room are plenty" );
			if( wantsNew || name.Icmp( was ) != 0 )
			{
				ScreenShows( document.selection.Primary().entity, name, wantsNew );
				UI::EndCard();
				return;		// a new camera moved the level's things in memory
			}
		}
		if( gui.Length() == 0 )
		{
			UI::EndCard();
			return;
		}
		ImGui::TextDisabled( "%s", gui.c_str() );
		const bool edit = ImGui::Button( ICON_DRAW "  Edit in the GUI panel" );
		UI::Mark( "screen_edit" );
		if( edit )
		{
			ShowGuiPanel();
			Gui::Open( gui );
		}
		UI::Tip( gui.Icmp( "guis/daedalus/button.gui" ) == 0 ? "Every Button shows this one GUI, so a change shows on all of them" : "Opens what it shows in the GUI panel" );
	}
	UI::EndCard();
}

// a key: its name (what doors and trigger zones ask for) and colour
static void DrawKeyCard( idMapEntity* ent, const idDeclEntityDef* def )
{
	if( UI::BeginCard( "key", ICON_PLAY, "Key", "The player carries it once picked up. Doors and trigger zones can ask for it by name." ) )
	{
		static char name[64];
		static int nameFor = -1;
		const int self = document.selection.Primary().entity;
		if( nameFor != self || !ImGui::IsAnyItemActive() )
		{
			idStr::Copynz( name, ent->epairs.GetString( "inv_name", def->dict.GetString( "inv_name" ) ), sizeof( name ) );
			nameFor = self;
		}
		UI::FieldLabel( "Name" );
		ImGui::SetNextItemWidth( -FLT_MIN );
		ImGui::InputTextWithHint( "##keyname", "Red key", name, sizeof( name ) );
		if( ImGui::IsItemDeactivatedAfterEdit() && name[0] != '\0' )
		{
			document.BeginChange( "Key name" );
			ent->epairs.Set( "inv_name", name );
			document.EndChange();
		}
		idVec3 color = ent->epairs.GetVector( "_color", def->dict.GetString( "_color", "1 1 1" ) );
		UI::FieldLabel( "Colour" );
		if( ImGui::ColorEdit3( "##keycolor", color.ToFloatPtr(), ImGuiColorEditFlags_NoInputs ) )
		{
			ent->epairs.SetVector( "_color", color );
			document.EndChange();
		}
		UndoBracket( "Key colour" );
	}
	UI::EndCard();
}

static void DrawTimerCard( idMapEntity* ent, const idDeclEntityDef* def )
{
	if( UI::BeginCard( "timer", ICON_PLAY, "Timer", "Goes off every few seconds and does what its When/Do card says. Setting it off from another rule turns it on, or off again." ) )
	{
		idDict args;
		args.Copy( def->dict );
		args.Copy( ent->epairs );
		float wait = args.GetFloat( "wait", "5" );
		UI::FieldLabel( "Every" );
		if( ImGui::SliderFloat( "##every", &wait, 0.1f, 120.0f, "%.1f s", ImGuiSliderFlags_Logarithmic ) )
		{
			ent->epairs.SetFloat( "wait", idMath::Rint( Max( 0.1f, wait ) * 10.0f ) / 10.0f );
			document.EndChange();
		}
		UndoBracket( "Timer time" );
		bool on = args.GetBool( "start_on", "1" );
		if( ImGui::Checkbox( "Starts when the level starts", &on ) )
		{
			document.BeginChange( "Timer starts" );
			ent->epairs.SetBool( "start_on", on );
			document.EndChange();
		}
		UI::Tip( "Otherwise it waits until a rule sets it off" );
		if( UI::Depth() >= 1 )
		{
			float random = args.GetFloat( "random" );
			UI::FieldLabel( "More or less, up to" );
			if( ImGui::SliderFloat( "##random", &random, 0.0f, Max( 0.0f, wait - 0.1f ), "%.1f s" ) )
			{
				ent->epairs.SetFloat( "random", idMath::Rint( random * 10.0f ) / 10.0f );
				document.EndChange();
			}
			UndoBracket( "Timer random" );
			float delay = args.GetFloat( "delay" );
			UI::FieldLabel( "First time after" );
			if( ImGui::SliderFloat( "##delay", &delay, 0.0f, 120.0f, "%.1f s" ) )
			{
				ent->epairs.SetFloat( "delay", idMath::Rint( delay * 10.0f ) / 10.0f );
				document.EndChange();
			}
			UndoBracket( "Timer first" );
		}
	}
	UI::EndCard();
}

static void DrawCounterCard( idMapEntity* ent, const idDeclEntityDef* def )
{
	if( UI::BeginCard( "counter", ICON_PLAY, "Counter", "Counts each time a rule sets it off, and goes off at its number: three monsters dead, five switches pressed." ) )
	{
		idDict args;
		args.Copy( def->dict );
		args.Copy( ent->epairs );
		int count = args.GetInt( "count", "3" );
		UI::FieldLabel( "Goes off at" );
		if( ImGui::DragInt( "##count", &count, 0.1f, 1, 999 ) )
		{
			ent->epairs.SetInt( "count", Max( 1, count ) );
			document.EndChange();
		}
		UndoBracket( "Counter number" );
		idStrList lines;
		Rules::ActingOn( document.Map(), ent->epairs.GetString( "name" ), lines );
		if( lines.Num() == 0 )
		{
			ImGui::TextColored( ImVec4( 1.0f, 0.85f, 0.2f, 1.0f ), "Nothing counts on it yet." );
			UI::Tip( "Give the things it counts a line: Set off this counter" );
		}
		else
		{
			ImGui::TextDisabled( "%d %s set it off", lines.Num(), lines.Num() == 1 ? "line" : "lines" );
		}
		if( UI::Depth() >= 1 )
		{
			bool repeat = args.GetBool( "repeat" );
			if( ImGui::Checkbox( "Counts again afterwards", &repeat ) )
			{
				document.BeginChange( "Counter repeats" );
				ent->epairs.SetBool( "repeat", repeat );
				document.EndChange();
			}
			UI::Tip( "Goes off again at every so many. Otherwise it's done after the first time" );
		}
	}
	UI::EndCard();
}

static void DrawEntityInspector( idMapEntity* ent )
{
	const char* classname = ent->epairs.GetString( "classname" );
	const idDeclEntityDef* def = static_cast<const idDeclEntityDef*>( declManager->FindType( DECL_ENTITYDEF, classname, false ) );
	const bool isWorld = document.selection.Primary().entity == 0;

	if( !isWorld )
	{
		DrawPlacementCard();
	}
	else
	{
		DrawLevelLightingCard( ent );
	}
	if( idStr::Icmp( classname, "func_door" ) == 0 )
	{
		DrawDoorCard( ent, def );
	}
	if( idStr::Icmp( classname, "light" ) == 0 )
	{
		DrawLightCard( ent );
	}
	if( !isWorld && ent->GetNumPrimitives() > 0 && IsTriggerZone( def ) )
	{
		DrawTriggerZoneCard( ent, def );
	}
	if( def != NULL && idStr::Icmp( classname, "daedalus_mover" ) == 0 )
	{
		DrawMoverCard( ent, def );
	}
	if( def != NULL && idStr::Icmp( classname, "daedalus_button" ) == 0 )
	{
		DrawButtonCard( ent, def );
	}
	DrawScreenCard( ent, def );
	if( def != NULL && idStr::Icmp( def->dict.GetString( "spawnclass" ), "idTrigger_Timer" ) == 0 )
	{
		DrawTimerCard( ent, def );
	}
	if( def != NULL && def->dict.GetBool( "inv_carry" ) && idStr::Icmpn( def->GetName(), "daedalus_", 9 ) == 0 )
	{
		DrawKeyCard( ent, def );
	}
	if( def != NULL && idStr::Icmp( def->dict.GetString( "spawnclass" ), "idTrigger_Count" ) == 0 )
	{
		DrawCounterCard( ent, def );
	}
	if( ( Cutscene::IsCutscene( ent ) && Cutscene::DrawCard( ent ) ) || Cutscene::DrawDoomCard( ent ) )
	{
		showCutscene = true;
		ImGui::SetWindowFocus( WINDOW_CUTSCENE );
	}
	if( !isWorld && Anims::DrawCard( ent ) )
	{
		showAnimation = true;
		ImGui::SetWindowFocus( WINDOW_ANIMATION );
	}
	if( !isWorld )
	{
		DrawRulesCard( ent, def );
		DrawActedOnCard( ent );
	}
	if( !isWorld && ent->GetNumPrimitives() == 0 && ( Import::IsModelFile( ent->epairs.GetString( "model" ) ) || Import::FindByModel( ent->epairs.GetString( "model" ) ) != NULL ) )
	{
		DrawModelCard( ent );
	}
	if( !isWorld && idStr::Icmp( classname, "daedalus_pda" ) == 0 )
	{
		DrawPdaCard( ent );
	}
	if( !isWorld && ( idStr::Icmp( classname, "speaker" ) == 0 || ent->epairs.FindKey( "s_shader" ) != NULL ) )
	{
		DrawSoundCard( ent );
	}
	if( !isWorld )
	{
		DrawLinksCard( ent );
	}
	if( ent->GetNumPrimitives() > 0 && !isWorld )
	{
		if( UI::BeginCard( "brushes", ICON_BRUSH, "Brushes", "This thing is made of brushes. Giving them back turns them into plain level geometry again." ) )
		{
			ImGui::AlignTextToFramePadding();
			ImGui::Text( "%d brushes", ent->GetNumPrimitives() );
			ImGui::SameLine();
			if( ImGui::Button( ICON_UNGROUP "  Back to plain brushes" ) )
			{
				document.UngroupSelection();
				UI::EndCard();
				return;
			}
		}
		UI::EndCard();
	}
	DrawAdvancedCard( ent, def );
}

// the page about a kind of thing: by its class, else by what the engine makes of it; NULL when there's none
static const char* HelpPageFor( const idDeclEntityDef* def )
{
	if( def == NULL )
	{
		return NULL;
	}
	if( Help::PageExists( def->GetName() ) )
	{
		return def->GetName();
	}
	const char* spawnClass = def->dict.GetString( "spawnclass" );
	return Help::PageExists( spawnClass ) ? spawnClass : NULL;
}

// the selection's name and what it is, above the cards
static void DrawInspectorHeader( const char* icon, const char* title, const char* subtitle, const char* usage, const char* page = NULL )
{
	const float startY = ImGui::GetCursorPosY();
	ImGui::SetCursorPosX( ImGui::GetContentRegionMax().x - ImGui::GetFrameHeight() );
	UI::HelpButton( page != NULL ? page : "panels/inspector", page != NULL ? "What this is, and what it can do" : "About the Inspector" );
	ImGui::SetCursorPosY( startY );
	ImGui::PushFont( UI::Font( UI::FONT_TITLE ) );
	ImGui::TextColored( UI::Accent(), "%s", icon );
	ImGui::SameLine();
	ImGui::TextUnformatted( title );
	ImGui::PopFont();
	if( subtitle != NULL && subtitle[0] != '\0' )
	{
		ImGui::TextDisabled( "%s", subtitle );
	}
	if( usage != NULL && usage[0] != '\0' )
	{
		UI::Hint( usage );
	}
	ImGui::Spacing();
	DrawLiveSelection();
	DrawSelectionProblems();
}

static void DrawInspector()
{
	if( !ImGui::Begin( WINDOW_INSPECTOR, &showInspector ) )
	{
		ImGui::End();
		return;
	}

	if( !document.SelectionIsValid() )
	{
		// an empty state that says what to do
		const float width = ImGui::GetContentRegionAvail().x;
		ImGui::Dummy( ImVec2( 0.0f, 24.0f * UI::Scale() ) );
		ImFont* iconFont = UI::Font( UI::FONT_ICON );
		const float iconWidth = iconFont->CalcTextSizeA( iconFont->FontSize, FLT_MAX, 0.0f, ICON_SELECT ).x;
		ImGui::SetCursorPosX( ImGui::GetCursorPosX() + ( width - iconWidth ) * 0.5f );
		ImGui::PushFont( iconFont );
		ImGui::TextDisabled( ICON_SELECT );
		ImGui::PopFont();
		ImGui::PushFont( UI::Font( UI::FONT_BOLD ) );
		const float textWidth = ImGui::CalcTextSize( "Nothing selected" ).x;
		ImGui::SetCursorPosX( ImGui::GetCursorPosX() + ( width - textWidth ) * 0.5f );
		ImGui::TextUnformatted( "Nothing selected" );
		ImGui::PopFont();
		ImGui::Spacing();
		UI::Hint( "Click something in the view or the Outliner to see and change it. Ctrl+click adds to the selection; Shift+click picks a single face." );
		ImGui::Spacing();
		if( document.IsOpen() && ImGui::Button( ICON_SETTINGS "  Level settings", ImVec2( -FLT_MIN, 0 ) ) )
		{
			document.selection.Set( Selection( 0 ) );
		}
		ImGui::End();
		return;
	}

	const int count = document.selection.Num();
	if( DrawPieceInspector() )
	{
		ImGui::End();
		return;
	}
	if( document.selection.IsFaces() )
	{
		DrawInspectorHeader( ICON_PAINT, count > 1 ? va( "%d faces", count ) : "Face", "Shift+click more faces to add them", NULL );
		DrawFaceInspector();
	}
	else if( document.selection.Primary().IsPrimitive() )
	{
		const bool isBrush = document.SelectedPrimitive()->GetType() == idMapPrimitive::TYPE_BRUSH;
		DrawInspectorHeader( isBrush ? ICON_BRUSH : ICON_PATCH, count > 1 ? va( "%d selected", count ) : ( isBrush ? "Brush" : "Patch" ),
							 document.selection.Primary().entity == 0 ? "Part of the level" : "Part of a brush thing", NULL );
		DrawPartCard();
		DrawPrimitiveInspector( document.SelectedPrimitive() );
	}
	else
	{
		idMapEntity* ent = document.SelectedEntity();
		const char* classname = ent->epairs.GetString( "classname" );
		const idDeclEntityDef* def = static_cast<const idDeclEntityDef*>( declManager->FindType( DECL_ENTITYDEF, classname, false ) );
		if( document.selection.Primary().entity == 0 )
		{
			DrawInspectorHeader( ICON_SETTINGS, "Level settings", "worldspawn", "Settings for the whole level. The level's own brushes are listed under Level geometry in the Outliner." );
		}
		else
		{
			const char* name = ent->epairs.GetString( "name", classname );
			const char* typeLabel = def != NULL ? ThingLabel( def ) : classname;
			idStr subtitle = typeLabel;
			if( count > 1 )
			{
				subtitle = va( "%s  -  %d selected, showing the last one picked", typeLabel, count );
			}
			DrawInspectorHeader( def != NULL ? ThingIcon( def ) : ICON_ENTITY, name, subtitle.c_str(), def != NULL ? def->dict.GetString( "editor_usage" ) : NULL, HelpPageFor( def ) );
			DrawPartCard();
		}
		DrawEntityInspector( ent );
	}

	ImGui::End();
}

// the point where a screen ray crosses the horizontal plane at height z
static bool RayToHeight( float x, float y, float z, idVec3& point )
{
	idVec3 start, dir;
	view.ScreenRay( x, y, start, dir );
	if( idMath::Fabs( dir.z ) < 1e-4f )
	{
		return false;
	}
	const float t = ( z - start.z ) / dir.z;
	if( t <= 0.0f || t > 65536.0f )
	{
		return false;
	}
	point = start + dir * t;
	return true;
}

// where something dropped at a screen position goes: on the surface under it, else on the
// floor grid, else a little in front of the camera
static idVec3 PlacementPointAt( float x, float y, idVec3* surfaceNormal = NULL )
{
	idVec3 point, normal;
	if( view.Trace( document, x, y, point, normal ) && ( point - view.camera.origin ).LengthSqr() < Square( 8192.0f ) )
	{
		if( surfaceNormal != NULL )
		{
			*surfaceNormal = normal;
		}
		return SnapToGrid( point + normal );
	}

	if( surfaceNormal != NULL )
	{
		surfaceNormal->Set( 0, 0, 1 );
	}
	if( RayToHeight( x, y, view.gridZ, point ) && ( point - view.camera.origin ).LengthSqr() < Square( 8192.0f ) )
	{
		return SnapToGrid( point );
	}
	idVec3 start, dir;
	view.ScreenRay( x, y, start, dir );
	return SnapToGrid( start + dir * 256.0f );
}

static idVec3 PlacementPoint( idVec3* surfaceNormal = NULL )
{
	const ImVec2 size = ImGui::GetIO().DisplaySize;
	return PlacementPointAt( size.x * 0.5f, size.y * 0.5f, surfaceNormal );
}

static bool MakeAndAddShape( shapeType_t type, const idBounds& box )
{
	idList<idMapPrimitive*> prims;
	if( !MakeShapePrimitives( type, shapeSettings, box, currentMaterial, prims ) )
	{
		Status( va( "Couldn't make a %s that size with these settings.", ShapeName( type ) ) );
		return false;
	}
	document.AddPrimitives( prims, va( "Add %s", ShapeName( type ) ) );
	Help::Event( "shape.added" );
	return true;
}

// a shape at its usual size, sitting on floors, standing out from walls, hanging from ceilings
static void PlaceShapeAt( shapeType_t type, float x, float y )
{
	if( !document.IsOpen() )
	{
		return;
	}

	idVec3 normal;
	const idVec3 point = PlacementPointAt( x, y, &normal );
	const idVec3 size = ShapeDefaultSize( type );
	idVec3 center = point;
	if( normal.z > 0.7f )
	{
		center.z = point.z + size.z * 0.5f;
	}
	else if( normal.z < -0.7f )
	{
		center.z = point.z - size.z * 0.5f;
	}
	else
	{
		center += normal * ( idMath::Fabs( normal.x ) * size.x + idMath::Fabs( normal.y ) * size.y ) * 0.5f;
	}
	center = SnapToGrid( center - size * 0.5f ) + size * 0.5f;

	if( MakeAndAddShape( type, idBounds( center - size * 0.5f, center + size * 0.5f ) ) )
	{
		Status( va( "Added a %s.", ShapeName( type ) ) );
	}
}

static void PlaceShape( shapeType_t type )
{
	const ImVec2 size = ImGui::GetIO().DisplaySize;
	PlaceShapeAt( type, size.x * 0.5f, size.y * 0.5f );
}

// turns the selection about its centre, around the vertical
static void TurnSelection( float degrees )
{
	idBounds bounds;
	if( !document.CanTransformSelection() || !document.SelectionBounds( bounds ) )
	{
		return;
	}
	idVec3 pivot = bounds.GetCenter();
	if( document.selection.Num() == 1 && document.selection.Primary().primitive < 0 && document.SelectedEntity()->GetNumPrimitives() == 0 )
	{
		pivot = document.SelectedEntity()->epairs.GetVector( "origin" );
	}
	const float angle = DEG2RAD( degrees );
	const idMat3 turn( cos( angle ), -sin( angle ), 0, sin( angle ), cos( angle ), 0, 0, 0, 1 );
	const idVec3 turned( turn[0] * pivot, turn[1] * pivot, turn[2] * pivot );
	document.BeginChange( "Turn" );
	document.TransformSelection( turn, pivot - turned );
	document.EndChange();
}

// lays tiles out in rows that fit the panel
static void TileFlow( int index, float tile )
{
	if( index == 0 )
	{
		return;
	}
	const float spacing = ImGui::GetStyle().ItemSpacing.x;
	const float lineEnd = ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x;
	if( lineEnd + spacing + tile <= ImGui::GetWindowContentRegionMax().x )
	{
		ImGui::SameLine();
	}
}

// the types meant for levels (they document themselves with editor_usage), grouped by the
// prefix of their names: monster_, ammo_, func_... as id's editor grouped them
struct ThingGroup
{
	idStr		prefix;
	idStr		label;
	idList<int>	defs;
};

static const char* ThingGroupLabel( const idStr& prefix )
{
	static const char* labels[][2] =
	{
		{ "monster", "Monsters" }, { "char", "Characters" }, { "ai", "AI helpers" },
		{ "weapon", "Weapons" }, { "ammo", "Ammo" }, { "item", "Items" }, { "powerup", "Power-ups" },
		{ "moveable", "Movable props" }, { "func", "Machinery (func)" }, { "trigger", "Triggers" },
		{ "target", "Actions (target)" }, { "info", "Markers (info)" }, { "path", "Paths" },
		{ "light", "Lights" }, { "speaker", "Sounds" }, { "env", "Effects (env)" }, { "text", "Text" },
		{ "misc", "Misc" }, { "env", "Effects" }, { "obj", "Objectives" }, { "video", "Videos" },
		{ "pda", "PDAs" }, { "debris", "Debris" }, { "damage", "Damage" }, { "fx", "FX" },
		{ "daedalus", "Pickups" },
	};
	for( int i = 0; i < ( int )( sizeof( labels ) / sizeof( labels[0] ) ); i++ )
	{
		if( prefix.Icmp( labels[i][0] ) == 0 )
		{
			return labels[i][1];
		}
	}
	return NULL;
}

class idSort_ThingGroup : public idSort_Quick< ThingGroup, idSort_ThingGroup >
{
public:
	int Compare( const ThingGroup& a, const ThingGroup& b ) const
	{
		return a.label.Icmp( b.label );
	}
};

static const idList<ThingGroup>& ThingGroups()
{
	static idList<ThingGroup> groups;
	static int builtCount = -1;
	const int count = declManager->GetNumDecls( DECL_ENTITYDEF );
	if( count == builtCount )
	{
		return groups;
	}
	builtCount = count;
	groups.Clear();
	for( int i = 0; i < count; i++ )
	{
		const idDeclEntityDef* def = static_cast<const idDeclEntityDef*>( declManager->DeclByIndex( DECL_ENTITYDEF, i, true ) );
		if( def == NULL || def->dict.GetString( "editor_usage" )[0] == '\0' || IsBrushThing( def ) ||
				idStr::Icmp( def->GetName(), "worldspawn" ) == 0 || idStr::Icmp( def->GetName(), "player" ) == 0 )
		{
			continue;
		}
		idStr prefix = def->GetName();
		const int underscore = prefix.Find( '_' );
		if( underscore > 0 )
		{
			prefix = prefix.Left( underscore );
		}
		prefix.ToLower();
		int g = 0;
		for( ; g < groups.Num() && groups[g].prefix != prefix; g++ )
		{
		}
		if( g == groups.Num() )
		{
			ThingGroup& group = groups.Alloc();
			group.prefix = prefix;
			const char* label = ThingGroupLabel( prefix );
			group.label = label != NULL ? label : prefix.c_str();
			if( label == NULL && group.label.Length() > 0 )
			{
				group.label[0] = idStr::ToUpper( group.label[0] );
			}
		}
		groups[g].defs.Append( i );
	}
	// named groups first, alphabetically; one-off prefixes after them under Other
	ThingGroup other;
	other.prefix = "other";
	other.label = "Other";
	for( int g = groups.Num() - 1; g >= 0; g-- )
	{
		if( groups[g].defs.Num() < 3 && ThingGroupLabel( groups[g].prefix ) == NULL )
		{
			other.defs.Append( groups[g].defs );
			groups.RemoveIndex( g );
		}
	}
	groups.SortWithTemplate( idSort_ThingGroup() );
	if( other.defs.Num() > 0 )
	{
		groups.Append( other );
	}
	return groups;
}

/*
	Content > Levels: the game's levels in the order they're played, then the others
*/

// a small button at the right end of the row just drawn; from the right, 0 is the last
static bool RowButton( const char* id, const char* icon, const char* tip, int fromRight )
{
	const float size = ImGui::GetFrameHeight();
	ImGui::SameLine( Max( 0.0f, ImGui::GetWindowContentRegionMax().x - ( fromRight + 1 ) * ( size + 4.0f * UI::Scale() ) ) );
	return UI::IconButton( id, icon, tip );
}

static void DrawLevelRow( const char* map, int place )
{
	// copied: a change to the list below may move what map points to
	const idStr name = map;
	const bool isOpen = document.IsOpen() && name.Icmp( document.Name() ) == 0;
	const bool there = place < 0 || Levels::Exists( name );
	ImGui::PushID( name );

	const ImVec2 at = ImGui::GetCursorPos();
	if( !there )
	{
		ImGui::PushStyleColor( ImGuiCol_Text, UI::Warn() );
	}
	const idStr label = place >= 0 ? va( "%d   %s", place + 1, Levels::Name( name ).c_str() ) : va( ICON_MAP_FILE "  %s", name.c_str() );
	const bool clicked = ImGui::Selectable( va( "%s##row", label.c_str() ), isOpen || selectedLevel.Icmp( name ) == 0,
											ImGuiSelectableFlags_AllowDoubleClick | ImGuiSelectableFlags_AllowOverlap, ImVec2( 0.0f, ImGui::GetFrameHeight() ) );
	if( !there )
	{
		ImGui::PopStyleColor();
	}
	if( clicked )
	{
		selectedLevel = name;
		if( ImGui::IsMouseDoubleClicked( ImGuiMouseButton_Left ) && !isOpen && there )
		{
			OpenMap( name );
		}
	}
	if( place >= 0 )
	{
		UI::Tip( there ? va( "%s\nDrag it up or down to change when it's played.", name.c_str() ) : va( "%s isn't there any more. Take it out of the game, or make it again with New level.", name.c_str() ) );
		if( ImGui::BeginDragDropSource( ImGuiDragDropFlags_SourceNoDisableHover ) )
		{
			ImGui::SetDragDropPayload( "LEVEL_ORDER", &place, sizeof( place ) );
			ImGui::TextUnformatted( Levels::Name( name ) );
			ImGui::EndDragDropSource();
		}
		if( ImGui::BeginDragDropTarget() )
		{
			const ImGuiPayload* payload = ImGui::AcceptDragDropPayload( "LEVEL_ORDER" );
			if( payload != NULL && payload->DataSize == sizeof( int ) )
			{
				levelMoveFrom = *( const int* )payload->Data;
				levelMoveTo = place;
			}
			ImGui::EndDragDropTarget();
		}
	}
	const ImVec2 after = ImGui::GetCursorPos();
	ImGui::SetCursorPos( ImVec2( at.x, at.y ) );
	ImGui::Dummy( ImVec2( 0.0f, ImGui::GetFrameHeight() ) );

	if( place >= 0 )
	{
		if( RowButton( "leveltitle", ICON_SETTINGS, "Name it: what players see while it loads, and in their saved games", 1 ) )
		{
			idStr::Copynz( levelTitleBuffer, Levels::Order()[place].title.c_str(), sizeof( levelTitleBuffer ) );
			ImGui::OpenPopup( "##leveltitle" );
		}
		if( ImGui::BeginPopup( "##leveltitle" ) )
		{
			ImGui::TextUnformatted( "The level's name" );
			ImGui::SetNextItemWidth( 260.0f * UI::Scale() );
			if( ImGui::IsWindowAppearing() )
			{
				ImGui::SetKeyboardFocusHere();
			}
			const bool enter = ImGui::InputTextWithHint( "##title", "The Harbour", levelTitleBuffer, sizeof( levelTitleBuffer ), ImGuiInputTextFlags_EnterReturnsTrue );
			Hint( "Players see it while the level loads and in their saved games." );
			if( ImGui::Button( "Done" ) || enter )
			{
				Levels::SetTitle( name, levelTitleBuffer );
				ImGui::CloseCurrentPopup();
			}
			ImGui::EndPopup();
		}
		if( RowButton( "levelout", ICON_CLOSE, "Take it out of the game. The level itself stays.", 0 ) )
		{
			levelRemove = name;
		}
	}
	else if( RowButton( "leveladd", ICON_PLUS, "Add it to your game, after the levels already in it", 0 ) )
	{
		levelAdd = name;
	}
	if( isOpen )
	{
		const float size = ImGui::GetFrameHeight();
		const float width = ImGui::CalcTextSize( "open" ).x;
		ImGui::SameLine( Max( 0.0f, ImGui::GetWindowContentRegionMax().x - ( place >= 0 ? 2 : 1 ) * ( size + 4.0f * UI::Scale() ) - width - 12.0f * UI::Scale() ) );
		ImGui::AlignTextToFramePadding();
		ImGui::TextDisabled( "open" );
	}
	ImGui::SetCursorPos( after );
	ImGui::PopID();
}

static void DrawLevelLists()
{
	levelMoveFrom = -1;
	levelAdd.Clear();
	levelRemove.Clear();

	const int inGame = Levels::Order().Num();
	ImGui::AlignTextToFramePadding();
	ImGui::TextUnformatted( "Your game, in order" );
	if( inGame > 0 )
	{
		ImGui::SameLine();
		if( ImGui::Button( ICON_PLAY "  Play the game" ) )
		{
			PlayWholeGame();
		}
		UI::Tip( "Play from the first level, as players will" );
	}
	else
	{
		Hint( "Add levels here in the order they're played: the + beside a level. Then a Go to level card can go to the next one, and New game in the menu starts with the first." );
	}
	for( int i = 0; i < inGame; i++ )
	{
		DrawLevelRow( Levels::Order()[i].map, i );
	}

	bool any = false;
	for( int i = 0; i < mapList.Num(); i++ )
	{
		if( Levels::Find( mapList[i] ) >= 0 )
		{
			continue;
		}
		if( !any )
		{
			any = true;
			ImGui::Spacing();
			ImGui::Separator();
			ImGui::TextUnformatted( inGame > 0 ? "Other levels" : "Levels" );
		}
		DrawLevelRow( mapList[i], -1 );
	}
	if( mapList.Num() == 0 )
	{
		Hint( "No levels in this project yet." );
	}

	// changes wait until the lists are drawn
	if( levelMoveFrom >= 0 )
	{
		Levels::Move( levelMoveFrom, levelMoveTo );
	}
	if( levelRemove.Length() > 0 )
	{
		Levels::Remove( levelRemove );
	}
	if( levelAdd.Length() > 0 && Levels::Add( levelAdd ) )
	{
		Help::Event( "level.added" );
	}
}

static void PlacePda( const char* pda )
{
	PlaceThing( "daedalus_pda" );
	idMapEntity* ent = document.SelectedEntity();
	if( ent != NULL && idStr::Icmp( ent->epairs.GetString( "classname" ), "daedalus_pda" ) == 0 )
	{
		document.BeginChange( "Whose PDA" );
		ent->epairs.Set( "pda_name", pda );
		document.EndChange();
	}
}

static void DrawContentBrowser()
{
	if( openPdaTab )
	{
		showContentBrowser = true;
		ImGui::SetNextWindowFocus();
	}
	if( !ImGui::Begin( WINDOW_CONTENT_BROWSER, &showContentBrowser ) )
	{
		ImGui::End();
		return;
	}

	if( ImGui::BeginTabBar( "content_tabs", ImGuiTabBarFlags_None ) )
	{
		if( ImGui::TabItemButton( ICON_HELP "##contenthelp", ImGuiTabItemFlags_Trailing | ImGuiTabItemFlags_NoTooltip ) )
		{
			Help::Open( "panels/content" );
		}
		UI::Tip( "About the Content panel" );
		if( ImGui::BeginTabItem( ICON_MAP_FILE "  Levels" ) )
		{
			if( mapListDirty )
			{
				RefreshMapList();
			}
			if( ImGui::Button( ICON_NEW "  New level" ) )
			{
				openNewMapPopup = true;
			}
			ImGui::SameLine();
			if( UI::IconButton( "refresh", ICON_UNDO, "Look for new levels" ) )
			{
				RefreshMapList();
			}
			ImGui::SameLine();
			ImGui::AlignTextToFramePadding();
			Hint( "Double-click a level to open it." );

			ImGui::BeginChild( "maps" );
			DrawLevelLists();
			ImGui::EndChild();
			ImGui::EndTabItem();
		}

		if( ImGui::BeginTabItem( ICON_MATERIAL "  Materials" ) )
		{
			UI::SearchField( "##matfilter", materialFilter, sizeof( materialFilter ), "Find a material", 260.0f * UI::Scale() );
			ImGui::SameLine();
			ImGui::AlignTextToFramePadding();
			ImGui::TextDisabled( ICON_PAINT "  %s", ShortMaterialName( currentMaterial ).c_str() );
			UI::Tip( va( "Painting with %s. Clicking a material here makes it the paint material, and puts it on anything selected.", currentMaterial.c_str() ) );

			ImGui::SameLine();
			if( ImGui::SmallButton( ICON_PLUS "  New material" ) )
			{
				RequestNewMaterial();
			}
			UI::Tip( "Make a new material. You can also drop pictures on the editor: they become a material." );

			ImGui::BeginChild( "materials" );
			const float tile = 72.0f * UI::Scale();
			const int perRow = Max( 1, ( int )( ImGui::GetContentRegionAvail().x / ( tile + ImGui::GetStyle().ItemSpacing.x ) ) );
			int shown = 0;
			const int count = declManager->GetNumDecls( DECL_MATERIAL );
			for( int i = 0; i < count; i++ )
			{
				const idDecl* decl = declManager->DeclByIndex( DECL_MATERIAL, i, false );
				if( decl == NULL || !MaterialListed( decl->GetName() ) )
				{
					continue;
				}
				if( materialFilter[0] != '\0' && idStr::FindText( decl->GetName(), materialFilter, false ) < 0 )
				{
					continue;
				}
				if( shown++ % perRow != 0 )
				{
					ImGui::SameLine();
				}
				ImGui::PushID( i );
				const bool clicked = DrawMaterialThumb( decl->GetName(), tile, currentMaterial.Icmp( decl->GetName() ) == 0 );
				UI::Tip( va( "%s\nClick: paint with it (and put it on anything selected). Double-click: open it in the Material panel.", decl->GetName() ) );
				if( clicked && ImGui::IsMouseDoubleClicked( ImGuiMouseButton_Left ) )
				{
					OpenMaterialPanel( decl->GetName() );
				}
				ImGui::PopID();
				if( clicked )
				{
					// new brushes use it from now on; selected ones get it straight away
					currentMaterial = decl->GetName();
					if( !document.selection.IsEmpty() )
					{
						document.SetMaterial( decl->GetName() );
						idStr::Copynz( brushMaterialBuffer, decl->GetName(), sizeof( brushMaterialBuffer ) );
					}
					else
					{
						Status( va( "Painting with %s.", ShortMaterialName( decl->GetName() ).c_str() ) );
					}
				}
			}
			ImGui::EndChild();
			ImGui::EndTabItem();
		}

		if( ImGui::BeginTabItem( ICON_MODE_KITS "  Place" ) )
		{
			const bool canPlace = document.IsOpen();
			Hint( "Click to add one in the middle of the view, or drag it into the view." );
			ImGui::Spacing();

			const float tile = UI::TileSize();
			UI::SectionLabel( "Shapes" );
			static const char* shapeIcons[SHAPE_COUNT] = { ICON_SHAPE_BOX, ICON_SHAPE_ROOM, ICON_SHAPE_RAMP, ICON_SHAPE_CYLINDER, ICON_SHAPE_CONE, ICON_SHAPE_STAIRS, ICON_SHAPE_ARCH, ICON_PATCH, ICON_PATCH, ICON_PATCH, ICON_PATCH };
			for( int i = 0; i < SHAPE_COUNT; i++ )
			{
				if( i == SHAPE_FIRST_CURVE )
				{
					ImGui::Spacing();
					UI::SectionLabel( "Curves" );
				}
				TileFlow( ShapeIsCurve( i ) ? i - SHAPE_FIRST_CURVE : i, tile );
				if( UI::ToolTile( ShapeName( ( shapeType_t )i ), shapeIcons[i], ShapeName( ( shapeType_t )i ), false, draggingShape < 0 ? ShapeHelp( ( shapeType_t )i ) : NULL, canPlace, tile ) )
				{
					PlaceShape( ( shapeType_t )i );
				}
				DragOut( i, NULL );
			}

			if( ImGui::TreeNode( "Shape settings" ) )
			{
				UI::FieldLabel( "Sides", 120.0f * UI::Scale() );
				ImGui::SliderInt( "##sides", &shapeSettings.sides, 3, 32 );
				UI::Tip( "Cylinders and cones" );
				UI::FieldLabel( "Steps", 120.0f * UI::Scale() );
				ImGui::SliderInt( "##steps", &shapeSettings.steps, 2, 32 );
				UI::Tip( "Stairs" );
				UI::FieldLabel( "Segments", 120.0f * UI::Scale() );
				ImGui::SliderInt( "##segments", &shapeSettings.segments, 2, 24 );
				UI::Tip( "Arches" );
				UI::FieldLabel( "Thickness", 120.0f * UI::Scale() );
				ImGui::DragFloat( "##thickness", &shapeSettings.thickness, 1.0f, 1.0f, 256.0f, "%.0f" );
				UI::Tip( "Arches and rooms" );
				ImGui::TreePop();
			}

			ImGui::Spacing();
			UI::SectionLabel( "Things" );
			UI::SearchField( "##entfilter", entityFilter, sizeof( entityFilter ), "Find a type" );
			ImGui::BeginChild( "entities" );
			// a game has hundreds of types (DOOM 3 about 1,800): grouped by kind, as id's editor did,
			// unless a search is typed
			const idList<ThingGroup>& groups = ThingGroups();
			for( int g = 0; g < groups.Num(); g++ )
			{
				const ThingGroup& group = groups[g];
				const bool searching = entityFilter[0] != '\0';
				if( !searching && !ImGui::TreeNodeEx( group.prefix.c_str(), ImGuiTreeNodeFlags_SpanAvailWidth, "%s  (%d)", group.label.c_str(), group.defs.Num() ) )
				{
					continue;
				}
				int shown = 0;
				for( int j = 0; j < group.defs.Num(); j++ )
				{
					const idDeclEntityDef* def = static_cast<const idDeclEntityDef*>( declManager->DeclByIndex( DECL_ENTITYDEF, group.defs[j], false ) );
					if( def == NULL )
					{
						continue;
					}
					if( searching && idStr::FindText( def->GetName(), entityFilter, false ) < 0 && idStr::FindText( ThingLabel( def ), entityFilter, false ) < 0 )
					{
						continue;
					}
					TileFlow( shown++, tile );
					if( UI::ToolTile( def->GetName(), ThingIcon( def ), ThingLabel( def ), false, va( "%s\n%s", def->GetName(), def->dict.GetString( "editor_usage" ) ), canPlace, tile ) )
					{
						PlaceThing( def->GetName() );
					}
					DragOut( -1, def->GetName() );
				}
				if( !searching )
				{
					ImGui::TreePop();
				}
			}
			ImGui::EndChild();
			ImGui::EndTabItem();
		}
		if( ImGui::BeginTabItem( ICON_SHAPE_BOX "  Models" ) )
		{
			DrawContentModels();
			ImGui::EndTabItem();
		}

		const ImGuiTabItemFlags pdaTab = openPdaTab ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None;
		openPdaTab = false;
		if( ImGui::BeginTabItem( ICON_BOOK "  PDAs", NULL, pdaTab ) )
		{
			const idStr place = Pdas::Draw();
			if( place.Length() > 0 && document.IsOpen() )
			{
				PlacePda( place );
			}
			ImGui::EndTabItem();
		}

		ImGui::EndTabBar();
	}

	ImGui::End();
}


// the areas and portals the last build made (maps/<level>.proc: interAreaPortals)
static void LoadPortals( const char* mapName )
{
	view.portals.Clear();
	view.numAreas = 0;
	char* text = NULL;
	if( fileSystem->ReadFile( va( "maps/%s.proc", mapName ), ( void** )&text ) <= 0 || text == NULL )
	{
		return;
	}
	// a level with no portals is one area, and its .proc has no portal block
	view.numAreas = 1;
	idLexer src( text, idStr::Length( text ), "proc", LEXFL_NOERRORS | LEXFL_NOSTRINGCONCAT );
	idToken token;
	while( src.ReadToken( &token ) )
	{
		if( token != "interAreaPortals" )
		{
			continue;
		}
		src.ExpectTokenString( "{" );
		view.numAreas = src.ParseInt();
		const int count = src.ParseInt();
		for( int i = 0; i < count && !src.EndOfFile(); i++ )
		{
			View::portal_t& portal = view.portals.Alloc();
			const int numPoints = src.ParseInt();
			portal.areas[0] = src.ParseInt();
			portal.areas[1] = src.ParseInt();
			for( int j = 0; j < numPoints; j++ )
			{
				idVec3 p;
				src.Parse1DMatrix( 3, p.ToFloatPtr() );
				portal.points.Append( p );
			}
		}
		break;
	}
	fileSystem->FreeFile( text );
}

// load the leak line dmap wrote (maps/<level>.lin) and look along it
static void ShowLeak()
{
	view.leakPath.Clear();
	char* text = NULL;
	if( fileSystem->ReadFile( va( "maps/%s.lin", buildResultMap.c_str() ), ( void** )&text ) <= 0 || text == NULL )
	{
		Status( "The leak's line wasn't found; build again to make it" );
		return;
	}
	idLexer src( text, idStr::Length( text ), "leak", LEXFL_NOERRORS | LEXFL_ALLOWMULTICHARLITERALS );
	idVec3 point;
	while( true )
	{
		point.x = src.ParseFloat();
		point.y = src.ParseFloat();
		point.z = src.ParseFloat();
		if( src.EndOfFile() && point == vec3_origin )
		{
			break;
		}
		view.leakPath.Insert( point, 0 );		// the file runs from the void inwards; keep it inside out
		if( src.EndOfFile() )
		{
			break;
		}
	}
	fileSystem->FreeFile( text );
	if( view.leakPath.Num() < 2 )
	{
		view.leakPath.Clear();
		return;
	}
	idBounds bounds;
	bounds.Clear();
	for( int i = 0; i < view.leakPath.Num(); i++ )
	{
		bounds.AddPoint( view.leakPath[i] );
	}
	view.camera.Focus( bounds );
	Status( "The red line runs from inside the level out through the gap" );
}

static void DrawBuildLog()
{
	if( !showBuildLog )
	{
		return;
	}
	ImGui::SetNextWindowSize( ImVec2( 640.0f * UI::Scale(), 420.0f * UI::Scale() ), ImGuiCond_FirstUseEver );
	if( ImGui::Begin( va( "Build log: %s###buildlog", buildMap.c_str() ), &showBuildLog ) )
	{
		if( ImGui::SmallButton( "Copy" ) )
		{
			ImGui::SetClipboardText( buildLog.c_str() );
		}
		ImGui::Separator();
		ImGui::BeginChild( "log", ImVec2( 0, 0 ), false, ImGuiWindowFlags_HorizontalScrollbar );
		ImGui::PushFont( UI::Font( UI::FONT_SMALL ) );
		ImGui::TextUnformatted( buildLog.c_str(), buildLog.c_str() + buildLog.Length() );
		ImGui::PopFont();
		if( BuildRunning() && ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 20.0f )
		{
			ImGui::SetScrollHereY( 1.0f );
		}
		ImGui::EndChild();
	}
	ImGui::End();
}

static bool showWelcome = false;
static bool welcomeChecked = false;

// the size of the editor's text and controls, as menu items
static void DrawTextSizes()
{
	static const int sizes[] = { 85, 100, 115, 130, 150, 175, 200 };
	for( int i = 0; i < ( int )( sizeof( sizes ) / sizeof( sizes[0] ) ); i++ )
	{
		if( ImGui::MenuItem( va( "%d%%%s", sizes[i], sizes[i] == 100 ? "  (as it comes)" : "" ), NULL, idMath::Ftoi( editor_uiScale.GetFloat() * 100.0f + 0.5f ) == sizes[i] ) )
		{
			editor_uiScale.SetFloat( sizes[i] / 100.0f );
		}
	}
}

// a short first lesson, shown the first time and from Help > Getting started
static void DrawWelcome()
{
	if( !welcomeChecked )
	{
		welcomeChecked = true;
		showWelcome = editor_showWelcome.GetBool();
	}
	if( !showWelcome )
	{
		return;
	}

	ImGui::SetNextWindowSize( ImVec2( 560.0f * UI::Scale(), 0 ), ImGuiCond_Appearing );
	ImGui::SetNextWindowPos( ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2( 0.5f, 0.5f ) );
	ImGui::PushStyleVar( ImGuiStyleVar_WindowPadding, ImVec2( 20.0f * UI::Scale(), 18.0f * UI::Scale() ) );
	const bool open = ImGui::Begin( "Getting started", &showWelcome, ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar );
	ImGui::PopStyleVar();
	if( open )
	{
		ImGui::PushFont( UI::Font( UI::FONT_TITLE ) );
		UI::Emblem( ImGui::GetFontSize() );
		ImGui::SameLine( 0.0f, 10.0f * UI::Scale() );
		ImGui::TextUnformatted( "Welcome to Daedalus" );
		ImGui::PopFont();
		Hint( "A level in five steps. The lesson walks you through them in the Help panel and ticks each off as you do it." );
		ImGui::Spacing();

		struct step_t
		{
			const char* icon;
			const char* title;
			const char* text;
		};
		static const step_t steps[] =
		{
			{ ICON_EYE,			"Look around",		"Hold the right mouse button and move the mouse to look; while holding it, WASD flies and Q/E go down and up. Middle button pans, Alt + left button orbits, the wheel moves forward and back." },
			{ ICON_MODE_BUILD,	"Build rooms",		"The dock at the bottom has the tools. In Build, pick Draw (B) and drag a footprint on the floor, let go, move the mouse for height, click. Or drag a shape from the dock into the view. T flips to a top-down plan." },
			{ ICON_ROTATE,		"Shape them",		"Click to select. Move (W), Turn (E) and Resize (R) put handles on it; the bar above the dock turns by 90, carves doorways and more. Hold Space for a wheel of every tool." },
			{ ICON_PAINT,		"Paint and light",	"The Paint tab (2) paints surfaces by clicking them. The Light tab (4) adds lights; the Logic tab (3) makes doors and the player start." },
			{ ICON_PLAY,		"Play",				"Press Play at the top (F5), or use its arrow to start where the camera is. Esc pauses: edit anything, and the game changes with it. F5 carries on, F10 stops." },
		};
		for( int i = 0; i < ( int )( sizeof( steps ) / sizeof( steps[0] ) ); i++ )
		{
			if( UI::BeginCard( va( "step%d", i ), steps[i].icon, va( "%d.  %s", i + 1, steps[i].title ) ) )
			{
				ImGui::TextUnformatted( steps[i].text );
			}
			UI::EndCard();
		}

		ImGui::Spacing();
		ImGui::TextColored( UI::Muted(), "Own DOOM 3, Quake 4 or Prey? Daedalus can open them from where they're installed." );
		ImGui::SameLine();
		if( ImGui::SmallButton( "Your games" ) )
		{
			showWelcome = false;
			OpenGames();
		}
		ImGui::Spacing();
		bool again = editor_showWelcome.GetBool();
		if( ImGui::Checkbox( "Show this when the editor opens", &again ) )
		{
			editor_showWelcome.SetBool( again );
		}
		ImGui::SetNextItemWidth( 130.0f * UI::Scale() );
		if( ImGui::BeginCombo( "##textsize", va( "Text size %.0f%%", editor_uiScale.GetFloat() * 100.0f ) ) )
		{
			DrawTextSizes();
			ImGui::EndCombo();
		}
		UI::Tip( "How large the editor's words and buttons are. View > Text size changes it later" );
		const float buttonWidth = 120.0f * UI::Scale();
		ImGui::SameLine( ImGui::GetWindowContentRegionMax().x - buttonWidth * 1.3f - 70.0f * UI::Scale() );
		if( ImGui::Button( "Close" ) )
		{
			showWelcome = false;
		}
		ImGui::SameLine();
		if( UI::ColorButton( "Start the lesson", UI::Accent(), ImVec2( buttonWidth * 1.3f, 0 ) ) )
		{
			showWelcome = false;
			Help::Open( "lessons/getting-started" );
		}
		UI::Tip( "Opens the Getting started lesson in the Help panel: it ticks off each step as you do it" );
	}
	ImGui::End();
}

/*
===============================================================================

	Your games

	The id Tech 4 games installed on this computer (framework/GameLibrary).
	Daedalus reads them where they are; it never copies or shares their files.

===============================================================================
*/

static char gamesFolderInput[1024] = "";

static void OpenGames()
{
	showGames = true;
	gamesFocus = true;
}

static void AddGamesFolder( const char* folder )
{
	if( folder == NULL || folder[0] == 0 )
	{
		return;
	}
	const int found = GameLibrary::AddFolder( folder );
	if( found == 0 )
	{
		Status( va( "No id Tech 4 games in %s. Pick the folder the game is installed in, or a folder of games.", folder ) );
		return;
	}
	Status( va( "Found %d game%s in %s.", found, found == 1 ? "" : "s", folder ) );
	OpenGames();
}

static ImVec4 SupportColor( gameSupport_t support )
{
	switch( support )
	{
		case SUPPORT_PLAY_EDIT:
			return UI::Good();
		case SUPPORT_EDIT_PORT:
			return UI::Warn();
		default:
			return UI::Muted();
	}
}

static void DrawGames()
{
	if( !showGames )
	{
		return;
	}
	ImGui::SetNextWindowSize( ImVec2( 560.0f * UI::Scale(), 600.0f * UI::Scale() ), ImGuiCond_FirstUseEver );
	ImGui::SetNextWindowPos( ImGui::GetMainViewport()->GetCenter(), ImGuiCond_FirstUseEver, ImVec2( 0.5f, 0.5f ) );
	if( gamesFocus )
	{
		gamesFocus = false;
		ImGui::SetNextWindowFocus();
	}
	if( !ImGui::Begin( WINDOW_GAMES, &showGames, ImGuiWindowFlags_NoDocking ) )
	{
		ImGui::End();
		return;
	}

	UI::Hint( "id Tech 4 games on this computer. Daedalus reads them where they're installed and never copies or shares their files. Open one to look through its levels and things; what you save goes in a mod folder of your own." );
	ImGui::Spacing();

	// adding a folder: the system's picker, or typed
	if( UI::ColorButton( ICON_PLUS "  Add a folder", UI::Accent() ) )
	{
		char picked[1024];
		if( Sys_OpenFolderDialog( "Pick a game's folder, or a folder of games", picked, sizeof( picked ) ) )
		{
			AddGamesFolder( picked );
		}
	}
	UI::Tip( "A game's own folder (the one with base or q4base in it), or a folder that holds several games. You can also drop a folder on the window." );
	ImGui::SameLine();
	if( ImGui::Button( ICON_TURN_RIGHT "  Search again" ) )
	{
		GameLibrary::Refresh();
	}
	UI::Tip( "Looks again in your folders, Steam and GOG" );
	ImGui::SameLine();
	bool stores = cvarSystem->GetCVarBool( "games_searchStores" );
	if( ImGui::Checkbox( "Look in Steam and GOG", &stores ) )
	{
		cvarSystem->SetCVarBool( "games_searchStores", stores );
		GameLibrary::Refresh();
	}
	ImGui::SameLine();
	UI::HelpButton( "panels/games", "About Your games" );

	ImGui::SetNextItemWidth( -90.0f * UI::Scale() );
	const bool enter = ImGui::InputTextWithHint( "##gamefolder", "Or type a folder, e.g. C:/Games/Doom 3", gamesFolderInput, sizeof( gamesFolderInput ), ImGuiInputTextFlags_EnterReturnsTrue );
	ImGui::SameLine();
	if( ( ImGui::Button( "Add", ImVec2( -1, 0 ) ) || enter ) && gamesFolderInput[0] )
	{
		AddGamesFolder( gamesFolderInput );
		gamesFolderInput[0] = 0;
	}

	ImGui::Spacing();
	const idList<installedGame_t>& games = GameLibrary::Games();
	if( games.Num() == 0 )
	{
		UI::SectionLabel( "No games found yet" );
		ImGui::TextWrapped( "Add the folder you installed a game to. Daedalus knows DOOM 3 BFG Edition, DOOM 3 and Resurrection of Evil, Quake 4, Prey (2006) and Wolfenstein (2009)." );
	}
	else
	{
		UI::SectionLabel( va( "%d game%s", games.Num(), games.Num() == 1 ? "" : "s" ) );
	}
	for( int i = 0; i < games.Num(); i++ )
	{
		const installedGame_t& game = games[i];
		const gameSupport_t support = GameLibrary::Support( game.kind );
		if( UI::BeginCard( va( "game%d", i ), ICON_PLAY, GameLibrary::Name( game.kind ) ) )
		{
			ImGui::TextColored( SupportColor( support ), "%s", GameLibrary::SupportLabel( support ) );
			ImGui::TextWrapped( "%s", GameLibrary::SupportText( game.kind ) );
			if( GameLibrary::CanOpen( game.kind ) )
			{
				const idStr project = GameLibrary::ModProjectName( game );
				const bool isOpen = idStr::Icmp( cvarSystem->GetCVarString( "fs_game" ), project ) == 0;
				ImGui::BeginDisabled( isOpen );
				if( UI::ColorButton( isOpen ? ICON_OK "  Open now" : ICON_OPEN "  Open in Daedalus", UI::Accent() ) )
				{
					idStr made, error;
					if( GameLibrary::MakeModProject( game, made, error ) )
					{
						SwitchProject( made );
					}
					else
					{
						Status( error );
					}
				}
				ImGui::EndDisabled();
				UI::Tip( va( "Restarts Daedalus into the project %s: the game's levels, models and materials show in Content, read from where it's installed. Whatever you save goes in that project's own folder, as your mod.", project.c_str() ) );
				ImGui::SameLine();
				if( UI::ColorButton( ICON_PLAY "  Play", UI::Good() ) )
				{
					idStr made, error;
					if( GameLibrary::MakeModProject( game, made, error ) )
					{
						PlayGame( made, GameLibrary::FirstLevel( game.kind ) );
					}
					else
					{
						Status( error );
					}
				}
				UI::Tip( "Restarts Daedalus as the game, without the editor, from the start of the game. Your mod's changes are in it." );
			}
			else
			{
				ImGui::TextColored( UI::Muted(), "Opening it in Daedalus comes in a later step." );
			}
			if( UI::IconButton( va( "showgame%d", i ), ICON_OPEN, "Show the folder" ) )
			{
				Sys_OpenFolder( game.data.c_str() );
			}
			ImGui::SameLine();
			ImGui::PushStyleColor( ImGuiCol_Text, UI::Muted() );
			ImGui::TextWrapped( "%s  (found in %s)", game.data.c_str(), game.foundBy.c_str() );
			ImGui::PopStyleColor();
		}
		UI::EndCard();
	}

	const idStrList& folders = GameLibrary::Folders();
	if( folders.Num() > 0 )
	{
		ImGui::Spacing();
		UI::SectionLabel( "Your folders" );
		for( int i = 0; i < folders.Num(); i++ )
		{
			if( UI::IconButton( va( "forget%d", i ), ICON_CLOSE, "Stop looking here. The games stay where they are." ) )
			{
				GameLibrary::RemoveFolder( folders[i] );
				break;
			}
			ImGui::SameLine();
			ImGui::TextUnformatted( folders[i].c_str() );
		}
	}
	ImGui::End();
}

static void EditorGames_f( const idCmdArgs& args )
{
	OpenGames();
	common->Printf( "Your games: %d\n", GameLibrary::Games().Num() );
}

static void EditorDepth_f( const idCmdArgs& args )
{
	if( args.Argc() > 1 )
	{
		const char* a = args.Argv( 1 );
		int d = atoi( a );
		for( int i = 0; i < 3; i++ )
		{
			if( idStr::Icmp( a, UI::DepthName( i ) ) == 0 )
			{
				d = i;
			}
		}
		UI::SetDepth( d );
	}
	common->Printf( "Depth: %s\n", UI::DepthName( UI::Depth() ) );
}

static void EditorAreas_f( const idCmdArgs& args )
{
	if( document.IsOpen() )
	{
		LoadPortals( document.Name() );
	}
	view.showAreas = true;
	common->Printf( "Areas: %d, portals: %d\n", view.numAreas, view.portals.Num() );
}

static void EditorMakePortal_f( const idCmdArgs& args )
{
	MakePortal();
}

static void EditorBakeDone_f( const idCmdArgs& args )
{
	Status( "Lighting baked and saved with the level. Play to see light bounce into the corners." );
	common->Printf( "Editor: lighting baked\n" );
}

static void EditorBake_f( const idCmdArgs& args )
{
	BakeLighting();
}

static void RegisterGameCommands()
{
	cmdSystem->AddCommand( "editorBakeDone", EditorBakeDone_f, CMD_FL_TOOL, "(after a bake) says the lighting was baked" );
	cmdSystem->AddCommand( "editorBake", EditorBake_f, CMD_FL_TOOL, "bakes the open level's lighting: plays it, bakes the light grid and reflection probes, stops" );
	cmdSystem->AddCommand( "editorAreas", EditorAreas_f, CMD_FL_TOOL, "shows the last build's areas and portals, and prints how many" );
	cmdSystem->AddCommand( "editorMakePortal", EditorMakePortal_f, CMD_FL_TOOL, "turns the selected brushes into a portal" );
	cmdSystem->AddCommand( "editorDepth", EditorDepth_f, CMD_FL_TOOL, "shows or sets how much the editor shows: Create, Understand or Control" );
	cmdSystem->AddCommand( "editorGames", EditorGames_f, CMD_FL_TOOL, "opens Your games: the id Tech 4 games on this computer" );
}

static void DrawAbout()
{
	if( !showAbout )
	{
		return;
	}

	ImGui::SetNextWindowSize( ImVec2( 460, 0 ), ImGuiCond_Appearing );
	if( ImGui::Begin( "About Daedalus", &showAbout, ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoCollapse ) )
	{
		UI::Emblem( 40.0f * UI::Scale() );
		ImGui::SameLine( 0.0f, 12.0f * UI::Scale() );
		ImGui::BeginGroup();
		ImGui::PushFont( UI::Font( UI::FONT_TITLE ) );
		ImGui::TextUnformatted( "Daedalus" );
		ImGui::PopFont();
		ImGui::TextDisabled( "%s", ENGINE_VERSION );
		ImGui::EndGroup();
		ImGui::Spacing();
		ImGui::TextDisabled( "Based on %s and the Doom 3 BFG Edition GPL source.", UPSTREAM_VERSION );
		ImGui::Spacing();
		ImGui::TextWrapped( "Licensed under the GNU GPL v3 with id Software's additional terms." );
		ImGui::TextWrapped( "Material path: %s", r_materialPath.GetString() );
		ImGui::Separator();
		ImGui::TextColored( UI::Accent(), ICON_HELP );
		ImGui::SameLine();
		ImGui::TextUnformatted( "F1 opens Help: a page for every part of the editor, and lessons that tick off as you go." );
		ImGui::Spacing();
		ImGui::Text( "Moving around" );
		Hint( "Hold the right mouse button to look around; WASD moves, Q and E go down and up, Shift is faster, and the wheel changes speed. Hold the middle button to pan, Alt + left button to orbit, and roll the wheel to move forward and back. T switches to the top view." );
		ImGui::Text( "Playing" );
		Hint( "F5 plays from the player start (or, with the arrow on Play, from where the camera is; Shift flips it once). Esc pauses and brings the editor back with the game still loaded: what you change goes into the game, and brush changes rebuild when you carry on. F5 carries on, F10 stops." );
		ImGui::Text( "Pieces" );
		Hint( "Select things and press Make piece (in the Kits tab, or the bar above the dock) to save them as a piece; place copies from Kits. A click selects a whole copy. Double-click picks one part: change it and only that copy changes (the Inspector marks it, with Revert and Apply to all copies). Edit piece changes the piece where a copy sits, with the rest of the level as ghosts; then save it to every copy, or to this copy only. Undo also undoes changes to pieces. Pieces can hold pieces." );
		ImGui::Text( "Building" );
		Hint( "The game doesn't read the level you edit directly: building turns it into what the game loads (it also checks it for leaks). Play builds when it needs to, in the background, with the progress left of Play; Ctrl+B builds without playing. Problems shows what the build said." );
		ImGui::Text( "Panels" );
		Hint( "Drag a panel's tab to move it: onto another panel to stack them, to a side to split, or out of the window onto another monitor. View > Reset layout puts everything back." );
		ImGui::Text( "Editing" );
		Hint( "Click to select, Ctrl+click to add or remove, Shift+click to pick faces. W, E and R move, turn and resize; B draws brushes, C cuts them, V drags their corners, P paints and I picks a material up. Hold Space for the tool wheel. 1 to 5 switch the dock's tabs (Build, Paint, Logic, Light, Kits). [ and ] change the grid. Carve cuts doorways and windows out of walls. Ctrl+Z undo, Ctrl+Y redo, Ctrl+D duplicate, Delete removes, F frames the selection, Ctrl+S saves, Ctrl+B builds." );
	}
	ImGui::End();
}

/*
===============================================================================

	Viewport: picking, the move handle and shortcuts

===============================================================================
*/

static void EndGizmoDrag()
{
	if( !gizmoDragging )
	{
		return;
	}
	gizmoDragging = false;
	document.EndTransform();
	if( document.IsChangeOpen() )
	{
		const idMat4 moved = gizmoMatrix.Transpose() * gizmoStart.Transpose().Inverse();
		if( moved.Compare( mat4_identity, 0.0001f ) )
		{
			document.CancelChange();	// grabbed but never moved
		}
		else
		{
			document.EndChange();
		}
	}
}

// the view's matrices for the gizmos. The viewDef starts cleared: the projection reads its viewport,
// and whatever was left on the stack there made ImGuizmo's matrices garbage on some frames, so the
// arrows and handles flickered or vanished
static void GizmoViewDef( viewDef_t& viewDef )
{
	memset( &viewDef, 0, sizeof( viewDef ) );
	view.BuildRenderView( viewDef.renderView );
	const ImVec2 size = ImGui::GetIO().DisplaySize;
	viewDef.viewport.x1 = 0;
	viewDef.viewport.y1 = 0;
	viewDef.viewport.x2 = ( short )Max( 1.0f, size.x ) - 1;
	viewDef.viewport.y2 = ( short )Max( 1.0f, size.y ) - 1;
	viewDef.scissor = viewDef.viewport;
	R_SetupViewMatrix( &viewDef );
	R_SetupProjectionMatrix( &viewDef, false );
}

static void DrawGizmo()
{
	idBounds bounds;
	if( !document.CanTransformSelection() || !document.SelectionBounds( bounds ) )
	{
		EndGizmoDrag();
		return;
	}

	viewDef_t viewDef;
	GizmoViewDef( viewDef );

	const ImVec2 size = ImGui::GetIO().DisplaySize;
	ImGuizmo::SetOrthographic( false );
	ImGuizmo::SetDrawlist( ImGui::GetBackgroundDrawList() );
	ImGuizmo::SetRect( 0, 0, size.x, size.y );
	ImGuizmo::SetID( 1 );

	// the handle sits in the middle of the selection, or on a lone point entity's origin
	idVec3 pivot = bounds.GetCenter();
	const Selection primary = document.selection.Primary();
	if( document.selection.Num() == 1 && primary.primitive < 0 && document.SelectedEntity()->GetNumPrimitives() == 0 )
	{
		pivot = document.SelectedEntity()->epairs.GetVector( "origin" );
	}

	if( !gizmoDragging )
	{
		// ImGuizmo wants OpenGL's column-major layout, which is idMat4 transposed
		gizmoMatrix = idMat4( mat3_identity, pivot ).Transpose();
	}

	const bool snapping = editor_snap.GetBool();
	const float grid = GridSize();
	float snap[3] = { grid, grid, grid };
	ImGuizmo::OPERATION operation = ImGuizmo::TRANSLATE;
	const char* label = "Move";
	float localBounds[6];
	float boundsSnap[3] = { grid, grid, grid };
	bool useBounds = false;

	if( gizmoMode == GIZMO_ROTATE )
	{
		operation = ImGuizmo::ROTATE;
		label = "Turn";
		snap[0] = snap[1] = snap[2] = 15.0f;
	}
	else if( gizmoMode == GIZMO_RESIZE )
	{
		operation = ImGuizmo::BOUNDS;
		label = "Resize";
		useBounds = true;
		const idVec3 start = gizmoDragging ? gizmoStart.Transpose().GetTranslation() : pivot;
		static idBounds dragBounds;
		if( !gizmoDragging )
		{
			dragBounds = bounds;
		}
		for( int i = 0; i < 3; i++ )
		{
			localBounds[i] = dragBounds[0][i] - start[i];
			localBounds[i + 3] = dragBounds[1][i] - start[i];
		}
	}

	ImGuizmo::Manipulate( viewDef.worldSpace.modelViewMatrix, viewDef.unjitteredProjectionMatrix, operation, ImGuizmo::WORLD, gizmoMatrix.ToFloatPtr(), NULL,
						  snapping ? snap : NULL, useBounds ? localBounds : NULL, ( useBounds && snapping ) ? boundsSnap : NULL );

	if( ImGuizmo::IsUsing() )
	{
		if( !gizmoDragging )
		{
			gizmoDragging = true;
			gizmoStart = idMat4( mat3_identity, pivot ).Transpose();
			document.BeginChange( label );
			document.BeginTransform();
		}

		// the whole change since the drag began: start -> now
		const idMat4 total = gizmoMatrix.Transpose() * gizmoStart.Transpose().Inverse();
		idMat3 linear;
		for( int r = 0; r < 3; r++ )
		{
			linear[r].Set( total[r][0], total[r][1], total[r][2] );
		}
		const idVec3 translation( total[0][3], total[1][3], total[2][3] );
		document.UpdateTransform( linear, translation );
	}
	else
	{
		EndGizmoDrag();
	}
}

/*
===============================================================================

	Clip tool: click two or three points on surfaces; the plane through them
	cuts the selected brushes. With two points the cut stands straight up from
	the surface you clicked first.

===============================================================================
*/

static bool ClipPlane( idPlane& plane )
{
	idVec3 normal;
	if( clipPoints.Num() == 2 )
	{
		normal = ( clipPoints[1] - clipPoints[0] ).Cross( clipFirstNormal );
	}
	else if( clipPoints.Num() == 3 )
	{
		normal = ( clipPoints[1] - clipPoints[0] ).Cross( clipPoints[2] - clipPoints[0] );
	}
	else
	{
		return false;
	}
	if( normal.Normalize() < 1e-4f )
	{
		return false;
	}
	plane.SetNormal( normal );
	plane[3] = -( normal * clipPoints[0] );
	return true;
}

static void DrawScreenLine( const idVec3& a, const idVec3& b, ImU32 color, float thickness )
{
	idVec2 sa, sb;
	if( view.WorldToScreen( a, sa ) && view.WorldToScreen( b, sb ) )
	{
		ImGui::GetBackgroundDrawList()->AddLine( ImVec2( sa.x, sa.y ), ImVec2( sb.x, sb.y ), color, thickness );
	}
}

static void DrawScreenBrush( const idMapBrush* brush, ImU32 color, float thickness )
{
	for( int s = 0; s < brush->GetNumSides(); s++ )
	{
		idWinding w;
		if( BrushSideWinding( brush, s, w ) )
		{
			for( int j = 0; j < w.GetNumPoints(); j++ )
			{
				DrawScreenLine( w[j].ToVec3(), w[( j + 1 ) % w.GetNumPoints()].ToVec3(), color, thickness );
			}
		}
	}
}

static void ApplyClip()
{
	idPlane plane;
	if( !ClipPlane( plane ) )
	{
		Status( "Click two or three points on surfaces to set where to cut." );
		return;
	}
	const int made = document.ClipSelection( plane, clipKeep );
	Status( made > 0 ? va( "Cut into %d pieces.", made ) : "The cut doesn't cross any selected brush." );
	clipPoints.Clear();
}

static void DrawClipTool()
{
	const ImU32 keepColor = IM_COL32( 255, 200, 40, 255 );
	const ImU32 dropColor = IM_COL32( 255, 70, 60, 200 );
	ImDrawList* draw = ImGui::GetBackgroundDrawList();

	idPlane plane;
	if( ClipPlane( plane ) )
	{
		idList<Selection> brushes;
		document.SelectedBrushes( brushes );
		for( int i = 0; i < brushes.Num(); i++ )
		{
			const idMapBrush* brush = static_cast<const idMapBrush*>( document.Map()->GetEntity( brushes[i].entity )->GetPrimitive( brushes[i].primitive ) );
			idMapBrush* front = NULL;
			idMapBrush* back = NULL;
			SplitBrush( brush, plane, NULL, &front, &back );
			if( back != NULL )
			{
				DrawScreenBrush( back, clipKeep == 2 ? dropColor : keepColor, 2.0f );
			}
			if( front != NULL )
			{
				DrawScreenBrush( front, clipKeep == 1 ? dropColor : IM_COL32( 80, 200, 255, 255 ), 2.0f );
			}
			delete front;
			delete back;
		}
	}

	for( int i = 0; i < clipPoints.Num(); i++ )
	{
		idVec2 sp;
		if( view.WorldToScreen( clipPoints[i], sp ) )
		{
			draw->AddCircleFilled( ImVec2( sp.x, sp.y ), 6.0f, IM_COL32( 255, 255, 255, 255 ) );
			draw->AddText( ImVec2( sp.x + 8.0f, sp.y - 8.0f ), IM_COL32( 255, 255, 255, 255 ), va( "%d", i + 1 ) );
		}
	}
}

static void ClipToolClick( float x, float y )
{
	idVec3 point, normal;
	if( !view.Trace( document, x, y, point, normal ) )
	{
		return;
	}
	if( clipPoints.Num() >= 3 )
	{
		clipPoints.Clear();
	}
	if( clipPoints.Num() == 0 )
	{
		clipFirstNormal = normal;
	}
	clipPoints.Append( editor_snap.GetBool() ? SnapToGrid( point ) : point );
}

/*
===============================================================================

	Corner tool: the corners of the selected brushes as dots; click (Ctrl+click
	for more) and drag the arrows. The brush is rebuilt around its corners, so
	it always stays convex.

===============================================================================
*/

static void EndCornerDrag( bool keep )
{
	if( !cornerDragging )
	{
		return;
	}
	cornerDragging = false;

	const idVec3 delta = cornerMatrix.Transpose().GetTranslation() - cornerStart.Transpose().GetTranslation();
	if( keep && delta.LengthSqr() > 0.0001f )
	{
		for( int i = 0; i < cornerSelection.Num(); i++ )
		{
			cornerSelection[i].position += delta;
		}
		document.EndChange();
	}
	else if( document.IsChangeOpen() )
	{
		document.CancelChange();
	}

	for( int i = 0; i < cornerStartBrushes.Num(); i++ )
	{
		delete cornerStartBrushes[i].prim;
	}
	cornerStartBrushes.Clear();
}

// the points the corner tool offers: a brush's corners, or a curve's control points
// (points in the same place count once, so a pipe's seam moves as one)
static void ShapePoints( const idMapPrimitive* prim, idList<idVec3>& points )
{
	points.Clear();
	if( prim->GetType() == idMapPrimitive::TYPE_BRUSH )
	{
		BrushVertices( static_cast<const idMapBrush*>( prim ), points );
		return;
	}
	if( prim->GetType() == idMapPrimitive::TYPE_PATCH )
	{
		const idMapPatch* patch = static_cast<const idMapPatch*>( prim );
		for( int i = 0; i < patch->GetWidth() * patch->GetHeight(); i++ )
		{
			const idVec3& xyz = ( *patch )[i].xyz;
			bool have = false;
			for( int k = 0; k < points.Num() && !have; k++ )
			{
				have = points[k].Compare( xyz, 0.1f );
			}
			if( !have )
			{
				points.Append( xyz );
			}
		}
	}
}

// the selected brushes and curves
static void SelectedShapes( idList<Selection>& out )
{
	document.SelectedBrushes( out );
	idList<Selection> patches;
	document.SelectedPatches( patches );
	out.Append( patches );
}

static const idMapPrimitive* ShapeAt( const Selection& sel )
{
	return document.Map()->GetEntity( sel.entity )->GetPrimitive( sel.primitive );
}

// moves the selected corners of the shapes saved at the start of the drag; no undo step
static void MoveCorners( const idVec3& delta )
{
	for( int b = 0; b < cornerStartBrushes.Num(); b++ )
	{
		const CornerBrushStart& start = cornerStartBrushes[b];
		if( start.prim->GetType() == idMapPrimitive::TYPE_PATCH )
		{
			// a curve's points just move; the texture stretches with them
			idMapPatch moved( *static_cast<const idMapPatch*>( start.prim ) );
			for( int i = 0; i < moved.GetWidth() * moved.GetHeight(); i++ )
			{
				const CornerRef ref = { start.entity, start.primitive, moved[i].xyz };
				if( cornerSelection.FindIndex( ref ) >= 0 )
				{
					moved[i].xyz += delta;
				}
			}
			document.SetPatchGeometry( start.entity, start.primitive, &moved );
			continue;
		}
		const idMapBrush* startBrush = static_cast<const idMapBrush*>( start.prim );
		idList<idVec3> points;
		BrushVertices( startBrush, points );
		for( int p = 0; p < points.Num(); p++ )
		{
			const CornerRef ref = { start.entity, start.primitive, points[p] };
			if( cornerSelection.FindIndex( ref ) >= 0 )
			{
				points[p] += delta;
			}
		}
		idMapBrush* hull = HullBrush( points, startBrush );
		if( hull != NULL )
		{
			document.SetBrushGeometry( start.entity, start.primitive, hull );
			delete hull;
		}
	}
}

static void BeginCornerMove()
{
	cornerStartBrushes.Clear();
	for( int i = 0; i < cornerSelection.Num(); i++ )
	{
		bool have = false;
		for( int b = 0; b < cornerStartBrushes.Num() && !have; b++ )
		{
			have = cornerStartBrushes[b].entity == cornerSelection[i].entity && cornerStartBrushes[b].primitive == cornerSelection[i].primitive;
		}
		if( have )
		{
			continue;
		}
		const idMapPrimitive* prim = document.Map()->GetEntity( cornerSelection[i].entity )->GetPrimitive( cornerSelection[i].primitive );
		CornerBrushStart& start = cornerStartBrushes.Alloc();
		start.entity = cornerSelection[i].entity;
		start.primitive = cornerSelection[i].primitive;
		if( prim->GetType() == idMapPrimitive::TYPE_PATCH )
		{
			start.prim = new( TAG_SYSTEM ) idMapPatch( *static_cast<const idMapPatch*>( prim ) );
		}
		else
		{
			start.prim = CopyBrush( static_cast<const idMapBrush*>( prim ) );
		}
	}
}

static void ValidateCorners()
{
	const idMapFile* map = document.Map();
	for( int i = cornerSelection.Num() - 1; i >= 0; i-- )
	{
		const CornerRef& ref = cornerSelection[i];
		bool ok = map != NULL && ref.entity >= 0 && ref.entity < map->GetNumEntities() && ref.primitive >= 0 && ref.primitive < map->GetEntity( ref.entity )->GetNumPrimitives();
		if( ok )
		{
			const int type = map->GetEntity( ref.entity )->GetPrimitive( ref.primitive )->GetType();
			ok = type == idMapPrimitive::TYPE_BRUSH || type == idMapPrimitive::TYPE_PATCH;
		}
		if( ok )
		{
			idList<idVec3> points;
			ShapePoints( map->GetEntity( ref.entity )->GetPrimitive( ref.primitive ), points );
			ok = false;
			for( int p = 0; p < points.Num() && !ok; p++ )
			{
				ok = points[p].Compare( ref.position, 0.1f );
			}
		}
		if( !ok )
		{
			cornerSelection.RemoveIndex( i );
		}
	}
}

static void DrawCornerTool()
{
	if( !cornerDragging )
	{
		ValidateCorners();
	}

	ImDrawList* draw = ImGui::GetBackgroundDrawList();
	idList<Selection> brushes;
	SelectedShapes( brushes );
	for( int i = 0; i < brushes.Num(); i++ )
	{
		const idMapPrimitive* prim = ShapeAt( brushes[i] );
		if( prim->GetType() == idMapPrimitive::TYPE_PATCH )
		{
			// a curve's points are joined in their grid, so it's clear which pull on which
			const idMapPatch* patch = static_cast<const idMapPatch*>( prim );
			const int w = patch->GetWidth();
			for( int r = 0; r < patch->GetHeight(); r++ )
			{
				for( int c = 0; c < w; c++ )
				{
					if( c + 1 < w )
					{
						DrawScreenLine( ( *patch )[r * w + c].xyz, ( *patch )[r * w + c + 1].xyz, IM_COL32( 255, 200, 40, 110 ), 1.0f );
					}
					if( r + 1 < patch->GetHeight() )
					{
						DrawScreenLine( ( *patch )[r * w + c].xyz, ( *patch )[( r + 1 ) * w + c].xyz, IM_COL32( 255, 200, 40, 110 ), 1.0f );
					}
				}
			}
		}
		idList<idVec3> points;
		ShapePoints( prim, points );
		for( int p = 0; p < points.Num(); p++ )
		{
			idVec2 sp;
			if( !view.WorldToScreen( points[p], sp ) )
			{
				continue;
			}
			const CornerRef ref = { brushes[i].entity, brushes[i].primitive, points[p] };
			if( cornerSelection.FindIndex( ref ) >= 0 )
			{
				draw->AddCircleFilled( ImVec2( sp.x, sp.y ), 6.0f, IM_COL32( 255, 200, 40, 255 ) );
			}
			else
			{
				draw->AddCircleFilled( ImVec2( sp.x, sp.y ), 4.5f, IM_COL32( 20, 20, 20, 200 ) );
				draw->AddCircle( ImVec2( sp.x, sp.y ), 5.0f, IM_COL32( 255, 255, 255, 255 ), 12, 1.5f );
			}
		}
	}

	if( cornerSelection.Num() == 0 )
	{
		EndCornerDrag( false );
		return;
	}

	// a move handle in the middle of the picked corners
	idVec3 pivot = vec3_origin;
	for( int i = 0; i < cornerSelection.Num(); i++ )
	{
		pivot += cornerSelection[i].position;
	}
	pivot /= ( float )cornerSelection.Num();

	viewDef_t viewDef;
	GizmoViewDef( viewDef );

	const ImVec2 size = ImGui::GetIO().DisplaySize;
	ImGuizmo::SetOrthographic( false );
	ImGuizmo::SetDrawlist( ImGui::GetBackgroundDrawList() );
	ImGuizmo::SetRect( 0, 0, size.x, size.y );
	ImGuizmo::SetID( 2 );

	if( !cornerDragging )
	{
		cornerMatrix = idMat4( mat3_identity, pivot ).Transpose();
	}
	const float grid = GridSize();
	const float snap[3] = { grid, grid, grid };
	ImGuizmo::Manipulate( viewDef.worldSpace.modelViewMatrix, viewDef.unjitteredProjectionMatrix, ImGuizmo::TRANSLATE, ImGuizmo::WORLD, cornerMatrix.ToFloatPtr(), NULL, editor_snap.GetBool() ? snap : NULL );

	if( ImGuizmo::IsUsing() )
	{
		if( !cornerDragging )
		{
			cornerDragging = true;
			cornerStart = idMat4( mat3_identity, pivot ).Transpose();
			document.BeginChange( "Move corners" );
			BeginCornerMove();
		}
		MoveCorners( cornerMatrix.Transpose().GetTranslation() - cornerStart.Transpose().GetTranslation() );
	}
	else
	{
		EndCornerDrag( true );
	}
}

// a click near a corner picks it; true when one was there
static bool CornerToolClick( float x, float y, bool add )
{
	idList<Selection> brushes;
	SelectedShapes( brushes );
	float bestDist = 10.0f;
	CornerRef best = { -1, -1, vec3_origin };
	for( int i = 0; i < brushes.Num(); i++ )
	{
		idList<idVec3> points;
		ShapePoints( ShapeAt( brushes[i] ), points );
		for( int p = 0; p < points.Num(); p++ )
		{
			idVec2 sp;
			if( view.WorldToScreen( points[p], sp ) )
			{
				const float dist = ( sp - idVec2( x, y ) ).Length();
				if( dist < bestDist )
				{
					bestDist = dist;
					best.entity = brushes[i].entity;
					best.primitive = brushes[i].primitive;
					best.position = points[p];
				}
			}
		}
	}
	if( best.entity < 0 )
	{
		return false;
	}

	if( !add )
	{
		cornerSelection.Clear();
	}
	const int index = cornerSelection.FindIndex( best );
	if( index >= 0 )
	{
		cornerSelection.RemoveIndex( index );
	}
	else
	{
		cornerSelection.Append( best );
	}
	return true;
}

/*
===============================================================================

	Brush tool: press on a floor (or the grid) and drag out a footprint;
	release, move the mouse up or down to set the height, and click to finish.
	A click without a drag selects, as with the other tools.

===============================================================================
*/

static idBounds DrawBounds()
{
	idBounds box;
	box.Clear();
	box.AddPoint( idVec3( drawStart.x, drawStart.y, drawBaseZ ) );
	box.AddPoint( idVec3( drawEnd.x, drawEnd.y, drawBaseZ + drawHeight ) );
	return box;
}

static void DrawScreenBox( const idBounds& box, ImU32 color, float thickness )
{
	idVec3 corners[8];
	for( int i = 0; i < 8; i++ )
	{
		corners[i].Set( box[( i >> 0 ) & 1].x, box[( i >> 1 ) & 1].y, box[( i >> 2 ) & 1].z );
	}
	static const int edges[12][2] = { {0, 1}, {2, 3}, {4, 5}, {6, 7}, {0, 2}, {1, 3}, {4, 6}, {5, 7}, {0, 4}, {1, 5}, {2, 6}, {3, 7} };
	for( int i = 0; i < 12; i++ )
	{
		DrawScreenLine( corners[edges[i][0]], corners[edges[i][1]], color, thickness );
	}
}

static void CancelBrushDraw()
{
	drawStage = DRAW_NONE;
}

static void FinishBrushDraw()
{
	const idBounds box = DrawBounds();
	drawStage = DRAW_NONE;
	if( MakeAndAddShape( ( shapeType_t )drawShape, box ) )
	{
		const idVec3 size = box[1] - box[0];
		Status( va( "Added a %s, %.0f x %.0f x %.0f.", ShapeName( ( shapeType_t )drawShape ), size.x, size.y, size.z ) );
	}
}

// selects what's under the pointer the usual way: Ctrl adds, Shift picks faces
static void ClickSelectInView( float x, float y )
{
	ImGuiIO& io = ImGui::GetIO();
	if( linkPicking )
	{
		FinishLinkPick( view.Pick( document, x, y ) );
		return;
	}
	if( io.KeyShift )
	{
		const Selection face = view.Pick( document, x, y, true );
		if( face.IsFace() )
		{
			if( document.selection.IsFaces() )
			{
				document.selection.Toggle( face );
			}
			else
			{
				document.selection.Set( face );
			}
		}
		return;
	}

	const Selection hit = view.Pick( document, x, y );
	if( !io.KeyCtrl && !hit.IsEmpty() && ImGui::IsMouseDoubleClicked( ImGuiMouseButton_Left ) && !IsEditingPiece() && TopAnchorOf( document.Map(), hit ) >= 0 )
	{
		document.selection.Set( hit );	// just this part of the copy
		return;
	}
	SelectHit( hit, io.KeyCtrl );
}

// true while the tool is using the mouse, so nothing else should act on it
static bool HandleBrushTool( bool hovered )
{
	ImGuiIO& io = ImGui::GetIO();
	const float grid = GridSize();

	switch( drawStage )
	{
		case DRAW_NONE:
		{
			if( !hovered || !ImGui::IsMouseClicked( ImGuiMouseButton_Left ) || io.KeyAlt || !document.IsOpen() )
			{
				return false;
			}

			// start on the surface under the pointer if it's a floor, else on the grid
			idVec3 point, normal;
			drawBaseZ = view.gridZ;
			if( view.Trace( document, io.MousePos.x, io.MousePos.y, point, normal ) && normal.z > 0.7f )
			{
				drawBaseZ = SnapToGrid( point ).z;
			}
			if( !RayToHeight( io.MousePos.x, io.MousePos.y, drawBaseZ, point ) )
			{
				return false;
			}
			drawStart = SnapToGrid( point );
			drawEnd = drawStart;
			drawPressPos.Set( io.MousePos.x, io.MousePos.y );
			drawStage = DRAW_FOOTPRINT;
			return true;
		}

		case DRAW_FOOTPRINT:
		{
			idVec3 point;
			if( RayToHeight( io.MousePos.x, io.MousePos.y, drawBaseZ, point ) )
			{
				drawEnd = SnapToGrid( point );
			}

			if( !ImGui::IsMouseDown( ImGuiMouseButton_Left ) )
			{
				const bool dragged = ( idVec2( io.MousePos.x, io.MousePos.y ) - drawPressPos ).Length() > 4.0f;
				if( !dragged || idMath::Fabs( drawEnd.x - drawStart.x ) < grid * 0.5f || idMath::Fabs( drawEnd.y - drawStart.y ) < grid * 0.5f )
				{
					// a click, or too thin to be a brush: select instead
					drawStage = DRAW_NONE;
					if( !dragged )
					{
						ClickSelectInView( drawPressPos.x, drawPressPos.y );
					}
					return true;
				}

				// now the height: about one grid step per few pixels at this distance
				drawStage = DRAW_HEIGHT;
				drawAnchorY = io.MousePos.y;
				drawAnchorHeight = drawHeight;
				renderView_t rv;
				view.BuildRenderView( rv );
				const float distance = Max( 64.0f, ( DrawBounds().GetCenter() - view.camera.origin ).Length() );
				drawUnitsPerPixel = 2.0f * distance * tanf( DEG2RAD( rv.fov_y * 0.5f ) ) / Max( 1.0f, ImGui::GetIO().DisplaySize.y );
			}
			return true;
		}

		case DRAW_HEIGHT:
		{
			float height = drawAnchorHeight + ( drawAnchorY - io.MousePos.y ) * drawUnitsPerPixel;
			if( editor_snap.GetBool() )
			{
				height = idMath::Rint( height / grid ) * grid;
			}
			drawHeight = Max( grid, height );

			if( ImGui::IsMouseClicked( ImGuiMouseButton_Left ) || ImGui::IsKeyPressed( ImGuiKey_Enter, false ) )
			{
				FinishBrushDraw();
			}
			return true;
		}
	}
	return false;
}

static void DrawBrushToolPreview()
{
	if( drawStage == DRAW_NONE )
	{
		return;
	}
	const idBounds box = DrawBounds();
	DrawScreenBox( box, IM_COL32( 80, 220, 255, 255 ), 2.0f );

	const idVec3 size = box[1] - box[0];
	const ImVec2 mouse = ImGui::GetIO().MousePos;
	const idStr text = ( drawStage == DRAW_FOOTPRINT ) ? idStr( va( "%.0f x %.0f", size.x, size.y ) ) : idStr( va( "%.0f x %.0f x %.0f   click to finish, Esc cancels", size.x, size.y, size.z ) );
	ImGui::GetBackgroundDrawList()->AddText( ImVec2( mouse.x + 16.0f, mouse.y + 12.0f ), IM_COL32( 255, 255, 255, 255 ), text );
}

/*
===============================================================================

	Plan view: the level from above, flat. Drag things to move them; with the
	Brush tool, drag on empty space to draw. Wheel zooms, right or middle
	drag pans.

===============================================================================
*/

static bool PlanViewRect( ImVec2& mins, ImVec2& maxs )
{
	ImGuiDockNode* central = ( dockspaceId != 0 ) ? ImGui::DockBuilderGetCentralNode( dockspaceId ) : NULL;
	if( central == NULL )
	{
		return false;
	}
	mins = central->Pos;
	maxs = ImVec2( central->Pos.x + central->Size.x, central->Pos.y + central->Size.y );
	return true;
}

static ImVec2 PlanToScreen( const idVec2& p, const ImVec2& mins, const ImVec2& maxs )
{
	const ImVec2 center( ( mins.x + maxs.x ) * 0.5f, ( mins.y + maxs.y ) * 0.5f );
	return ImVec2( center.x + ( p.x - planCenter.x ) * planZoom, center.y - ( p.y - planCenter.y ) * planZoom );
}

static idVec2 ScreenToPlan( const ImVec2& s, const ImVec2& mins, const ImVec2& maxs )
{
	const ImVec2 center( ( mins.x + maxs.x ) * 0.5f, ( mins.y + maxs.y ) * 0.5f );
	return idVec2( planCenter.x + ( s.x - center.x ) / planZoom, planCenter.y - ( s.y - center.y ) / planZoom );
}

// the outline of a brush seen from above: the convex hull of its corners
static void PlanOutline( const idMapPrimitive* prim, idList<idVec2>& hull, float& top )
{
	hull.Clear();
	idList<idVec2> points;
	top = -idMath::INFINITUM;
	if( prim->GetType() == idMapPrimitive::TYPE_BRUSH )
	{
		idList<idVec3> corners;
		BrushVertices( static_cast<const idMapBrush*>( prim ), corners );
		for( int i = 0; i < corners.Num(); i++ )
		{
			points.Append( corners[i].ToVec2() );
			top = Max( top, corners[i].z );
		}
	}
	else
	{
		idBounds b;
		if( PrimitiveBounds( prim, b ) )
		{
			points.Append( idVec2( b[0].x, b[0].y ) );
			points.Append( idVec2( b[1].x, b[0].y ) );
			points.Append( idVec2( b[1].x, b[1].y ) );
			points.Append( idVec2( b[0].x, b[1].y ) );
			top = b[1].z;
		}
	}
	if( points.Num() < 3 )
	{
		return;
	}

	// gift wrapping; brushes have few corners
	int start = 0;
	for( int i = 1; i < points.Num(); i++ )
	{
		if( points[i].x < points[start].x || ( points[i].x == points[start].x && points[i].y < points[start].y ) )
		{
			start = i;
		}
	}
	int current = start;
	for( int guard = 0; guard < 128; guard++ )
	{
		hull.Append( points[current] );
		int next = ( current + 1 ) % points.Num();
		for( int i = 0; i < points.Num(); i++ )
		{
			const idVec2 a = points[next] - points[current];
			const idVec2 b = points[i] - points[current];
			const float cross = a.x * b.y - a.y * b.x;
			if( cross < -0.001f || ( idMath::Fabs( cross ) <= 0.001f && b.LengthSqr() > a.LengthSqr() ) )
			{
				next = i;
			}
		}
		current = next;
		if( current == start )
		{
			break;
		}
	}
}

static bool PointInHull( const idList<idVec2>& hull, const idVec2& p )
{
	if( hull.Num() < 3 )
	{
		return false;
	}
	for( int i = 0; i < hull.Num(); i++ )
	{
		const idVec2 a = hull[i];
		const idVec2 b = hull[( i + 1 ) % hull.Num()];
		// the hull runs counterclockwise, so inside is on the left of every edge
		const float cross = ( b.x - a.x ) * ( p.y - a.y ) - ( b.y - a.y ) * ( p.x - a.x );
		if( cross < -0.001f )
		{
			return false;
		}
	}
	return true;
}

static float HullArea( const idList<idVec2>& hull )
{
	float area = 0.0f;
	for( int i = 0; i < hull.Num(); i++ )
	{
		const idVec2& a = hull[i];
		const idVec2& b = hull[( i + 1 ) % hull.Num()];
		area += a.x * b.y - b.x * a.y;
	}
	return idMath::Fabs( area ) * 0.5f;
}

// the thing under a plan position: point entities first, then the smallest brush there,
// so clicking inside a room picks what's in it rather than the ceiling over it
static Selection PlanPick( const idVec2& p )
{
	Selection best;
	const idMapFile* map = document.Map();
	if( map == NULL )
	{
		return best;
	}

	float bestArea = idMath::INFINITUM;
	for( int e = 0; e < map->GetNumEntities(); e++ )
	{
		const idMapEntity* ent = map->GetEntity( e );
		if( ent->GetNumPrimitives() == 0 )
		{
			idBounds b;
			EntityBounds( ent, b );
			if( p.x >= b[0].x && p.x <= b[1].x && p.y >= b[0].y && p.y <= b[1].y )
			{
				return Selection( e );
			}
			continue;
		}
		for( int i = 0; i < ent->GetNumPrimitives(); i++ )
		{
			idList<idVec2> hull;
			float top;
			PlanOutline( ent->GetPrimitive( i ), hull, top );
			const float area = HullArea( hull );
			if( area < bestArea && PointInHull( hull, p ) )
			{
				bestArea = area;
				best = Selection( e, ( e == 0 ) ? i : -1 );
			}
		}
	}
	return best;
}

static void CenterPlanOnCamera()
{
	planCenter = view.camera.origin.ToVec2();
}

static void DrawPlanView( bool hovered )
{
	ImVec2 mins, maxs;
	if( !PlanViewRect( mins, maxs ) )
	{
		return;
	}
	ImGuiIO& io = ImGui::GetIO();
	ImDrawList* draw = ImGui::GetBackgroundDrawList();
	draw->AddRectFilled( mins, maxs, IM_COL32( 24, 26, 30, 255 ) );
	draw->PushClipRect( mins, maxs, true );

	// grid, thinned out when zoomed out
	float step = GridSize();
	while( step * planZoom < 8.0f )
	{
		step *= 2.0f;
	}
	const float major = step * 8.0f;
	const idVec2 w0 = ScreenToPlan( ImVec2( mins.x, maxs.y ), mins, maxs );
	const idVec2 w1 = ScreenToPlan( ImVec2( maxs.x, mins.y ), mins, maxs );
	for( float x = idMath::Floor( w0.x / step ) * step; x <= w1.x; x += step )
	{
		const bool isMajor = idMath::Fabs( x - idMath::Rint( x / major ) * major ) < 0.01f;
		const float sx = PlanToScreen( idVec2( x, 0 ), mins, maxs ).x;
		draw->AddLine( ImVec2( sx, mins.y ), ImVec2( sx, maxs.y ), idMath::Fabs( x ) < 0.01f ? IM_COL32( 120, 60, 60, 255 ) : ( isMajor ? IM_COL32( 64, 68, 78, 255 ) : IM_COL32( 40, 43, 50, 255 ) ) );
	}
	for( float y = idMath::Floor( w0.y / step ) * step; y <= w1.y; y += step )
	{
		const bool isMajor = idMath::Fabs( y - idMath::Rint( y / major ) * major ) < 0.01f;
		const float sy = PlanToScreen( idVec2( 0, y ), mins, maxs ).y;
		draw->AddLine( ImVec2( mins.x, sy ), ImVec2( maxs.x, sy ), idMath::Fabs( y ) < 0.01f ? IM_COL32( 60, 120, 60, 255 ) : ( isMajor ? IM_COL32( 64, 68, 78, 255 ) : IM_COL32( 40, 43, 50, 255 ) ) );
	}

	// brushes, lowest first so higher ones draw on top
	const idMapFile* map = document.Map();
	if( map != NULL )
	{
		struct Item
		{
			int			entity;
			int			primitive;
			float		top;
		};
		idList<Item> items;
		for( int e = 0; e < map->GetNumEntities(); e++ )
		{
			const idMapEntity* ent = map->GetEntity( e );
			for( int i = 0; i < ent->GetNumPrimitives(); i++ )
			{
				idList<idVec2> hull;
				Item item = { e, i, 0.0f };
				PlanOutline( ent->GetPrimitive( i ), hull, item.top );
				items.Append( item );
			}
		}
		for( int i = 1; i < items.Num(); i++ )
		{
			for( int j = i; j > 0 && items[j - 1].top > items[j].top; j-- )
			{
				const Item swap = items[j - 1];
				items[j - 1] = items[j];
				items[j] = swap;
			}
		}

		for( int i = 0; i < items.Num(); i++ )
		{
			const Item& item = items[i];
			idList<idVec2> hull;
			float top;
			PlanOutline( map->GetEntity( item.entity )->GetPrimitive( item.primitive ), hull, top );
			if( hull.Num() < 3 )
			{
				continue;
			}
			const bool selected = document.selection.Contains( Selection( item.entity, item.primitive ) ) || ( item.entity != 0 && document.selection.Contains( Selection( item.entity ) ) );
			idList<ImVec2> pts;
			for( int k = 0; k < hull.Num(); k++ )
			{
				pts.Append( PlanToScreen( hull[k], mins, maxs ) );
			}
			const ImU32 fill = item.entity == 0 ? IM_COL32( 120, 130, 150, 60 ) : IM_COL32( 60, 160, 220, 70 );
			draw->AddConvexPolyFilled( pts.Ptr(), pts.Num(), selected ? IM_COL32( 52, 211, 153, 70 ) : fill );
			draw->AddPolyline( pts.Ptr(), pts.Num(), selected ? IM_COL32( 52, 211, 153, 255 ) : IM_COL32( 200, 205, 215, 255 ), ImDrawFlags_Closed, selected ? 2.0f : 1.0f );
		}

		// point entities, with the way they face
		for( int e = 1; e < map->GetNumEntities(); e++ )
		{
			const idMapEntity* ent = map->GetEntity( e );
			if( ent->GetNumPrimitives() > 0 )
			{
				continue;
			}
			idBounds b;
			EntityBounds( ent, b );
			idVec3 color( 0.5f, 0.5f, 1.0f );
			const idDeclEntityDef* def = static_cast<const idDeclEntityDef*>( declManager->FindType( DECL_ENTITYDEF, ent->epairs.GetString( "classname" ), false ) );
			if( def != NULL )
			{
				def->dict.GetVector( "editor_color", "0.5 0.5 1", color );
			}
			const bool selected = document.selection.Contains( Selection( e ) );
			const ImU32 col = selected ? IM_COL32( 52, 211, 153, 255 ) : IM_COL32( ( int )( color.x * 255 ), ( int )( color.y * 255 ), ( int )( color.z * 255 ), 255 );
			const ImVec2 a = PlanToScreen( idVec2( b[0].x, b[1].y ), mins, maxs );
			const ImVec2 c = PlanToScreen( idVec2( b[1].x, b[0].y ), mins, maxs );
			draw->AddRect( a, ImVec2( Max( c.x, a.x + 6.0f ), Max( c.y, a.y + 6.0f ) ), col, 0.0f, 0, selected ? 2.0f : 1.0f );

			idMat3 axis;
			if( EntityAxis( ent, axis ) || idStr::Icmp( ent->epairs.GetString( "classname" ), "info_player_start" ) == 0 )
			{
				const idVec2 o = b.GetCenter().ToVec2();
				const float len = Max( 24.0f, ( b[1].x - b[0].x ) );
				const ImVec2 so = PlanToScreen( o, mins, maxs );
				const ImVec2 st = PlanToScreen( o + axis[0].ToVec2() * len, mins, maxs );
				draw->AddLine( so, st, col, 2.0f );
				draw->AddCircleFilled( st, 3.0f, col );
			}
		}
	}

	// where the 3D camera is and which way it looks
	{
		const ImVec2 c = PlanToScreen( view.camera.origin.ToVec2(), mins, maxs );
		const float yaw = DEG2RAD( view.camera.yaw );
		const ImVec2 f( cosf( yaw ) * 14.0f, -sinf( yaw ) * 14.0f );
		const ImVec2 l( -sinf( yaw ) * 7.0f, -cosf( yaw ) * 7.0f );
		draw->AddTriangleFilled( ImVec2( c.x + f.x, c.y + f.y ), ImVec2( c.x + l.x, c.y + l.y ), ImVec2( c.x - l.x, c.y - l.y ), IM_COL32( 255, 255, 255, 160 ) );
	}

	// a box being drawn
	if( drawStage != DRAW_NONE )
	{
		const ImVec2 a = PlanToScreen( drawStart.ToVec2(), mins, maxs );
		const ImVec2 b = PlanToScreen( drawEnd.ToVec2(), mins, maxs );
		draw->AddRect( ImVec2( Min( a.x, b.x ), Min( a.y, b.y ) ), ImVec2( Max( a.x, b.x ), Max( a.y, b.y ) ), IM_COL32( 80, 220, 255, 255 ), 0.0f, 0, 2.0f );
		draw->AddText( ImVec2( io.MousePos.x + 16.0f, io.MousePos.y + 12.0f ), IM_COL32( 255, 255, 255, 255 ),
					   va( "%.0f x %.0f, %.0f high", idMath::Fabs( drawEnd.x - drawStart.x ), idMath::Fabs( drawEnd.y - drawStart.y ), drawHeight ) );
	}

	draw->PopClipRect();

	// ---- input ----
	const ImVec2 mouse = io.MousePos;
	const idVec2 world = ScreenToPlan( mouse, mins, maxs );

	// zoom around the pointer
	if( hovered && io.MouseWheel != 0.0f )
	{
		const float factor = io.MouseWheel > 0.0f ? 1.25f : 0.8f;
		planZoom = idMath::ClampFloat( 0.01f, 16.0f, planZoom * factor );
		const idVec2 after = ScreenToPlan( mouse, mins, maxs );
		planCenter += world - after;
	}

	// pan with the right or middle button
	if( hovered && ( ImGui::IsMouseClicked( ImGuiMouseButton_Right ) || ImGui::IsMouseClicked( ImGuiMouseButton_Middle ) ) )
	{
		planPanning = true;
		planLastMouse.Set( mouse.x, mouse.y );
	}
	if( planPanning )
	{
		if( !ImGui::IsMouseDown( ImGuiMouseButton_Right ) && !ImGui::IsMouseDown( ImGuiMouseButton_Middle ) )
		{
			planPanning = false;
		}
		else
		{
			planCenter.x -= ( mouse.x - planLastMouse.x ) / planZoom;
			planCenter.y += ( mouse.y - planLastMouse.y ) / planZoom;
			planLastMouse.Set( mouse.x, mouse.y );
			return;
		}
	}

	const float grid = GridSize();
	auto snap = [&]( float v )
	{
		return editor_snap.GetBool() ? idMath::Rint( v / grid ) * grid : v;
	};

	// moving the selection
	if( planMoving )
	{
		const idVec3 delta( snap( world.x - planMoveStart.x ), snap( world.y - planMoveStart.y ), 0.0f );
		document.UpdateTransform( mat3_identity, delta );
		if( !ImGui::IsMouseDown( ImGuiMouseButton_Left ) )
		{
			planMoving = false;
			document.EndTransform();
			if( delta.LengthSqr() > 0.0f )
			{
				document.EndChange();
			}
			else
			{
				document.CancelChange();
			}
		}
		return;
	}

	// drawing a box from above: height from the toolbar, standing on the grid
	if( drawStage == DRAW_FOOTPRINT )
	{
		drawEnd.Set( snap( world.x ), snap( world.y ), drawBaseZ );
		if( !ImGui::IsMouseDown( ImGuiMouseButton_Left ) )
		{
			if( idMath::Fabs( drawEnd.x - drawStart.x ) >= grid * 0.5f && idMath::Fabs( drawEnd.y - drawStart.y ) >= grid * 0.5f )
			{
				FinishBrushDraw();
			}
			else
			{
				CancelBrushDraw();
			}
		}
		return;
	}

	if( !hovered || !ImGui::IsMouseClicked( ImGuiMouseButton_Left ) )
	{
		return;
	}

	const Selection hit = PlanPick( world );
	if( !hit.IsEmpty() && !io.KeyCtrl )
	{
		// grab: select it if it isn't already, then drag to move
		if( !document.selection.Contains( hit ) )
		{
			SelectHit( hit, false );
		}
		if( document.CanTransformSelection() )
		{
			planMoving = true;
			planMoveStart = world;
			document.BeginChange( "Move" );
			document.BeginTransform();
		}
		return;
	}
	if( io.KeyCtrl )
	{
		SelectHit( hit, true );
		return;
	}

	// empty space
	if( gizmoMode == GIZMO_BRUSH && document.IsOpen() )
	{
		drawBaseZ = view.gridZ;
		drawStart.Set( snap( world.x ), snap( world.y ), drawBaseZ );
		drawEnd = drawStart;
		drawStage = DRAW_FOOTPRINT;
	}
	else
	{
		document.selection.Clear();
	}
}

/*
===============================================================================

	Shapes dragged from the toolbar into the view

===============================================================================
*/


/*
===============================================================================

	Viewport overlay: view bar, mode tabs and tool dock, context bar, tool wheel

===============================================================================
*/

struct toolInfo_t
{
	gizmoMode_t		mode;
	const char* 	icon;
	const char* 	label;
	const char* 	key;
	const char* 	tip;
};

static const toolInfo_t toolInfo[] =
{
	{ GIZMO_MOVE,	ICON_MOVE,		"Move",		"W", "Select things and drag the arrows to move them" },
	{ GIZMO_ROTATE,	ICON_ROTATE,	"Turn",		"E", "Drag the rings to turn the selection. It snaps to 15 degrees; , and . turn by 90" },
	{ GIZMO_RESIZE,	ICON_RESIZE,	"Resize",	"R", "Drag the dots on the box edges to resize" },
	{ GIZMO_BRUSH,	ICON_DRAW,		"Draw",		"B", "Draw new brushes: drag a footprint on the floor, let go, move the mouse for the height, click" },
	{ GIZMO_CLIP,	ICON_CLIP,		"Cut",		"C", "Cut the selected brushes in two: click two or three points on them, then press Enter" },
	{ GIZMO_VERTEX,	ICON_CORNERS,	"Corners",	"V", "Drag the corners of the selected brushes, or the points of a curve, to reshape them" },
	{ GIZMO_PAINT,	ICON_PAINT,		"Paint",	"P", "Click surfaces to paint them with the current material. Ctrl+click paints a whole brush" },
};
static const int NUM_TOOLS = sizeof( toolInfo ) / sizeof( toolInfo[0] );

static const toolInfo_t& ToolInfo( gizmoMode_t mode )
{
	for( int i = 0; i < NUM_TOOLS; i++ )
	{
		if( toolInfo[i].mode == mode )
		{
			return toolInfo[i];
		}
	}
	return toolInfo[0];
}

struct modeInfo_t
{
	const char* 	icon;
	const char* 	label;
	const char* 	tip;
};

static const modeInfo_t modeInfo[MODE_COUNT] =
{
	{ ICON_MODE_BUILD,	"Build",	"Draw, shape, cut and arrange the level's brushes (1)" },
	{ ICON_MODE_PAINT,	"Paint",	"Put materials on surfaces (2)" },
	{ ICON_MODE_LOGIC,	"Logic",	"Make things do things: doors, triggers, timers and rule cards (3)" },
	{ ICON_MODE_LIGHT,	"Light",	"Add and set up lights (4)" },
	{ ICON_MODE_KITS,	"Kits",		"Ready-made pieces to drop into the level (5)" },
};

static void SetTool( gizmoMode_t mode )
{
	if( mode == GIZMO_CLIP && gizmoMode != GIZMO_CLIP )
	{
		clipPoints.Clear();
	}
	if( mode == GIZMO_VERTEX && gizmoMode != GIZMO_VERTEX )
	{
		cornerSelection.Clear();
	}
	static const char* toolEvents[GIZMO_COUNT] = { "tool.move", "tool.turn", "tool.resize", "tool.cut", "tool.corners", "tool.draw", "tool.paint" };
	if( mode >= 0 && mode < GIZMO_COUNT )
	{
		Help::Event( toolEvents[mode] );
	}
	gizmoMode = mode;
	paintPicking = false;
	if( mode == GIZMO_PAINT )
	{
		editMode = MODE_PAINT;
	}
	else if( editMode == MODE_PAINT )
	{
		editMode = MODE_BUILD;
	}
}

static void SetMode( editMode_t mode )
{
	static const char* modeEvents[] = { "mode.build", "mode.paint", "mode.logic", "mode.light", "mode.kits" };
	if( mode >= 0 && mode < ( int )( sizeof( modeEvents ) / sizeof( modeEvents[0] ) ) )
	{
		Help::Event( modeEvents[mode] );
	}
	editMode = mode;
	if( mode == MODE_PAINT )
	{
		SetTool( GIZMO_PAINT );
	}
	else if( gizmoMode == GIZMO_PAINT )
	{
		gizmoMode = GIZMO_MOVE;
		paintPicking = false;
	}
}

static void TogglePlanView()
{
	planView = !planView;
	Help::Event( planView ? "view.top" : "view.3d" );
	if( planView )
	{
		CenterPlanOnCamera();
	}
}

// a short, readable name for a material: its last path part
static idStr ShortMaterialName( const char* name )
{
	idStr s = name;
	const int slash = s.Last( '/' );
	if( slash >= 0 )
	{
		s = s.Right( s.Length() - slash - 1 );
	}
	return s;
}

// paints the face under the cursor (Ctrl: the whole brush), or picks its material up
static void PaintClick( float x, float y, bool wholeBrush )
{
	const Selection face = view.Pick( document, x, y, true );
	if( !face.IsFace() )
	{
		return;
	}
	idMapPrimitive* prim = document.Map()->GetEntity( face.entity )->GetPrimitive( face.primitive );
	if( prim->GetType() != idMapPrimitive::TYPE_BRUSH )
	{
		return;
	}
	idMapBrush* brush = static_cast<idMapBrush*>( prim );

	if( paintPicking )
	{
		currentMaterial = brush->GetSide( face.side )->GetMaterial();
		paintPicking = false;
		Status( va( "Painting with %s.", currentMaterial.c_str() ) );
		return;
	}

	if( !wholeBrush && idStr::Icmp( brush->GetSide( face.side )->GetMaterial(), currentMaterial ) == 0 )
	{
		return;
	}
	document.BeginChange( "Paint" );
	for( int s = 0; s < brush->GetNumSides(); s++ )
	{
		if( wholeBrush || s == face.side )
		{
			brush->GetSide( s )->SetMaterial( currentMaterial );
		}
	}
	document.EndChange();
}

/*
-------------------------------------------------------------------------------
	floating panels over the view share these flags
-------------------------------------------------------------------------------
*/

static const ImGuiWindowFlags OVERLAY_FLAGS = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
		ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav;

static bool BeginOverlay( const char* id, const ImVec2& pos, const ImVec2& pivot, float rounding )
{
	ImGui::SetNextWindowPos( pos, ImGuiCond_Always, pivot );
	ImGui::SetNextWindowBgAlpha( 0.94f );
	ImGui::PushStyleVar( ImGuiStyleVar_ItemSpacing, ImVec2( 4.0f * UI::Scale(), 6.0f * UI::Scale() ) );
	ImGui::PushStyleVar( ImGuiStyleVar_WindowRounding, rounding );
	ImGui::PushStyleVar( ImGuiStyleVar_WindowPadding, ImVec2( 8.0f * UI::Scale(), 8.0f * UI::Scale() ) );
	const bool open = ImGui::Begin( id, NULL, OVERLAY_FLAGS );
	ImGui::PopStyleVar( 2 );		// item spacing stays until EndOverlay
	return open;
}

static void EndOverlay()
{
	ImGui::End();
	ImGui::PopStyleVar();
}

/*
-------------------------------------------------------------------------------
	view bar: top left of the view
-------------------------------------------------------------------------------
*/

static void DrawViewBar( const ImGuiDockNode* central )
{
	const float pad = 10.0f * UI::Scale();
	if( BeginOverlay( "##view_bar", ImVec2( central->Pos.x + pad, central->Pos.y + pad ), ImVec2( 0, 0 ), 10.0f * UI::Scale() ) )
	{
		if( UI::IconButton( "3d", ICON_VIEW_3D, "3D view (T switches)", !planView ) && planView )
		{
			TogglePlanView();
		}
		ImGui::SameLine();
		if( UI::IconButton( "top", ICON_TOP_VIEW, "Top view: lay out rooms from above (T switches)", planView ) && !planView )
		{
			TogglePlanView();
		}
		UI::VerticalDivider();

		static const int gridSizes[] = { 1, 2, 4, 8, 16, 32, 64, 128, 256 };
		ImGui::SetNextItemWidth( 84.0f * UI::Scale() );
		if( ImGui::BeginCombo( "##grid", va( ICON_GRID "  %d", editor_gridSize.GetInteger() ), ImGuiComboFlags_HeightLarge ) )
		{
			for( int i = 0; i < 9; i++ )
			{
				if( ImGui::Selectable( va( "%d", gridSizes[i] ), editor_gridSize.GetInteger() == gridSizes[i] ) )
				{
					editor_gridSize.SetInteger( gridSizes[i] );
				}
			}
			ImGui::EndCombo();
		}
		UI::Tip( "Grid size. [ and ] make it smaller and bigger." );
		ImGui::SameLine();
		bool snap = editor_snap.GetBool();
		if( UI::IconToggle( "snap", ICON_SNAP, NULL, &snap, "Snap to the grid" ) )
		{
			editor_snap.SetBool( snap );
		}
		ImGui::SameLine();
		UI::IconToggle( "texlock", ICON_LOCK, ICON_UNLOCK, &document.textureLock, "Texture lock: textures stay put on surfaces when you move, turn or resize brushes" );
		UI::VerticalDivider();
		UI::IconToggle( "outlines", ICON_WIREFRAME, NULL, &view.wireframe, "Brush outlines" );
		ImGui::SameLine();
		{
			bool tools = editor_toolSurfaces.GetBool();
			if( UI::IconToggle( "toolsurfaces", ICON_EYE, ICON_EYE_OFF, &tools, "Tool surfaces: caulk, clip, portals and triggers, which are invisible in the game, shown in see-through blue" ) )
			{
				editor_toolSurfaces.SetBool( tools );
			}
		}
		ImGui::SameLine();
		UI::IconToggle( "floor", ICON_GRID, NULL, &view.showGrid, "Floor grid" );
		ImGui::SameLine();
		if( UI::IconToggle( "areas", ICON_LAYERS_AREAS, NULL, &view.showAreas, "Areas and portals: the doorways (portals) that split the level into areas, from the last build. The game only draws areas the player can see through portals, so they make big levels faster." ) && view.showAreas )
		{
			if( view.portals.Num() == 0 && document.IsOpen() )
			{
				LoadPortals( document.Name() );
			}
			Status( view.numAreas == 0 ? "Build the level (Ctrl+B) to see its areas and portals." :
					va( "%d area%s, %d portal%s (cyan), from the last build.", view.numAreas, view.numAreas == 1 ? "" : "s", view.portals.Num(), view.portals.Num() == 1 ? "" : "s" ) );
		}
	}
	EndOverlay();
}

/*
-------------------------------------------------------------------------------
	tool dock: mode tabs over a row of big tool tiles, bottom centre of the view
-------------------------------------------------------------------------------
*/

static float dockTile = 62.0f;

static void TileDivider()
{
	ImGui::SameLine( 0.0f, 8.0f * UI::Scale() );
	const ImVec2 pos = ImGui::GetCursorScreenPos();
	ImGui::GetWindowDrawList()->AddLine( ImVec2( pos.x, pos.y + dockTile * 0.18f ), ImVec2( pos.x, pos.y + dockTile * 0.82f ), ImGui::GetColorU32( ImGuiCol_Separator ), 1.0f );
	ImGui::Dummy( ImVec2( 1.0f, dockTile ) );
	ImGui::SameLine( 0.0f, 8.0f * UI::Scale() );
}

// starts dragging a piece out of the dock when the tile just pressed is pulled
static void DragOut( int shape, const char* classname )
{
	if( ImGui::IsItemActive() && ImGui::IsMouseDragging( ImGuiMouseButton_Left, 6.0f ) )
	{
		draggingShape = shape;
		draggingThing = classname != NULL ? classname : "";
	}
}

static bool ToolTileFor( const toolInfo_t& tool )
{
	const bool active = ( gizmoMode == tool.mode ) && !( tool.mode == GIZMO_PAINT && paintPicking );
	if( UI::ToolTile( tool.label, tool.icon, tool.label, active, va( "%s (%s)\n%s", tool.label, tool.key, tool.tip ), true, dockTile ) )
	{
		SetTool( tool.mode );
		return true;
	}
	return false;
}

// things that go in the level as entities: what the Kits and Logic tabs offer
static const char* ThingIcon( const idDeclEntityDef* def )
{
	const char* name = def->GetName();
	if( idStr::FindText( name, "light" ) >= 0 )
	{
		return ICON_LIGHT;
	}
	if( idStr::FindText( name, "player" ) >= 0 )
	{
		return ICON_PLAYER;
	}
	if( idStr::FindText( name, "door" ) >= 0 )
	{
		return ICON_DOOR;
	}
	if( idStr::FindText( name, "camera" ) >= 0 )
	{
		return ICON_EYE;
	}
	if( IsBrushThing( def ) )
	{
		return ICON_BRUSH;
	}
	return ICON_ENTITY;
}

static const char* ThingLabel( const idDeclEntityDef* def )
{
	const char* label = def->dict.GetString( "editor_label" );
	if( label[0] != '\0' )
	{
		return label;
	}
	if( idStr::Icmp( def->GetName(), "info_player_start" ) == 0 )
	{
		return "Player start";
	}
	if( idStr::Icmp( def->GetName(), "light" ) == 0 )
	{
		return "Light";
	}
	return def->GetName();
}

// the brush things offered as tiles; the rest (a game like DOOM 3 has dozens) are in "More types"
static bool IsFeaturedBrushThing( const idDeclEntityDef* def )
{
	static const char* featured[] = { "func_static", "func_door", "func_mover", "func_rotating", "func_elevator", "trigger_once", "trigger_multiple" };
	if( def->dict.GetBool( "editor_brushes" ) )
	{
		return true;
	}
	for( const char* name : featured )
	{
		if( idStr::Icmp( def->GetName(), name ) == 0 )
		{
			return true;
		}
	}
	return false;
}

static char brushThingFilter[64];

// a searchable list of every brush thing; returns the one picked
static const idDeclEntityDef* BrushThingMenu( const char* popupId )
{
	const idDeclEntityDef* picked = NULL;
	if( !ImGui::BeginPopup( popupId ) )
	{
		return NULL;
	}
	if( ImGui::IsWindowAppearing() )
	{
		brushThingFilter[0] = '\0';
		ImGui::SetKeyboardFocusHere();
	}
	UI::SearchField( "##brushthingfilter", brushThingFilter, sizeof( brushThingFilter ), "Find a type", 320.0f * UI::Scale() );
	ImGui::BeginChild( "brushthings", ImVec2( 320.0f * UI::Scale(), 360.0f * UI::Scale() ) );
	const int count = declManager->GetNumDecls( DECL_ENTITYDEF );
	for( int i = 0; i < count; i++ )
	{
		const idDeclEntityDef* def = static_cast<const idDeclEntityDef*>( declManager->DeclByIndex( DECL_ENTITYDEF, i, true ) );
		if( def == NULL || !IsBrushThing( def ) )
		{
			continue;
		}
		if( brushThingFilter[0] != '\0' && idStr::FindText( def->GetName(), brushThingFilter, false ) < 0 && idStr::FindText( ThingLabel( def ), brushThingFilter, false ) < 0 )
		{
			continue;
		}
		if( ImGui::Selectable( va( "%s  %s##%s", ThingIcon( def ), ThingLabel( def ), def->GetName() ) ) )
		{
			picked = def;
			ImGui::CloseCurrentPopup();
		}
		UI::Tip( va( "%s\n%s", def->GetName(), def->dict.GetString( "editor_usage" ) ) );
	}
	ImGui::EndChild();
	ImGui::EndPopup();
	return picked;
}

static void PlaceThing( const char* classname )
{
	if( document.IsOpen() )
	{
		const idVec3 lift = idStr::Icmp( classname, "light" ) == 0 ? idVec3( 0, 0, 64 ) : vec3_origin;
		document.AddEntity( classname, PlacementPoint() + lift );
	}
	Help::Event( va( "thing.made:%s", classname ) );
}

/*
===============================================================================

	Pieces (prefabs; see EditorPrefabs.h)

	A click on any part of a copy selects the whole copy; a double-click picks
	just that part, and what changes then is that copy's alone (an override).
	"Edit piece" changes the piece itself right where a copy sits: the rest of
	the level turns to ghosts. Saving writes the piece (every copy changes) or
	keeps the changes in that copy alone. Undo puts piece files back as well.

===============================================================================
*/

static idStr		pieceEditing;				// the anchor name of the copy being edited in place, or ""
static idStr		pieceEditPrefab;
static int			pieceEditUndoDepth = 0;
static pieceEditStart_t	pieceEditStart;			// the copy's own changes when the edit began
static idStrList	pieceAdopted;				// "owner|part" of things made during the edit
static idStrList	pieceNames;
static bool			pieceListDirty = true;
static bool			pieceMakeRequest = false;
static char			pieceMakeName[64] = "";

static int PieceEditingAnchor()
{
	return pieceEditing.Length() > 0 ? FindAnchor( document.Map(), pieceEditing ) : -1;
}

static bool IsEditingPiece()
{
	return PieceEditingAnchor() >= 0;
}

// the ghosts: everything not in the copy being edited
static void UpdatePieceFocus()
{
	view.focusOwners.Clear();
	const int anchor = PieceEditingAnchor();
	if( anchor < 0 )
	{
		return;
	}
	idList<Selection> items;
	PieceItems( document.Map(), anchor, items );
	for( int i = 0; i < items.Num(); i++ )
	{
		if( items[i].primitive < 0 && IsPrefabAnchor( document.Map()->GetEntity( items[i].entity ) ) )
		{
			view.focusOwners.Append( document.Map()->GetEntity( items[i].entity )->epairs.GetString( "name" ) );
		}
	}
}

static void SelectItems( const idList<Selection>& items, bool toggle )
{
	if( toggle )
	{
		bool allIn = true;
		for( int i = 0; i < items.Num(); i++ )
		{
			allIn &= document.selection.Contains( items[i] );
		}
		for( int i = 0; i < items.Num(); i++ )
		{
			if( allIn )
			{
				document.selection.Remove( items[i] );
			}
			else if( !document.selection.Contains( items[i] ) )
			{
				document.selection.Add( items[i] );
			}
		}
		return;
	}
	document.selection.Clear();
	// a copy's own anchor (first in PieceItems) goes last, so the copy is what the Inspector shows
	const bool anchorFirst = items.Num() > 0 && items[0].primitive < 0 && items[0].entity > 0 && IsPrefabAnchor( document.Map()->GetEntity( items[0].entity ) );
	for( int i = anchorFirst ? 1 : 0; i < items.Num(); i++ )
	{
		document.selection.Add( items[i] );
	}
	if( anchorFirst )
	{
		document.selection.Add( items[0] );
	}
}

// what a click selects: whole copies of pieces, or (while editing one) its parts
static void SelectHit( const Selection& hit, bool toggle )
{
	if( hit.IsEmpty() )
	{
		if( !toggle )
		{
			document.selection.Clear();
		}
		return;
	}
	if( document.Map() == NULL )
	{
		return;
	}
	idList<Selection> items;
	GrabSelection( document.Map(), hit, PieceEditingAnchor(), items );
	if( items.Num() == 0 )
	{
		if( IsEditingPiece() )
		{
			Status( "While you edit a piece only the piece changes. Save or Cancel above the view goes back to the level." );
		}
		return;
	}
	SelectItems( items, toggle );
	if( !document.selection.IsEmpty() )
	{
		Help::Event( "select.any" );
	}
}

static void StartPieceEdit( int anchor )
{
	if( anchor < 0 || document.Map() == NULL )
	{
		return;
	}
	if( IsEditingPiece() )
	{
		FinishPieceEdit( PIECE_SAVE_ALL );
		anchor = -1;
		return;
	}
	const idMapEntity* ent = document.Map()->GetEntity( anchor );
	pieceEditing = ent->epairs.GetString( "name" );
	pieceEditPrefab = ent->epairs.GetString( KEY_PREFAB );
	pieceEditUndoDepth = document.UndoDepth();
	SnapshotCopyChanges( document.Map(), anchor, pieceEditStart );
	pieceAdopted.Clear();
	document.selection.Clear();
	UpdatePieceFocus();
	Help::Event( "piece.edit" );
	Status( va( "Editing the piece \"%s\". When you're done, save it to every copy or to this copy only.", pieceEditPrefab.c_str() ) );
}

static void FinishPieceEdit( pieceEditEnd_t end )
{
	const int anchor = PieceEditingAnchor();
	if( pieceEditing.Length() == 0 )
	{
		return;
	}
	idMapFile* map = document.Map();
	if( end == PIECE_SAVE_ALL && anchor >= 0 )
	{
		idStr error;
		document.BeginChange( "Edit piece" );
		const bool written = WritePrefabFromCopy( map, anchor, error, &pieceEditStart );
		pieceEditing.Clear();
		view.focusOwners.Clear();
		document.EndChange();
		document.ValidateSelection();
		int copies = 0;
		for( int e = 1; e < map->GetNumEntities(); e++ )
		{
			copies += ( IsPrefabAnchor( map->GetEntity( e ) ) && pieceEditPrefab.Icmp( map->GetEntity( e )->epairs.GetString( KEY_PREFAB ) ) == 0 ) ? 1 : 0;
		}
		Help::Event( "piece.saved.all" );
		Status( written ? va( "Saved the piece \"%s\": %d %s in this level updated (other levels update when they open). Undo puts the old piece back.", pieceEditPrefab.c_str(), copies, copies == 1 ? "copy" : "copies" ) : error.c_str() );
	}
	else if( end == PIECE_SAVE_COPY && anchor >= 0 )
	{
		// the piece stays as it was; what changed is this copy's own (marked as overrides).
		// Things made during the edit become ordinary level things beside it.
		document.BeginChange( "Edit copy" );
		idList<Selection> items;
		PieceItems( map, anchor, items );
		for( int i = 0; i < items.Num(); i++ )
		{
			idDict* dict = items[i].primitive >= 0 ? &map->GetEntity( 0 )->GetPrimitive( items[i].primitive )->epairs : &map->GetEntity( items[i].entity )->epairs;
			if( pieceAdopted.FindIndex( va( "%s|%s", dict->GetString( KEY_OWNER ), dict->GetString( KEY_PART ) ) ) >= 0 )
			{
				dict->Delete( KEY_OWNER );
				dict->Delete( KEY_PART );
			}
		}
		pieceEditing.Clear();
		view.focusOwners.Clear();
		document.EndChange();		// the change hook records what differs from the piece
		document.ValidateSelection();
		Help::Event( "piece.saved.copy" );
		Status( va( "Saved to this copy only: the piece \"%s\" and its other copies are unchanged.", pieceEditPrefab.c_str() ) );
	}
	else
	{
		pieceEditing.Clear();
		view.focusOwners.Clear();
		while( document.UndoDepth() > pieceEditUndoDepth && document.Undo() )
		{
		}
		Status( "Piece edit cancelled" );
	}
	pieceAdopted.Clear();
	document.selection.Clear();
	pieceListDirty = true;
}

// While a piece is edited in place, new things made then (and pieces placed then) become part of it.
static void AdoptIntoEditedPiece( Document& doc, int anchor )
{
	idMapFile* map = doc.Map();
	const idStr name = map->GetEntity( anchor )->epairs.GetString( "name" );
	idStrList parts;
	const idMapEntity* world = map->GetEntity( 0 );
	for( int p = 0; p < world->GetNumPrimitives(); p++ )
	{
		if( name == world->GetPrimitive( p )->epairs.GetString( KEY_OWNER ) )
		{
			parts.Append( world->GetPrimitive( p )->epairs.GetString( KEY_PART ) );
		}
	}

	for( int i = 0; i < doc.selection.Num(); i++ )
	{
		const Selection& sel = doc.selection[i];
		if( sel.IsFace() || sel.entity == anchor || sel.entity < 0 || sel.entity >= map->GetNumEntities() )
		{
			continue;
		}
		if( sel.entity == 0 )
		{
			if( sel.primitive < 0 || sel.primitive >= map->GetEntity( 0 )->GetNumPrimitives() )
			{
				continue;
			}
			idDict& dict = map->GetEntity( 0 )->GetPrimitive( sel.primitive )->epairs;
			if( dict.GetString( KEY_OWNER )[0] != '\0' )
			{
				continue;
			}
			idStr part;
			int n = parts.Num();
			do
			{
				part = va( "b%d", n++ );
			}
			while( parts.FindIndex( part ) >= 0 );
			parts.Append( part );
			dict.Set( KEY_OWNER, name );
			dict.Set( KEY_PART, part );
			pieceAdopted.AddUnique( va( "%s|%s", name.c_str(), part.c_str() ) );
			continue;
		}
		idMapEntity* ent = map->GetEntity( sel.entity );
		if( ent->epairs.GetString( KEY_OWNER )[0] != '\0' )
		{
			continue;
		}
		if( IsPrefabAnchor( ent ) && pieceEditPrefab.Icmp( ent->epairs.GetString( KEY_PREFAB ) ) == 0 )
		{
			Status( "A piece can't contain a copy of itself, so that copy stays outside it." );
			continue;
		}
		if( ent->epairs.GetString( "name" )[0] == '\0' )
		{
			ent->epairs.Set( "name", map->GetUniqueEntityName( ent->epairs.GetString( "classname" ) ) );
		}
		ent->epairs.Set( KEY_OWNER, name );
		ent->epairs.Set( KEY_PART, ent->epairs.GetString( "name" ) );
		pieceAdopted.AddUnique( va( "%s|%s", name.c_str(), ent->epairs.GetString( "name" ) ) );
	}
}

// things in copies of pieces that have changes of their own
static int CountOverrides( const idMapFile* map )
{
	int n = 0;
	for( int e = 1; e < map->GetNumEntities(); e++ )
	{
		n += map->GetEntity( e )->epairs.GetString( KEY_OVERRIDES )[0] != '\0' ? 1 : 0;
	}
	const idMapEntity* world = map->GetEntity( 0 );
	for( int p = 0; p < world->GetNumPrimitives(); p++ )
	{
		n += world->GetPrimitive( p )->epairs.GetString( KEY_OVERRIDES )[0] != '\0' ? 1 : 0;
	}
	return n;
}

// after every change: keep copies linked and their overrides recorded
// a Button's or a Screen's face shows its GUI once, over all of it, wherever it is and whatever size it's made
static void FitScreens( Document& doc )
{
	idMapFile* map = doc.Map();
	for( int i = 0; map != NULL && i < doc.selection.Num(); i++ )
	{
		const int e = doc.selection[i].entity;
		idMapEntity* ent = e > 0 && e < map->GetNumEntities() ? map->GetEntity( e ) : NULL;
		if( ent == NULL || ent->GetNumPrimitives() == 0 )
		{
			continue;
		}
		const idDeclEntityDef* def = static_cast<const idDeclEntityDef*>( declManager->FindType( DECL_ENTITYDEF, ent->epairs.GetString( "classname" ), false ) );
		const char* front = def != NULL ? def->dict.GetString( "editor_paint_front" ) : "";
		const idMaterial* material = front[0] != '\0' ? declManager->FindMaterial( front, false ) : NULL;
		if( material == NULL || !material->HasGui() )
		{
			continue;
		}
		for( int p = 0; p < ent->GetNumPrimitives(); p++ )
		{
			if( ent->GetPrimitive( p )->GetType() != idMapPrimitive::TYPE_BRUSH )
			{
				continue;
			}
			idMapBrush* brush = static_cast<idMapBrush*>( ent->GetPrimitive( p ) );
			for( int s = 0; s < brush->GetNumSides(); s++ )
			{
				if( idStr::Icmp( brush->GetSide( s )->GetMaterial(), front ) == 0 )
				{
					FitTexture( brush, s, 1.0f, 1.0f );
				}
			}
		}
	}
}

static void PieceAfterChange( Document& doc )
{
	FitScreens( doc );
	if( doc.Map() == NULL )
	{
		return;
	}
	const int editing = PieceEditingAnchor();
	if( editing >= 0 )
	{
		AdoptIntoEditedPiece( doc, editing );
	}
	const int overridesBefore = CountOverrides( doc.Map() );
	TrackPrefabEdits( doc.Map(), editing >= 0 ? pieceEditing.c_str() : NULL, doc.duplicateRenames, doc.selection.items );
	if( CountOverrides( doc.Map() ) > overridesBefore )
	{
		Help::Event( "piece.override" );
	}
	Help::Event( va( "did:%s", doc.ChangeLabel() ) );
	doc.ValidateSelection();
	if( editing >= 0 )
	{
		UpdatePieceFocus();
	}
}

// piece files written by a change go in its undo step
static void PieceFileWritten( const char* relativePath, bool existedBefore, const idStr& before, const idStr& after )
{
	document.RecordFileWrite( relativePath, existedBefore, before, after );
}

// undo or redo put piece files back: what was read from them is out of date
static void PieceFilesRestored()
{
	if( document.restoredFiles.FindIndex( LevelOrder::FILE_NAME ) >= 0 )
	{
		Levels::FilesRestored();
	}
	if( document.restoredFiles.FindIndex( Pdas::FILE_NAME ) >= 0 )
	{
		Pdas::FilesRestored();
	}
	Anims::FilesRestored( document.restoredFiles );
	if( Import::FilesRestored( document.restoredFiles ) )
	{
		modelViewRebuild = 3;
	}
	ForgetAllPrefabs();
	pieceListDirty = true;
	MaterialFilesRestored();
	Sounds::Refresh();
}

// "Show me" in a lesson: open the dock tab before the slash, make the control after it glow
static void ShowMeFor( const char* target, float seconds )
{
	idStr name = target;
	const int slash = name.Find( '/' );
	if( slash > 0 )
	{
		static const char* modeNames[] = { "build", "paint", "logic", "light", "kits" };
		const idStr mode = name.Left( slash );
		if( mode.Icmp( "gui" ) == 0 )
		{
			ShowGuiPanel();	// "gui/gui:new": a control in the GUI panel
		}
		for( int i = 0; i < ( int )( sizeof( modeNames ) / sizeof( modeNames[0] ) ); i++ )
		{
			if( mode.Icmp( modeNames[i] ) == 0 )
			{
				SetMode( ( editMode_t )i );
			}
		}
		name = name.Right( name.Length() - slash - 1 );
	}
	UI::Highlight( name, seconds );
}

static void ShowMe( const char* target )
{
	ShowMeFor( target, 6.0f );
}

static const char* const toolPages[GIZMO_COUNT] = { "tools/move", "tools/turn", "tools/resize", "tools/cut", "tools/corners", "tools/draw", "tools/paint" };

static void HelpAboutNow( idList<Help::about_t>& about )
{
	auto add = [&]( const char* title, const char* page )
	{
		Help::about_t& a = about.Alloc();
		a.title = title;
		a.page = page;
	};
	const idMapFile* map = document.Map();
	if( map != NULL && document.selection.Num() > 0 && document.SelectionIsValid() )
	{
		const Selection& sel = document.selection[0];
		const idMapEntity* ent = map->GetEntity( sel.entity );
		if( sel.entity > 0 )
		{
			const idDeclEntityDef* def = static_cast<const idDeclEntityDef*>( declManager->FindType( DECL_ENTITYDEF, ent->epairs.GetString( "classname" ), false ) );
			const char* page = HelpPageFor( def );
			if( page != NULL )
			{
				add( va( "%s, which is selected", ent->epairs.GetString( "name", "What's selected" ) ), page );
			}
			idDict args = ent->epairs;
			if( def != NULL )
			{
				args.SetDefaults( &def->dict );
			}
			if( Rules::WhenWords( args ).Length() > 0 )
			{
				add( "What it does, and when", "things/rules" );
			}
		}
		else if( document.selection.IsFaces() )
		{
			add( "The face that's selected", "cards/material" );
		}
		else if( sel.primitive >= 0 )
		{
			const bool curve = ent->GetPrimitive( sel.primitive )->GetType() == idMapPrimitive::TYPE_PATCH;
			add( curve ? "The curve that's selected" : "The brush that's selected", curve ? "cards/curve" : "cards/brushes" );
		}
	}
	if( IsPlaying() )
	{
		add( "Playing", "play/playing" );
	}
	else if( gizmoMode >= 0 && gizmoMode < GIZMO_COUNT )
	{
		add( va( "The tool in your hand: %s", ToolInfo( gizmoMode ).label ), toolPages[gizmoMode] );
	}
}

static void OpenHelpPage( const char* page )
{
	Help::Open( page );
}

// a level just opened: bring its copies up to date with their pieces
static void SyncPiecesOnOpen()
{
	pieceEditing.Clear();
	view.focusOwners.Clear();
	document.afterChange = PieceAfterChange;
	document.beforeSave = Cutscene::FinishPose;
	if( !document.IsOpen() )
	{
		return;
	}
	bool pieces = false;
	for( int i = 1; i < document.Map()->GetNumEntities() && !pieces; i++ )
	{
		pieces = IsPrefabAnchor( document.Map()->GetEntity( i ) );
	}
	if( !pieces )
	{
		return;		// keeping a copy of a big level for undo takes a second
	}
	document.BeginChange( "Update pieces" );
	const int changed = SyncPrefabs( document.Map() );
	if( changed > 0 )
	{
		document.EndChange();
		Status( "Copies of pieces were updated to match their pieces" );
	}
	else
	{
		document.CancelChange();
	}
}

static void PlacePiece( const char* name, const idVec3& point )
{
	if( !document.IsOpen() )
	{
		return;
	}
	document.BeginChange( va( "Add %s", name ) );
	const int anchor = PlacePrefab( document.Map(), name, point, mat3_identity );
	if( anchor < 0 )
	{
		document.CancelChange();
		Status( va( "The piece \"%s\" couldn't be read", name ) );
		return;
	}
	idList<Selection> items;
	PieceItems( document.Map(), anchor, items );
	SelectItems( items, false );
	document.EndChange();
	Help::Event( "piece.placed" );
}

static void RefreshPieceList()
{
	if( pieceListDirty )
	{
		ListPrefabs( pieceNames );
		pieceListDirty = false;
	}
}

static idStr CleanPieceName( const char* text )
{
	idStr name;
	for( const char* c = text; *c != '\0'; c++ )
	{
		const char ch = idStr::ToLower( *c );
		if( ( ch >= 'a' && ch <= 'z' ) || ( ch >= '0' && ch <= '9' ) || ch == '_' || ch == '-' )
		{
			name += ch;
		}
		else if( ch == ' ' && name.Length() > 0 && name[name.Length() - 1] != '_' )
		{
			name += '_';
		}
	}
	name.StripTrailing( '_' );
	return name;
}

static void DrawMakePieceDialog()
{
	if( pieceMakeRequest )
	{
		pieceMakeRequest = false;
		pieceMakeName[0] = '\0';
		ImGui::OpenPopup( "Make a piece" );
	}
	ImGui::SetNextWindowSize( ImVec2( 420.0f * UI::Scale(), 0.0f ) );
	if( !ImGui::BeginPopupModal( "Make a piece", NULL, ImGuiWindowFlags_NoResize ) )
	{
		return;
	}
	UI::Hint( "The selection becomes a piece you can place again and again from Kits > My pieces. Every copy stays linked: change the piece and they all change." );
	ImGui::Spacing();
	UI::FieldLabel( "Name" );
	if( ImGui::IsWindowAppearing() )
	{
		ImGui::SetKeyboardFocusHere();
	}
	ImGui::SetNextItemWidth( -FLT_MIN );
	const bool enter = ImGui::InputText( "##piecename", pieceMakeName, sizeof( pieceMakeName ), ImGuiInputTextFlags_EnterReturnsTrue );
	const idStr name = CleanPieceName( pieceMakeName );
	RefreshPieceList();
	const bool taken = name.Length() > 0 && pieceNames.FindIndex( name ) >= 0;
	if( taken )
	{
		ImGui::TextColored( UI::Warn(), ICON_WARNING "  There's already a piece called \"%s\"", name.c_str() );
	}
	else if( name.Length() > 0 && name != pieceMakeName )
	{
		ImGui::TextDisabled( "Saved as \"%s\"", name.c_str() );
	}
	ImGui::Spacing();
	const bool ok = name.Length() > 0 && !taken;
	ImGui::BeginDisabled( !ok );
	if( ( UI::ColorButton( ICON_OK "  Make piece", UI::Accent(), ImVec2( 140.0f * UI::Scale(), 0 ) ) || enter ) && ok )
	{
		idBounds bounds;
		idVec3 origin = PlacementPoint();
		if( document.SelectionBounds( bounds ) )
		{
			origin = SnapToGrid( idVec3( ( bounds[0].x + bounds[1].x ) * 0.5f, ( bounds[0].y + bounds[1].y ) * 0.5f, bounds[0].z ) );
		}
		idStr error;
		document.BeginChange( "Make piece" );
		const int anchor = MakePrefab( document, name, origin, error );
		if( anchor >= 0 )
		{
			idList<Selection> items;
			PieceItems( document.Map(), anchor, items );
			SelectItems( items, false );
			document.EndChange();
			Status( va( "Made the piece \"%s\". Place more from Kits > My pieces.", name.c_str() ) );
			Help::Event( "piece.made" );
		}
		else
		{
			document.CancelChange();
			Status( error.c_str() );
		}
		pieceListDirty = true;
		ImGui::CloseCurrentPopup();
	}
	ImGui::EndDisabled();
	ImGui::SameLine();
	if( ImGui::Button( "Cancel" ) || ImGui::IsKeyPressed( ImGuiKey_Escape ) )
	{
		ImGui::CloseCurrentPopup();
	}
	ImGui::EndPopup();
}

static void DrawPieceTiles()
{
	RefreshPieceList();
	const bool canMake = document.IsOpen() && !document.selection.IsEmpty() && !document.selection.IsFaces() && !IsEditingPiece();
	if( UI::ToolTile( "makepiece", ICON_PLUS, "Make piece", false, "Make a piece from what's selected: save it to place again and again. Every copy stays linked, so changing the piece changes them all.", canMake, dockTile ) )
	{
		pieceMakeRequest = true;
	}
	for( int i = 0; i < pieceNames.Num(); i++ )
	{
		ImGui::SameLine();
		idStr label = pieceNames[i];
		label.StripPath();
		if( UI::ToolTile( va( "piece:%s", pieceNames[i].c_str() ), ICON_MODE_KITS, label, false, va( "Your piece \"%s\".\nClick to add a copy in the middle of the view, or drag it in.", pieceNames[i].c_str() ), document.IsOpen(), dockTile ) )
		{
			PlacePiece( pieceNames[i], PlacementPoint() );
		}
		DragOut( -1, va( "piece:%s", pieceNames[i].c_str() ) );
	}
}

static int CountCopies( const char* prefab )
{
	int copies = 0;
	const idMapFile* map = document.Map();
	for( int e = 1; map != NULL && e < map->GetNumEntities(); e++ )
	{
		copies += ( IsPrefabAnchor( map->GetEntity( e ) ) && idStr::Icmp( map->GetEntity( e )->epairs.GetString( KEY_PREFAB ), prefab ) == 0 ) ? 1 : 0;
	}
	return copies;
}

static const char* OverrideLabel( const idStr& key )
{
	if( key == "brush" )
	{
		return "Shape and paint";
	}
	if( key == "origin" )
	{
		return "Position";
	}
	if( key == "angle" || key == "rotation" )
	{
		return "Facing";
	}
	if( key == KEY_REMOVED )
	{
		return "Deleted parts";
	}
	if( key == "_color" )
	{
		return "Colour";
	}
	if( key == "light_radius" )
	{
		return "Reach";
	}
	return key.c_str();
}

// the whole copy of a piece is selected: what to do with it. False when it isn't.
static bool DrawPieceInspector()
{
	idMapFile* map = document.Map();
	if( map == NULL )
	{
		return false;
	}
	const Selection primary = document.selection.Primary();
	if( primary.primitive >= 0 || primary.entity <= 0 || !IsPrefabAnchor( map->GetEntity( primary.entity ) ) )
	{
		return false;
	}
	const int anchor = primary.entity;
	idList<Selection> items;
	PieceItems( map, anchor, items );
	for( int i = 0; i < items.Num(); i++ )
	{
		if( !document.selection.Contains( items[i] ) )
		{
			return false;
		}
	}
	if( items.Num() != document.selection.Num() )
	{
		return false;
	}

	idMapEntity* ent = map->GetEntity( anchor );
	const idStr prefab = ent->epairs.GetString( KEY_PREFAB );
	DrawInspectorHeader( ICON_MODE_KITS, ent->epairs.GetString( "name" ), va( "A copy of the piece \"%s\"", prefab.c_str() ),
						 "Copies stay linked to their piece: change the piece and every copy changes. Double-click part of it to change that part in this copy only." );

	if( UI::BeginCard( "piececard", ICON_MODE_KITS, "Piece" ) )
	{
		const int copies = CountCopies( prefab );
		ImGui::TextDisabled( copies == 1 ? "The only copy in this level" : "%d copies in this level", copies );
		ImGui::Spacing();
		const bool nested = ent->epairs.GetString( KEY_OWNER )[0] != '\0';
		ImGui::BeginDisabled( nested || IsEditingPiece() );
		if( UI::ColorButton( ICON_DRAW "  Edit piece", UI::Accent(), ImVec2( -FLT_MIN, 0 ) ) )
		{
			StartPieceEdit( anchor );
			ImGui::EndDisabled();
			UI::EndCard();
			return true;
		}
		ImGui::EndDisabled();
		UI::Tip( "Change the piece right here, with the rest of the level as ghosts. When you're done, save to every copy or to this copy only." );
		if( ImGui::Button( ICON_OPEN "  Open on its own", ImVec2( -FLT_MIN, 0 ) ) )
		{
			OpenMap( PrefabMapName( prefab ) );
			UI::EndCard();
			return true;
		}
		UI::Tip( "Open the piece by itself, like a small level. Copies everywhere update the next time their level opens." );

		// what this copy does differently
		int changed = 0;
		for( int i = 0; i < items.Num(); i++ )
		{
			idStrList keys;
			GetOverrides( map, items[i], keys );
			changed += keys.Num() > 0 ? 1 : 0;
		}
		idStrList removed;
		{
			idStr word;
			const char* list = ent->epairs.GetString( KEY_REMOVED );
			for( const char* c = list; ; c++ )
			{
				if( *c == ' ' || *c == '\0' )
				{
					if( word.Length() > 0 )
					{
						removed.Append( word );
						word.Clear();
					}
					if( *c == '\0' )
					{
						break;
					}
					continue;
				}
				word += *c;
			}
		}
		ImGui::Spacing();
		if( changed > 0 || removed.Num() > 0 )
		{
			ImGui::TextColored( UI::Accent(), "\xe2\x97\x8f" );
			ImGui::SameLine();
			ImGui::TextWrapped( "This copy differs from its piece: %d %s changed%s.", changed, changed == 1 ? "thing" : "things",
								removed.Num() > 0 ? va( ", %d %s deleted", removed.Num(), removed.Num() == 1 ? "part" : "parts" ) : "" );
			if( ImGui::Button( ICON_UNDO "  Revert all" ) )
			{
				document.BeginChange( "Revert copy" );
				for( int i = 0; i < items.Num(); i++ )
				{
					GetOverrides( map, items[i], removed );
					if( removed.Num() > 0 && !( items[i].entity == anchor && items[i].primitive < 0 ) )
					{
						RevertOverrides( map, items[i] );
						PieceItems( map, anchor, items );
					}
				}
				RevertOverrides( map, Selection( anchor ) );
				document.EndChange();
				PieceItems( map, FindAnchor( map, ent->epairs.GetString( "name" ) ), items );
				SelectItems( items, false );
				Status( "This copy matches its piece again" );
				UI::EndCard();
				return true;
			}
			UI::Tip( "Throw away this copy's own changes, so it matches the piece" );
			ImGui::SameLine();
			ImGui::BeginDisabled( nested );
			if( ImGui::Button( ICON_SPARKLES "  Apply to all copies" ) )
			{
				idStr error;
				document.BeginChange( "Apply to piece" );
				const bool ok = WritePrefabFromCopy( map, anchor, error );
				document.EndChange();
				document.ValidateSelection();
				Status( ok ? va( "The piece \"%s\" now looks like this copy, and so do the others", prefab.c_str() ) : error.c_str() );
				pieceListDirty = true;
				ImGui::EndDisabled();
				UI::EndCard();
				return true;
			}
			ImGui::EndDisabled();
			UI::Tip( "Make the piece itself look like this copy, so every copy changes to match" );
		}
		else
		{
			ImGui::TextDisabled( ICON_OK "  Matches its piece" );
		}
		ImGui::Spacing();
		ImGui::BeginDisabled( nested );
		if( ImGui::Button( ICON_UNGROUP "  Unlink" ) )
		{
			document.BeginChange( "Unlink piece" );
			UnlinkPiece( map, anchor );
			document.selection.Clear();
			document.EndChange();
			Status( "That copy is ordinary level things now, no longer linked to its piece" );
			ImGui::EndDisabled();
			UI::EndCard();
			return true;
		}
		ImGui::EndDisabled();
		UI::Tip( "Turn this copy into ordinary things, no longer linked to the piece" );
	}
	UI::EndCard();

	DrawPlacementCard();
	return true;
}

// one part of a copy is selected: say so, and what this copy changes about it
static void DrawPartCard()
{
	idMapFile* map = document.Map();
	const Selection primary = document.selection.Primary();
	if( map == NULL || primary.IsEmpty() || primary.IsFace() )
	{
		return;
	}
	const Selection item = primary.entity > 0 ? Selection( primary.entity ) : primary;
	idList<int> chain;
	AnchorChain( map, item, chain );
	if( chain.Num() == 0 )
	{
		return;
	}
	const idMapEntity* owner = map->GetEntity( chain[0] );
	const idStr prefab = owner->epairs.GetString( KEY_PREFAB );
	const bool editingThis = IsEditingPiece() && chain.FindIndex( PieceEditingAnchor() ) >= 0;

	if( UI::BeginCard( "partcard", ICON_MODE_KITS, "Piece" ) )
	{
		if( editingThis )
		{
			ImGui::TextWrapped( "Part of the piece \"%s\" you're editing. Save it to every copy or to this copy only, above the view.", pieceEditPrefab.c_str() );
			UI::EndCard();
			return;
		}
		ImGui::TextWrapped( "Part of %s, a copy of the piece \"%s\".", owner->epairs.GetString( "name" ), prefab.c_str() );
		idStrList keys;
		GetOverrides( map, item, keys );
		if( keys.Num() == 0 )
		{
			UI::Hint( "Change it and the change is this copy's alone; it's then marked here, with a way to undo it or give it to every copy." );
		}
		else
		{
			ImGui::Spacing();
			ImGui::TextDisabled( "Changed in this copy only:" );
			for( int i = 0; i < keys.Num(); i++ )
			{
				ImGui::TextColored( UI::Accent(), "\xe2\x97\x8f" );
				ImGui::SameLine();
				ImGui::TextUnformatted( OverrideLabel( keys[i] ) );
			}
			if( ImGui::Button( ICON_UNDO "  Revert" ) )
			{
				const idStr name = item.entity > 0 ? map->GetEntity( item.entity )->epairs.GetString( "name" ) : "";
				document.BeginChange( "Revert part" );
				RevertOverrides( map, item );
				document.EndChange();
				document.ValidateSelection();
				Status( "Back to the piece's version" );
			}
			UI::Tip( "Back to how the piece has it" );
			ImGui::SameLine();
			if( ImGui::Button( ICON_SPARKLES "  Apply to all copies" ) )
			{
				idStr error;
				document.BeginChange( "Apply to piece" );
				const bool ok = ApplyOverridesToPiece( map, item, error );
				document.EndChange();
				document.ValidateSelection();
				Status( ok ? va( "Every copy of \"%s\" has this change now", prefab.c_str() ) : error.c_str() );
			}
			UI::Tip( "Put this change into the piece itself, so every copy gets it" );
		}
	}
	UI::EndCard();
}

// while editing a piece in place: what's going on, and the way out
static void DrawPieceEditBanner( const ImGuiDockNode* central )
{
	if( pieceEditing.Length() > 0 && !IsEditingPiece() )
	{
		// its copy went (undone past the start, say)
		pieceEditing.Clear();
		view.focusOwners.Clear();
	}
	if( !IsEditingPiece() )
	{
		return;
	}
	const float pad = 10.0f * UI::Scale();
	// below the view bar, so the two never overlap however narrow the view
	if( BeginOverlay( "##piece_banner", ImVec2( central->Pos.x + central->Size.x * 0.5f, central->Pos.y + pad + ImGui::GetFrameHeight() + 34.0f * UI::Scale() ), ImVec2( 0.5f, 0.0f ), 10.0f * UI::Scale() ) )
	{
		ImGui::AlignTextToFramePadding();
		ImGui::TextColored( UI::Accent(), ICON_MODE_KITS );
		ImGui::SameLine();
		ImGui::Text( "Editing the piece \"%s\"", pieceEditPrefab.c_str() );
		ImGui::SameLine( 0.0f, 12.0f * UI::Scale() );
		if( UI::ColorButton( ICON_OK "  Save to every copy", UI::Good() ) )
		{
			FinishPieceEdit( PIECE_SAVE_ALL );
		}
		UI::Tip( "Change the piece itself: every copy of it, in every level, gets this. Undo puts the old piece back." );
		ImGui::SameLine();
		if( UI::ColorButton( ICON_SELECT "  Save to this copy", UI::Accent() ) )
		{
			FinishPieceEdit( PIECE_SAVE_COPY );
		}
		UI::Tip( "Keep these changes in this copy only. The piece and its other copies stay as they are; the Inspector marks what this copy does differently." );
		ImGui::SameLine();
		if( ImGui::Button( ICON_CLOSE "  Cancel" ) )
		{
			FinishPieceEdit( PIECE_CANCEL );
		}
		UI::Tip( "Undo what you changed and leave the piece as it was" );
	}
	EndOverlay();
}

/*
===============================================================================

	Models (see EditorImport.h)

	A model comes in by dragging its file onto the window, from Kits >
	Bring in a model, or by saving it into the project's import folder. It's
	placed as a "Static detail" thing whose model is the imported file. Its
	source is watched, so saving it again in Blender updates it here (and in a
	paused game) a moment later.

===============================================================================
*/

static bool			modelImportRequest = false;
static char			modelImportPath[1024] = "";
static bool			modelImportPlace = true;
static idStr		modelImportError;
static idStr		modelDropPending;				// a dropped file waiting for the mouse to be over the view
static idStr		soundDropPending;

// the size a model comes out at in the level
static bool ModelBounds( const char* modelPath, idBounds& bounds )
{
	idRenderModel* model = renderModelManager->FindModel( modelPath );
	if( model == NULL || model->IsDefaultModel() )
	{
		return false;
	}
	bounds = model->Bounds();
	return !bounds.IsCleared();
}

// a "Static detail" thing showing the model, standing on the point
static void PlaceModel( const char* name, const idVec3& point )
{
	const Import::model_t* m = Import::FindByName( name );
	if( m == NULL || !document.IsOpen() )
	{
		return;
	}
	idVec3 origin = point;
	idBounds bounds;
	if( ModelBounds( m->model, bounds ) )
	{
		origin.z -= bounds[0].z;	// its lowest point on the floor
	}
	idDict keys;
	keys.Set( "model", m->model );
	keys.Set( "name", document.Map()->GetUniqueEntityName( m->name ) );
	document.BeginChange( va( "Add %s", m->name.c_str() ) );
	// one that came with animations can play them, and stands the way it idles when it has one for that
	idMapEntity made;
	made.epairs = keys;
	made.epairs.Set( "classname", "func_static" );
	if( m->animations.Num() > 0 )
	{
		const idStr idle = Anims::IdleOf( m->animations );
		if( idle.Length() > 0 )
		{
			made.epairs.Set( "start_anim", idle );
		}
		Anims::MakePlayable( &made );
	}
	const idStr classname = made.epairs.GetString( "classname" );
	document.AddEntity( classname, origin, &made.epairs );
	if( m->animations.Num() > 0 )
	{
		Status( va( "%s has %d animation%s: pick what it does in its Animation card", m->name.c_str(), m->animations.Num(), m->animations.Num() == 1 ? "" : "s" ) );
	}
	Help::Event( "model.placed" );
}

static bool ImportModel( const char* osPath, bool place, bool atMouse )
{
	idStr name, message;
	const int before = Import::Models().Num();
	if( !Import::ImportFile( osPath, name, message ) )
	{
		Status( message );
		modelImportError = message;
		return false;
	}
	modelImportError.Clear();
	modelViewRebuild = 3;
	Status( message );
	Help::Event( Import::Models().Num() > before ? "model.imported" : "model.updated" );
	if( place && document.IsOpen() )
	{
		const ImGuiIO& io = ImGui::GetIO();
		PlaceModel( name, atMouse ? PlacementPointAt( io.MousePos.x, io.MousePos.y ) : PlacementPoint() );
	}
	return true;
}

// Daedalus' own jointed figure, for trying animations with. It's copied into the project's import
// folder, so it's the project's own from then on, like any model saved there
static void PracticeFigure()
{
	const char* const name = "practice_figure";
	const Import::model_t* m = Import::FindByName( name );
	if( m != NULL )
	{
		if( document.IsOpen() )
		{
			PlaceModel( name, PlacementPoint() );
		}
		return;
	}
	void* data = NULL;
	const int length = fileSystem->ReadFile( "editor/samples/figure.glb", &data );
	if( data == NULL || length <= 0 )
	{
		Status( "The practice figure is missing from this copy of Daedalus (editor/samples/figure.glb)." );
		return;
	}
	const idStr path = Import::ImportFolder() + "/" + name + ".glb";
	const bool written = fileSystem->WriteFile( va( "import/%s.glb", name ), data, length, "fs_basepath" ) == length;
	fileSystem->FreeFile( data );
	if( !written )
	{
		Status( "Couldn't write the practice figure into the import folder." );
		return;
	}
	ImportModel( path, true, false );
}

static void EditorCharacterChanged_f( const idCmdArgs& args )
{
	Import::CharacterChanged( args.Argv( 1 ) );
	modelViewRebuild = 3;
}

static void EditorPracticeFigure_f( const idCmdArgs& args )
{
	PracticeFigure();
}

// a file dropped on the window: pictures become materials, models come in as models
static void FileDropped( const char* osPath )
{
	if( Materials::IsPictureFile( osPath ) )
	{
		Materials::QueueDroppedPicture( osPath );
	}
	else
	{
		Import::QueueDroppedFile( osPath );
	}
}

// once a frame: sources that changed, files saved into the import folder, files dropped on the window
static void ModelsUpdate()
{
	if( Import::Poll() )
	{
		modelViewRebuild = 3;
		Help::Event( "model.updated" );
	}
	if( modelViewRebuild > 0 )
	{
		// the models reload at the start of a frame (reloadModels), so rebuild for a few frames
		modelViewRebuild--;
		view.Rebuild();
	}

	idStr dropped;
	while( Import::TakeDroppedFile( dropped ) )
	{
		if( Sys_IsFolder( dropped.c_str() ) == FOLDER_YES )
		{
			AddGamesFolder( dropped );
			continue;
		}
		if( Sounds::IsSoundFile( dropped ) )
		{
			soundDropPending = dropped;
			continue;
		}
		if( Gui::IsFontFile( dropped ) )
		{
			idStr message;
			Gui::ImportFont( dropped, message );
			Status( message );
			continue;
		}
		if( !Import::IsModelFile( dropped ) )
		{
			Status( "Drop .glb, .gltf, .fbx or .obj models, .wav or .ogg sounds, .ttf or .otf fonts, or .png, .jpg or .tga pictures to make materials." );
			continue;
		}
		// dropped on the view: place it where it landed (the mouse position arrives with the next events)
		modelDropPending = dropped;
	}
	if( modelDropPending.Length() > 0 && !IsPlaying() )
	{
		const bool overPanel = ImGui::IsWindowHovered( ImGuiHoveredFlags_AnyWindow );
		ImportModel( modelDropPending, document.IsOpen(), !overPanel && !planView );
		modelDropPending.Clear();
	}
	if( soundDropPending.Length() > 0 && !IsPlaying() )
	{
		// dropped on the view: a speaker where it landed; on a panel: just brought in
		const bool overPanel = ImGui::IsWindowHovered( ImGuiHoveredFlags_AnyWindow );
		ImportSound( soundDropPending, document.IsOpen() && !overPanel && !planView, true );
		soundDropPending.Clear();
	}
}

static void DrawImportDialog()
{
	if( modelImportRequest )
	{
		modelImportRequest = false;
		modelImportError.Clear();
		ImGui::OpenPopup( "Bring in a model" );
	}
	ImGui::SetNextWindowSize( ImVec2( 520.0f * UI::Scale(), 0.0f ) );
	if( !ImGui::BeginPopupModal( "Bring in a model", NULL, ImGuiWindowFlags_NoResize ) )
	{
		return;
	}
	UI::Hint( "Bring in a model: a .glb or .gltf (glTF 2), an .fbx or an .obj file, from Blender, an asset store or anywhere else. Its pictures and materials come with it.\n"
			  "Or a sound: a .wav or .ogg file. Placed, it gets a speaker that plays it." );
	ImGui::Spacing();
	UI::FieldLabel( "File" );
	ImGui::SetNextItemWidth( -FLT_MIN - 90.0f * UI::Scale() );
	const bool enter = ImGui::InputTextWithHint( "##modelpath", "Paste or type where the file is", modelImportPath, sizeof( modelImportPath ), ImGuiInputTextFlags_EnterReturnsTrue );
	ImGui::SameLine();
	if( ImGui::Button( ICON_OPEN "  Browse", ImVec2( 84.0f * UI::Scale(), 0 ) ) )
	{
		idStr path;
		if( Import::BrowseForModel( path ) )
		{
			idStr::Copynz( modelImportPath, path.c_str(), sizeof( modelImportPath ) );
		}
		else
		{
			modelImportError = "No file window is available here: paste the file's path, or drag the file onto the editor.";
		}
	}
	ImGui::Checkbox( "Place it in the level", &modelImportPlace );
	if( modelImportError.Length() > 0 )
	{
		ImGui::TextColored( UI::Warn(), ICON_WARNING );
		ImGui::SameLine();
		ImGui::PushTextWrapPos( 0.0f );
		ImGui::TextUnformatted( modelImportError.c_str() );
		ImGui::PopTextWrapPos();
	}

	ImGui::Spacing();
	ImGui::Separator();
	ImGui::Spacing();
	ImGui::TextUnformatted( ICON_INFO "  Two quicker ways" );
	UI::Hint( "Drag a model file from your desktop onto the editor: it lands where you drop it.\n"
			  "Or save models into your project's import folder: they come in by themselves, and every time you save them again they update in the editor." );
	if( ImGui::Button( ICON_OPEN "  Open the import folder" ) )
	{
		Import::ShowFolder( Import::ImportFolder() );
	}
	UI::Tip( Import::ImportFolder().c_str() );
	ImGui::SameLine();
	if( ImGui::Button( ICON_PLUS "  Practice figure" ) )
	{
		PracticeFigure();
		ImGui::CloseCurrentPopup();
	}
	UI::Mark( "practice_figure" );
	UI::Tip( "No character of your own yet? A wooden figure that stands, walks, waves and nods, to try things with" );

	ImGui::Spacing();
	idStr path = modelImportPath;
	path.StripLeading( ' ' );
	path.StripTrailingWhitespace();
	path.StripLeading( '"' );
	path.StripTrailing( '"' );
	const bool ok = path.Length() > 0;
	ImGui::BeginDisabled( !ok );
	if( ( UI::ColorButton( ICON_OK "  Bring it in", UI::Accent(), ImVec2( 140.0f * UI::Scale(), 0 ) ) || enter ) && ok )
	{
		if( Sounds::IsSoundFile( path ) ? ImportSound( path, modelImportPlace, false ) : ImportModel( path, modelImportPlace, false ) )
		{
			modelImportPath[0] = '\0';
			ImGui::CloseCurrentPopup();
		}
	}
	ImGui::EndDisabled();
	ImGui::SameLine();
	if( ImGui::Button( "Cancel" ) || ImGui::IsKeyPressed( ImGuiKey_Escape ) )
	{
		ImGui::CloseCurrentPopup();
	}
	ImGui::EndPopup();
}

// a speaker playing the sound, standing on the point
static void PlaceSound( const char* name, const idVec3& point )
{
	const Sounds::sound_t* snd = Sounds::Find( name );
	if( snd == NULL || !document.IsOpen() )
	{
		return;
	}
	idDict keys;
	keys.Set( "s_shader", Sounds::ShaderName( snd->name ) );
	keys.Set( "name", document.Map()->GetUniqueEntityName( snd->name ) );
	document.BeginChange( va( "Add %s", snd->name.c_str() ) );
	document.AddEntity( "speaker", point + idVec3( 0.0f, 0.0f, 16.0f ), &keys );
	Help::Event( "sound.placed" );
}

// a sound file brought in; with forEntity, that thing plays it
static bool ImportSound( const char* osPath, bool place, bool atMouse, idMapEntity* forEntity )
{
	const idStr name = Sounds::NameFromFile( osPath );
	idStr message, before, after;
	bool existed = false;
	const bool recordUndo = document.IsOpen() && !document.IsChangeOpen();
	if( recordUndo )
	{
		document.BeginChange( va( "Bring in %s", name.c_str() ) );
	}
	if( !Sounds::Import( osPath, name, message, existed, &before, &after ) )
	{
		if( recordUndo )
		{
			document.CancelChange();
		}
		Status( message );
		modelImportError = message;
		return false;
	}
	if( recordUndo )
	{
		if( before != after )
		{
			document.RecordFileWrite( Sounds::FilePath( name ), existed, before, after );
		}
		if( forEntity != NULL )
		{
			forEntity->epairs.Set( "s_shader", Sounds::ShaderName( name ) );
		}
		document.EndChange();
	}
	else if( forEntity != NULL )
	{
		forEntity->epairs.Set( "s_shader", Sounds::ShaderName( name ) );
	}
	modelImportError.Clear();
	Status( message );
	Help::Event( existed ? "sound.updated" : "sound.imported" );
	if( place && forEntity == NULL && document.IsOpen() )
	{
		const ImGuiIO& io = ImGui::GetIO();
		PlaceSound( name, atMouse ? PlacementPointAt( io.MousePos.x, io.MousePos.y ) : PlacementPoint() );
	}
	return true;
}

static int CountSoundTiles()
{
	return Sounds::List().Num();
}

static void DrawSoundTiles()
{
	const idList<Sounds::sound_t>& list = Sounds::List();
	for( int i = 0; i < list.Num(); i++ )
	{
		if( i > 0 )
		{
			ImGui::SameLine();
		}
		const idStr tip = va( "The sound \"%s\" (%.1f s).\nClick to add a speaker playing it in the middle of the view, or drag it in.", list[i].name.c_str(), list[i].seconds );
		if( UI::ToolTile( va( "sound:%s", list[i].name.c_str() ), ICON_PLAY, list[i].name, false, tip, document.IsOpen(), dockTile ) )
		{
			PlaceSound( list[i].name, PlacementPoint() );
		}
		DragOut( -1, va( "sound:%s", list[i].name.c_str() ) );
	}
}

static int CountModelTiles()
{
	return 1 + Import::Models().Num();
}

static void DrawModelTiles()
{
	if( UI::ToolTile( "importmodel", ICON_OPEN, "Bring in", false, "Bring in a model (.glb, .gltf, .fbx or .obj) from Blender or anywhere else.\nYou can also drag a model file onto the editor, or save it into the project's import folder.", true, dockTile ) )
	{
		modelImportRequest = true;
	}
	const idList<Import::model_t>& models = Import::Models();
	for( int i = 0; i < models.Num(); i++ )
	{
		ImGui::SameLine();
		const idStr tip = va( "The model \"%s\".\nClick to add one in the middle of the view, or drag it in.", models[i].name.c_str() );
		if( UI::ToolTile( va( "model:%s", models[i].name.c_str() ), ICON_SHAPE_BOX, models[i].name, false, tip, document.IsOpen(), dockTile ) )
		{
			PlaceModel( models[i].name, PlacementPoint() );
		}
		DragOut( -1, va( "model:%s", models[i].name.c_str() ) );
	}
}

/*
	A model's settings (its size, turn and ragdoll) are files of the project, so undo has to
	put those back; Import::FilesRestored then brings the model in again to match them.
*/
struct modelFile_t
{
	idStr	path;
	bool	existed;
	idStr	text;
};

static bool ReadTextFile( const char* path, idStr& text )
{
	char* buffer = NULL;
	text.Clear();
	if( fileSystem->ReadFile( path, ( void** )&buffer ) < 0 || buffer == NULL )
	{
		return false;
	}
	text = buffer;
	fileSystem->FreeFile( buffer );
	return true;
}

static void ModelFilesBefore( const char* name, idList<modelFile_t>& files )
{
	idStrList paths;
	Import::SettingsFiles( name, paths );
	for( int i = 0; i < paths.Num(); i++ )
	{
		modelFile_t& file = files.Alloc();
		file.path = paths[i];
		file.existed = ReadTextFile( file.path, file.text );
	}
}

// into the change that's open: true when any of them changed
static bool ModelFilesAfter( const idList<modelFile_t>& files )
{
	bool any = false;
	for( int i = 0; i < files.Num(); i++ )
	{
		idStr now;
		if( ReadTextFile( files[i].path, now ) && ( !files[i].existed || now.Cmp( files[i].text ) != 0 ) )
		{
			document.RecordFileWrite( files[i].path, files[i].existed, files[i].text, now );
			any = true;
		}
	}
	return any;
}

static bool FinishModelSetting( const idList<modelFile_t>& files, bool ok, const char* message )
{
	if( ok && ModelFilesAfter( files ) )
	{
		document.EndChange();
	}
	else
	{
		document.CancelChange();
	}
	Status( message );
	modelViewRebuild = 3;
	return ok;
}

static bool SetModelMadeIn( const char* modelName, Import::madeIn_t madeIn, float customScale )
{
	const idStr name = modelName;
	idStr message;
	idList<modelFile_t> files;
	document.BeginChange( "Model size" );
	ModelFilesBefore( name, files );
	const bool ok = Import::SetMadeIn( name, madeIn, customScale, message );
	common->Printf( "%s\n", message.c_str() );
	Help::Event( "model.size" );
	return FinishModelSetting( files, ok, message );
}

static bool SetModelTurn( const char* modelName, float degrees )
{
	const idStr name = modelName;
	idStr message;
	idList<modelFile_t> files;
	document.BeginChange( "Turn the model" );
	ModelFilesBefore( name, files );
	const bool ok = Import::SetTurn( name, degrees, message );
	common->Printf( "%s\n", message.c_str() );
	return FinishModelSetting( files, ok, message );
}

// the Model card, for things showing a model file
// make a model's thing a ragdoll, or a plain model again
static bool SetRagdoll( idMapEntity* ent, const Import::model_t* m, bool on )
{
	idStr message;
	const idStr name = m->name;
	document.BeginChange( on ? "Make ragdoll" : "Not a ragdoll" );
	idList<modelFile_t> files;
	ModelFilesBefore( name, files );
	if( on && !Import::MakeRagdoll( name, message ) )
	{
		document.CancelChange();
		Status( message );
		return false;
	}
	m = Import::FindByName( name );		// MakeRagdoll may have updated the model list
	if( m == NULL )
	{
		document.CancelChange();
		return false;
	}
	ModelFilesAfter( files );
	if( on )
	{
		ent->epairs.Set( "classname", Import::RagdollClass( m->name ) );
		ent->epairs.Set( "model", Import::RagdollName( m->name ) );
		const char* const stands[] = { "start_anim", "anim", "mins", "maxs" };
		for( int i = 0; i < 4; i++ )
		{
			ent->epairs.Delete( stands[i] );
		}
	}
	else
	{
		ent->epairs.Set( "classname", "func_static" );
		ent->epairs.Set( "model", m->model );
		ent->epairs.Delete( "nodrop" );
		if( m->animations.Num() > 0 )
		{
			const idStr idle = Anims::IdleOf( m->animations );
			if( idle.Length() > 0 )
			{
				ent->epairs.Set( "start_anim", idle );
			}
			Anims::MakePlayable( ent );
		}
	}
	document.EndChange();
	Status( on ? message.c_str() : va( "%s is a plain model again", ent->epairs.GetString( "name" ) ) );
	Help::Event( "model.ragdoll" );
	return true;
}

static void DrawModelCard( idMapEntity* ent )
{
	const idStr modelPath = ent->epairs.GetString( "model" );
	const Import::model_t* m = Import::FindByModel( modelPath );
	if( !UI::BeginCard( "model", ICON_SHAPE_BOX, "Model", "The model this thing shows. Models brought in update by themselves when their file is saved again." ) )
	{
		UI::EndCard();
		return;
	}

	idBounds bounds;
	const bool haveBounds = ModelBounds( m != NULL ? m->model.c_str() : modelPath.c_str(), bounds );
	if( m == NULL )
	{
		UI::FieldLabel( "File" );
		ImGui::TextUnformatted( modelPath.c_str() );
		if( !haveBounds )
		{
			ImGui::TextColored( UI::Warn(), ICON_WARNING "  This model file can't be found." );
		}
		UI::EndCard();
		return;
	}

	UI::FieldLabel( "Name" );
	ImGui::TextUnformatted( m->name.c_str() );

	// how big it is, in meters and game units
	if( haveBounds )
	{
		const idVec3 size = bounds[1] - bounds[0];
		UI::FieldLabel( "Size" );
		ImGui::Text( "%.2f x %.2f x %.2f m", size.x * 0.0254f, size.y * 0.0254f, size.z * 0.0254f );
		UI::Tip( va( "%.0f x %.0f x %.0f game units (1 unit is an inch; the player is about 1.8 m tall)", size.x, size.y, size.z ) );
	}

	// what it was made in sets its size
	UI::FieldLabel( "Made in" );
	ImGui::SetNextItemWidth( -FLT_MIN );
	if( ImGui::BeginCombo( "##madein", Import::MadeInLabel( m->madeIn ) ) )
	{
		for( int i = 0; i < Import::MADE_IN_CUSTOM; i++ )
		{
			if( ImGui::Selectable( Import::MadeInLabel( ( Import::madeIn_t )i ), m->madeIn == i ) )
			{
				SetModelMadeIn( m->name, ( Import::madeIn_t )i, 0.0f );
			}
		}
		if( ImGui::Selectable( Import::MadeInLabel( Import::MADE_IN_CUSTOM ), m->madeIn == Import::MADE_IN_CUSTOM ) )
		{
			SetModelMadeIn( m->name, Import::MADE_IN_CUSTOM, Import::MadeInScale( m->madeIn, m->customScale ) );
		}
		ImGui::EndCombo();
	}
	UI::Tip( "glTF files are made in meters. If the model comes out much too big or too small, pick what it was made in." );
	if( m->madeIn == Import::MADE_IN_CUSTOM )
	{
		static float customScale = 1.0f;
		static idStr customFor;
		if( customFor != m->name )
		{
			customFor = m->name;
			customScale = m->customScale;
		}
		UI::FieldLabel( "Scale" );
		ImGui::SetNextItemWidth( -FLT_MIN );
		ImGui::DragFloat( "##customscale", &customScale, 0.05f, 0.001f, 10000.0f, "%.3f units per model unit" );
		if( ImGui::IsItemDeactivatedAfterEdit() )
		{
			SetModelMadeIn( m->name, Import::MADE_IN_CUSTOM, customScale );
		}
	}

	// facing, for models that were made facing another way
	UI::FieldLabel( "Turn" );
	if( ImGui::Button( ICON_TURN_LEFT "##modelturnleft" ) )
	{
		SetModelTurn( m->name, m->turn + 90.0f );
	}
	UI::Tip( "Turn the model itself a quarter left (every copy). To turn just this one, use Facing above." );
	ImGui::SameLine();
	if( ImGui::Button( ICON_TURN_RIGHT "##modelturnright" ) )
	{
		SetModelTurn( m->name, m->turn - 90.0f );
	}
	UI::Tip( "Turn the model itself a quarter right (every copy)" );
	ImGui::SameLine();
	ImGui::AlignTextToFramePadding();
	ImGui::TextDisabled( "%.0f%s", m->turn, "\xc2\xb0" );

	// a model with a skeleton can fall limp when the level plays
	if( m->skinned )
	{
		const bool isRagdoll = Import::FindByRagdollClass( ent->epairs.GetString( "classname" ) ) == m;
		if( m->sourceType == "fbx" )
		{
			ImGui::PushTextWrapPos( 0.0f );
			ImGui::TextDisabled( ICON_INFO "  It has a skeleton. Export it as glTF (.glb) to make it a ragdoll." );
			ImGui::PopTextWrapPos();
		}
		else
		{
			bool ragdoll = isRagdoll;
			if( ImGui::Checkbox( "Falls like a ragdoll", &ragdoll ) )
			{
				SetRagdoll( ent, m, ragdoll );
			}
			UI::Tip( "When you play, it goes limp and falls, and things knock it about. Daedalus makes the ragdoll from the model's skeleton." );
			if( isRagdoll && UI::Depth() >= 1 )
			{
				bool waits = ent->epairs.GetBool( "nodrop" );
				if( ImGui::Checkbox( "Waits until hit", &waits ) )
				{
					document.BeginChange( "Waits until hit" );
					if( waits )
					{
						ent->epairs.Set( "nodrop", "1" );
					}
					else
					{
						ent->epairs.Delete( "nodrop" );
					}
					document.EndChange();
				}
				UI::Tip( "Stays as placed until something hits it, instead of falling when the level starts (nodrop)" );
			}
			if( isRagdoll && UI::Depth() >= 2 )
			{
				const idDeclAF* af = static_cast<const idDeclAF*>( declManager->FindType( DECL_AF, Import::RagdollName( m->name ), false ) );
				ImGui::TextDisabled( "Ragdoll %s: %d bodies, %d joints", Import::RagdollName( m->name ).c_str(), af != NULL ? af->bodies.Num() : 0, af != NULL ? af->constraints.Num() : 0 );
			}
		}
	}

	// where it came from
	idStr sourceName = m->source;
	sourceName.StripPath();
	UI::FieldLabel( "From" );
	if( m->sourceMissing )
	{
		ImGui::TextColored( UI::Warn(), ICON_WARNING "  %s (missing)", sourceName.c_str() );
		UI::Tip( va( "%s\n\nThe model stays as it was last brought in. Bring the file back to have it update again.", m->source.c_str() ) );
	}
	else
	{
		ImGui::TextUnformatted( sourceName.c_str() );
		UI::Tip( va( "%s\n\nSave this file again and the model updates by itself.", m->source.c_str() ) );
	}
	if( ImGui::Button( ICON_UNDO "  Update now" ) )
	{
		idStr message;
		Import::Reimport( m->name, message );
		Status( message );
		modelViewRebuild = 3;
	}
	UI::Tip( "Read the file again now (it also happens by itself when the file is saved)" );
	ImGui::SameLine();
	if( ImGui::Button( ICON_OPEN "  Show file" ) )
	{
		idStr folder = m->source;
		const bool absolute = folder.Length() > 1 && ( folder[0] == '/' || folder[1] == ':' );
		if( !absolute )
		{
			folder = fileSystem->RelativePathToOSPath( folder, "fs_basepath" );
		}
		folder.BackSlashesToSlashes();
		folder.StripFilename();
		Import::ShowFolder( folder );
	}

	ImGui::TextDisabled( "%d material%s, %d picture%s", m->materials, m->materials == 1 ? "" : "s", m->textures, m->textures == 1 ? "" : "s" );
	for( int i = 0; i < m->warnings.Num(); i++ )
	{
		ImGui::PushTextWrapPos( 0.0f );
		ImGui::TextColored( UI::Warn(), ICON_INFO " %s", m->warnings[i].c_str() );
		ImGui::PopTextWrapPos();
	}
	UI::EndCard();
}

// Content > Models
static void DrawContentModels()
{
	if( ImGui::Button( ICON_PLUS "  Bring in a model" ) )
	{
		modelImportRequest = true;
	}
	ImGui::SameLine();
	if( ImGui::Button( ICON_OPEN "  Import folder" ) )
	{
		Import::ShowFolder( Import::ImportFolder() );
	}
	UI::Tip( "Models saved into this folder come in by themselves" );
	ImGui::SameLine();
	ImGui::AlignTextToFramePadding();
	Hint( "Double-click to add one to the level." );

	ImGui::BeginChild( "models" );
	const idList<Import::model_t>& models = Import::Models();
	for( int i = 0; i < models.Num(); i++ )
	{
		const Import::model_t& m = models[i];
		if( ImGui::Selectable( va( ICON_SHAPE_BOX "  %s##model%d", m.name.c_str(), i ), false, ImGuiSelectableFlags_AllowDoubleClick ) &&
				ImGui::IsMouseDoubleClicked( ImGuiMouseButton_Left ) )
		{
			PlaceModel( m.name, PlacementPoint() );
		}
		DragOut( -1, va( "model:%s", m.name.c_str() ) );
		RowType( m.sourceMissing ? "file gone" : ( m.warnings.Num() > 0 ? "notes" : Import::MadeInLabel( m.madeIn ) ) );
	}
	if( models.Num() == 0 )
	{
		Hint( "No models brought in yet. Drag a .glb, .gltf, .fbx or .obj file onto the editor to start." );
	}
	ImGui::EndChild();
}

/*
-------------------------------------------------------------------------------
	model console commands (for tests and scripting)
-------------------------------------------------------------------------------
*/

static void EditorMakeThing_f( const idCmdArgs& args )
{
	const idDeclEntityDef* def = args.Argc() >= 5 ? static_cast<const idDeclEntityDef*>( declManager->FindType( DECL_ENTITYDEF, args.Argv( 1 ), false ) ) : NULL;
	if( def == NULL )
	{
		common->Printf( "usage: editorMakeThing <classname> <x> <y> <z> [<nx> <ny> <nz>] (a brush thing of its first size; the normal is the surface it's on, up by default)\n" );
		return;
	}
	const idVec3 point( atof( args.Argv( 2 ) ), atof( args.Argv( 3 ) ), atof( args.Argv( 4 ) ) );
	const idVec3 normal = args.Argc() >= 8 ? idVec3( atof( args.Argv( 5 ) ), atof( args.Argv( 6 ) ), atof( args.Argv( 7 ) ) ) : idVec3( 0, 0, 1 );
	if( !MakeBrushThingAt( def, point, normal ) )
	{
		common->Printf( "Couldn't make a %s there.\n", args.Argv( 1 ) );
	}
}

static void EditorImportSound_f( const idCmdArgs& args )
{
	if( args.Argc() < 2 )
	{
		common->Printf( "usage: editorImportSound <file> [place [x y z]]\n" );
		return;
	}
	const bool place = args.Argc() >= 3 && idStr::Icmp( args.Argv( 2 ), "place" ) == 0;
	if( !ImportSound( args.Argv( 1 ), false, false ) )
	{
		return;
	}
	if( place )
	{
		const idVec3 point = args.Argc() >= 6 ? idVec3( atof( args.Argv( 3 ) ), atof( args.Argv( 4 ) ), atof( args.Argv( 5 ) ) ) : PlacementPoint();
		PlaceSound( Sounds::NameFromFile( args.Argv( 1 ) ), point );
	}
}

static void EditorSoundSetting_f( const idCmdArgs& args )
{
	const Sounds::sound_t* found = args.Argc() >= 3 ? Sounds::Find( args.Argv( 1 ) ) : NULL;
	if( found == NULL )
	{
		common->Printf( "usage: editorSoundSetting <sound> subtitle <words...> | stereo <0|1> | ogg <0|1> | quality <0-10>\n" );
		return;
	}
	Sounds::sound_t snd = *found;
	if( idStr::Icmp( args.Argv( 2 ), "subtitle" ) == 0 )
	{
		snd.subtitle = args.Argc() > 3 ? args.Args( 3, -1 ) : "";
	}
	else if( idStr::Icmp( args.Argv( 2 ), "stereo" ) == 0 && args.Argc() > 3 )
	{
		snd.stereo = atoi( args.Argv( 3 ) ) != 0;
	}
	else if( idStr::Icmp( args.Argv( 2 ), "ogg" ) == 0 && args.Argc() > 3 )
	{
		snd.ogg = atoi( args.Argv( 3 ) ) != 0;
	}
	else if( idStr::Icmp( args.Argv( 2 ), "quality" ) == 0 && args.Argc() > 3 )
	{
		snd.quality = idMath::ClampInt( Sounds::OGG_QUALITY_MIN, Sounds::OGG_QUALITY_MAX, atoi( args.Argv( 3 ) ) );
	}
	else
	{
		common->Printf( "unknown sound setting %s\n", args.Argv( 2 ) );
		return;
	}
	SaveSoundSettings( snd, "Sound setting" );
	const Sounds::sound_t* saved = Sounds::Find( snd.name );
	if( saved != NULL )
	{
		snd = *saved;	// as written: a sound that couldn't be saved as Ogg stays as it was
	}
	common->Printf( "sound %s: subtitle \"%s\" stereo %d ogg %d quality %d, %d bytes\n", snd.name.c_str(), snd.subtitle.c_str(), snd.stereo ? 1 : 0, snd.ogg ? 1 : 0, snd.quality, Sounds::PlayedFileBytes( snd ) );
}

static void EditorListSounds_f( const idCmdArgs& args )
{
	Sounds::Refresh();
	const idList<Sounds::sound_t>& list = Sounds::List();
	for( int i = 0; i < list.Num(); i++ )
	{
		const idSoundShader* shader = declManager->FindSound( Sounds::ShaderName( list[i].name ), false );
		common->Printf( "sound %s: %.2f s, %d channels, stereo %d, ogg %d, subtitle \"%s\", plays %s\n", list[i].name.c_str(), list[i].seconds, list[i].channels, list[i].stereo ? 1 : 0, list[i].ogg ? 1 : 0,
						list[i].subtitle.c_str(), shader != NULL && shader->GetNumSounds() > 0 ? shader->GetSound( 0 ) : "nothing" );
	}
	common->Printf( "%d sounds brought in\n", list.Num() );
}

static void EditorImport_f( const idCmdArgs& args )
{
	if( args.Argc() < 2 )
	{
		common->Printf( "usage: editorImport <file> [place]\n" );
		return;
	}
	ImportModel( args.Args( 1, args.Argc() >= 3 && idStr::Icmp( args.Argv( args.Argc() - 1 ), "place" ) == 0 ? args.Argc() - 2 : -1 ),
				 args.Argc() >= 3 && idStr::Icmp( args.Argv( args.Argc() - 1 ), "place" ) == 0, false );
}

static void EditorImportSize_f( const idCmdArgs& args )
{
	if( args.Argc() < 3 )
	{
		common->Printf( "usage: editorImportSize <model> <meters|centimeters|units|scale>\n" );
		return;
	}
	idStr message;
	const char* what = args.Argv( 2 );
	Import::madeIn_t madeIn = Import::MADE_IN_CUSTOM;
	if( idStr::Icmp( what, "meters" ) == 0 )
	{
		madeIn = Import::MADE_IN_METERS;
	}
	else if( idStr::Icmp( what, "centimeters" ) == 0 )
	{
		madeIn = Import::MADE_IN_CENTIMETERS;
	}
	else if( idStr::Icmp( what, "units" ) == 0 )
	{
		madeIn = Import::MADE_IN_INCHES;
	}
	SetModelMadeIn( args.Argv( 1 ), madeIn, madeIn == Import::MADE_IN_CUSTOM ? atof( what ) : 0.0f );
}

static void EditorImportTurn_f( const idCmdArgs& args )
{
	if( args.Argc() < 3 )
	{
		common->Printf( "usage: editorImportTurn <model> <degrees>\n" );
		return;
	}
	SetModelTurn( args.Argv( 1 ), atof( args.Argv( 2 ) ) );
}

static void EditorReimport_f( const idCmdArgs& args )
{
	idStr message;
	Import::Reimport( args.Argv( 1 ), message );
	modelViewRebuild = 3;
	common->Printf( "%s\n", message.c_str() );
}

static void EditorPlaceModel_f( const idCmdArgs& args )
{
	if( args.Argc() < 2 )
	{
		common->Printf( "usage: editorPlaceModel <model> [x y z]\n" );
		return;
	}
	idVec3 point = PlacementPoint();
	if( args.Argc() >= 5 )
	{
		point.Set( atof( args.Argv( 2 ) ), atof( args.Argv( 3 ) ), atof( args.Argv( 4 ) ) );
	}
	PlaceModel( args.Argv( 1 ), point );
}

static void EditorListImports_f( const idCmdArgs& args )
{
	const idList<Import::model_t>& models = Import::Models();
	for( int i = 0; i < models.Num(); i++ )
	{
		const Import::model_t& m = models[i];
		idBounds bounds;
		idStr size = "?";
		if( ModelBounds( m.model, bounds ) )
		{
			size = va( "%.1f %.1f %.1f .. %.1f %.1f %.1f", bounds[0].x, bounds[0].y, bounds[0].z, bounds[1].x, bounds[1].y, bounds[1].z );
		}
		common->Printf( "%s: %s from %s, %s, turn %g, %d materials, %d pictures, %d meshes%s, bounds %s%s\n", m.name.c_str(), m.model.c_str(), m.source.c_str(),
						Import::MadeInLabel( m.madeIn ), m.turn, m.materials, m.textures, m.meshes, m.skinned ? ", skinned" : "", size.c_str(),
						m.sourceMissing ? " (source missing)" : "" );
		for( int j = 0; j < m.warnings.Num(); j++ )
		{
			common->Printf( "    note: %s\n", m.warnings[j].c_str() );
		}
	}
	common->Printf( "%d imported models\n", models.Num() );
}

static void EditorDropFile_f( const idCmdArgs& args )
{
	// what dropping a file on the window does, for tests
	FileDropped( args.Args() );
}

/*
-------------------------------------------------------------------------------
	piece console commands (for tests and scripting)
-------------------------------------------------------------------------------
*/

static void StartPieceEdit( int anchor );

static void EditorMakePiece_f( const idCmdArgs& args )
{
	if( args.Argc() < 2 || document.selection.IsEmpty() )
	{
		common->Printf( "usage: editorMakePiece <name> (makes a piece from the selection)\n" );
		return;
	}
	idBounds bounds;
	idVec3 origin = vec3_origin;
	if( document.SelectionBounds( bounds ) )
	{
		origin = SnapToGrid( idVec3( ( bounds[0].x + bounds[1].x ) * 0.5f, ( bounds[0].y + bounds[1].y ) * 0.5f, bounds[0].z ) );
	}
	idStr error;
	document.BeginChange( "Make piece" );
	const int anchor = MakePrefab( document, args.Argv( 1 ), origin, error );
	if( anchor < 0 )
	{
		document.CancelChange();
		common->Printf( "editorMakePiece: %s\n", error.c_str() );
		return;
	}
	idList<Selection> items;
	PieceItems( document.Map(), anchor, items );
	SelectItems( items, false );
	document.EndChange();
	pieceListDirty = true;
	common->Printf( "made piece %s around %s: %d things\n", args.Argv( 1 ), origin.ToString( 0 ), items.Num() );
}

static void EditorPlacePiece_f( const idCmdArgs& args )
{
	if( args.Argc() < 5 )
	{
		common->Printf( "usage: editorPlacePiece <name> <x> <y> <z> [yaw]\n" );
		return;
	}
	document.BeginChange( "Add piece" );
	const idMat3 axis = idAngles( 0.0f, args.Argc() > 5 ? atof( args.Argv( 5 ) ) : 0.0f, 0.0f ).ToMat3();
	const int anchor = PlacePrefab( document.Map(), args.Argv( 1 ), idVec3( atof( args.Argv( 2 ) ), atof( args.Argv( 3 ) ), atof( args.Argv( 4 ) ) ), axis );
	if( anchor < 0 )
	{
		document.CancelChange();
		common->Printf( "editorPlacePiece: no piece %s\n", args.Argv( 1 ) );
		return;
	}
	idList<Selection> items;
	PieceItems( document.Map(), anchor, items );
	SelectItems( items, false );
	document.EndChange();
	common->Printf( "placed %s: %d things\n", document.Map()->GetEntity( FindAnchor( document.Map(), document.Map()->GetEntity( document.selection.Primary().entity )->epairs.GetString( "name" ) ) )->epairs.GetString( "name" ), items.Num() );
}

// editorSelectPiece <anchor> [part]: a whole copy, or one part of it (a brush part as b<n>)
static void EditorSelectPiece_f( const idCmdArgs& args )
{
	const int anchor = FindAnchor( document.Map(), args.Argv( 1 ) );
	if( anchor < 0 )
	{
		common->Printf( "usage: editorSelectPiece <copy> [part]\n" );
		return;
	}
	idList<Selection> items;
	PieceItems( document.Map(), anchor, items );
	if( args.Argc() < 3 )
	{
		SelectItems( items, false );
		return;
	}
	for( int i = 0; i < items.Num(); i++ )
	{
		const idDict& dict = items[i].primitive >= 0 ? document.Map()->GetEntity( 0 )->GetPrimitive( items[i].primitive )->epairs : document.Map()->GetEntity( items[i].entity )->epairs;
		if( idStr::Cmp( dict.GetString( KEY_OWNER ), args.Argv( 1 ) ) == 0 && idStr::Cmp( dict.GetString( KEY_PART ), args.Argv( 2 ) ) == 0 )
		{
			document.selection.Set( items[i] );
			return;
		}
	}
	common->Printf( "no part %s in %s\n", args.Argv( 2 ), args.Argv( 1 ) );
}

static void EditorEditPiece_f( const idCmdArgs& args )
{
	if( args.Argc() > 1 && idStr::Icmp( args.Argv( 1 ), "done" ) == 0 )
	{
		FinishPieceEdit( PIECE_SAVE_ALL );
	}
	else if( args.Argc() > 1 && idStr::Icmp( args.Argv( 1 ), "copy" ) == 0 )
	{
		FinishPieceEdit( PIECE_SAVE_COPY );
	}
	else if( args.Argc() > 1 && idStr::Icmp( args.Argv( 1 ), "cancel" ) == 0 )
	{
		FinishPieceEdit( PIECE_CANCEL );
	}
	else
	{
		StartPieceEdit( FindAnchor( document.Map(), args.Argv( 1 ) ) );
	}
}

// editorPiecePart <revert|apply>: on the selected part of a copy
static void EditorPiecePart_f( const idCmdArgs& args )
{
	const Selection sel = document.selection.Primary();
	idStr error;
	document.BeginChange( "Piece part" );
	bool ok = true;
	if( idStr::Icmp( args.Argv( 1 ), "apply" ) == 0 )
	{
		ok = ApplyOverridesToPiece( document.Map(), sel, error );
	}
	else
	{
		RevertOverrides( document.Map(), sel );
	}
	document.EndChange();
	document.ValidateSelection();
	common->Printf( ok ? "done\n" : "%s\n", error.c_str() );
}

static void ShowMeFor( const char* target, float seconds );

// for lesson writers: try a "Show me" target (it glows for a minute)
static void EditorShowMe_f( const idCmdArgs& args )
{
	idStr target = args.Args( 1, -1 );
	target.Replace( " ", "" );
	ShowMeFor( target, 60.0f );
}

static void EditorHelpSearch_f( const idCmdArgs& args )
{
	Help::PrintSearch( args.Args( 1, -1 ) );
}

static void EditorHelpCheck_f( const idCmdArgs& args )
{
	Help::PrintCheck();
}

static void EditorHelpAbout_f( const idCmdArgs& args )
{
	idList<Help::about_t> about;
	Help::aboutNow( about );
	for( int i = 0; i < about.Num(); i++ )
	{
		common->Printf( "help about %s: %s\n", about[i].title.c_str(), about[i].page.c_str() );
	}
	if( about.Num() == 0 )
	{
		common->Printf( "help about: nothing\n" );
	}
}

static void EditorHelp_f( const idCmdArgs& args )
{
	// page ids have dashes, which the console splits off: put the pieces back together
	idStr page = args.Argc() > 1 ? args.Args( 1, -1 ) : "";
	page.Replace( " ", "" );
	Help::Open( page.Length() > 0 ? page.c_str() : NULL );
}

static void EditorDelete_f( const idCmdArgs& args )
{
	document.DeleteSelection();
}

static void EditorDuplicate_f( const idCmdArgs& args )
{
	document.DuplicateSelection( idVec3( atof( args.Argv( 1 ) ), atof( args.Argv( 2 ) ), atof( args.Argv( 3 ) ) ) );
}

// lists the copies of pieces and what each overrides
static void EditorListPieces_f( const idCmdArgs& args )
{
	const idMapFile* map = document.Map();
	for( int e = 1; map != NULL && e < map->GetNumEntities(); e++ )
	{
		const idMapEntity* ent = map->GetEntity( e );
		if( IsPrefabAnchor( ent ) )
		{
			common->Printf( "copy %s of %s at %s owner '%s' removed '%s'\n", ent->epairs.GetString( "name" ), ent->epairs.GetString( KEY_PREFAB ), ent->epairs.GetString( "origin" ),
							ent->epairs.GetString( KEY_OWNER ), ent->epairs.GetString( KEY_REMOVED ) );
		}
		else if( ent->epairs.GetString( KEY_OWNER )[0] != '\0' )
		{
			common->Printf( "  entity %s (%s|%s) at %s overrides '%s'\n", ent->epairs.GetString( "name" ), ent->epairs.GetString( KEY_OWNER ), ent->epairs.GetString( KEY_PART ),
							ent->epairs.GetString( "origin" ), ent->epairs.GetString( KEY_OVERRIDES ) );
		}
	}
	const idMapEntity* world = map != NULL ? map->GetEntity( 0 ) : NULL;
	for( int p = 0; world != NULL && p < world->GetNumPrimitives(); p++ )
	{
		const idMapPrimitive* prim = world->GetPrimitive( p );
		if( prim->epairs.GetString( KEY_OWNER )[0] != '\0' )
		{
			idBounds b;
			PrimitiveBounds( prim, b );
			common->Printf( "  brush %d (%s|%s) %s - %s overrides '%s'\n", p, prim->epairs.GetString( KEY_OWNER ), prim->epairs.GetString( KEY_PART ), b[0].ToString( 0 ), b[1].ToString( 0 ), prim->epairs.GetString( KEY_OVERRIDES ) );
		}
	}
}

struct lightPreset_t
{
	const char* 	label;
	const char* 	tip;
	float			radius;
	idVec3			color;
};

static const lightPreset_t lightPresets[] =
{
	{ "Small",	"A small light: a lamp or a candle's glow",	160.0f,	idVec3( 1.0f, 1.0f, 1.0f ) },
	{ "Room",	"Lights a normal room",						320.0f,	idVec3( 1.0f, 1.0f, 1.0f ) },
	{ "Big",	"Lights a hall or a yard",					640.0f,	idVec3( 1.0f, 1.0f, 1.0f ) },
	{ "Warm",	"A room light with a warm, yellow tint",	320.0f,	idVec3( 1.0f, 0.84f, 0.62f ) },
	{ "Cool",	"A room light with a cool, blue tint",		320.0f,	idVec3( 0.70f, 0.82f, 1.0f ) },
};

static void PlaceLight( const lightPreset_t& preset, const idVec3& point )
{
	if( !document.IsOpen() )
	{
		return;
	}
	idDict keys;
	keys.Set( "light_radius", idVec3( preset.radius, preset.radius, preset.radius ).ToString( 0 ) );
	keys.Set( "_color", preset.color.ToString( 2 ) );
	document.AddEntity( "light", point + idVec3( 0, 0, 64 ), &keys );
}

static void DrawBuildTiles()
{
	for( int i = 0; i < NUM_TOOLS; i++ )
	{
		if( toolInfo[i].mode == GIZMO_PAINT )
		{
			continue;
		}
		if( i > 0 )
		{
			ImGui::SameLine();
		}
		ToolTileFor( toolInfo[i] );
	}
	TileDivider();
	static const char* shapeIcons[SHAPE_COUNT] = { ICON_SHAPE_BOX, ICON_SHAPE_ROOM, ICON_SHAPE_RAMP, ICON_SHAPE_CYLINDER, ICON_SHAPE_CONE, ICON_SHAPE_STAIRS, ICON_SHAPE_ARCH, ICON_PATCH, ICON_PATCH, ICON_PATCH, ICON_PATCH };
	for( int i = 0; i < SHAPE_FIRST_CURVE; i++ )
	{
		if( i > 0 )
		{
			ImGui::SameLine();
		}
		const bool active = ( drawShape == i && gizmoMode == GIZMO_BRUSH );
		const char* name = ShapeName( ( shapeType_t )i );
		if( UI::ToolTile( name, shapeIcons[i], name, active, draggingShape < 0 ? va( "%s\n\nClick, then drag in the view to draw one any size. Or drag this into the view to drop one.", ShapeHelp( ( shapeType_t )i ) ) : NULL, document.IsOpen(), dockTile ) )
		{
			drawShape = i;
			SetTool( GIZMO_BRUSH );
		}
		DragOut( i, NULL );
	}

	// curves share one tile: it draws the last kind picked, and opens the list of kinds
	ImGui::SameLine();
	static int curveShape = SHAPE_PIPE;
	const bool curveActive = ShapeIsCurve( drawShape ) && gizmoMode == GIZMO_BRUSH;
	if( UI::ToolTile( "curve", ICON_PATCH, va( "%s " ICON_CHEVRON_DOWN, ShapeName( ( shapeType_t )curveShape ) ), curveActive, "Curves: smooth pipes, tunnels, rounded corners and bendable sheets.\nClick to pick one, then drag in the view to draw it.", document.IsOpen(), dockTile ) )
	{
		ImGui::OpenPopup( "##curve_kinds" );
	}
	if( ImGui::BeginPopup( "##curve_kinds" ) )
	{
		for( int i = SHAPE_FIRST_CURVE; i < SHAPE_COUNT; i++ )
		{
			if( ImGui::Selectable( va( ICON_PATCH "  %s", ShapeName( ( shapeType_t )i ) ), drawShape == i && curveActive ) )
			{
				curveShape = i;
				drawShape = i;
				SetTool( GIZMO_BRUSH );
				Status( va( "Drag in the view to draw a %s.", ShapeName( ( shapeType_t )i ) ) );
			}
			UI::Tip( ShapeHelp( ( shapeType_t )i ) );
		}
		ImGui::EndPopup();
	}
}

static void DrawPaintTiles()
{
	ToolTileFor( ToolInfo( GIZMO_PAINT ) );
	ImGui::SameLine();
	if( UI::ToolTile( "pick", ICON_PICK, "Pick", paintPicking, "Pick up a material: click a surface to paint with what's on it (I)", true, dockTile ) )
	{
		SetTool( GIZMO_PAINT );
		paintPicking = true;
	}
	ImGui::SameLine();
	const idStr shortName = ShortMaterialName( currentMaterial );
	if( UI::ToolTile( "material", ICON_MATERIAL, shortName.c_str(), false, va( "Painting with %s\nClick to choose another", currentMaterial.c_str() ), true, dockTile ) )
	{
		ImGui::OpenPopup( "##material_picker" );
	}
	if( ImGui::BeginPopup( "##material_picker" ) )
	{
		UI::SearchField( "##pickfilter", materialFilter, sizeof( materialFilter ), "Find a material", 260.0f * UI::Scale() );
		ImGui::SameLine();
		if( ImGui::Button( ICON_PLUS "  New" ) )
		{
			ImGui::CloseCurrentPopup();
			RequestNewMaterial();
		}
		UI::Tip( "Make a new material (or drop pictures on the editor)" );
		ImGui::BeginChild( "##picklist", ImVec2( 360.0f * UI::Scale(), 320.0f * UI::Scale() ) );
		const float tile = 64.0f * UI::Scale();
		const int perRow = Max( 1, ( int )( ImGui::GetContentRegionAvail().x / ( tile + ImGui::GetStyle().ItemSpacing.x ) ) );
		int shown = 0;
		const int count = declManager->GetNumDecls( DECL_MATERIAL );
		for( int i = 0; i < count; i++ )
		{
			const idDecl* decl = declManager->DeclByIndex( DECL_MATERIAL, i, false );
			if( decl == NULL || !MaterialListed( decl->GetName() ) || ( materialFilter[0] != '\0' && idStr::FindText( decl->GetName(), materialFilter, false ) < 0 ) )
			{
				continue;
			}
			if( shown++ % perRow != 0 )
			{
				ImGui::SameLine();
			}
			ImGui::PushID( i );
			if( DrawMaterialThumb( decl->GetName(), tile, currentMaterial.Icmp( decl->GetName() ) == 0 ) )
			{
				currentMaterial = decl->GetName();
				ImGui::CloseCurrentPopup();
			}
			UI::Tip( decl->GetName() );
			ImGui::PopID();
		}
		ImGui::EndChild();
		ImGui::EndPopup();
	}
	TileDivider();
	if( UI::ToolTile( "apply", ICON_PAINT, "Apply", false, "Put the current material on everything selected (whole brushes, or just the selected faces)", !document.selection.IsEmpty(), dockTile ) )
	{
		document.SetMaterial( currentMaterial );
	}
	ImGui::SameLine();
	if( UI::ToolTile( "editmat", ICON_SETTINGS, "Edit", false, "Change the paint material in the Material panel: pictures, colour, how rough or shiny it is", true, dockTile ) )
	{
		OpenMaterialPanel( currentMaterial );
	}
	ImGui::SameLine();
	if( UI::ToolTile( "newmat", ICON_PLUS, "New", false, "Make a new material. You can also drop pictures on the editor: they become a material.", true, dockTile ) )
	{
		RequestNewMaterial();
	}
	ImGui::SameLine();
	if( UI::ToolTile( "fit", ICON_FIT, "Fit", false, "Stretch the texture to cover each selected face once (Shift+click faces to select them)", document.selection.IsFaces(), dockTile ) )
	{
		FitSelectedFaces();
	}
	ImGui::SameLine();
	if( UI::ToolTile( "texlock", document.textureLock ? ICON_LOCK : ICON_UNLOCK, "Tex lock", document.textureLock, "Texture lock: textures stay put on surfaces when you move, turn or resize brushes", true, dockTile ) )
	{
		document.textureLock = !document.textureLock;
	}
}

// paint every face of the selected brushes with the portal material
static void MakePortal()
{
	idList<Selection> brushes;
	document.SelectedBrushes( brushes );
	if( brushes.Num() == 0 )
	{
		Status( "Select a thin brush that fills a doorway first." );
		return;
	}
	document.BeginChange( "Make portal" );
	for( int i = 0; i < brushes.Num(); i++ )
	{
		idMapPrimitive* prim = document.Map()->GetEntity( brushes[i].entity )->GetPrimitive( brushes[i].primitive );
		if( prim->GetType() != idMapPrimitive::TYPE_BRUSH )
		{
			continue;
		}
		idMapBrush* brush = static_cast<idMapBrush*>( prim );
		for( int j = 0; j < brush->GetNumSides(); j++ )
		{
			brush->GetSide( j )->SetMaterial( "textures/common/visportal" );
		}
	}
	document.EndChange();
	// a portal is invisible in the game: show tool surfaces so it doesn't vanish from the view too
	if( !editor_toolSurfaces.GetBool() )
	{
		editor_toolSurfaces.SetBool( true );
		Status( "Made a portal. Tool surfaces are now shown (the eye in the view bar) so you can see it. Build (Ctrl+B), then turn on Areas to see the areas it splits." );
	}
	else
	{
		Status( "Made a portal. Build (Ctrl+B), then turn on Areas in the view bar to see the areas it splits." );
	}
	Help::Event( "portal.made" );
}

// a brush thing that can be made from nothing: Daedalus's own say their first size, DOOM 3's triggers get a box
static bool CanMakeFromNothing( const idDeclEntityDef* def )
{
	return def->dict.FindKey( "editor_newsize" ) != NULL || idStr::Icmpn( def->GetName(), "trigger", 7 ) == 0;
}

// a new brush thing of its first size at the point: sitting on floors, flat against walls (a
// button's thin side faces out of the wall), hanging from ceilings
static bool MakeBrushThingAt( const idDeclEntityDef* def, const idVec3& point, const idVec3& normal )
{
	if( !document.IsOpen() )
	{
		return false;
	}
	idVec3 size = def->dict.GetVector( "editor_newsize", "128 128 128" );
	if( idMath::Fabs( normal.z ) < 0.7f && idMath::Fabs( normal.y ) > idMath::Fabs( normal.x ) && size.x < size.y )
	{
		const float x = size.x;
		size.x = size.y;
		size.y = x;
	}
	idVec3 center = point;
	if( normal.z > 0.7f )
	{
		center.z = point.z + size.z * 0.5f;
	}
	else if( normal.z < -0.7f )
	{
		center.z = point.z - size.z * 0.5f;
	}
	else
	{
		center += normal * ( idMath::Fabs( normal.x ) * size.x + idMath::Fabs( normal.y ) * size.y ) * 0.5f;
	}
	center = SnapToGrid( center - size * 0.5f ) + size * 0.5f;
	idList<idMapPrimitive*> prims;
	if( !MakeShapePrimitives( SHAPE_BOX, shapeSettings, idBounds( center - size * 0.5f, center + size * 0.5f ), currentMaterial, prims ) )
	{
		return false;
	}
	const char* label = ThingLabel( def );
	document.AddPrimitives( prims, va( "Add %s", label ) );
	if( document.GroupSelection( def->GetName() ) < 0 )
	{
		return false;
	}
	Status( va( "Added a %s.", label ) );
	Help::Event( va( "thing.made:%s", def->GetName() ) );
	return true;
}

static bool MakeBrushThingHere( const idDeclEntityDef* def )
{
	idVec3 normal;
	const ImVec2 size = ImGui::GetIO().DisplaySize;
	const idVec3 point = PlacementPointAt( size.x * 0.5f, size.y * 0.5f, &normal );
	return MakeBrushThingAt( def, point, normal );
}

bool PlaceScreen( const char* gui, const idVec3* point, const idVec3* normal )
{
	const idDeclEntityDef* def = static_cast<const idDeclEntityDef*>( declManager->FindType( DECL_ENTITYDEF, "daedalus_screen", false ) );
	if( def == NULL || !document.IsOpen() )
	{
		return false;
	}
	const bool made = point != NULL ? MakeBrushThingAt( def, *point, normal != NULL ? *normal : idVec3( 0, 0, 1 ) ) : MakeBrushThingHere( def );
	idMapEntity* ent = made ? document.SelectedEntity() : NULL;
	if( ent == NULL )
	{
		return false;
	}
	document.BeginChange( "Screen shows a GUI" );
	ent->epairs.Set( "gui", gui );
	document.EndChange();
	Status( va( "Put %s on a Screen, %s.", gui, ent->epairs.GetString( "name" ) ) );
	return true;
}

void DrawRulesFor( idMapEntity* ent, const char* when )
{
	if( ent != NULL )
	{
		DrawRules( ent, when );
	}
}

bool IsPlayingLevel()
{
	return IsEditorMode() && IsPlaying();
}

// the selected thing's When/Do cards
static void ShowRules()
{
	showInspector = true;
	ImGui::SetWindowFocus( WINDOW_INSPECTOR );
	UI::Highlight( "rules", 4.0f );
}

static void DrawLogicTiles()
{
	// level brushes can be turned into things that move or act
	idList<Selection> brushes;
	document.SelectedBrushes( brushes );
	bool allLevel = brushes.Num() > 0;
	for( int i = 0; i < document.selection.Num(); i++ )
	{
		allLevel &= ( document.selection[i].entity == 0 );
	}

	int shown = 0;
	const int count = declManager->GetNumDecls( DECL_ENTITYDEF );
	for( int i = 0; i < count; i++ )
	{
		const idDeclEntityDef* def = static_cast<const idDeclEntityDef*>( declManager->DeclByIndex( DECL_ENTITYDEF, i, true ) );
		if( def == NULL || !IsBrushThing( def ) || !IsFeaturedBrushThing( def ) )
		{
			continue;
		}
		if( shown++ > 0 )
		{
			ImGui::SameLine();
		}
		const char* label = ThingLabel( def );
		const bool fromNothing = !allLevel && CanMakeFromNothing( def ) && document.IsOpen();
		const char* how = allLevel ? "Turn the selected brushes into a %s." : ( fromNothing ? "Add a %s in the middle of the view (or select brushes first to turn them into one)." : "Turn the selected brushes into a %s." );
		const idStr what = va( how, label );
		if( UI::ToolTile( def->GetName(), ThingIcon( def ), label, false,
						  va( "%s\n%s%s", what.c_str(), def->dict.GetString( "editor_usage" ), allLevel || fromNothing ? "" : "\n\nSelect some of the level's brushes first." ), allLevel || fromNothing, dockTile ) )
		{
			if( allLevel )
			{
				if( document.GroupSelection( def->GetName() ) >= 0 )
				{
					Status( va( "Made a %s.", label ) );
					Help::Event( va( "thing.made:%s", def->GetName() ) );
				}
			}
			else
			{
				MakeBrushThingHere( def );
			}
		}
	}

	// logic you place (no brushes): timers and counters
	for( int i = 0; i < count; i++ )
	{
		const idDeclEntityDef* def = static_cast<const idDeclEntityDef*>( declManager->DeclByIndex( DECL_ENTITYDEF, i, true ) );
		if( def == NULL || !def->dict.GetBool( "editor_logic" ) )
		{
			continue;
		}
		if( shown++ > 0 )
		{
			ImGui::SameLine();
		}
		const char* label = ThingLabel( def );
		if( UI::ToolTile( def->GetName(), ThingIcon( def ), label, false, va( "Add a %s in the middle of the view.\n%s", label, def->dict.GetString( "editor_usage" ) ), document.IsOpen(), dockTile ) )
		{
			if( idStr::Icmp( def->GetName(), "daedalus_camera" ) == 0 )
			{
				Cutscene::NewCamera();		// it sees what you see now
				Status( "Added a camera where you are. A Screen can show what it sees (its Screen card)." );
				continue;
			}
			PlaceThing( def->GetName() );
			Status( va( "Added a %s.", label ) );
			if( idStr::Icmp( def->GetName(), Cutscene::CLASS_NAME ) == 0 )
			{
				showCutscene = true;		// where its camera is made
				ImGui::SetWindowFocus( WINDOW_CUTSCENE );
			}
		}
	}

	if( shown > 0 )
	{
		ImGui::SameLine();
	}
	if( UI::ToolTile( "brushthings_more", ICON_SEARCH, "More types", false, va( "Turn the selected brushes into any type that's made of brushes: movers, triggers, and the game's own.%s", allLevel ? "" : "\n\nSelect some of the level's brushes first." ), allLevel, dockTile ) )
	{
		ImGui::OpenPopup( "logic_more" );
	}
	if( const idDeclEntityDef* def = BrushThingMenu( "logic_more" ) )
	{
		if( document.GroupSelection( def->GetName() ) >= 0 )
		{
			Status( va( "Made a %s.", ThingLabel( def ) ) );
		}
	}

	const bool brushEntity = document.selection.Num() == 1 && document.selection.Primary().entity > 0 && !document.selection.Primary().IsPrimitive() &&

							 document.SelectedEntity() != NULL && document.SelectedEntity()->GetNumPrimitives() > 0;
	ImGui::SameLine();
	if( UI::ToolTile( "ungroup", ICON_UNGROUP, "Undo it", false, "Turn the selected door (or other brush thing) back into plain level brushes", brushEntity, dockTile ) )
	{
		document.UngroupSelection();
	}

	ImGui::SameLine();
	if( UI::ToolTile( "portal", ICON_LAYERS_AREAS, "Portal", false, "Turn the selected brushes into a portal: a see-through doorway that splits the level into areas, so the game only draws what the player can see.\n\nDraw a thin brush that fills a doorway from wall to wall, then click. Build, then turn on Areas in the view bar to check it.", brushes.Num() > 0, dockTile ) )
	{
		MakePortal();
	}

	TileDivider();
	if( UI::ToolTile( "start", ICON_PLAYER, "Start", false, "Add the place where the player starts. Click to add it in the middle of the view, or drag it in.", document.IsOpen(), dockTile ) )
	{
		PlaceThing( "info_player_start" );
	}
	DragOut( -1, "info_player_start" );
	ImGui::SameLine();
	const bool thing = document.SelectedEntity() != NULL && document.selection.Primary().entity > 0;
	if( UI::ToolTile( "rules", ICON_CARDS, "Rules", false, va( "Rule cards: \"When the player walks in, Do open the door\". They're in the Inspector, for the selected thing.%s", thing ? "" : "\n\nSelect a thing first, such as a button or a trigger." ), thing, dockTile ) )
	{
		ShowRules();
	}
}

static void DrawLightTiles()
{
	for( int i = 0; i < ( int )( sizeof( lightPresets ) / sizeof( lightPresets[0] ) ); i++ )
	{
		if( i > 0 )
		{
			ImGui::SameLine();
		}
		const lightPreset_t& preset = lightPresets[i];
		if( UI::ToolTile( preset.label, ICON_LIGHT, preset.label, false, va( "%s.\nClick to add one in the middle of the view, or drag it in. Change its colour and reach in the Inspector.", preset.tip ), document.IsOpen(), dockTile ) )
		{
			PlaceLight( preset, PlacementPoint() );
		}
		DragOut( -1, va( "light:%d", i ) );
	}
}

static void DrawKitTiles()
{
	int shown = 0;
	const int count = declManager->GetNumDecls( DECL_ENTITYDEF );
	for( int i = 0; i < count; i++ )
	{
		const idDeclEntityDef* def = static_cast<const idDeclEntityDef*>( declManager->DeclByIndex( DECL_ENTITYDEF, i, true ) );
		if( def == NULL || def->dict.GetString( "editor_usage" )[0] == '\0' || IsBrushThing( def ) ||
				idStr::Icmp( def->GetName(), "worldspawn" ) == 0 || idStr::Icmp( def->GetName(), "player" ) == 0 )
		{
			continue;
		}
		if( shown++ > 0 )
		{
			ImGui::SameLine();
		}
		if( UI::ToolTile( def->GetName(), ThingIcon( def ), ThingLabel( def ), false, va( "%s\n\nClick to add one in the middle of the view, or drag it in.", def->dict.GetString( "editor_usage" ) ), document.IsOpen(), dockTile ) )
		{
			PlaceThing( def->GetName() );
		}
		DragOut( -1, def->GetName() );
	}
	TileDivider();
	DrawPieceTiles();
	TileDivider();
	DrawModelTiles();
	if( CountSoundTiles() > 0 )
	{
		TileDivider();
		DrawSoundTiles();
	}
}

static ImVec2 dockTopCenter( 0, 0 );

static int CountDefs( bool brushThings )
{
	int n = 0;
	const int count = declManager->GetNumDecls( DECL_ENTITYDEF );
	for( int i = 0; i < count; i++ )
	{
		const idDeclEntityDef* def = static_cast<const idDeclEntityDef*>( declManager->DeclByIndex( DECL_ENTITYDEF, i, true ) );
		if( def == NULL )
		{
			continue;
		}
		if( brushThings )
		{
			n += IsBrushThing( def ) ? 1 : 0;
		}
		else if( def->dict.GetString( "editor_usage" )[0] != '\0' && !IsBrushThing( def ) &&
				 idStr::Icmp( def->GetName(), "worldspawn" ) != 0 && idStr::Icmp( def->GetName(), "player" ) != 0 )
		{
			n++;
		}
	}
	return n;
}

// how wide a row of tiles is
static float TileRowWidth( int tiles, int dividers )
{
	const float spacing = ImGui::GetStyle().ItemSpacing.x;
	return tiles * dockTile + Max( 0, tiles - 1 ) * spacing + dividers * ( 17.0f * UI::Scale() - spacing );
}

static float ModeRowWidth( editMode_t mode )
{
	switch( mode )
	{
		case MODE_BUILD:
			return TileRowWidth( 6 + SHAPE_FIRST_CURVE + 1, 1 );
		case MODE_PAINT:
			return TileRowWidth( 6, 1 );
		case MODE_LOGIC:
			return TileRowWidth( CountDefs( true ) + 3, 1 );
		case MODE_LIGHT:
			return TileRowWidth( 5, 0 );
		default:
			return TileRowWidth( CountDefs( false ) + 1 + ( int )pieceNames.Num() + CountModelTiles() + CountSoundTiles(), CountSoundTiles() > 0 ? 3 : 2 );
	}
}

static idCVar editor_toolsPanel( "editor_toolsPanel", "0", CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_BOOL | CVAR_NOCHEAT, "the tool dock is a panel you can dock anywhere, instead of floating over the view" );
static idCVar editor_toolDockOffset( "editor_toolDockOffset", "0 0", CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_NOCHEAT, "where the tool dock was dragged to, from the bottom middle of the view" );
static const char* WINDOW_TOOLS = ICON_BUILD "  Tools###Tools";

// the tabs and tiles, in the overlay or in the Tools panel
static void DrawToolDockContents()
{
	// mode tabs, centred over the tiles
	float tabsWidth = 0.0f;
	for( int i = 0; i < MODE_COUNT; i++ )
	{
		tabsWidth += ImGui::CalcTextSize( va( "%s  %s", modeInfo[i].icon, modeInfo[i].label ) ).x + 28.0f * UI::Scale() + ( i > 0 ? ImGui::GetStyle().ItemSpacing.x : 0.0f );
	}
	const float windowWidth = ImGui::GetWindowContentRegionMax().x - ImGui::GetWindowContentRegionMin().x;
	if( windowWidth > tabsWidth )
	{
		ImGui::SetCursorPosX( ImGui::GetCursorPosX() + ( windowWidth - tabsWidth ) * 0.5f );
	}
	for( int i = 0; i < MODE_COUNT; i++ )
	{
		// with large text on a small screen, the last ones go on a second line
		const float tabWidth = ImGui::CalcTextSize( va( "%s  %s", modeInfo[i].icon, modeInfo[i].label ) ).x + 28.0f * UI::Scale();
		if( i > 0 && ( windowWidth >= tabsWidth || ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + tabWidth <= ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x ) )
		{
			ImGui::SameLine();
		}
		if( UI::ModeTab( modeInfo[i].icon, modeInfo[i].label, editMode == i, modeInfo[i].tip ) )
		{
			SetMode( ( editMode_t )i );
		}
	}

	// the row of tiles, centred
	const float rowWidth = ModeRowWidth( editMode );
	// more tiles than fit: the row scrolls, rather than the dock covering what's beside the view
	const bool scrolls = !editor_toolsPanel.GetBool() && rowWidth > windowWidth + 1.0f;
	if( scrolls )
	{
		ImGui::BeginChild( "##tiles", ImVec2( windowWidth, dockTile + ImGui::GetStyle().ScrollbarSize + 4.0f * UI::Scale() ), false, ImGuiWindowFlags_HorizontalScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBackground );
		if( ImGui::IsWindowHovered( ImGuiHoveredFlags_ChildWindows ) && ImGui::GetIO().MouseWheel != 0.0f )
		{
			ImGui::SetScrollX( ImGui::GetScrollX() - ImGui::GetIO().MouseWheel * dockTile * 2.0f );
		}
	}
	else if( windowWidth > rowWidth )
	{
		ImGui::SetCursorPosX( ImGui::GetCursorPosX() + ( windowWidth - rowWidth ) * 0.5f );
	}
	switch( editMode )
	{
		case MODE_BUILD:
			DrawBuildTiles();
			break;
		case MODE_PAINT:
			DrawPaintTiles();
			break;
		case MODE_LOGIC:
			DrawLogicTiles();
			break;
		case MODE_LIGHT:
			DrawLightTiles();
			break;
		default:
			DrawKitTiles();
			break;
	}
	if( scrolls )
	{
		ImGui::EndChild();
	}
}

// a grip at the dock's top left: drag to move the dock, right-click for where it lives
static void DrawDockGrip()
{
	const float s = UI::Scale();
	const ImVec2 back = ImGui::GetCursorPos();
	ImGui::SetCursorPos( ImVec2( 6.0f * s, 6.0f * s ) );
	const ImVec2 size( 12.0f * s, 22.0f * s );
	ImGui::InvisibleButton( "##dockgrip", size );
	const bool hovered = ImGui::IsItemHovered();
	const ImVec2 min = ImGui::GetItemRectMin();
	if( ImGui::IsItemActive() && ImGui::IsMouseDragging( ImGuiMouseButton_Left, 0.0f ) )
	{
		idVec2 offset;
		sscanf( editor_toolDockOffset.GetString(), "%f %f", &offset.x, &offset.y );
		offset.x += ImGui::GetIO().MouseDelta.x;
		offset.y += ImGui::GetIO().MouseDelta.y;
		editor_toolDockOffset.SetString( va( "%.0f %.0f", offset.x, offset.y ) );
	}
	if( hovered && ImGui::IsMouseDoubleClicked( ImGuiMouseButton_Left ) )
	{
		editor_toolDockOffset.SetString( "0 0" );
	}
	ImDrawList* draw = ImGui::GetWindowDrawList();
	const ImU32 dot = ImGui::ColorConvertFloat4ToU32( hovered || ImGui::IsItemActive() ? ImVec4( 0.9f, 0.9f, 0.92f, 1.0f ) : UI::Muted() );
	for( int y = 0; y < 3; y++ )
	{
		for( int x = 0; x < 2; x++ )
		{
			draw->AddCircleFilled( ImVec2( min.x + ( 3.0f + x * 6.0f ) * s, min.y + ( 5.0f + y * 6.0f ) * s ), 1.6f * s, dot );
		}
	}
	UI::Tip( "Drag to move the tool dock. Double-click puts it back in the middle; right-click to make it a panel you can dock anywhere." );
	if( ImGui::BeginPopupContextItem( "##dockgripmenu" ) )
	{
		if( ImGui::MenuItem( ICON_DETACH "  Make it a panel" ) )
		{
			editor_toolsPanel.SetBool( true );
		}
		if( ImGui::MenuItem( "      Back to the middle" ) )
		{
			editor_toolDockOffset.SetString( "0 0" );
		}
		ImGui::EndPopup();
	}
	ImGui::SetCursorPos( back );
}

static void DrawToolDock( const ImGuiDockNode* central )
{
	// tiles shrink to fit narrow views, as far as their words still fit; Build has the most that's always there
	const float s = UI::Scale();
	const float avail = central->Size.x - 24.0f * s;
	const int tiles = 6 + SHAPE_FIRST_CURVE + 1;
	dockTile = idMath::ClampFloat( 46.0f * s, UI::TileSize(), ( avail - ( tiles - 1 ) * 4.0f * s - 17.0f * s - 16.0f * s ) / tiles );

	// as a panel: dockable anywhere, moved by its tab; closing it puts it back over the view
	if( editor_toolsPanel.GetBool() )
	{
		bool open = true;
		ImGui::SetNextWindowSize( ImVec2( 760.0f * s, 150.0f * s ), ImGuiCond_FirstUseEver );
		// the first time, it joins Content and Problems at the bottom
		if( ImGui::FindWindowByName( WINDOW_TOOLS ) == NULL )
		{
			ImGuiWindow* content = ImGui::FindWindowByName( WINDOW_CONTENT_BROWSER );
			if( content != NULL && content->DockId != 0 )
			{
				ImGui::SetNextWindowDockID( content->DockId, ImGuiCond_FirstUseEver );
			}
		}
		ImGui::PushStyleVar( ImGuiStyleVar_ItemSpacing, ImVec2( 4.0f * s, 6.0f * s ) );
		if( ImGui::Begin( WINDOW_TOOLS, &open, ImGuiWindowFlags_HorizontalScrollbar ) )
		{
			DrawToolDockContents();
		}
		ImGui::End();
		ImGui::PopStyleVar();
		if( !open )
		{
			editor_toolsPanel.SetBool( false );
		}
		// the context bar sits at the bottom of the view instead
		dockTopCenter = ImVec2( central->Pos.x + central->Size.x * 0.5f, central->Pos.y + central->Size.y - 8.0f * s );
		return;
	}

	idVec2 offset( 0, 0 );
	sscanf( editor_toolDockOffset.GetString(), "%f %f", &offset.x, &offset.y );
	ImVec2 pos( central->Pos.x + central->Size.x * 0.5f + offset.x, central->Pos.y + central->Size.y - 12.0f * UI::Scale() + offset.y );
	// keep it reachable when the view shrinks
	pos.x = idMath::ClampFloat( central->Pos.x + 60.0f * s, central->Pos.x + central->Size.x - 60.0f * s, pos.x );
	pos.y = idMath::ClampFloat( central->Pos.y + 120.0f * s, central->Pos.y + central->Size.y, pos.y );
	// the dock keeps the width of its widest tab, so the tabs don't jump about
	float widest = 0.0f;
	for( int i = 0; i < MODE_COUNT; i++ )
	{
		widest = Max( widest, ModeRowWidth( ( editMode_t )i ) );
	}
	widest = Min( widest + 16.0f * s, Max( avail, 320.0f * s ) );
	ImGui::SetNextWindowSizeConstraints( ImVec2( widest, 0.0f ), ImVec2( widest, FLT_MAX ) );
	if( BeginOverlay( "##tool_dock", pos, ImVec2( 0.5f, 1.0f ), 14.0f * UI::Scale() ) )
	{
		DrawToolDockContents();
		DrawDockGrip();
		dockTopCenter = ImVec2( ImGui::GetWindowPos().x + ImGui::GetWindowSize().x * 0.5f, ImGui::GetWindowPos().y );
	}
	EndOverlay();
}

/*
-------------------------------------------------------------------------------
	context bar: what the tool needs from you, and quick actions on the selection
-------------------------------------------------------------------------------
*/

static void DrawSelectionActions()
{
	const bool canTransform = document.CanTransformSelection();
	if( !canTransform )
	{
		return;
	}
	ImGui::AlignTextToFramePadding();
	const int count = document.selection.Num();
	ImGui::TextDisabled( count == 1 ? "1 selected" : "%d selected", count );
	ImGui::SameLine();
	if( UI::IconButton( "turnl", ICON_TURN_LEFT, "Turn 90 degrees left (,)" ) )
	{
		TurnSelection( 90.0f );
	}
	ImGui::SameLine();
	if( UI::IconButton( "turnr", ICON_TURN_RIGHT, "Turn 90 degrees right (.)" ) )
	{
		TurnSelection( -90.0f );
	}
	idList<Selection> brushes;
	document.SelectedBrushes( brushes );
	ImGui::SameLine();
	if( UI::IconButton( "carve", ICON_CARVE, "Carve: cut the selected brushes out of everything they overlap, then remove them. For doorways and windows.", false, brushes.Num() > 0 ) )
	{
		const int pieces = document.SubtractSelection();
		Status( pieces > 0 ? va( "Carved out; %d pieces left around it.", pieces ) : "Nothing to carve: the selection doesn't overlap any other brush." );
	}
	ImGui::SameLine();
	if( UI::IconButton( "makepiece", ICON_MODE_KITS, "Make a piece: save the selection to place again and again, with every copy linked", false, !IsEditingPiece() ) )
	{
		pieceMakeRequest = true;
	}
	ImGui::SameLine();
	if( UI::IconButton( "dup", ICON_DUPLICATE, "Duplicate (Ctrl+D)" ) )
	{
		document.DuplicateSelection( idVec3( GridSize() * 4.0f, GridSize() * 4.0f, 0.0f ) );
	}
	ImGui::SameLine();
	if( UI::IconButton( "focus", ICON_FOCUS, "Frame the selection (F)" ) )
	{
		FocusSelection();
	}
	ImGui::SameLine();
	if( UI::IconButton( "delete", ICON_DELETE, "Delete (Del)" ) )
	{
		document.DeleteSelection();
	}
}

static void DrawContextBar()
{
	if( dockTopCenter.y <= 0.0f || !document.IsOpen() )
	{
		return;
	}

	// what to say, and which controls, for the tool in hand
	idStr hint;
	bool clipOptions = false;
	bool drawOptions = false;
	if( linkPicking )
	{
		hint = linkRuleKind >= 0 ? "Click the thing to do it to. Esc cancels." : "Click the thing this one should set off. Esc cancels.";
		if( ImGui::IsKeyPressed( ImGuiKey_Escape ) )
		{
			linkPicking = false;
			linkRuleKind = -1;
		}
	}
	else if( gizmoMode == GIZMO_BRUSH )
	{
		hint = planView ? "Drag on empty space to draw. Drag things to move them." : "Drag a footprint on the floor, let go, move the mouse for height, click. Esc cancels.";
		drawOptions = planView;
	}
	else if( gizmoMode == GIZMO_CLIP )
	{
		idList<Selection> brushes;
		document.SelectedBrushes( brushes );
		if( brushes.Num() == 0 )
		{
			hint = "Select the brushes to cut first: Esc, then click one.";
		}
		else
		{
			hint = va( "%d of 2-3 points placed. Click on the brushes to place points.", clipPoints.Num() );
			clipOptions = true;
		}
	}
	else if( gizmoMode == GIZMO_VERTEX )
	{
		idList<Selection> curves;
		document.SelectedPatches( curves );
		if( cornerSelection.Num() == 0 )
		{
			hint = curves.Num() > 0 ? "Click a point to pick it, Ctrl+click for more, then drag the arrows to bend the curve." : "Click a corner dot to pick it, Ctrl+click for more, then drag the arrows.";
		}
		else
		{
			hint = curves.Num() > 0 ? va( "%d points picked. Drag the arrows; the curve bends toward them.", cornerSelection.Num() ) : va( "%d corners picked. Drag the arrows; the brush reshapes around them.", cornerSelection.Num() );
		}
	}
	else if( gizmoMode == GIZMO_PAINT )
	{
		hint = paintPicking ? "Click a surface to pick up its material." : va( "Click surfaces to paint them with %s. Ctrl+click paints the whole brush; I picks a material up.", ShortMaterialName( currentMaterial ).c_str() );
	}
	else if( planView )
	{
		hint = "Top view: drag things to move them. Wheel zooms, right or middle drag pans.";
	}
	const bool actions = document.CanTransformSelection() && ( gizmoMode == GIZMO_MOVE || gizmoMode == GIZMO_ROTATE || gizmoMode == GIZMO_RESIZE );
	const bool pausedNote = IsPlayPaused() && liveGeometryChanged;
	if( hint.IsEmpty() && !actions && !pausedNote )
	{
		return;
	}

	if( BeginOverlay( "##context_bar", ImVec2( dockTopCenter.x, dockTopCenter.y - 8.0f * UI::Scale() ), ImVec2( 0.5f, 1.0f ), 20.0f * UI::Scale() ) )
	{
		bool first = true;
		if( pausedNote )
		{
			ImGui::AlignTextToFramePadding();
			ImGui::TextColored( UI::Warn(), ICON_INFO "  Brush changes appear when you carry on (F5): the level rebuilds around you." );
			first = false;
			if( !hint.IsEmpty() )
			{
				UI::VerticalDivider();
			}
		}
		if( !hint.IsEmpty() )
		{
			ImGui::AlignTextToFramePadding();
			ImGui::TextColored( UI::Accent(), "%s", ToolInfo( gizmoMode ).icon );
			ImGui::SameLine();
			ImGui::TextUnformatted( hint.c_str() );
			if( !planView && gizmoMode >= 0 && gizmoMode < GIZMO_COUNT )
			{
				ImGui::SameLine();
				UI::HelpButton( toolPages[gizmoMode], va( "About %s", ToolInfo( gizmoMode ).label ) );
			}
			first = false;
		}
		if( clipOptions )
		{
			ImGui::SameLine( 0.0f, 12.0f * UI::Scale() );
			static const char* keepNames[] = { "Keep both", "Keep yellow", "Keep blue" };
			ImGui::SetNextItemWidth( 120.0f * UI::Scale() );
			ImGui::Combo( "##keep", &clipKeep, keepNames, 3 );
			UI::Tip( "Which side of the cut stays (Tab cycles)" );
			ImGui::SameLine();
			ImGui::BeginDisabled( clipPoints.Num() < 2 );
			if( UI::ColorButton( ICON_CLIP "  Cut", UI::Accent() ) )
			{
				ApplyClip();
			}
			ImGui::EndDisabled();
			UI::Tip( "Cut (Enter)" );
			ImGui::SameLine();
			if( UI::IconButton( "restart", ICON_UNDO, "Start over (Esc)" ) )
			{
				clipPoints.Clear();
			}
		}
		if( drawOptions )
		{
			ImGui::SameLine( 0.0f, 12.0f * UI::Scale() );
			ImGui::SetNextItemWidth( 120.0f * UI::Scale() );
			ImGui::DragFloat( "##height", &drawHeight, 1.0f, 1.0f, 4096.0f, "height %.0f" );
			ImGui::SameLine();
			ImGui::SetNextItemWidth( 120.0f * UI::Scale() );
			ImGui::DragFloat( "##floor", &view.gridZ, 1.0f, -65536.0f, 65536.0f, "floor at %.0f" );
		}
		if( actions )
		{
			if( !first )
			{
				UI::VerticalDivider();
			}
			DrawSelectionActions();
		}
	}
	EndOverlay();
}

/*
-------------------------------------------------------------------------------
	tool wheel: hold Space for a ring of tools around the cursor
-------------------------------------------------------------------------------
*/

struct wheelItem_t
{
	const char* 	icon;
	const char* 	label;
	int				tool;		// gizmoMode_t, or -1 for the top view switch
};

static const wheelItem_t wheelItems[] =
{
	{ ICON_MOVE,		"Move",		GIZMO_MOVE },
	{ ICON_ROTATE,		"Turn",		GIZMO_ROTATE },
	{ ICON_RESIZE,		"Resize",	GIZMO_RESIZE },
	{ ICON_DRAW,		"Draw",		GIZMO_BRUSH },
	{ ICON_PAINT,		"Paint",	GIZMO_PAINT },
	{ ICON_CORNERS,		"Corners",	GIZMO_VERTEX },
	{ ICON_CLIP,		"Cut",		GIZMO_CLIP },
	{ ICON_TOP_VIEW,	"Top view",	-1 },
};
static const int NUM_WHEEL_ITEMS = sizeof( wheelItems ) / sizeof( wheelItems[0] );

static bool		wheelOpen = false;
static ImVec2	wheelCenter;

// returns true while the wheel has the mouse
static bool HandleToolWheel( bool hovered )
{
	ImGuiIO& io = ImGui::GetIO();
	const bool spaceDown = ImGui::IsKeyDown( ImGuiKey_Space ) && !io.WantTextInput;
	if( !wheelOpen )
	{
		if( spaceDown && hovered && !ImGui::IsMouseDown( ImGuiMouseButton_Right ) && !ImGui::IsMouseDown( ImGuiMouseButton_Left ) && drawStage == DRAW_NONE )
		{
			wheelOpen = true;
			wheelCenter = io.MousePos;
		}
		else
		{
			return false;
		}
	}

	const float s = UI::Scale();
	const float outer = 118.0f * s;
	const float inner = 38.0f * s;
	const ImVec2 d( io.MousePos.x - wheelCenter.x, io.MousePos.y - wheelCenter.y );
	const float dist = sqrtf( d.x * d.x + d.y * d.y );
	int hot = -1;
	const float step = idMath::TWO_PI / NUM_WHEEL_ITEMS;
	if( dist > inner * 0.8f )
	{
		// item 0 is straight up; going clockwise
		float angle = atan2f( d.x, -d.y );
		if( angle < 0.0f )
		{
			angle += idMath::TWO_PI;
		}
		hot = ( int )( ( angle + step * 0.5f ) / step ) % NUM_WHEEL_ITEMS;
	}

	ImDrawList* draw = ImGui::GetForegroundDrawList();
	draw->AddCircleFilled( wheelCenter, outer + 6.0f * s, IM_COL32( 20, 21, 24, 225 ), 64 );
	draw->AddCircle( wheelCenter, outer + 6.0f * s, ImGui::GetColorU32( ImGuiCol_Border ), 64, 1.0f );
	for( int i = 0; i < NUM_WHEEL_ITEMS; i++ )
	{
		const wheelItem_t& item = wheelItems[i];
		const float a = i * step;
		const ImVec2 dir( sinf( a ), -cosf( a ) );
		const float r = ( outer + inner ) * 0.5f;
		const ImVec2 c( wheelCenter.x + dir.x * r, wheelCenter.y + dir.y * r );
		const bool current = ( item.tool >= 0 && gizmoMode == item.tool ) || ( item.tool < 0 && planView );
		if( i == hot )
		{
			// the slice under the mouse
			// ImGui measures angles from +X; ours start straight up
			const float a0 = a - idMath::HALF_PI - step * 0.5f + 0.03f;
			const float a1 = a - idMath::HALF_PI + step * 0.5f - 0.03f;
			draw->PathArcTo( wheelCenter, ( outer + inner ) * 0.5f, a0, a1, 24 );
			draw->PathStroke( UI::AccentU32( 0.85f ), 0, outer - inner );
		}
		ImFont* iconFont = UI::Font( UI::FONT_ICON );
		const ImVec2 iconSize = iconFont->CalcTextSizeA( iconFont->FontSize, FLT_MAX, 0.0f, item.icon );
		const ImU32 color = ( i == hot ) ? IM_COL32( 20, 20, 22, 255 ) : current ? UI::AccentU32() : IM_COL32( 230, 231, 234, 255 );
		draw->AddText( iconFont, iconFont->FontSize, ImVec2( c.x - iconSize.x * 0.5f, c.y - iconSize.y * 0.5f - 7.0f * s ), color, item.icon );
		ImFont* smallFont = UI::Font( UI::FONT_SMALL );
		const ImVec2 labelSize = smallFont->CalcTextSizeA( smallFont->FontSize, FLT_MAX, 0.0f, item.label );
		draw->AddText( smallFont, smallFont->FontSize, ImVec2( c.x - labelSize.x * 0.5f, c.y + iconSize.y * 0.5f - 4.0f * s ), color, item.label );
	}
	draw->AddCircleFilled( wheelCenter, inner - 4.0f * s, IM_COL32( 32, 33, 37, 255 ), 32 );
	ImFont* smallFont = UI::Font( UI::FONT_SMALL );
	const char* centerText = hot >= 0 ? wheelItems[hot].label : "Space";
	const ImVec2 centerSize = smallFont->CalcTextSizeA( smallFont->FontSize, FLT_MAX, 0.0f, centerText );
	draw->AddText( smallFont, smallFont->FontSize, ImVec2( wheelCenter.x - centerSize.x * 0.5f, wheelCenter.y - centerSize.y * 0.5f ), IM_COL32( 200, 201, 205, 255 ), centerText );

	if( !spaceDown || ImGui::IsMouseClicked( ImGuiMouseButton_Left ) )
	{
		if( hot >= 0 )
		{
			if( wheelItems[hot].tool < 0 )
			{
				TogglePlanView();
			}
			else
			{
				SetTool( ( gizmoMode_t )wheelItems[hot].tool );
			}
		}
		wheelOpen = false;
	}
	return true;
}

// a shape or thing let go of after dragging it out of the dock
static void HandleShapeDrag()
{
	if( draggingShape < 0 && draggingThing.IsEmpty() )
	{
		return;
	}
	ImGuiIO& io = ImGui::GetIO();
	idStr label;
	if( draggingShape >= 0 )
	{
		label = ShapeName( ( shapeType_t )draggingShape );
	}
	else if( draggingThing.Cmpn( "light:", 6 ) == 0 )
	{
		label = "Light";
	}
	else if( draggingThing.Cmpn( "piece:", 6 ) == 0 )
	{
		label = draggingThing.c_str() + 6;
	}
	else if( draggingThing.Cmpn( "model:", 6 ) == 0 || draggingThing.Cmpn( "sound:", 6 ) == 0 )
	{
		label = draggingThing.c_str() + 6;
	}
	else
	{
		const idDeclEntityDef* def = static_cast<const idDeclEntityDef*>( declManager->FindType( DECL_ENTITYDEF, draggingThing, false ) );
		label = def != NULL ? ThingLabel( def ) : draggingThing.c_str();
	}
	ImDrawList* fg = ImGui::GetForegroundDrawList();
	const ImVec2 textSize = ImGui::CalcTextSize( label.c_str() );
	const ImVec2 at( io.MousePos.x + 16.0f, io.MousePos.y + 12.0f );
	fg->AddRectFilled( ImVec2( at.x - 8.0f, at.y - 4.0f ), ImVec2( at.x + textSize.x + 8.0f, at.y + textSize.y + 4.0f ), UI::AccentU32( 0.92f ), 6.0f );
	fg->AddText( at, IM_COL32( 20, 20, 22, 255 ), label.c_str() );

	if( ImGui::IsMouseDown( ImGuiMouseButton_Left ) )
	{
		return;
	}

	// dropped: over the view (not over a panel) places it there
	const bool overPanel = ImGui::IsWindowHovered( ImGuiHoveredFlags_AnyWindow | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem );
	if( !overPanel )
	{
		idVec3 point;
		bool havePoint = false;
		if( planView )
		{
			ImVec2 mins, maxs;
			if( PlanViewRect( mins, maxs ) )
			{
				const idVec2 p = ScreenToPlan( io.MousePos, mins, maxs );
				point = SnapToGrid( idVec3( p.x, p.y, view.gridZ ) );
				havePoint = true;
				if( draggingShape >= 0 )
				{
					const idVec3 size = ShapeDefaultSize( ( shapeType_t )draggingShape );
					const idVec3 corner = SnapToGrid( idVec3( p.x - size.x * 0.5f, p.y - size.y * 0.5f, view.gridZ ) );
					MakeAndAddShape( ( shapeType_t )draggingShape, idBounds( corner, corner + size ) );
				}
			}
		}
		else
		{
			if( draggingShape >= 0 )
			{
				PlaceShapeAt( ( shapeType_t )draggingShape, io.MousePos.x, io.MousePos.y );
			}
			point = PlacementPointAt( io.MousePos.x, io.MousePos.y );
			havePoint = true;
		}

		if( havePoint && draggingShape < 0 && document.IsOpen() )
		{
			if( draggingThing.Cmpn( "light:", 6 ) == 0 )
			{
				const int preset = idMath::ClampInt( 0, ( int )( sizeof( lightPresets ) / sizeof( lightPresets[0] ) ) - 1, atoi( draggingThing.c_str() + 6 ) );
				PlaceLight( lightPresets[preset], point );
			}
			else if( draggingThing.Cmpn( "piece:", 6 ) == 0 )
			{
				PlacePiece( draggingThing.c_str() + 6, point );
			}
			else if( draggingThing.Cmpn( "model:", 6 ) == 0 )
			{
				PlaceModel( draggingThing.c_str() + 6, point );
			}
			else if( draggingThing.Cmpn( "sound:", 6 ) == 0 )
			{
				PlaceSound( draggingThing.c_str() + 6, point );
			}
			else
			{
				document.AddEntity( draggingThing, point );
			}
		}
	}
	draggingShape = -1;
	draggingThing.Clear();
}

/*
-------------------------------------------------------------------------------
	everything over the view
-------------------------------------------------------------------------------
*/

// a big level goes into the view a part at a time: how far it has got
static void DrawLoadingBanner( const ImGuiDockNode* central )
{
	if( !view.IsLoading() )
	{
		return;
	}
	const ImVec2 at( central->Pos.x + central->Size.x * 0.5f, central->Pos.y + central->Size.y * 0.5f );
	if( BeginOverlay( "##loading_banner", at, ImVec2( 0.5f, 0.5f ), 10.0f * UI::Scale() ) )
	{
		ImGui::Text( ICON_MAP_FILE "  Opening %s", Levels::Name( document.Name() ).c_str() );
		ImGui::ProgressBar( view.LoadingProgress(), ImVec2( 300.0f * UI::Scale(), 8.0f * UI::Scale() ), "" );
		ImGui::TextDisabled( "%s", view.LoadingStage() );
	}
	EndOverlay();
}

static void DrawViewOverlay()
{
	ImGuiDockNode* central = ( dockspaceId != 0 ) ? ImGui::DockBuilderGetCentralNode( dockspaceId ) : NULL;
	if( central == NULL || !document.IsOpen() )
	{
		return;
	}
	DrawViewBar( central );
	DrawToolDock( central );
	DrawContextBar();
	DrawPieceEditBanner( central );
	DrawLiveBanner( central );
	DrawLoadingBanner( central );
	DrawProblemMarkers( central );
	Help::DrawLessonStrip( ImVec2( central->Pos.x + central->Size.x, central->Pos.y ) );
}

// the level, with the piece being edited
static void SaveLevel()
{
	if( IsEditingPiece() )
	{
		FinishPieceEdit( PIECE_SAVE_ALL );	// saving keeps the piece too
	}
	if( document.Save() )
	{
		Status( "Saved" );
	}
	mapListDirty = true;
}

static void HandleShortcuts()
{
	ImGuiIO& io = ImGui::GetIO();
	if( io.KeyCtrl && !io.KeyShift && !io.KeyAlt && ImGui::IsKeyPressed( ImGuiKey_K, false ) )
	{
		Find::Open();		// from anywhere, typing or not
		return;
	}
	if( io.WantTextInput || ImGui::IsMouseDown( ImGuiMouseButton_Right ) || Script::HasFocus() || Gui::HasFocus() )
	{
		return;
	}

	if( io.KeyCtrl && ImGui::IsKeyPressed( ImGuiKey_Z, false ) )
	{
		if( io.KeyShift )
		{
			document.Redo();
		}
		else
		{
			document.Undo();
		}
	}
	else if( io.KeyCtrl && ImGui::IsKeyPressed( ImGuiKey_Y, false ) )
	{
		document.Redo();
	}
	else if( ImGui::IsKeyPressed( ImGuiKey_F1, false ) )
	{
		if( io.KeyShift )
		{
			Help::OpenAboutNow();
		}
		else if( Help::Visible() )
		{
			Help::Visible() = false;
		}
		else
		{
			Help::Open( NULL );
		}
	}
	else if( io.KeyCtrl && ImGui::IsKeyPressed( ImGuiKey_B, false ) )
	{
		BuildDocument();
	}
	else if( io.KeyCtrl && ImGui::IsKeyPressed( ImGuiKey_S, false ) )
	{
		SaveLevel();
	}
	else if( GraphView::HasFocus() )
	{
		// the graph's canvas has Delete, Ctrl+D, F and Escape for its nodes
	}
	else if( io.KeyCtrl && ImGui::IsKeyPressed( ImGuiKey_D, false ) )
	{
		document.DuplicateSelection( idVec3( GridSize() * 4.0f, GridSize() * 4.0f, 0.0f ) );
	}
	else if( ImGui::IsKeyPressed( ImGuiKey_Delete, false ) )
	{
		document.DeleteSelection();
	}
	else if( ImGui::IsKeyPressed( ImGuiKey_F, false ) )
	{
		FocusSelection();
	}

	else if( ImGui::IsKeyPressed( ImGuiKey_Escape, false ) )
	{
		if( drawStage != DRAW_NONE )
		{
			CancelBrushDraw();
		}
		else if( gizmoMode == GIZMO_CLIP && clipPoints.Num() > 0 )
		{
			clipPoints.Clear();
		}
		else if( gizmoMode == GIZMO_VERTEX && cornerSelection.Num() > 0 )
		{
			cornerSelection.Clear();
		}
		else
		{
			document.selection.Clear();
		}
	}
	else if( gizmoMode == GIZMO_CLIP && ImGui::IsKeyPressed( ImGuiKey_Enter, false ) )
	{
		ApplyClip();
	}
	else if( gizmoMode == GIZMO_CLIP && ImGui::IsKeyPressed( ImGuiKey_Tab, false ) )
	{
		clipKeep = ( clipKeep + 1 ) % 3;
	}
	else if( gizmoMode == GIZMO_CLIP && ImGui::IsKeyPressed( ImGuiKey_Backspace, false ) && clipPoints.Num() > 0 )
	{
		clipPoints.RemoveIndex( clipPoints.Num() - 1 );
	}
	else if( !io.KeyCtrl && ImGui::IsKeyPressed( ImGuiKey_B, false ) )
	{
		SetTool( GIZMO_BRUSH );
	}
	else if( !io.KeyCtrl && ImGui::IsKeyPressed( ImGuiKey_P, false ) )
	{
		SetTool( GIZMO_PAINT );
	}
	else if( !io.KeyCtrl && ImGui::IsKeyPressed( ImGuiKey_I, false ) )
	{
		SetTool( GIZMO_PAINT );
		paintPicking = true;
	}
	else if( !io.KeyCtrl && ImGui::IsKeyPressed( ImGuiKey_T, false ) )
	{
		TogglePlanView();
	}
	else if( ImGui::IsKeyPressed( ImGuiKey_Comma, false ) )
	{
		TurnSelection( 90.0f );
	}
	else if( ImGui::IsKeyPressed( ImGuiKey_Period, false ) )
	{
		TurnSelection( -90.0f );
	}
	else if( !io.KeyCtrl && ImGui::IsKeyPressed( ImGuiKey_C, false ) )
	{
		SetTool( GIZMO_CLIP );
	}
	else if( !io.KeyCtrl && ImGui::IsKeyPressed( ImGuiKey_V, false ) )
	{
		SetTool( GIZMO_VERTEX );
	}
	else if( !io.KeyCtrl && ImGui::IsKeyPressed( ImGuiKey_W, false ) )
	{
		SetTool( GIZMO_MOVE );
	}
	else if( !io.KeyCtrl && ImGui::IsKeyPressed( ImGuiKey_E, false ) )
	{
		SetTool( GIZMO_ROTATE );
	}
	else if( !io.KeyCtrl && ImGui::IsKeyPressed( ImGuiKey_R, false ) )
	{
		SetTool( GIZMO_RESIZE );
	}
	else if( ImGui::IsKeyPressed( ImGuiKey_LeftBracket, false ) )
	{
		editor_gridSize.SetInteger( Max( 1, editor_gridSize.GetInteger() / 2 ) );
		Status( va( "Grid %d", editor_gridSize.GetInteger() ) );
	}
	else if( ImGui::IsKeyPressed( ImGuiKey_RightBracket, false ) )
	{
		editor_gridSize.SetInteger( Min( 256, editor_gridSize.GetInteger() * 2 ) );
		Status( va( "Grid %d", editor_gridSize.GetInteger() ) );
	}
	else if( !io.KeyCtrl )
	{
		// 1-5 switch the dock's tabs
		for( int i = 0; i < MODE_COUNT; i++ )
		{
			if( ImGui::IsKeyPressed( ( ImGuiKey )( ImGuiKey_1 + i ), false ) )
			{
				SetMode( ( editMode_t )i );
			}
		}
	}
}

// what Alt + left drag orbits: the selection, else what's in the middle of the view
static idVec3 OrbitPivot()
{
	idBounds bounds;
	if( document.SelectionBounds( bounds ) )
	{
		return bounds.GetCenter();
	}
	const ImVec2 size = ImGui::GetIO().DisplaySize;
	idVec3 point, normal;
	if( view.Trace( document, size.x * 0.5f, size.y * 0.5f, point, normal ) )
	{
		return point;
	}
	return view.camera.origin + view.camera.Axis()[0] * 512.0f;
}

static void HandleViewport()
{
	ImGuiIO& io = ImGui::GetIO();
	const bool hovered = !io.WantCaptureMouse;
	view.gridSize = GridSize();

	const bool dragging = draggingShape >= 0 || !draggingThing.IsEmpty();
	const bool wheel = HandleToolWheel( hovered && !dragging );

	if( planView )
	{
		EndGizmoDrag();
		EndCornerDrag( true );
		DrawPlanView( hovered && !dragging && !wheel );
		DrawViewOverlay();
		HandleShapeDrag();
		if( !wheel )
		{
			HandleShortcuts();
		}
		return;
	}

	if( hovered && !wheel && io.KeyAlt && ImGui::IsMouseClicked( ImGuiMouseButton_Left ) )
	{
		view.orbitPivot = OrbitPivot();
	}
	const bool navigating = view.UpdateCamera( hovered && !dragging && !wheel );
	if( navigating )
	{
		ImGuiIO& navIO = ImGui::GetIO();
		if( navIO.MouseDown[ImGuiMouseButton_Right] )
		{
			Help::Event( "camera.look" );
			if( ImGui::IsKeyDown( ImGuiKey_W ) || ImGui::IsKeyDown( ImGuiKey_A ) || ImGui::IsKeyDown( ImGuiKey_S ) || ImGui::IsKeyDown( ImGuiKey_D ) ||
					ImGui::IsKeyDown( ImGuiKey_Q ) || ImGui::IsKeyDown( ImGuiKey_E ) )
			{
				Help::Event( "camera.fly" );
			}
		}
		else if( navIO.MouseDown[ImGuiMouseButton_Middle] )
		{
			Help::Event( "camera.pan" );
		}
		else if( navIO.KeyAlt && navIO.MouseDown[ImGuiMouseButton_Left] )
		{
			Help::Event( "camera.orbit" );
		}
	}

	if( gizmoMode == GIZMO_CLIP )
	{
		EndGizmoDrag();
		DrawClipTool();
	}
	else if( gizmoMode == GIZMO_VERTEX )
	{
		EndGizmoDrag();
		DrawCornerTool();
	}
	else if( gizmoMode == GIZMO_BRUSH )
	{
		EndGizmoDrag();
		EndCornerDrag( true );
		DrawBrushToolPreview();
	}
	else if( gizmoMode == GIZMO_PAINT )
	{
		EndGizmoDrag();
		EndCornerDrag( true );
	}
	else
	{
		EndCornerDrag( true );
		DrawGizmo();
	}
	Cutscene::DrawInView( DrawScreenLine );
	Cutscene::DrawDoomInView( DrawScreenLine );
	DrawViewOverlay();
	HandleShapeDrag();

	if( wheel )
	{
		return;
	}
	if( navigating || io.KeyAlt || dragging )
	{
		HandleShortcuts();
		return;
	}

	if( gizmoMode == GIZMO_PAINT )
	{
		if( hovered && ImGui::IsMouseClicked( ImGuiMouseButton_Left ) )
		{
			PaintClick( io.MousePos.x, io.MousePos.y, io.KeyCtrl );
		}
		HandleShortcuts();
		return;
	}

	if( gizmoMode == GIZMO_BRUSH )
	{
		HandleBrushTool( hovered );
		HandleShortcuts();
		return;
	}

	// click selects, Ctrl+click adds or removes, Shift+click picks faces
	if( hovered && ImGui::IsMouseClicked( ImGuiMouseButton_Left ) && !ImGuizmo::IsOver() && !ImGuizmo::IsUsing() )
	{
		idList<Selection> brushes;
		document.SelectedBrushes( brushes );
		if( gizmoMode == GIZMO_CLIP && brushes.Num() > 0 )
		{
			ClipToolClick( io.MousePos.x, io.MousePos.y );
		}
		else if( gizmoMode == GIZMO_VERTEX && CornerToolClick( io.MousePos.x, io.MousePos.y, io.KeyCtrl ) )
		{
			// picked a corner
		}
		else if( io.KeyShift )
		{
			const Selection face = view.Pick( document, io.MousePos.x, io.MousePos.y, true );
			if( face.IsFace() )
			{
				if( document.selection.IsFaces() )
				{
					document.selection.Toggle( face );
				}
				else
				{
					document.selection.Set( face );
				}
			}
		}
		else
		{
			const Selection hit = view.Pick( document, io.MousePos.x, io.MousePos.y );
			if( !io.KeyCtrl && !hit.IsEmpty() && ImGui::IsMouseDoubleClicked( ImGuiMouseButton_Left ) && !IsEditingPiece() && TopAnchorOf( document.Map(), hit ) >= 0 )
			{
				document.selection.Set( hit );	// just this part of the copy
				Status( "Just this part: what you change now is this copy's alone" );
				Help::Event( "select.part" );
			}
			else
			{
				SelectHit( hit, io.KeyCtrl );
			}
		}
	}

	HandleShortcuts();
}

/*
===============================================================================

	Public interface

===============================================================================
*/

bool IsEditorMode()
{
	return editor.GetBool();
}

bool IsEditing()
{
	return IsEditorMode() && ( !IsPlaying() || playPaused );
}

bool IsPlayPaused()
{
	return IsEditorMode() && IsPlaying() && playPaused;
}

// a script error the game stopped on: Problems and the Script panel show it at the next frame
static bool scriptErrorShown = true;

// any other error the game stopped on: a window says so at the next frame
static idStr gameStoppedOn;

void NoteGameError( const char* message )
{
	if( !IsEditorMode() || message == NULL )
	{
		return;
	}
	if( Script::NoteGameError( message ) )
	{
		scriptErrorShown = false;
	}
	else if( IsPlaying() )
	{
		gameStoppedOn = message;
		gameStoppedOn.StripTrailingWhitespace();
	}
}

// the thing in the level an error names between quotes, 0 for none
static int ThingNamedIn( const idStr& text )
{
	for( int e = 1; document.Map() != NULL && e < document.Map()->GetNumEntities(); e++ )
	{
		const char* name = document.Map()->GetEntity( e )->epairs.GetString( "name" );
		if( name[0] != '\0' && ( text.Find( va( "'%s'", name ) ) >= 0 || text.Find( va( "\"%s\"", name ) ) >= 0 ) )
		{
			return e;
		}
	}
	return 0;
}

static void DrawGameStopped()
{
	static idStr words;
	static bool open = false;
	if( gameStoppedOn.Length() > 0 && !IsPlaying() )
	{
		words = gameStoppedOn;
		gameStoppedOn.Clear();
		open = true;
		common->Printf( "Editor: the game stopped: %s\n", words.c_str() );
		ImGui::OpenPopup( "The game stopped" );
	}
	if( !open )
	{
		return;
	}
	ImGui::SetNextWindowSize( ImVec2( 480.0f * UI::Scale(), 0.0f ) );
	if( !ImGui::BeginPopupModal( "The game stopped", NULL, ImGuiWindowFlags_NoResize ) )
	{
		open = false;
		return;
	}
	ImGui::PushTextWrapPos( 0.0f );
	ImGui::TextUnformatted( "It met something it couldn't go on with. Your level is as you left it. The game's own words:" );
	ImGui::Spacing();
	ImGui::TextColored( UI::Warn(), "%s", words.c_str() );
	ImGui::PopTextWrapPos();
	ImGui::Spacing();
	const int e = ThingNamedIn( words );
	if( e > 0 )
	{
		if( ImGui::Button( va( "Show %s", document.Map()->GetEntity( e )->epairs.GetString( "name" ) ) ) )
		{
			document.selection.Set( Selection( e ) );
			FocusSelection();
			open = false;
			ImGui::CloseCurrentPopup();
		}
		UI::Tip( "Selects the thing it names, to change it or take it away" );
		ImGui::SameLine();
	}
	if( ImGui::Button( "Close" ) || ImGui::IsKeyPressed( ImGuiKey_Escape ) )
	{
		open = false;
		ImGui::CloseCurrentPopup();
	}
	ImGui::EndPopup();
}

/*
===============================================================================

	Materials (see EditorMaterials.h)

	The Material panel shows one material: a picture of it, where it's used,
	and, for materials made in the editor, its preset, pictures, look and
	behaviour. Changes are written to its .mtr file when a control is let go,
	the level shows them straight away, and undo covers them. Pictures dropped
	on the editor become materials, or fill the open material's slots when
	they're dropped on the panel.

===============================================================================
*/

static idStr		matDecl;					// the material shown in the panel
static idStr		matName;					// its editor name, when the editor made it
static float		matMakeBumps = 0.5f;		// Make bumps and roughness: how deep
static Materials::settings_t	matSettings;	// the panel's working copy
static int			matLoadedFor = -1;			// reload the working copy when this changes
static int			matLoadCounter = 0;
static bool			matPanelHovered = false;	// last frame: pictures dropped on it fill its slots
static bool			matFocus = false;
static bool			newMaterialRequest = false;
static char			newMaterialName[64];
static int			newMaterialPreset = 0;
static idStr		materialError;

static bool MaterialListed( const char* declName )
{
	return declName[0] != '_' && idStr::Icmpn( declName, "editorpic/", 10 ) != 0 && idStr::Icmpn( declName, "lighteditor/", 12 ) != 0;
}

static void ReloadMaterialPanel()
{
	matLoadCounter++;
}

static void LoadMaterialPanel()
{
	matLoadedFor = matLoadCounter;
	matName = Materials::EditableName( matDecl );
	if( matName.Length() > 0 )
	{
		Materials::Load( matName, matSettings );
	}
}

static void OpenMaterialPanel( const char* declName )
{
	matDecl = declName;
	showMaterialPanel = true;
	matFocus = true;
	ReloadMaterialPanel();
	LoadMaterialPanel();
	Help::Event( "material.open" );
}

static void RequestNewMaterial()
{
	newMaterialRequest = true;
}

// undo put material files back: load whatever changed, and show it
static void MaterialFilesRestored()
{
	ForgetThumbnails();
	declManager->Reload( false );
	ReloadMaterialPanel();
	LoadMaterialPanel();
}

// a material's picture, drawn flat; a click on it returns true
// thumbnails are made only for tiles on screen, a few a frame: a game's data has thousands of
// materials, and making them all in one frame (parsing each and loading its picture) froze the editor
static idHashIndex			thumbHash;
static idStrList			thumbNames;
static idList<const idMaterial*>	thumbMaterials;
static int					thumbFrame = -1;
static int					thumbsMadeThisFrame = 0;

static const idMaterial* CachedThumbnail( const char* declName, bool visible )
{
	const int key = thumbHash.GenerateKey( declName, false );
	for( int i = thumbHash.First( key ); i != -1; i = thumbHash.Next( i ) )
	{
		if( thumbNames[i].Icmp( declName ) == 0 )
		{
			return thumbMaterials[i];
		}
	}
	if( !visible )
	{
		return NULL;
	}
	const int frame = ImGui::GetFrameCount();
	if( frame != thumbFrame )
	{
		thumbFrame = frame;
		thumbsMadeThisFrame = 0;
	}
	if( thumbsMadeThisFrame >= 4 )
	{
		return NULL;		// next frame
	}
	thumbsMadeThisFrame++;
	const idMaterial* thumb = Materials::Thumbnail( declName );
	const int index = thumbNames.Append( declName );
	thumbMaterials.Append( thumb );
	thumbHash.Add( key, index );
	return thumb;
}

// a material changed: its thumbnail is made again
static void ForgetThumbnails()
{
	thumbHash.Clear();
	thumbNames.Clear();
	thumbMaterials.Clear();
}

static bool DrawMaterialThumb( const char* declName, float size, bool selected )
{
	const idMaterial* thumb = CachedThumbnail( declName, ImGui::IsRectVisible( ImVec2( size, size ) ) );
	const ImVec2 at = ImGui::GetCursorScreenPos();
	ImGui::PushID( declName );
	const bool clicked = ImGui::InvisibleButton( "thumb", ImVec2( size, size ) );
	ImGui::PopID();
	ImDrawList* draw = ImGui::GetWindowDrawList();
	const ImVec2 end( at.x + size, at.y + size );
	draw->AddRectFilled( at, end, IM_COL32( 30, 34, 40, 255 ), 4.0f * UI::Scale() );
	if( thumb != NULL )
	{
		draw->AddImageRounded( ( ImTextureID )thumb, at, end, ImVec2( 0, 0 ), ImVec2( 1, 1 ), IM_COL32_WHITE, 4.0f * UI::Scale() );
	}
	else
	{
		const ImVec2 iconSize = ImGui::CalcTextSize( ICON_MATERIAL );
		draw->AddText( ImVec2( at.x + ( size - iconSize.x ) * 0.5f, at.y + ( size - iconSize.y ) * 0.5f ), ImGui::GetColorU32( UI::Muted() ), ICON_MATERIAL );
	}
	if( selected || ImGui::IsItemHovered() )
	{
		draw->AddRect( at, end, ImGui::GetColorU32( selected ? UI::Accent() : UI::Muted() ), 4.0f * UI::Scale(), 0, selected ? 2.0f : 1.0f );
	}
	return clicked;
}

// a picture by its project path, drawn flat
static void DrawPictureThumb( const idStr& picture, float size )
{
	const ImVec2 at = ImGui::GetCursorScreenPos();
	ImGui::Dummy( ImVec2( size, size ) );
	ImDrawList* draw = ImGui::GetWindowDrawList();
	const ImVec2 end( at.x + size, at.y + size );
	draw->AddRectFilled( at, end, IM_COL32( 30, 34, 40, 255 ), 4.0f * UI::Scale() );
	if( picture.Length() > 0 )
	{
		idStr image = picture;
		image.StripFileExtension();
		const idMaterial* mat = declManager->FindMaterial( va( "editorpic/%s", image.c_str() ) );
		draw->AddImageRounded( ( ImTextureID )mat, at, end, ImVec2( 0, 0 ), ImVec2( 1, 1 ), IM_COL32_WHITE, 4.0f * UI::Scale() );
	}
	else
	{
		draw->AddRect( at, end, ImGui::GetColorU32( UI::Muted( ) ), 4.0f * UI::Scale(), 0, 1.0f );
		const ImVec2 plus = ImGui::CalcTextSize( ICON_PLUS );
		draw->AddText( ImVec2( at.x + ( size - plus.x ) * 0.5f, at.y + ( size - plus.y ) * 0.5f ), ImGui::GetColorU32( UI::Muted() ), ICON_PLUS );
	}
}

// write the working copy, as one undo step when a level is open
static bool SaveMaterial( const char* label )
{
	ForgetThumbnails();
	if( matName.Length() == 0 )
	{
		return false;
	}
	matSettings.preset = matSettings.preset.Length() > 0 ? matSettings.preset : idStr( "Custom" );
	idStr before, after, error;
	const bool existed = fileSystem->ReadFile( Materials::FilePath( matName ), NULL, NULL ) > 0;
	const bool recordUndo = document.IsOpen() && !document.IsChangeOpen();
	if( recordUndo )
	{
		document.BeginChange( label );
	}
	const bool ok = Materials::Save( matName, matSettings, error, &before, &after );
	if( recordUndo )
	{
		if( ok && before != after )
		{
			document.RecordFileWrite( Materials::FilePath( matName ), existed, before, after );
			document.EndChange();
		}
		else
		{
			document.CancelChange();
		}
	}
	if( !ok )
	{
		materialError = error;
		Status( error );
	}
	else
	{
		materialError.Clear();
		Help::Event( "material.changed" );
	}
	return ok;
}

// pictures go into the open material's slots, by what their names say
static void FillSlotsFromPictures( const idStrList& files )
{
	idStr error;
	int placed = 0;
	for( int i = 0; i < files.Num(); i++ )
	{
		bool known;
		const Materials::slot_t slot = Materials::GuessSlot( files[i], known );
		if( Materials::SetPicture( matName, matSettings, slot, files[i], error ) )
		{
			placed++;
			if( slot == Materials::SLOT_GLOW && matSettings.glow <= 0.0f )
			{
				matSettings.glow = 1.0f;
			}
		}
	}
	if( placed > 0 && SaveMaterial( "Add pictures to material" ) )
	{
		Status( va( "Put %d picture%s into %s.", placed, placed == 1 ? "" : "s", matName.c_str() ) );
	}
	else if( error.Length() > 0 )
	{
		Status( error );
	}
}

static void MaterialsUpdate()
{
	idStrList files;
	if( Materials::TakeDroppedPictures( files ) && !IsPlaying() )
	{
		if( showMaterialPanel && matPanelHovered && matName.Length() > 0 )
		{
			FillSlotsFromPictures( files );
			return;
		}
		idStrList made;
		idStr message;
		if( Materials::CreateFromPictures( files, made, message ) )
		{
			currentMaterial = Materials::DeclName( made[0] );
			OpenMaterialPanel( currentMaterial );
			Help::Event( "material.made" );
		}
		Status( message );
	}
}

static void DrawNewMaterialDialog()
{
	if( newMaterialRequest )
	{
		newMaterialRequest = false;
		idStr::Copynz( newMaterialName, Materials::UniqueName( "new_material" ), sizeof( newMaterialName ) );
		ImGui::OpenPopup( "New material" );
	}
	ImGui::SetNextWindowSize( ImVec2( 440.0f * UI::Scale(), 0.0f ) );
	if( !ImGui::BeginPopupModal( "New material", NULL, ImGuiWindowFlags_NoResize ) )
	{
		return;
	}
	UI::Hint( "Pick what it's like; you can add pictures and change everything after. Quicker still: drop a set of pictures (colour, normal, roughness ...) on the editor and they become a material." );
	ImGui::Spacing();
	UI::FieldLabel( "Name" );
	ImGui::SetNextItemWidth( -FLT_MIN );
	ImGui::InputText( "##newmatname", newMaterialName, sizeof( newMaterialName ) );
	UI::FieldLabel( "Like" );
	int presetCount = 0;
	const Materials::preset_t* presets = Materials::Presets( presetCount );
	ImGui::SetNextItemWidth( -FLT_MIN );
	if( ImGui::BeginCombo( "##newmatpreset", presets[newMaterialPreset].name ) )
	{
		for( int i = 0; i < presetCount; i++ )
		{
			if( ImGui::Selectable( presets[i].name, i == newMaterialPreset ) )
			{
				newMaterialPreset = i;
			}
			UI::Tip( presets[i].hint );
		}
		ImGui::EndCombo();
	}
	Hint( presets[newMaterialPreset].hint );
	ImGui::Spacing();
	if( UI::ColorButton( ICON_PLUS "  Make it", UI::Accent() ) )
	{
		const idStr name = Materials::UniqueName( newMaterialName );
		idStr error;
		if( Materials::Create( name, presets[newMaterialPreset].name, error ) )
		{
			currentMaterial = Materials::DeclName( name );
			OpenMaterialPanel( currentMaterial );
			Status( va( "Made %s. Add pictures in the Material panel, or drop them on it.", name.c_str() ) );
			Help::Event( "material.made" );
			ImGui::CloseCurrentPopup();
		}
		else
		{
			Status( error );
		}
	}
	ImGui::SameLine();
	if( ImGui::Button( "Cancel" ) || ImGui::IsKeyPressed( ImGuiKey_Escape ) )
	{
		ImGui::CloseCurrentPopup();
	}
	ImGui::EndPopup();
}

static void DrawMaterialPanel()
{
	// the first time, it joins the Inspector's tabs
	if( ImGui::FindWindowByName( WINDOW_MATERIAL ) == NULL )
	{
		ImGuiWindow* inspector = ImGui::FindWindowByName( WINDOW_INSPECTOR );
		if( inspector != NULL && inspector->DockId != 0 )
		{
			ImGui::SetNextWindowDockID( inspector->DockId, ImGuiCond_FirstUseEver );
		}
	}
	if( matFocus )
	{
		matFocus = false;
		ImGui::SetNextWindowFocus();
	}
	if( !ImGui::Begin( WINDOW_MATERIAL, &showMaterialPanel ) )
	{
		matPanelHovered = false;
		ImGui::End();
		return;
	}
	matPanelHovered = ImGui::IsWindowHovered( ImGuiHoveredFlags_RootAndChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem );
	if( matDecl.Length() == 0 )
	{
		matDecl = currentMaterial;
	}
	if( matLoadedFor != matLoadCounter )
	{
		LoadMaterialPanel();
	}

	// header: the picture, the name, where it's used
	const float thumb = 72.0f * UI::Scale();
	DrawMaterialThumb( matDecl, thumb );
	ImGui::SameLine();
	ImGui::BeginGroup();
	ImGui::PushFont( UI::Font( UI::FONT_TITLE ) );
	ImGui::TextUnformatted( ShortMaterialName( matDecl ).c_str() );
	ImGui::PopFont();
	ImGui::TextDisabled( "%s", matDecl.c_str() );
	const int uses = Materials::CountUses( document.Map(), matDecl );
	ImGui::TextDisabled( "%s", uses == 0 ? "Not used in this level" : ( uses == 1 ? "On 1 face in this level" : va( "On %d faces in this level", uses ) ) );
	ImGui::EndGroup();
	{
		const float startY = ImGui::GetCursorPosY();
		ImGui::SameLine( ImGui::GetContentRegionMax().x - ImGui::GetFrameHeight() );
		UI::HelpButton( "panels/material", "About the Material panel" );
		ImGui::SetCursorPosY( startY );
	}

	if( ImGui::Button( ICON_PAINT "  Paint with it" ) )
	{
		currentMaterial = matDecl;
		SetMode( MODE_PAINT );
		Status( va( "Painting with %s.", ShortMaterialName( matDecl ).c_str() ) );
	}
	UI::Tip( "Make it the paint material (the Paint tab)" );
	// the buttons wrap when the panel is narrow
	auto nextButton = []( const char* text )
	{
		const float width = ImGui::CalcTextSize( text ).x + ImGui::GetStyle().FramePadding.x * 2.0f;
		const float lastEnd = ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x;
		if( lastEnd + ImGui::GetStyle().ItemSpacing.x + width < ImGui::GetWindowContentRegionMax().x )
		{
			ImGui::SameLine();
		}
	};
	nextButton( ICON_OK "  Put on selection" );
	ImGui::BeginDisabled( document.selection.IsEmpty() );
	if( ImGui::Button( ICON_OK "  Put on selection" ) )
	{
		document.SetMaterial( matDecl );
	}
	ImGui::EndDisabled();
	UI::Tip( "Put it on everything selected: whole brushes, or just the selected faces" );
	nextButton( ICON_PLUS "  New" );
	if( ImGui::Button( ICON_PLUS "  New" ) )
	{
		RequestNewMaterial();
	}
	UI::Tip( "Make a new material" );
	ImGui::Spacing();

	if( matName.Length() == 0 )
	{
		const idMaterial* mat = declManager->FindMaterial( matDecl, false );
		if( mat == NULL || mat->GetState() == DS_DEFAULTED )
		{
			ImGui::TextColored( UI::Warn(), ICON_WARNING );
			ImGui::SameLine();
			ImGui::TextWrapped( "There's no material called %s.", matDecl.c_str() );
		}
		else
		{
			UI::Hint( va( "This material comes from %s, written by hand or made by bringing in a model, so the panel can't change it. Make an editable copy to change it here; the copy uses the same pictures.", mat->GetFileName() ) );
			if( ImGui::Button( ICON_DUPLICATE "  Make an editable copy" ) )
			{
				idStr name, error;
				if( Materials::MakeEditableCopy( matDecl, name, error ) )
				{
					OpenMaterialPanel( Materials::DeclName( name ) );
					Status( va( "Made %s, an editable copy. Put it on surfaces to use it.", name.c_str() ) );
				}
				else
				{
					Status( error );
				}
			}
		}
		ImGui::End();
		return;
	}

	ImGui::BeginChild( "matsettings" );
	bool changed = false;		// one-shot controls: save now
	const char* label = "Change material";

	// what it's like
	if( UI::BeginCard( "matpreset", ICON_SPARKLES, "Like", "Start from what it's like: a preset sets how rough and shiny it is, whether you can see through it, and what it sounds like underfoot." ) )
	{
		int presetCount = 0;
		const Materials::preset_t* presets = Materials::Presets( presetCount );
		ImGui::SetNextItemWidth( -FLT_MIN );
		if( ImGui::BeginCombo( "##preset", matSettings.preset.c_str() ) )
		{
			for( int i = 0; i < presetCount; i++ )
			{
				if( ImGui::Selectable( presets[i].name, matSettings.preset.Icmp( presets[i].name ) == 0 ) )
				{
					Materials::ApplyPreset( matSettings, presets[i].name );
					changed = true;
					label = "Change material preset";
				}
				UI::Tip( presets[i].hint );
			}
			ImGui::EndCombo();
		}
	}
	UI::EndCard();

	// pictures
	if( UI::BeginCard( "matpictures", ICON_MATERIAL, "Pictures", "The pictures it's made of. Drop picture files on this panel to put them in (which goes where is worked out from their names), or choose one for a slot." ) )
	{
		const float pic = 52.0f * UI::Scale();
		for( int i = 0; i < Materials::SLOT_COUNT; i++ )
		{
			const Materials::slot_t slot = ( Materials::slot_t )i;
			ImGui::PushID( i );
			DrawPictureThumb( matSettings.pictures[i], pic );
			UI::Tip( Materials::SlotHint( slot ) );
			ImGui::SameLine();
			ImGui::BeginGroup();
			ImGui::TextUnformatted( Materials::SlotLabel( slot ) );
			if( ImGui::SmallButton( matSettings.pictures[i].Length() > 0 ? "Change" : "Choose" ) )
			{
				char path[MAX_OSPATH] = "";
				if( Sys_OpenFileDialog( va( "Choose the %s picture", Materials::SlotLabel( slot ) ), "Pictures|*.png;*.jpg;*.jpeg;*.tga;*.bmp", path, sizeof( path ) ) )
				{
					idStr error;
					if( Materials::SetPicture( matName, matSettings, slot, path, error ) )
					{
						changed = true;
						label = "Choose material picture";
						if( slot == Materials::SLOT_GLOW && matSettings.glow <= 0.0f )
						{
							matSettings.glow = 1.0f;
						}
					}
					else
					{
						Status( error );
					}
				}
			}
			if( matSettings.pictures[i].Length() > 0 )
			{
				ImGui::SameLine();
				if( ImGui::SmallButton( ICON_CLOSE ) )
				{
					matSettings.pictures[i].Clear();
					changed = true;
					label = "Remove material picture";
				}
				UI::Tip( "Take this picture out" );
			}
			ImGui::EndGroup();
			ImGui::PopID();
			if( i % 2 == 0 && ImGui::GetContentRegionAvail().x > pic * 4.5f )
			{
				ImGui::SameLine( ImGui::GetContentRegionAvail().x * 0.5f + ImGui::GetCursorPosX() * 0.5f );
			}
		}

		// one colour picture is enough: the bumps and roughness can be made from it
		if( matSettings.pictures[Materials::SLOT_COLOR].Length() > 0 )
		{
			ImGui::Spacing();
			UI::SectionLabel( "Made from the colour picture" );
			UI::FieldLabel( "Bumps" );
			ImGui::SetNextItemWidth( -FLT_MIN );
			ImGui::SliderFloat( "##makebumps", &matMakeBumps, 0.0f, 1.0f, matMakeBumps < 0.05f ? "Flat" : matMakeBumps < 0.4f ? "Gentle" : matMakeBumps < 0.75f ? "Clear" : "Deep" );
			UI::Tip( "How deep the bumps look: light parts of the picture are read as raised, dark parts as dents" );
			const bool hasNormal = matSettings.pictures[Materials::SLOT_NORMAL].Length() > 0;
			const bool hasRough = matSettings.pictures[Materials::SLOT_ROUGH].Length() > 0;
			if( ImGui::Button( ICON_SPARKLES "  Make bumps and roughness", ImVec2( -FLT_MIN, 0 ) ) )
			{
				idStr error;
				if( Materials::MakeFromColor( matName, matSettings, matMakeBumps, matSettings.roughness, true, true, error ) )
				{
					changed = true;
					label = "Make pictures from colour";
					Status( "Made the bumps and roughness pictures from the colour picture." );
				}
				else
				{
					Status( error );
				}
			}
			UI::Tip( hasNormal || hasRough ? "Replaces the bumps and roughness pictures with ones made from the colour picture (undo brings yours back). The Roughness slider below sets how rough it is overall." :
					 "Makes a bumps (normal) picture and a roughness picture from the colour picture, so one picture gives a full material. The Roughness slider below sets how rough it is overall." );
		}
	}
	UI::EndCard();

	// how it looks
	bool commit = false;		// drags and sliders: save when let go
	if( UI::BeginCard( "matlook", ICON_EYE, "Look", "Colour, how rough or shiny it is, and whether you can see through it." ) )
	{
		UI::FieldLabel( "Tint" );
		ImGui::SetNextItemWidth( -FLT_MIN );
		ImGui::ColorEdit3( "##tint", matSettings.tint.ToFloatPtr(), ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel );
		commit |= ImGui::IsItemDeactivatedAfterEdit();
		UI::Tip( matSettings.pictures[Materials::SLOT_COLOR].Length() > 0 ? "Tints the colour picture" : "The colour of the surface (there's no colour picture)" );

		UI::FieldLabel( "Roughness" );
		ImGui::BeginDisabled( matSettings.pictures[Materials::SLOT_ROUGH].Length() > 0 );
		ImGui::SetNextItemWidth( -FLT_MIN );
		ImGui::SliderFloat( "##rough", &matSettings.roughness, 0.0f, 1.0f, matSettings.pictures[Materials::SLOT_ROUGH].Length() > 0 ? "from the picture" : "%.2f" );
		commit |= ImGui::IsItemDeactivatedAfterEdit();
		ImGui::EndDisabled();
		UI::Tip( "0 is smooth and shiny, like polished stone; 1 is rough and matte, like chalk" );

		UI::FieldLabel( "Metal" );
		ImGui::BeginDisabled( matSettings.pictures[Materials::SLOT_METAL].Length() > 0 );
		ImGui::SetNextItemWidth( -FLT_MIN );
		ImGui::SliderFloat( "##metal", &matSettings.metal, 0.0f, 1.0f, matSettings.pictures[Materials::SLOT_METAL].Length() > 0 ? "from the picture" : "%.2f" );
		commit |= ImGui::IsItemDeactivatedAfterEdit();
		ImGui::EndDisabled();
		UI::Tip( "1 for bare metal, 0 for everything else (painted metal included)" );

		UI::FieldLabel( "Glow" );
		ImGui::SetNextItemWidth( -FLT_MIN );
		ImGui::SliderFloat( "##glow", &matSettings.glow, 0.0f, 4.0f, matSettings.glow <= 0.0f ? "none" : "%.2f" );
		commit |= ImGui::IsItemDeactivatedAfterEdit();
		UI::Tip( "How bright it glows. It shines without light, but doesn't light the room: add a light for that." );

		UI::FieldLabel( "See-through" );
		static const char* seeLabels[] = { "No", "Cut out (from the colour picture's transparency)", "See-through all over (glass, water)" };
		ImGui::SetNextItemWidth( -FLT_MIN );
		if( ImGui::BeginCombo( "##see", seeLabels[matSettings.transparency] ) )
		{
			for( int i = 0; i < 3; i++ )
			{
				if( ImGui::Selectable( seeLabels[i], matSettings.transparency == i ) )
				{
					matSettings.transparency = i;
					changed = true;
					label = "Change material transparency";
				}
			}
			ImGui::EndCombo();
		}
		if( matSettings.transparency == Materials::SEE_THROUGH )
		{
			UI::FieldLabel( "Opacity" );
			ImGui::SetNextItemWidth( -FLT_MIN );
			ImGui::SliderFloat( "##opacity", &matSettings.opacity, 0.0f, 1.0f, "%.2f" );
			commit |= ImGui::IsItemDeactivatedAfterEdit();
			UI::Hint( "See-through materials aren't lit by lights, so keep them for glass, water and the like." );
		}
	}
	UI::EndCard();

	// how it behaves
	if( UI::BeginCardAt( 1, "matbehave", ICON_SETTINGS, "Behaviour", "What happens when things touch it, and how it casts shadows." ) )
	{
		int surfaceCount = 0;
		const char** surfaces = Materials::SurfaceTypes( surfaceCount );
		UI::FieldLabel( "Sounds like" );
		ImGui::SetNextItemWidth( -FLT_MIN );
		if( ImGui::BeginCombo( "##surface", matSettings.surface.c_str() ) )
		{
			for( int i = 0; i < surfaceCount; i++ )
			{
				if( ImGui::Selectable( surfaces[i], matSettings.surface.Icmp( surfaces[i] ) == 0 ) )
				{
					matSettings.surface = surfaces[i];
					changed = true;
					label = "Change material surface";
				}
			}
			ImGui::EndCombo();
		}
		UI::Tip( "The surface type: which footsteps and impact effects the game uses on it" );
		changed |= ImGui::Checkbox( "Both sides", &matSettings.twoSided );
		UI::Tip( "Draw the back of the surface too, for thin things like leaves, fences and cloth" );
		changed |= ImGui::Checkbox( "Casts shadows", &matSettings.shadows );
		changed |= ImGui::Checkbox( "Solid", &matSettings.solid );
		UI::Tip( "The player and things bump into it. Untick for things you can walk through, like curtains or water" );
	}
	UI::EndCard();

	// Control: the file this material writes, as the engine reads it
	if( UI::BeginCardAt( 2, "matfile", ICON_MAP_FILE, "File", "The material file Daedalus writes from these settings. The first line inside holds the settings; the rest is made from them." ) )
	{
		const idStr path = Materials::FilePath( matName );
		char* text = NULL;
		if( fileSystem->ReadFile( path, ( void** )&text ) > 0 && text != NULL )
		{
			ImGui::InputTextMultiline( "##mtr", text, strlen( text ) + 1, ImVec2( -FLT_MIN, 220.0f * UI::Scale() ), ImGuiInputTextFlags_ReadOnly );
			fileSystem->FreeFile( text );
		}
		if( ImGui::Button( ICON_OPEN "  Show the file" ) )
		{
			idStr folder = fileSystem->RelativePathToOSPath( path, "fs_basepath" );
			folder.StripFilename();
			Sys_OpenFolder( folder );
		}
	}
	UI::EndCard();

	if( materialError.Length() > 0 )
	{
		ImGui::TextColored( UI::Bad(), ICON_ERROR );
		ImGui::SameLine();
		ImGui::TextWrapped( "%s", materialError.c_str() );
	}
	UI::Hint( va( "Saved in %s. Changes show in the level as soon as you let go, and undo puts them back.", Materials::FilePath( matName ).c_str() ) );
	ImGui::EndChild();

	if( changed || commit )
	{
		SaveMaterial( label );		// the preset name stays: it's where the material started
	}
	ImGui::End();
}

/*
-------------------------------------------------------------------------------
	material console commands (for tests and scripting)
-------------------------------------------------------------------------------
*/

// editorNewMaterial <name> [preset words...]
static void EditorNewMaterial_f( const idCmdArgs& args )
{
	if( args.Argc() < 2 )
	{
		common->Printf( "usage: editorNewMaterial <name> [preset]\n" );
		return;
	}
	const idStr name = Materials::UniqueName( args.Argv( 1 ) );
	idStr error;
	if( Materials::Create( name, args.Argc() > 2 ? args.Args( 2 ) : "Stone", error ) )
	{
		OpenMaterialPanel( Materials::DeclName( name ) );
		common->Printf( "made material %s\n", name.c_str() );
	}
	else
	{
		common->Printf( "couldn't make material: %s\n", error.c_str() );
	}
}

// editorEditMaterial <material>: show it in the panel
static void EditorEditMaterial_f( const idCmdArgs& args )
{
	if( args.Argc() != 2 )
	{
		common->Printf( "usage: editorEditMaterial <material>\n" );
		return;
	}
	OpenMaterialPanel( args.Argv( 1 ) );
	common->Printf( "editing %s (%s)\n", matDecl.c_str(), matName.Length() > 0 ? "editable" : "not editable" );
}

// editorMaterialSetting <setting> <value>: change the panel's material, as the panel would
static void EditorMaterialSetting_f( const idCmdArgs& args )
{
	if( args.Argc() < 3 || matName.Length() == 0 )
	{
		common->Printf( "usage: editorMaterialSetting <preset|tint|roughness|metal|glow|seethrough|opacity|twosided|shadows|solid|surface> <value>, with an editable material in the panel\n" );
		return;
	}
	const idStr key = args.Argv( 1 );
	const idStr value = args.Args( 2 );
	Materials::settings_t& s = matSettings;
	if( key.Icmp( "preset" ) == 0 )
	{
		Materials::ApplyPreset( s, value );
	}
	else if( key.Icmp( "tint" ) == 0 )
	{
		sscanf( value.c_str(), "%f %f %f", &s.tint.x, &s.tint.y, &s.tint.z );
	}
	else if( key.Icmp( "roughness" ) == 0 )
	{
		s.roughness = atof( value );
	}
	else if( key.Icmp( "metal" ) == 0 )
	{
		s.metal = atof( value );
	}
	else if( key.Icmp( "glow" ) == 0 )
	{
		s.glow = atof( value );
	}
	else if( key.Icmp( "seethrough" ) == 0 )
	{
		s.transparency = idMath::ClampInt( 0, 2, atoi( value ) );
	}
	else if( key.Icmp( "opacity" ) == 0 )
	{
		s.opacity = atof( value );
	}
	else if( key.Icmp( "twosided" ) == 0 )
	{
		s.twoSided = atoi( value ) != 0;
	}
	else if( key.Icmp( "shadows" ) == 0 )
	{
		s.shadows = atoi( value ) != 0;
	}
	else if( key.Icmp( "solid" ) == 0 )
	{
		s.solid = atoi( value ) != 0;
	}
	else if( key.Icmp( "surface" ) == 0 )
	{
		s.surface = value;
	}
	else
	{
		common->Printf( "no setting called %s\n", key.c_str() );
		return;
	}
	common->Printf( SaveMaterial( "Change material" ) ? "material %s: %s set\n" : "material %s: couldn't set %s\n", matName.c_str(), key.c_str() );
}

// editorMaterialPicture <slot|auto> <file>|none: put a picture into the panel's material
static void EditorMaterialPicture_f( const idCmdArgs& args )
{
	if( args.Argc() < 3 || matName.Length() == 0 )
	{
		common->Printf( "usage: editorMaterialPicture <color|normal|rough|metal|ao|glow|auto> <file>|none, with an editable material in the panel\n" );
		return;
	}
	const idStr file = args.Args( 2 );
	if( idStr::Icmp( args.Argv( 1 ), "auto" ) == 0 )
	{
		idStrList files;
		files.Append( file );
		FillSlotsFromPictures( files );
		return;
	}
	for( int i = 0; i < Materials::SLOT_COUNT; i++ )
	{
		if( idStr::Icmp( args.Argv( 1 ), Materials::SlotKey( ( Materials::slot_t )i ) ) == 0 )
		{
			idStr error;
			if( !Materials::SetPicture( matName, matSettings, ( Materials::slot_t )i, file.Icmp( "none" ) == 0 ? "" : file.c_str(), error ) )
			{
				common->Printf( "couldn't set the picture: %s\n", error.c_str() );
				return;
			}
			common->Printf( SaveMaterial( "Choose material picture" ) ? "material %s: %s picture set\n" : "material %s: couldn't save\n", matName.c_str(), args.Argv( 1 ) );
			return;
		}
	}
	common->Printf( "no picture slot called %s\n", args.Argv( 1 ) );
}

// editorMaterialFromPictures <file> [file...]: as if the pictures were dropped on the editor
static void EditorMaterialFromPictures_f( const idCmdArgs& args )
{
	for( int i = 1; i < args.Argc(); i++ )
	{
		Materials::QueueDroppedPicture( args.Argv( i ) );
	}
}

// editorMaterialInfo [material]: what the editor knows about a material
static void EditorMaterialInfo_f( const idCmdArgs& args )
{
	const idStr decl = args.Argc() > 1 ? idStr( args.Argv( 1 ) ) : matDecl;
	const idMaterial* mat = declManager->FindMaterial( decl, false );
	const idStr name = Materials::EditableName( decl );
	common->Printf( "material %s: %s, %s, %d stages, %d uses\n", decl.c_str(), mat == NULL ? "missing" : ( mat->GetState() == DS_DEFAULTED ? "defaulted" : "loaded" ),
					name.Length() > 0 ? "editable" : "not editable", mat != NULL ? mat->GetNumStages() : 0, Materials::CountUses( document.Map(), decl ) );
	if( name.Length() > 0 )
	{
		Materials::settings_t s;
		Materials::Load( name, s );
		common->Printf( "  preset %s, tint %.2f %.2f %.2f, roughness %.2f, metal %.2f, glow %.2f, seethrough %d, opacity %.2f, twosided %d, shadows %d, solid %d, surface %s\n",
						s.preset.c_str(), s.tint.x, s.tint.y, s.tint.z, s.roughness, s.metal, s.glow, s.transparency, s.opacity, s.twoSided, s.shadows, s.solid, s.surface.c_str() );
		for( int i = 0; i < Materials::SLOT_COUNT; i++ )
		{
			const idStr& pic = s.pictures[i];
			common->Printf( "  %s picture: %s%s\n", Materials::SlotKey( ( Materials::slot_t )i ), pic.Length() > 0 ? pic.c_str() : "none",
							pic.Length() > 0 && fileSystem->ReadFile( pic, NULL, NULL ) <= 0 ? " (MISSING)" : "" );
		}
	}
	if( mat != NULL )
	{
		common->Printf( "  surface type %d, two-sided %d, casts shadows %d, translucent %d\n", ( int )mat->GetSurfaceType(), mat->GetCullType() == CT_TWO_SIDED, mat->SurfaceCastsShadow(), mat->Coverage() == MC_TRANSLUCENT );
	}
}

static void EditorMaterialCopy_f( const idCmdArgs& args )
{
	if( args.Argc() != 2 )
	{
		common->Printf( "usage: editorMaterialCopy <material>\n" );
		return;
	}
	idStr name, error;
	if( Materials::MakeEditableCopy( args.Argv( 1 ), name, error ) )
	{
		OpenMaterialPanel( Materials::DeclName( name ) );
		common->Printf( "made material %s, a copy of %s\n", name.c_str(), args.Argv( 1 ) );
	}
	else
	{
		common->Printf( "couldn't copy: %s\n", error.c_str() );
	}
}

// editorMaterialMake [bumps 0..1]: make the open material's bumps and roughness from its colour picture
static void EditorMaterialMake_f( const idCmdArgs& args )
{
	if( matName.Length() == 0 )
	{
		common->Printf( "No editable material is open.\n" );
		return;
	}
	idStr error;
	if( !Materials::MakeFromColor( matName, matSettings, args.Argc() > 1 ? atof( args.Argv( 1 ) ) : matMakeBumps, matSettings.roughness, true, true, error ) )
	{
		common->Printf( "Couldn't make the pictures: %s\n", error.c_str() );
		return;
	}
	SaveMaterial( "Make pictures from colour" );
	common->Printf( "Made from colour: %s %s\n", matSettings.pictures[Materials::SLOT_NORMAL].c_str(), matSettings.pictures[Materials::SLOT_ROUGH].c_str() );
}

static void RegisterMaterialCommands()
{
	cmdSystem->AddCommand( "editorMaterialMake", EditorMaterialMake_f, CMD_FL_TOOL, "makes the open material's bumps and roughness pictures from its colour picture" );
	cmdSystem->AddCommand( "editorNewMaterial", EditorNewMaterial_f, CMD_FL_SYSTEM, "makes a material: editorNewMaterial <name> [preset]" );
	cmdSystem->AddCommand( "editorEditMaterial", EditorEditMaterial_f, CMD_FL_SYSTEM, "shows a material in the Material panel" );
	cmdSystem->AddCommand( "editorMaterialSetting", EditorMaterialSetting_f, CMD_FL_SYSTEM, "changes a setting of the panel's material" );
	cmdSystem->AddCommand( "editorMaterialPicture", EditorMaterialPicture_f, CMD_FL_SYSTEM, "puts a picture into the panel's material: editorMaterialPicture <slot|auto> <file>|none" );
	cmdSystem->AddCommand( "editorMaterialFromPictures", EditorMaterialFromPictures_f, CMD_FL_SYSTEM, "makes materials from pictures, as if they were dropped on the editor" );
	cmdSystem->AddCommand( "editorMaterialInfo", EditorMaterialInfo_f, CMD_FL_SYSTEM, "prints what the editor knows about a material" );
	cmdSystem->AddCommand( "editorMaterialCopy", EditorMaterialCopy_f, CMD_FL_SYSTEM, "makes an editable copy of a material" );
}

/*
===============================================================================

	Live-edit status

	While Play is paused, a strip over the view says what the changes made so
	far did to the running game, and the Inspector says it for the selection.

===============================================================================
*/

static void DrawLiveBanner( const ImGuiDockNode* central )
{
	if( !IsPlaying() || !playPaused || playReloading )
	{
		return;
	}
	const float pad = 10.0f * UI::Scale();
	float y = central->Pos.y + pad + ImGui::GetFrameHeight() + 34.0f * UI::Scale() + ( IsEditingPiece() ? 52.0f * UI::Scale() : 0.0f );
	// below the lesson card, when one is showing
	const ImGuiWindow* lesson = ImGui::FindWindowByName( "##lessonstrip" );
	if( lesson != NULL && lesson->WasActive )
	{
		y = Max( y, lesson->Pos.y + lesson->Size.y + pad * 0.6f );
	}
	if( BeginOverlay( "##live_banner", ImVec2( central->Pos.x + central->Size.x * 0.5f, y ), ImVec2( 0.5f, 0.0f ), 10.0f * UI::Scale() ) )
	{
		ImGui::AlignTextToFramePadding();
		ImGui::TextColored( UI::Warn(), ICON_PAUSE );
		ImGui::SameLine();
		ImGui::TextUnformatted( "Paused" );
		int inGame, nextPlay, rebuild;
		LiveCounts( inGame, nextPlay, rebuild );
		if( liveChanges.Num() == 0 )
		{
			ImGui::SameLine( 0.0f, 12.0f * UI::Scale() );
			ImGui::TextDisabled( "Changes you make go straight into the game where they can." );
		}
		else
		{
			const int counts[3] = { inGame, nextPlay, rebuild };
			const liveTag_t tags[3] = { LIVE_IN_GAME, LIVE_NEXT_PLAY, LIVE_REBUILD };
			for( int i = 0; i < 3; i++ )
			{
				if( counts[i] == 0 )
				{
					continue;
				}
				ImGui::SameLine( 0.0f, 14.0f * UI::Scale() );
				ImGui::TextColored( LiveTagColor( tags[i] ), "%s", LiveTagIcon( tags[i] ) );
				ImGui::SameLine();
				static const char* phrases[3] = { "in the game", "next time you play", "rebuild when you resume" };
				ImGui::Text( "%d %s", counts[i], phrases[i] );
			}
			ImGui::SameLine( 0.0f, 12.0f * UI::Scale() );
			if( ImGui::SmallButton( liveChangesOpen ? ICON_CHEVRON_DOWN "  Hide" : ICON_CHEVRON_RIGHT "  Changes" ) )
			{
				liveChangesOpen = !liveChangesOpen;
			}
			UI::Tip( "What each change did to the running game" );
			if( liveChangesOpen && ImGui::BeginTable( "livechanges", 3, ImGuiTableFlags_SizingFixedFit ) )
			{
				for( int i = 0; i < liveChanges.Num() && i < 12; i++ )
				{
					const liveChange_t& c = liveChanges[i];
					ImGui::TableNextRow();
					ImGui::TableSetColumnIndex( 0 );
					ImGui::TextColored( LiveTagColor( c.tag ), "%s", LiveTagIcon( c.tag ) );
					ImGui::TableSetColumnIndex( 1 );
					ImGui::TextUnformatted( c.name == "worldspawn" ? "The level" : c.name.c_str() );
					ImGui::TableSetColumnIndex( 2 );
					ImGui::TextDisabled( "%s: %s", LiveTagLabel( c.tag ), c.what.c_str() );
				}
				ImGui::EndTable();
				if( liveChanges.Num() > 12 )
				{
					ImGui::TextDisabled( "...and %d more", liveChanges.Num() - 12 );
				}
			}
			if( rebuild > 0 )
			{
				ImGui::TextDisabled( "Resume (F5) rebuilds the level and puts you back where you were." );
			}
		}
	}
	EndOverlay();
}

// the Inspector's line for the selection, while paused
static void DrawLiveSelection()
{
	if( !IsPlaying() || !playPaused )
	{
		return;
	}
	const Selection sel = document.selection.Primary();
	const idMapFile* map = document.Map();
	if( map == NULL || sel.entity < 0 || sel.entity >= map->GetNumEntities() )
	{
		return;
	}
	const idStr name = sel.entity == 0 ? idStr( "worldspawn" ) : idStr( map->GetEntity( sel.entity )->epairs.GetString( "name" ) );
	const liveChange_t* change = FindLiveChange( name );
	if( change == NULL )
	{
		return;
	}
	ImGui::TextColored( LiveTagColor( change->tag ), "%s", LiveTagIcon( change->tag ) );
	ImGui::SameLine();
	ImGui::PushTextWrapPos( 0.0f );
	ImGui::Text( "%s: %s.", LiveTagLabel( change->tag ), change->what.c_str() );
	ImGui::PopTextWrapPos();
	ImGui::Spacing();
}

// editorLiveChanges: list what the changes made while paused did
static void EditorLiveChanges_f( const idCmdArgs& args )
{
	if( args.Argc() > 1 && idStr::Icmp( args.Argv( 1 ), "show" ) == 0 )
	{
		liveChangesOpen = true;
	}
	if( playPaused )
	{
		LiveSync();
	}
	for( int i = 0; i < liveChanges.Num(); i++ )
	{
		common->Printf( "live: %s %s: %s\n", LiveTagCode( liveChanges[i].tag ), liveChanges[i].name.c_str(), liveChanges[i].what.c_str() );
	}
	int inGame, nextPlay, rebuild;
	LiveCounts( inGame, nextPlay, rebuild );
	common->Printf( "live changes: %d in the game, %d next time you play, %d rebuild\n", inGame, nextPlay, rebuild );
}

// editorWhenPlaying <command>: run it once the game is up and the player is in (for tests)
static void EditorWhenPlaying_f( const idCmdArgs& args )
{
	whenPlayingCommand = args.Args();
}

/*
===============================================================================

	Problems (see EditorProblems.h)

	The open level is checked whenever it changes (and twice a second, so
	builds and model imports show up). Each problem names what's wrong, where,
	and what to do; a click on it selects and frames the thing. Problems also
	show in the Outliner, as markers in the view, and on the Inspector. Play
	asks first when the level has errors. "Check every level" reads every map
	in the project.

===============================================================================
*/

static idList<Problems::problem_t>	problems;		// the open level's, the last build's included
static int			problemsRevision = -1;
static int			problemsTime = 0;
static idStr		problemsLevel;
static idList<int>	entityProblem;					// worst warning or error per entity (a piece's parts mark its copy too)
static idList<int>	entityProblemOwn;				// the same, for problems with that entity itself (markers)
static idList<int>	worldProblem;					// the same for the level's own brushes
static int			problemErrors = 0, problemWarnings = 0, problemNotes = 0;

struct levelCheck_t
{
	idStr							map;
	idList<Problems::problem_t>		problems;
};
static idList<levelCheck_t>	projectCheck;
static idList<Problems::problem_t>	projectAssetCheck;	// unused assets and the like (decision record 0007)
static bool			projectChecked = false;
static bool			playErrorsAsk = false;			// open the "Play with errors?" question
static bool			playErrorsFromCamera = false;

static ImVec4 SeverityColor( int severity )
{
	return severity == Problems::SEV_ERROR ? UI::Bad() : ( severity == Problems::SEV_WARNING ? UI::Warn() : UI::Muted() );
}

static void WorstOf( idList<int>& list, int index, int severity )
{
	if( index >= 0 && index < list.Num() && severity > list[index] )
	{
		list[index] = severity;
	}
}

static void ClearProblems()
{
	problems.Clear();
	entityProblem.Clear();
	entityProblemOwn.Clear();
	worldProblem.Clear();
	problemErrors = problemWarnings = problemNotes = 0;
	problemsLevel.Clear();
}

static void RefreshProblems( bool force )
{
	if( !document.IsOpen() )
	{
		ClearProblems();
		return;
	}
	const int now = Sys_Milliseconds();
	if( !force && document.Revision() == problemsRevision && problemsLevel.Icmp( document.Name() ) == 0 && now - problemsTime < 500 )
	{
		return;
	}
	problemsRevision = document.Revision();
	problemsTime = now;
	problemsLevel = document.Name();

	const idMapFile* map = document.Map();
	const bool isPiece = idStr::Icmpn( document.Name(), PREFAB_FOLDER "/", idStr::Length( PREFAB_FOLDER ) + 1 ) == 0;
	Problems::CheckLevel( map, isPiece ? Problems::PIECE : Problems::LEVEL, problems );

	// what the last build said, while it's about this level
	if( buildHasResult && buildResultMap.Icmp( document.Name() ) == 0 && !BuildRunning() )
	{
		// errors first: over a game's data the build warns hundreds of times (its own
		// redefined decls), and an error past the first 50 lines was never shown
		idList<int> order;
		for( int pass = 0; pass < 2; pass++ )
		{
			for( int i = 0; i < buildProblems.Num(); i++ )
			{
				const bool isError = i < buildProblemIsError.Num() && buildProblemIsError[i];
				if( isError == ( pass == 0 ) )
				{
					order.Append( i );
				}
			}
		}
		for( int n = 0; n < order.Num() && n < 50; n++ )
		{
			const int i = order[n];
			const bool leak = buildLeaked && idStr::Icmpn( buildProblems[i], "The level leaks", 15 ) == 0;
			Problems::problem_t& p = problems.Alloc();
			p = Problems::problem_t();
			p.severity = ( i < buildProblemIsError.Num() && buildProblemIsError[i] ) ? Problems::SEV_ERROR : Problems::SEV_WARNING;
			p.code = leak ? "leak" : "build";
			p.text = va( "Build: %s", buildProblems[i].c_str() );
			p.next = leak ? "Show draws a red line from inside the level, out through the gap: close that gap, then build again."
					 : "The build log has the details. Build again (Ctrl+B) once it's sorted.";
			p.fix = leak ? Problems::FIX_SHOW_LEAK : Problems::FIX_BUILD_LOG;
		}
		if( buildProblems.Num() > 50 )
		{
			Problems::problem_t& p = problems.Alloc();
			p = Problems::problem_t();
			p.severity = Problems::SEV_NOTE;
			p.code = "build";
			p.text = va( "Build: %d more in the build log.", buildProblems.Num() - 50 );
			p.next = "Open the build log to see them all.";
			p.fix = Problems::FIX_BUILD_LOG;
		}
	}
	if( modelImportError.Length() > 0 )
	{
		Problems::problem_t& p = problems.Alloc();
		p = Problems::problem_t();
		p.severity = Problems::SEV_WARNING;
		p.code = "import_failed";
		p.text = modelImportError;
		p.next = "Check that the file opens in Blender (or another viewer), then bring it in again.";
	}
	// the project's assets: unused, copied, changed at the source (decision record 0007)
	Assets::Check( problems, false );
	// the level's script: the last check's error, cards running functions it lacks (decision record 0009)
	Script::AddProblems( map, problems );
	// where the player goes from here
	if( !isPiece )
	{
		Levels::AddProblems( map, document.Name(), problems );
		Pdas::AddProblems( map, problems );
	}
	Cutscene::AddProblems( map, problems );
	Anims::AddProblems( map, problems );
	Cutscene::AddDoomProblems( map, problems );
	// the GUIs it uses: the HUD and its Screens (decision record 0010, 3.9f2)
	GuiCheck::AddLevelProblems( map, problems );
	// the heavy places found the last time this level was played
	if( Profiler::HeavyPlaces().Num() > 0 && heavyLevel.Icmp( document.Name() ) == 0 )
	{
		const int places = Profiler::HeavyPlaces().Num();
		Problems::problem_t& p = problems.Alloc();
		p = Problems::problem_t();
		p.severity = Problems::SEV_WARNING;
		p.code = "over_budget";
		p.text = va( "Over the %s budget in %d place%s while you played: %s", Profiler::CurrentBudget().name, places, places == 1 ? "" : "s", Profiler::HeavyPlaces()[0].over.c_str() );
		p.next = "Look at each place in Performance. Fewer lights in view, simpler models, or walls and doors between rooms (so less is in view at once) bring it down.";
		p.count = places;
		p.fix = Problems::FIX_SHOW_PERFORMANCE;
	}
	Problems::Sort( problems );
	Problems::Count( problems, problemErrors, problemWarnings, problemNotes );

	// where they are, for the Outliner and the markers (notes stay in the panel)
	entityProblem.SetNum( map->GetNumEntities() );
	entityProblemOwn.SetNum( map->GetNumEntities() );
	worldProblem.SetNum( map->GetEntity( 0 )->GetNumPrimitives() );
	for( int i = 0; i < entityProblem.Num(); i++ )
	{
		entityProblem[i] = entityProblemOwn[i] = -1;
	}
	for( int i = 0; i < worldProblem.Num(); i++ )
	{
		worldProblem[i] = -1;
	}
	for( int i = 0; i < problems.Num(); i++ )
	{
		const Problems::problem_t& p = problems[i];
		if( p.severity == Problems::SEV_NOTE || p.where.entity < 0 || p.where.entity >= map->GetNumEntities() )
		{
			continue;
		}
		if( p.where.entity == 0 )
		{
			WorstOf( worldProblem, p.where.primitive, p.severity );
			continue;
		}
		WorstOf( entityProblem, p.where.entity, p.severity );
		WorstOf( entityProblemOwn, p.where.entity, p.severity );
		WorstOf( entityProblem, TopAnchorOf( map, Selection( p.where.entity ) ), p.severity );
	}
}

static int EntityProblemSeverity( int entity )
{
	return ( entity >= 0 && entity < entityProblem.Num() ) ? entityProblem[entity] : -1;
}

// one of the level's own brushes; -1 for the worst of them
static int WorldProblemSeverity( int primitive )
{
	if( primitive >= 0 )
	{
		return primitive < worldProblem.Num() ? worldProblem[primitive] : -1;
	}
	int worst = -1;
	for( int i = 0; i < worldProblem.Num(); i++ )
	{
		worst = Max( worst, worldProblem[i] );
	}
	return worst;
}

static int PlayErrorCount();

static int LevelErrorCount()
{
	RefreshProblems( true );
	return PlayErrorCount();
}

// errors in the list as it stands
static int PlayErrorCount()
{
	int errors = 0;
	for( int i = 0; i < problems.Num(); i++ )
	{
		// the last build's errors don't count: Play builds again
		if( problems[i].severity == Problems::SEV_ERROR && problems[i].code != "build" && problems[i].code != "leak" )
		{
			errors++;
		}
	}
	return errors;
}

// does this problem concern the thing at (entity, primitive)? a piece copy owns its parts' problems
static bool ProblemIsAbout( const Problems::problem_t& p, int entity, int primitive )
{
	const idMapFile* map = document.Map();
	if( map == NULL || p.where.entity < 0 || entity < 0 )
	{
		return false;
	}
	if( p.where.entity == entity )
	{
		return primitive < 0 || p.where.primitive < 0 || p.where.primitive == primitive;
	}
	return primitive < 0 && entity < map->GetNumEntities() && IsPrefabAnchor( map->GetEntity( entity ) ) && TopAnchorOf( map, Selection( p.where.entity ) ) == entity;
}

static void ProblemTooltip( int entity, int primitive )
{
	ImGui::BeginTooltip();
	ImGui::PushTextWrapPos( 380.0f * UI::Scale() );
	int shown = 0;
	for( int i = 0; i < problems.Num() && shown < 4; i++ )
	{
		if( problems[i].severity != Problems::SEV_NOTE && ProblemIsAbout( problems[i], entity, primitive ) )
		{
			ImGui::TextColored( SeverityColor( problems[i].severity ), "%s", Problems::SeverityIcon( problems[i].severity ) );
			ImGui::SameLine();
			ImGui::TextUnformatted( problems[i].text );
			shown++;
		}
	}
	ImGui::TextDisabled( "Select it to see how to fix it in the Inspector." );
	ImGui::PopTextWrapPos();
	ImGui::EndTooltip();
}

// a row's type, right-aligned, with a problem icon in front when the thing has one;
// when the name leaves no room, the type gives way and the icon stays
static void RowTypeProblem( const char* label, const char* text, int severity, int entity, int primitive )
{
	const float gap = 6.0f * UI::Scale();
	const float labelEnd = ImGui::GetItemRectMin().x - ImGui::GetWindowPos().x + ImGui::GetScrollX() + ImGui::CalcTextSize( label, NULL, true ).x + gap;
	const float right = ImGui::GetWindowContentRegionMax().x - 4.0f * UI::Scale();
	const char* icon = severity >= 0 ? Problems::SeverityIcon( ( Problems::severity_t )severity ) : NULL;
	const float iconWidth = icon != NULL ? ImGui::CalcTextSize( icon ).x : 0.0f;
	bool showText = text[0] != '\0';
	float width = iconWidth + ( showText ? ImGui::CalcTextSize( text ).x + ( icon != NULL ? gap : 0.0f ) : 0.0f );
	if( showText && right - width < labelEnd )
	{
		showText = false;
		width = iconWidth;
	}
	if( width <= 0.0f )
	{
		return;
	}
	ImGui::SameLine( Max( labelEnd, right - width ) );
	if( icon != NULL )
	{
		ImGui::TextColored( SeverityColor( severity ), "%s", icon );
		if( ImGui::IsItemHovered() )
		{
			ProblemTooltip( entity, primitive );
		}
		if( showText )
		{
			ImGui::SameLine( 0.0f, gap );
		}
	}
	if( showText )
	{
		ImGui::TextDisabled( "%s", text );
	}
}

static idStr FixLabel( const Problems::problem_t& p )
{
	switch( p.fix )
	{
		case Problems::FIX_ADD_TO_GAME:
			return ICON_PLUS "  Add to the game";
		case Problems::FIX_ADD_START:
			return ICON_PLUS "  Add a player start";
		case Problems::FIX_MODEL_NAME:
			return ICON_OK "  Fix";
		case Problems::FIX_RENAME:
			return ICON_OK "  Rename it";
		case Problems::FIX_REMOVE_KEY:
			return ICON_DELETE "  Remove the link";
		case Problems::FIX_USE_MATERIAL:
			return va( ICON_PAINT "  Paint with %s", ShortMaterialName( currentMaterial ).c_str() );
		case Problems::FIX_UNLINK_PIECE:
			return ICON_UNGROUP "  Unlink";
		case Problems::FIX_SHOW_LEAK:
			return ICON_FOCUS "  Show the leak";
		case Problems::FIX_BUILD_LOG:
			return ICON_BOOK "  Build log";
		case Problems::FIX_NEW_ASSET_ID:
			return ICON_OK "  Give it its own";
		case Problems::FIX_REIMPORT:
			return ICON_OK "  Bring in again";
		case Problems::FIX_USE_RENAMED:
			return ICON_OK "  Use the new name";
		case Problems::FIX_SHOW_PERFORMANCE:
			return ICON_FOCUS "  Look at them";
		case Problems::FIX_OPEN_SCRIPT:
			return ICON_ADVANCED "  Open the script";
		case Problems::FIX_ADD_FUNCTION:
			return UI::Depth() >= 2 ? ICON_PLUS "  Make it" : ICON_ADVANCED "  Open the script";
		case Problems::FIX_OPEN_GUI:
			return ICON_ADVANCED "  Open the GUI";
		default:
			return "";
	}
}

static bool ProblemEntityValid( const Problems::problem_t& p )
{
	const idMapFile* map = document.Map();
	return map != NULL && p.where.entity >= 0 && p.where.entity < map->GetNumEntities() &&
		   ( p.where.primitive < 0 || p.where.primitive < map->GetEntity( p.where.entity )->GetNumPrimitives() );
}

// a model, sound or material renamed outside the editor: every use of its old name in the
// level gets the new one (decision record 0007); how many uses changed
static int UseRenamed( idMapFile* map, const idStr& old )
{
	const idStr newModel = Assets::RenamedTo( Assets::ASSET_MODEL, old );
	const idStr newSound = Assets::RenamedTo( Assets::ASSET_SOUND, old );
	const idStr newMaterial = Assets::RenamedTo( Assets::ASSET_MATERIAL, old );
	if( newModel.Length() == 0 && newSound.Length() == 0 && newMaterial.Length() == 0 )
	{
		return 0;
	}
	int changed = 0;
	document.BeginChange( "Use the new name" );
	const idStr soundTail = va( " : %s", old.c_str() );
	for( int e = 0; e < map->GetNumEntities(); e++ )
	{
		idMapEntity* ent = map->GetEntity( e );
		if( newModel.Length() > 0 && idStr::Icmp( ent->epairs.GetString( "model" ), old ) == 0 )
		{
			ent->epairs.Set( "model", newModel );
			changed++;
		}
		if( newSound.Length() > 0 )
		{
			if( idStr::Icmp( ent->epairs.GetString( "s_shader" ), old ) == 0 )
			{
				ent->epairs.Set( "s_shader", newSound );
				changed++;
			}
			// rules that play it: "... : <sound>"
			idStrList keys;
			for( int k = 0; k < ent->epairs.GetNumKeyVals(); k++ )
			{
				if( Rules::IsRuleKey( ent->epairs.GetKeyVal( k )->GetKey() ) )
				{
					keys.Append( ent->epairs.GetKeyVal( k )->GetKey() );
				}
			}
			for( int k = 0; k < keys.Num(); k++ )
			{
				idStr value = ent->epairs.GetString( keys[k] );
				if( value.Length() > soundTail.Length() && value.Right( soundTail.Length() ).Icmp( soundTail ) == 0 )
				{
					value = value.Left( value.Length() - soundTail.Length() ) + " : " + newSound;
					ent->epairs.Set( keys[k], value );
					changed++;
				}
			}
		}
		if( newMaterial.Length() > 0 )
		{
			for( int p = 0; p < ent->GetNumPrimitives(); p++ )
			{
				idMapPrimitive* prim = ent->GetPrimitive( p );
				if( prim->GetType() == idMapPrimitive::TYPE_BRUSH )
				{
					idMapBrush* brush = static_cast<idMapBrush*>( prim );
					for( int f = 0; f < brush->GetNumSides(); f++ )
					{
						if( idStr::Icmp( brush->GetSide( f )->GetMaterial(), old ) == 0 )
						{
							brush->GetSide( f )->SetMaterial( newMaterial );
							changed++;
						}
					}
				}
				else if( prim->GetType() == idMapPrimitive::TYPE_PATCH && idStr::Icmp( static_cast<idMapPatch*>( prim )->GetMaterial(), old ) == 0 )
				{
					static_cast<idMapPatch*>( prim )->SetMaterial( newMaterial );
					changed++;
				}
			}
		}
	}
	if( changed == 0 )
	{
		document.CancelChange();
		return 0;
	}
	document.EndChange();
	const idStr now = newModel.Length() > 0 ? newModel : newSound.Length() > 0 ? newSound : newMaterial;
	Status( va( "%s is now %s in %d place%s.", old.c_str(), now.c_str(), changed, changed == 1 ? "" : "s" ) );
	common->Printf( "Editor: %s is now %s in %d place%s.\n", old.c_str(), now.c_str(), changed, changed == 1 ? "" : "s" );
	return changed;
}

// carry out a problem's fix; true when the level changed
static bool ApplyFix( const Problems::problem_t problem )		// a copy: fixing changes the list
{
	idMapFile* map = document.Map();
	if( map == NULL )
	{
		return false;
	}
	idMapEntity* ent = ProblemEntityValid( problem ) ? map->GetEntity( problem.where.entity ) : NULL;
	switch( problem.fix )
	{
		case Problems::FIX_ADD_TO_GAME:
			return Levels::Add( document.Name() );
		case Problems::FIX_ADD_START:
			PlaceThing( "info_player_start" );
			break;
		case Problems::FIX_MODEL_NAME:
			if( ent == NULL )
			{
				return false;
			}
			document.BeginChange( "Fix model name" );
			ent->epairs.Set( "model", ent->epairs.GetString( "name" ) );
			document.EndChange();
			break;
		case Problems::FIX_RENAME:
		{
			if( ent == NULL )
			{
				return false;
			}
			const idStr name = map->GetUniqueEntityName( problem.subject );
			document.BeginChange( "Rename" );
			const bool brushModel = ent->GetNumPrimitives() > 0 && idStr::Icmp( ent->epairs.GetString( "model" ), ent->epairs.GetString( "name" ) ) == 0;
			ent->epairs.Set( "name", name );
			if( brushModel )
			{
				ent->epairs.Set( "model", name );
			}
			document.EndChange();
			Status( va( "Renamed it %s", name.c_str() ) );
			break;
		}
		case Problems::FIX_REMOVE_KEY:
			if( ent == NULL )
			{
				return false;
			}
			document.BeginChange( "Remove link" );
			ent->epairs.Delete( problem.subject );
			document.EndChange();
			break;
		case Problems::FIX_USE_MATERIAL:
		{
			int faces = 0;
			document.BeginChange( "Paint over a missing material" );
			for( int e = 0; e < map->GetNumEntities(); e++ )
			{
				idMapEntity* owner = map->GetEntity( e );
				for( int p = 0; p < owner->GetNumPrimitives(); p++ )
				{
					idMapPrimitive* prim = owner->GetPrimitive( p );
					if( prim->GetType() == idMapPrimitive::TYPE_BRUSH )
					{
						idMapBrush* brush = static_cast<idMapBrush*>( prim );
						for( int s = 0; s < brush->GetNumSides(); s++ )
						{
							if( idStr::Icmp( brush->GetSide( s )->GetMaterial(), problem.subject ) == 0 )
							{
								brush->GetSide( s )->SetMaterial( currentMaterial );
								faces++;
							}
						}
					}
					else if( prim->GetType() == idMapPrimitive::TYPE_PATCH && idStr::Icmp( static_cast<idMapPatch*>( prim )->GetMaterial(), problem.subject ) == 0 )
					{
						static_cast<idMapPatch*>( prim )->SetMaterial( currentMaterial );
						faces++;
					}
				}
			}
			if( faces == 0 )
			{
				document.CancelChange();
				return false;
			}
			document.EndChange();
			view.Rebuild();
			Status( va( "Painted %d face%s with %s", faces, faces == 1 ? "" : "s", ShortMaterialName( currentMaterial ).c_str() ) );
			break;
		}
		case Problems::FIX_UNLINK_PIECE:
			if( ent == NULL )
			{
				return false;
			}
			document.BeginChange( "Unlink piece" );
			UnlinkPiece( map, problem.where.entity );
			document.selection.Clear();
			document.EndChange();
			break;
		case Problems::FIX_SHOW_LEAK:
			ShowLeak();
			return false;
		case Problems::FIX_BUILD_LOG:
			showBuildLog = true;
			return false;
		case Problems::FIX_SHOW_PERFORMANCE:
			showPerformance = true;
			focusPerformance = true;
			return false;
		case Problems::FIX_OPEN_GUI:
		{
			const int bar = problem.subject.Find( '|' );
			const idStr path = bar >= 0 ? problem.subject.Left( bar ) : problem.subject;
			const idStr window = bar >= 0 ? idStr( problem.subject.c_str() + bar + 1 ) : idStr();
			if( Gui::IsOpen() && Gui::IsDirty() && Gui::Doc().path.Icmp( path ) != 0 )
			{
				Status( va( "Save the GUI that's open first: %s has changes", Gui::Doc().path.c_str() ) );
				return false;
			}
			if( ( Gui::IsOpen() && Gui::Doc().path.Icmp( path ) == 0 ) || Gui::Open( path ) )
			{
				const int w = window.Length() > 0 ? GuiDoc::FindWindow( Gui::Doc(), window ) : -1;
				if( w >= 0 )
				{
					Gui::Select( w );
				}
				ShowGuiPanel();
			}
			return false;
		}
		case Problems::FIX_OPEN_SCRIPT:
		{
			const int bar = problem.subject.Find( '|' );
			const idStr path = bar >= 0 ? problem.subject.Left( bar ) : problem.subject;
			OpenScriptPanel( path, bar >= 0 ? atoi( problem.subject.c_str() + bar + 1 ) : 0 );
			return false;
		}
		case Problems::FIX_ADD_FUNCTION:
		{
			const int colons = problem.subject.Find( "::" );
			const idStr name = colons >= 0 ? idStr( problem.subject.c_str() + colons + 2 ) : problem.subject;
			if( UI::Depth() >= 2 && Script::AddFunction( name ).Length() > 0 )
			{
				showScriptPanel = true;
				ImGui::SetWindowFocus( WINDOW_SCRIPT );
			}
			else
			{
				OpenScriptPanel( NULL, 0 );
			}
			return false;
		}
		case Problems::FIX_NEW_ASSET_ID:
		{
			idStr message;
			Assets::GiveNewId( problem.subject, message );
			Status( message );
			common->Printf( "Editor: %s\n", message.c_str() );
			RefreshProblems( true );
			return false;
		}
		case Problems::FIX_REIMPORT:
		{
			idStr message;
			Import::Reimport( problem.subject, message );
			Status( message );
			Assets::Invalidate();
			RefreshProblems( true );
			return false;
		}
		case Problems::FIX_USE_RENAMED:
			if( UseRenamed( map, problem.subject ) == 0 )
			{
				return false;
			}
			view.Rebuild();
			break;
		default:
			return false;
	}
	RefreshProblems( true );
	return true;
}

// select the thing at fault and look at it
static void ShowProblem( const Problems::problem_t& p )
{
	if( p.fix == Problems::FIX_SHOW_LEAK )
	{
		ShowLeak();
		return;
	}
	if( !ProblemEntityValid( p ) || ( p.where.entity == 0 && p.where.primitive < 0 ) )
	{
		return;
	}
	document.selection.Set( p.where );
	FocusSelection();
}

static bool ProblemCanShow( const Problems::problem_t& p )
{
	return p.fix == Problems::FIX_SHOW_LEAK || ( ProblemEntityValid( p ) && !( p.where.entity == 0 && p.where.primitive < 0 ) );
}

// one problem: icon, what's wrong (click to show it), what to do, and the buttons
static bool DrawProblemRow( int index, const Problems::problem_t& p, bool live )
{
	bool changed = false;
	ImGui::PushID( index );
	ImGui::TableNextRow();
	ImGui::TableSetColumnIndex( 0 );
	ImGui::TextColored( SeverityColor( p.severity ), "%s", Problems::SeverityIcon( p.severity ) );
	if( ImGui::IsItemHovered() )
	{
		ImGui::SetTooltip( "%s", p.severity == Problems::SEV_ERROR ? "Error: the game will break, or this won't be there at all" :
						   p.severity == Problems::SEV_WARNING ? "Warning: it'll look or behave wrong" : "Note: worth knowing; nothing is broken" );
	}
	ImGui::TableSetColumnIndex( 1 );
	ImGui::PushTextWrapPos( 0.0f );
	const bool canShow = live && ProblemCanShow( p );
	ImGui::TextUnformatted( p.text );
	if( canShow && ImGui::IsItemHovered() )
	{
		ImGui::SetMouseCursor( ImGuiMouseCursor_Hand );
		ImGui::GetWindowDrawList()->AddLine( ImVec2( ImGui::GetItemRectMin().x, ImGui::GetItemRectMax().y ), ImGui::GetItemRectMax(), ImGui::GetColorU32( UI::Muted() ) );
		if( ImGui::IsMouseClicked( ImGuiMouseButton_Left ) )
		{
			ShowProblem( p );
		}
	}
	ImGui::PushStyleColor( ImGuiCol_Text, UI::Muted() );
	ImGui::TextUnformatted( p.next );
	ImGui::PopStyleColor();
	ImGui::PopTextWrapPos();
	if( live )
	{
		bool sameLine = false;
		if( canShow && p.fix != Problems::FIX_SHOW_LEAK )
		{
			if( ImGui::SmallButton( ICON_FOCUS "  Show" ) )
			{
				ShowProblem( p );
			}
			UI::Tip( "Select it and look at it" );
			sameLine = true;
		}
		const idStr fix = FixLabel( p );
		if( fix.Length() > 0 )
		{
			if( sameLine )
			{
				ImGui::SameLine();
			}
			if( ImGui::SmallButton( fix ) )
			{
				changed = ApplyFix( p );
			}
		}
	}
	ImGui::PopID();
	return changed;
}

static void DrawProblemCounts( int errors, int warnings, int notes )
{
	if( errors + warnings + notes == 0 )
	{
		ImGui::TextColored( UI::Good(), ICON_OK );
		ImGui::SameLine();
		ImGui::TextUnformatted( "No problems found." );
		return;
	}
	const int counts[3] = { errors, warnings, notes };
	const char* names[3][2] = { { "error", "errors" }, { "warning", "warnings" }, { "note", "notes" } };
	const Problems::severity_t sev[3] = { Problems::SEV_ERROR, Problems::SEV_WARNING, Problems::SEV_NOTE };
	bool first = true;
	for( int i = 0; i < 3; i++ )
	{
		if( counts[i] == 0 )
		{
			continue;
		}
		if( !first )
		{
			ImGui::SameLine( 0.0f, 14.0f * UI::Scale() );
		}
		first = false;
		ImGui::TextColored( SeverityColor( sev[i] ), "%s", Problems::SeverityIcon( sev[i] ) );
		ImGui::SameLine();
		ImGui::Text( "%d %s", counts[i], names[i][counts[i] == 1 ? 0 : 1] );
	}
}

// read every level in the project and check it; the open one as it is now, unsaved changes included
static void CheckEveryLevel()
{
	idStrList maps;
	Problems::ListLevels( maps );
	projectCheck.Clear();
	int errors = 0, warnings = 0, notes = 0;
	for( int i = 0; i < maps.Num(); i++ )
	{
		levelCheck_t& check = projectCheck.Alloc();
		check.map = maps[i];
		const Problems::levelKind_t kind = idStr::Icmpn( maps[i], PREFAB_FOLDER "/", idStr::Length( PREFAB_FOLDER ) + 1 ) == 0 ? Problems::PIECE : Problems::LEVEL;
		if( document.IsOpen() && maps[i].Icmp( document.Name() ) == 0 )
		{
			Problems::CheckLevel( document.Map(), kind, check.problems );
		}
		else
		{
			idMapFile map;
			if( map.Parse( va( "maps/%s", maps[i].c_str() ), true ) )
			{
				Problems::CheckLevel( &map, kind, check.problems );
			}
			else
			{
				Problems::problem_t& p = check.problems.Alloc();
				p.severity = Problems::SEV_ERROR;
				p.code = "unreadable";
				p.text = "The level's file couldn't be read.";
				p.next = "Open it in a text editor to see what's wrong, or restore it from a backup.";
			}
		}
		int e, w, n;
		Problems::Count( check.problems, e, w, n );
		errors += e;
		warnings += w;
		notes += n;
	}
	projectChecked = true;
	projectAssetCheck.Clear();
	Assets::Check( projectAssetCheck, true );
	common->Printf( "Problems: checked %d levels: %d errors, %d warnings, %d notes\n", projectCheck.Num(), errors, warnings, notes );
	common->Printf( "  assets: %s\n", Problems::Summary( projectAssetCheck ).c_str() );
	for( int j = 0; j < projectAssetCheck.Num(); j++ )
	{
		const Problems::problem_t& p = projectAssetCheck[j];
		common->Printf( "    %s %s: %s\n", Problems::SeverityName( p.severity ), p.code.c_str(), p.text.c_str() );
	}
	for( int i = 0; i < projectCheck.Num(); i++ )
	{
		common->Printf( "  level %s: %s\n", projectCheck[i].map.c_str(), Problems::Summary( projectCheck[i].problems ).c_str() );
		for( int j = 0; j < projectCheck[i].problems.Num(); j++ )
		{
			const Problems::problem_t& p = projectCheck[i].problems[j];
			common->Printf( "    %s %s: %s\n", Problems::SeverityName( p.severity ), p.code.c_str(), p.text.c_str() );
		}
	}
	Status( va( "Checked %d levels", projectCheck.Num() ) );
}

static void DrawProjectCheck()
{
	if( !projectChecked )
	{
		return;
	}
	int clean = 0;
	for( int i = 0; i < projectCheck.Num(); i++ )
	{
		if( projectCheck[i].problems.Num() == 0 )
		{
			clean++;
		}
	}
	ImGui::Spacing();
	if( !ImGui::CollapsingHeader( va( "Every level: %d checked###everylevel", projectCheck.Num() ), ImGuiTreeNodeFlags_DefaultOpen ) )
	{
		return;
	}
	ImGui::SameLine();
	if( ImGui::SmallButton( ICON_CLOSE "##closecheck" ) )
	{
		projectChecked = false;
		projectCheck.Clear();
		return;
	}
	UI::Tip( "Put the results away" );
	for( int i = 0; i < projectCheck.Num(); i++ )
	{
		const levelCheck_t& check = projectCheck[i];
		if( check.problems.Num() == 0 )
		{
			continue;
		}
		ImGui::PushID( i );
		const bool open = ImGui::TreeNodeEx( "level", ImGuiTreeNodeFlags_SpanAvailWidth, ICON_MAP_FILE "  %s", check.map.c_str() );
		ImGui::SameLine();
		int e, w, n;
		Problems::Count( check.problems, e, w, n );
		const int worst = e > 0 ? Problems::SEV_ERROR : ( w > 0 ? Problems::SEV_WARNING : Problems::SEV_NOTE );
		ImGui::TextColored( SeverityColor( worst ), "%s", Problems::Summary( check.problems ).c_str() );
		const bool isOpenLevel = document.IsOpen() && check.map.Icmp( document.Name() ) == 0;
		if( !isOpenLevel )
		{
			ImGui::SameLine();
			if( ImGui::SmallButton( ICON_OPEN "  Open" ) )
			{
				OpenMap( check.map );
			}
			UI::Tip( "Open this level to show and fix its problems" );
		}
		if( open )
		{
			if( ImGui::BeginTable( "levelproblems", 2, ImGuiTableFlags_PadOuterX ) )
			{
				ImGui::TableSetupColumn( "icon", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFrameHeight() );
				ImGui::TableSetupColumn( "text", ImGuiTableColumnFlags_WidthStretch );
				for( int j = 0; j < check.problems.Num(); j++ )
				{
					DrawProblemRow( j, check.problems[j], false );
				}
				ImGui::EndTable();
			}
			ImGui::TreePop();
		}
		ImGui::PopID();
	}
	if( clean > 0 )
	{
		ImGui::TextColored( UI::Good(), ICON_OK );
		ImGui::SameLine();
		ImGui::TextDisabled( "%s", clean == projectCheck.Num() ? "Every level is fine." : ( clean == 1 ? "1 other level is fine." : va( "%d other levels are fine.", clean ) ) );
	}
	// what nothing uses, and models brought in twice: worth a look before sharing
	if( projectAssetCheck.Num() > 0 )
	{
		const bool open = ImGui::TreeNodeEx( "assets", ImGuiTreeNodeFlags_SpanAvailWidth, ICON_PROJECT "  Project assets" );
		ImGui::SameLine();
		ImGui::TextColored( SeverityColor( Problems::SEV_NOTE ), "%s", Problems::Summary( projectAssetCheck ).c_str() );
		if( open )
		{
			if( ImGui::BeginTable( "assetproblems", 2, ImGuiTableFlags_PadOuterX ) )
			{
				ImGui::TableSetupColumn( "icon", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFrameHeight() );
				ImGui::TableSetupColumn( "text", ImGuiTableColumnFlags_WidthStretch );
				for( int j = 0; j < projectAssetCheck.Num(); j++ )
				{
					DrawProblemRow( j, projectAssetCheck[j], false );
				}
				ImGui::EndTable();
			}
			ImGui::TreePop();
		}
	}
}

static void DrawProblems()
{
	if( focusProblems )
	{
		focusProblems = false;
		ImGui::SetNextWindowFocus();
	}
	// the tab says how many, with the worst one's icon
	const int total = problemErrors + problemWarnings + problemNotes;
	const char* icon = problemErrors > 0 ? ICON_ERROR : ( problemWarnings > 0 ? ICON_WARNING : ICON_PROBLEMS );
	const idStr title = total > 0 ? idStr( va( "%s  Problems (%d)###Problems", icon, total ) ) : idStr( ICON_PROBLEMS "  Problems###Problems" );
	if( !ImGui::Begin( title, &showProblems ) )
	{
		ImGui::End();
		return;
	}

	// the counts, Check every level, help
	ImGui::AlignTextToFramePadding();
	DrawProblemCounts( problemErrors, problemWarnings, problemNotes );
	{
		const char* label = ICON_SEARCH "  Check every level";
		const float buttonWidth = ImGui::CalcTextSize( label ).x + ImGui::GetStyle().FramePadding.x * 2.0f;
		ImGui::SameLine( Max( ImGui::GetCursorPosX() + 12.0f * UI::Scale(), ImGui::GetContentRegionMax().x - buttonWidth - ImGui::GetFrameHeight() - ImGui::GetStyle().ItemSpacing.x ) );
		if( ImGui::Button( label ) )
		{
			CheckEveryLevel();
		}
		UI::Tip( "Read every level and piece in the project and check them all. Levels with problems are listed below; open one to fix it." );
		ImGui::SameLine();
		UI::HelpButton( "panels/problems", "About Problems" );
	}
	ImGui::Separator();

	ImGui::BeginChild( "problem_list" );
	if( document.IsOpen() && problems.Num() > 0 && ImGui::BeginTable( "problems", 2, ImGuiTableFlags_PadOuterX | ImGuiTableFlags_RowBg ) )
	{
		ImGui::TableSetupColumn( "icon", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFrameHeight() );
		ImGui::TableSetupColumn( "text", ImGuiTableColumnFlags_WidthStretch );
		for( int i = 0; i < problems.Num(); i++ )
		{
			if( DrawProblemRow( i, problems[i], true ) )
			{
				break;		// the list has changed
			}
		}
		ImGui::EndTable();
	}
	else if( document.IsOpen() )
	{
		const bool built = buildHasResult && buildResultMap.Icmp( document.Name() ) == 0 && !BuildRunning();
		Hint( built ? va( "The last build took %d s and had nothing to say.", buildSeconds ) : "Building the level (Ctrl+B, or Play) also checks it, for leaks and other trouble." );
	}
	if( buildLog.Length() > 0 )
	{
		ImGui::Spacing();
		if( ImGui::SmallButton( ICON_BOOK "  Build log" ) )
		{
			showBuildLog = true;
		}
		UI::Tip( "Everything the level compiler printed during the last build" );
	}
	DrawProjectCheck();
	ImGui::EndChild();

	ImGui::End();
}

/*
-------------------------------------------------------------------------------
	the play log
-------------------------------------------------------------------------------
*/

// the game's new lines; a level that started again (a reload) starts the game's count again
static void PlayLogPoll()
{
	idStrList lines;
	int total = gameEdit->PlayLogLines( playLogRead, lines );
	if( total < playLogRead )
	{
		lines.Clear();
		total = gameEdit->PlayLogLines( 0, lines );
		if( playLog.Num() > 0 )
		{
			playLogLine_t again;
			again.what = "The level started again";
			again.arrived = Sys_Milliseconds();
			playLog.Append( again );
		}
	}
	playLogRead = total;
	for( int i = 0; i < lines.Num(); i++ )
	{
		// "<ms>\t<who>\t<what>"
		const int tab1 = lines[i].Find( '\t' );
		const int tab2 = tab1 < 0 ? -1 : lines[i].Find( '\t', tab1 + 1 );
		if( tab2 < 0 )
		{
			continue;
		}
		playLogLine_t line;
		line.seconds = atoi( lines[i].Left( tab1 ) ) * 0.001f;
		line.who = lines[i].Mid( tab1 + 1, tab2 - tab1 - 1 );
		line.what = lines[i].Right( lines[i].Length() - tab2 - 1 );
		line.arrived = Sys_Milliseconds();
		playLog.Append( line );
		playLogNew = true;
		showPlayLog = true;
	}
	if( playLog.Num() > 1000 )
	{
		playLog.RemoveIndex( 0 );
	}

	// graph nodes going off light up in the Graph panel
	idStrList nodes;
	int nodeTotal = gameEdit->PlayNodeLines( playNodeRead, nodes );
	if( nodeTotal < playNodeRead )
	{
		nodes.Clear();
		nodeTotal = gameEdit->PlayNodeLines( 0, nodes );
	}
	playNodeRead = nodeTotal;
	for( int i = 0; i < nodes.Num(); i++ )
	{
		const int tab = nodes[i].Find( '\t' );
		if( tab > 0 )
		{
			GraphView::Pulse( nodes[i].Left( tab ), nodes[i].c_str() + tab + 1 );
		}
	}
}

// while playing: the latest lines at the bottom left, going after a few seconds
static void DrawPlayLogFeed()
{
	if( !editor_playLogFeed.GetBool() )
	{
		return;
	}
	const int now = Sys_Milliseconds();
	const int showFor = 6000;
	int first = playLog.Num();
	while( first > 0 && playLog.Num() - first < 4 && now - playLog[first - 1].arrived < showFor )
	{
		first--;
	}
	if( first == playLog.Num() )
	{
		return;
	}
	const ImGuiViewport* viewport = ImGui::GetMainViewport();
	const float margin = 12.0f * UI::Scale();
	ImGui::SetNextWindowPos( ImVec2( viewport->WorkPos.x + margin, viewport->WorkPos.y + viewport->WorkSize.y - margin ), ImGuiCond_Always, ImVec2( 0.0f, 1.0f ) );
	ImGui::SetNextWindowBgAlpha( 0.45f );
	const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_AlwaysAutoResize |
								   ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoDocking;
	if( ImGui::Begin( "##play_log_feed", NULL, flags ) )
	{
		for( int i = first; i < playLog.Num(); i++ )
		{
			// the last second fades
			const float alpha = idMath::ClampFloat( 0.0f, 1.0f, ( showFor - ( now - playLog[i].arrived ) ) / 1000.0f );
			const ImVec4 text = ImGui::GetStyleColorVec4( ImGuiCol_Text );
			const ImVec4 dim = ImGui::GetStyleColorVec4( ImGuiCol_TextDisabled );
			if( playLog[i].who.Length() > 0 )
			{
				ImGui::TextColored( ImVec4( dim.x, dim.y, dim.z, dim.w * alpha ), "%s", playLog[i].who.c_str() );
				ImGui::SameLine();
			}
			ImGui::TextColored( ImVec4( text.x, text.y, text.z, text.w * alpha ), "%s", playLog[i].what.c_str() );
		}
	}
	ImGui::End();
}

static void PlayLog_f( const idCmdArgs& args )
{
	for( int i = 0; i < playLog.Num(); i++ )
	{
		common->Printf( "playlog %.1f s %s: %s\n", playLog[i].seconds, playLog[i].who.c_str(), playLog[i].what.c_str() );
	}
	common->Printf( "play log: %d lines\n", playLog.Num() );
}

static void DrawPlayLog()
{
	// the first time, it joins Problems' tabs
	if( ImGui::FindWindowByName( WINDOW_PLAY_LOG ) == NULL )
	{
		ImGuiWindow* problemsWindow = ImGui::FindWindowByName( WINDOW_PROBLEMS );
		if( problemsWindow != NULL && problemsWindow->DockId != 0 )
		{
			ImGui::SetNextWindowDockID( problemsWindow->DockId, ImGuiCond_FirstUseEver );
		}
	}
	if( focusPlayLog )
	{
		focusPlayLog = false;
		ImGui::SetNextWindowFocus();
	}
	const idStr title = playLog.Num() > 0 ? idStr( va( ICON_MODE_LOGIC "  Play log (%d)###Play log", playLog.Num() ) ) : idStr( WINDOW_PLAY_LOG );
	if( !ImGui::Begin( title, &showPlayLog ) )
	{
		ImGui::End();
		return;
	}
	UI::Mark( "play_log" );

	ImGui::AlignTextToFramePadding();
	ImGui::TextDisabled( "%s", IsPlaying() ? "Playing: what went off, newest last" : "The last time you played: what went off, newest last" );
	{
		const float clearWidth = ImGui::CalcTextSize( "Clear" ).x + ImGui::GetStyle().FramePadding.x * 2.0f;
		const float feedWidth = ImGui::CalcTextSize( "Show while playing" ).x + ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x;
		const float spacing = ImGui::GetStyle().ItemSpacing.x;
		ImGui::SameLine( Max( ImGui::GetCursorPosX() + 12.0f * UI::Scale(), ImGui::GetContentRegionMax().x - feedWidth - clearWidth - ImGui::GetFrameHeight() - 2.0f * spacing ) );
		bool feed = editor_playLogFeed.GetBool();
		if( ImGui::Checkbox( "Show while playing", &feed ) )
		{
			editor_playLogFeed.SetBool( feed );
		}
		UI::Tip( "While you play, the newest lines show at the bottom left for a few seconds" );
		ImGui::SameLine();
		if( ImGui::Button( "Clear" ) )
		{
			playLog.Clear();
		}
		ImGui::SameLine();
		UI::HelpButton( "play/play-log", "About the play log" );
	}
	ImGui::Separator();

	ImGui::BeginChild( "play_log_lines" );
	if( playLog.Num() == 0 )
	{
		Hint( "Play the level (F5). Each rule that goes off, and each thing that sets off another, shows here, so you can see why something happened, or why it didn't." );
	}
	else if( ImGui::BeginTable( "play_log", 3, ImGuiTableFlags_PadOuterX | ImGuiTableFlags_RowBg ) )
	{
		ImGui::TableSetupColumn( "time", ImGuiTableColumnFlags_WidthFixed, ImGui::CalcTextSize( "000.0 s" ).x );
		ImGui::TableSetupColumn( "who", ImGuiTableColumnFlags_WidthFixed, ImGui::CalcTextSize( "a_long_thing_name" ).x );
		ImGui::TableSetupColumn( "what", ImGuiTableColumnFlags_WidthStretch );
		ImGuiListClipper clipper;
		clipper.Begin( playLog.Num() );
		while( clipper.Step() )
		{
			for( int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++ )
			{
				const playLogLine_t& line = playLog[i];
				ImGui::PushID( i );
				ImGui::TableNextRow();
				ImGui::TableSetColumnIndex( 0 );
				if( line.who.Length() > 0 )
				{
					ImGui::TextDisabled( "%.1f s", line.seconds );
				}
				ImGui::TableSetColumnIndex( 1 );
				if( line.who.Length() > 0 )
				{
					const int entity = EntityIndexByName( line.who );
					const bool canShow = entity >= 0 && ( !IsPlaying() || playPaused );
					if( canShow )
					{
						if( ImGui::Selectable( line.who, false ) )
						{
							document.selection.Set( Selection( entity ) );
							FocusSelection();
						}
						UI::Tip( "Select it and look at it" );
					}
					else
					{
						ImGui::TextUnformatted( line.who );
					}
				}
				ImGui::TableSetColumnIndex( 2 );
				if( line.who.Length() > 0 )
				{
					ImGui::TextWrapped( "%s", line.what.c_str() );
				}
				else
				{
					ImGui::TextDisabled( "%s", line.what.c_str() );
				}
				ImGui::PopID();
			}
		}
		ImGui::EndTable();
		// keep the newest in view, unless scrolled up to read
		static int shown = 0;
		if( playLog.Num() != shown && ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - ImGui::GetTextLineHeight() * 3.0f )
		{
			ImGui::SetScrollHereY( 1.0f );
		}
		shown = playLog.Num();
	}
	ImGui::EndChild();
	ImGui::End();
}

/*
-------------------------------------------------------------------------------
	Performance (A18)
-------------------------------------------------------------------------------
*/

static ImVec4 BudgetColor( float load )
{
	return load > 1.0f ? UI::Bad() : ( load > 0.8f ? UI::Warn() : UI::Good() );
}

// a row: what, the number, the budget, and a bar of how much of the budget it is
static void PerformanceRow( const char* label, const char* tip, float value, float budget, const char* format )
{
	ImGui::TableNextRow();
	ImGui::TableSetColumnIndex( 0 );
	ImGui::TextUnformatted( label );
	UI::Tip( tip );
	ImGui::TableSetColumnIndex( 1 );
	ImGui::Text( format, value );
	ImGui::TableSetColumnIndex( 2 );
	if( budget > 0.0f )
	{
		const float load = value / budget;
		ImGui::PushStyleColor( ImGuiCol_PlotHistogram, BudgetColor( load ) );
		ImGui::ProgressBar( Min( load, 1.0f ), ImVec2( -FLT_MIN, ImGui::GetTextLineHeight() ), "" );
		ImGui::PopStyleColor();
		if( ImGui::IsItemHovered() )
		{
			ImGui::SetTooltip( "%.0f%% of the budget (%s)", load * 100.0f, va( format, budget ) );
		}
	}
}

static void PerformanceLook( const Profiler::heavy_t& h )
{
	view.camera.origin = h.eye;
	view.camera.yaw = h.angles.yaw;
	view.camera.pitch = idMath::ClampFloat( -89.0f, 89.0f, h.angles.pitch );
	Status( va( "Where it was heavy: %s", h.over.c_str() ) );
}

// the Graph panel (EditorGraphView.cpp) and what it needs from the shell
static void GraphSelectThing( const char* name )
{
	const int index = EntityIndexByName( name );
	if( index >= 0 )
	{
		document.selection.Set( Selection( index ) );
		FocusSelection();
	}
}

static void GraphStatus( const char* text )
{
	Status( text );
}

static int GraphSelectedThing()
{
	return document.selection.Primary().entity;
}

static void DrawGraphPanel()
{
	static bool hooked = false;
	if( !hooked )
	{
		GraphView::hooks_t hooks;
		hooks.selectThing = GraphSelectThing;
		hooks.status = GraphStatus;
		hooks.ensureName = EnsureName;
		hooks.doValue = DrawDoValue;
		hooks.selectedThing = GraphSelectedThing;
		GraphView::SetHooks( hooks );
		hooked = true;
	}
	// the first time, it docks below the view, beside the Content browser
	if( ImGui::FindWindowByName( WINDOW_GRAPH ) == NULL )
	{
		ImGuiWindow* content = ImGui::FindWindowByName( WINDOW_CONTENT_BROWSER );
		if( content != NULL && content->DockId != 0 )
		{
			ImGui::SetNextWindowDockID( content->DockId, ImGuiCond_FirstUseEver );
		}
		else
		{
			ImGui::SetNextWindowSize( ImVec2( 900.0f, 520.0f ), ImGuiCond_FirstUseEver );
		}
	}
	GraphView::Draw( WINDOW_GRAPH, &showGraph );
}

static void DrawScriptPanel()
{
	// the first time, it docks beside the Graph or the Content browser
	if( ImGui::FindWindowByName( WINDOW_SCRIPT ) == NULL )
	{
		ImGuiWindow* beside = ImGui::FindWindowByName( WINDOW_GRAPH );
		if( beside == NULL || beside->DockId == 0 )
		{
			beside = ImGui::FindWindowByName( WINDOW_CONTENT_BROWSER );
		}
		if( beside != NULL && beside->DockId != 0 )
		{
			ImGui::SetNextWindowDockID( beside->DockId, ImGuiCond_FirstUseEver );
		}
		else
		{
			ImGui::SetNextWindowSize( ImVec2( 900.0f, 560.0f ), ImGuiCond_FirstUseEver );
		}
	}
	Script::SetSelectThing( GraphSelectThing );
	Script::Draw( WINDOW_SCRIPT, &showScriptPanel );
}

// the GUI panel: the first time, it docks with the Script panel or the Content browser
static void DrawGuiPanel()
{
	if( ImGui::FindWindowByName( WINDOW_GUI ) == NULL )
	{
		ImGuiWindow* beside = ImGui::FindWindowByName( WINDOW_SCRIPT );
		if( beside == NULL || beside->DockId == 0 )
		{
			beside = ImGui::FindWindowByName( WINDOW_CONTENT_BROWSER );
		}
		if( beside != NULL && beside->DockId != 0 )
		{
			ImGui::SetNextWindowDockID( beside->DockId, ImGuiCond_FirstUseEver );
		}
		else
		{
			ImGui::SetNextWindowSize( ImVec2( 1000.0f, 600.0f ), ImGuiCond_FirstUseEver );
		}
	}
	Gui::Draw( WINDOW_GUI, &showGuiPanel );
}

// the Cutscene panel: the first time, it docks with the Content browser, wide enough for its times
static void DrawCutscenePanel()
{
	if( ImGui::FindWindowByName( WINDOW_CUTSCENE ) == NULL )
	{
		ImGuiWindow* content = ImGui::FindWindowByName( WINDOW_CONTENT_BROWSER );
		if( content != NULL && content->DockId != 0 )
		{
			ImGui::SetNextWindowDockID( content->DockId, ImGuiCond_FirstUseEver );
		}
		else
		{
			ImGui::SetNextWindowSize( ImVec2( 1000.0f, 320.0f ), ImGuiCond_FirstUseEver );
		}
	}
	Cutscene::Draw( WINDOW_CUTSCENE, &showCutscene );
}

// the Animation panel, likewise
static void DrawAnimationPanel()
{
	if( ImGui::FindWindowByName( WINDOW_ANIMATION ) == NULL )
	{
		ImGuiWindow* content = ImGui::FindWindowByName( WINDOW_CONTENT_BROWSER );
		if( content != NULL && content->DockId != 0 )
		{
			ImGui::SetNextWindowDockID( content->DockId, ImGuiCond_FirstUseEver );
		}
		else
		{
			ImGui::SetNextWindowSize( ImVec2( 900.0f, 320.0f ), ImGuiCond_FirstUseEver );
		}
	}
	Anims::Draw( WINDOW_ANIMATION, &showAnimation );
}

// editorGuiPanel: shows the GUI panel (for tests; editorGui opens a file in it)
void ShowGuiPanel()
{
	showGuiPanel = true;
	ImGui::SetWindowFocus( WINDOW_GUI );
}

static void EditorGuiPanel_f( const idCmdArgs& args )
{
	showGuiPanel = true;
}

void DrawOffscreen()
{
	if( IsEditorMode() )
	{
		Gui::RenderOffscreen();
	}
}

static void OpenScriptPanel( const char* path, int line )
{
	showScriptPanel = true;
	if( path == NULL || path[0] == '\0' )
	{
		Script::OpenLevel( line );
	}
	else
	{
		Script::OpenFile( path, line );
	}
	ImGui::SetWindowFocus( WINDOW_SCRIPT );
}

static void OpenGraph( const char* owner )
{
	showGraph = true;
	GraphView::Open( owner );
	ImGui::SetWindowFocus( WINDOW_GRAPH );
	Help::Event( "graph.open" );
}

static void DrawPerformance()
{
	if( focusPerformance )
	{
		focusPerformance = false;
		ImGui::SetNextWindowFocus();
	}
	// the first time, it joins the Inspector's tabs
	if( ImGui::FindWindowByName( WINDOW_PERFORMANCE ) == NULL )
	{
		ImGuiWindow* inspector = ImGui::FindWindowByName( WINDOW_INSPECTOR );
		if( inspector != NULL && inspector->DockId != 0 )
		{
			ImGui::SetNextWindowDockID( inspector->DockId, ImGuiCond_FirstUseEver );
		}
	}
	if( !ImGui::Begin( WINDOW_PERFORMANCE, &showPerformance ) )
	{
		ImGui::End();
		return;
	}
	UI::Mark( "performance" );

	const Profiler::budget_t& budget = Profiler::CurrentBudget();
	const Profiler::sample_t& now = Profiler::Average();

	// the budget it's measured against
	ImGui::AlignTextToFramePadding();
	ImGui::TextUnformatted( "For" );
	ImGui::SameLine();
	ImGui::SetNextItemWidth( ImGui::CalcTextSize( "This PC, 120 fps" ).x + ImGui::GetFrameHeight() * 2.0f );
	if( ImGui::BeginCombo( "##budget", budget.name ) )
	{
		for( int i = 0; i < Profiler::BudgetCount(); i++ )
		{
			if( ImGui::Selectable( Profiler::Budget( i ).name, i == editor_budget.GetInteger() ) )
			{
				editor_budget.SetInteger( i );
				RefreshProblems( true );
			}
			UI::Tip( Profiler::Budget( i ).help );
		}
		ImGui::EndCombo();
	}
	UI::Tip( budget.help );
	ImGui::SameLine( Max( ImGui::GetCursorPosX(), ImGui::GetContentRegionMax().x - ImGui::GetFrameHeight() ) );
	UI::HelpButton( "panels/performance", "About Performance" );

	// the verdict
	const idStr over = Profiler::Over( now, budget );
	if( over.Length() == 0 )
	{
		ImGui::TextColored( UI::Good(), ICON_OK "  Within the %s budget here", budget.name );
	}
	else
	{
		ImGui::PushTextWrapPos( 0.0f );
		ImGui::TextColored( UI::Warn(), ICON_WARNING "  Over the %s budget here: %s", budget.name, over.c_str() );
		ImGui::PopTextWrapPos();
	}
	if( !IsPlaying() )
	{
		ImGui::PushTextWrapPos( 0.0f );
		ImGui::TextDisabled( "This is the editor's view. Play to measure the game, then pause (Esc) to look." );
		ImGui::PopTextWrapPos();
	}

	// frame times, with the budget's line
	{
		idList<float> frames;
		Profiler::History( frames );
		const float target = budget.frameMs > 0.0f ? budget.frameMs : 1000.0f / 60.0f;
		const float top = target * 2.0f;
		const idStr label = va( "%.1f ms a frame, %d frames a second", now.frameMs, now.frameMs > 0.0f ? idMath::Ftoi( 1000.0f / now.frameMs ) : 0 );
		ImGui::PushStyleColor( ImGuiCol_PlotLines, ImGui::GetStyleColorVec4( ImGuiCol_Text ) );
		ImGui::PlotLines( "##frames", frames.Ptr(), frames.Num(), 0, label, 0.0f, top, ImVec2( -FLT_MIN, 56.0f * UI::Scale() ) );
		ImGui::PopStyleColor();
		const ImVec2 min = ImGui::GetItemRectMin();
		const ImVec2 max = ImGui::GetItemRectMax();
		const float y = max.y - ( max.y - min.y ) * ( target / top );
		ImGui::GetWindowDrawList()->AddLine( ImVec2( min.x, y ), ImVec2( max.x, y ), ImGui::GetColorU32( UI::Warn() ), 1.0f );
		UI::Tip( budget.frameMs > 0.0f ? "Each frame's time; the line is the budget" : "Each frame's time on this PC; the line is 60 frames a second here, not on the Deck" );
	}

	// the heavy places from the last time this level was played
	const idList<Profiler::heavy_t>& heavy = Profiler::HeavyPlaces();
	if( heavy.Num() > 0 && heavyLevel.Icmp( document.Name() ) == 0 )
	{
		ImGui::Spacing();
		ImGui::TextUnformatted( "Heavy places, the worst first" );
		UI::Tip( "Where it was over the budget while you played. Look puts the camera where the player stood, facing the same way." );
		for( int i = 0; i < heavy.Num(); i++ )
		{
			ImGui::PushID( i );
			if( ImGui::SmallButton( ICON_FOCUS "  Look" ) )
			{
				PerformanceLook( heavy[i] );
			}
			ImGui::SameLine();
			ImGui::PushTextWrapPos( 0.0f );
			ImGui::TextDisabled( "%.0f s:", heavy[i].seconds );
			ImGui::SameLine();
			ImGui::TextUnformatted( heavy[i].over );
			ImGui::PopTextWrapPos();
			ImGui::PopID();
		}
	}
	else if( heavyLevel.Icmp( document.Name() ) == 0 && !IsPlaying() )
	{
		Hint( "The last time you played this level, it stayed within the budget." );
	}

	// Understand: where the time goes, and what's drawn
	if( UI::BeginCardAt( 1, "perf_time", ICON_SPARKLES, "Where the time goes", "Each frame on this PC, averaged over about a second." ) )
	{
		const float frame = budget.frameMs > 0.0f ? budget.frameMs : 1000.0f / 60.0f;
		if( ImGui::BeginTable( "perf_time", 3, ImGuiTableFlags_SizingStretchProp ) )
		{
			ImGui::TableSetupColumn( "what", ImGuiTableColumnFlags_WidthStretch, 1.4f );
			ImGui::TableSetupColumn( "value", ImGuiTableColumnFlags_WidthStretch, 0.8f );
			ImGui::TableSetupColumn( "bar", ImGuiTableColumnFlags_WidthStretch, 1.0f );
			PerformanceRow( "The game", "The game's own thinking: monsters, physics, scripts, rules", now.gameMs, frame, "%.2f ms" );
			PerformanceRow( "Finding what's in view", "Working out what can be seen, and which lights touch it", now.viewMs, frame, "%.2f ms" );
			PerformanceRow( "Handing it to the GPU", "Turning what's in view into the GPU's work", now.sendMs, frame, "%.2f ms" );
			PerformanceRow( "The GPU drawing it", "The graphics card drawing the picture", now.gpuMs, frame, "%.2f ms" );
			ImGui::EndTable();
		}
		Hint( "The game and the GPU work side by side, so the frame takes about as long as the slower of them." );
	}
	UI::EndCard();

	if( UI::BeginCardAt( 1, "perf_drawn", ICON_SPARKLES, "What's drawn", "What the view draws. The same on every machine, so this is what the Steam Deck budget is in." ) )
	{
		if( ImGui::BeginTable( "perf_drawn", 3, ImGuiTableFlags_SizingStretchProp ) )
		{
			ImGui::TableSetupColumn( "what", ImGuiTableColumnFlags_WidthStretch, 1.4f );
			ImGui::TableSetupColumn( "value", ImGuiTableColumnFlags_WidthStretch, 0.8f );
			ImGui::TableSetupColumn( "bar", ImGuiTableColumnFlags_WidthStretch, 1.0f );
			PerformanceRow( "Draws", "Each piece of each model and wall, once for its picture and again for each light's shadow", float( now.draws ), float( budget.draws ), "%.0f" );
			PerformanceRow( "Triangles", "The triangles of everything drawn, shadows included", float( now.triangles ), float( budget.triangles ), "%.0f" );
			PerformanceRow( "Lights in view", "Lights touching what can be seen: each one draws what it touches again", float( now.lights ), float( budget.lights ), "%.0f" );
			PerformanceRow( "Things in view", "Models and moving things that can be seen", float( now.things ), float( budget.things ), "%.0f" );
			ImGui::EndTable();
		}
	}
	UI::EndCard();

	// Control: the rest of the engine's counters
	if( UI::BeginCardAt( 2, "perf_engine", ICON_ADVANCED, "Engine counters", "The engine's own numbers, as its stats overlay shows them." ) )
	{
		const Profiler::sample_t& worst = Profiler::Worst();
		ImGui::Text( "Shadow draws: %d", now.shadowDraws );
		ImGui::Text( "Views drawn: %d", now.views );
		UI::Tip( "Each mirror, camera screen and editor view draws the level again" );
		ImGui::Text( "GPU memory: %d MB", now.gpuMemoryMB );
		ImGui::Text( "Worst frame of the last few seconds: %.1f ms", worst.frameMs );
		bool overlay = com_showFPS.GetInteger() >= 2;
		if( ImGui::Checkbox( "The engine's stats overlay while playing", &overlay ) )
		{
			com_showFPS.SetInteger( overlay ? 3 : 0 );
		}
		UI::Tip( "com_showFPS 3: the engine's full overlay, each GPU pass timed" );
	}
	UI::EndCard();

	ImGui::End();
}

static void EditorPerformance_f( const idCmdArgs& args )
{
	const Profiler::budget_t& budget = Profiler::CurrentBudget();
	const Profiler::sample_t& s = Profiler::Average();
	common->Printf( "performance: budget %s; %.1f ms a frame; draws %d triangles %d lights %d things %d\n", budget.name, s.frameMs, s.draws, s.triangles, s.lights, s.things );
	const idStr over = Profiler::Over( s, budget );
	common->Printf( "performance: %s\n", over.Length() > 0 ? va( "over: %s", over.c_str() ) : "within the budget" );
	for( int i = 0; i < Profiler::HeavyPlaces().Num(); i++ )
	{
		const Profiler::heavy_t& h = Profiler::HeavyPlaces()[i];
		common->Printf( "heavy place %d at %s: %s\n", i + 1, h.eye.ToString( 0 ), h.over.c_str() );
	}
}

// the Inspector's card for the selection's problems
static void DrawSelectionProblems()
{
	const Selection sel = document.selection.Primary();
	if( sel.entity < 0 || document.selection.IsFaces() )
	{
		return;
	}
	idList<int> mine;
	for( int i = 0; i < problems.Num(); i++ )
	{
		if( ProblemIsAbout( problems[i], sel.entity, sel.primitive ) )
		{
			mine.Append( i );
		}
	}
	if( mine.Num() == 0 )
	{
		return;
	}
	int worst = Problems::SEV_NOTE;
	for( int i = 0; i < mine.Num(); i++ )
	{
		worst = Max( worst, ( int )problems[mine[i]].severity );
	}
	if( UI::BeginCard( "problems", Problems::SeverityIcon( ( Problems::severity_t )worst ), mine.Num() == 1 ? "1 problem" : va( "%d problems", mine.Num() ), "What's wrong with this, and what to do about it. The Problems panel lists the whole level's." ) )
	{
		if( ImGui::BeginTable( "selproblems", 2 ) )
		{
			ImGui::TableSetupColumn( "icon", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFrameHeight() * 0.8f );
			ImGui::TableSetupColumn( "text", ImGuiTableColumnFlags_WidthStretch );
			for( int i = 0; i < mine.Num(); i++ )
			{
				const Problems::problem_t& p = problems[mine[i]];
				ImGui::PushID( mine[i] );
				ImGui::TableNextRow();
				ImGui::TableSetColumnIndex( 0 );
				ImGui::TextColored( SeverityColor( p.severity ), "%s", Problems::SeverityIcon( p.severity ) );
				ImGui::TableSetColumnIndex( 1 );
				ImGui::PushTextWrapPos( 0.0f );
				ImGui::TextUnformatted( p.text );
				ImGui::PushStyleColor( ImGuiCol_Text, UI::Muted() );
				ImGui::TextUnformatted( p.next );
				ImGui::PopStyleColor();
				ImGui::PopTextWrapPos();
				const idStr fix = FixLabel( p );
				bool changed = false;
				if( fix.Length() > 0 && ImGui::SmallButton( fix ) )
				{
					changed = ApplyFix( p );
				}
				ImGui::PopID();
				if( changed )
				{
					break;
				}
			}
			ImGui::EndTable();
		}
	}
	UI::EndCard();
}

// a marker over everything with a warning or an error, in the 3D view
static void DrawProblemMarkers( const ImGuiDockNode* central )
{
	const idMapFile* map = document.Map();
	if( planView || map == NULL || problemErrors + problemWarnings == 0 || IsPlaying() )
	{
		return;
	}
	ImDrawList* draw = ImGui::GetBackgroundDrawList();
	const ImVec2 lo = central->Pos;
	const ImVec2 hi( central->Pos.x + central->Size.x, central->Pos.y + central->Size.y );
	const float radius = 9.0f * UI::Scale();
	const ImVec2 mouse = ImGui::GetIO().MousePos;
	const bool mouseFree = !ImGui::GetIO().WantCaptureMouse;
	int hoverEntity = -1, hoverPrimitive = -1;
	int drawn = 0;

	auto marker = [&]( const idBounds& bounds, int severity, int entity, int primitive )
	{
		idVec3 top = bounds.GetCenter();
		top.z = bounds[1].z + 12.0f;
		idVec2 sp;
		if( !view.WorldToScreen( top, sp ) || sp.x < lo.x + radius || sp.y < lo.y + radius || sp.x > hi.x - radius || sp.y > hi.y - radius )
		{
			return;
		}
		const ImVec2 at( sp.x, sp.y );
		draw->AddCircleFilled( at, radius, IM_COL32( 20, 24, 29, 220 ) );
		draw->AddCircle( at, radius, ImGui::GetColorU32( SeverityColor( severity ) ), 0, 1.5f );
		const char* icon = Problems::SeverityIcon( ( Problems::severity_t )severity );
		const ImVec2 size = ImGui::CalcTextSize( icon );
		draw->AddText( ImVec2( at.x - size.x * 0.5f, at.y - size.y * 0.5f ), ImGui::GetColorU32( SeverityColor( severity ) ), icon );
		if( mouseFree && ( mouse.x - at.x ) * ( mouse.x - at.x ) + ( mouse.y - at.y ) * ( mouse.y - at.y ) < radius * radius * 1.6f )
		{
			hoverEntity = entity;
			hoverPrimitive = primitive;
		}
		drawn++;
	};

	for( int e = 1; e < map->GetNumEntities() && e < entityProblemOwn.Num() && drawn < 200; e++ )
	{
		if( entityProblemOwn[e] < Problems::SEV_WARNING )
		{
			continue;
		}
		const idMapEntity* ent = map->GetEntity( e );
		idBounds bounds;
		if( !EntityBounds( ent, bounds ) )
		{
			const idVec3 origin = ent->epairs.GetVector( "origin" );
			bounds = idBounds( origin - idVec3( 8, 8, 8 ), origin + idVec3( 8, 8, 8 ) );
		}
		marker( bounds, entityProblemOwn[e], e, -1 );
	}
	const idMapEntity* world = map->GetEntity( 0 );
	for( int p = 0; p < worldProblem.Num() && p < world->GetNumPrimitives() && drawn < 200; p++ )
	{
		idBounds bounds;
		if( worldProblem[p] >= Problems::SEV_WARNING && PrimitiveBounds( world->GetPrimitive( p ), bounds ) )
		{
			marker( bounds, worldProblem[p], 0, p );
		}
	}
	if( hoverEntity >= 0 )
	{
		ProblemTooltip( hoverEntity, hoverPrimitive );
	}
}

// Play when the level has errors: say so first
static void RequestPlayWithErrors( bool fromCamera )
{
	playErrorsAsk = true;
	playErrorsFromCamera = fromCamera;
	const int errors = PlayErrorCount();
	common->Printf( "Editor: Play is waiting: the level has %d error%s\n", errors, errors == 1 ? "" : "s" );
}

// a project from an older Daedalus: say what upgrading changes, and do it only when asked
static void UpgradeProjectNow();

// copies what's unsaved into the autosave folder, now and then (EditorRecover.h)
static void Autosave( bool force = false )
{
	if( !Recover::Due( force ) )
	{
		return;
	}
	Recover::Begin();
	if( document.IsOpen() && document.IsDirty() )
	{
		static int keptRevision = -1;
		static idStr keptName;
		const idStr path = va( "maps/%s.map", document.Name() );
		if( document.IsChangeOpen() || Cutscene::Posing() || ( keptRevision == document.Revision() && keptName.Icmp( path ) == 0 ) )
		{
			Recover::Still( path );
		}
		else
		{
			idStr text;
			document.Snapshot( text );
			Recover::Keep( path, text );
			keptRevision = document.Revision();
			keptName = path;
		}
	}
	if( Gui::IsOpen() && Gui::IsDirty() )
	{
		Recover::Keep( Gui::Doc().path, Gui::Doc().text );
	}
	idStrList paths, texts;
	Script::Unsaved( paths, texts );
	for( int i = 0; i < paths.Num(); i++ )
	{
		Recover::Keep( paths[i], texts[i] );
	}
	Recover::End();
}

// one file's unsaved work, back from a crash. A level becomes a change Undo takes away
static bool BringBack( const char* path )
{
	idStr name = path;
	idStr ext;
	name.ExtractFileExtension( ext );
	bool done = false;
	if( ext.Icmp( "map" ) == 0 )
	{
		idStr text;
		if( !Recover::Read( path, text ) )
		{
			return false;
		}
		name.StripFileExtension();
		name = name.c_str() + idStr::Length( "maps/" );
		if( fileSystem->ReadFile( path, NULL, NULL ) > 0 )
		{
			OpenMap( name );
		}
		else
		{
			if( document.IsDirty() && document.IsOpen() )
			{
				document.Save();		// another level that was just brought back
			}
			document.New( name );		// never saved: only the copy has it
		}
		if( document.IsOpen() && name.Icmp( document.Name() ) == 0 )
		{
			document.BeginChange( "Bring back unsaved work" );
			done = document.Restore( text );
			if( done )
			{
				document.EndChange();
				Recover::Done( path );
			}
			else
			{
				document.CancelChange();
			}
		}
	}
	else
	{
		done = Recover::PutBack( path );
	}
	common->Printf( done ? "recover: brought back %s (%d things)\n" : "recover: couldn't bring back %s\n", path, document.IsOpen() ? document.Map()->GetNumEntities() : 0 );
	return done;
}

static void DrawRecoverDialog()
{
	static bool asked = false;
	if( !asked )
	{
		asked = true;
		if( Recover::Offers().Num() > 0 )
		{
			ImGui::OpenPopup( "Bring back what you had?" );
		}
	}
	ImGui::SetNextWindowSize( ImVec2( 520.0f * UI::Scale(), 0.0f ) );
	if( !ImGui::BeginPopupModal( "Bring back what you had?", NULL, ImGuiWindowFlags_NoResize ) )
	{
		return;
	}
	const idList<Recover::offer_t> offers = Recover::Offers();
	if( offers.Num() == 0 )
	{
		ImGui::CloseCurrentPopup();
	}
	ImGui::TextWrapped( "Daedalus closed before these were saved. It kept a copy of each:" );
	ImGui::Spacing();
	for( int i = 0; i < offers.Num(); i++ )
	{
		const int m = offers[i].minutes;
		ImGui::Bullet();
		ImGui::SameLine();
		ImGui::TextWrapped( "%s%s", offers[i].path.c_str(), m < 0 ? "  (never saved)" : ( m == 0 ? "  (less than a minute of work)" : va( "  (up to %d minute%s after the last save)", m, m == 1 ? "" : "s" ) ) );
	}
	ImGui::Spacing();
	Hint( "A level comes back unsaved: look first, then save. GUIs and scripts go back into their files. What they replace, or whatever you leave, is kept in the project's autosave/old folder." );
	ImGui::Spacing();
	if( UI::ColorButton( ICON_OK "  Bring it back", UI::Good() ) )
	{
		ImGui::CloseCurrentPopup();
		for( int i = 0; i < offers.Num(); i++ )
		{
			BringBack( offers[i].path );
		}
		Status( "Your unsaved work is back. Save when you're happy with it." );
	}
	ImGui::SameLine();
	if( ImGui::Button( "Leave it" ) )
	{
		ImGui::CloseCurrentPopup();
		for( int i = 0; i < offers.Num(); i++ )
		{
			Recover::Done( offers[i].path );
		}
	}
	ImGui::EndPopup();
}

// editorAutosave: copies what's unsaved now, and says what could be brought back
static void EditorAutosave_f( const idCmdArgs& args )
{
	Autosave( true );
	const idList<Recover::offer_t>& offers = Recover::Offers( true );
	for( int i = 0; i < offers.Num(); i++ )
	{
		common->Printf( "recover: %s%s\n", offers[i].path.c_str(), offers[i].minutes < 0 ? " (never saved)" : "" );
	}
	common->Printf( "recover: %d to bring back\n", offers.Num() );
}

// editorRecover <path>: brings one back, as the window at the start does, leaving what's open unsaved
static void EditorRecover_f( const idCmdArgs& args )
{
	if( args.Argc() < 2 )
	{
		common->Printf( "usage: editorRecover maps/<level>.map\n" );
		return;
	}
	document.Close();		// as a crash would
	BringBack( args.Args() );
}

static void DrawUpgradeDialog()
{
	static bool asked = false;
	static idStrList plan;
	static int format = 0;
	if( !asked )
	{
		asked = true;
		format = Assets::ProjectFormat();
		if( format >= 0 && format < Assets::CurrentFormat() )
		{
			Assets::UpgradePlan( plan );
			ImGui::OpenPopup( "Upgrade this project?" );
		}
		else if( format > Assets::CurrentFormat() )
		{
			ImGui::OpenPopup( "Made with a newer Daedalus" );
		}
	}
	ImGui::SetNextWindowSize( ImVec2( 520.0f * UI::Scale(), 0.0f ) );
	if( ImGui::BeginPopupModal( "Upgrade this project?", NULL, ImGuiWindowFlags_NoResize ) )
	{
		if( Assets::ProjectFormat() >= Assets::CurrentFormat() )
		{
			ImGui::CloseCurrentPopup();		// upgraded meanwhile (editorUpgradeProject)
		}
		ImGui::TextWrapped( "This project was made with an older Daedalus. Upgrading it changes:" );
		ImGui::Spacing();
		for( int i = 0; i < plan.Num(); i++ )
		{
			ImGui::Bullet();
			ImGui::SameLine();
			ImGui::TextWrapped( "%s", plan[i].c_str() );
		}
		ImGui::Spacing();
		Hint( "Every file it changes is copied to the project's backups folder first. Not now leaves it as it is; you'll be asked again next time." );
		ImGui::Spacing();
		if( UI::ColorButton( ICON_OK "  Upgrade", UI::Good() ) )
		{
			ImGui::CloseCurrentPopup();
			UpgradeProjectNow();
		}
		ImGui::SameLine();
		if( ImGui::Button( "Not now" ) )
		{
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
	ImGui::SetNextWindowSize( ImVec2( 480.0f * UI::Scale(), 0.0f ) );
	if( ImGui::BeginPopupModal( "Made with a newer Daedalus", NULL, ImGuiWindowFlags_NoResize ) )
	{
		ImGui::TextWrapped( "This project was made with a newer Daedalus (format %d; this one knows %d). It opens, but saving here may lose what the newer version added.", format, Assets::CurrentFormat() );
		ImGui::Spacing();
		if( ImGui::Button( "I understand" ) )
		{
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
}

static void DrawPlayErrorsDialog()
{
	if( playErrorsAsk )
	{
		playErrorsAsk = false;
		ImGui::OpenPopup( "Play with errors?" );
	}
	ImGui::SetNextWindowSize( ImVec2( 480.0f * UI::Scale(), 0.0f ) );
	if( !ImGui::BeginPopupModal( "Play with errors?", NULL, ImGuiWindowFlags_NoResize ) )
	{
		return;
	}
	const int errors = PlayErrorCount();
	ImGui::TextWrapped( "%s", errors == 1 ? "The level has an error, so part of it may not work when you play:" : va( "The level has %d errors, so parts of it may not work when you play:", errors ) );
	ImGui::Spacing();
	int shown = 0, first = -1;
	ImGui::PushTextWrapPos( 0.0f );
	for( int i = 0; i < problems.Num() && shown < 5; i++ )
	{
		if( problems[i].severity != Problems::SEV_ERROR || problems[i].code == "build" || problems[i].code == "leak" )
		{
			continue;
		}
		if( first < 0 )
		{
			first = i;
		}
		ImGui::TextColored( UI::Bad(), ICON_ERROR );
		ImGui::SameLine();
		ImGui::TextUnformatted( problems[i].text );
		shown++;
	}
	ImGui::PopTextWrapPos();
	if( errors > shown )
	{
		Hint( va( "...and %d more in Problems.", errors - shown ) );
	}
	ImGui::Spacing();
	if( UI::ColorButton( ICON_PLAY "  Play anyway", UI::Good() ) )
	{
		ImGui::CloseCurrentPopup();
		playWithErrors = true;
		PlayDocument( playErrorsFromCamera );
	}
	ImGui::SameLine();
	if( ImGui::Button( ICON_FOCUS "  Show me" ) )
	{
		ImGui::CloseCurrentPopup();
		showProblems = true;
		focusProblems = true;
		if( first >= 0 )
		{
			ShowProblem( problems[first] );
		}
	}
	UI::Tip( "Open Problems and look at the first error" );
	ImGui::SameLine();
	if( ImGui::Button( "Cancel" ) || ImGui::IsKeyPressed( ImGuiKey_Escape ) )
	{
		ImGui::CloseCurrentPopup();
	}
	ImGui::EndPopup();
}

/*
-------------------------------------------------------------------------------
	problem console commands (for tests and scripting)
-------------------------------------------------------------------------------
*/

// editorAssets: the project's assets, and what uses each (decision record 0007)
static void EditorAssets_f( const idCmdArgs& args )
{
	Assets::Refresh( true );
	const idList<Assets::asset_t>& all = Assets::All();
	for( int i = 0; i < all.Num(); i++ )
	{
		const Assets::asset_t& a = all[i];
		idList<const Assets::asset_t*> users;
		Assets::UsedBy( a, users );
		idStr names;
		for( int u = 0; u < users.Num(); u++ )
		{
			names += va( "%s%s", u > 0 ? ", " : "", users[u]->name.c_str() );
		}
		common->Printf( "asset %s %s %s used by %d%s%s\n", Assets::KindName( a.kind ), a.name.c_str(), a.id.Length() > 0 ? "[id]" : "[no id]",
						users.Num(), users.Num() > 0 ? ": " : "", names.c_str() );
	}
	common->Printf( "assets: %d\n", all.Num() );
}

// editorUses <asset>: what it uses, and what uses it
static void EditorUses_f( const idCmdArgs& args )
{
	if( args.Argc() < 2 )
	{
		common->Printf( "usage: editorUses <asset name>\n" );
		return;
	}
	Assets::Refresh( true );
	const Assets::asset_t* a = Assets::Find( args.Argv( 1 ) );
	if( a == NULL )
	{
		common->Printf( "editorUses: no asset named %s\n", args.Argv( 1 ) );
		return;
	}
	idList<const Assets::asset_t*> list;
	Assets::Uses( *a, list );
	for( int i = 0; i < list.Num(); i++ )
	{
		common->Printf( "%s uses %s %s\n", a->name.c_str(), Assets::KindName( list[i]->kind ), list[i]->name.c_str() );
	}
	Assets::UsedBy( *a, list );
	for( int i = 0; i < list.Num(); i++ )
	{
		common->Printf( "%s is used by %s %s\n", a->name.c_str(), Assets::KindName( list[i]->kind ), list[i]->name.c_str() );
	}
	for( int i = 0; i < a->madeFrom.Num(); i++ )
	{
		common->Printf( "%s is made from %s\n", a->name.c_str(), a->madeFrom[i].c_str() );
	}
}

// editorProjectFormat: the project's format, and what an upgrade would change
static void EditorProjectFormat_f( const idCmdArgs& args )
{
	const int format = Assets::ProjectFormat();
	if( format < 0 )
	{
		common->Printf( "project format: none (engine content)\n" );
		return;
	}
	common->Printf( "project format: %d (this editor writes %d)\n", format, Assets::CurrentFormat() );
	idStrList plan;
	Assets::UpgradePlan( plan );
	for( int i = 0; i < plan.Num(); i++ )
	{
		common->Printf( "upgrade: %s\n", plan[i].c_str() );
	}
}

static void UpgradeProjectNow()
{
	idStr message;
	const bool ok = Assets::Upgrade( message );
	Status( message );
	common->Printf( "Editor: %s\n", message.c_str() );
	// the open level may be one that changed: read it again, unless it has changes of its own
	if( ok && document.IsOpen() && !document.IsDirty() )
	{
		const idStr name = document.Name();
		OpenMap( name );
	}
}

// editorUpgradeProject: back up and upgrade an older project (what Upgrade does in the dialog)
static void EditorUpgradeProject_f( const idCmdArgs& args )
{
	UpgradeProjectNow();
}

// editorProblems [label]: list the open level's problems
static void EditorProblems_f( const idCmdArgs& args )
{
	RefreshProblems( true );
	showProblems = true;
	focusProblems = true;
	const idStr prefix = args.Argc() > 1 ? va( "%s: ", args.Argv( 1 ) ) : "";
	const idMapFile* map = document.Map();
	for( int i = 0; i < problems.Num(); i++ )
	{
		const Problems::problem_t& p = problems[i];
		const char* thing = ( map != NULL && ProblemEntityValid( p ) && p.where.entity > 0 ) ? map->GetEntity( p.where.entity )->epairs.GetString( "name" ) : "";
		common->Printf( "%sproblem: %s %s [%s] %s\n", prefix.c_str(), Problems::SeverityName( p.severity ), p.code.c_str(), thing, p.text.c_str() );
	}
	common->Printf( "%sproblems: %d errors, %d warnings, %d notes\n", prefix.c_str(), problemErrors, problemWarnings, problemNotes );
}

// editorFixProblem <code>: apply the fix of the first problem of that kind
static void EditorFixProblem_f( const idCmdArgs& args )
{
	if( args.Argc() != 2 )
	{
		common->Printf( "usage: editorFixProblem <code>\n" );
		return;
	}
	RefreshProblems( true );
	for( int i = 0; i < problems.Num(); i++ )
	{
		if( problems[i].code.Icmp( args.Argv( 1 ) ) == 0 )
		{
			common->Printf( ApplyFix( problems[i] ) ? "fixed %s\n" : "couldn't fix %s\n", args.Argv( 1 ) );
			return;
		}
	}
	common->Printf( "no %s problem\n", args.Argv( 1 ) );
}

static void EditorCheckProject_f( const idCmdArgs& args )
{
	CheckEveryLevel();
}

// editorPlace <classname> <x> <y> <z> [key value]...: add a thing (selected)
// links two things as Link to... does: editorLink <from name> <to name>
// makes a light a point or a spot light, as the Light card does: editorLightKind <name> point|spot
static void EditorLightKind_f( const idCmdArgs& args )
{
	const int index = args.Argc() >= 3 ? EntityIndexByName( args.Argv( 1 ) ) : -1;
	if( index <= 0 )
	{
		common->Printf( "usage: editorLightKind <light name> point|spot\n" );
		return;
	}
	idMapEntity* ent = document.Map()->GetEntity( index );
	document.BeginChange( "Light kind" );
	SetLightKind( ent, idStr::Icmp( args.Argv( 2 ), "spot" ) == 0 );
	document.EndChange();
	common->Printf( "light %s: %s target [%s] right [%s] up [%s] radius [%s]\n", args.Argv( 1 ), IsSpotLight( ent ) ? "spot" : "point",
					ent->epairs.GetString( "light_target" ), ent->epairs.GetString( "light_right" ), ent->epairs.GetString( "light_up" ), ent->epairs.GetString( "light_radius" ) );
}

static void EditorLink_f( const idCmdArgs& args )
{
	if( args.Argc() < 3 )
	{
		common->Printf( "usage: editorLink <from name> <to name>\n" );
		return;
	}
	const int from = EntityIndexByName( args.Argv( 1 ) );
	const int to = EntityIndexByName( args.Argv( 2 ) );
	if( from <= 0 || to <= 0 )
	{
		common->Printf( "editorLink: no thing named %s\n", from <= 0 ? args.Argv( 1 ) : args.Argv( 2 ) );
		return;
	}
	linkSource = from;
	linkRuleKind = -1;
	FinishLinkPick( Selection( to ) );
}

// editorRule <from> <do> [<to>|-] [<value>] [after <seconds>] [times <n>]: adds a line to a thing's
// When/Do card, as the card does
static void EditorRule_f( const idCmdArgs& args )
{
	int kind = -1;
	for( int k = 0; args.Argc() >= 3 && k < Rules::DO_NUM; k++ )
	{
		if( idStr::Icmp( args.Argv( 2 ), Rules::DoName( ( Rules::doKind_t )k ) ) == 0 )
		{
			kind = k;
		}
	}
	const int from = args.Argc() >= 3 ? EntityIndexByName( args.Argv( 1 ) ) : -1;
	if( kind < 0 || from < 0 )
	{
		common->Printf( "usage: editorRule <from> <do> [<to>|-] [<value>] [after <seconds>] [times <n>]; do is one of" );
		for( int k = 0; k < Rules::DO_NUM; k++ )
		{
			common->Printf( " %s", Rules::DoName( ( Rules::doKind_t )k ) );
		}
		common->Printf( "\n" );
		return;
	}
	Rules::do_t d;
	d.kind = ( Rules::doKind_t )kind;
	d.arg = Rules::DoDefaultArg( d.kind );
	int at = 3;
	if( Rules::DoNeedsThing( d.kind ) || ( args.Argc() > at && idStr::Cmp( args.Argv( at ), "-" ) == 0 ) )
	{
		d.thing = args.Argc() > at && idStr::Cmp( args.Argv( at ), "-" ) != 0 ? args.Argv( at ) : "";
		at++;
	}
	if( Rules::DoArg( d.kind ) != Rules::ARG_NONE && args.Argc() > at && idStr::Icmp( args.Argv( at ), "after" ) != 0 && idStr::Icmp( args.Argv( at ), "times" ) != 0 )
	{
		d.arg = args.Argv( at++ );
		if( d.kind == Rules::DO_LEVEL && d.arg.Icmp( "next" ) == 0 )
		{
			d.arg = Rules::NEXT_LEVEL;	// the console would split it at the *
		}
	}
	while( args.Argc() > at + 1 )
	{
		if( idStr::Icmp( args.Argv( at ), "after" ) == 0 )
		{
			d.after = Max( 0.0f, ( float )atof( args.Argv( at + 1 ) ) );
		}
		else if( idStr::Icmp( args.Argv( at ), "times" ) == 0 )
		{
			d.times = Max( 0, atoi( args.Argv( at + 1 ) ) );
		}
		at += 2;
	}
	if( Rules::DoNeedsThing( d.kind ) && EntityIndexByName( d.thing ) <= 0 )
	{
		common->Printf( "editorRule: no thing named %s\n", d.thing.c_str() );
		return;
	}
	idMapEntity* ent = document.Map()->GetEntity( from );
	idList<Rules::do_t> dos;
	Rules::Read( ent, dos );
	for( int i = 0; i < dos.Num(); i++ )
	{
		if( Rules::Format( dos[i] ) == Rules::Format( d ) )
		{
			Status( va( "%s already does that.", ent->epairs.GetString( "name" ) ) );
			return;
		}
	}
	document.BeginChange( "Add rule" );
	EnsureName( ent );
	const idStr key = Rules::Add( ent, d );
	document.EndChange();
	Status( va( "%s: %s (%s).", ent->epairs.GetString( "name" ), Rules::Sentence( d ).c_str(), key.c_str() ) );
}

// editorListRules <name>: what a thing does when it goes off
static void EditorListRules_f( const idCmdArgs& args )
{
	const int index = args.Argc() >= 2 ? EntityIndexByName( args.Argv( 1 ) ) : -1;
	if( index <= 0 )
	{
		common->Printf( "usage: editorListRules <name>\n" );
		return;
	}
	const idMapEntity* ent = document.Map()->GetEntity( index );
	idList<Rules::do_t> dos;
	Rules::Read( ent, dos );
	idDict whenArgs;
	const idDeclEntityDef* def = static_cast<const idDeclEntityDef*>( declManager->FindType( DECL_ENTITYDEF, ent->epairs.GetString( "classname" ), false ) );
	if( def != NULL )
	{
		whenArgs.Copy( def->dict );
	}
	whenArgs.Copy( ent->epairs );
	common->Printf( "rules %s: %s\n", args.Argv( 1 ), Rules::WhenWords( whenArgs ).c_str() );
	for( int i = 0; i < dos.Num(); i++ )
	{
		common->Printf( "rule %s: %s [%s] builds into %s\n", args.Argv( 1 ), Rules::Sentence( dos[i] ).c_str(), dos[i].key.c_str(), Rules::BuildsInto( args.Argv( 1 ), dos[i] ).c_str() );
	}
	common->Printf( "%s does %d things\n", args.Argv( 1 ), dos.Num() );
}

// editorGraphNode <owner> <line>: adds a node to a thing's graph, as the graph panel does; the line is
// as in a node key ("chance 30", "do hide crate1", "do message - : Words")
static void EditorGraphNode_f( const idCmdArgs& args )
{
	const int from = args.Argc() >= 3 ? EntityIndexByName( args.Argv( 1 ) ) : -1;
	if( from < 0 || !document.IsOpen() )
	{
		common->Printf( "usage: editorGraphNode <owner> <kind> [numbers] [ports] [: words]\n" );
		return;
	}
	idMapEntity* ent = document.Map()->GetEntity( from );
	Graph::graph_t graph;
	Graph::Load( ent, graph );
	Graph::node_t node;
	node.id = Graph::NewId( graph );
	idStr line = args.Args( 2, -1, false );
	line.Replace( " :", " : " );
	line.Replace( "  ", " " );
	if( !Graph::Parse( line, node ) )
	{
		common->Printf( "editorGraphNode: that isn't a node the editor can read: %s\n", line.c_str() );
		return;
	}
	document.BeginChange( "Add node" );
	EnsureName( ent );
	graph.owner = ent->epairs.GetString( "name" );
	graph.nodes.Append( node );
	Graph::Store( ent, graph );
	document.EndChange();
	common->Printf( "graph %s: added %s: %s\n", graph.owner.c_str(), node.id.c_str(), Graph::Sentence( node ).c_str() );
}

// editorGraphWire <owner> <from> <port> <to>: wires one node to another ("when" is the thing's When)
static void EditorGraphWire_f( const idCmdArgs& args )
{
	const int owner = args.Argc() == 5 ? EntityIndexByName( args.Argv( 1 ) ) : -1;
	int port = -1;
	for( int p = 0; args.Argc() == 5 && p < Graph::PORT_NUM; p++ )
	{
		if( idStr::Icmp( args.Argv( 3 ), Graph::PortWord( ( Graph::port_t )p ) ) == 0 )
		{
			port = p;
		}
	}
	if( owner < 0 || port < 0 )
	{
		common->Printf( "usage: editorGraphWire <owner> <from> then|yes|no|each|done <to>\n" );
		return;
	}
	idMapEntity* ent = document.Map()->GetEntity( owner );
	Graph::graph_t graph;
	Graph::Load( ent, graph );
	const int a = graph.Find( args.Argv( 2 ) );
	const int b = graph.Find( args.Argv( 4 ) );
	if( a < 0 || b < 0 || !Graph::KindHasPort( graph.nodes[a].kind, ( Graph::port_t )port ) || !Graph::KindTakesInput( graph.nodes[b].kind ) )
	{
		common->Printf( "editorGraphWire: %s can't be wired %s to %s\n", args.Argv( 2 ), args.Argv( 3 ), args.Argv( 4 ) );
		return;
	}
	document.BeginChange( "Wire nodes" );
	graph.nodes[a].out[port].AddUnique( graph.nodes[b].id );
	Graph::Store( ent, graph );
	document.EndChange();
	common->Printf( "graph %s: %s %s %s\n", graph.owner.c_str(), args.Argv( 2 ), args.Argv( 3 ), args.Argv( 4 ) );
}

// editorGraphNumber <name> <start>: a level-wide number, kept on worldspawn
static void EditorGraphNumber_f( const idCmdArgs& args )
{
	if( args.Argc() != 3 || !document.IsOpen() )
	{
		common->Printf( "usage: editorGraphNumber <name> <start value>\n" );
		return;
	}
	document.BeginChange( "Add a number" );
	document.Map()->GetEntity( 0 )->epairs.Set( va( VAR_PREFIX "%s", args.Argv( 1 ) ), args.Argv( 2 ) );
	document.EndChange();
	common->Printf( "number %s starts at %s\n", args.Argv( 1 ), args.Argv( 2 ) );
}

// editorGraph <owner>: shows a thing's graph in the Graph panel
static void EditorGraph_f( const idCmdArgs& args )
{
	// the console splits "-level" into "-" and "level"
	const bool level = ( args.Argc() == 2 && idStr::Icmp( args.Argv( 1 ), "-level" ) == 0 ) ||
					   ( args.Argc() == 3 && idStr::Cmp( args.Argv( 1 ), "-" ) == 0 && idStr::Icmp( args.Argv( 2 ), "level" ) == 0 );
	if( !level && ( args.Argc() != 2 || EntityIndexByName( args.Argv( 1 ) ) < 0 ) )
	{
		common->Printf( "usage: editorGraph <owner> | -level\n" );
		return;
	}
	if( UI::Depth() < 1 )
	{
		UI::SetDepth( 1 );
	}
	showGraph = true;
	if( level )
	{
		GraphView::ShowLevel();
		const int things = GraphView::LevelThings();
		common->Printf( "graph panel: the whole level, %d thing%s with rules\n", things, things == 1 ? "" : "s" );
		return;
	}
	GraphView::Open( args.Argv( 1 ) );
	common->Printf( "graph panel: %s\n", args.Argv( 1 ) );
}

// editorListGraph <owner>: a thing's graph, node by node, and its keys
static void EditorListGraph_f( const idCmdArgs& args )
{
	const int index = args.Argc() >= 2 ? EntityIndexByName( args.Argv( 1 ) ) : -1;
	if( index < 0 )
	{
		common->Printf( "usage: editorListGraph <owner>\n" );
		return;
	}
	const idMapEntity* ent = document.Map()->GetEntity( index );
	Graph::graph_t graph;
	Graph::Load( ent, graph );
	for( int i = 0; i < graph.nodes.Num(); i++ )
	{
		const Graph::node_t& node = graph.nodes[i];
		idStr wires;
		for( int p = 0; p < Graph::PORT_NUM; p++ )
		{
			for( int o = 0; o < node.out[p].Num(); o++ )
			{
				wires += va( " %s %s", Graph::PortWord( ( Graph::port_t )p ), node.out[p][o].c_str() );
			}
		}
		common->Printf( "graph %s: %s %s (%s)%s\n", args.Argv( 1 ), node.id.c_str(), Graph::Sentence( node ).c_str(), Graph::IsNative( graph, node ) ? "native" : "script", wires.c_str() );
	}
	for( int i = 0; i < ent->epairs.GetNumKeyVals(); i++ )
	{
		const idKeyValue* kv = ent->epairs.GetKeyVal( i );
		if( Graph::IsNodeKey( kv->GetKey() ) || Rules::IsRuleKey( kv->GetKey() ) || kv->GetKey().Icmp( KEY_GRAPH ) == 0 )
		{
			common->Printf( "graph key %s %s = %s\n", args.Argv( 1 ), kv->GetKey().c_str(), kv->GetValue().c_str() );
		}
	}
	common->Printf( "%s has %d nodes\n", args.Argv( 1 ), graph.nodes.Num() );
}

// editorRulesScript: what saving would write in maps/<level>.rules.script
static void EditorRulesScript_f( const idCmdArgs& args )
{
	if( !document.IsOpen() )
	{
		return;
	}
	idStr script;
	const int made = Graph::Expand( document.Map(), script );
	Rules::Strip( document.Map() );
	int lines = 0;
	idStr line;
	for( int i = 0; i < script.Length(); i++ )
	{
		if( script[i] == '\n' )
		{
			common->Printf( "rules.script: %s\n", line.c_str() );
			line.Clear();
			lines++;
		}
		else if( script[i] != '\r' )
		{
			line.Append( script[i] );
		}
	}
	common->Printf( "saving makes %d helpers and %d lines of script\n", made, lines );
}

// the script panel's commands (decision record 0009). Text to put in is one quoted argument, with
// \n and \t for new lines and tabs and ` for a double quote
static idStr ScriptArgText( const char* text )
{
	idStr out;
	for( const char* c = text; *c != '\0'; c++ )
	{
		if( c[0] == '\\' && c[1] == 'n' )
		{
			out += '\n';
			c++;
		}
		else if( c[0] == '\\' && c[1] == 't' )
		{
			out += '\t';
			c++;
		}
		else if( *c == '`' )
		{
			out += '"';
		}
		else
		{
			out += *c;
		}
	}
	return out;
}

// editorScript [level|rules|<path>] [line]
static void EditorScript_f( const idCmdArgs& args )
{
	if( !document.IsOpen() )
	{
		common->Printf( "usage: editorScript [level|rules|<path>] [line], with a level open\n" );
		return;
	}
	if( UI::Depth() < 2 )
	{
		UI::SetDepth( 2 );
	}
	const char* which = args.Argc() >= 2 ? args.Argv( 1 ) : "level";
	const int line = args.Argc() >= 3 ? atoi( args.Argv( 2 ) ) : 0;
	showScriptPanel = true;
	if( idStr::Icmp( which, "level" ) == 0 )
	{
		Script::OpenLevel( line );
	}
	else if( idStr::Icmp( which, "rules" ) == 0 )
	{
		Script::OpenRules( line );
	}
	else
	{
		Script::OpenFile( which, line );
	}
	common->Printf( "script panel: %s\n", Script::CurrentPath().c_str() );
}

static void EditorScriptInsert_f( const idCmdArgs& args )
{
	if( args.Argc() != 2 )
	{
		common->Printf( "usage: editorScriptInsert \"text\" (\\n new line, \\t tab, ` for a double quote)\n" );
		return;
	}
	Script::Insert( ScriptArgText( args.Argv( 1 ) ) );
}

static void EditorScriptGoto_f( const idCmdArgs& args )
{
	if( args.Argc() != 2 )
	{
		common->Printf( "usage: editorScriptGoto <line>\n" );
		return;
	}
	Script::GoToLine( atoi( args.Argv( 1 ) ) );
}

static void EditorScriptFind_f( const idCmdArgs& args )
{
	if( args.Argc() != 2 )
	{
		common->Printf( "usage: editorScriptFind \"text\"\n" );
		return;
	}
	common->Printf( "script: %s %s\n", args.Argv( 1 ), Script::Find( ScriptArgText( args.Argv( 1 ) ) ) ? "found" : "not found" );
}

static void EditorScriptUndo_f( const idCmdArgs& args )
{
	common->Printf( "script: %s\n", Script::Undo() ? "undone" : "nothing to undo" );
}

static void EditorScriptSave_f( const idCmdArgs& args )
{
	Script::SaveAll();
}

// editorScriptBreak <line> [file]: a breakpoint on or off (the open file, or the level's script)
static void EditorScriptBreak_f( const idCmdArgs& args )
{
	if( args.Argc() < 2 )
	{
		common->Printf( "usage: editorScriptBreak <line> [file]\n" );
		return;
	}
	idStr path = args.Argc() > 2 ? args.Argv( 2 ) : Script::CurrentPath().c_str();
	if( path.Length() == 0 )
	{
		path = Script::LevelPath();
	}
	Script::ToggleBreakpoint( path, atoi( args.Argv( 1 ) ) );
}

// editorScriptDebug: what's stopped, where, the functions it's inside and their values
static void EditorScriptDebug_f( const idCmdArgs& args )
{
	Script::DebugPrint();
}

// editorScriptStep [run|into|over|out]: lets a stopped script go
static void EditorScriptStep_f( const idCmdArgs& args )
{
	const char* how = args.Argc() > 1 ? args.Argv( 1 ) : "run";
	if( !Script::DebugHeld() )
	{
		common->Printf( "debug: no script is stopped\n" );
		return;
	}
	Script::DebugStep( idStr::Icmp( how, "into" ) == 0 ? 1 : ( idStr::Icmp( how, "over" ) == 0 ? 2 : ( idStr::Icmp( how, "out" ) == 0 ? 3 : 0 ) ) );
}

static int awaitFrames = 0;

// editorScriptAwait [seconds]: holds the commands after it until a script stops (for tests: how many
// frames that takes depends on how fast they're drawn)
static void EditorScriptAwait_f( const idCmdArgs& args )
{
	const int now = Sys_Milliseconds();
	const int until = args.Argc() > 2 ? atoi( args.Argv( 2 ) ) : now + 1000 * ( args.Argc() > 1 ? atoi( args.Argv( 1 ) ) : 30 );
	if( Script::DebugHeld() || Gui::DebugStopText()[0] != '\0' )
	{
		return;
	}
	if( now >= until )
	{
		common->Printf( "debug: nothing stopped in time\n" );
		return;
	}
	cmdSystem->BufferCommandText( CMD_EXEC_INSERT, va( "wait 1\neditorScriptAwait 0 %d\n", until ) );
}

// editorAwait view|stopped|<level> [seconds]: holds the commands after it until a big level is all in the
// view, Play has stopped, or that level is being played with the player in (for tests, as above)
static void EditorAwait_f( const idCmdArgs& args )
{
	const idStr what = args.Argv( 1 );
	const int now = Sys_Milliseconds();
	const int until = args.Argc() > 3 ? atoi( args.Argv( 3 ) ) : now + 1000 * ( args.Argc() > 2 ? atoi( args.Argv( 2 ) ) : 60 );
	bool done = false;
	if( what == "view" )
	{
		done = !view.IsLoading() && awaitFrames > 0;	// a level just opened starts going in at the next frame
	}
	else if( what == "stopped" )
	{
		done = !IsPlaying();
	}
	else
	{
		done = session != NULL && session->GetState() == idSession::INGAME && !playReloading && game != NULL && game->IsInGame() && gameEdit->PlayerIsValid() && heavyLevel.Icmp( what ) == 0;
	}
	awaitFrames = done ? 0 : awaitFrames + 1;
	if( done )
	{
		return;
	}
	if( now >= until )
	{
		common->Printf( "await: no %s in time\n", what.c_str() );
		return;
	}
	cmdSystem->BufferCommandText( CMD_EXEC_INSERT, va( "wait 2\neditorAwait %s 0 %d\n", what.c_str(), until ) );
}

// editorScriptWatch <name>: a name's value as the stopped script sees it (or a $thing)
static void EditorScriptWatch_f( const idCmdArgs& args )
{
	if( args.Argc() < 2 )
	{
		common->Printf( "usage: editorScriptWatch <name>\n" );
		return;
	}
	// "$thing" must be quoted (the console reads $name as a setting); any words are joined again
	idStr name;
	for( int i = 1; i < args.Argc(); i++ )
	{
		name += args.Argv( i );
	}
	common->Printf( "debug watch: %s = %s\n", name.c_str(), Script::DebugValue( name ).c_str() );
}

// editorScriptGameError "message": as if the game had stopped on it (for tests)
static void EditorScriptGameError_f( const idCmdArgs& args )
{
	if( args.Argc() != 2 )
	{
		common->Printf( "usage: editorScriptGameError \"message\"\n" );
		return;
	}
	NoteGameError( ScriptArgText( args.Argv( 1 ) ) );
}

static void EditorScriptCheck_f( const idCmdArgs& args )
{
	Script::Check();
}

static void EditorScriptText_f( const idCmdArgs& args )
{
	const idStr text = Script::Text();
	idStr line;
	int number = 1;
	for( int i = 0; i <= text.Length(); i++ )
	{
		if( i == text.Length() || text[i] == '\n' )
		{
			common->Printf( "script %d: %s\n", number++, line.c_str() );
			line.Clear();
		}
		else
		{
			line.Append( text[i] );
		}
	}
}

static void EditorScriptFunctions_f( const idCmdArgs& args )
{
	idList<Script::function_t> functions;
	Script::Functions( functions );
	for( int i = 0; i < functions.Num(); i++ )
	{
		common->Printf( "function: %s (line %d%s)\n", functions[i].name.c_str(), functions[i].line, functions[i].takesNothing ? "" : ", takes values" );
	}
	common->Printf( "%d functions\n", functions.Num() );
}

static void EditorScriptNewFunction_f( const idCmdArgs& args )
{
	if( args.Argc() != 2 )
	{
		common->Printf( "usage: editorScriptNewFunction <name>\n" );
		return;
	}
	if( UI::Depth() < 2 )
	{
		UI::SetDepth( 2 );
	}
	showScriptPanel = true;
	if( Script::AddFunction( args.Argv( 1 ) ).Length() == 0 )
	{
		common->Printf( "script: can't add %s\n", args.Argv( 1 ) );
	}
}

// editorScriptEvents <start>: the game's script events whose names start so
static void EditorScriptEvents_f( const idCmdArgs& args )
{
	idStrList events;
	gameEdit->ScriptEvents( events );
	const char* start = args.Argc() >= 2 ? args.Argv( 1 ) : "";
	int shown = 0;
	for( int i = 0; i < events.Num(); i++ )
	{
		if( idStr::Icmpn( events[i], start, idStr::Length( start ) ) == 0 )
		{
			idStr line = events[i];
			line.Replace( "\t", " | " );
			common->Printf( "event: %s\n", line.c_str() );
			shown++;
		}
	}
	common->Printf( "%d of %d events\n", shown, events.Num() );
}

static void EditorPlace_f( const idCmdArgs& args )
{
	if( args.Argc() < 5 || ( args.Argc() - 5 ) % 2 != 0 || !document.IsOpen() )
	{
		common->Printf( "usage: editorPlace <classname> <x> <y> <z> [key value]...\n" );
		return;
	}
	idDict keys;
	for( int i = 5; i + 1 < args.Argc(); i += 2 )
	{
		keys.Set( args.Argv( i ), args.Argv( i + 1 ) );
	}
	const idVec3 origin( atof( args.Argv( 2 ) ), atof( args.Argv( 3 ) ), atof( args.Argv( 4 ) ) );
	const int index = document.AddEntity( args.Argv( 1 ), origin, &keys );
	if( index >= 0 )
	{
		common->Printf( "placed %s\n", document.Map()->GetEntity( index )->epairs.GetString( "name" ) );
	}
}

// editorSetKey <key> [value]: change a setting of the selected thing (no value removes it)
static void EditorSetKey_f( const idCmdArgs& args )
{
	idMapEntity* ent = document.SelectedEntity();
	if( args.Argc() < 2 || ent == NULL )
	{
		common->Printf( "usage: editorSetKey <key> [value], with something selected\n" );
		return;
	}
	document.BeginChange( "Change setting" );
	if( args.Argc() >= 3 )
	{
		// a brush thing's model is named after it, as when renamed in the Inspector
		if( idStr::Icmp( args.Argv( 1 ), "name" ) == 0 && ent->GetNumPrimitives() > 0 && idStr::Icmp( ent->epairs.GetString( "name" ), ent->epairs.GetString( "model" ) ) == 0 )
		{
			ent->epairs.Set( "model", args.Argv( 2 ) );
		}
		ent->epairs.Set( args.Argv( 1 ), args.Argv( 2 ) );
	}
	else
	{
		ent->epairs.Delete( args.Argv( 1 ) );
	}
	document.EndChange();
}

// editorRagdoll on|off: make the selected model's thing a ragdoll, or a plain model again
static void EditorRagdoll_f( const idCmdArgs& args )
{
	idMapEntity* ent = document.SelectedEntity();
	const Import::model_t* m = ent != NULL ? Import::FindByModel( ent->epairs.GetString( "model" ) ) : NULL;
	if( args.Argc() < 2 || m == NULL )
	{
		common->Printf( "usage: editorRagdoll on|off, with a brought-in model selected\n" );
		return;
	}
	SetRagdoll( ent, m, idStr::Icmp( args.Argv( 1 ), "off" ) != 0 );
}

// editorRagdollInfo <model name>: the ragdoll's bodies and joints, as the game reads them
static void EditorRagdollInfo_f( const idCmdArgs& args )
{
	if( args.Argc() < 2 )
	{
		common->Printf( "usage: editorRagdollInfo <model name>\n" );
		return;
	}
	const idDeclAF* af = static_cast<const idDeclAF*>( declManager->FindType( DECL_AF, Import::RagdollName( args.Argv( 1 ) ), false ) );
	if( af == NULL || af->GetState() == DS_DEFAULTED )
	{
		common->Printf( "ragdoll %s: none\n", args.Argv( 1 ) );
		return;
	}
	common->Printf( "ragdoll %s: %d bodies, %d joints\n", args.Argv( 1 ), af->bodies.Num(), af->constraints.Num() );
	for( int i = 0; i < af->bodies.Num(); i++ )
	{
		common->Printf( "ragdoll body %s: %s\n", af->bodies[i]->name.c_str(), af->bodies[i]->containedJoints.c_str() );
	}
	for( int i = 0; i < af->constraints.Num(); i++ )
	{
		common->Printf( "ragdoll joint %s: %s to %s\n", af->constraints[i]->name.c_str(), af->constraints[i]->body1.c_str(), af->constraints[i]->body2.c_str() );
	}
	const idDeclEntityDef* def = static_cast<const idDeclEntityDef*>( declManager->FindType( DECL_ENTITYDEF, Import::RagdollClass( args.Argv( 1 ) ), false ) );
	common->Printf( "ragdoll thing %s: %s\n", Import::RagdollClass( args.Argv( 1 ) ).c_str(), def != NULL ? def->dict.GetString( "spawnclass" ) : "missing" );
}

static void RegisterProblemCommands()
{
	cmdSystem->AddCommand( "editorProblems", EditorProblems_f, CMD_FL_SYSTEM, "lists the open level's problems" );
	cmdSystem->AddCommand( "editorAssets", EditorAssets_f, CMD_FL_SYSTEM, "lists the project's assets and what uses each" );
	cmdSystem->AddCommand( "editorUses", EditorUses_f, CMD_FL_SYSTEM, "what an asset uses and what uses it: editorUses <name>" );
	cmdSystem->AddCommand( "editorProjectFormat", EditorProjectFormat_f, CMD_FL_SYSTEM, "the project's format and what an upgrade would change" );
	cmdSystem->AddCommand( "editorUpgradeProject", EditorUpgradeProject_f, CMD_FL_SYSTEM, "backs up and upgrades an older project" );
	cmdSystem->AddCommand( "editorPlayLog", PlayLog_f, CMD_FL_SYSTEM, "prints the play log: what went off the last time you played from the editor" );
	cmdSystem->AddCommand( "editorPerformance", EditorPerformance_f, CMD_FL_SYSTEM, "prints the Performance panel: the budget, this second's numbers and the heavy places" );
	cmdSystem->AddCommand( "editorFixProblem", EditorFixProblem_f, CMD_FL_SYSTEM, "applies the fix of the first problem with the given code" );
	cmdSystem->AddCommand( "editorCheckProject", EditorCheckProject_f, CMD_FL_SYSTEM, "checks every level in the project for problems" );
	cmdSystem->AddCommand( "editorLightKind", EditorLightKind_f, CMD_FL_SYSTEM, "makes a light a point or a spot light: editorLightKind <light name> point|spot" );
	cmdSystem->AddCommand( "editorRagdoll", EditorRagdoll_f, CMD_FL_SYSTEM, "makes the selected model's thing a ragdoll, as its Model card's Falls like a ragdoll does: editorRagdoll on|off" );
	cmdSystem->AddCommand( "editorRagdollInfo", EditorRagdollInfo_f, CMD_FL_SYSTEM, "prints a model's ragdoll: editorRagdollInfo <model name>" );
	cmdSystem->AddCommand( "editorRule", EditorRule_f, CMD_FL_SYSTEM, "adds a line to a thing's When/Do card, as the card does: editorRule <from> <do> [<to>|-] [<value>] [after <seconds>] [times <n>]" );
	cmdSystem->AddCommand( "editorListRules", EditorListRules_f, CMD_FL_SYSTEM, "lists what a thing does when it goes off: editorListRules <name>" );
	cmdSystem->AddCommand( "editorGraphNode", EditorGraphNode_f, CMD_FL_SYSTEM, "adds a node to a thing's graph: editorGraphNode <owner> <kind> [numbers] [ports] [: words]" );
	cmdSystem->AddCommand( "editorGraphWire", EditorGraphWire_f, CMD_FL_SYSTEM, "wires two nodes of a thing's graph: editorGraphWire <owner> <from> then|yes|no|each|done <to>" );
	cmdSystem->AddCommand( "editorGraphNumber", EditorGraphNumber_f, CMD_FL_SYSTEM, "adds a level-wide number: editorGraphNumber <name> <start value>" );
	cmdSystem->AddCommand( "editorGraph", EditorGraph_f, CMD_FL_SYSTEM, "shows a thing's graph in the Graph panel: editorGraph <owner>" );
	cmdSystem->AddCommand( "editorListGraph", EditorListGraph_f, CMD_FL_SYSTEM, "lists a thing's graph and its keys: editorListGraph <owner>" );
	cmdSystem->AddCommand( "editorRulesScript", EditorRulesScript_f, CMD_FL_SYSTEM, "prints what saving writes in the level's rules script" );
	cmdSystem->AddCommand( "editorScript", EditorScript_f, CMD_FL_SYSTEM, "opens the Script panel: editorScript [level|rules|<path>] [line]" );
	cmdSystem->AddCommand( "editorScriptInsert", EditorScriptInsert_f, CMD_FL_SYSTEM, "types into the Script panel at its cursor: editorScriptInsert \"text\"" );
	cmdSystem->AddCommand( "editorScriptGoto", EditorScriptGoto_f, CMD_FL_SYSTEM, "puts the Script panel's cursor on a line" );
	cmdSystem->AddCommand( "editorScriptFind", EditorScriptFind_f, CMD_FL_SYSTEM, "finds text in the Script panel" );
	cmdSystem->AddCommand( "editorScriptUndo", EditorScriptUndo_f, CMD_FL_SYSTEM, "undoes the Script panel's last change" );
	cmdSystem->AddCommand( "editorScriptSave", EditorScriptSave_f, CMD_FL_SYSTEM, "saves the Script panel's files and checks the level's script" );
	cmdSystem->AddCommand( "editorScriptBreak", EditorScriptBreak_f, CMD_FL_SYSTEM, "a breakpoint on or off: line [file]" );
	cmdSystem->AddCommand( "editorScriptDebug", EditorScriptDebug_f, CMD_FL_SYSTEM, "prints where a stopped script is, its call stack and values" );
	cmdSystem->AddCommand( "editorAwait", EditorAwait_f, CMD_FL_SYSTEM, "holds the commands after it until the view is ready, Play has stopped or a level is being played: editorAwait view|stopped|<level> [seconds]" );
	cmdSystem->AddCommand( "editorScriptAwait", EditorScriptAwait_f, CMD_FL_SYSTEM, "holds the commands after it until a script or a GUI event stops at a breakpoint, or some seconds pass" );
	Find::Init( CollectFind, Status );
	cmdSystem->AddCommand( "editorAutosave", EditorAutosave_f, CMD_FL_SYSTEM, "copies unsaved work into the autosave folder now, and lists what could be brought back" );
	cmdSystem->AddCommand( "editorNextLevel", EditorNextLevel_f, CMD_FL_SYSTEM, "opens a level and takes the game being played on to it: editorNextLevel <level>" );
	Levels::RegisterCommands();
	Pdas::RegisterCommands();
	Cutscene::RegisterCommands();
	Anims::RegisterCommands();
	Anims::previewSound = PreviewSound;
	Anims::practiceFigure = PracticeFigure;
	cmdSystem->AddCommand( "editorDoomCamera", Cutscene::EditorDoomCamera_f, CMD_FL_SYSTEM, "a DOOM 3 camera in the level: editorDoomCamera <name|all> [at <ms>|cutscene]" );
	cmdSystem->AddCommand( "editorRecover", EditorRecover_f, CMD_FL_SYSTEM, "brings back a file's unsaved work: editorRecover maps/<level>.map" );
	cmdSystem->AddCommand( "editorScriptStep", EditorScriptStep_f, CMD_FL_SYSTEM, "lets a stopped script go: run, into, over or out" );
	cmdSystem->AddCommand( "editorScriptWatch", EditorScriptWatch_f, CMD_FL_SYSTEM, "prints a name's value as the stopped script sees it" );
	cmdSystem->AddCommand( "editorScriptGameError", EditorScriptGameError_f, CMD_FL_SYSTEM, "as if the game had stopped on this error (for tests)" );
	cmdSystem->AddCommand( "editorScriptCheck", EditorScriptCheck_f, CMD_FL_SYSTEM, "checks the level's script with the game's compiler" );
	cmdSystem->AddCommand( "editorScriptText", EditorScriptText_f, CMD_FL_SYSTEM, "prints the Script panel's text, line by line" );
	cmdSystem->AddCommand( "editorScriptFunctions", EditorScriptFunctions_f, CMD_FL_SYSTEM, "lists the level script's functions" );
	cmdSystem->AddCommand( "editorScriptNewFunction", EditorScriptNewFunction_f, CMD_FL_SYSTEM, "adds a function to the level's script: editorScriptNewFunction <name>" );
	cmdSystem->AddCommand( "editorScriptEvents", EditorScriptEvents_f, CMD_FL_SYSTEM, "lists the game's script events: editorScriptEvents [start of a name]" );
	cmdSystem->AddCommand( "editorLink", EditorLink_f, CMD_FL_SYSTEM, "links one thing to another as the Links card's Link to... does: editorLink <from name> <to name>" );
	cmdSystem->AddCommand( "editorPlace", EditorPlace_f, CMD_FL_SYSTEM, "adds a thing: editorPlace <classname> <x> <y> <z> [key value]..." );
	cmdSystem->AddCommand( "editorScreenShows", EditorScreenShows_f, CMD_FL_SYSTEM, "what the selected screen shows: editorScreenShows <camera's name> | new | gui" );
	cmdSystem->AddCommand( "editorSetKey", EditorSetKey_f, CMD_FL_SYSTEM, "changes a setting of the selected thing" );
	cmdSystem->AddCommand( "editorLiveChanges", EditorLiveChanges_f, CMD_FL_SYSTEM, "lists what the changes made while paused did to the running game (show: open the list over the view)" );
	cmdSystem->AddCommand( "editorWhenPlaying", EditorWhenPlaying_f, CMD_FL_SYSTEM, "runs a command once the game is up and the player is in" );
}

void DrawWorld()
{
	view.Draw( document );
}

/*
-------------------------------------------------------------------------------
	Find anything: what there is to find (EditorFind.h)
-------------------------------------------------------------------------------
*/

static Find::item_t& FindAdd( idList<Find::item_t>& out, const char* kind, const char* icon, const char* label, const char* words, int weight, void ( *run )( const char* arg ), const char* arg = "" )
{
	Find::item_t& item = out.Alloc();
	item.kind = kind;
	item.icon = icon;
	item.label = label;
	item.words = words;
	item.weight = weight;
	item.run = run;
	item.arg = arg;
	return item;
}

// a panel's window, shown and brought to the front of its tabs
static void ShowPanel( const char* window, bool& shown )
{
	shown = true;
	ImGui::SetWindowFocus( window );
}

struct findCommand_t
{
	const char* 	kind;
	const char* 	icon;
	const char* 	label;
	const char* 	words;
	const char* 	key;
	const char* 	needs;		// "level", "selection", "brushes", "undo", "redo" or ""
	void			( *run )( const char* arg );
	bool			starter;
};

static const findCommand_t findCommands[] =
{
	{ "File", ICON_NEW, "New level", "map create start blank", "", "", []( const char* ) { openNewMapPopup = true; }, true },
	{ "File", ICON_SAVE, "Save", "keep write", "Ctrl+S", "level", []( const char* ) { SaveLevel(); }, false },
	{ "File", ICON_SAVE, "Save as", "copy rename level map", "", "level", []( const char* ) { openSaveAsPopup = true; }, false },
	{ "File", ICON_BUILD, "Build", "compile dmap bake make playable", "Ctrl+B", "level", []( const char* ) { BuildDocument(); }, false },
	{ "File", ICON_PLAY, "Play", "test run try start game", "F5", "level", []( const char* ) { PlayDocument(); }, true },
	{ "File", ICON_PLAY, "Play the whole game", "test first level start campaign order", "", "", []( const char* ) { PlayWholeGame(); }, false },
	{ "File", ICON_MAP_FILE, "Level order", "levels game campaign next sequence list", "", "", []( const char* ) { showContentBrowser = true; ImGui::SetWindowFocus( WINDOW_CONTENT_BROWSER ); }, false },
	{ "File", ICON_BOOK, "PDAs", "pda email message mail audio log video story note read objective", "", "", []( const char* ) { openPdaTab = true; showContentBrowser = true; }, false },
	{ "File", ICON_PROJECT, "New project", "game create mod start", "", "", []( const char* ) { openNewProjectPopup = true; }, false },
	{ "File", ICON_OPEN, "Open project", "game mod load switch", "", "", []( const char* ) { openProjectPopup = true; }, false },
	{ "File", ICON_OPEN, "Bring in a model", "import blender mesh glb gltf fbx obj", "", "level", []( const char* ) { modelImportRequest = true; }, false },
	{ "File", ICON_PLUS, "New material", "texture picture surface create import", "", "", []( const char* ) { RequestNewMaterial(); }, false },

	{ "Edit", ICON_UNDO, "Undo", "back mistake revert", "Ctrl+Z", "undo", []( const char* ) { document.Undo(); }, false },
	{ "Edit", ICON_REDO, "Redo", "again forward", "Ctrl+Y", "redo", []( const char* ) { document.Redo(); }, false },
	{ "Edit", ICON_DUPLICATE, "Duplicate", "copy clone paste repeat", "Ctrl+D", "selection", []( const char* ) { document.DuplicateSelection( idVec3( GridSize() * 4.0f, GridSize() * 4.0f, 0.0f ) ); }, false },
	{ "Edit", ICON_DELETE, "Delete", "remove erase", "Del", "selection", []( const char* ) { document.DeleteSelection(); }, false },
	{ "Edit", ICON_SELECT, "Select none", "deselect clear unselect", "Esc", "selection", []( const char* ) { document.selection.Clear(); }, false },
	{ "Edit", ICON_TURN_LEFT, "Turn left 90", "rotate spin degrees", ",", "selection", []( const char* ) { TurnSelection( 90.0f ); }, false },
	{ "Edit", ICON_TURN_RIGHT, "Turn right 90", "rotate spin degrees", ".", "selection", []( const char* ) { TurnSelection( -90.0f ); }, false },
	{ "Edit", ICON_CARVE, "Carve", "subtract hole cut csg brush", "", "brushes", []( const char* ) { document.SubtractSelection(); }, false },
	{ "Edit", ICON_LAYERS_AREAS, "Make a portal", "visportal doorway area performance optimise vis", "", "brushes", []( const char* ) { MakePortal(); }, false },
	{ "Edit", ICON_CARDS, "Add rules to the selected thing", "when do logic cards trigger event behaviour happen", "", "thing", []( const char* ) { ShowRules(); }, false },

	{ "View", ICON_FOCUS, "Frame the selection", "focus zoom look at camera find", "F", "selection", []( const char* ) { FocusSelection(); }, false },
	{ "View", ICON_TOP_VIEW, "Top view", "plan 2d map orthographic above", "T", "level", []( const char* ) { TogglePlanView(); }, false },
	{ "View", ICON_WIREFRAME, "Brush outlines", "wireframe lines edges", "", "", []( const char* ) { view.wireframe = !view.wireframe; }, false },
	{ "View", ICON_DETACH, "Every link", "target bind connection arrows lines", "", "", []( const char* ) { view.showLinks = !view.showLinks; }, false },
	{ "View", ICON_EYE, "Tool surfaces", "caulk clip portal nodraw invisible hide show", "", "", []( const char* ) { editor_toolSurfaces.SetBool( !editor_toolSurfaces.GetBool() ); }, false },
	{ "View", ICON_EYE, "Trigger zones", "hide show area volume", "", "", []( const char* ) { editor_triggerSurfaces.SetBool( !editor_triggerSurfaces.GetBool() ); }, false },
	{ "View", ICON_GRID, "Floor grid", "hide show lines", "", "", []( const char* ) { view.showGrid = !view.showGrid; }, false },
	{ "View", ICON_BUILD, "Tools as a panel", "dock toolbar build bar move", "", "", []( const char* ) { editor_toolsPanel.SetBool( !editor_toolsPanel.GetBool() ); }, false },
	{ "View", ICON_FIT, "Reset layout", "panels windows lost missing default workspace", "", "", []( const char* ) { showOutliner = showInspector = showContentBrowser = showProblems = true; requestLayoutReset = true; }, false },

	{ "Setting", ICON_SETTINGS, "Level settings", "worldspawn fill light brightness music gravity sky name ambient dark", "", "level", []( const char* ) { document.selection.Set( Selection( 0 ) ); ShowPanel( WINDOW_INSPECTOR, showInspector ); }, true },
	{ "Setting", ICON_SNAP, "Snap to grid", "align on off", "", "", []( const char* ) { editor_snap.SetBool( !editor_snap.GetBool() ); Status( editor_snap.GetBool() ? "Snapping to the grid." : "Not snapping to the grid." ); }, false },
	{ "Setting", ICON_LOCK, "Texture lock", "keep pictures stay move", "", "", []( const char* ) { document.textureLock = !document.textureLock; Status( document.textureLock ? "Textures stay put on surfaces that move." : "Textures slide when surfaces move." ); }, false },
	{ "Setting", ICON_PLAYER, "Play from the player start", "begin spawn where", "", "", []( const char* ) { editor_playFrom.SetInteger( 0 ); Status( "Play starts at the player start." ); }, false },
	{ "Setting", ICON_EYE, "Play from here", "camera begin spawn where", "", "", []( const char* ) { editor_playFrom.SetInteger( 1 ); Status( "Play starts where the camera is." ); }, false },

	{ "Panel", ICON_OUTLINER, "Outliner", "list tree hierarchy things entities", "", "", []( const char* ) { ShowPanel( WINDOW_OUTLINER, showOutliner ); }, false },
	{ "Panel", ICON_INSPECTOR, "Inspector", "properties details keys values settings", "", "", []( const char* ) { ShowPanel( WINDOW_INSPECTOR, showInspector ); }, false },
	{ "Panel", ICON_CONTENT, "Content", "assets browser files levels library", "", "", []( const char* ) { ShowPanel( WINDOW_CONTENT_BROWSER, showContentBrowser ); }, false },
	{ "Panel", ICON_PROBLEMS, "Problems", "errors warnings leak check wrong broken", "", "", []( const char* ) { ShowPanel( WINDOW_PROBLEMS, showProblems ); }, true },
	{ "Panel", ICON_MODE_LOGIC, "Play log", "events history debug happened", "", "", []( const char* ) { ShowPanel( WINDOW_PLAY_LOG, showPlayLog ); }, false },
	{ "Panel", ICON_SPARKLES, "Performance", "fps slow speed frame profiler lag", "", "", []( const char* ) { ShowPanel( WINDOW_PERFORMANCE, showPerformance ); }, false },
	{ "Panel", ICON_MODE_LOGIC, "Graph", "nodes visual scripting blueprint", "", "", []( const char* ) { ShowPanel( WINDOW_GRAPH, showGraph ); }, false },
	{ "Panel", ICON_ADVANCED, "Script", "code program debugger breakpoint", "", "", []( const char* ) { ShowPanel( WINDOW_SCRIPT, showScriptPanel ); }, false },
	{ "Panel", ICON_GRID, "GUI", "hud menu screen interface ui button health bar", "", "", []( const char* ) { ShowGuiPanel(); }, false },
	{ "Panel", ICON_EYE, "Cutscene", "camera film movie cinematic timeline sequencer record", "", "", []( const char* ) { ShowPanel( WINDOW_CUTSCENE, showCutscene ); }, false },
	{ "Panel", ICON_PLAY, "Animation", "walk move character skeleton frame event footstep", "", "", []( const char* ) { ShowPanel( WINDOW_ANIMATION, showAnimation ); }, false },
	{ "Panel", ICON_MATERIAL, "Material", "texture shiny rough colour surface look", "", "", []( const char* ) { ShowPanel( WINDOW_MATERIAL, showMaterialPanel ); }, false },
	{ "Panel", ICON_PLAY, "Your games", "doom 3 quake prey steam gog bfg mod library", "", "", []( const char* ) { OpenGames(); }, false },

	{ "Help", ICON_HELP, "Help", "manual guide documentation how", "F1", "", []( const char* ) { Help::Open( NULL ); }, false },
	{ "Help", ICON_SPARKLES, "Welcome", "start intro first", "", "", []( const char* ) { showWelcome = true; }, false },
	{ "Help", ICON_KEYBOARD, "About Daedalus and controls", "version keys shortcuts keyboard credits licence", "", "", []( const char* ) { showAbout = true; }, false },
};

static void EditorPanel_f( const idCmdArgs& args )
{
	const idStr name = args.Args( 1, -1 );
	for( int i = 0; i < ( int )( sizeof( findCommands ) / sizeof( findCommands[0] ) ); i++ )
	{
		if( idStr::Icmp( findCommands[i].kind, "Panel" ) == 0 && name.Icmp( findCommands[i].label ) == 0 )
		{
			findCommands[i].run( "" );
			return;
		}
	}
	common->Printf( "no panel called %s\n", name.c_str() );
}

// why it can't be done now, or NULL
static const char* FindCant( const char* needs )
{
	if( needs[0] == '\0' )
	{
		return NULL;
	}
	if( !document.IsOpen() )
	{
		return "Open a level first.";
	}
	const idStr need = needs;
	if( need == "selection" && document.selection.IsEmpty() )
	{
		return "Select something first.";
	}
	if( need == "thing" && ( document.SelectedEntity() == NULL || document.selection.Primary().entity <= 0 ) )
	{
		return "Select a thing first, such as a button or a trigger.";
	}
	if( need == "brushes" )
	{
		idList<Selection> brushes;
		document.SelectedBrushes( brushes );
		return brushes.Num() > 0 ? NULL : "Select a brush first.";
	}
	if( need == "undo" && !document.CanUndo() )
	{
		return "There's nothing to undo.";
	}
	if( need == "redo" && !document.CanRedo() )
	{
		return "There's nothing to redo.";
	}
	return NULL;
}

// a kind of thing made of brushes takes the selected ones; any other goes in the middle of the view
static void FindPlaceThing( const char* name )
{
	const idDeclEntityDef* def = static_cast<const idDeclEntityDef*>( declManager->FindType( DECL_ENTITYDEF, name, false ) );
	if( def == NULL )
	{
		return;
	}
	if( !IsBrushThing( def ) )
	{
		PlaceThing( name );
		Status( va( "Added: %s.", ThingLabel( def ) ) );
	}
	else if( document.GroupSelection( name ) >= 0 )
	{
		Status( va( "Made the selected brushes: %s.", ThingLabel( def ) ) );
	}
}

static void FindAddThing( idList<Find::item_t>& out, const idDeclEntityDef* def, const char* cant )
{
	// the ones a newcomer sees on the build bar first, then the game's hundreds
	const bool featured = def->dict.GetString( "editor_label" )[0] != '\0' || IsFeaturedBrushThing( def );
	Find::item_t& item = FindAdd( out, "Add", ThingIcon( def ), ThingLabel( def ), "place ", featured ? 90 : 20, FindPlaceThing, def->GetName() );
	item.words += def->GetName();
	item.text = def->dict.GetString( "editor_usage" );
	item.cant = cant;
}

static void CollectFind( idList<Find::item_t>& out )
{
	for( int i = 0; i < ( int )( sizeof( findCommands ) / sizeof( findCommands[0] ) ); i++ )
	{
		const findCommand_t& c = findCommands[i];
		Find::item_t& item = FindAdd( out, c.kind, c.icon, c.label, c.words, 60, c.run );
		item.key = c.key;
		item.starter = c.starter;
		item.cant = FindCant( c.needs );
	}

	// tools and shapes glow on the build bar when they're picked here, so next time you know where they are
	static const char* const toolWords[GIZMO_COUNT] = { "translate drag slide position", "rotate spin angle", "scale stretch size bigger smaller", "clip split slice half", "vertex edit points shape", "brush create wall floor", "texture material surface" };
	const char* const noLevel = document.IsOpen() ? NULL : "Open a level first.";
	for( int i = 0; i < NUM_TOOLS; i++ )
	{
		Find::item_t& item = FindAdd( out, "Tool", toolInfo[i].icon, toolInfo[i].label, toolWords[ toolInfo[i].mode ], 70, []( const char* arg )
		{
			const toolInfo_t& tool = toolInfo[ atoi( arg ) ];
			if( tool.mode != GIZMO_PAINT )
			{
				ShowMeFor( va( "build/%s", tool.label ), 2.0f );
			}
			SetTool( tool.mode );
			Status( tool.tip );
		}, va( "%d", i ) );
		item.text = toolInfo[i].tip;
		item.key = toolInfo[i].key;
		item.cant = noLevel;
		item.starter = toolInfo[i].mode == GIZMO_BRUSH;
	}
	for( int i = 0; i < SHAPE_COUNT; i++ )
	{
		Find::item_t& item = FindAdd( out, "Shape", ShapeIsCurve( i ) ? ICON_PATCH : ICON_SHAPE_BOX, ShapeName( ( shapeType_t )i ), ShapeIsCurve( i ) ? "draw make add curve patch round smooth bend" : "draw make add brush wall", 65, []( const char* arg )
		{
			const int shape = atoi( arg );
			ShowMeFor( ShapeIsCurve( shape ) ? "build/curve" : va( "build/%s", ShapeName( ( shapeType_t )shape ) ), 2.0f );
			drawShape = shape;
			SetTool( GIZMO_BRUSH );
			Status( va( "Drag in the view to draw: %s.", ShapeName( ( shapeType_t )shape ) ) );
		}, va( "%d", i ) );
		item.text = ShapeHelp( ( shapeType_t )i );
		item.cant = noLevel;
	}
	for( int i = 0; i < ( int )( sizeof( lightPresets ) / sizeof( lightPresets[0] ) ); i++ )
	{
		Find::item_t& item = FindAdd( out, "Add", ICON_LIGHT, va( "%s light", lightPresets[i].label ), "add make lamp bright", 55, []( const char* arg )
		{
			ShowMeFor( va( "light/%s", lightPresets[ atoi( arg ) ].label ), 2.0f );
			PlaceLight( lightPresets[ atoi( arg ) ], PlacementPoint() );
		}, va( "%d", i ) );
		item.text = lightPresets[i].tip;
		item.cant = noLevel;
	}

	// settings with a few values
	static const char* const gridSizes[] = { "1", "2", "4", "8", "16", "32", "64", "128", "256" };
	for( int i = 0; i < 9; i++ )
	{
		FindAdd( out, "Setting", ICON_GRID, va( "Grid size %s", gridSizes[i] ), "snap units spacing", 10, []( const char* arg )
		{
			editor_gridSize.SetInteger( atoi( arg ) );
			Status( va( "The grid is %s.", arg ) );
		}, gridSizes[i] );
	}
	for( int i = 0; i < 3; i++ )
	{
		FindAdd( out, "Setting", ICON_LAYERS_AREAS, va( "Show %s", UI::DepthName( i ) ), "depth more less advanced simple beginner everything", 20, []( const char* arg )
		{
			cmdSystem->BufferCommandText( CMD_EXEC_NOW, va( "editorDepth %s\n", arg ) );
		}, UI::DepthName( i ) );
	}

	// what's in the level: goes to it
	const idMapFile* map = document.Map();
	for( int i = 1; map != NULL && i < map->GetNumEntities(); i++ )
	{
		const idDict& keys = map->GetEntity( i )->epairs;
		const char* classname = keys.GetString( "classname" );
		const idDeclEntityDef* def = static_cast<const idDeclEntityDef*>( declManager->FindType( DECL_ENTITYDEF, classname, false ) );
		Find::item_t& item = FindAdd( out, "In this level", def != NULL ? ThingIcon( def ) : ICON_ENTITY, keys.GetString( "name", classname ), def != NULL ? ThingLabel( def ) : "", 40, []( const char* arg )
		{
			const idMapFile* level = document.Map();
			for( int e = 1; level != NULL && e < level->GetNumEntities(); e++ )
			{
				if( idStr::Icmp( level->GetEntity( e )->epairs.GetString( "name" ), arg ) == 0 )
				{
					document.selection.Set( Selection( e ) );
					FocusSelection();
					Status( va( "Selected %s.", arg ) );
					return;
				}
			}
		}, keys.GetString( "name" ) );
		item.words += va( " %s", classname );
	}

	// kinds of things to add
	idList<Selection> brushes;
	document.SelectedBrushes( brushes );
	bool levelBrushes = brushes.Num() > 0;
	for( int i = 0; i < document.selection.Num(); i++ )
	{
		levelBrushes &= document.selection[i].entity == 0;
	}
	const idList<ThingGroup>& groups = ThingGroups();
	for( int g = 0; g < groups.Num(); g++ )
	{
		for( int j = 0; j < groups[g].defs.Num(); j++ )
		{
			const idDeclEntityDef* def = static_cast<const idDeclEntityDef*>( declManager->DeclByIndex( DECL_ENTITYDEF, groups[g].defs[j], false ) );
			if( def == NULL )
			{
				continue;
			}
			FindAddThing( out, def, noLevel );
		}
	}
	// those made from brushes: doors, triggers, movers
	const int defs = declManager->GetNumDecls( DECL_ENTITYDEF );
	for( int i = 0; i < defs; i++ )
	{
		const idDeclEntityDef* def = static_cast<const idDeclEntityDef*>( declManager->DeclByIndex( DECL_ENTITYDEF, i, true ) );
		if( def != NULL && IsBrushThing( def ) )
		{
			FindAddThing( out, def, noLevel != NULL ? noLevel : levelBrushes ? NULL : "Draw a brush in its shape and select it first: this is made from brushes." );
		}
	}

	// the project's own
	if( mapListDirty )
	{
		RefreshMapList();
	}
	for( int i = 0; i < mapList.Num(); i++ )
	{
		FindAdd( out, "Level", ICON_MAP_FILE, mapList[i], "open map", 35, OpenMap, mapList[i] );
	}
	for( int i = 0; i < pieceNames.Num(); i++ )
	{
		FindAdd( out, "Piece", ICON_MODE_KITS, pieceNames[i], "add place prefab kit", 35, []( const char* arg )
		{
			PlacePiece( arg, PlacementPoint() );
		}, pieceNames[i] ).cant = noLevel;
	}
	const idList<Import::model_t>& models = Import::Models();
	for( int i = 0; i < models.Num(); i++ )
	{
		FindAdd( out, "Model", ICON_SHAPE_BOX, models[i].name, "add place mesh", 35, []( const char* arg )
		{
			PlaceModel( arg, PlacementPoint() );
		}, models[i].name ).cant = noLevel;
	}
	const idList<Sounds::sound_t>& sounds = Sounds::List();
	for( int i = 0; i < sounds.Num(); i++ )
	{
		FindAdd( out, "Sound", ICON_PLAY, sounds[i].name, "add place speaker audio noise", 35, []( const char* arg )
		{
			PlaceSound( arg, PlacementPoint() );
		}, sounds[i].name ).cant = noLevel;
	}
	const int count = declManager->GetNumDecls( DECL_MATERIAL );
	for( int i = 0; i < count; i++ )
	{
		const idDecl* decl = declManager->DeclByIndex( DECL_MATERIAL, i, false );
		if( decl != NULL && MaterialListed( decl->GetName() ) )
		{
			FindAdd( out, "Material", ICON_MATERIAL, decl->GetName(), "", 0, []( const char* arg )
			{
				currentMaterial = arg;
				SetMode( MODE_PAINT );
				Status( va( "Painting with %s.", ShortMaterialName( arg ).c_str() ) );
			}, decl->GetName() ).cant = noLevel;
		}
	}

	idList<Help::entry_t> pages;
	Help::List( pages );
	for( int i = 0; i < pages.Num(); i++ )
	{
		Find::item_t& item = FindAdd( out, pages[i].lesson ? "Lesson" : "Help", pages[i].lesson ? ICON_LESSONS : ICON_BOOK, pages[i].title, pages[i].lesson ? "learn tutorial" : "", 30, Help::Open, pages[i].id );
		item.text = pages[i].plain;
	}
}

void DrawMainMenuBar()
{
	if( !IsEditorMode() )
	{
		return;
	}

	RegisterCommands();

	const bool playing = IsPlaying();
	const bool paused = playing && playPaused;

	ImGui::PushStyleVar( ImGuiStyleVar_FramePadding, ImVec2( 10.0f * UI::Scale(), 8.0f * UI::Scale() ) );
	const bool barOpen = ImGui::BeginMainMenuBar();
	ImGui::PopStyleVar();
	if( !barOpen )
	{
		return;
	}

	// wordmark: the labyrinth and the name
	{
		// leave room for the emblem, write the name, then centre the emblem on the name
		const float size = ImGui::GetFontSize() * 0.9f;
		const float space = 6.0f * UI::Scale();
		ImGui::SetCursorPosX( ImGui::GetCursorPosX() + size + space );
		ImGui::PushFont( UI::Font( UI::FONT_BOLD ) );
		ImGui::TextUnformatted( "Daedalus" );
		ImGui::PopFont();
		const ImVec2 lo = ImGui::GetItemRectMin(), hi = ImGui::GetItemRectMax();
		UI::EmblemAt( ImGui::GetWindowDrawList(), ImVec2( lo.x - space - size, ( lo.y + hi.y - size ) * 0.5f ), size );
	}
	ImGui::SameLine( 0.0f, 16.0f * UI::Scale() );

	if( ImGui::BeginMenu( "File", !playing ) )
	{
		if( ImGui::MenuItem( ICON_NEW "  New Map..." ) )
		{
			openNewMapPopup = true;
		}
		if( ImGui::BeginMenu( ICON_OPEN "  Open Map" ) )
		{
			if( mapListDirty )
			{
				RefreshMapList();
			}
			for( int i = 0; i < mapList.Num(); i++ )
			{
				if( ImGui::MenuItem( mapList[i].c_str() ) )
				{
					OpenMap( mapList[i].c_str() );
				}
			}
			ImGui::EndMenu();
		}
		if( ImGui::MenuItem( ICON_SAVE "  Save", "Ctrl+S", false, document.IsOpen() ) )
		{
			SaveLevel();
		}
		if( ImGui::MenuItem( ICON_BUILD "  Build", "Ctrl+B", false, document.IsOpen() ) )
		{
			BuildDocument();
		}
		if( ImGui::MenuItem( "      Save As...", NULL, false, document.IsOpen() ) )
		{
			openSaveAsPopup = true;
		}
		if( GameLibrary::ProjectGame( cvarSystem->GetCVarString( "fs_game" ) ) != GAME_KIND_COUNT &&
				ImGui::MenuItem( "      Share this mod..." ) )
		{
			if( document.IsDirty() )
			{
				document.Save();
			}
			idStr zipPath, report;
			const bool shared = GameLibrary::ShareMod( zipPath, report );
			Status( report );
			common->Printf( "Editor: %s\n", report.c_str() );
			if( shared )
			{
				idStr folder = zipPath;
				folder.StripFilename();
				Import::ShowFolder( folder );
			}
		}
		ImGui::Separator();
		if( ImGui::MenuItem( ICON_PROJECT "  New Project..." ) )
		{
			openNewProjectPopup = true;
		}
		if( ImGui::MenuItem( ICON_OPEN "  Open Project..." ) )
		{
			openProjectPopup = true;
		}
		ImGui::Separator();
		if( ImGui::MenuItem( "Quit" ) )
		{
			if( document.IsDirty() )
			{
				document.Save();
			}
			cmdSystem->BufferCommandText( CMD_EXEC_APPEND, "quit\n" );
		}
		ImGui::EndMenu();
	}

	if( ImGui::BeginMenu( "Edit", !playing || paused ) )
	{
		if( ImGui::MenuItem( va( ICON_UNDO "  Undo %s", document.UndoLabel() ), "Ctrl+Z", false, document.CanUndo() ) )
		{
			document.Undo();
		}
		if( ImGui::MenuItem( va( ICON_REDO "  Redo %s", document.RedoLabel() ), "Ctrl+Y", false, document.CanRedo() ) )
		{
			document.Redo();
		}
		ImGui::Separator();
		const bool canEdit = document.CanTransformSelection();
		if( ImGui::MenuItem( ICON_DUPLICATE "  Duplicate", "Ctrl+D", false, canEdit ) )
		{
			document.DuplicateSelection( idVec3( GridSize() * 4.0f, GridSize() * 4.0f, 0.0f ) );
		}
		if( ImGui::MenuItem( ICON_DELETE "  Delete", "Del", false, canEdit ) )
		{
			document.DeleteSelection();
		}
		if( ImGui::MenuItem( ICON_FOCUS "  Frame selection", "F", false, document.SelectionIsValid() ) )
		{
			FocusSelection();
		}
		if( ImGui::MenuItem( "      Select none", "Esc", false, !document.selection.IsEmpty() ) )
		{
			document.selection.Clear();
		}
		ImGui::Separator();
		for( int t = 0; t < NUM_TOOLS; t++ )
		{
			if( ImGui::MenuItem( va( "%s  %s", toolInfo[t].icon, toolInfo[t].label ), toolInfo[t].key, gizmoMode == toolInfo[t].mode ) )
			{
				SetTool( toolInfo[t].mode );
			}
		}
		if( ImGui::BeginMenu( "      Tool wheel" ) )
		{
			Hint( "Hold Space over the view for a ring of tools around the mouse; let go over one to pick it." );
			ImGui::EndMenu();
		}
		ImGui::Separator();
		if( ImGui::MenuItem( ICON_TURN_LEFT "  Turn left 90", ",", false, document.CanTransformSelection() ) )
		{
			TurnSelection( 90.0f );
		}
		if( ImGui::MenuItem( ICON_TURN_RIGHT "  Turn right 90", ".", false, document.CanTransformSelection() ) )
		{
			TurnSelection( -90.0f );
		}
		{
			idList<Selection> brushes;
			document.SelectedBrushes( brushes );
			if( ImGui::MenuItem( ICON_CARVE "  Carve selected brushes", NULL, false, brushes.Num() > 0 ) )
			{
				document.SubtractSelection();
			}
		}
		ImGui::MenuItem( ICON_LOCK "  Texture lock", NULL, &document.textureLock );
		ImGui::Separator();
		if( ImGui::MenuItem( ICON_SEARCH "  Find anything...", "Ctrl+K" ) )
		{
			Find::Open();
		}
		bool snap = editor_snap.GetBool();
		if( ImGui::MenuItem( ICON_SNAP "  Snap to grid", NULL, &snap ) )
		{
			editor_snap.SetBool( snap );
		}
		if( ImGui::BeginMenu( ICON_GRID "  Grid size" ) )
		{
			const int sizes[] = { 1, 2, 4, 8, 16, 32, 64, 128, 256 };
			for( int i = 0; i < 9; i++ )
			{
				if( ImGui::MenuItem( va( "%d", sizes[i] ), NULL, editor_gridSize.GetInteger() == sizes[i] ) )
				{
					editor_gridSize.SetInteger( sizes[i] );
				}
			}
			ImGui::EndMenu();
		}
		ImGui::EndMenu();
	}

	if( ImGui::BeginMenu( "View", !playing || paused ) )
	{
		ImGui::MenuItem( WINDOW_OUTLINER, NULL, &showOutliner );
		ImGui::MenuItem( WINDOW_INSPECTOR, NULL, &showInspector );
		ImGui::MenuItem( Help::WINDOW_HELP, "F1", &Help::Visible() );
		ImGui::MenuItem( WINDOW_CONTENT_BROWSER, NULL, &showContentBrowser );
		ImGui::MenuItem( WINDOW_PROBLEMS, NULL, &showProblems );
		ImGui::MenuItem( WINDOW_PLAY_LOG, NULL, &showPlayLog );
		ImGui::MenuItem( WINDOW_PERFORMANCE, NULL, &showPerformance );
		ImGui::MenuItem( WINDOW_GRAPH, NULL, &showGraph );
		ImGui::MenuItem( WINDOW_SCRIPT, NULL, &showScriptPanel );
		ImGui::MenuItem( WINDOW_GUI, NULL, &showGuiPanel );
		ImGui::MenuItem( WINDOW_CUTSCENE, NULL, &showCutscene );
		ImGui::MenuItem( WINDOW_ANIMATION, NULL, &showAnimation );
		ImGui::MenuItem( WINDOW_MATERIAL, NULL, &showMaterialPanel );
		ImGui::MenuItem( WINDOW_GAMES, NULL, &showGames );
		{
			bool toolsPanel = editor_toolsPanel.GetBool();
			if( ImGui::MenuItem( ICON_BUILD "  Tools as a panel", NULL, &toolsPanel ) )
			{
				editor_toolsPanel.SetBool( toolsPanel );
			}
		}
		ImGui::Separator();
		ImGui::MenuItem( ICON_WIREFRAME "  Brush outlines", NULL, &view.wireframe );
		ImGui::MenuItem( ICON_DETACH "  Every link (target, bind)", NULL, &view.showLinks );
		{
			bool tools = editor_toolSurfaces.GetBool();
			if( ImGui::MenuItem( ICON_EYE "  Tool surfaces (caulk, clip, portals)", NULL, &tools ) )
			{
				editor_toolSurfaces.SetBool( tools );
			}
			bool triggers = editor_triggerSurfaces.GetBool();
			if( ImGui::MenuItem( ICON_EYE "  Trigger zones", NULL, &triggers ) )
			{
				editor_triggerSurfaces.SetBool( triggers );
			}
		}
		ImGui::MenuItem( ICON_GRID "  Floor grid", NULL, &view.showGrid );
		if( ImGui::MenuItem( ICON_TOP_VIEW "  Top view", "T", planView ) )
		{
			TogglePlanView();
		}
		ImGui::Separator();
		if( ImGui::BeginMenu( "      Text size" ) )
		{
			DrawTextSizes();
			ImGui::EndMenu();
		}
		if( ImGui::MenuItem( "      Reset layout" ) )
		{
			showOutliner = showInspector = showContentBrowser = showProblems = true;
			requestLayoutReset = true;
		}
		ImGui::EndMenu();
	}

	if( ImGui::BeginMenu( "Help" ) )
	{
		if( ImGui::MenuItem( ICON_HELP "  Help", "F1" ) )
		{
			Help::Open( NULL );
		}
		if( ImGui::MenuItem( ICON_HELP "  What's this?", "Shift+F1" ) )
		{
			Help::OpenAboutNow();
		}
		UI::Tip( "The page about what's selected, or the tool in your hand" );
		if( ImGui::MenuItem( ICON_SEARCH "  How do I...?" ) )
		{
			Help::Open( "basics/how-do-i" );
		}
		if( ImGui::MenuItem( ICON_PROBLEMS "  When something goes wrong" ) )
		{
			Help::Open( "basics/when-it-goes-wrong" );
		}
		if( ImGui::MenuItem( ICON_LESSONS "  Lessons" ) )
		{
			Help::Open( "lessons/getting-started" );
		}
		if( ImGui::MenuItem( ICON_SPARKLES "  Welcome" ) )
		{
			showWelcome = true;
		}
		if( ImGui::MenuItem( ICON_KEYBOARD "  About Daedalus and controls" ) )
		{
			showAbout = true;
		}
		ImGui::EndMenu();
	}

	// how much the editor shows
	ImGui::SetCursorPos( ImVec2( ImGui::GetCursorPosX() + 14.0f * UI::Scale(), idMath::Rint( ( ImGui::GetWindowHeight() - ImGui::GetFrameHeight() ) * 0.5f ) ) );
	if( UI::DepthSwitch() )
	{
		Status( va( "Showing %s: %s", UI::DepthName( UI::Depth() ), UI::Depth() == 0 ? "just what you need to make things." : UI::Depth() == 1 ? "the settings behind things, folded." : "everything, open." ) );
		Help::Event( va( "depth.%d", UI::Depth() ) );
	}

	if( !playing || paused )
	{
		ImGui::SameLine( 0.0f, 8.0f * UI::Scale() );
		ImGui::SetCursorPosY( idMath::Rint( ( ImGui::GetWindowHeight() - ImGui::GetFrameHeight() ) * 0.5f ) );
		if( UI::IconButton( "find", ICON_SEARCH, "Find anything (Ctrl+K): a tool, a thing, a setting, how to do something" ) )
		{
			Find::Open();
		}
	}
	const float leftEnd = ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x;

	// Play / Stop sits in the middle of the bar, like other editors
	const float buttonWidth = 104.0f * UI::Scale();
	const float stopWidth = 80.0f * UI::Scale();
	const float pillHeightForGroup = ImGui::GetFontSize() + 10.0f * UI::Scale();
	const float groupWidth = paused ? buttonWidth + stopWidth + 6.0f * UI::Scale() : playing ? buttonWidth : buttonWidth + pillHeightForGroup + 2.0f * UI::Scale();
	ImGui::PushStyleVar( ImGuiStyleVar_FrameRounding, 20.0f * UI::Scale() );
	ImGui::PushStyleVar( ImGuiStyleVar_FramePadding, ImVec2( 10.0f * UI::Scale(), 4.0f * UI::Scale() ) );
	const float barHeight = ImGui::GetWindowHeight();
	const float pillHeight = pillHeightForGroup;
	const float pillY = idMath::Rint( ( barHeight - pillHeight ) * 0.5f );

	// the build sits just left of Play: progress while it runs, a Build button otherwise.
	// Every control here is placed on the same centre line and drawn with its icon centred on
	// the icon's own shape, so circles and pills line up.
	const bool building = BuildRunning();
	const bool showBuildButton = !building && ( !playing || paused );
	const float buildBarWidth = 210.0f * UI::Scale();
	const float gapSmall = 4.0f * UI::Scale();
	const float buildWidth = building ? buildBarWidth + gapSmall + pillHeight : showBuildButton ? pillHeight : 0.0f;
	// with large text on a small screen the middle is taken: then it comes after what's on the left
	const float playX = Max( ( ImGui::GetWindowWidth() - groupWidth ) * 0.5f, leftEnd + 16.0f * UI::Scale() + ( buildWidth > 0.0f ? buildWidth : 0.0f ) );
	if( buildWidth > 0.0f )
	{
		const float buildX = playX - buildWidth - 8.0f * UI::Scale();
		ImGui::SetCursorPos( ImVec2( buildX, pillY ) );
		if( building )
		{
			const float progress = BuildProgress();
			ImGui::PushStyleColor( ImGuiCol_PlotHistogram, UI::Accent() );
			ImGui::PushStyleVar( ImGuiStyleVar_FramePadding, ImVec2( 10.0f * UI::Scale(), 0.0f ) );
			ImGui::ProgressBar( progress, ImVec2( buildBarWidth, pillHeight ), va( ICON_BUILD "  %s  %d%%", buildStage.c_str(), ( int )( progress * 100.0f ) ) );
			ImGui::PopStyleVar();
			ImGui::PopStyleColor();
			UI::Tip( buildThen == BUILD_THEN_PLAY ? "Building the level. It plays as soon as it's built; you can keep editing meanwhile." :
					 buildThen == BUILD_THEN_RELOAD ? "Rebuilding the level with your brush changes. The game carries on, where you were, when it's done." :
					 "Building the level. You can keep editing meanwhile." );
			ImGui::SetCursorPos( ImVec2( buildX + buildBarWidth + gapSmall, pillY ) );
			if( UI::PillButton( "cancelbuild", ICON_CLOSE, NULL, UI::Bad(), 0.0f, pillHeight ) )
			{
				CancelBuild();
				Status( "Build cancelled" );
			}
			UI::Tip( "Stop building" );
		}
		else
		{
			if( UI::PillButton( "build", ICON_BUILD, NULL, ImGui::GetStyleColorVec4( ImGuiCol_Button ), 0.0f, pillHeight, document.IsOpen(), false ) )
			{
				BuildDocument();
			}
			UI::Tip( "Build the level (Ctrl+B): turn it into what the game loads. Play does this for you when it's needed; it runs in the background, so you can keep editing." );
		}
	}

	ImGui::SetCursorPos( ImVec2( playX, pillY ) );
	if( paused )
	{
		const bool rebuilding = building && buildThen == BUILD_THEN_RELOAD;
		if( UI::PillButton( "resume", ( rebuilding || liveGeometryChanged ) ? ICON_BUILD : ICON_PLAY, rebuilding ? "Building" : "Resume", UI::Good(), buttonWidth, pillHeight, !rebuilding ) )
		{
			ResumePlay();
		}
		UI::Tip( liveGeometryChanged ? "Rebuild and carry on (F5): some changes need the level rebuilt, so it's built first and then reloads around you." :
				 "Carry on playing from where you were, with your changes (F5)" );
		ImGui::SetCursorPos( ImVec2( playX + buttonWidth + 6.0f * UI::Scale(), pillY ) );
		if( UI::PillButton( "stop", ICON_STOP, "Stop", UI::Bad(), stopWidth, pillHeight ) )
		{
			Stop();
		}
		UI::Tip( "End this play session (F10)" );
	}
	else if( playing )
	{
		if( UI::PillButton( "pause", ICON_PAUSE, "Pause", UI::Warn(), buttonWidth, pillHeight ) )
		{
			PausePlay();
		}
		UI::Tip( "Pause and edit (Esc): changes go into the game. F10 stops." );
	}
	else
	{
		const bool fromCamera = editor_playFrom.GetInteger() == 1;
		if( UI::PillButton( "play", ICON_PLAY, fromCamera ? "Play here" : "Play", UI::Good(), buttonWidth, pillHeight, document.IsOpen() ) )
		{
			PlayDocument();
		}
		UI::Tip( fromCamera ? "Save and play, starting where the camera is (F5). Shift+click starts at the player start. Esc pauses to edit." :
				 "Save and play from the player start (F5). Shift+click starts where the camera is. Esc pauses to edit." );
		ImGui::SetCursorPos( ImVec2( playX + buttonWidth + 2.0f * UI::Scale(), pillY ) );
		if( UI::PillButton( "playfrom", ICON_CHEVRON_DOWN, NULL, UI::Good(), 0.0f, pillHeight, document.IsOpen() ) )
		{
			ImGui::OpenPopup( "##playmenu" );
		}
		UI::Tip( "Where Play starts you" );
		if( ImGui::BeginPopup( "##playmenu" ) )
		{
			if( ImGui::MenuItem( ICON_PLAYER "  Play from the player start", NULL, !fromCamera ) )
			{
				editor_playFrom.SetInteger( 0 );
			}
			if( ImGui::MenuItem( ICON_EYE "  Play from here (the camera)", NULL, fromCamera ) )
			{
				editor_playFrom.SetInteger( 1 );
			}
			ImGui::Separator();
			Hint( "Shift+click Play to use the other one once." );
			ImGui::EndPopup();
		}
	}
	ImGui::PopStyleVar( 2 );

	// right side: status, the level and the project
	const char* game = cvarSystem->GetCVarString( "fs_game" );
	idStr level = document.IsOpen() ? va( ICON_MAP_FILE "  %s%s", document.Name(), document.IsDirty() ? "  \xe2\x80\xa2" : "" ) : "No level open";
	const gameKind_t modOf = GameLibrary::ProjectGame( game );
	idStr project = modOf != GAME_KIND_COUNT ? va( ICON_PROJECT "  %s mod", GameLibrary::Name( modOf ) ) :
						  ( game != NULL && game[0] != '\0' ) ? va( ICON_PROJECT "  %s", game ) : ICON_PROJECT "  Engine content";
	const bool showStatus = statusMessage.Length() > 0 && Sys_Milliseconds() - statusTime < 4000;
	const float gap = 24.0f * UI::Scale();
	float rightWidth = ImGui::CalcTextSize( level.c_str() ).x + gap + ImGui::CalcTextSize( project.c_str() ).x + 16.0f * UI::Scale();
	if( !playing )
	{
		rightWidth += ImGui::GetFrameHeight() * 2.0f + gap;
	}
	// what doesn't fit beside Play is left out: the project's name first, then the level's
	const float rightRoom = ImGui::GetWindowWidth() - ( playX + groupWidth ) - gap;
	if( rightWidth > rightRoom )
	{
		rightWidth -= ImGui::CalcTextSize( project.c_str() ).x + gap;
		project = "";
	}
	if( rightWidth > rightRoom )
	{
		rightWidth -= ImGui::CalcTextSize( level.c_str() ).x;
		level = document.IsDirty() ? ICON_MAP_FILE "  \xe2\x80\xa2" : ICON_MAP_FILE;
		rightWidth += ImGui::CalcTextSize( level.c_str() ).x;
	}

	// the status message gets what room is left between Play and the right side, shortened to fit
	idStr status;
	if( showStatus )
	{
		const float room = ImGui::GetWindowWidth() - rightWidth - ( playX + groupWidth ) - 2.0f * gap;
		status = statusMessage;
		if( ImGui::CalcTextSize( status.c_str() ).x > room )
		{
			while( status.Length() > 0 && ImGui::CalcTextSize( va( "%s...", status.c_str() ) ).x > room )
			{
				status.CapLength( status.Length() - 1 );
			}
			status = status.Length() > 8 ? va( "%s...", status.c_str() ) : "";
		}
		if( status.Length() > 0 )
		{
			rightWidth += ImGui::CalcTextSize( status.c_str() ).x + gap;
		}
	}
	ImGui::SetCursorPosX( ImGui::GetWindowWidth() - rightWidth );
	if( status.Length() > 0 )
	{
		ImGui::TextColored( UI::Accent(), "%s", status.c_str() );
		if( status != statusMessage )
		{
			UI::Tip( statusMessage.c_str() );
		}
		ImGui::SameLine( 0.0f, gap );
	}
	if( !playing )
	{
		if( UI::IconButton( "undo", ICON_UNDO, va( "Undo %s (Ctrl+Z)", document.UndoLabel() ), false, document.CanUndo() ) )
		{
			document.Undo();
		}
		ImGui::SameLine( 0.0f, 0.0f );
		if( UI::IconButton( "redo", ICON_REDO, va( "Redo %s (Ctrl+Y)", document.RedoLabel() ), false, document.CanRedo() ) )
		{
			document.Redo();
		}
		ImGui::SameLine( 0.0f, gap );
	}
	ImGui::TextUnformatted( level.c_str() );
	UI::Tip( va( "The open level: %s%s", document.IsOpen() ? document.Name() : "none", document.IsDirty() ? " (the dot means it has unsaved changes; Ctrl+S saves)" : "" ) );
	if( project.Length() > 0 )
	{
		ImGui::SameLine( 0.0f, gap );
		ImGui::TextDisabled( "%s", project.c_str() );
		UI::Tip( "The project. File > Open Project switches." );
	}

	ImGui::EndMainMenuBar();
}

void Draw( unsigned int mainDockSpaceId )
{
	if( !IsEditorMode() )
	{
		return;
	}

	RegisterCommands();
	BuildUpdate();
	Sys_FileDropped = FileDropped;
	if( !scriptErrorShown && !IsPlaying() && document.IsOpen() )
	{
		// the game stopped on a script error: its line, and the row in Problems
		scriptErrorShown = true;
		const Script::check_t& error = Script::LastCheck();
		OpenScriptPanel( error.file, error.line );
		showProblems = true;
		RefreshProblems( true );
	}
	ModelsUpdate();
	MaterialsUpdate();
	if( !view.IsLoading() )
	{
		RefreshProblems( false );
	}
	else if( problemsLevel.Icmp( document.Name() ) != 0 )
	{
		// the last level's are gone; this one's come when it's all in the view
		ClearProblems();
	}
	document.afterChange = PieceAfterChange;
	document.beforeSave = Cutscene::FinishPose;
	document.filesRestored = PieceFilesRestored;
	prefabFileWritten = PieceFileWritten;
	UI::openHelpPage = OpenHelpPage;
	Help::aboutNow = HelpAboutNow;
	UI::helpPageExists = Help::PageExists;
	Help::showMe = ShowMe;

	// reloading: wait for the old level to go before treating the game as the new one
	const bool inGame = session != NULL && session->GetState() == idSession::INGAME && game != NULL && game->IsInGame();
	if( playReloading && ( !inGame || Sys_Milliseconds() - playReloadTime > 60000 ) )
	{
		playReloading = false;
	}

	if( !IsPlaying() )
	{
		playPaused = false;
		liveSessionActive = false;
	}
	else if( playReloading )
	{
		// wait for the old level to go before treating the game as the new one
	}
	else if( !liveSessionActive && inGame )
	{
		// a new Play session: remember the level the game has
		liveSessionActive = true;
		LiveCaptureBase();
	}

	if( IsPlaying() && playPaused )
	{
		LiveSync();
	}

	// Performance: what the engine counted this frame, with where the player is while playing
	{
		idVec3 eye = vec3_origin;
		idAngles angles = ang_zero;
		const bool measuring = IsPlaying() && !playPaused && inGame && !playReloading && gameEdit->PlayerIsValid();
		if( measuring )
		{
			gameEdit->PlayerGetEyePosition( eye );
			gameEdit->PlayerGetViewAngles( angles );
		}
		Profiler::Sample( measuring, eye, angles );
	}

	// the play log: read while the game runs; the first pause with new lines brings it forward
	static bool wasPaused = false;
	if( IsPlaying() && inGame && !playReloading )
	{
		PlayLogPoll();
	}
	// the script debugger: a script stopped at a breakpoint or a step pauses Play at its line
	Autosave();
	Script::SetResume( ResumePlay );
	if( Script::DebugUpdate( IsPlaying() && inGame && !playReloading ) )
	{
		if( !playPaused )
		{
			PausePlay();
		}
		Status( va( "A script stopped at line %d of %s. Continue or step it in the Script panel.", Script::DebugLine(), Script::DebugFile() ) );
		OpenScriptPanel( Script::DebugFile(), Script::DebugLine() );
		Help::Event( "script.stopped" );
	}
	// a GUI event with a breakpoint: Play pauses just after it, and the GUI panel shows what it changed (3.9e3)
	Gui::SetDebugResume( ResumePlay );
	if( Gui::DebugUpdate( IsPlaying() && inGame && !playReloading ) )
	{
		if( !playPaused )
		{
			PausePlay();
		}
		Status( va( "The game stopped after %s. The GUI panel shows what it changed; Carry on there.", Gui::DebugStopText() ) );
		ShowGuiPanel();
	}
	if( IsPlaying() && playPaused && !wasPaused && playLogNew )
	{
		playLogNew = false;
		showPlayLog = true;
		focusPlayLog = true;
	}
	wasPaused = IsPlaying() && playPaused;

	if( IsPlaying() && !playPaused )
	{
		if( !playReloading )
		{
			playStarting = false;
		}

		// Play from here: move the player once the level is up
		if( playTeleportPending && !playReloading && inGame && gameEdit->PlayerIsValid() )
		{
			playTeleportPending = false;
			LiveLog( "moved the player to", playTeleportEye.ToString( 0 ) );
			if( !gameEdit->PlayerTeleport( playTeleportEye, playTeleportAngles ) )
			{
				Status( "The camera was inside something solid, so you start at the player start." );
			}
		}
		if( whenPlayingCommand.Length() > 0 && !playReloading && inGame && gameEdit->PlayerIsValid() && !playTeleportPending )
		{
			cmdSystem->BufferCommandText( CMD_EXEC_APPEND, va( "%s\n", whenPlayingCommand.c_str() ) );
			whenPlayingCommand.Clear();
		}
		DrawPlayLogFeed();
		// panels step aside while playing; the menu bar keeps Stop visible
		return;
	}
	if( !playStarting )
	{
		playTeleportPending = false;
	}

	if( !startupDone )
	{
		startupDone = true;
		if( editor_startMap.GetString()[0] != '\0' )
		{
			OpenMap( editor_startMap.GetString() );
		}
	}

	dockspaceId = mainDockSpaceId;
	static float panelScale = 0.0f;
	if( mainDockSpaceId != 0 && layoutBuilt && panelScale > 0.0f && panelScale != UI::Scale() )
	{
		ScalePanels( UI::Scale() / panelScale );
	}
	panelScale = UI::Scale();
	if( mainDockSpaceId != 0 && ( !layoutBuilt || requestLayoutReset ) )
	{
		ImGuiDockNode* node = ImGui::DockBuilderGetNode( mainDockSpaceId );
		if( requestLayoutReset || node == NULL || !node->IsSplitNode() )
		{
			BuildDefaultLayout( mainDockSpaceId );
		}
		layoutBuilt = true;
		requestLayoutReset = false;
	}

	HandleViewport();

	if( showOutliner )
	{
		DrawOutliner();
	}
	if( showInspector )
	{
		DrawInspector();
	}
	if( showContentBrowser )
	{
		DrawContentBrowser();
	}
	if( showProblems )
	{
		DrawProblems();
	}
	if( showPlayLog )
	{
		DrawPlayLog();
	}
	if( showPerformance )
	{
		DrawPerformance();
	}
	if( showGraph )
	{
		DrawGraphPanel();
	}
	if( showScriptPanel )
	{
		DrawScriptPanel();
	}
	if( showGuiPanel )
	{
		DrawGuiPanel();
	}
	if( showCutscene )
	{
		DrawCutscenePanel();
	}
	if( showAnimation )
	{
		DrawAnimationPanel();
	}
	Anims::Update();
	if( showMaterialPanel )
	{
		DrawMaterialPanel();
	}
	if( Help::Visible() )
	{
		// the first time, it joins the Inspector's tabs
		if( ImGui::FindWindowByName( Help::WINDOW_HELP ) == NULL )
		{
			ImGuiWindow* inspector = ImGui::FindWindowByName( WINDOW_INSPECTOR );
			if( inspector != NULL && inspector->DockId != 0 )
			{
				ImGui::SetNextWindowDockID( inspector->DockId, ImGuiCond_FirstUseEver );
			}
		}
		Help::Draw();
	}

	DrawBuildLog();
	DrawAbout();
	DrawWelcome();
	DrawGames();
	DrawNewProjectDialog();
	DrawMakePieceDialog();
	DrawImportDialog();
	DrawGameStopped();
	DrawNewMaterialDialog();
	DrawPlayErrorsDialog();
	DrawUpgradeDialog();
	DrawRecoverDialog();
	Find::Draw();
	UI::DrawHighlights();
	DrawOpenProjectDialog();
	DrawMapNameDialog( "Save Map As", openSaveAsPopup, false );
	DrawMapNameDialog( "New Map", openNewMapPopup, true );
}

} // namespace DaedalusEditor

#endif // DAEDALUS_EDITOR
