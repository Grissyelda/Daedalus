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
};

static const doInfo_t doInfo[DO_NUM] =
{
	{ "setoff",		"Set off",		"Sets it off: a mover moves, a door opens or closes, a light switches, a speaker plays",	NULL },
	{ "hide",		"Hide",			"Takes it out of the level",																"target_remove" },
	{ "show",		"Show",			"Brings back something that starts hidden",												"target_show" },
	{ "lock",		"Lock",			"Locks a door",																			"target_lockdoor" },
	{ "unlock",		"Unlock",		"Unlocks a door",																		"target_lockdoor" },
	{ "fadeout",	"Fade out",		"Fades a light out over a second",														"target_lightfadeout" },
	{ "fadein",		"Fade in",		"Fades a light in over a second",														"target_lightfadein" },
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

const char* WhenWords( const idDict& args )
{
	if( idStr::Icmp( args.GetString( "classname" ), "daedalus_button" ) == 0 )
	{
		return "When it's pressed";
	}
	if( idStr::Icmp( args.GetString( "spawnclass" ), "idTrigger_Multi" ) == 0 )
	{
		return args.GetBool( "anyTouch" ) ? "When something walks in" : "When the player walks in";
	}
	return NULL;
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

idStr Format( const do_t& d )
{
	idStr text = va( "when triggered do %s %s", doInfo[d.kind].name, d.thing.c_str() );
	if( d.after > 0.0f )
	{
		text += va( " after %s", Number( d.after ).c_str() );
	}
	return text;
}

bool Parse( const char* text, do_t& d )
{
	idLexer src( text, idStr::Length( text ), "rule", LEXFL_NOERRORS | LEXFL_NOWARNINGS | LEXFL_ALLOWPATHNAMES | LEXFL_ONLYSTRINGS );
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
	if( kind < 0 || !src.ReadToken( &token ) )
	{
		return false;
	}
	d.kind = ( doKind_t )kind;
	d.thing = token;
	d.after = 0.0f;
	while( src.ReadToken( &token ) )
	{
		if( token.Icmp( "after" ) == 0 && src.ReadToken( &token ) )
		{
			d.after = Max( 0.0f, ( float )atof( token ) );
		}
		else
		{
			return false;
		}
	}
	return true;
}

idStr Sentence( const do_t& d )
{
	idStr text = va( "%s %s", doInfo[d.kind].word, d.thing.c_str() );
	if( d.after > 0.0f )
	{
		text += va( " after %s s", Number( d.after ).c_str() );
	}
	return text;
}

static bool NativeForm( const do_t& d )
{
	return d.kind == DO_SET_OFF && d.after <= 0.0f;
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
			const idStr base = va( "%s_%s", ownerName.c_str(), keys[i].c_str() );
			idStr first = d.thing;	// what the owner sets off
			if( doInfo[d.kind].helper != NULL )
			{
				idMapEntity* action = NewHelper( map, doInfo[d.kind].helper, base, owner );
				action->epairs.Set( "target", d.thing );
				if( d.kind == DO_LOCK || d.kind == DO_UNLOCK )
				{
					action->epairs.SetInt( "locked", d.kind == DO_LOCK ? 1 : 0 );
				}
				if( d.kind == DO_FADE_IN || d.kind == DO_FADE_OUT )
				{
					action->epairs.SetFloat( "fadetime", 1.0f );
				}
				first = base;
				made++;
			}
			if( d.after > 0.0f )
			{
				const idStr relayName = base + "_after";
				idMapEntity* relay = NewHelper( map, "trigger_relay", relayName, owner );
				relay->epairs.Set( "target", first );
				relay->epairs.SetFloat( "delay", d.after );
				relay->epairs.SetFloat( "wait", 0.0f );
				first = relayName;
				made++;
			}
			owner->epairs.Set( va( "target_%s", keys[i].c_str() ), first );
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
