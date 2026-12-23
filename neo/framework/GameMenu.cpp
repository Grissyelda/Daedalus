/*
===========================================================================

Daedalus: the game menu (pause, new game, settings)

Copyright (C) 2026 the Daedalus authors

This file is part of Daedalus, which is based on the Doom 3 BFG Edition GPL
Source Code and RBDOOM-3-BFG. It is free software: you can redistribute it
and/or modify it under the terms of the GNU General Public License as
published by the Free Software Foundation, either version 3 of the License,
or (at your option) any later version.

===========================================================================
*/

#include "precompiled.h"
#pragma hdrstop

#include "GameMenu.h"
#include "GameLibrary.h"
#include "LevelOrder.h"
#include "../libs/imgui/imgui.h"
#include "../ui/UserInterface.h"

idCVar game_menu( "game_menu", "1", CVAR_SYSTEM | CVAR_BOOL | CVAR_NOCHEAT, "use Daedalus' own game menu when the game has none of its own" );
idCVar game_menuGui( "game_menuGui", "1", CVAR_SYSTEM | CVAR_BOOL | CVAR_NOCHEAT | CVAR_ARCHIVE, "run DOOM 3's own main menu (guis/mainmenu.gui) when the game has it" );

enum page_t
{
	PAGE_MAIN,
	PAGE_LEVELS,
	PAGE_SETTINGS
};

static bool			menuOpen = false;
static bool			autoOpened = false;		// opened because the game started without a level
static page_t		page = PAGE_MAIN;
static int			shellAvailable = -1;

// DOOM 3 (2004) has its menus in guis/mainmenu.gui; when it's there, that runs instead of the
// ImGui menu. The commands it sends are handled below, after idSessionLocal::HandleMainMenuCommands
// in the DOOM 3 GPL source.
static bool				useGameGui = false;
static idUserInterface*	gameGui = NULL;
static idStrList		saveGames;
static bool				comfortOpen = false;	// Daedalus's settings over DOOM 3's own menu (F2)
static idStrList	levels;
static int			bindingAction = -1;		// waiting for a key for this action

struct action_t
{
	const char*	label;
	const char*	command;
};

static const action_t actions[] =
{
	{ "Move forward",	"_forward" },
	{ "Move back",		"_back" },
	{ "Step left",		"_moveLeft" },
	{ "Step right",		"_moveRight" },
	{ "Jump",			"_moveUp" },
	{ "Crouch",			"_moveDown" },
	{ "Run",			"_speed" },
	{ "Attack",			"_attack" },
	{ "Reload",			"_impulse13" },
	{ "Flashlight",		"_impulse11" },
	{ "Next weapon",	"_impulse14" },
	{ "Previous weapon", "_impulse15" },
	{ "Use / talk",		"_use" },
	{ "Quick save",		"savegame quick" },
	{ "Quick load",		"loadgame quick" },
};
static const int NUM_ACTIONS = sizeof( actions ) / sizeof( actions[0] );

/*
===============================================================================

	State

===============================================================================
*/

static bool InGame()
{
	return game != NULL && game->IsInGame();
}

void GameMenu::Init()
{
	shellAvailable = ( fileSystem->ReadFile( "generated/swf/shell.bswf", NULL, NULL ) > 0 || fileSystem->ReadFile( "swf/shell.swf", NULL, NULL ) > 0 ) ? 1 : 0;
	useGameGui = shellAvailable == 0 && fileSystem->ReadFile( "guis/mainmenu.gui", NULL, NULL ) > 0;
}

bool GameMenu::UsesGameGui()
{
	return useGameGui && game_menuGui.GetBool();
}

bool GameMenu::UsesImGui()
{
	return menuOpen && ( !UsesGameGui() || comfortOpen );
}

class idSort_SaveSlotsByDate : public idSort_Quick< idSaveGameDetails, idSort_SaveSlotsByDate >
{
public:
	int Compare( const idSaveGameDetails& a, const idSaveGameDetails& b ) const
	{
		return a.date > b.date ? -1 : ( a.date < b.date ? 1 : 0 );
	}
};

// the save games the menu lists: the engine's save slots (savegame/GAME-<slot>/game.details
// in the save folder), newest first. Read here, as the engine's own enumeration does it.
static void FillSaveGames()
{
	saveGames.Clear();
	if( gameGui == NULL )
	{
		return;
	}
	saveGameDetailsList_t saves;
	if( fileSystem->IsFolder( "savegame", "fs_savePath" ) == FOLDER_YES )
	{
		idFileList* files = fileSystem->ListFilesTree( "savegame", SAVEGAME_DETAILS_FILENAME );
		for( int i = 0; i < files->GetNumFiles() && saves.Num() < saves.Max(); i++ )
		{
			const idStr path = files->GetFile( i );
			idFile* file = fileSystem->OpenFileRead( path );
			if( file == NULL )
			{
				continue;
			}
			idSaveGameDetails* details = saves.Alloc();
			if( !SavegameReadDetailsFromFile( file, *details ) )
			{
				details->damaged = true;
			}
			details->date = ( time_t )file->Timestamp();
			delete file;
			idStr folder = path;
			folder.StripFilename();
			folder.StripPath();
			if( folder.Icmpn( "GAME-", 5 ) == 0 )
			{
				folder = folder.c_str() + 5;
			}
			details->slotName = folder;
		}
		fileSystem->FreeFileList( files );
	}
	saves.Sort( idSort_SaveSlotsByDate() );
	for( int i = 0; i < saves.Num(); i++ )
	{
		const idSaveGameDetails& details = saves[i];
		if( details.damaged )
		{
			continue;
		}
		idStr label = details.GetMapName();
		if( label.IsEmpty() )
		{
			label = details.slotName.c_str();
		}
		if( details.slotName.Icmp( "quick" ) == 0 )
		{
			label = va( "Quick save: %s", label.c_str() );
		}
		else if( details.slotName.Icmp( "autosave" ) == 0 )
		{
			label = va( "Autosave: %s", label.c_str() );
		}
		label += "\t";
		label += Sys_TimeStampToStr( ( ID_TIME_T )details.date );
		gameGui->SetStateString( va( "loadgame_item_%i", saveGames.Num() ), label );
		saveGames.Append( details.slotName.c_str() );
	}
	gameGui->DeleteStateVar( va( "loadgame_item_%i", saveGames.Num() ) );
	common->DPrintf( "Game menu: %d saved game%s\n", saveGames.Num(), saveGames.Num() == 1 ? "" : "s" );
	gameGui->SetStateString( "loadgame_sel_0", "-1" );
	gameGui->SetStateString( "loadgame_shot", "guis/assets/blankLevelShot" );
}

static void OpenGameGui( bool intro )
{
	if( gameGui == NULL )
	{
		gameGui = uiManager->FindGui( "guis/mainmenu.gui", true, false, true );
		if( gameGui == NULL )
		{
			useGameGui = false;
			return;
		}
	}
	const bool inGame = game != NULL && game->IsInGame();
	gameGui->SetStateString( "inGame", inGame ? "1" : "0" );
	gameGui->SetStateString( "nightmare", "1" );
	gameGui->SetStateInt( "com_machineSpec", cvarSystem->GetCVarInteger( "com_machineSpec" ) );
	gameGui->SetStateString( "browser_levelshot", "guis/assets/splash/pdtempa" );
	gameGui->SetStateString( "game_list", idLocalization::GetString( "#str_07212" ) );
	gameGui->SetKeyBindingNames();
	FillSaveGames();
	sysEvent_t none;
	memset( &none, 0, sizeof( none ) );
	none.evType = SE_NONE;
	gameGui->HandleEvent( &none, Sys_Milliseconds() );
	gameGui->Activate( true, Sys_Milliseconds() );
	gameGui->HandleNamedEvent( intro ? "playIntro" : "noIntro" );
}


bool GameMenu::Wanted()
{
	if( !game_menu.GetBool() || cvarSystem->GetCVarBool( "editor" ) )
	{
		return false;
	}
	// decided once at start-up (Init): this is asked every frame, from more than one thread
	return shellAvailable == 0;
}

bool GameMenu::GameHasMenus()
{
	return shellAvailable == 1;
}

bool GameMenu::IsOpen()
{
	return menuOpen;
}

void GameMenu::Open()
{
	if( menuOpen )
	{
		return;
	}
	menuOpen = true;
	page = PAGE_MAIN;
	bindingAction = -1;
	if( InGame() )
	{
		cvarSystem->SetCVarInteger( "com_pause", 1 );
	}
	if( UsesGameGui() )
	{
		OpenGameGui( !autoOpened );
		if( common->MenuSW() != NULL )
		{
			soundSystem->SetPlayingSoundWorld( common->MenuSW() );
		}
	}
}

void GameMenu::Close()
{
	if( !menuOpen )
	{
		return;
	}
	menuOpen = false;
	comfortOpen = false;
	bindingAction = -1;
	cvarSystem->SetCVarInteger( "com_pause", 0 );
	if( gameGui != NULL )
	{
		gameGui->Activate( false, Sys_Milliseconds() );
		if( common->SW() != NULL )
		{
			soundSystem->SetPlayingSoundWorld( common->SW() );
		}
	}
	ImGui::GetIO().ConfigFlags &= ~( ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad );
}

void GameMenu::Toggle()
{
	if( menuOpen )
	{
		// a menu with nothing behind it stays up
		if( InGame() )
		{
			Close();
		}
	}
	else
	{
		Open();
	}
}

bool GameMenu::CaptureEvent( const sysEvent_t* event )
{
	if( !menuOpen || bindingAction < 0 || event->evType != SE_KEY || event->evValue2 != 1 )
	{
		return false;
	}
	const int key = event->evValue;
	if( key != K_ESCAPE )
	{
		idKeyInput::SetBinding( key, actions[bindingAction].command );
	}
	bindingAction = -1;
	return true;
}

/*
===============================================================================

	Drawing

===============================================================================
*/

static const char* Title()
{
	const gameKind_t kind = GameLibrary::ProjectGame( cvarSystem->GetCVarString( "fs_game" ) );
	if( kind != GAME_KIND_COUNT )
	{
		return GameLibrary::Name( kind );
	}
	const char* project = cvarSystem->GetCVarString( "fs_game" );
	return project[0] ? project : "Daedalus";
}

static void StartLevel( const char* level )
{
	GameMenu::Close();
	cmdSystem->BufferCommandText( CMD_EXEC_APPEND, va( "map %s\n", level ) );
}

static void RefreshLevels()
{
	levels.Clear();
	// a level that can be played is a built one: its .proc, or the BFG Edition's per-level .resources.
	// A .map that was never built (a new level, Daedalus's own test rooms) can't be loaded from here.
	static const char* kinds[] = { ".proc", ".resources" };
	for( int k = 0; k < 2; k++ )
	{
		idFileList* files = fileSystem->ListFilesTree( "maps", kinds[k], true );
		if( files == NULL )
		{
			continue;
		}
		for( int i = 0; i < files->GetNumFiles(); i++ )
		{
			idStr name = files->GetFile( i );
			name.StripLeading( "maps/" );
			name.StripFileExtension();
			// pieces, autosaves and multiplayer arenas aren't levels to start
			if( name.Find( "prefabs/" ) == 0 || name.Find( "autosave" ) >= 0 || name.Find( "/mp/" ) >= 0 || name.Find( "mp/" ) == 0 )
			{
				continue;
			}
			levels.AddUnique( name );
		}
		fileSystem->FreeFileList( files );
	}
	levels.SortWithTemplate( idSort_PathStr() );
}

static bool BigButton( const char* label )
{
	return ImGui::Button( label, ImVec2( -FLT_MIN, ImGui::GetFontSize() * 2.2f ) );
}

static void DrawMain()
{
	const gameKind_t kind = GameLibrary::ProjectGame( cvarSystem->GetCVarString( "fs_game" ) );
	if( InGame() && BigButton( "Carry on" ) )
	{
		GameMenu::Close();
	}
	// the project's own first level, or the one the game it changes starts with
	idStr first = LevelOrder::First();
	if( first.IsEmpty() && kind != GAME_KIND_COUNT )
	{
		first = GameLibrary::FirstLevel( kind );
	}
	if( first.Length() > 0 && BigButton( "New game" ) )
	{
		StartLevel( first );
	}
	if( BigButton( "Choose a level" ) )
	{
		RefreshLevels();
		page = PAGE_LEVELS;
	}
	if( InGame() && BigButton( "Quick save" ) )
	{
		GameMenu::Close();
		cmdSystem->BufferCommandText( CMD_EXEC_APPEND, "savegame quick\n" );
	}
	if( BigButton( "Quick load" ) )
	{
		GameMenu::Close();
		cmdSystem->BufferCommandText( CMD_EXEC_APPEND, "loadgame quick\n" );
	}
	if( BigButton( "Settings" ) )
	{
		page = PAGE_SETTINGS;
	}
	if( BigButton( "Quit" ) )
	{
		cmdSystem->BufferCommandText( CMD_EXEC_APPEND, "quit\n" );
	}
}

static void DrawLevels()
{
	if( ImGui::Button( "< Back" ) )
	{
		page = PAGE_MAIN;
	}
	ImGui::Separator();
	ImGui::BeginChild( "##levels", ImVec2( 0, ImGui::GetFontSize() * 22.0f ) );
	if( levels.Num() == 0 )
	{
		ImGui::TextUnformatted( "No levels found." );
	}
	for( int i = 0; i < levels.Num(); i++ )
	{
		if( ImGui::Selectable( levels[i].c_str() ) )
		{
			StartLevel( levels[i] );
		}
	}
	ImGui::EndChild();
}

static void CvarSliderFloat( const char* label, const char* cvar, float lo, float hi, const char* format = "%.2f" )
{
	float v = cvarSystem->GetCVarFloat( cvar );
	ImGui::SetNextItemWidth( -FLT_MIN );
	if( ImGui::SliderFloat( va( "##%s", cvar ), &v, lo, hi, va( "%s: %s", label, format ) ) )
	{
		cvarSystem->SetCVarFloat( cvar, v );
	}
}

static void CvarCheckbox( const char* label, const char* cvar )
{
	bool v = cvarSystem->GetCVarBool( cvar );
	if( ImGui::Checkbox( label, &v ) )
	{
		cvarSystem->SetCVarBool( cvar, v );
	}
}

static void DrawSettings()
{
	if( ImGui::Button( comfortOpen ? "< Back to the game's menu" : "< Back" ) )
	{
		page = PAGE_MAIN;
		bindingAction = -1;
		comfortOpen = false;
	}
	ImGui::Separator();
	if( !ImGui::BeginTabBar( "##settings" ) )
	{
		return;
	}
	if( ImGui::BeginTabItem( "Display" ) )
	{
		bool fullscreen = cvarSystem->GetCVarInteger( "r_fullscreen" ) != 0;
		if( ImGui::Checkbox( "Full screen", &fullscreen ) )
		{
			cvarSystem->SetCVarInteger( "r_fullscreen", fullscreen ? 1 : 0 );
			cmdSystem->BufferCommandText( CMD_EXEC_APPEND, "vid_restart\n" );
		}
		static const int sizes[][2] = { { 1280, 720 }, { 1600, 900 }, { 1920, 1080 }, { 2560, 1440 }, { 3440, 1440 }, { 3840, 2160 } };
		const int w = cvarSystem->GetCVarInteger( "r_windowWidth" );
		const int h = cvarSystem->GetCVarInteger( "r_windowHeight" );
		ImGui::SetNextItemWidth( -FLT_MIN );
		if( ImGui::BeginCombo( "##size", va( "Window size: %d x %d", w, h ) ) )
		{
			for( int i = 0; i < ( int )( sizeof( sizes ) / sizeof( sizes[0] ) ); i++ )
			{
				if( ImGui::Selectable( va( "%d x %d", sizes[i][0], sizes[i][1] ), w == sizes[i][0] && h == sizes[i][1] ) )
				{
					cvarSystem->SetCVarInteger( "r_windowWidth", sizes[i][0] );
					cvarSystem->SetCVarInteger( "r_windowHeight", sizes[i][1] );
					cmdSystem->BufferCommandText( CMD_EXEC_APPEND, "vid_restart\n" );
				}
			}
			ImGui::EndCombo();
		}
		CvarSliderFloat( "Field of view", "g_fov", 70.0f, 120.0f, "%.0f" );
		ImGui::TextDisabled( "Widescreen keeps this horizontal field of view at any shape of screen." );
		bool vsync = cvarSystem->GetCVarInteger( "r_swapInterval" ) != 0;
		if( ImGui::Checkbox( "Vertical sync (no tearing)", &vsync ) )
		{
			cvarSystem->SetCVarInteger( "r_swapInterval", vsync ? 1 : 0 );
		}
		int hz = cvarSystem->GetCVarInteger( "com_engineHz" );
		ImGui::SetNextItemWidth( -FLT_MIN );
		if( ImGui::SliderInt( "##hz", &hz, 60, 240, "Frame rate: %d" ) )
		{
			cvarSystem->SetCVarInteger( "com_engineHz", hz );
		}
		CvarSliderFloat( "Brightness", "r_exposure", 0.1f, 1.0f );
		CvarCheckbox( "Show frame rate", "com_showFPS" );
		ImGui::EndTabItem();
	}
	if( ImGui::BeginTabItem( "Controls" ) )
	{
		CvarSliderFloat( "Mouse speed", "sensitivity", 1.0f, 20.0f, "%.1f" );
		CvarCheckbox( "Invert mouse look", "in_mouseInvertLook" );
		CvarCheckbox( "Always run", "in_alwaysRun" );
		CvarCheckbox( "Crouch toggles (press once)", "in_toggleCrouch" );
		CvarCheckbox( "Run toggles (press once)", "in_toggleRun" );
		CvarCheckbox( "Gamepad", "in_useJoystick" );
		CvarSliderFloat( "Gamepad dead zone", "joy_deadZone", 0.0f, 0.5f );
		{
			// one speed for both: up and down turn at the game's own share of the side-to-side speed
			float yaw = cvarSystem->GetCVarFloat( "joy_yawSpeed" );
			ImGui::SetNextItemWidth( -FLT_MIN );
			if( ImGui::SliderFloat( "##joylook", &yaw, 60.0f, 600.0f, "Gamepad look speed: %.0f" ) )
			{
				cvarSystem->SetCVarFloat( "joy_yawSpeed", yaw );
				cvarSystem->SetCVarFloat( "joy_pitchSpeed", yaw * 100.0f / 240.0f );
			}
		}
		ImGui::Separator();
		ImGui::TextUnformatted( "Keys" );
		if( ImGui::BeginTable( "##keys", 2, ImGuiTableFlags_RowBg ) )
		{
			for( int i = 0; i < NUM_ACTIONS; i++ )
			{
				ImGui::PushID( i );
				ImGui::TableNextRow();
				ImGui::TableNextColumn();
				ImGui::AlignTextToFramePadding();
				ImGui::TextUnformatted( actions[i].label );
				ImGui::TableNextColumn();
				const char* keys = idKeyInput::KeysFromBinding( actions[i].command );
				const char* shown = bindingAction == i ? "Press a key (Esc cancels)" : ( keys != NULL && keys[0] ? keys : "(none)" );
				if( ImGui::Button( shown, ImVec2( -FLT_MIN, 0 ) ) )
				{
					bindingAction = i;
				}
				ImGui::PopID();
			}
			ImGui::EndTable();
		}
		ImGui::EndTabItem();
	}
	if( ImGui::BeginTabItem( "Comfort" ) )
	{
		CvarSliderFloat( "View bob while moving", "g_viewBob", 0.0f, 1.0f );
		CvarSliderFloat( "View kick when hit", "g_viewKick", 0.0f, 1.0f );
		bool blur = cvarSystem->GetCVarInteger( "r_motionBlur" ) != 0;
		if( ImGui::Checkbox( "Motion blur", &blur ) )
		{
			cvarSystem->SetCVarInteger( "r_motionBlur", blur ? 3 : 0 );
		}
		CvarCheckbox( "Show the weapon", "ui_showGun" );
		CvarCheckbox( "Show the HUD", "g_showHud" );
		CvarCheckbox( "Switch to a weapon you pick up", "ui_autoSwitch" );
		CvarCheckbox( "Reload by itself", "ui_autoReload" );
		ImGui::TextDisabled( "Lower bob and kick if moving views make you feel unwell." );
		ImGui::EndTabItem();
	}
	if( ImGui::BeginTabItem( "Sound" ) )
	{
		CvarSliderFloat( "Volume (dB)", "s_volume_dB", -40.0f, 0.0f, "%.0f" );
		CvarCheckbox( "Subtitles", "s_subtitles" );
		ImGui::EndTabItem();
	}
	ImGui::EndTabBar();
}

void GameMenu::Draw()
{
	// a game with no menus of its own and no level running opens on this menu
	if( !menuOpen && Wanted() && !InGame() && !autoOpened && cvarSystem->GetCVarString( "fs_game" )[0] )
	{
		autoOpened = true;
		Open();
	}
	if( !menuOpen )
	{
		return;
	}
	if( UsesGameGui() && !comfortOpen )
	{
		// DOOM 3's own menu is up (with its own cursor): say how to reach Daedalus's settings
		ImGuiIO& hintIO = ImGui::GetIO();
		hintIO.MouseDrawCursor = false;
		const char* hint = "F2  More settings: comfort, field of view, gamepad";
		const ImVec2 size = ImGui::CalcTextSize( hint );
		const ImVec2 at( hintIO.DisplaySize.x - size.x - 16.0f, hintIO.DisplaySize.y - size.y - 12.0f );
		ImDrawList* draw = ImGui::GetForegroundDrawList();
		draw->AddRectFilled( ImVec2( at.x - 8, at.y - 4 ), ImVec2( at.x + size.x + 8, at.y + size.y + 4 ), IM_COL32( 0, 0, 0, 160 ), 4.0f );
		draw->AddText( at, IM_COL32( 220, 220, 220, 255 ), hint );
		return;
	}
	if( comfortOpen )
	{
		page = PAGE_SETTINGS;
	}
	ImGuiIO& io = ImGui::GetIO();
	io.MouseDrawCursor = true;
	// arrows, Enter and a gamepad work too, not only the mouse
	io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;

	// dim the game behind
	ImGui::GetBackgroundDrawList()->AddRectFilled( ImVec2( 0, 0 ), io.DisplaySize, IM_COL32( 0, 0, 0, 150 ) );

	const float width = Min( 520.0f, io.DisplaySize.x * 0.9f );
	ImGui::SetNextWindowPos( ImVec2( io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f ), ImGuiCond_Always, ImVec2( 0.5f, 0.5f ) );
	ImGui::SetNextWindowSize( ImVec2( width, 0 ), ImGuiCond_Always );
	ImGui::PushStyleVar( ImGuiStyleVar_WindowPadding, ImVec2( 24, 20 ) );
	ImGui::PushStyleVar( ImGuiStyleVar_ItemSpacing, ImVec2( 8, 8 ) );
	ImGui::PushStyleVar( ImGuiStyleVar_FrameRounding, 6.0f );
	ImGui::PushStyleVar( ImGuiStyleVar_WindowRounding, 10.0f );
	if( ImGui::Begin( "##gamemenu", NULL, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_AlwaysAutoResize ) )
	{
		ImGui::SetWindowFontScale( 1.6f );
		ImGui::TextUnformatted( Title() );
		ImGui::SetWindowFontScale( 1.0f );
		ImGui::TextDisabled( InGame() ? "Paused" : "Played with Daedalus" );
		ImGui::Spacing();
		switch( page )
		{
			case PAGE_LEVELS:
				DrawLevels();
				break;
			case PAGE_SETTINGS:
				DrawSettings();
				break;
			default:
				DrawMain();
				break;
		}
	}
	ImGui::End();
	ImGui::PopStyleVar( 4 );
}


/*
===============================================================================

	DOOM 3's own menu (guis/mainmenu.gui)

===============================================================================
*/

static void RunGameGuiCommands( const char* menuCommand )
{
	idCmdArgs args;
	args.TokenizeString( menuCommand, false );
	for( int icmd = 0; icmd < args.Argc(); )
	{
		const char* cmd = args.Argv( icmd++ );
		if( !idStr::Icmp( cmd, "startGame" ) )
		{
			cvarSystem->SetCVarInteger( "g_skill", gameGui->State().GetInt( "skill" ) );
			// a mod with levels of its own in order starts with its first one
			const idStr first = LevelOrder::First();
			const char* level = icmd < args.Argc() ? args.Argv( icmd++ ) : "game/mars_city1";
			if( first.Length() > 0 && idStr::Icmp( level, "game/mars_city1" ) == 0 )
			{
				level = first.c_str();
			}
			GameMenu::Close();
			cmdSystem->BufferCommandText( CMD_EXEC_APPEND, va( "map %s\n", level ) );
			return;
		}
		if( !idStr::Icmp( cmd, "quit" ) )
		{
			cmdSystem->BufferCommandText( CMD_EXEC_APPEND, "quit\n" );
			return;
		}
		if( !idStr::Icmp( cmd, "close" ) )
		{
			// with no game behind it, the menu can't be closed
			if( InGame() )
			{
				GameMenu::Close();
			}
			continue;
		}
		if( !idStr::Icmp( cmd, "loadGame" ) )
		{
			const int choice = gameGui->State().GetInt( "loadgame_sel_0" );
			if( choice >= 0 && choice < saveGames.Num() )
			{
				GameMenu::Close();
				cmdSystem->BufferCommandText( CMD_EXEC_APPEND, va( "loadgame %s\n", saveGames[choice].c_str() ) );
			}
			continue;
		}
		if( !idStr::Icmp( cmd, "saveGame" ) )
		{
			idStr name = gameGui->State().GetString( "saveGameName" );
			if( icmd < args.Argc() )
			{
				icmd++;		// overwrite flag
			}
			if( name.Length() > 0 && InGame() )
			{
				name.ReplaceChar( ' ', '_' );
				// the list is filled again when the menu next opens, once the save is written
				cmdSystem->BufferCommandText( CMD_EXEC_APPEND, va( "savegame %s\n", name.c_str() ) );
			}
			continue;
		}
		if( !idStr::Icmp( cmd, "deleteGame" ) )
		{
			const int choice = gameGui->State().GetInt( "loadgame_sel_0" );
			if( choice >= 0 && choice < saveGames.Num() )
			{
				session->DeleteSaveGameSync( saveGames[choice] );
				FillSaveGames();
				gameGui->StateChanged( Sys_Milliseconds() );
			}
			continue;
		}
		if( !idStr::Icmp( cmd, "updateSaveGameInfo" ) )
		{
			// the 2004 menu shows a picture of the save; the engine's saves keep their details instead
			const int choice = gameGui->State().GetInt( "loadgame_sel_0" );
			gameGui->SetStateString( "loadgame_shot", "guis/assets/blankLevelShot" );
			gameGui->SetStateString( "saveGameName", choice >= 0 && choice < saveGames.Num() ? saveGames[choice].c_str() : "" );
			continue;
		}
		if( !idStr::Icmp( cmd, "resetdefaults" ) )
		{
			cmdSystem->BufferCommandText( CMD_EXEC_NOW, "exec default.cfg\n" );
			gameGui->SetKeyBindingNames();
			continue;
		}
		if( !idStr::Icmp( cmd, "bind" ) )
		{
			if( args.Argc() - icmd >= 2 )
			{
				const int key = atoi( args.Argv( icmd++ ) );
				idStr bind = args.Argv( icmd++ );
				if( idKeyInput::NumBinds( bind ) >= 2 && !idKeyInput::KeyIsBoundTo( key, bind ) )
				{
					idKeyInput::UnbindBinding( bind );
				}
				idKeyInput::SetBinding( key, bind );
				gameGui->SetKeyBindingNames();
			}
			continue;
		}
		if( !idStr::Icmp( cmd, "clearBind" ) )
		{
			if( icmd < args.Argc() )
			{
				idKeyInput::UnbindBinding( args.Argv( icmd++ ) );
				gameGui->SetKeyBindingNames();
			}
			continue;
		}
		if( !idStr::Icmp( cmd, "play" ) )
		{
			if( icmd < args.Argc() )
			{
				idStr sound = args.Argv( icmd++ );
				int channel = 1;
				if( sound.Length() == 1 && icmd < args.Argc() )
				{
					channel = atoi( sound );
					sound = args.Argv( icmd++ );
				}
				if( common->MenuSW() != NULL )
				{
					common->MenuSW()->PlayShaderDirectly( sound, channel );
				}
			}
			continue;
		}
		if( !idStr::Icmp( cmd, "music" ) )
		{
			if( icmd < args.Argc() )
			{
				const char* sound = args.Argv( icmd++ );
				if( common->MenuSW() != NULL )
				{
					common->MenuSW()->PlayShaderDirectly( sound, 2 );
				}
			}
			continue;
		}
		if( !idStr::Icmp( cmd, "video" ) )
		{
			idStr what = icmd < args.Argc() ? args.Argv( icmd++ ) : "";
			if( !what.Icmp( "restart" ) )
			{
				gameGui->HandleNamedEvent( "cvar write render" );
				cmdSystem->BufferCommandText( CMD_EXEC_APPEND, "vid_restart\n" );
			}
			continue;
		}
		if( !idStr::Icmp( cmd, "sound" ) )
		{
			if( icmd < args.Argc() )
			{
				icmd++;
			}
			continue;
		}
		// the rest (multiplayer, CD keys, updates, PunkBuster, mods) isn't part of Daedalus
	}
}

bool GameMenu::GameGuiEvent( const sysEvent_t* event )
{
	if( !menuOpen || !UsesGameGui() || gameGui == NULL )
	{
		return false;
	}
	// F2 opens Daedalus's own settings over the game's menu; Esc closes them again
	if( event->evType == SE_KEY && event->evValue == K_F2 && event->evValue2 == 1 )
	{
		comfortOpen = !comfortOpen;
		bindingAction = -1;
		ImGuiIO& io = ImGui::GetIO();
		if( comfortOpen )
		{
			io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
		}
		return true;
	}
	if( comfortOpen )
	{
		if( event->evType == SE_KEY && event->evValue == K_ESCAPE && event->evValue2 == 1 )
		{
			comfortOpen = false;
			return true;
		}
		return false;	// the settings (ImGui) take it
	}
	if( event->evType == SE_KEY && event->evValue == K_ESCAPE && event->evValue2 == 1 )
	{
		// Esc goes back to the game; with no game, the menu handles it (its own "back")
		if( InGame() )
		{
			Close();
			return true;
		}
	}
	if( event->evType == SE_MOUSE_ABSOLUTE )
	{
		// a released mouse moves the menu's own cursor (the menu is 640 x 480)
		const float w = Max( 1, renderSystem->GetWidth() );
		const float h = Max( 1, renderSystem->GetHeight() );
		gameGui->SetCursor( event->evValue * 640.0f / w, event->evValue2 * 480.0f / h );
	}
	const char* cmd = gameGui->HandleEvent( event, Sys_Milliseconds() );
	if( cmd != NULL && cmd[0] )
	{
		RunGameGuiCommands( cmd );
	}
	return true;
}

void GameMenu::DrawGameGui()
{
	if( !menuOpen || !UsesGameGui() || gameGui == NULL )
	{
		return;
	}
	// time passes for the menu's animations, and timed commands come out
	sysEvent_t none;
	memset( &none, 0, sizeof( none ) );
	none.evType = SE_NONE;
	const char* cmd = gameGui->HandleEvent( &none, Sys_Milliseconds() );
	if( cmd != NULL && cmd[0] )
	{
		RunGameGuiCommands( cmd );
	}
	if( menuOpen && gameGui != NULL )
	{
		gameGui->Redraw( Sys_Milliseconds() );
	}
}

/*
===============================================================================

	Commands

===============================================================================
*/

static void GameMenu_f( const idCmdArgs& args )
{
	const char* what = args.Argc() > 1 ? args.Argv( 1 ) : "toggle";
	if( !idStr::Icmp( what, "open" ) )
	{
		GameMenu::Open();
	}
	else if( !idStr::Icmp( what, "over" ) )
	{
		// the game was played to its end; in the editor nothing opens
		if( !GameMenu::Wanted() )
		{
			return;
		}
		GameMenu::Open();
	}
	else if( !idStr::Icmp( what, "close" ) )
	{
		GameMenu::Close();
	}
	else if( !idStr::Icmp( what, "settings" ) )
	{
		GameMenu::Open();
		page = PAGE_SETTINGS;
	}
	else if( !idStr::Icmp( what, "levels" ) )
	{
		GameMenu::Open();
		RefreshLevels();
		page = PAGE_LEVELS;
		common->Printf( "Levels: %d\n", levels.Num() );
		for( int i = 0; i < levels.Num(); i++ )
		{
			common->Printf( "  level: %s\n", levels[i].c_str() );
		}
	}
	else
	{
		GameMenu::Toggle();
	}
	common->Printf( "Game menu: %s (wanted: %s)\n", GameMenu::IsOpen() ? "open" : "closed", GameMenu::Wanted() ? "yes" : "no" );
}

/*
===============================================================================

	Checking that every level loads (checkLevels)

	Loads each of the game's levels in turn, lets it run for a moment, and
	writes what happened to levelcheck.txt in the save folder, line by line,
	so a level that stops the check is the last one listed as "loading".

===============================================================================
*/

static idStrList	checkLevels;
static int			checkIndex = -1;
static int			checkLoaded = 0;

static void CheckLog( const char* text )
{
	idFile* f = fileSystem->OpenFileAppend( "levelcheck.txt", false, "fs_savepath" );
	if( f != NULL )
	{
		f->Printf( "%s\n", text );
		fileSystem->CloseFile( f );
	}
	common->Printf( "Level check: %s\n", text );
}

static void LevelCheckNext_f( const idCmdArgs& args )
{
	if( checkIndex < 0 )
	{
		return;
	}
	if( checkIndex < checkLevels.Num() )
	{
		const bool loaded = InGame();
		checkLoaded += loaded ? 1 : 0;
		CheckLog( va( "%s: %s", checkLevels[checkIndex].c_str(), loaded ? "loaded and ran" : "DIDN'T LOAD" ) );
	}
	checkIndex++;
	if( checkIndex >= checkLevels.Num() )
	{
		CheckLog( va( "done: %d of %d level%s loaded", checkLoaded, checkLevels.Num(), checkLevels.Num() == 1 ? "" : "s" ) );
		checkIndex = -1;
		cmdSystem->BufferCommandText( CMD_EXEC_APPEND, "disconnect\n" );
		return;
	}
	CheckLog( va( "%s: loading...", checkLevels[checkIndex].c_str() ) );
	const int frames = Max( 10, atoi( args.Argc() > 1 ? args.Argv( 1 ) : "120" ) );
	cmdSystem->BufferCommandText( CMD_EXEC_APPEND, va( "map %s\nwait %d\nlevelCheckNext %d\n", checkLevels[checkIndex].c_str(), frames, frames ) );
}

static void CheckLevels_f( const idCmdArgs& args )
{
	GameMenu::Close();
	RefreshLevels();
	checkLevels = levels;
	if( args.Argc() > 1 )
	{
		// only the levels whose names contain this
		for( int i = checkLevels.Num() - 1; i >= 0; i-- )
		{
			if( checkLevels[i].Find( args.Argv( 1 ), false ) < 0 )
			{
				checkLevels.RemoveIndex( i );
			}
		}
	}
	fileSystem->RemoveFile( "levelcheck.txt" );
	CheckLog( va( "checking %d level%s of %s", checkLevels.Num(), checkLevels.Num() == 1 ? "" : "s", Title() ) );
	checkIndex = -1;
	checkLoaded = 0;
	if( checkLevels.Num() == 0 )
	{
		return;
	}
	checkIndex = 0;
	CheckLog( va( "%s: loading...", checkLevels[0].c_str() ) );
	cmdSystem->BufferCommandText( CMD_EXEC_APPEND, va( "map %s\nwait 120\nlevelCheckNext 120\n", checkLevels[0].c_str() ) );
}

void GameMenu::RegisterCommands()
{
	cmdSystem->AddCommand( "checkLevels", CheckLevels_f, CMD_FL_SYSTEM, "loads every level of the game in turn and writes levelcheck.txt in the save folder: checkLevels [part of a name]" );
	cmdSystem->AddCommand( "levelCheckNext", LevelCheckNext_f, CMD_FL_SYSTEM, "used by checkLevels" );
	cmdSystem->AddCommand( "gameMenu", GameMenu_f, CMD_FL_SYSTEM, "opens or closes the game menu: open, close, settings, levels" );
}
