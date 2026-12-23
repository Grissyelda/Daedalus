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

static const int PICKUP_SLOTS = 5;
static const int PICKUP_GAP = 400;			// ms between two pickups
static const int PICKUP_SHOWN = 2000;		// ms the list takes to clear
static const int TIP_SHOWN = 5000;

// text the game shows may be a language key
static const char* Shown( const char* text )
{
	return idStr::Cmpn( text, STRTABLE_ID, STRTABLE_ID_LENGTH ) == 0 ? idLocalization::GetString( text ) : text;
}

// a Daedalus GUI is as wide as the screen; a classic one keeps its 4:3 shape in the middle
static void OnScreen( idUserInterface* gui )
{
	gui->SetAspect( ( float )renderSystem->GetWidth() / Max( 1, renderSystem->GetHeight() ), renderSystem->GetVirtualWidth(), renderSystem->GetVirtualHeight() );
}

idGuiHud::idGuiHud()
{
	gui = NULL;
	cursor = NULL;
	pickupSlot = 1;
	pickupFirstTime = 0;
	pickupNextTime = 0;
	tipHideTime = 0;
	airless = false;
	powerup = false;
	audioLog = false;
	radio = false;
	bloodstone = -1;
}

void idGuiHud::Load( idPlayer* player )
{
	*this = idGuiHud();
	idStr name = gameLocal.world != NULL ? gameLocal.world->spawnArgs.GetString( "hud" ) : "";
	const bool levels = name.Length() > 0;
	if( !levels )
	{
		if( fileSystem->ReadFile( "generated/swf/hud.bswf", NULL, NULL ) > 0 || fileSystem->ReadFile( "swf/hud.swf", NULL, NULL ) > 0 )
		{
			return;		// the BFG Edition's Flash HUD
		}
		name = player->spawnArgs.GetString( "hud", "guis/hud.gui" );
		if( name.IsEmpty() || fileSystem->ReadFile( name, NULL, NULL ) <= 0 )
		{
			return;
		}
	}
	gui = uiManager->FindGui( name, true, false, true );
	if( gui == NULL )
	{
		gameLocal.Warning( "The %s HUD %s can't be read", levels ? "level's" : "game's", name.c_str() );
		return;
	}
	gui->Activate( true, gameLocal.time );
	gameLocal.Printf( "hud: the %s HUD is %s\n", levels ? "level's" : "game's", name.c_str() );

	// the crosshair is a file of its own, as in DOOM 3
	const char* cursorName = player->spawnArgs.GetString( "cursor" );
	if( cursorName[0] != '\0' && fileSystem->ReadFile( cursorName, NULL, NULL ) > 0 )
	{
		cursor = uiManager->FindGui( cursorName, true, false, true );
		if( cursor != NULL )
		{
			cursor->Activate( true, gameLocal.time );
		}
	}
}

void idGuiHud::Event( const char* name )
{
	if( gui != NULL )
	{
		gui->HandleNamedEvent( name );
	}
}

void idGuiHud::Update( idPlayer* player )
{
	if( gui == NULL )
	{
		return;
	}

	// pickups show one after another, five at most, then the list starts again
	if( pickups.Num() > 0 && gameLocal.time >= pickupNextTime )
	{
		if( pickupNextTime > 0 && gameLocal.time - pickupNextTime > PICKUP_SHOWN )
		{
			pickupSlot = 1;
		}
		if( pickupSlot == 1 )
		{
			pickupFirstTime = gameLocal.time;
		}
		gui->SetStateString( va( "itemtext%i", pickupSlot ), pickups[0].name );
		gui->HandleNamedEvent( va( "itemPickup%i", pickupSlot ) );
		if( pickups[0].icon.Length() > 0 )
		{
			gui->SetStateString( "itemicon", pickups[0].icon );
			gui->HandleNamedEvent( "invPickup" );
		}
		if( g_playLog.GetBool() )
		{
			gameLocal.Printf( "hud: picked up %s\n", pickups[0].name.c_str() );
		}
		pickups.RemoveIndex( 0 );
		pickupSlot++;
		pickupNextTime = gameLocal.time + PICKUP_GAP;
		if( pickupSlot > PICKUP_SLOTS )
		{
			pickupSlot = 1;
			pickupNextTime = Max( pickupNextTime, pickupFirstTime + PICKUP_SHOWN );
		}
	}

	if( tipHideTime > 0 && gameLocal.time >= tipHideTime )
	{
		tipHideTime = 0;
		player->HideTip();
	}

	const bool playing = player->IsSoundChannelPlaying( SND_CHANNEL_PDA_AUDIO );
	if( playing != audioLog )
	{
		audioLog = playing;
		gui->HandleNamedEvent( playing ? "audioLogUp" : "audioLogDown" );
	}
}

void idGuiHud::Draw( idPlayer* player )
{
	if( gui == NULL )
	{
		return;
	}
	OnScreen( gui );

	const idInventory& inventory = player->inventory;
	const float maxStamina = pm_stamina.GetFloat();
	gui->SetStateInt( "player_health", player->health );
	gui->SetStateInt( "player_maxhealth", inventory.maxHealth );
	gui->SetStateInt( "player_armor", inventory.armor );
	gui->SetStateInt( "player_maxarmor", inventory.maxarmor );
	gui->SetStateInt( "player_stamina", maxStamina > 0.0f ? idMath::Ftoi( 100.0f * player->stamina / maxStamina ) : 0 );
	gui->SetStateInt( "player_nostamina", maxStamina > 0.0f ? 0 : 1 );
	gui->SetStateInt( "player_hr", player->heartRate );

	idWeapon* held = player->weapon.GetEntity();
	const bool ready = held != NULL && held->IsReady() && held->AmmoAvailable() >= 0;
	const int inClip = ready ? held->AmmoInClip() : 0;
	const int available = ready ? held->AmmoAvailable() : 0;
	const int clipSize = ready ? held->ClipSize() : 0;
	gui->SetStateString( "player_ammo", ready ? ( clipSize ? va( "%i", inClip ) : "--" ) : "" );
	gui->SetStateString( "player_clips", ready ? ( clipSize ? va( "%i", available / clipSize ) : "--" ) : "" );
	gui->SetStateString( "player_totalammo", ready ? va( "%i", available - inClip ) : "" );
	gui->SetStateString( "player_allammo", ready ? va( "%i/%i", inClip, available - inClip ) : "" );
	gui->SetStateString( "player_ammo_count", ready ? va( "%i", available ) : "" );
	gui->SetStateBool( "player_ammo_empty", ready && available == 0 );
	gui->SetStateBool( "player_clip_empty", clipSize > 0 && inClip == 0 );
	gui->SetStateBool( "player_clip_low", clipSize > 0 && inClip <= held->LowAmmo() );

	if( player->weapon_bloodstone >= 0 )
	{
		const int charges = player->inventory.GetInventoryAmmoForType( idWeapon::GetAmmoNumForName( "ammo_bloodstone" ) );
		if( charges != bloodstone )
		{
			bloodstone = charges;
			gui->SetStateInt( "player_bloodstone_ammo", charges );
			gui->HandleNamedEvent( "bloodstoneAmmoUpdate" );
		}
	}

	gui->HandleNamedEvent( "updateArmorHealthAir" );
	gui->HandleNamedEvent( "updateAmmo" );

	// something just went up or down: it flashes
	if( player->healthPulse )
	{
		player->healthPulse = false;
		gui->HandleNamedEvent( "healthPulse" );
	}
	if( player->inventory.armorPulse )
	{
		player->inventory.armorPulse = false;
		gui->HandleNamedEvent( "armorPulse" );
	}
	if( player->inventory.ammoPulse )
	{
		player->inventory.ammoPulse = false;
		gui->HandleNamedEvent( "ammoPulse" );
	}
	if( player->inventory.weaponPulse )
	{
		player->inventory.weaponPulse = false;
		Weapons( player, false );
		gui->HandleNamedEvent( "weaponPulse" );
	}

	gui->StateChanged( gameLocal.time );
	gui->Redraw( gameLocal.realClientTime, true );
}

void idGuiHud::DrawCrosshair( idPlayer* player, bool targeting )
{
	if( cursor == NULL )
	{
		return;
	}
	idWeapon* held = player->weapon.GetEntity();
	const int grabbing = held != NULL ? held->GetGrabberState() : 0;
	const bool grabber = targeting && ( grabbing == 1 || grabbing == 2 );
	OnScreen( cursor );
	cursor->SetStateString( "grabbercursor", grabber ? "1" : "0" );
	cursor->SetStateString( "combatcursor", targeting && !grabber ? "1" : "0" );
	cursor->StateChanged( gameLocal.time );
	cursor->Redraw( gameLocal.realClientTime, true );
}

void idGuiHud::NewWeapon( int index )
{
	if( gui != NULL )
	{
		gui->SetStateInt( "newweapon", index );
		gui->HandleNamedEvent( "newWeapon" );
	}
}

void idGuiHud::Weapons( idPlayer* player, bool flash )
{
	if( gui == NULL )
	{
		return;
	}
	// 0: hasn't got it, 1: has it, 2: in hand
	for( int i = 0; i < MAX_WEAPONS; i++ )
	{
		int state = 0;
		if( ( player->inventory.weapons & ( 1 << i ) ) != 0 && player->spawnArgs.GetString( va( "def_weapon%d", i ) )[0] != '\0' )
		{
			state = player->GetIdealWeapon() == i ? 2 : 1;
		}
		gui->SetStateInt( va( "weapon%d", i ), state );
	}
	if( flash )
	{
		gui->HandleNamedEvent( "weaponChange" );
	}
}

void idGuiHud::Pickup( const char* name, const char* icon )
{
	if( gui != NULL && name[0] != '\0' )
	{
		pickup_t& p = pickups.Alloc();
		p.name = Shown( name );
		p.icon = icon;
	}
}

void idGuiHud::Objective( const char* title, const char* text, const idMaterial* screenshot )
{
	if( gui != NULL )
	{
		gui->SetStateString( "screenshot", screenshot != NULL ? screenshot->GetName() : "" );
		gui->SetStateString( "objectivetext", Shown( text ) );
		gui->SetStateString( "objectivetitle", Shown( title ) );
		gui->HandleNamedEvent( "newObjective" );
	}
}

void idGuiHud::ObjectiveComplete( const char* title )
{
	if( gui != NULL )
	{
		gui->SetStateString( "objectivecompletetitle", Shown( title ) );
		gui->HandleNamedEvent( "newObjectiveComplete" );
	}
}

void idGuiHud::ObjectiveHide()
{
	Event( "closeObjective" );
}

void idGuiHud::Tip( const char* title, const char* tip, bool autoHide )
{
	if( gui != NULL )
	{
		gui->SetStateString( "tip", Shown( tip ) );
		gui->SetStateString( "tiptitle", Shown( title ) );
		gui->HandleNamedEvent( "tipWindowUp" );
		tipHideTime = autoHide ? gameLocal.time + TIP_SHOWN : 0;
	}
}

void idGuiHud::TipHide()
{
	tipHideTime = 0;
	Event( "tipWindowDown" );
}

void idGuiHud::Pda( const char* name, bool security )
{
	if( gui != NULL )
	{
		gui->SetStateString( "pda_text", Shown( name ) );
		gui->SetStateString( "pda_security", security ? "1" : "0" );
		gui->HandleNamedEvent( "pdaPickup" );
	}
}

void idGuiHud::PdaSeen()
{
	Event( "pdaPickupHide" );
	Event( "videoPickupHide" );
}

void idGuiHud::Air( bool nowAirless, int percent )
{
	if( gui == NULL )
	{
		return;
	}
	gui->SetStateInt( "player_air", percent );
	if( nowAirless != airless )
	{
		airless = nowAirless;
		gui->HandleNamedEvent( airless ? "noAir" : "Air" );
	}
}

void idGuiHud::Location( const char* name )
{
	if( gui != NULL )
	{
		gui->SetStateString( "location", Shown( name ) );
	}
}

void idGuiHud::Talk( const char* name )
{
	if( gui == NULL )
	{
		return;
	}
	const bool talking = name[0] != '\0';
	gui->SetStateString( "npc", Shown( name ) );
	gui->SetStateString( "npc_action", talking ? idLocalization::GetString( "#str_02036" ) : "" );
	gui->HandleNamedEvent( talking ? "ShowNPC" : "HideNPC" );
	if( cursor != NULL )
	{
		cursor->SetStateString( "talkcursor", talking ? "1" : "0" );
	}
}

void idGuiHud::Powerup( bool on, int percent, int seconds )
{
	if( gui == NULL || ( !on && !powerup ) )
	{
		return;
	}
	gui->SetStateInt( "player_powerup", percent );
	gui->SetStateInt( "player_poweruptime", seconds );
	if( on != powerup )
	{
		powerup = on;
		gui->HandleNamedEvent( on ? "Powerup" : "noPowerup" );
	}
	gui->HandleNamedEvent( "updatePowerup" );
}

void idGuiHud::Radio( bool on )
{
	if( on != radio )
	{
		radio = on;
		Event( on ? "radioChatterUp" : "radioChatterDown" );
	}
}

void idGuiHud::Hit()
{
	if( cursor != NULL )
	{
		cursor->HandleNamedEvent( "hitTime" );
	}
}
