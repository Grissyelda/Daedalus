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

#if defined( DAEDALUS_EDITOR )

#include "EditorRules.h"
#include "EditorView.h"		// IsLinkKey

namespace DaedalusEditor
{
namespace Rules
{

struct doInfo_t
{
	const char*	name;		// in the rule key
	const char*	word;		// on the card
	const char*	help;
	const char*	helper;		// the DOOM 3 entity that does it; NULL for a plain link
	int			depth;		// offered from Create (0), Understand (1) or Control (2)
	bool		needsThing;
	argKind_t	arg;
	const char*	defaultArg;
};

static const doInfo_t doInfo[DO_NUM] =
{
	{ "setoff",		"Set off",				"Sets it off: a mover moves, a door opens or closes, a light switches, a speaker plays, a timer starts or stops, a counter counts",	NULL,						0, true,	ARG_NONE,		"" },
	{ "hide",		"Hide",					"Hides it: out of sight, and nothing bumps into it. Show brings it back",																	"target_daedalus_hide",	0, true,	ARG_NONE,		"" },
	{ "show",		"Show",					"Brings back something hidden by a Hide, or hidden from the start (its Placement card)",								"target_daedalus_show",	0, true,	ARG_NONE,		"" },
	{ "lock",		"Lock",					"Locks a door",																					"target_lockdoor",			0, true,	ARG_NONE,		"" },
	{ "unlock",		"Unlock",				"Unlocks a door",																				"target_lockdoor",			0, true,	ARG_NONE,		"" },
	{ "sound",		"Play a sound",			"Plays a sound where this thing is",															"speaker",					0, false,	ARG_SOUND,		"" },
	{ "message",	"Show words",			"Shows words at the bottom of the screen for a few seconds",									"target_message",			0, false,	ARG_TEXT,		"" },
	{ "teleport",	"Send the player to",	"Moves the player to where a thing is, facing its way",										"info_player_teleport",		0, true,	ARG_NONE,		"" },
	{ "hurt",		"Hurt the player",		"Hurts the player a little, a lot, or to death",												"target_damage",			0, false,	ARG_AMOUNT,		"little" },
	{ "give",		"Give the player",		"Gives the player health, armor, or a key by its name",										"target_give",				0, false,	ARG_GIVE,		"health" },
	{ "checkpoint",	"Save a checkpoint",	"Saves the game here, so dying starts from this point",										"target_checkpoint",		0, false,	ARG_NONE,		"" },
	{ "level",		"Go to level",			"Ends this level and starts another",															"target_endlevel",			0, false,	ARG_LEVEL,		"" },
	{ "fadeout",	"Fade out",				"Fades a light out over a second",																"target_lightfadeout",		1, true,	ARG_NONE,		"" },
	{ "fadein",		"Fade in",				"Fades a light in over a second",																"target_lightfadein",		1, true,	ARG_NONE,		"" },
	{ "setkey",		"Change a setting",		"Changes one of a thing's settings while the game runs (key;value)",							"target_setkeyval",			2, true,	ARG_KEYVAL,		"" },
	{ "script",		"Run my script",		"Runs a function from the level's script (maps/<level>.script)",								"trigger_relay",			2, false,	ARG_FUNCTION,	"" },
};

static const char* amountWords[3][2] =
{
	{ "little",	"a little" },
	{ "lot",	"a lot" },
	{ "death",	"to death" },
};

const char* DoWord( doKind_t kind )
{
	return doInfo[kind].word;
}

const char* DoHelp( doKind_t kind )
{
	return doInfo[kind].help;
}

const char* DoName( doKind_t kind )
{
	return doInfo[kind].name;
}

int DoDepth( doKind_t kind )
{
	return doInfo[kind].depth;
}

bool DoNeedsThing( doKind_t kind )
{
	return doInfo[kind].needsThing;
}

argKind_t DoArg( doKind_t kind )
{
	return doInfo[kind].arg;
}

const char* DoDefaultArg( doKind_t kind )
{
	return doInfo[kind].defaultArg;
}

const char* HelperClass( doKind_t kind )
{
	return doInfo[kind].helper;
}

static bool StartsWith( const char* text, const char* prefix )
{
	return idStr::Icmpn( text, prefix, idStr::Length( prefix ) ) == 0;
}

idStr WhenWords( const idDict& args )
{
	const char* classname = args.GetString( "classname" );
	const char* spawnclass = args.GetString( "spawnclass" );
	if( idStr::Icmp( classname, "daedalus_button" ) == 0 )
	{
		return "When it's pressed";
	}
	if( idStr::Icmp( classname, "info_player_start" ) == 0 )
	{
		return "When the level starts";
	}
	if( idStr::Icmp( spawnclass, "idTrigger_Timer" ) == 0 )
	{
		idStr seconds = va( "%.1f", args.GetFloat( "wait", "1" ) );
		seconds.StripTrailing( '0' );
		seconds.StripTrailing( '.' );
		return va( "Every %s seconds", seconds.c_str() );
	}
	if( idStr::Icmp( spawnclass, "idTrigger_Count" ) == 0 )
	{
		return va( "When it's been set off %d times", args.GetInt( "count", "1" ) );
	}
	if( idStr::Icmp( spawnclass, "idTrigger_Multi" ) == 0 )
	{
		if( idStr::Icmp( classname, "trigger_relay" ) == 0 )
		{
			return "When it's set off";
		}
		return args.GetBool( "anyTouch" ) ? "When something walks in" : "When the player walks in";
	}
	if( args.GetBool( "targets_on_arrival" ) )
	{
		return "When it gets to the other end";
	}
	if( idStr::Icmp( spawnclass, "idDoor" ) == 0 )
	{
		return "When it opens";
	}
	if( StartsWith( spawnclass, "idAI" ) )
	{
		return "When it dies";
	}
	if( StartsWith( spawnclass, "idItem" ) || StartsWith( spawnclass, "idObjective" ) || StartsWith( spawnclass, "idPDA" ) || StartsWith( spawnclass, "idVideoCDItem" ) )
	{
		return "When it's picked up";
	}
	if( StartsWith( spawnclass, "idMoveable" ) || StartsWith( spawnclass, "idBarrel" ) || StartsWith( spawnclass, "idExplodingBarrel" ) )
	{
		return "When it's destroyed";
	}
	return "";
}

bool IsRuleKey( const char* key )
{
	if( idStr::Icmpn( key, "rule", 4 ) != 0 || key[4] == '\0' )
	{
		return false;
	}
	for( const char* c = key + 4; *c != '\0'; c++ )
	{
		if( *c < '0' || *c > '9' )
		{
			return false;
		}
	}
	return true;
}

bool IsHelper( const idMapEntity* ent )
{
	return ent->epairs.FindKey( KEY_RULE_OWNER ) != NULL;
}

// a helper's link from its owner
static bool IsHelperLinkKey( const char* key )
{
	return idStr::Icmpn( key, "target_rule", 11 ) == 0;
}

void Read( const idMapEntity* ent, idList<do_t>& dos )
{
	dos.Clear();
	for( int i = 0; i < ent->epairs.GetNumKeyVals(); i++ )
	{
		const idKeyValue* kv = ent->epairs.GetKeyVal( i );
		if( idStr::Icmpn( kv->GetKey(), "target", 6 ) == 0 && !IsHelperLinkKey( kv->GetKey() ) && IsLinkKey( kv->GetKey(), kv->GetValue() ) )
		{
			do_t d;
			d.kind = DO_SET_OFF;
			d.thing = kv->GetValue();
			d.key = kv->GetKey();
			dos.Append( d );
		}
	}
	idList<do_t> rules;
	for( int i = 0; i < ent->epairs.GetNumKeyVals(); i++ )
	{
		const idKeyValue* kv = ent->epairs.GetKeyVal( i );
		do_t d;
		if( IsRuleKey( kv->GetKey() ) && Parse( kv->GetValue(), d ) )
		{
			d.key = kv->GetKey();
			rules.Append( d );
		}
	}
	// rule2 before rule10
	for( int i = 0; i < rules.Num(); i++ )
	{
		for( int j = i + 1; j < rules.Num(); j++ )
		{
			if( atoi( rules[j].key.c_str() + 4 ) < atoi( rules[i].key.c_str() + 4 ) )
			{
				const do_t t = rules[i];
				rules[i] = rules[j];
				rules[j] = t;
			}
		}
	}
	dos.Append( rules );
}

static idStr Number( float seconds )
{
	idStr s = va( "%.2f", seconds );
	s.StripTrailing( '0' );
	s.StripTrailing( '.' );
	return s;
}

// a map file can't hold a double quote inside a key's value: the value goes last,
// after " : ", as it is (apostrophes kept, double quotes made single)
#define VALUE_MARK " : "

static idStr Plain( const idStr& text )
{
	idStr out = text;
	out.Replace( "\"", "'" );
	out.Replace( "\n", " " );
	out.Replace( "\r", " " );
	out.Replace( "\\", "/" );
	out.StripLeading( ' ' );
	out.StripTrailing( ' ' );
	return out;
}

idStr Format( const do_t& d )
{
	idStr text = "when triggered do ";
	text += doInfo[d.kind].name;
	text += " ";
	// names have no spaces; "-" when it acts on nothing
	const idStr thing = Plain( d.thing );
	text += thing.Length() > 0 && thing.Find( ' ' ) < 0 ? thing.c_str() : "-";
	if( d.after > 0.0f )
	{
		text += " after ";
		text += Number( d.after );
	}
	if( d.times > 1 )
	{
		text += va( " times %d", d.times );
	}
	const idStr arg = Plain( d.arg );
	if( doInfo[d.kind].arg != ARG_NONE && arg.Length() > 0 )
	{
		text += VALUE_MARK;
		text += arg;
	}
	return text;
}

bool Parse( const char* fullText, do_t& d )
{
	// the value, if any, is everything after the first " : "
	idStr text = fullText;
	idStr value;
	bool hasValue = false;
	const int mark = text.Find( VALUE_MARK );
	if( mark >= 0 )
	{
		value = text.Right( text.Length() - mark - idStr::Length( VALUE_MARK ) );
		value.StripLeading( ' ' );
		value.StripTrailing( ' ' );
		text = text.Left( mark );
		hasValue = true;
	}
	idLexer src( text.c_str(), text.Length(), "rule", LEXFL_NOERRORS | LEXFL_NOWARNINGS | LEXFL_ALLOWPATHNAMES | LEXFL_NOSTRINGESCAPECHARS | LEXFL_NOSTRINGCONCAT );
	idToken token;
	if( !src.ReadToken( &token ) || token.Icmp( "when" ) != 0 || !src.ReadToken( &token ) || token.Icmp( "triggered" ) != 0 )
	{
		return false;
	}
	if( !src.ReadToken( &token ) || token.Icmp( "do" ) != 0 || !src.ReadToken( &token ) )
	{
		return false;
	}
	int kind = -1;
	for( int i = 0; i < DO_NUM; i++ )
	{
		if( token.Icmp( doInfo[i].name ) == 0 )
		{
			kind = i;
		}
	}
	if( kind < 0 )
	{
		return false;
	}
	d.kind = ( doKind_t )kind;
	d.thing.Clear();
	d.arg = doInfo[kind].defaultArg;
	d.after = 0.0f;
	d.times = 0;
	int values = 0;
	while( src.ReadToken( &token ) )
	{
		if( token.type == TT_NAME && token.Icmp( "after" ) == 0 && values > 0 )
		{
			if( !src.ReadToken( &token ) || token.type != TT_NUMBER )
			{
				return false;
			}
			d.after = Max( 0.0f, ( float )atof( token.c_str() ) );
		}
		else if( token.type == TT_NAME && token.Icmp( "times" ) == 0 && values > 0 )
		{
			if( !src.ReadToken( &token ) || token.type != TT_NUMBER )
			{
				return false;
			}
			d.times = Max( 0, atoi( token.c_str() ) );
		}
		else if( token == "-" && values == 0 )
		{
			// acts on nothing
			values++;
		}
		else if( ( token.type == TT_STRING || token.type == TT_NAME ) && values < ( hasValue ? 1 : 2 ) )
		{
			// the thing, then (in the older quoted form) the value
			if( values == 0 )
			{
				d.thing = token;
			}
			else
			{
				d.arg = token;
			}
			values++;
		}
		else
		{
			return false;
		}
	}
	if( hasValue )
	{
		d.arg = value;
	}
	return values > 0 && ( !doInfo[kind].needsThing || d.thing.Length() > 0 );
}

static const char* AmountWords( const char* arg )
{
	for( int i = 0; i < 3; i++ )
	{
		if( idStr::Icmp( arg, amountWords[i][0] ) == 0 )
		{
			return amountWords[i][1];
		}
	}
	return amountWords[0][1];
}

static const char* AmountName( const char* arg )
{
	for( int i = 0; i < 3; i++ )
	{
		if( idStr::Icmp( arg, amountWords[i][0] ) == 0 )
		{
			return amountWords[i][0];
		}
	}
	return amountWords[0][0];
}

idStr Sentence( const do_t& d )
{
	idStr text = doInfo[d.kind].word;
	switch( doInfo[d.kind].arg )
	{
		case ARG_SOUND:
		{
			idStr sound = d.arg;
			if( sound.IcmpPrefix( "imported/" ) == 0 )
			{
				sound = sound.Right( sound.Length() - 9 );
			}
			text += ": ";
			text += sound.Length() > 0 ? sound.c_str() : "(none picked)";
			break;
		}
		case ARG_TEXT:
			text += ": \"";
			text += d.arg;
			text += "\"";
			break;
		case ARG_AMOUNT:
			text += " ";
			text += AmountWords( d.arg );
			break;
		case ARG_LEVEL:
			text += ": ";
			text += d.arg.Length() > 0 ? d.arg.c_str() : "(none picked)";
			break;
		case ARG_KEYVAL:
		{
			text += " of ";
			text += d.thing;
			const int semi = d.arg.Find( ';' );
			if( semi > 0 )
			{
				text += ": ";
				text += d.arg.Left( semi );
				text += " = ";
				text += d.arg.Right( d.arg.Length() - semi - 1 );
			}
			break;
		}
		case ARG_FUNCTION:
			text += ": ";
			text += d.arg;
			break;
		case ARG_GIVE:
			text += " ";
			text += d.arg.Icmp( "health" ) == 0 ? "health" : d.arg.Icmp( "armor" ) == 0 ? "armor" : d.arg.c_str();
			break;
		default:
			break;
	}
	if( doInfo[d.kind].needsThing && doInfo[d.kind].arg != ARG_KEYVAL )
	{
		text += " ";
		text += d.thing;
	}
	if( d.after > 0.0f )
	{
		text += " after ";
		text += Number( d.after );
		text += " s";
	}
	if( d.times > 1 )
	{
		text += va( ", only the %d%s time", d.times, ( d.times % 10 == 2 && d.times % 100 != 12 ) ? "nd" : ( d.times % 10 == 3 && d.times % 100 != 13 ) ? "rd" : "th" );
	}
	return text;
}

static bool NativeForm( const do_t& d )
{
	return d.kind == DO_SET_OFF && d.after <= 0.0f && d.times <= 1;
}

idStr BuildsInto( const char* owner, const do_t& d )
{
	if( NativeForm( d ) )
	{
		return va( "%s, as DOOM 3 stores it", d.key.c_str() );
	}
	const idStr base = idStr( owner ) + "_" + d.key;
	idStr text;
	if( d.times > 1 )
	{
		text += va( "trigger_count %s_count (%d), then ", base.c_str(), d.times );
	}
	if( d.after > 0.0f )
	{
		text += va( "trigger_relay %s_after (%s s), then ", base.c_str(), Number( d.after ).c_str() );
	}
	if( doInfo[d.kind].helper != NULL )
	{
		text += va( "%s %s", doInfo[d.kind].helper, base.c_str() );
	}
	else
	{
		text += d.thing;
	}
	return text;
}

idStr Add( idMapEntity* ent, const do_t& d )
{
	idStr key;
	if( NativeForm( d ) )
	{
		key = "target";
		for( int n = 1; ent->epairs.FindKey( key ) != NULL; n++ )
		{
			key = va( "target%d", n );
		}
		ent->epairs.Set( key, d.thing );
		return key;
	}
	for( int n = 1; ; n++ )
	{
		key = va( "rule%d", n );
		if( ent->epairs.FindKey( key ) == NULL )
		{
			break;
		}
	}
	ent->epairs.Set( key, Format( d ) );
	return key;
}

void Remove( idMapEntity* ent, const do_t& d )
{
	if( d.key.Length() > 0 )
	{
		ent->epairs.Delete( d.key );
	}
}

idStr Replace( idMapEntity* ent, const do_t& old, const do_t& d )
{
	// a change that keeps the form keeps the key, so the order on the card stays
	if( NativeForm( old ) == NativeForm( d ) && old.key.Length() > 0 )
	{
		ent->epairs.Set( old.key, NativeForm( d ) ? d.thing : Format( d ) );
		return old.key;
	}
	Remove( ent, old );
	return Add( ent, d );
}

void ActingOn( const idMapFile* map, const char* name, idStrList& lines )
{
	lines.Clear();
	if( name == NULL || name[0] == '\0' )
	{
		return;
	}
	idList<do_t> dos;
	for( int e = 0; e < map->GetNumEntities(); e++ )
	{
		const idMapEntity* ent = map->GetEntity( e );
		Read( ent, dos );
		for( int i = 0; i < dos.Num(); i++ )
		{
			if( dos[i].thing.Icmp( name ) == 0 )
			{
				lines.Append( va( "%s: %s", ent->epairs.GetString( "name" ), Sentence( dos[i] ).c_str() ) );
			}
		}
	}
}

static const idMapEntity* FindByName( const idMapFile* map, const char* name )
{
	for( int e = 0; e < map->GetNumEntities(); e++ )
	{
		if( idStr::Icmp( map->GetEntity( e )->epairs.GetString( "name" ), name ) == 0 )
		{
			return map->GetEntity( e );
		}
	}
	return NULL;
}

static idMapEntity* NewHelper( idMapFile* map, const char* classname, const char* name, const idMapEntity* owner )
{
	idMapEntity* helper = new( TAG_SYSTEM ) idMapEntity();
	helper->epairs.Set( "classname", classname );
	helper->epairs.Set( "name", name );
	helper->epairs.Set( "origin", owner->epairs.GetString( "origin", "0 0 0" ) );
	helper->epairs.Set( KEY_RULE_OWNER, owner->epairs.GetString( "name" ) );
	map->AddEntity( helper );
	return helper;
}

// the helper that does the Do; returns what the chain in front of it sets off
static idStr MakeAction( idMapFile* map, const idMapEntity* owner, const idStr& base, const do_t& d, int& made )
{
	if( doInfo[d.kind].helper == NULL )
	{
		return d.thing;
	}
	idMapEntity* action = NewHelper( map, doInfo[d.kind].helper, base, owner );
	action->epairs.Set( KEY_RULE_STEP, "do" );
	made++;
	switch( d.kind )
	{
		case DO_LOCK:
		case DO_UNLOCK:
			action->epairs.Set( "target", d.thing );
			action->epairs.SetInt( "locked", d.kind == DO_LOCK ? 1 : 0 );
			break;
		case DO_FADE_IN:
		case DO_FADE_OUT:
			action->epairs.Set( "target", d.thing );
			action->epairs.SetFloat( "fadetime", 1.0f );
			break;
		case DO_SOUND:
			action->epairs.Set( "s_shader", d.arg );
			action->epairs.SetBool( "s_waitfortrigger", true );
			break;
		case DO_MESSAGE:
			action->epairs.Set( "text", d.arg );
			break;
		case DO_TELEPORT:
		{
			// the player goes where the thing is, standing on what it stands on
			const idMapEntity* place = FindByName( map, d.thing );
			if( place != NULL )
			{
				action->epairs.Set( "origin", place->epairs.GetString( "origin", "0 0 0" ) );
				action->epairs.Set( "angle", place->epairs.GetString( "angle", "0" ) );
			}
			break;
		}
		case DO_HURT:
			action->epairs.Set( "target", "player1" );
			action->epairs.Set( "def_damage", va( "damage_daedalus_%s", AmountName( d.arg ) ) );
			break;
		case DO_LEVEL:
			action->epairs.Set( "nextMap", d.arg );
			break;
		case DO_GIVE:
			if( d.arg.Icmp( "health" ) == 0 || d.arg.Icmp( "armor" ) == 0 )
			{
				action->epairs.Set( "item", va( "daedalus_%s", d.arg.c_str() ) );
			}
			else
			{
				// a key, by its name
				action->epairs.Set( "item", "daedalus_key" );
				action->epairs.Set( "give_inv_name", d.arg );
			}
			break;
		case DO_SET_KEY:
			action->epairs.Set( "target", d.thing );
			action->epairs.Set( "keyval", d.arg );
			break;
		case DO_SCRIPT:
			action->epairs.Set( "call", d.arg );
			action->epairs.SetFloat( "wait", 0.0f );
			break;
		default:
			action->epairs.Set( "target", d.thing );
			break;
	}
	return base;
}

int Expand( idMapFile* map )
{
	int made = 0;
	const int count = map->GetNumEntities();
	for( int e = 0; e < count; e++ )
	{
		idMapEntity* owner = map->GetEntity( e );
		const idStr ownerName = owner->epairs.GetString( "name" );
		if( ownerName.Length() == 0 || IsHelper( owner ) )
		{
			continue;
		}
		// the rule keys first: adding the target_rule keys changes the owner's key list
		idStrList keys;
		for( int i = 0; i < owner->epairs.GetNumKeyVals(); i++ )
		{
			if( IsRuleKey( owner->epairs.GetKeyVal( i )->GetKey() ) )
			{
				keys.Append( owner->epairs.GetKeyVal( i )->GetKey() );
			}
		}
		for( int i = 0; i < keys.Num(); i++ )
		{
			do_t d;
			if( !Parse( owner->epairs.GetString( keys[i] ), d ) )
			{
				continue;
			}
			const idStr base = ownerName + "_" + keys[i];
			// what the play log says when it goes off: the Do alone, the wait and count said apart
			do_t plain = d;
			plain.after = 0.0f;
			plain.times = 0;
			// (a map value can't hold double quotes)
			idStr does = Sentence( plain );
			does.Replace( "\"", "'" );
			const int firstHelper = map->GetNumEntities();
			// owner -> [counter] -> [wait] -> the Do
			idStr first = MakeAction( map, owner, base, d, made );
			if( d.after > 0.0f )
			{
				const idStr relayName = base + "_after";
				idMapEntity* relay = NewHelper( map, "trigger_relay", relayName, owner );
				relay->epairs.Set( "target", first );
				relay->epairs.SetFloat( "delay", d.after );
				relay->epairs.SetFloat( "wait", 0.0f );
				relay->epairs.Set( KEY_RULE_STEP, "after" );
				first = relayName;
				made++;
			}
			if( d.times > 1 )
			{
				const idStr countName = base + "_count";
				idMapEntity* counter = NewHelper( map, "trigger_count", countName, owner );
				counter->epairs.Set( "target", first );
				counter->epairs.SetInt( "count", d.times );
				counter->epairs.Set( KEY_RULE_STEP, "count" );
				first = countName;
				made++;
			}
			for( int h = firstHelper; h < map->GetNumEntities(); h++ )
			{
				map->GetEntity( h )->epairs.Set( KEY_RULE_DOES, does );
			}
			if( first.Length() > 0 )
			{
				owner->epairs.Set( idStr( "target_" ) + keys[i], first );
			}
		}
	}
	return made;
}

int Strip( idMapFile* map )
{
	int removed = 0;
	for( int e = map->GetNumEntities() - 1; e >= 0; e-- )
	{
		idMapEntity* ent = map->GetEntity( e );
		if( IsHelper( ent ) )
		{
			map->RemoveEntity( ent );
			removed++;
			continue;
		}
		for( int i = ent->epairs.GetNumKeyVals() - 1; i >= 0; i-- )
		{
			const idStr key = ent->epairs.GetKeyVal( i )->GetKey();
			if( IsHelperLinkKey( key ) )
			{
				ent->epairs.Delete( key );
			}
		}
	}
	return removed;
}

} // namespace Rules
} // namespace DaedalusEditor

#endif
