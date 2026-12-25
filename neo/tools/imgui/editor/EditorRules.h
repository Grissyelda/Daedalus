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

	Rules (decision record 0006, Docs/Daedalus_Rules_Vocabulary.md)

	A rule belongs to the thing that notices something: a trigger zone, a
	button, the player start (the level starts), a timer, a counter, a mover
	getting to the other end, a monster dying. When it goes off, Do these.
	Each Do is stored on that thing:

		"target" "lift_a"						a plain link: Set off lift_a, as
												DOOM 3 stores it (any target key)
		"rule1" "when triggered do hide crate1 after 2"
		"rule2" "when triggered do message - times 3 : Find the key"
												anything else: one Do per key; the
												thing ("-" for none), then its value
												after " : " (a map file can't hold
												double quotes in a value)

	Saving the level writes plain DOOM 3 machinery for the rule keys, so the
	game runs them without the editor: a helper entity per Do (a target_remove
	for Hide, a speaker for Play a sound...), a trigger_relay in front of it
	for "after", a trigger_count for "only the Nth time", and a
	"target_ruleN" key on the owner that sets them off. Helpers carry
	"rule_owner" and are named <owner>_ruleN; the editor takes them out again
	when the level opens, and makes them anew from the rule keys on every save.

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
#define KEY_RULE_STEP		"rule_step"		// the play log: count, after or do
#define KEY_RULE_DOES		"rule_does"		// the play log: the Do in words

enum doKind_t
{
	DO_SET_OFF,			// target (native)
	DO_HIDE,			// target_remove
	DO_SHOW,			// target_show
	DO_ANIMATE,			// target_daedalus_animate
	DO_LOCK,			// target_lockdoor, locked 1
	DO_UNLOCK,			// target_lockdoor, locked 0
	DO_SOUND,			// a speaker waiting to be set off
	DO_MESSAGE,			// target_message
	DO_TELEPORT,		// info_player_teleport where the thing is
	DO_HURT,			// target_damage on the player
	DO_GIVE,			// target_give: health, armor or a key
	DO_CHECKPOINT,		// target_checkpoint
	DO_OBJECTIVE,		// target_daedalus_objective
	DO_OBJECTIVE_DONE,	// the same with "done"
	DO_SEND,			// target_give_email: a message to the PDA (Understand)
	DO_LEVEL,			// target_endlevel
	DO_FADE_OUT,		// target_lightfadeout (Understand)
	DO_FADE_IN,			// target_lightfadein (Understand)
	DO_CAMERA,			// target_setkeyval: the camera a screen shows (Understand)
	DO_SET_KEY,			// target_setkeyval (Control)
	DO_SCRIPT,			// trigger_relay with call (Control)
	DO_NUM
};

// a "Go to level" that goes to whatever level comes next in the game (Content > Levels)
extern const char* const NEXT_LEVEL;

// what a Do's value is
enum argKind_t
{
	ARG_NONE,
	ARG_SOUND,			// a sound shader
	ARG_TEXT,			// words
	ARG_AMOUNT,			// little, lot, death
	ARG_LEVEL,			// a level's name, or NEXT_LEVEL
	ARG_KEYVAL,			// key;value
	ARG_FUNCTION,		// a script function
	ARG_GIVE,			// health, armor, or a key's name
	ARG_MAIL,			// a message (an email in a .pda file)
	ARG_OBJECTIVE,		// title;what to do
	ARG_DONE,			// an objective's title
	ARG_CAMERA,			// a camera's name, or "off"
	ARG_ANIM			// an animation's name, with ";loop" after it to go on for good
};

struct do_t
{
	doKind_t	kind = DO_SET_OFF;
	idStr		thing;			// the name of what it acts on ("" when it needs none)
	idStr		arg;			// its value: a sound, words, how much...
	float		after = 0.0f;	// seconds
	int			times = 0;		// only the Nth time it goes off; 0 or 1: every time
	idStr		key;			// where it's stored: "target2", "rule1"
	idVec2		at = vec2_zero;	// its place in the graph (the chain's first node)
	bool		placed = false;	// false: the graph lays it out
};

const char*		DoWord( doKind_t kind );				// "Set off", "Hide"...
const char*		DoHelp( doKind_t kind );				// a line for tooltips
const char*		DoName( doKind_t kind );				// "setoff", "hide"... as in the rule key
int				DoDepth( doKind_t kind );				// the depth (0 Create, 1 Understand, 2 Control) it's offered at
bool			DoNeedsThing( doKind_t kind );
argKind_t		DoArg( doKind_t kind );
const char*		DoDefaultArg( doKind_t kind );
const char*		HelperClass( doKind_t kind );			// what it's made into; NULL for a plain link

// the When of a thing that notices something, in plain words ("When the player walks in");
// "" for things that don't. args: the thing's keys over its type's
idStr			WhenWords( const idDict& args );

// every Do on the thing: its plain links first, then its rule keys, by key
void			Read( const idMapEntity* ent, idList<do_t>& dos );

// the text of a rule key; false if the text isn't a rule this editor knows
idStr			Format( const do_t& d );
bool			Parse( const char* text, do_t& d );

// "Hide crate1 after 2 s"
// an ARG_ANIM: the animation, and whether it loops
bool			AnimArg( const char* arg, idStr& anim );
idStr			Sentence( const do_t& d );

// what saving makes of it, for Control: "target_remove zone_a_rule1, after trigger_relay zone_a_rule1_after"
idStr			BuildsInto( const char* owner, const do_t& d );

// add, change, take away: a Set off with no wait goes in a target key, anything else in a rule key
idStr			Add( idMapEntity* ent, const do_t& d );
void			Remove( idMapEntity* ent, const do_t& d );
idStr			Replace( idMapEntity* ent, const do_t& old, const do_t& d );

// the things whose Dos act on this one: "zone_a: Set off lift_a"
void			ActingOn( const idMapFile* map, const char* name, idStrList& lines );

// saving makes the helpers (Graph::Expand, for rule keys and graph nodes alike); opening takes them out
int				Strip( idMapFile* map );

// for Graph::Expand: a helper entity, and the one that does a Do (NULL for a plain Set off)
idMapEntity*	NewHelper( idMapFile* map, const char* classname, const char* name, const idMapEntity* owner );
idMapEntity*	MakeDo( idMapFile* map, const idMapEntity* owner, const char* name, const do_t& d );
bool			IsNativeLink( const do_t& d );		// a Set off with no wait or count: a target key

// an objective's value is "title;what to do"
idStr			ObjectiveTitle( const char* arg );
idStr			ObjectiveText( const char* arg );

bool			IsRuleKey( const char* key );
bool			IsHelper( const idMapEntity* ent );

} // namespace Rules
} // namespace DaedalusEditor

#endif
