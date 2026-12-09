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

#include "EditorGraph.h"

namespace DaedalusEditor
{
namespace Graph
{

struct kindInfo_t
{
	const char*	name;		// in the key
	const char*	word;		// on the node
	const char*	help;
	group_t		group;
	int			depth;
	int			ports;		// bits of port_t
	bool		input;
};

#define PORT_BIT( port ) ( 1 << ( port ) )

static const kindInfo_t kindInfo[NODE_NUM] =
{
	{ "when",		"When",					"What this thing notices. Everything wired from it happens when it goes off",									GROUP_WHEN,		1, PORT_BIT( PORT_THEN ),					false },
	{ "wait",		"Wait",					"Waits some seconds, or a random time between two, before going on",											GROUP_FLOW,		1, PORT_BIT( PORT_THEN ),					true },
	{ "count",		"Only the Nth time",	"Goes on only the Nth time it's reached, or every Nth time",													GROUP_FLOW,		1, PORT_BIT( PORT_THEN ),					true },
	{ "once",		"Only the first time",	"Goes on the first time, and never again",																		GROUP_FLOW,		1, PORT_BIT( PORT_THEN ),					true },
	{ "all",		"When all have happened",	"Goes on once everything wired into it has happened, in any order",											GROUP_FLOW,		1, PORT_BIT( PORT_THEN ),					true },
	{ "repeat",		"Repeat",				"Goes the Each way a number of times, with a wait between, then the Done way",									GROUP_FLOW,		1, PORT_BIT( PORT_EACH ) | PORT_BIT( PORT_DONE ),	true },
	{ "turns",		"Take turns",			"Goes the next way each time: the first, then the second... then the first again",								GROUP_FLOW,		1, PORT_BIT( PORT_THEN ),					true },
	{ "random",		"Pick one at random",	"Goes one of its ways, picked at random each time",																GROUP_FLOW,		1, PORT_BIT( PORT_THEN ),					true },
	{ "has",		"If the player has",	"Goes the Yes way if the player has the item (a key card's name, for one), the No way if not",					GROUP_IF,		1, PORT_BIT( PORT_YES ) | PORT_BIT( PORT_NO ),	true },
	{ "chance",		"A chance of",			"Goes the Yes way that often in a hundred, the No way otherwise",												GROUP_IF,		1, PORT_BIT( PORT_YES ) | PORT_BIT( PORT_NO ),	true },
	{ "compare",	"If a number",			"Goes the Yes way if a level-wide number compares as asked, the No way if not",								GROUP_IF,		1, PORT_BIT( PORT_YES ) | PORT_BIT( PORT_NO ),	true },
	{ "set",		"Set a number",			"Sets a level-wide number: a score, a switch (0 or 1), how many are left",										GROUP_NUMBERS,	1, PORT_BIT( PORT_THEN ),					true },
	{ "add",		"Add to a number",		"Adds to a level-wide number (or takes away, with a minus)",													GROUP_NUMBERS,	1, PORT_BIT( PORT_THEN ),					true },
	{ "do",			"Do",					"Does one thing, as on the When / Do card. Anything wired after it happens at the same moment",				GROUP_DO,		1, PORT_BIT( PORT_THEN ),					true },
	{ "note",		"Note",					"Words on the canvas, for you. The game never sees them",														GROUP_NOTE,		1, 0,								false },
};

static const char* portNames[PORT_NUM] = { "then", "yes", "no", "each", "done" };
static const char* compareNames[CMP_NUM] = { "is", "isnt", "more", "less", "atleast", "atmost" };
static const char* compareWords[CMP_NUM] = { "is", "isn't", "is more than", "is less than", "is at least", "is at most" };
static const char* compareScript[CMP_NUM] = { "==", "!=", ">", "<", ">=", "<=" };

const char* KindName( nodeKind_t kind )
{
	return kindInfo[kind].name;
}

const char* KindWord( nodeKind_t kind )
{
	return kindInfo[kind].word;
}

const char* KindHelp( nodeKind_t kind )
{
	return kindInfo[kind].help;
}

group_t KindGroup( nodeKind_t kind )
{
	return kindInfo[kind].group;
}

int KindDepth( nodeKind_t kind )
{
	return kindInfo[kind].depth;
}

bool KindHasPort( nodeKind_t kind, port_t port )
{
	return ( kindInfo[kind].ports & PORT_BIT( port ) ) != 0;
}

bool KindTakesInput( nodeKind_t kind )
{
	return kindInfo[kind].input;
}

const char* PortWord( port_t port )
{
	return portNames[port];
}

const char* CompareWord( compare_t op )
{
	return compareWords[op];
}

int graph_t::Find( const char* id ) const
{
	for( int i = 0; i < nodes.Num(); i++ )
	{
		if( nodes[i].id.Icmp( id ) == 0 )
		{
			return i;
		}
	}
	return -1;
}

int graph_t::Inputs( const char* id ) const
{
	int count = 0;
	for( int i = 0; i < nodes.Num(); i++ )
	{
		for( int p = 0; p < PORT_NUM; p++ )
		{
			for( int o = 0; o < nodes[i].out[p].Num(); o++ )
			{
				if( nodes[i].out[p][o].Icmp( id ) == 0 )
				{
					count++;
				}
			}
		}
	}
	return count;
}

void graph_t::Disconnect( const char* id )
{
	for( int i = 0; i < nodes.Num(); i++ )
	{
		for( int p = 0; p < PORT_NUM; p++ )
		{
			for( int o = nodes[i].out[p].Num() - 1; o >= 0; o-- )
			{
				if( nodes[i].out[p][o].Icmp( id ) == 0 )
				{
					nodes[i].out[p].RemoveIndex( o );
				}
			}
		}
	}
}

static idStr Number( float value )
{
	idStr s = va( "%.2f", value );
	s.StripTrailing( '0' );
	s.StripTrailing( '.' );
	if( s == "-0" )
	{
		s = "0";
	}
	return s;
}

static const char* Ordinal( int n )
{
	return ( n % 10 == 1 && n % 100 != 11 ) ? "st" : ( n % 10 == 2 && n % 100 != 12 ) ? "nd" : ( n % 10 == 3 && n % 100 != 13 ) ? "rd" : "th";
}

idStr Sentence( const node_t& node )
{
	switch( node.kind )
	{
		case NODE_WHEN:
			return "When";
		case NODE_WAIT:
			if( node.b > node.a )
			{
				return va( "Wait %s to %s s", Number( node.a ).c_str(), Number( node.b ).c_str() );
			}
			return va( "Wait %s s", Number( node.a ).c_str() );
		case NODE_COUNT:
		{
			const int n = Max( 1, ( int )node.a );
			return va( "%s %d%s time", node.repeat ? "Every" : "Only the", n, Ordinal( n ) );
		}
		case NODE_REPEAT:
			return va( "Repeat %d times, every %s s", Max( 1, ( int )node.a ), Number( node.b ).c_str() );
		case NODE_HAS:
			return va( "If the player has %s", node.text.Length() > 0 ? node.text.c_str() : "(no item picked)" );
		case NODE_CHANCE:
			return va( "A %s%% chance", Number( node.a ).c_str() );
		case NODE_COMPARE:
			return va( "If %s %s %s", node.name.Length() > 0 ? node.name.c_str() : "(no number)", compareWords[node.op], Number( node.a ).c_str() );
		case NODE_SET:
			return va( "Set %s to %s", node.name.Length() > 0 ? node.name.c_str() : "(no number)", Number( node.a ).c_str() );
		case NODE_ADD:
			if( node.a < 0.0f )
			{
				return va( "Take %s from %s", Number( -node.a ).c_str(), node.name.Length() > 0 ? node.name.c_str() : "(no number)" );
			}
			return va( "Add %s to %s", Number( node.a ).c_str(), node.name.Length() > 0 ? node.name.c_str() : "(no number)" );
		case NODE_DO:
			return Rules::Sentence( node.act );
		case NODE_NOTE:
			return node.text;
		default:
			return kindInfo[node.kind].word;
	}
}

bool IsNative( const graph_t& graph, const node_t& node )
{
	switch( node.kind )
	{
		case NODE_WAIT:
			// DOOM 3's random_delay goes either side of the delay, and must be less than it
			return !( node.a <= 0.0f && node.b > node.a );
		case NODE_HAS:
			return node.out[PORT_NO].Num() == 0;
		case NODE_REPEAT:
		case NODE_TURNS:
		case NODE_RANDOM:
		case NODE_CHANCE:
		case NODE_COMPARE:
		case NODE_SET:
		case NODE_ADD:
			return false;
		default:
			return true;
	}
}

bool IsNodeKey( const char* key )
{
	if( idStr::Icmpn( key, "node", 4 ) != 0 || key[4] == '\0' )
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

// a map value can't hold a double quote: words go last, after " : "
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

// a number's name: letters, digits and _
static idStr NumberName( const idStr& text )
{
	idStr out;
	for( int i = 0; i < text.Length(); i++ )
	{
		const char c = text[i];
		if( ( c >= 'a' && c <= 'z' ) || ( c >= 'A' && c <= 'Z' ) || ( c >= '0' && c <= '9' ) || c == '_' )
		{
			out.Append( c );
		}
		else if( c == ' ' || c == '-' )
		{
			out.Append( '_' );
		}
	}
	return out;
}

static void AppendPorts( idStr& text, const node_t& node )
{
	for( int p = 0; p < PORT_NUM; p++ )
	{
		if( node.out[p].Num() == 0 )
		{
			continue;
		}
		text += " ";
		text += portNames[p];
		for( int o = 0; o < node.out[p].Num(); o++ )
		{
			text += " ";
			text += node.out[p][o];
		}
	}
}

idStr Format( const node_t& node )
{
	idStr text = kindInfo[node.kind].name;
	idStr value;
	switch( node.kind )
	{
		case NODE_WAIT:
			text += " ";
			text += Number( node.a );
			if( node.b > node.a )
			{
				text += " to ";
				text += Number( node.b );
			}
			break;
		case NODE_COUNT:
			text += va( " %d", Max( 1, ( int )node.a ) );
			if( node.repeat )
			{
				text += " repeat";
			}
			break;
		case NODE_REPEAT:
			text += va( " %d every %s", Max( 1, ( int )node.a ), Number( node.b ).c_str() );
			break;
		case NODE_CHANCE:
			text += " ";
			text += Number( node.a );
			break;
		case NODE_COMPARE:
			text += va( " %s %s %s", node.name.Length() > 0 ? node.name.c_str() : "-", compareNames[node.op], Number( node.a ).c_str() );
			break;
		case NODE_SET:
		case NODE_ADD:
			text += va( " %s %s", node.name.Length() > 0 ? node.name.c_str() : "-", Number( node.a ).c_str() );
			break;
		case NODE_HAS:
		case NODE_NOTE:
			value = Plain( node.text );
			break;
		case NODE_DO:
		{
			text += " ";
			text += Rules::DoName( node.act.kind );
			const idStr thing = Plain( node.act.thing );
			text += " ";
			text += thing.Length() > 0 && thing.Find( ' ' ) < 0 ? thing.c_str() : "-";
			if( Rules::DoArg( node.act.kind ) != Rules::ARG_NONE )
			{
				value = Plain( node.act.arg );
			}
			break;
		}
		default:
			break;
	}
	if( node.placed )
	{
		text += va( " at %d %d", ( int )node.at.x, ( int )node.at.y );
	}
	AppendPorts( text, node );
	if( value.Length() > 0 )
	{
		text += VALUE_MARK;
		text += value;
	}
	return text;
}

static bool ReadNumber( idLexer& src, float& value )
{
	idToken token;
	if( !src.ReadToken( &token ) )
	{
		return false;
	}
	float sign = 1.0f;
	if( token == "-" )
	{
		sign = -1.0f;
		if( !src.ReadToken( &token ) )
		{
			return false;
		}
	}
	if( token.type != TT_NUMBER )
	{
		return false;
	}
	value = sign * ( float )atof( token.c_str() );
	return true;
}

static bool ReadName( idLexer& src, idStr& name )
{
	idToken token;
	if( !src.ReadToken( &token ) )
	{
		return false;
	}
	name = token == "-" ? "" : token.c_str();
	return token == "-" || token.type == TT_NAME;
}

static int PortByName( const char* word )
{
	for( int p = 0; p < PORT_NUM; p++ )
	{
		if( idStr::Icmp( word, portNames[p] ) == 0 )
		{
			return p;
		}
	}
	return -1;
}

// "at x y" and the ports, after a node's own numbers (the When's graph key is only these)
static bool ParseTail( idLexer& src, node_t& node )
{
	idToken token;
	int port = -1;
	while( src.ReadToken( &token ) )
	{
		if( token.type == TT_NAME && token.Icmp( "at" ) == 0 )
		{
			if( !ReadNumber( src, node.at.x ) || !ReadNumber( src, node.at.y ) )
			{
				return false;
			}
			node.placed = true;
			port = -1;
			continue;
		}
		const int named = token.type == TT_NAME ? PortByName( token ) : -1;
		if( named >= 0 )
		{
			port = named;
			continue;
		}
		if( port < 0 || token.type != TT_NAME )
		{
			return false;
		}
		node.out[port].AddUnique( token );
	}
	return true;
}

static const int LEXER_FLAGS = LEXFL_NOERRORS | LEXFL_NOWARNINGS | LEXFL_ALLOWPATHNAMES | LEXFL_NOSTRINGESCAPECHARS | LEXFL_NOSTRINGCONCAT;

bool Parse( const char* fullText, node_t& node )
{
	idStr text = fullText;
	idStr value;
	const int mark = text.Find( VALUE_MARK );
	if( mark >= 0 )
	{
		value = text.Right( text.Length() - mark - idStr::Length( VALUE_MARK ) );
		value.StripLeading( ' ' );
		value.StripTrailing( ' ' );
		text = text.Left( mark );
	}
	idLexer src( text.c_str(), text.Length(), "node", LEXER_FLAGS );
	idToken token;
	if( !src.ReadToken( &token ) )
	{
		return false;
	}
	int kind = -1;
	for( int k = 1; k < NODE_NUM; k++ )
	{
		if( token.Icmp( kindInfo[k].name ) == 0 )
		{
			kind = k;
		}
	}
	if( kind < 0 )
	{
		return false;
	}
	const idStr id = node.id;
	node = node_t();
	node.id = id;
	node.kind = ( nodeKind_t )kind;
	switch( node.kind )
	{
		case NODE_WAIT:
		{
			if( !ReadNumber( src, node.a ) )
			{
				return false;
			}
			node.a = Max( 0.0f, node.a );
			node.b = node.a;
			idToken peek;
			if( src.ReadToken( &peek ) )
			{
				if( peek.Icmp( "to" ) == 0 )
				{
					if( !ReadNumber( src, node.b ) )
					{
						return false;
					}
					node.b = Max( node.a, node.b );
				}
				else
				{
					src.UnreadToken( &peek );
				}
			}
			break;
		}
		case NODE_COUNT:
		{
			if( !ReadNumber( src, node.a ) )
			{
				return false;
			}
			node.a = Max( 1.0f, node.a );
			idToken peek;
			if( src.ReadToken( &peek ) )
			{
				if( peek.Icmp( "repeat" ) == 0 )
				{
					node.repeat = true;
				}
				else
				{
					src.UnreadToken( &peek );
				}
			}
			break;
		}
		case NODE_REPEAT:
			if( !ReadNumber( src, node.a ) || !src.ReadToken( &token ) || token.Icmp( "every" ) != 0 || !ReadNumber( src, node.b ) )
			{
				return false;
			}
			node.a = Max( 1.0f, node.a );
			node.b = Max( 0.0f, node.b );
			break;
		case NODE_CHANCE:
			if( !ReadNumber( src, node.a ) )
			{
				return false;
			}
			node.a = idMath::ClampFloat( 0.0f, 100.0f, node.a );
			break;
		case NODE_COMPARE:
		{
			if( !ReadName( src, node.name ) || !src.ReadToken( &token ) )
			{
				return false;
			}
			int op = -1;
			for( int i = 0; i < CMP_NUM; i++ )
			{
				if( token.Icmp( compareNames[i] ) == 0 )
				{
					op = i;
				}
			}
			if( op < 0 || !ReadNumber( src, node.a ) )
			{
				return false;
			}
			node.op = ( compare_t )op;
			break;
		}
		case NODE_SET:
		case NODE_ADD:
			if( !ReadName( src, node.name ) || !ReadNumber( src, node.a ) )
			{
				return false;
			}
			break;
		case NODE_HAS:
		case NODE_NOTE:
			node.text = value;
			break;
		case NODE_DO:
		{
			if( !src.ReadToken( &token ) )
			{
				return false;
			}
			int doKind = -1;
			for( int i = 0; i < Rules::DO_NUM; i++ )
			{
				if( token.Icmp( Rules::DoName( ( Rules::doKind_t )i ) ) == 0 )
				{
					doKind = i;
				}
			}
			if( doKind < 0 || !ReadName( src, node.act.thing ) )
			{
				return false;
			}
			node.act.kind = ( Rules::doKind_t )doKind;
			node.act.arg = Rules::DoArg( node.act.kind ) != Rules::ARG_NONE && mark >= 0 ? value.c_str() : Rules::DoDefaultArg( node.act.kind );
			break;
		}
		default:
			break;
	}
	return ParseTail( src, node );
}

static bool StartsWith( const char* text, const char* prefix )
{
	return idStr::Icmpn( text, prefix, idStr::Length( prefix ) ) == 0;
}

void Load( const idMapEntity* ent, graph_t& graph )
{
	graph.nodes.Clear();
	graph.owner = ent->epairs.GetString( "name" );

	node_t when;
	when.id = "when";
	when.kind = NODE_WHEN;
	graph.nodes.Append( when );

	// the When's own key: its place, its wires to nodes, and places of plain links
	idStrList whenNodes;
	idStrList placeIds;
	idList<idVec2> places;
	const char* graphKey = ent->epairs.GetString( KEY_GRAPH );
	if( graphKey[0] != '\0' )
	{
		idLexer src( graphKey, idStr::Length( graphKey ), "graph", LEXER_FLAGS );
		idToken token;
		int port = -1;
		while( src.ReadToken( &token ) )
		{
			if( token.Icmp( "at" ) == 0 )
			{
				node_t& w = graph.nodes[0];
				if( ReadNumber( src, w.at.x ) && ReadNumber( src, w.at.y ) )
				{
					w.placed = true;
				}
				port = -1;
			}
			else if( token.Icmp( "place" ) == 0 )
			{
				idToken id;
				idVec2 at;
				if( src.ReadToken( &id ) && ReadNumber( src, at.x ) && ReadNumber( src, at.y ) )
				{
					placeIds.Append( id );
					places.Append( at );
				}
				port = -1;
			}
			else if( token.Icmp( "then" ) == 0 )
			{
				port = PORT_THEN;
			}
			else if( port == PORT_THEN && token.type == TT_NAME )
			{
				whenNodes.AddUnique( token );
			}
		}
	}

	// the card's lines: a chain each, When -> [Nth time] -> [wait] -> the Do
	idList<Rules::do_t> dos;
	Rules::Read( ent, dos );
	for( int i = 0; i < dos.Num(); i++ )
	{
		const Rules::do_t& d = dos[i];
		idStrList chain;
		if( d.times > 1 )
		{
			node_t count;
			count.id = d.key + ".count";
			count.kind = NODE_COUNT;
			count.a = ( float )d.times;
			graph.nodes.Append( count );
			chain.Append( count.id );
		}
		if( d.after > 0.0f )
		{
			node_t wait;
			wait.id = d.key + ".after";
			wait.kind = NODE_WAIT;
			wait.a = wait.b = d.after;
			graph.nodes.Append( wait );
			chain.Append( wait.id );
		}
		node_t act;
		act.id = d.key;
		act.kind = NODE_DO;
		act.act = d;
		act.act.at = vec2_zero;
		act.act.placed = false;
		act.act.after = 0.0f;		// the chain's own nodes have these
		act.act.times = 0;
		graph.nodes.Append( act );
		chain.Append( act.id );

		// the chain's place is its first node's; the rest follow to the right
		idVec2 at = d.at;
		bool placed = d.placed;
		const int placeIndex = placeIds.FindIndex( d.key );
		if( placeIndex >= 0 )
		{
			at = places[placeIndex];
			placed = true;
		}
		for( int c = 0; c < chain.Num(); c++ )
		{
			node_t& n = graph.nodes[graph.Find( chain[c] )];
			n.at = at + idVec2( 220.0f * c, 0.0f );
			n.placed = placed;
			if( c + 1 < chain.Num() )
			{
				n.out[PORT_THEN].Append( chain[c + 1] );
			}
		}
		graph.nodes[0].out[PORT_THEN].Append( chain[0] );
	}

	// the nodes
	for( int i = 0; i < ent->epairs.GetNumKeyVals(); i++ )
	{
		const idKeyValue* kv = ent->epairs.GetKeyVal( i );
		if( !IsNodeKey( kv->GetKey() ) )
		{
			continue;
		}
		node_t node;
		node.id = kv->GetKey();
		if( Parse( kv->GetValue(), node ) )
		{
			graph.nodes.Append( node );
		}
	}
	// node2 before node10
	for( int i = 1; i < graph.nodes.Num(); i++ )
	{
		for( int j = i; j > 1 && IsNodeKey( graph.nodes[j].id ) && IsNodeKey( graph.nodes[j - 1].id ) && atoi( graph.nodes[j].id.c_str() + 4 ) < atoi( graph.nodes[j - 1].id.c_str() + 4 ); j-- )
		{
			const node_t t = graph.nodes[j];
			graph.nodes[j] = graph.nodes[j - 1];
			graph.nodes[j - 1] = t;
		}
	}
	for( int i = 0; i < whenNodes.Num(); i++ )
	{
		if( graph.Find( whenNodes[i] ) > 0 )
		{
			graph.nodes[0].out[PORT_THEN].AddUnique( whenNodes[i] );
		}
	}
	// wires to nodes that aren't there go
	for( int i = 0; i < graph.nodes.Num(); i++ )
	{
		for( int p = 0; p < PORT_NUM; p++ )
		{
			idStrList& out = graph.nodes[i].out[p];
			for( int o = out.Num() - 1; o >= 0; o-- )
			{
				if( graph.Find( out[o] ) < 0 )
				{
					out.RemoveIndex( o );
				}
			}
		}
	}
}

static bool OnlyThen( const node_t& node )
{
	for( int p = 1; p < PORT_NUM; p++ )
	{
		if( node.out[p].Num() > 0 )
		{
			return false;
		}
	}
	return true;
}

// a chain a card can show, from one of the When's wires: [Nth time] -> [wait] -> a Do, joined to nothing else
static bool CardChain( const graph_t& graph, const char* first, idStrList& chain, Rules::do_t& d )
{
	chain.Clear();
	d = Rules::do_t();
	int index = graph.Find( first );
	if( index < 0 )
	{
		return false;
	}
	const node_t* node = &graph.nodes[index];
	if( node->kind == NODE_COUNT && !node->repeat && node->a > 1.0f && graph.Inputs( node->id ) == 1 && node->out[PORT_THEN].Num() == 1 && OnlyThen( *node ) )
	{
		d.times = ( int )node->a;
		chain.Append( node->id );
		index = graph.Find( node->out[PORT_THEN][0] );
		if( index < 0 )
		{
			return false;
		}
		node = &graph.nodes[index];
	}
	if( node->kind == NODE_WAIT && node->a > 0.0f && node->b <= node->a && graph.Inputs( node->id ) == 1 && node->out[PORT_THEN].Num() == 1 && OnlyThen( *node ) )
	{
		d.after = node->a;
		chain.Append( node->id );
		index = graph.Find( node->out[PORT_THEN][0] );
		if( index < 0 )
		{
			return false;
		}
		node = &graph.nodes[index];
	}
	if( node->kind != NODE_DO || graph.Inputs( node->id ) != 1 || node->out[PORT_THEN].Num() > 0 || !OnlyThen( *node ) )
	{
		return false;
	}
	if( Rules::DoNeedsThing( node->act.kind ) && node->act.thing.Length() == 0 )
	{
		return false;
	}
	chain.Append( node->id );
	d.kind = node->act.kind;
	d.thing = node->act.thing;
	d.arg = node->act.arg;
	d.key = node->id;
	const node_t& head = graph.nodes[graph.Find( chain[0] )];
	d.at = head.at;
	d.placed = head.placed;
	return true;
}

static idStr FreeKey( const idMapEntity* ent, const char* prefix, bool bareFirst, const idStrList& taken )
{
	idStr key = prefix;
	for( int n = bareFirst ? 0 : 1; ; n++ )
	{
		key = n == 0 ? idStr( prefix ) : idStr( va( "%s%d", prefix, n ) );
		if( ent->epairs.FindKey( key ) == NULL && taken.FindIndex( key ) < 0 )
		{
			return key;
		}
	}
}

void Store( idMapEntity* ent, const graph_t& graph )
{
	// take the old keys away: links, rule keys, node keys, the graph key
	idList<Rules::do_t> old;
	Rules::Read( ent, old );
	for( int i = 0; i < old.Num(); i++ )
	{
		ent->epairs.Delete( old[i].key );
	}
	for( int i = ent->epairs.GetNumKeyVals() - 1; i >= 0; i-- )
	{
		const idStr key = ent->epairs.GetKeyVal( i )->GetKey();
		if( IsNodeKey( key ) || key.Icmp( KEY_GRAPH ) == 0 )
		{
			ent->epairs.Delete( key );
		}
	}
	if( graph.nodes.Num() == 0 || graph.nodes[0].kind != NODE_WHEN )
	{
		return;
	}

	// the When's chains a card can show
	idList<Rules::do_t> cards;
	idStrList inCards;
	idStrList whenNodes;
	const node_t& when = graph.nodes[0];
	for( int i = 0; i < when.out[PORT_THEN].Num(); i++ )
	{
		idStrList chain;
		Rules::do_t d;
		if( CardChain( graph, when.out[PORT_THEN][i], chain, d ) )
		{
			cards.Append( d );
			inCards.Append( chain );
		}
		else
		{
			whenNodes.Append( when.out[PORT_THEN][i] );
		}
	}

	// their keys: the old one where it keeps its form, a new one otherwise
	idStrList taken;
	idList<int> needKey;
	for( int i = 0; i < cards.Num(); i++ )
	{
		Rules::do_t& d = cards[i];
		const bool native = Rules::IsNativeLink( d );
		const bool keeps = native ? StartsWith( d.key, "target" ) && d.key.Find( '.' ) < 0 && d.key.Find( '_' ) < 0 : Rules::IsRuleKey( d.key );
		if( keeps && ent->epairs.FindKey( d.key ) == NULL && taken.FindIndex( d.key ) < 0 )
		{
			taken.Append( d.key );
		}
		else
		{
			needKey.Append( i );
		}
	}
	for( int i = 0; i < needKey.Num(); i++ )
	{
		Rules::do_t& d = cards[needKey[i]];
		d.key = Rules::IsNativeLink( d ) ? FreeKey( ent, "target", true, taken ) : FreeKey( ent, "rule", false, taken );
		taken.Append( d.key );
	}

	// the other nodes keep their ids where they're node keys already
	idStrList oldIds;
	idStrList newIds;
	idList<int> rest;
	for( int i = 1; i < graph.nodes.Num(); i++ )
	{
		const node_t& node = graph.nodes[i];
		if( inCards.FindIndex( node.id ) >= 0 )
		{
			continue;
		}
		rest.Append( i );
		if( IsNodeKey( node.id ) && ent->epairs.FindKey( node.id ) == NULL && taken.FindIndex( node.id ) < 0 )
		{
			oldIds.Append( node.id );
			newIds.Append( node.id );
			taken.Append( node.id );
		}
	}
	for( int r = 0; r < rest.Num(); r++ )
	{
		const node_t& node = graph.nodes[rest[r]];
		if( oldIds.FindIndex( node.id ) < 0 )
		{
			const idStr key = FreeKey( ent, "node", false, taken );
			oldIds.Append( node.id );
			newIds.Append( key );
			taken.Append( key );
		}
	}
	auto mapped = [&]( const idStr & id ) -> idStr
	{
		const int index = oldIds.FindIndex( id );
		return index >= 0 ? newIds[index] : id;
	};

	// write
	idStr places;
	for( int i = 0; i < cards.Num(); i++ )
	{
		const Rules::do_t& d = cards[i];
		if( Rules::IsNativeLink( d ) )
		{
			ent->epairs.Set( d.key, d.thing );
			if( d.placed )
			{
				places += va( " place %s %d %d", d.key.c_str(), ( int )d.at.x, ( int )d.at.y );
			}
		}
		else
		{
			ent->epairs.Set( d.key, Rules::Format( d ) );
		}
	}
	for( int r = 0; r < rest.Num(); r++ )
	{
		node_t node = graph.nodes[rest[r]];
		for( int p = 0; p < PORT_NUM; p++ )
		{
			for( int o = 0; o < node.out[p].Num(); o++ )
			{
				node.out[p][o] = mapped( node.out[p][o] );
			}
		}
		ent->epairs.Set( mapped( node.id ), Format( node ) );
	}
	idStr graphText;
	if( when.placed )
	{
		graphText += va( "at %d %d", ( int )when.at.x, ( int )when.at.y );
	}
	if( whenNodes.Num() > 0 )
	{
		graphText += graphText.Length() > 0 ? " then" : "then";
		for( int i = 0; i < whenNodes.Num(); i++ )
		{
			graphText += " ";
			graphText += mapped( whenNodes[i] );
		}
	}
	graphText += places;
	graphText.StripLeading( ' ' );
	if( graphText.Length() > 0 )
	{
		ent->epairs.Set( KEY_GRAPH, graphText );
	}
}

bool HasNodes( const idMapEntity* ent )
{
	for( int i = 0; i < ent->epairs.GetNumKeyVals(); i++ )
	{
		if( IsNodeKey( ent->epairs.GetKeyVal( i )->GetKey() ) )
		{
			return true;
		}
	}
	return false;
}

idStr Summary( const graph_t& graph, const char* when )
{
	int steps = 0;
	for( int i = 1; i < graph.nodes.Num(); i++ )
	{
		if( graph.nodes[i].kind != NODE_NOTE )
		{
			steps++;
		}
	}
	return va( "%s: %d step%s", when, steps, steps == 1 ? "" : "s" );
}

idStr NewId( const graph_t& graph )
{
	for( int n = 1; ; n++ )
	{
		const idStr id = va( "node%d", n );
		if( graph.Find( id ) < 0 )
		{
			return id;
		}
	}
}

void Layout( graph_t& graph, bool everything )
{
	if( graph.nodes.Num() == 0 )
	{
		return;
	}
	// steps from the When, breadth first
	idList<int> column;
	column.SetNum( graph.nodes.Num() );
	for( int i = 0; i < column.Num(); i++ )
	{
		column[i] = -1;
	}
	column[0] = 0;
	idList<int> queue;
	queue.Append( 0 );
	for( int q = 0; q < queue.Num(); q++ )
	{
		const node_t& node = graph.nodes[queue[q]];
		for( int p = 0; p < PORT_NUM; p++ )
		{
			for( int o = 0; o < node.out[p].Num(); o++ )
			{
				const int next = graph.Find( node.out[p][o] );
				if( next >= 0 && column[next] < 0 )
				{
					column[next] = column[queue[q]] + 1;
					queue.Append( next );
				}
			}
		}
	}
	int last = 0;
	for( int i = 0; i < column.Num(); i++ )
	{
		last = Max( last, column[i] );
	}
	// what nothing reaches goes in a column of its own, after the rest
	idList<float> nextY;
	nextY.SetNum( last + 2 );
	for( int i = 0; i < nextY.Num(); i++ )
	{
		nextY[i] = 0.0f;
	}
	if( !everything )
	{
		// placed nodes keep their places: new ones go below them
		for( int i = 0; i < graph.nodes.Num(); i++ )
		{
			const int c = column[i] < 0 ? last + 1 : column[i];
			if( graph.nodes[i].placed )
			{
				nextY[c] = Max( nextY[c], graph.nodes[i].at.y + 110.0f );
			}
		}
	}
	for( int i = 0; i < graph.nodes.Num(); i++ )
	{
		node_t& node = graph.nodes[i];
		if( node.placed && !everything )
		{
			continue;
		}
		const int c = column[i] < 0 ? last + 1 : column[i];
		node.at = idVec2( 260.0f * c, nextY[c] );
		nextY[c] += node.kind == NODE_NOTE ? 80.0f : 110.0f;
		if( everything )
		{
			node.placed = true;
		}
	}
}

idStr BuiltName( const char* owner, const char* id )
{
	idStr name = va( "%s_%s", owner, id );
	name.Replace( ".", "_" );
	return name;
}

// a script function's name: letters, digits and _
static idStr FunctionName( const char* owner, const char* id )
{
	const idStr built = BuiltName( owner, id );
	idStr out;
	for( int i = 0; i < built.Length(); i++ )
	{
		const char c = built[i];
		out.Append( ( ( c >= 'a' && c <= 'z' ) || ( c >= 'A' && c <= 'Z' ) || ( c >= '0' && c <= '9' ) ) ? c : '_' );
	}
	if( out.Length() == 0 || ( out[0] >= '0' && out[0] <= '9' ) )
	{
		out.Insert( "n_", 0 );
	}
	return out;
}

void Numbers( const idMapFile* map, idStrList& names, idList<float>& values )
{
	names.Clear();
	values.Clear();
	if( map == NULL || map->GetNumEntities() == 0 )
	{
		return;
	}
	const idMapEntity* world = map->GetEntity( 0 );
	for( int i = 0; i < world->epairs.GetNumKeyVals(); i++ )
	{
		const idKeyValue* kv = world->epairs.GetKeyVal( i );
		if( StartsWith( kv->GetKey(), VAR_PREFIX ) && kv->GetKey().Length() > idStr::Length( VAR_PREFIX ) )
		{
			names.Append( NumberName( kv->GetKey().c_str() + idStr::Length( VAR_PREFIX ) ) );
			values.Append( ( float )atof( kv->GetValue() ) );
		}
	}
}

// what a wire into a node sets off: the thing itself for a plain Set off with nothing after it
static idStr Entry( const graph_t& graph, const node_t& node )
{
	if( node.kind == NODE_DO && Rules::IsNativeLink( node.act ) && node.out[PORT_THEN].Num() == 0 )
	{
		return node.act.thing;
	}
	return BuiltName( graph.owner, node.id );
}

static void SetTargets( idMapEntity* helper, const graph_t& graph, const idStrList& out, const char* first = NULL )
{
	int n = 0;
	if( first != NULL && first[0] != '\0' )
	{
		helper->epairs.Set( "target", first );
		n++;
	}
	for( int o = 0; o < out.Num(); o++ )
	{
		const int index = graph.Find( out[o] );
		if( index < 0 || graph.nodes[index].kind == NODE_NOTE )
		{
			continue;
		}
		const idStr entry = Entry( graph, graph.nodes[index] );
		if( entry.Length() == 0 )
		{
			continue;
		}
		helper->epairs.Set( n == 0 ? idStr( "target" ) : idStr( va( "target%d", n ) ), entry );
		n++;
	}
}

static idStr Quoted( const idStr& text )
{
	idStr out = text;
	out.Replace( "\"", "'" );
	out.Replace( "\\", "/" );
	out.Replace( "\n", " " );
	return idStr( "\"" ) + out + "\"";
}

static void ScriptLog( idStr& script, const graph_t& graph, const idStr& what, const char* indent )
{
	script += va( "%ssys.playLog( %s, %s );\n", indent, Quoted( graph.owner ).c_str(), Quoted( what ).c_str() );
}

// script: set off what a port leads to
static void ScriptOut( idStr& script, const graph_t& graph, const idStrList& out, const char* indent )
{
	for( int o = 0; o < out.Num(); o++ )
	{
		const int index = graph.Find( out[o] );
		if( index < 0 || graph.nodes[index].kind == NODE_NOTE )
		{
			continue;
		}
		const node_t& next = graph.nodes[index];
		const idStr entry = Entry( graph, next );
		if( entry.Length() == 0 )
		{
			continue;
		}
		if( entry.Icmp( BuiltName( graph.owner, next.id ) ) != 0 )
		{
			// a plain Set off: the thing itself, which has no line of its own in the play log
			ScriptLog( script, graph, Rules::Sentence( next.act ), indent );
		}
		script += va( "%ssys.trigger( sys.getEntity( %s ) );\n", indent, Quoted( entry ).c_str() );
	}
}

static void ScriptNode( idStr& script, idStr& globals, const graph_t& graph, const node_t& node )
{
	const idStr fn = FunctionName( graph.owner, node.id );
	const idStr said = Sentence( node );
	script += va( "\t// %s: %s\n", graph.owner.c_str(), said.c_str() );
	script += va( "\tvoid %s()\n\t{\n", fn.c_str() );
	switch( node.kind )
	{
		case NODE_WAIT:
			ScriptLog( script, graph, said, "\t\t" );
			script += va( "\t\tsys.wait( %s + sys.random( %s ) );\n", Number( node.a ).c_str(), Number( node.b - node.a ).c_str() );
			ScriptOut( script, graph, node.out[PORT_THEN], "\t\t" );
			break;
		case NODE_REPEAT:
		{
			const int times = Max( 1, ( int )node.a );
			script += "\t\tfloat i;\n";
			script += va( "\t\tfor( i = 0; i < %d; i++ )\n\t\t{\n", times );
			script += va( "\t\t\tsys.playLog( %s, \"Repeat: time \" + ( i + 1 ) + \" of %d\" );\n", Quoted( graph.owner ).c_str(), times );
			ScriptOut( script, graph, node.out[PORT_EACH], "\t\t\t" );
			script += va( "\t\t\tif( i < %d )\n\t\t\t{\n\t\t\t\tsys.wait( %s );\n\t\t\t}\n", times - 1, Number( node.b ).c_str() );
			script += "\t\t}\n";
			ScriptLog( script, graph, "Repeat: done", "\t\t" );
			ScriptOut( script, graph, node.out[PORT_DONE], "\t\t" );
			break;
		}
		case NODE_TURNS:
		{
			const idStr turn = "turn_" + fn;
			globals += va( "\tfloat %s;\n", turn.c_str() );
			const idStrList& ways = node.out[PORT_THEN];
			for( int w = 0; w < ways.Num(); w++ )
			{
				script += va( "\t\t%sif( %s == %d )\n\t\t{\n", w == 0 ? "" : "else ", turn.c_str(), w );
				const int index = graph.Find( ways[w] );
				ScriptLog( script, graph, va( "Take turns: way %d of %d", w + 1, ways.Num() ), "\t\t\t" );
				if( index >= 0 )
				{
					idStrList one;
					one.Append( ways[w] );
					ScriptOut( script, graph, one, "\t\t\t" );
				}
				script += "\t\t}\n";
			}
			script += va( "\t\t%s = %s + 1;\n", turn.c_str(), turn.c_str() );
			script += va( "\t\tif( %s >= %d )\n\t\t{\n\t\t\t%s = 0;\n\t\t}\n", turn.c_str(), Max( 1, ways.Num() ), turn.c_str() );
			break;
		}
		case NODE_RANDOM:
		{
			const idStrList& ways = node.out[PORT_THEN];
			script += va( "\t\tfloat r = sys.random( %d );\n", Max( 1, ways.Num() ) );
			for( int w = 0; w < ways.Num(); w++ )
			{
				script += va( "\t\t%sif( r < %d )\n\t\t{\n", w == 0 ? "" : "else ", w + 1 );
				ScriptLog( script, graph, va( "Picked way %d of %d", w + 1, ways.Num() ), "\t\t\t" );
				idStrList one;
				one.Append( ways[w] );
				ScriptOut( script, graph, one, "\t\t\t" );
				script += "\t\t}\n";
			}
			break;
		}
		case NODE_HAS:
		case NODE_CHANCE:
		case NODE_COMPARE:
		{
			idStr test;
			if( node.kind == NODE_HAS )
			{
				test = va( "sys.playerHas( %s )", Quoted( node.text ).c_str() );
			}
			else if( node.kind == NODE_CHANCE )
			{
				test = va( "sys.random( 100 ) < %s", Number( node.a ).c_str() );
			}
			else
			{
				test = va( "number_%s %s %s", NumberName( node.name ).c_str(), compareScript[node.op], Number( node.a ).c_str() );
			}
			script += va( "\t\tif( %s )\n\t\t{\n", test.c_str() );
			ScriptLog( script, graph, said + ": yes", "\t\t\t" );
			ScriptOut( script, graph, node.out[PORT_YES], "\t\t\t" );
			script += "\t\t}\n\t\telse\n\t\t{\n";
			ScriptLog( script, graph, said + ": no", "\t\t\t" );
			ScriptOut( script, graph, node.out[PORT_NO], "\t\t\t" );
			script += "\t\t}\n";
			break;
		}
		case NODE_SET:
		case NODE_ADD:
		{
			const idStr number = "number_" + NumberName( node.name );
			if( node.kind == NODE_SET )
			{
				script += va( "\t\t%s = %s;\n", number.c_str(), Number( node.a ).c_str() );
			}
			else
			{
				script += va( "\t\t%s = %s + %s;\n", number.c_str(), number.c_str(), Number( node.a ).c_str() );
			}
			const idStr now = said + ": now ";
			script += va( "\t\tsys.playLog( %s, %s + %s );\n", Quoted( graph.owner ).c_str(), Quoted( now ).c_str(), number.c_str() );
			ScriptOut( script, graph, node.out[PORT_THEN], "\t\t" );
			break;
		}
		default:
			break;
	}
	script += "\t}\n\n";
}

static bool NeedsHelper( const node_t& node )
{
	return node.kind != NODE_WHEN && node.kind != NODE_NOTE && !( node.kind == NODE_DO && Rules::IsNativeLink( node.act ) && node.out[PORT_THEN].Num() == 0 );
}

static idStr ChainKey( const node_t& node )
{
	// "rule2.after" -> "rule2"; graph nodes are their own
	const int dot = node.id.Find( '.' );
	return dot >= 0 ? node.id.Left( dot ) : node.id;
}

int Expand( idMapFile* map, idStr& script )
{
	script.Clear();
	idStr functions;
	idStr globals;
	int made = 0;
	const int count = map->GetNumEntities();
	for( int e = 0; e < count; e++ )
	{
		idMapEntity* owner = map->GetEntity( e );
		graph_t graph;
		if( owner->epairs.GetString( "name" )[0] == '\0' || Rules::IsHelper( owner ) )
		{
			continue;
		}
		Load( owner, graph );
		if( graph.nodes.Num() <= 1 )
		{
			continue;
		}
		const int firstHelper = map->GetNumEntities();

		// the When sets off the start of each wire, but plain links are its own target keys already
		const node_t& when = graph.nodes[0];
		for( int i = 0; i < when.out[PORT_THEN].Num(); i++ )
		{
			const int index = graph.Find( when.out[PORT_THEN][i] );
			const node_t& first = graph.nodes[index];
			if( !NeedsHelper( first ) && StartsWith( first.id, "target" ) )
			{
				continue;
			}
			owner->epairs.Set( idStr( "target_" ) + ChainKey( first ), Entry( graph, first ) );
		}

		for( int i = 1; i < graph.nodes.Num(); i++ )
		{
			const node_t& node = graph.nodes[i];
			if( !NeedsHelper( node ) )
			{
				continue;
			}
			// a chain from a card logs as the card's line (rule_does, below)
			const bool chain = Rules::IsRuleKey( ChainKey( node ) );
			const idStr base = BuiltName( graph.owner, node.id );
			idMapEntity* helper = NULL;
			if( !IsNative( graph, node ) )
			{
				helper = Rules::NewHelper( map, "trigger_relay", base, owner );
				helper->epairs.Set( "call", va( RULES_NAMESPACE "::%s", FunctionName( graph.owner, node.id ).c_str() ) );
				helper->epairs.SetFloat( "wait", 0.0f );
				helper->epairs.Set( KEY_RULE_STEP, "script" );
				ScriptNode( functions, globals, graph, node );
				made++;
			}
			else
			{
				switch( node.kind )
				{
					case NODE_WAIT:
					{
						helper = Rules::NewHelper( map, "trigger_relay", base, owner );
						const float delay = ( node.a + Max( node.a, node.b ) ) * 0.5f;
						helper->epairs.SetFloat( "delay", delay );
						if( node.b > node.a )
						{
							helper->epairs.SetFloat( "random_delay", ( node.b - node.a ) * 0.5f );
						}
						helper->epairs.SetFloat( "wait", 0.0f );
						helper->epairs.Set( KEY_RULE_STEP, chain ? "after" : "wait" );
						SetTargets( helper, graph, node.out[PORT_THEN] );
						break;
					}
					case NODE_COUNT:
					case NODE_ALL:
						helper = Rules::NewHelper( map, "trigger_count", base, owner );
						helper->epairs.SetInt( "count", node.kind == NODE_ALL ? Max( 1, graph.Inputs( node.id ) ) : Max( 1, ( int )node.a ) );
						if( node.repeat || node.kind == NODE_ALL )
						{
							helper->epairs.SetBool( "repeat", true );
						}
						helper->epairs.Set( KEY_RULE_STEP, "count" );
						SetTargets( helper, graph, node.out[PORT_THEN] );
						break;
					case NODE_ONCE:
						helper = Rules::NewHelper( map, "trigger_relay", base, owner );
						helper->epairs.SetFloat( "wait", -1.0f );
						helper->epairs.Set( KEY_RULE_STEP, "once" );
						SetTargets( helper, graph, node.out[PORT_THEN] );
						break;
					case NODE_HAS:
						helper = Rules::NewHelper( map, "trigger_relay", base, owner );
						helper->epairs.Set( "requires", node.text );
						helper->epairs.SetFloat( "wait", 0.0f );
						helper->epairs.Set( KEY_RULE_STEP, "has" );
						SetTargets( helper, graph, node.out[PORT_YES] );
						break;
					case NODE_DO:
						if( node.out[PORT_THEN].Num() == 0 )
						{
							helper = Rules::MakeDo( map, owner, base, node.act );
						}
						else
						{
							// a Do with more after it: a relay sets off the Do and what follows, at once
							idMapEntity* act = Rules::MakeDo( map, owner, base + "_do", node.act );
							if( act != NULL )
							{
								act->epairs.Set( KEY_RULE_NODE, node.id );
								made++;
							}
							helper = Rules::NewHelper( map, "trigger_relay", base, owner );
							helper->epairs.SetFloat( "wait", 0.0f );
							helper->epairs.Set( KEY_RULE_STEP, "pass" );
							SetTargets( helper, graph, node.out[PORT_THEN], act != NULL ? ( base + "_do" ).c_str() : node.act.thing.c_str() );
						}
						break;
					default:
						break;
				}
			}
			if( helper != NULL )
			{
				helper->epairs.Set( KEY_RULE_NODE, node.id );
				made++;
			}
		}
		for( int h = firstHelper; h < map->GetNumEntities(); h++ )
		{
			idMapEntity* helper = map->GetEntity( h );
			const char* id = helper->epairs.GetString( KEY_RULE_NODE );
			const int index = graph.Find( id );
			if( index < 0 )
			{
				continue;
			}
			const node_t& node = graph.nodes[index];
			const int chainDo = graph.Find( ChainKey( node ) );
			const bool chain = Rules::IsRuleKey( ChainKey( node ) );
			idStr text = chain && chainDo >= 0 ? Rules::Sentence( graph.nodes[chainDo].act ) : Sentence( node );
			text.Replace( "\"", "'" );
			helper->epairs.Set( KEY_RULE_DOES, text );
		}
	}

	if( functions.Length() == 0 )
	{
		return made;
	}
	// numbers and their start values
	idStrList names;
	idList<float> values;
	Numbers( map, names, values );
	idStr start;
	for( int i = 0; i < names.Num(); i++ )
	{
		globals += va( "\tfloat number_%s;\n", names[i].c_str() );
		start += va( "\t\tnumber_%s = %s;\n", names[i].c_str(), Number( values[i] ).c_str() );
	}
	// numbers a node uses without a start value start at 0
	for( int e = 0; e < count; e++ )
	{
		const idMapEntity* owner = map->GetEntity( e );
		for( int i = 0; i < owner->epairs.GetNumKeyVals(); i++ )
		{
			const idKeyValue* kv = owner->epairs.GetKeyVal( i );
			node_t node;
			if( !IsNodeKey( kv->GetKey() ) || !Parse( kv->GetValue(), node ) )
			{
				continue;
			}
			if( ( node.kind == NODE_SET || node.kind == NODE_ADD || node.kind == NODE_COMPARE ) )
			{
				const idStr name = NumberName( node.name );
				if( name.Length() > 0 && names.FindIndex( name ) < 0 )
				{
					names.Append( name );
					globals += va( "\tfloat number_%s;\n", name.c_str() );
				}
			}
		}
	}
	script += "// Made by Daedalus from the level's graphs when it was saved. Don't change it here:\n";
	script += "// it's made again on every save. Your own script goes in the level's .script file.\n\n";
	// every event the rules use is declared here too: a project of our own has no doom_events.script,
	// and declaring one again the same way over DOOM 3's is allowed
	script += "scriptEvent void wait( float time );\n";
	script += "scriptEvent void trigger( entity entityToTrigger );\n";
	script += "scriptEvent float random( float range );\n";
	script += "scriptEvent entity getEntity( string name );\n";
	script += "scriptEvent float playerHas( string item );\n";
	script += "scriptEvent void playLog( string who, string what );\n\n";
	script += "namespace " RULES_NAMESPACE "\n{\n";
	script += globals;
	script += "\n\tvoid start()\n\t{\n";
	script += start;
	script += "\t}\n\n";
	script += functions;
	script += "}\n";
	return made;
}

} // namespace Graph
} // namespace DaedalusEditor

#endif
