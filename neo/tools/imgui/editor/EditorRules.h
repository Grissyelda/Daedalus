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

#ifndef __EDITOR_RULES_H__
#define __EDITOR_RULES_H__

/*
===============================================================================

	Rules (decision record 0006)

	A rule belongs to the thing that notices something (a trigger zone, a
	button): When it goes off, Do these. Each Do is stored on that thing:

		"target" "lift_a"						a plain link: Set off lift_a, as
												DOOM 3 stores it (any target key)
		"rule1" "when triggered do hide crate1 after 2"
												anything else: one Do per key

	Saving the level writes plain DOOM 3 machinery for the rule keys, so the
	game needs no Daedalus code to run them: a helper entity per Do (a
	target_remove for Hide, a target_show for Show...), a trigger_relay in
	front of it for "after", and a "target_ruleN" key on the owner that sets
	them off. Helpers carry "rule_owner" and are named <owner>_ruleN; the
	editor takes them out again when the level opens, and makes them anew
	from the rule keys on every save.

===============================================================================
*/

class idMapEntity;
class idMapFile;
class idDict;

namespace DaedalusEditor
{
namespace Rules
{

#define KEY_RULE_OWNER		"rule_owner"

enum doKind_t
{
	DO_SET_OFF,			// target (native)
	DO_HIDE,			// target_remove
	DO_SHOW,			// target_show
	DO_LOCK,			// target_lockdoor, locked 1
	DO_UNLOCK,			// target_lockdoor, locked 0
	DO_FADE_OUT,		// target_lightfadeout
	DO_FADE_IN,			// target_lightfadein
	DO_NUM
};

struct do_t
{
	doKind_t	kind = DO_SET_OFF;
	idStr		thing;			// the name of what it acts on
	float		after = 0.0f;	// seconds
	idStr		key;			// where it's stored: "target2", "rule1"
};

const char*		DoWord( doKind_t kind );				// "Set off", "Hide"...
const char*		DoHelp( doKind_t kind );				// a line for tooltips
const char*		DoName( doKind_t kind );				// "setoff", "hide"... as in the rule key

// the When of a thing that notices something, in plain words; NULL for things that don't
const char*		WhenWords( const idDict& args );

// every Do on the thing: its plain links first, then its rule keys, by key
void			Read( const idMapEntity* ent, idList<do_t>& dos );

// the text of a rule key; false if the text isn't a rule this editor knows
idStr			Format( const do_t& d );
bool			Parse( const char* text, do_t& d );

// "Hide crate1 after 2 s"
idStr			Sentence( const do_t& d );

// add, change, take away: a Set off with no wait goes in a target key, anything else in a rule key
idStr			Add( idMapEntity* ent, const do_t& d );
void			Remove( idMapEntity* ent, const do_t& d );
idStr			Replace( idMapEntity* ent, const do_t& old, const do_t& d );

// saving: helper entities and target_rule keys made from the rule keys, then taken out again
int				Expand( idMapFile* map );
int				Strip( idMapFile* map );

bool			IsRuleKey( const char* key );
bool			IsHelper( const idMapEntity* ent );

} // namespace Rules
} // namespace DaedalusEditor

#endif
