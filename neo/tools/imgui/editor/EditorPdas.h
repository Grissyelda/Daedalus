/*
===========================================================================

Copyright (C) 2026 the Daedalus authors

This file is part of Daedalus, which is based on the Doom 3 BFG Edition GPL
Source Code and RBDOOM-3-BFG. It is free software: you can redistribute it
and/or modify it under the terms of the GNU General Public License as
published by the Free Software Foundation, either version 3 of the License,
or (at your option) any later version.

===========================================================================
*/


#ifndef __EDITOR_PDAS_H__
#define __EDITOR_PDAS_H__

#include "EditorProblems.h"

/*
===============================================================================

	What the player reads and hears on their PDA (Content > PDAs; decision
	record 0010, 3.9f4): PDAs people left, each with messages and audio logs;
	messages a rule sends; videos.

	All of it is one ordinary .pda file, newpdas/daedalus_pdas.pda, in the
	form DOOM 3 reads. Changes are undo steps of the open level, as changes to
	the level order are.

===============================================================================
*/

namespace DaedalusEditor
{
namespace Pdas
{

extern const char* const FILE_NAME;

struct message_t
{
	idStr		id;				// what the .pda file calls it; it never changes
	idStr		from;
	idStr		to;
	idStr		subject;
	idStr		date;
	idStr		text;
};

struct log_t
{
	idStr		id;
	idStr		name;
	idStr		sound;			// a sound shader
	idStr		info;			// the words under it
};

struct video_t
{
	idStr		id;
	idStr		name;
	idStr		material;		// one with a videoMap
	idStr		still;			// the picture before it plays
	idStr		sound;
	idStr		info;
};

struct pda_t
{
	idStr		id;
	idStr		name;			// in the list
	idStr		fullName;
	idStr		title;			// their job
	idStr		post;			// where they work
	idStr		number;
	idStr		security;		// the clearance it gives
	idStr		icon;
	idStrList	messages;		// ids
	idStrList	logs;
	idStrList	videos;
};

struct content_t
{
	idList<pda_t>		pdas;
	idList<message_t>	messages;	// the ones in a PDA, and the ones a rule sends
	idList<log_t>		logs;
	idList<video_t>		videos;
};

const content_t&	All();

// the ones in a PDA aren't for sending
bool				IsInAPda( const char* message );
// what to show for one in a card or a list: "Lockdown, from Security"
idStr				MessageWords( const char* message );
idStr				PdaWords( const char* pda );
// is there one: ours, or the game's
bool				MessageExists( const char* message );
bool				PdaExists( const char* pda );

// a new one; returns its id
idStr				AddPda( const char* name );
idStr				AddMessage( const char* pda );		// NULL: one for a rule to send
idStr				AddLog( const char* pda );
idStr				AddVideo();
bool				Remove( const char* id );			// a PDA takes its messages and logs with it
// fields by name, as the .pda file has them ("fullname", "subject", "text"...)
bool				Set( const char* id, const char* field, const char* value );

// every sound its logs and videos play
void				Sounds( idStrList& shaders );

// undo put the file back
void				FilesRestored();

void				AddProblems( const idMapFile* map, idList<Problems::problem_t>& out );

// the Content tab. Returns the id of a PDA to place in the level, when its button was pressed
idStr				Draw();
void				Select( const char* id );

void				RegisterCommands();

} // namespace Pdas
} // namespace DaedalusEditor

#endif
