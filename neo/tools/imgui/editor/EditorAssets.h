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

#ifndef __EDITOR_ASSETS_H__
#define __EDITOR_ASSETS_H__

#include "EditorProblems.h"

/*
===============================================================================

	Assets and project versions (decision record 0007)

	An asset is something of the project's own that levels use: a model brought
	in, a sound, a material made in the editor, a piece, a level. Each keeps an
	id in its own file (the .import, the settings line, the worldspawn). The
	registry is worked out from the project's files, never stored as the truth:
	what each asset is made from, and what uses it.

	A project's format is the "format" line of its project.daedalus (none: 0).
	An older project is upgraded only when asked, after a backup of every file
	the upgrade changes.

===============================================================================
*/

class idMapFile;

namespace DaedalusEditor
{
namespace Assets
{

enum kind_t
{
	ASSET_MODEL,
	ASSET_SOUND,
	ASSET_MATERIAL,
	ASSET_PIECE,
	ASSET_LEVEL,
	ASSET_KIND_COUNT
};

struct asset_t
{
	kind_t		kind = ASSET_MODEL;
	idStr		name;			// as the editor shows it: crate, door_open, rust, house, e1m1
	idStr		ref;			// as levels name it: a model path, a sound shader, a material, a piece, a level
	idStr		id;				// "" when it has none yet (an older project)
	idStr		file;			// its canonical file, relative to the project
	idStrList	madeFrom;		// a model's source file, a material's pictures
	idStrList	uses;			// "<kind>:<ref>" of the assets it uses (levels and pieces)
	ID_TIME_T	sourceTime = 0;	// models: the source's time when it was brought in (0: not known)
};

const char*		KindName( kind_t kind );			// "model", "sound"...

// a new id: 16 hex digits
idStr			NewId();

// the id on a file's settings line ("// <mark> id \"...\" ..."), or ""
idStr			IdOnLine( const char* text, const char* mark );

// work the registry out again (soon: at most every few seconds unless forced)
void			Refresh( bool force = false );
void			Invalidate();						// a file was written: the next Refresh reads again
const idList<asset_t>& All();
const asset_t*	Find( const char* nameOrRef );		// by name, ref or id
const asset_t*	FindRef( kind_t kind, const char* ref );

// the assets using this one (levels, pieces), and those it uses
void			UsedBy( const asset_t& a, idList<const asset_t*>& users );
void			Uses( const asset_t& a, idList<const asset_t*>& used );

// a name an asset had before it was renamed outside the editor: its new ref, or ""
idStr			RenamedTo( kind_t kind, const char* oldRef );

// the project's asset problems. Now (with the open level's): a copy sharing an id, a model whose
// source changed. Clean-up (with the check of every level): unused, one source brought in twice
void			Check( idList<Problems::problem_t>& out, bool cleanup );

// give the asset at this file (relative to the project) a new id, for a copy that shares one
bool			GiveNewId( const char* file, idStr& message );

// levels and pieces: worldspawn's daedalus_id, kept from the file on disk if the map lost it
void			EnsureMapId( idMapFile* map, const char* mapName );
// before a level is saved under another name: that one is a level of its own
void			ForgetMapId( idMapFile* map );

// the project: its folder (OS path) and project.daedalus; false for engine content
bool			ProjectFile( idStr& osPath );
int				CurrentFormat();					// what this editor writes
int				ProjectFormat();					// what the open project says; -1 for engine content

// what upgrading would change, in plain lines; empty when it's up to date
void			UpgradePlan( idStrList& lines );

// back up what changes to backups/<date-time>/, then upgrade; false (and nothing changed) on failure
bool			Upgrade( idStr& message );

} // namespace Assets
} // namespace DaedalusEditor

#endif
