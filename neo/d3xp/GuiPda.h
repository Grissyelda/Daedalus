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

#ifndef __GUIPDA_H__
#define __GUIPDA_H__

/*
===============================================================================

	Daedalus: the player's PDA as a .gui (audit item A6, decision record 0010)

	The BFG code draws its PDA from Flash. DOOM 3, RoE and our own projects have
	it as a .gui: lists of PDAs, messages, audio logs and videos, the objectives
	and what's carried. The names are DOOM 3's, so its own pda.gui works unchanged:

		listPDA, listPDAEmail, listPDAAudio, listPDAVideo	the lists (listName)
		pda_name, pda_title, pda_id, pda_location, pda_icon, pda_personal
		PDASecurityClearance, PDAEmailTitle, PDAEmailText
		PDAVideoTitle, PDAVideoInfo, PDAVideoIcon, PDAVideoVid, audioLogCount
		objective1, objectivetitle1, objectivetext1, objectiveshot1 (and on)
		missionobjective, inv_count, inv_name_0, inv_icon_0, inv_text_0 (and on)
		weapon0 to weapon15

	and Daedalus's own: pda_none (no PDA yet), pda_emails, pda_videos,
	PDAEmailFrom, PDAEmailTo, PDAEmailDate, PDAAudioTitle, PDAAudioInfo,
	pda_playing (0, 1 a log, 2 a video).

	Its commands ("cmd"): updatepda, updatepda2, playpdaaudio, stoppdaaudio,
	playpdavideo, stoppdavideo, close.

	Which file: the level's "pda_gui", or else, in a game without the Flash PDA,
	the player def's "pda_gui" (guis/pda.gui), or else Daedalus's own.

===============================================================================
*/

class idPlayer;

class idGuiPda
{
public:
	idGuiPda();

	void				Load( idPlayer* player );
	bool				Active() const
	{
		return gui != NULL;
	}
	void				Open( idPlayer* player );
	void				Close( idPlayer* player );
	void				Draw( idPlayer* player );
	bool				HandleEvent( idPlayer* player, const sysEvent_t* event );	// while it's open
	void				Event( const char* name );
	// something was given or taken while it's open
	void				Changed( idPlayer* player );

	void				RunCommands( idPlayer* player, const char* commands );
	static void			Command_f( const idCmdArgs& args );		// "pda", mostly for tests

private:
	void				Show( idPlayer* player, bool anotherPda );
	void				ShowObjectives( idPlayer* player );
	void				ShowCarried( idPlayer* player );
	const idDeclPDA* 	Selected( idPlayer* player, int& index ) const;

	idUserInterface*	gui;
	bool				keyHeld;		// the key that opened it is still down
	int					playing;		// 0, 1 an audio log, 2 a video
};

#endif
