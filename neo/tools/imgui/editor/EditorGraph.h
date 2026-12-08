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

#ifndef __EDITOR_GRAPH_H__
#define __EDITOR_GRAPH_H__

#include "EditorRules.h"

/*
===============================================================================

	Graphs (decision record 0008, drafted in Docs/proposals/0008-graphs-draft.md)

	A thing's graph is all of its rules at once: its When, and everything the
	When leads to. The cards' keys are part of it, unchanged:

		"target2" "lamp_c"						When -> Set off lamp_c
		"rule1" "when triggered do hide crate1 after 2 times 3 at 300 40"
												When -> 3rd time -> wait 2 s -> Hide crate1

	Anything a card can't show is one key per node, on the same thing:

		"graph"  "at 0 0 then node1"			the When: its place, and the nodes it leads to
		"node1"  "chance 30 at 220 0 yes node2 no node3"
		"node2"  "do hide crate1 at 440 -40"
		"node3"  "do message - at 440 60 : Not this time"
		"node4"  "note at 0 200 : The crate puzzle"

	Level-wide numbers are on worldspawn: "var_score" "0".

	Saving builds each node into plain DOOM 3 helpers where DOOM 3 can do it
	(a trigger_relay for a wait, a trigger_count for the Nth time...), and the
	rest into maps/<level>.rules.script, one function per node, which the game
	compiles after the level's own script. Script nodes are reached through a
	trigger_relay whose "call" is their function, so every wire is a target link.

===============================================================================
*/

class idMapEntity;
class idMapFile;

namespace DaedalusEditor
{
namespace Graph
{

#define KEY_GRAPH			"graph"
#define KEY_RULE_NODE		"rule_node"		// on a helper: the node it was built from
#define VAR_PREFIX			"var_"			// on worldspawn: a level-wide number and its start value
#define RULES_NAMESPACE		"daedalus_rules"

enum nodeKind_t
{
	NODE_WHEN,			// the thing's own When
	NODE_WAIT,			// wait a, or between a and b seconds
	NODE_COUNT,			// only the Nth time (a); every Nth time with repeat
	NODE_ONCE,			// only the first time
	NODE_ALL,			// when all of its inputs have happened
	NODE_REPEAT,		// a times, every b seconds: each, then done
	NODE_TURNS,			// the next way each time
	NODE_RANDOM,		// one way at random
	NODE_HAS,			// only if the player has (text): yes, no
	NODE_CHANCE,		// a percent: yes, no
	NODE_COMPARE,		// number (name) op a: yes, no
	NODE_SET,			// number (name) = a
	NODE_ADD,			// number (name) += a
	NODE_DO,			// a Do, as on the cards
	NODE_NOTE,			// words on the canvas
	NODE_NUM
};

enum port_t
{
	PORT_THEN,			// what comes next (and every way, for Take turns and Pick one at random)
	PORT_YES,
	PORT_NO,
	PORT_EACH,			// Repeat: each time round
	PORT_DONE,			// Repeat: when it's finished
	PORT_NUM
};

enum compare_t
{
	CMP_IS,
	CMP_ISNT,
	CMP_MORE,
	CMP_LESS,
	CMP_AT_LEAST,
	CMP_AT_MOST,
	CMP_NUM
};

enum group_t
{
	GROUP_WHEN,
	GROUP_FLOW,
	GROUP_IF,
	GROUP_NUMBERS,
	GROUP_DO,
	GROUP_NOTE
};

struct node_t
{
	idStr		id;					// "when", "rule2", "rule2.count", "target1", "node3"
	nodeKind_t	kind = NODE_DO;
	float		a = 0.0f;			// its first number
	float		b = 0.0f;			// its second number
	bool		repeat = false;		// Count: every Nth time
	compare_t	op = CMP_IS;		// Compare
	idStr		name;				// a number's name (Compare, Set, Add)
	idStr		text;				// an item (Has), a note's words
	Rules::do_t	act;				// Do
	idVec2		at = vec2_zero;
	bool		placed = false;		// false: laid out by the editor
	idStrList	out[PORT_NUM];
};

struct graph_t
{
	idStr			owner;
	idList<node_t>	nodes;

	int				Find( const char* id ) const;
	int				Inputs( const char* id ) const;		// wires into it
	void			Disconnect( const char* id );		// takes away every wire into it
};

// what each kind is
const char*		KindName( nodeKind_t kind );		// in the key: "wait", "chance"...
const char*		KindWord( nodeKind_t kind );		// on the node: "Wait", "A chance of"...
const char*		KindHelp( nodeKind_t kind );
group_t			KindGroup( nodeKind_t kind );
int				KindDepth( nodeKind_t kind );		// offered from Understand (1) or Control (2)
bool			KindHasPort( nodeKind_t kind, port_t port );
bool			KindTakesInput( nodeKind_t kind );
const char*		PortWord( port_t port );			// "then", "yes"...
const char*		CompareWord( compare_t op );		// "is", "more than"...

// a node in words: "A 30% chance", "Hide crate1"
idStr			Sentence( const node_t& node );

// whether the game can do it with DOOM 3's own entities, or it needs the rules script
bool			IsNative( const graph_t& graph, const node_t& node );

// one node's line, as in its key; false if it isn't one
idStr			Format( const node_t& node );
bool			Parse( const char* text, node_t& node );

// a thing's graph from its keys (links, rule keys, node keys and the graph key)
void			Load( const idMapEntity* ent, graph_t& graph );
// and back: chains a card can show go in target and rule keys, the rest in node keys.
// Ids are kept where a node keeps its form
void			Store( idMapEntity* ent, const graph_t& graph );
// whether it has anything a card can't show; "When the player walks in: 5 steps"
bool			HasNodes( const idMapEntity* ent );
idStr			Summary( const graph_t& graph, const char* when );

// a free node id: "node4"
idStr			NewId( const graph_t& graph );
// places for nodes the editor lays out: a column per step from the When
void			Layout( graph_t& graph, bool everything );

// saving: helpers for every node, and the rules script (empty when nothing needs it)
int				Expand( idMapFile* map, idStr& script );

// the name of the function or helper a node is built into
idStr			BuiltName( const char* owner, const char* id );

// level-wide numbers: their names and start values, from worldspawn
void			Numbers( const idMapFile* map, idStrList& names, idList<float>& values );
bool			IsNodeKey( const char* key );

} // namespace Graph
} // namespace DaedalusEditor

#endif
