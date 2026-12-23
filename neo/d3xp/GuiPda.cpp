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

#include "Game_local.h"

static const char* const	DEFAULT_PDA = "guis/daedalus/pda.gui";
static const char* const	PDA_KEY = "_impulse19";
static const int			PDA_ROWS = 128;
static const int			OBJECTIVE_ROWS = 8;
static const int			CARRIED_ROWS = 16;

// text the game shows may be a language key
static const char* Shown( const char* text )
{
	return idStr::Cmpn( text, STRTABLE_ID, STRTABLE_ID_LENGTH ) == 0 ? idLocalization::GetString( text ) : text;
}

idGuiPda::idGuiPda()
{
	gui = NULL;
	keyHeld = false;
	playing = 0;
}

void idGuiPda::Load( idPlayer* player )
{
	*this = idGuiPda();
	idStr name = gameLocal.world != NULL ? gameLocal.world->spawnArgs.GetString( "pda_gui" ) : "";
	const bool levels = name.Length() > 0;
	if( !levels )
	{
		if( fileSystem->ReadFile( "generated/swf/pda.bswf", NULL, NULL ) > 0 || fileSystem->ReadFile( "swf/pda.swf", NULL, NULL ) > 0 )
		{
			return;		// the BFG Edition's Flash PDA
		}
		name = player->spawnArgs.GetString( "pda_gui", "guis/pda.gui" );
		if( name.IsEmpty() || fileSystem->ReadFile( name, NULL, NULL ) <= 0 )
		{
			name = DEFAULT_PDA;
			if( fileSystem->ReadFile( name, NULL, NULL ) <= 0 )
			{
				return;
			}
		}
	}
	gui = uiManager->FindGui( name, true, true, true );
	if( gui == NULL )
	{
		gameLocal.Warning( "The %s PDA %s can't be read", levels ? "level's" : "game's", name.c_str() );
		return;
	}
	gameLocal.Printf( "pda: the %s PDA is %s\n", levels ? "level's" : "game's", name.c_str() );
}

void idGuiPda::Event( const char* name )
{
	if( gui != NULL )
	{
		gui->HandleNamedEvent( name );
	}
}

// the player's own PDA is first, then the newest found: the order DOOM 3 lists them in
static int RowOf( int index, int count )
{
	return index == 0 ? 0 : count - index;
}

const idDeclPDA* idGuiPda::Selected( idPlayer* player, int& index ) const
{
	const idList<const idDeclPDA*>& pdas = player->inventory.pdas;
	if( pdas.Num() == 0 )
	{
		index = -1;
		return NULL;
	}
	index = RowOf( idMath::ClampInt( 0, pdas.Num() - 1, gui->State().GetInt( "listPDA_sel_0", "0" ) ), pdas.Num() );
	return pdas[index];
}

static void ClearRows( idUserInterface* gui, const char* list, int from )
{
	for( int i = from; i < PDA_ROWS; i++ )
	{
		const char* key = va( "%s_item_%i", list, i );
		if( gui->State().FindKey( key ) == NULL )
		{
			break;
		}
		gui->DeleteStateVar( key );
	}
}

// a list's picked row, kept inside its rows; -1 with none
static int Picked( idUserInterface* gui, const char* list, int rows )
{
	const char* key = va( "%s_sel_0", list );
	const int sel = rows > 0 ? idMath::ClampInt( 0, rows - 1, gui->State().GetInt( key, "0" ) ) : -1;
	gui->SetStateInt( va( "%s_sel_0", list ), Max( 0, sel ) );
	return sel;
}

void idGuiPda::Show( idPlayer* player, bool anotherPda )
{
	idInventory& inventory = player->inventory;
	int current;
	const idDeclPDA* pda = Selected( player, current );
	gui->SetStateBool( "pda_none", pda == NULL );
	if( anotherPda )
	{
		gui->SetStateInt( "listPDAVideo_sel_0", 0 );
		gui->SetStateInt( "listPDAEmail_sel_0", 0 );
		gui->SetStateInt( "listPDAAudio_sel_0", 0 );
	}

	// the PDAs: ones already looked at are grey
	const idStr personalName = player->spawnArgs.GetString( "pda_name", "personal" );
	if( current >= 0 && current < 128 )
	{
		inventory.pdasViewed[current >> 5] |= 1 << ( current & 31 );
	}
	const int count = Min( inventory.pdas.Num(), PDA_ROWS );
	gui->SetStateString( "PDASecurityClearance", Shown( "#str_00066" ) );
	for( int i = 0; i < count; i++ )
	{
		const idDeclPDA* each = inventory.pdas[i];
		const bool seen = i != current && i < 128 && ( inventory.pdasViewed[i >> 5] & ( 1 << ( i & 31 ) ) ) != 0;
		gui->SetStateString( va( "listPDA_item_%i", RowOf( i, count ) ), va( "%s%s", seen ? S_COLOR_GRAY : "", Shown( each->GetPdaName() ) ) );
	}
	ClearRows( gui, "listPDA", count );
	if( pda == NULL )
	{
		ClearRows( gui, "listPDAEmail", 0 );
		ClearRows( gui, "listPDAAudio", 0 );
		ClearRows( gui, "listPDAVideo", 0 );
		gui->SetStateInt( "pda_emails", 0 );
		gui->SetStateInt( "pda_videos", 0 );
		gui->SetStateInt( "audioLogCount", 0 );
		gui->SetStateBool( "pda_personal", true );
		gui->StateChanged( gameLocal.time );
		return;
	}

	// whose it is. The player's own shows the best clearance they've found
	const bool personal = current == 0;
	const char* security = pda->GetSecurity();
	for( int i = 1; personal && security[0] == '\0' && i < count; i++ )
	{
		security = inventory.pdas[i]->GetSecurity();
	}
	if( security[0] != '\0' )
	{
		gui->SetStateString( "PDASecurityClearance", Shown( security ) );
	}
	gui->SetStateString( "pda_icon", pda->GetIcon() );
	gui->SetStateString( "pda_id", Shown( pda->GetID() ) );
	gui->SetStateString( "pda_title", Shown( pda->GetTitle() ) );
	const bool was = gui->State().GetBool( "pda_personal" );
	gui->SetStateBool( "pda_personal", personal );
	if( anotherPda || was != personal || !inventory.pdaOpened )
	{
		gui->HandleNamedEvent( personal ? "playerPDAActive" : "playerPDANotActive" );
		inventory.pdaOpened = true;
	}
	if( personal )
	{
		const idLocationEntity* location = gameLocal.LocationForPoint( player->GetEyePosition() );
		gui->SetStateString( "pda_location", Shown( location != NULL ? location->GetLocation() : "#str_02911" ) );
		const char* name = cvarSystem->GetCVarString( "ui_name" );
		gui->SetStateString( "pda_name", name[0] != '\0' && idStr::Icmp( name, "Player" ) != 0 ? name : Shown( pda->GetFullName() ) );
	}
	else
	{
		gui->SetStateString( "pda_location", Shown( pda->GetPost() ) );
		gui->SetStateString( "pda_name", Shown( pda->GetFullName() ) );
	}

	// videos: all of them are on the player's own PDA
	const int videos = personal ? Min( inventory.videos.Num(), PDA_ROWS ) : 0;
	for( int i = 0; i < videos; i++ )
	{
		gui->SetStateString( va( "listPDAVideo_item_%i", i ), Shown( inventory.videos[i]->GetVideoName() ) );
	}
	ClearRows( gui, "listPDAVideo", videos );
	gui->SetStateInt( "pda_videos", videos );
	const int video = Picked( gui, "listPDAVideo", videos );
	const idDeclVideo* vid = video >= 0 ? inventory.videos[video] : NULL;
	gui->SetStateString( "PDAVideoTitle", vid != NULL ? Shown( vid->GetVideoName() ) : "" );
	gui->SetStateString( "PDAVideoInfo", vid != NULL ? Shown( vid->GetInfo() ) : "" );
	gui->SetStateString( "PDAVideoVid", vid != NULL && vid->GetRoq() != NULL ? vid->GetRoq()->GetName() : "" );
	gui->SetStateString( "PDAVideoIcon", vid != NULL && vid->GetPreview() != NULL ? vid->GetPreview()->GetName() : "" );

	// audio logs
	const int audios = Min( pda->GetNumAudios(), PDA_ROWS );
	for( int i = 0; i < audios; i++ )
	{
		gui->SetStateString( va( "listPDAAudio_item_%i", i ), Shown( pda->GetAudioByIndex( i )->GetAudioName() ) );
	}
	ClearRows( gui, "listPDAAudio", audios );
	gui->SetStateInt( "audioLogCount", audios );
	const int audio = Picked( gui, "listPDAAudio", audios );
	const idDeclAudio* log = audio >= 0 ? pda->GetAudioByIndex( audio ) : NULL;
	gui->SetStateString( "PDAAudioTitle", log != NULL ? Shown( log->GetAudioName() ) : "" );
	gui->SetStateString( "PDAAudioInfo", log != NULL ? Shown( log->GetInfo() ) : "" );

	// messages: who from, what about, when
	const int emails = Min( pda->GetNumEmails(), PDA_ROWS );
	for( int i = 0; i < emails; i++ )
	{
		const idDeclEmail* mail = pda->GetEmailByIndex( i );
		idStr row = Shown( mail->GetFrom() );
		row += "\t";
		row += Shown( mail->GetSubject() );
		row += "\t";
		row += Shown( mail->GetDate() );
		gui->SetStateString( va( "listPDAEmail_item_%i", i ), row );
	}
	ClearRows( gui, "listPDAEmail", emails );
	gui->SetStateInt( "pda_emails", emails );
	const int email = Picked( gui, "listPDAEmail", emails );
	const idDeclEmail* mail = email >= 0 ? pda->GetEmailByIndex( email ) : NULL;
	gui->SetStateString( "PDAEmailTitle", mail != NULL ? Shown( mail->GetSubject() ) : "" );
	gui->SetStateString( "PDAEmailText", mail != NULL ? Shown( mail->GetBody() ) : "" );
	gui->SetStateString( "PDAEmailFrom", mail != NULL ? Shown( mail->GetFrom() ) : "" );
	gui->SetStateString( "PDAEmailTo", mail != NULL ? Shown( mail->GetTo() ) : "" );
	gui->SetStateString( "PDAEmailDate", mail != NULL ? Shown( mail->GetDate() ) : "" );

	inventory.selPDA = gui->State().GetInt( "listPDA_sel_0", "0" );
	inventory.selEMail = Max( 0, email );
	inventory.selAudio = Max( 0, audio );
	inventory.selVideo = Max( 0, video );
	gui->StateChanged( gameLocal.time );
	if( g_playLog.GetBool() )
	{
		gameLocal.Printf( "pda: %s, %d messages, %d audio logs, %d videos\n", Shown( pda->GetPdaName() ), emails, audios, videos );
	}
}

void idGuiPda::ShowObjectives( idPlayer* player )
{
	const idList<idObjectiveInfo>& objectives = player->inventory.objectiveNames;
	for( int i = 0; i < OBJECTIVE_ROWS; i++ )
	{
		const bool there = i < objectives.Num();
		gui->SetStateString( va( "objective%i", i + 1 ), there ? "1" : "0" );
		gui->SetStateString( va( "objectivetitle%i", i + 1 ), there ? Shown( objectives[i].title ) : "" );
		gui->SetStateString( va( "objectivetext%i", i + 1 ), there ? Shown( objectives[i].text ) : "" );
		gui->SetStateString( va( "objectiveshot%i", i + 1 ), there && objectives[i].screenshot != NULL ? objectives[i].screenshot->GetName() : "" );
	}
	const idTarget_SetPrimaryObjective* mission = player->GetPrimaryObjective();
	gui->SetStateString( "missionobjective", mission != NULL ? Shown( mission->spawnArgs.GetString( "text" ) ) : "" );
}

void idGuiPda::ShowCarried( idPlayer* player )
{
	const idInventory& inventory = player->inventory;
	int count = 0;
	for( int i = 0; i < inventory.items.Num() && count < CARRIED_ROWS; i++ )
	{
		const idDict* item = inventory.items[i];
		if( item->GetBool( "inv_pda" ) )
		{
			continue;
		}
		gui->SetStateString( va( "inv_name_%i", count ), Shown( item->GetString( "inv_name" ) ) );
		gui->SetStateString( va( "inv_icon_%i", count ), item->GetString( "inv_icon" ) );
		gui->SetStateString( va( "inv_text_%i", count ), Shown( item->GetString( "inv_text" ) ) );
		count++;
	}
	gui->SetStateInt( "inv_count", count );
	for( int i = count; i < CARRIED_ROWS; i++ )
	{
		gui->SetStateString( va( "inv_name_%i", i ), "" );
		gui->SetStateString( va( "inv_icon_%i", i ), "" );
		gui->SetStateString( va( "inv_text_%i", i ), "" );
	}
	for( int i = 0; i < MAX_WEAPONS; i++ )
	{
		const bool has = ( inventory.weapons & ( 1 << i ) ) != 0 && player->spawnArgs.GetString( va( "def_weapon%d", i ) )[0] != '\0';
		gui->SetStateInt( va( "weapon%d", i ), has ? 1 : 0 );
	}
}

void idGuiPda::Changed( idPlayer* player )
{
	if( gui == NULL || !player->objectiveSystemOpen )
	{
		return;
	}
	ShowObjectives( player );
	ShowCarried( player );
	Show( player, false );
}

void idGuiPda::Open( idPlayer* player )
{
	if( gui == NULL )
	{
		return;
	}
	const idInventory& inventory = player->inventory;
	playing = 0;
	gui->SetStateInt( "pda_playing", 0 );
	gui->SetStateInt( "listPDA_sel_0", inventory.selPDA );
	gui->SetStateInt( "listPDAEmail_sel_0", inventory.selEMail );
	gui->SetStateInt( "listPDAAudio_sel_0", inventory.selAudio );
	gui->SetStateInt( "listPDAVideo_sel_0", inventory.selVideo );
	ShowObjectives( player );
	ShowCarried( player );
	Show( player, false );
	const char* commands = gui->Activate( true, gameLocal.time );
	gui->SetCursor( 320.0f, 240.0f );
	RunCommands( player, commands );

	keyHeld = false;
	for( int key = 0; key < K_LAST_KEY; key++ )
	{
		if( idKeyInput::IsDown( key ) && idStr::Icmp( idKeyInput::GetBinding( key ), PDA_KEY ) == 0 )
		{
			keyHeld = true;
		}
	}
	if( g_playLog.GetBool() )
	{
		gameLocal.Printf( "pda: opened\n" );
	}
}

void idGuiPda::Close( idPlayer* player )
{
	if( gui == NULL )
	{
		return;
	}
	// DOOM 3 lets a log play on with the PDA away; a video stops
	if( playing == 2 )
	{
		player->EndVideoDisk();
	}
	playing = 0;
	gui->Activate( false, gameLocal.time );
	if( g_playLog.GetBool() )
	{
		gameLocal.Printf( "pda: closed\n" );
	}
}

void idGuiPda::RunCommands( idPlayer* player, const char* commands )
{
	if( commands == NULL || commands[0] == '\0' )
	{
		return;
	}
	const idStr text = commands;		// what they do may change the GUI's own copy
	idLexer src( text, text.Length(), "PDA command", LEXFL_NOERRORS | LEXFL_NOWARNINGS | LEXFL_NOSTRINGCONCAT | LEXFL_ALLOWPATHNAMES );
	idToken token;
	while( src.ReadToken( &token ) )
	{
		int current;
		const idDeclPDA* pda = Selected( player, current );
		if( token.Icmp( "updatepda" ) == 0 )
		{
			Show( player, true );
		}
		else if( token.Icmp( "updatepda2" ) == 0 )
		{
			Show( player, false );
		}
		else if( token.Icmp( "playpdaaudio" ) == 0 )
		{
			const int audio = gui->State().GetInt( "listPDAAudio_sel_0", "0" );
			const idDeclAudio* log = pda != NULL && audio >= 0 && audio < pda->GetNumAudios() ? pda->GetAudioByIndex( audio ) : NULL;
			if( log != NULL && log->GetWave() != NULL )
			{
				player->PlayAudioLog( log->GetWave() );
				playing = 1;
				if( g_playLog.GetBool() )
				{
					gameLocal.Printf( "pda: playing the log %s\n", Shown( log->GetAudioName() ) );
				}
			}
		}
		else if( token.Icmp( "playpdavideo" ) == 0 )
		{
			const int video = gui->State().GetInt( "listPDAVideo_sel_0", "0" );
			if( current == 0 && video >= 0 && video < player->inventory.videos.Num() )
			{
				player->PlayVideoDisk( player->inventory.videos[video] );
				playing = 2;
				if( g_playLog.GetBool() )
				{
					gameLocal.Printf( "pda: playing the video %s\n", Shown( player->inventory.videos[video]->GetVideoName() ) );
				}
			}
		}
		else if( token.Icmp( "stoppdaaudio" ) == 0 )
		{
			player->EndAudioLog();
			playing = playing == 1 ? 0 : playing;
		}
		else if( token.Icmp( "stoppdavideo" ) == 0 )
		{
			player->EndVideoDisk();
			playing = playing == 2 ? 0 : playing;
		}
		else if( token.Icmp( "close" ) == 0 && player->objectiveSystemOpen )
		{
			player->TogglePDA();
			return;
		}
		else if( token.Icmp( "play" ) == 0 && src.ReadToken( &token ) )
		{
			// a sound, by its name, as other GUIs do
			gameSoundWorld->PlayShaderDirectly( token );
		}
	}
}

bool idGuiPda::HandleEvent( idPlayer* player, const sysEvent_t* event )
{
	if( gui == NULL )
	{
		return false;
	}
	if( event->evType == SE_KEY )
	{
		const bool down = event->evValue2 != 0;
		// the usual controls are off while it's open, so its own key closes it here
		if( idStr::Icmp( idKeyInput::GetBinding( event->evValue ), PDA_KEY ) == 0 )
		{
			if( !down )
			{
				keyHeld = false;
			}
			else if( !keyHeld )
			{
				player->TogglePDA();
			}
			return true;
		}
		if( event->evValue == K_ESCAPE || event->evValue == K_JOY2 )
		{
			if( down )
			{
				player->TogglePDA();
			}
			return true;
		}
		// function keys (screenshot, quick save) and the console stay the game's
		if( ( event->evValue >= K_F1 && event->evValue <= K_F10 ) || event->evValue == K_F11 || event->evValue == K_F12 || event->evValue == K_GRAVE )
		{
			return false;
		}
	}
	else if( event->evType == SE_MOUSE_ABSOLUTE )
	{
		// from the window's pixels to the GUI's own units: as wide as the screen, or 4:3 in the middle
		const float w = Max( 1, renderSystem->GetWidth() );
		const float h = Max( 1, renderSystem->GetHeight() );
		const float wide = SCREEN_HEIGHT * w / h;
		const float x = event->evValue * wide / w;
		gui->SetCursor( gui->IsDaedalusGui() ? x : idMath::ClampFloat( 0.0f, SCREEN_WIDTH, x - ( wide - SCREEN_WIDTH ) * 0.5f ), event->evValue2 * SCREEN_HEIGHT / h );
	}
	RunCommands( player, gui->HandleEvent( event, gameLocal.time ) );
	return true;
}

void idGuiPda::Draw( idPlayer* player )
{
	if( gui == NULL )
	{
		return;
	}
	// time passes for its animations, and timed commands come out
	sysEvent_t none;
	memset( &none, 0, sizeof( none ) );
	none.evType = SE_NONE;
	RunCommands( player, gui->HandleEvent( &none, gameLocal.time ) );
	if( !player->objectiveSystemOpen )
	{
		return;
	}
	if( ( playing == 1 && !player->IsSoundChannelPlaying( SND_CHANNEL_PDA_AUDIO ) ) || ( playing == 2 && player->GetVideoMaterial() == NULL ) )
	{
		playing = 0;
	}
	if( gui->State().GetInt( "pda_playing" ) != playing )
	{
		gui->SetStateInt( "pda_playing", playing );
		gui->StateChanged( gameLocal.time );
	}
	gui->SetAspect( ( float )renderSystem->GetWidth() / Max( 1, renderSystem->GetHeight() ), renderSystem->GetVirtualWidth(), renderSystem->GetVirtualHeight() );
	gui->Redraw( gameLocal.realClientTime );
}

void idGuiPda::Command_f( const idCmdArgs& args )
{
	idPlayer* player = gameLocal.GetLocalPlayer();
	if( player == NULL || !player->guiPda.Active() )
	{
		gameLocal.Printf( "pda: no PDA as a .gui here\n" );
		return;
	}
	idGuiPda& pda = player->guiPda;
	const char* what = args.Argv( 1 );
	if( args.Argc() == 1 )
	{
		player->TogglePDA();
	}
	else if( idStr::Icmp( what, "show" ) == 0 )
	{
		for( int i = 2; i < args.Argc(); i++ )
		{
			idStr value = pda.gui->State().GetString( args.Argv( i ) );
			value.Replace( "\t", " | " );
			value.Replace( "\n", " / " );
			gameLocal.Printf( "pda: %s = %s\n", args.Argv( i ), value.c_str() );
		}
	}
	else if( idStr::Icmp( what, "key" ) == 0 && args.Argc() == 3 )
	{
		sysEvent_t event;
		memset( &event, 0, sizeof( event ) );
		event.evType = SE_KEY;
		event.evValue = idKeyInput::StringToKeyNum( args.Argv( 2 ) );
		event.evValue2 = 1;
		player->HandleGuiEvents( &event );
		event.evValue2 = 0;
		player->HandleGuiEvents( &event );
	}
	else if( idStr::Icmp( what, "click" ) == 0 && args.Argc() == 4 && player->objectiveSystemOpen )
	{
		pda.gui->SetCursor( atof( args.Argv( 2 ) ), atof( args.Argv( 3 ) ) );
		sysEvent_t event;
		memset( &event, 0, sizeof( event ) );
		event.evType = SE_MOUSE;
		pda.HandleEvent( player, &event );
		event.evType = SE_KEY;
		event.evValue = K_MOUSE1;
		event.evValue2 = 1;
		pda.HandleEvent( player, &event );
		event.evValue2 = 0;
		pda.HandleEvent( player, &event );
	}
	else if( idStr::Icmp( what, "pick" ) == 0 && args.Argc() == 4 && player->objectiveSystemOpen )
	{
		pda.gui->SetStateString( va( "%s_sel_0", args.Argv( 2 ) ), args.Argv( 3 ) );
		pda.RunCommands( player, idStr::Icmp( args.Argv( 2 ), "listPDA" ) == 0 ? "updatepda" : "updatepda2" );
	}
	else if( idStr::Icmp( what, "do" ) == 0 && player->objectiveSystemOpen )
	{
		pda.RunCommands( player, args.Args( 2 ) );
	}
}
