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
#ifndef __GAME_GUIHUD_H__
#define __GAME_GUIHUD_H__

/*
===============================================================================

	Daedalus: the player's HUD as a .gui (audit item A6, decision record 0010)

	The BFG code draws its HUD from Flash. DOOM 3, RoE and our own projects have
	it as a .gui, which the game tells what's happening with gui:: values and
	named events. The names are DOOM 3's, so its own hud.gui works unchanged.

	Which file: the level's "hud", or else, in a game without the Flash HUD, the
	player def's "hud" (guis/hud.gui). With none, every call here does nothing.

===============================================================================
*/

class idPlayer;

class idGuiHud
{
public:
	idGuiHud();

	void				Load( idPlayer* player );
	bool				Active() const
	{
		return gui != NULL;
	}
	void				Update( idPlayer* player );		// each game frame: pickups, tips, sounds playing
	void				Draw( idPlayer* player );
	void				DrawCrosshair( idPlayer* player, bool targeting );

	// what the game tells it
	void				NewWeapon( int index );
	void				Weapons( idPlayer* player, bool flash );
	void				Pickup( const char* name, const char* icon );
	void				Objective( const char* title, const char* text, const idMaterial* screenshot );
	void				ObjectiveComplete( const char* title );
	void				ObjectiveHide();
	void				Tip( const char* title, const char* tip, bool autoHide );
	void				TipHide();
	void				Pda( const char* name, bool security );
	void				PdaSeen();
	void				Air( bool airless, int percent );
	void				Location( const char* name );
	void				Talk( const char* name );		// "" when the player looks away
	void				Powerup( bool on, int percent, int seconds );
	void				Radio( bool on );
	void				Hit();
	void				Event( const char* name );

private:
	struct pickup_t
	{
		idStr			name;
		idStr			icon;
	};

	idUserInterface*	gui;
	idUserInterface*	cursor;
	idList<pickup_t>	pickups;
	int					pickupSlot;			// 1 to 5
	int					pickupFirstTime;	// when slot 1 was last filled
	int					pickupNextTime;
	int					tipHideTime;		// 0: it stays until hidden
	bool				airless;
	bool				powerup;
	bool				audioLog;
	bool				radio;
	int					bloodstone;
};

#endif
