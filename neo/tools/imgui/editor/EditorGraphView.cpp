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

#include "EditorGraphView.h"
#include "EditorDocument.h"
#include "EditorTheme.h"
#include "EditorIcons.h"
#include "../../../libs/imgui/imgui_internal.h"

namespace DaedalusEditor
{
namespace GraphView
{

using namespace Graph;

/*
===============================================================================

	State

===============================================================================
*/

enum drag_t
{
	DRAG_NONE,
	DRAG_PAN,
	DRAG_NODES,
	DRAG_BOX,
	DRAG_WIRE,			// from an output, looking for an input
	DRAG_WIRE_BACK,		// a wire picked up by its input end, looking for an input
	DRAG_MINIMAP
};

struct wireRef_t
{
	idStr		from;
	int			port = -1;
	idStr		to;
	bool		IsSet() const
	{
		return port >= 0;
	}
};

struct pulse_t
{
	idStr		owner;
	idStr		node;
	int			time;
};

static hooks_t			hooks = {};

static idStr			owner;				// whose graph it is
static bool				pinned = false;		// false: it follows the selection
static graph_t			graph;
static int				loadedRevision = -1;
static idStr			loadedOwner;
static bool				dirtyPlaces = false;	// nodes moved, not yet written

static ImVec2			pan( 60.0f, 60.0f );
static float			zoom = 1.0f;
static bool				frameNext = true;

static idStrList		selected;
static wireRef_t		selectedWire;
static drag_t			drag = DRAG_NONE;
static ImVec2			dragStart;
static wireRef_t		dragWire;			// the wire being drawn or carried
static idVec2			addAt;				// where the Add menu puts a node, in graph units
static wireRef_t		addWire;			// and what it wires the new node to
static bool				focused = false;
static bool				showMinimap = true;
static bool				showDetails = true;
static char				addSearch[64];

static idList<pulse_t>	pulses;

// the things whose rules act on this one, drawn left of the When (not part of its graph)
struct ghost_t
{
	idStr		thing;
	idStr		does;			// "Set off lift_a"
};
static idList<ghost_t>	ghosts;

// the whole level: every thing with rules, and what each acts on
struct levelBox_t
{
	idStr		thing;
	idStr		when;			// its When in words, or "" for a thing only acted on
	int			steps = 0;
	idVec2		at;
	idStrList	acts;			// the things its rules act on
};
static bool				showScript = false;		// Control: the level's rules script
static idStr			scriptText;
static int				scriptRevision = -1;
static bool				levelView = false;
static idList<levelBox_t>	levelBoxes;
static int				levelRevision = -1;

static const float		NODE_WIDTH = 210.0f;
static const float		HEADER = 24.0f;
static const float		PORT_ROW = 20.0f;
static const float		PIN = 6.0f;
static const float		GRID = 20.0f;

void SetHooks( const hooks_t& h )
{
	hooks = h;
}

void Open( const char* name )
{
	owner = name;
	pinned = true;
	frameNext = true;
	selected.Clear();
	selectedWire = wireRef_t();
}

void Pulse( const char* who, const char* nodeId )
{
	pulse_t p;
	p.owner = who;
	p.node = nodeId;
	p.time = Sys_Milliseconds();
	pulses.Append( p );
	if( pulses.Num() > 64 )
	{
		pulses.RemoveIndex( 0 );
	}
}

bool HasFocus()
{
	return focused;
}

static void BuildLevel();

void ShowLevel()
{
	levelView = true;
	BuildLevel();
}

int LevelThings()
{
	int count = 0;
	for( int i = 0; i < levelBoxes.Num(); i++ )
	{
		if( levelBoxes[i].steps > 0 )
		{
			count++;
		}
	}
	return count;
}

/*
===============================================================================

	The thing and its graph

===============================================================================
*/

static int FindThing( const char* name )
{
	idMapFile* map = document.Map();
	if( map == NULL || name == NULL || name[0] == '\0' )
	{
		return -1;
	}
	for( int e = 0; e < map->GetNumEntities(); e++ )
	{
		if( idStr::Icmp( map->GetEntity( e )->epairs.GetString( "name" ), name ) == 0 )
		{
			return e;
		}
	}
	return -1;
}

static idMapEntity* Owner()
{
	const int index = FindThing( owner );
	return index >= 0 ? document.Map()->GetEntity( index ) : NULL;
}

static idStr WhenOf( const idMapEntity* ent )
{
	idDict args;
	const idDeclEntityDef* def = static_cast<const idDeclEntityDef*>( declManager->FindType( DECL_ENTITYDEF, ent->epairs.GetString( "classname" ), false ) );
	if( def != NULL )
	{
		args.Copy( def->dict );
	}
	args.Copy( ent->epairs );
	return Rules::WhenWords( args );
}

// every thing whose rules act on 'name', and what they do to it
static void FindGhosts( const char* name )
{
	ghosts.Clear();
	idMapFile* map = document.Map();
	for( int e = 0; map != NULL && e < map->GetNumEntities(); e++ )
	{
		const idMapEntity* other = map->GetEntity( e );
		const char* otherName = other->epairs.GetString( "name" );
		if( otherName[0] == '\0' || idStr::Icmp( otherName, name ) == 0 || Rules::IsHelper( other ) )
		{
			continue;
		}
		graph_t g;
		Load( other, g );
		for( int i = 1; i < g.nodes.Num(); i++ )
		{
			const node_t& n = g.nodes[i];
			if( n.kind == NODE_DO && n.act.thing.Icmp( name ) == 0 )
			{
				ghost_t ghost;
				ghost.thing = otherName;
				ghost.does = Rules::Sentence( n.act );
				ghosts.Append( ghost );
			}
		}
	}
}

static void Reload()
{
	idMapEntity* ent = Owner();
	if( ent == NULL )
	{
		graph = graph_t();
		loadedRevision = document.Revision();
		loadedOwner = owner;
		return;
	}
	Load( ent, graph );
	Layout( graph, false );
	FindGhosts( owner );
	loadedRevision = document.Revision();
	if( loadedOwner.Icmp( owner ) != 0 )
	{
		frameNext = true;
		selected.Clear();
		selectedWire = wireRef_t();
	}
	loadedOwner = owner;
	dirtyPlaces = false;
	// what's selected may have gone
	for( int i = selected.Num() - 1; i >= 0; i-- )
	{
		if( graph.Find( selected[i] ) < 0 )
		{
			selected.RemoveIndex( i );
		}
	}
}

// writes the graph back to the thing's keys, as one undo step
static void Commit( const char* label )
{
	idMapEntity* ent = Owner();
	if( ent == NULL )
	{
		return;
	}
	document.BeginChange( label );
	if( hooks.ensureName != NULL )
	{
		hooks.ensureName( ent );
	}
	graph.owner = ent->epairs.GetString( "name" );
	Store( ent, graph );
	document.EndChange();
	owner = graph.owner;
	Reload();
}

// the nodes of one card line move together: its place is its first node's
static idStr ChainOf( const idStr& id )
{
	const int dot = id.Find( '.' );
	if( dot >= 0 )
	{
		return id.Left( dot );
	}
	return Rules::IsRuleKey( id ) || ( id.IcmpPrefix( "target" ) == 0 ) ? id : idStr();
}

static void SelectChains()
{
	const int count = selected.Num();
	for( int i = 0; i < count; i++ )
	{
		const idStr chain = ChainOf( selected[i] );
		if( chain.Length() == 0 )
		{
			continue;
		}
		for( int n = 0; n < graph.nodes.Num(); n++ )
		{
			if( ChainOf( graph.nodes[n].id ).Icmp( chain ) == 0 )
			{
				selected.AddUnique( graph.nodes[n].id );
			}
		}
	}
}

/*
===============================================================================

	Geometry: graph units to the screen and back

===============================================================================
*/

static ImVec2 canvasMin;
static ImVec2 canvasMax;

// a box in graph units
struct box2_t
{
	idVec2		mins;
	idVec2		maxs;
	void		Clear()
	{
		mins.Set( FLT_MAX, FLT_MAX );
		maxs.Set( -FLT_MAX, -FLT_MAX );
	}
	void		AddPoint( const idVec2& p )
	{
		mins.x = Min( mins.x, p.x );
		mins.y = Min( mins.y, p.y );
		maxs.x = Max( maxs.x, p.x );
		maxs.y = Max( maxs.y, p.y );
	}
};

static ImVec2 ToScreen( const idVec2& at )
{
	return ImVec2( canvasMin.x + ( at.x + pan.x ) * zoom, canvasMin.y + ( at.y + pan.y ) * zoom );
}

static idVec2 ToGraph( const ImVec2& at )
{
	return idVec2( ( at.x - canvasMin.x ) / zoom - pan.x, ( at.y - canvasMin.y ) / zoom - pan.y );
}

static float FontSize()
{
	return ImGui::GetFontSize() * zoom;
}

static int PortCount( const node_t& node )
{
	int count = 0;
	for( int p = 0; p < PORT_NUM; p++ )
	{
		if( KindHasPort( node.kind, ( port_t )p ) )
		{
			count++;
		}
	}
	return count;
}

// a node's words, as drawn in its body
static idStr BodyText( const node_t& node )
{
	switch( node.kind )
	{
		case NODE_WHEN:
		{
			const idMapEntity* ent = Owner();
			return ent != NULL ? WhenOf( ent ) : idStr( "When" );
		}
		case NODE_DO:
		case NODE_NOTE:
		case NODE_WAIT:
		case NODE_COUNT:
		case NODE_REPEAT:
		case NODE_HAS:
		case NODE_CHANCE:
		case NODE_COMPARE:
		case NODE_SET:
		case NODE_ADD:
			return Sentence( node );
		case NODE_ONCE:
			return "Goes on the first time only";
		case NODE_ALL:
			return va( "%d wires in", graph.Inputs( node.id ) );
		case NODE_TURNS:
			return va( "%d ways, in turn", node.out[PORT_THEN].Num() );
		case NODE_RANDOM:
			return va( "%d ways, one at random", node.out[PORT_THEN].Num() );
		default:
			return "";
	}
}

static float BodyHeight( const node_t& node )
{
	const idStr text = BodyText( node );
	const ImVec2 size = ImGui::GetFont()->CalcTextSizeA( ImGui::GetFontSize(), FLT_MAX, NODE_WIDTH - 16.0f, text.c_str() );
	return Max( 18.0f, size.y + 10.0f );
}

// a node's size in graph units
static idVec2 NodeSize( const node_t& node )
{
	if( node.kind == NODE_NOTE )
	{
		return idVec2( NODE_WIDTH, BodyHeight( node ) + 14.0f );
	}
	float h = HEADER + BodyHeight( node );
	const int ports = PortCount( node );
	if( ports > 1 )
	{
		h += PORT_ROW * ports;
	}
	return idVec2( NODE_WIDTH, h );
}

static ImRect NodeRect( const node_t& node )
{
	const ImVec2 a = ToScreen( node.at );
	const idVec2 size = NodeSize( node );
	return ImRect( a, ImVec2( a.x + size.x * zoom, a.y + size.y * zoom ) );
}

static ImVec2 InputPin( const node_t& node )
{
	const ImRect r = NodeRect( node );
	return ImVec2( r.Min.x, r.Min.y + HEADER * 0.5f * zoom );
}

static ImVec2 OutputPin( const node_t& node, int port )
{
	const ImRect r = NodeRect( node );
	if( PortCount( node ) <= 1 )
	{
		return ImVec2( r.Max.x, r.Min.y + HEADER * 0.5f * zoom );
	}
	int row = 0;
	for( int p = 0; p < port; p++ )
	{
		if( KindHasPort( node.kind, ( port_t )p ) )
		{
			row++;
		}
	}
	const float y = HEADER + BodyHeight( node ) + PORT_ROW * ( row + 0.5f );
	return ImVec2( r.Max.x, r.Min.y + y * zoom );
}

static ImU32 GroupColor( group_t group, float alpha = 1.0f )
{
	switch( group )
	{
		case GROUP_WHEN:
			return ImGui::GetColorU32( ImVec4( 0.93f, 0.55f, 0.20f, alpha ) );
		case GROUP_FLOW:
			return ImGui::GetColorU32( ImVec4( 0.36f, 0.56f, 0.90f, alpha ) );
		case GROUP_IF:
			return ImGui::GetColorU32( ImVec4( 0.72f, 0.45f, 0.88f, alpha ) );
		case GROUP_NUMBERS:
			return ImGui::GetColorU32( ImVec4( 0.25f, 0.72f, 0.66f, alpha ) );
		case GROUP_DO:
			return ImGui::GetColorU32( ImVec4( 0.40f, 0.74f, 0.36f, alpha ) );
		default:
			return ImGui::GetColorU32( ImVec4( 0.95f, 0.85f, 0.45f, alpha ) );
	}
}

static ImU32 PortColor( int port, float alpha = 1.0f )
{
	switch( port )
	{
		case PORT_YES:
			return ImGui::GetColorU32( ImVec4( 0.40f, 0.85f, 0.45f, alpha ) );
		case PORT_NO:
			return ImGui::GetColorU32( ImVec4( 0.95f, 0.40f, 0.35f, alpha ) );
		case PORT_EACH:
		case PORT_DONE:
			return UI::AccentU32( alpha );
		default:
			return ImGui::GetColorU32( ImVec4( 0.85f, 0.87f, 0.92f, alpha ) );
	}
}

static void Bezier( ImDrawList* draw, const ImVec2& a, const ImVec2& b, ImU32 color, float thickness )
{
	const float dx = Max( 40.0f * zoom, idMath::Fabs( b.x - a.x ) * 0.5f );
	draw->AddBezierCubic( a, ImVec2( a.x + dx, a.y ), ImVec2( b.x - dx, b.y ), b, color, thickness );
}

static float DistanceToBezier( const ImVec2& a, const ImVec2& b, const ImVec2& p )
{
	const float dx = Max( 40.0f * zoom, idMath::Fabs( b.x - a.x ) * 0.5f );
	const ImVec2 c1( a.x + dx, a.y );
	const ImVec2 c2( b.x - dx, b.y );
	float best = FLT_MAX;
	ImVec2 last = a;
	for( int i = 1; i <= 24; i++ )
	{
		const ImVec2 at = ImBezierCubicCalc( a, c1, c2, b, i / 24.0f );
		const ImVec2 closest = ImLineClosestPoint( last, at, p );
		best = Min( best, ImLengthSqr( ImVec2( closest.x - p.x, closest.y - p.y ) ) );
		last = at;
	}
	return idMath::Sqrt( best );
}

/*
===============================================================================

	Problems a node can show on itself

===============================================================================
*/

static idStr NodeProblem( const node_t& node )
{
	switch( node.kind )
	{
		case NODE_DO:
			if( Rules::DoNeedsThing( node.act.kind ) )
			{
				if( node.act.thing.Length() == 0 )
				{
					return "Nothing picked to act on";
				}
				if( FindThing( node.act.thing ) < 0 )
				{
					return va( "Nothing is named %s", node.act.thing.c_str() );
				}
			}
			if( Rules::DoArg( node.act.kind ) != Rules::ARG_NONE && Rules::DoArg( node.act.kind ) != Rules::ARG_AMOUNT && node.act.arg.Length() == 0 )
			{
				return "Nothing picked yet";
			}
			break;
		case NODE_HAS:
			if( node.text.Length() == 0 )
			{
				return "No item picked";
			}
			break;
		case NODE_COMPARE:
		case NODE_SET:
		case NODE_ADD:
			if( node.name.Length() == 0 )
			{
				return "No number picked";
			}
			break;
		case NODE_TURNS:
		case NODE_RANDOM:
			if( node.out[PORT_THEN].Num() < 2 )
			{
				return "Needs two ways or more";
			}
			break;
		case NODE_ALL:
			if( graph.Inputs( node.id ) < 2 )
			{
				return "Needs two wires in or more";
			}
			break;
		default:
			break;
	}
	if( node.kind != NODE_WHEN && node.kind != NODE_NOTE && graph.Inputs( node.id ) == 0 )
	{
		return "Nothing leads here, so it never happens";
	}
	return "";
}

/*
===============================================================================

	Editing

===============================================================================
*/

static bool IsSelected( const char* id )
{
	return selected.FindIndex( id ) >= 0;
}

static node_t NewNode( nodeKind_t kind )
{
	node_t node;
	node.kind = kind;
	node.id = NewId( graph );
	switch( kind )
	{
		case NODE_WAIT:
			node.a = node.b = 1.0f;
			break;
		case NODE_COUNT:
			node.a = 2.0f;
			break;
		case NODE_REPEAT:
			node.a = 3.0f;
			node.b = 1.0f;
			break;
		case NODE_CHANCE:
			node.a = 50.0f;
			break;
		case NODE_SET:
		case NODE_ADD:
			node.a = 1.0f;
			break;
		case NODE_COMPARE:
			node.op = CMP_AT_LEAST;
			node.a = 1.0f;
			break;
		case NODE_DO:
			node.act.kind = Rules::DO_MESSAGE;
			node.act.arg = "";
			break;
		case NODE_NOTE:
			node.text = "A note";
			break;
		default:
			break;
	}
	// the level's first number, if there is one
	if( kind == NODE_SET || kind == NODE_ADD || kind == NODE_COMPARE )
	{
		idStrList names;
		idList<float> values;
		Numbers( document.Map(), names, values );
		if( names.Num() > 0 )
		{
			node.name = names[0];
		}
	}
	return node;
}

static void AddNode( const node_t& made, const idVec2& at, const wireRef_t& from )
{
	node_t node = made;
	node.at = at;
	node.placed = true;
	graph.nodes.Append( node );
	if( from.IsSet() )
	{
		const int a = graph.Find( from.from );
		if( a >= 0 && KindTakesInput( node.kind ) )
		{
			graph.nodes[a].out[from.port].AddUnique( node.id );
		}
	}
	selected.Clear();
	selected.Append( node.id );
	const idStr label = node.kind == NODE_DO ? idStr( va( "Add %s", Rules::DoWord( node.act.kind ) ) ) : idStr( va( "Add %s", KindWord( node.kind ) ) );
	Commit( label );
	// a new node may have been given another id on the way to its key
	if( graph.Find( node.id ) < 0 && graph.nodes.Num() > 0 )
	{
		selected.Clear();
	}
}

static void DeleteSelected()
{
	bool any = false;
	for( int i = 0; i < selected.Num(); i++ )
	{
		const int index = graph.Find( selected[i] );
		if( index <= 0 )
		{
			continue;	// the When stays
		}
		graph.Disconnect( selected[i] );
		graph.nodes.RemoveIndex( index );
		any = true;
	}
	if( selectedWire.IsSet() )
	{
		const int a = graph.Find( selectedWire.from );
		if( a >= 0 )
		{
			graph.nodes[a].out[selectedWire.port].Remove( selectedWire.to );
			any = true;
		}
		selectedWire = wireRef_t();
	}
	selected.Clear();
	if( any )
	{
		Commit( "Delete nodes" );
	}
}

#define CLIPBOARD_MARK "daedalus graph nodes"

static void CopySelected()
{
	idStr text = CLIPBOARD_MARK "\n";
	int count = 0;
	for( int i = 0; i < selected.Num(); i++ )
	{
		const int index = graph.Find( selected[i] );
		if( index <= 0 )
		{
			continue;
		}
		node_t node = graph.nodes[index];
		node.placed = true;
		// wires to nodes left behind don't come along
		for( int p = 0; p < PORT_NUM; p++ )
		{
			for( int o = node.out[p].Num() - 1; o >= 0; o-- )
			{
				if( !IsSelected( node.out[p][o] ) )
				{
					node.out[p].RemoveIndex( o );
				}
			}
		}
		text += va( "%s %s\n", node.id.c_str(), Format( node ).c_str() );
		count++;
	}
	if( count > 0 )
	{
		ImGui::SetClipboardText( text.c_str() );
		if( hooks.status != NULL )
		{
			hooks.status( va( "Copied %d node%s.", count, count == 1 ? "" : "s" ) );
		}
	}
}

static void Paste( const idVec2& at )
{
	const char* clip = ImGui::GetClipboardText();
	if( clip == NULL || idStr::Cmpn( clip, CLIPBOARD_MARK, idStr::Length( CLIPBOARD_MARK ) ) != 0 )
	{
		return;
	}
	idStrList lines;
	idStr line;
	for( const char* c = clip + idStr::Length( CLIPBOARD_MARK ); ; c++ )
	{
		if( *c == '\n' || *c == '\0' )
		{
			line.StripTrailing( '\r' );
			if( line.Length() > 0 )
			{
				lines.Append( line );
			}
			line.Clear();
			if( *c == '\0' )
			{
				break;
			}
		}
		else
		{
			line.Append( *c );
		}
	}
	idList<node_t> pasted;
	idStrList oldIds;
	idStrList newIds;
	for( int i = 0; i < lines.Num(); i++ )
	{
		const int space = lines[i].Find( ' ' );
		if( space <= 0 )
		{
			continue;
		}
		node_t node;
		node.id = lines[i].Left( space );
		if( !Parse( lines[i].c_str() + space + 1, node ) )
		{
			continue;
		}
		oldIds.Append( node.id );
		node.id = NewId( graph );
		newIds.Append( node.id );
		pasted.Append( node );
		// keep NewId from handing the same id out twice
		graph.nodes.Append( node );
	}
	if( pasted.Num() == 0 )
	{
		return;
	}
	// the copied nodes' top-left corner goes where the mouse is
	idVec2 corner( FLT_MAX, FLT_MAX );
	for( int i = 0; i < pasted.Num(); i++ )
	{
		corner.x = Min( corner.x, pasted[i].at.x );
		corner.y = Min( corner.y, pasted[i].at.y );
	}
	selected.Clear();
	for( int i = 0; i < pasted.Num(); i++ )
	{
		node_t& node = graph.nodes[graph.Find( pasted[i].id )];
		node.at = node.at - corner + at;
		node.placed = true;
		for( int p = 0; p < PORT_NUM; p++ )
		{
			for( int o = 0; o < node.out[p].Num(); o++ )
			{
				const int index = oldIds.FindIndex( node.out[p][o] );
				if( index >= 0 )
				{
					node.out[p][o] = newIds[index];
				}
			}
		}
		selected.Append( node.id );
	}
	Commit( "Paste nodes" );
}

static void Tidy()
{
	Layout( graph, true );
	Commit( "Tidy the graph" );
	frameNext = true;
}

static void FrameNodes( bool onlySelected )
{
	box2_t box;
	box.Clear();
	bool any = false;
	for( int i = 0; i < graph.nodes.Num(); i++ )
	{
		const node_t& node = graph.nodes[i];
		if( onlySelected && !IsSelected( node.id ) )
		{
			continue;
		}
		const idVec2 size = NodeSize( node );
		box.AddPoint( node.at );
		box.AddPoint( node.at + size );
		any = true;
	}
	if( !any )
	{
		return;
	}
	const ImVec2 size( canvasMax.x - canvasMin.x, canvasMax.y - canvasMin.y );
	const idVec2 extent = box.maxs - box.mins + idVec2( 80.0f, 80.0f );
	zoom = idMath::ClampFloat( 0.35f, 1.25f, Min( size.x / Max( 1.0f, extent.x ), size.y / Max( 1.0f, extent.y ) ) );
	const idVec2 middle = ( box.mins + box.maxs ) * 0.5f;
	pan = ImVec2( size.x * 0.5f / zoom - middle.x, size.y * 0.5f / zoom - middle.y );
}

/*
===============================================================================

	The Add menu

===============================================================================
*/

static const nodeKind_t addOrder[] =
{
	NODE_DO,
	NODE_WAIT, NODE_COUNT, NODE_ONCE, NODE_ALL, NODE_REPEAT, NODE_TURNS, NODE_RANDOM,
	NODE_HAS, NODE_CHANCE, NODE_COMPARE,
	NODE_SET, NODE_ADD,
	NODE_NOTE
};

static const char* GroupWord( group_t group )
{
	switch( group )
	{
		case GROUP_FLOW:
			return "Flow";
		case GROUP_IF:
			return "If";
		case GROUP_NUMBERS:
			return "Numbers";
		case GROUP_DO:
			return "Do";
		case GROUP_NOTE:
			return "Note";
		default:
			return "";
	}
}

static void DrawAddMenu()
{
	if( ImGui::IsWindowAppearing() )
	{
		addSearch[0] = '\0';
		ImGui::SetKeyboardFocusHere();
	}
	UI::SearchField( "##addsearch", addSearch, sizeof( addSearch ), "Find a node" );
	const int depth = UI::Depth();
	group_t lastGroup = GROUP_WHEN;
	for( int i = 0; i < ( int )( sizeof( addOrder ) / sizeof( addOrder[0] ) ); i++ )
	{
		const nodeKind_t kind = addOrder[i];
		if( KindDepth( kind ) > depth )
		{
			continue;
		}
		// a wire being drawn needs a node that takes one
		if( addWire.IsSet() && !KindTakesInput( kind ) )
		{
			continue;
		}
		if( kind == NODE_DO )
		{
			// each Do on its own line, as on the card
			for( int k = 0; k < Rules::DO_NUM; k++ )
			{
				const Rules::doKind_t doKind = ( Rules::doKind_t )k;
				if( Rules::DoDepth( doKind ) > depth )
				{
					continue;
				}
				const idStr label = va( "Do: %s", Rules::DoWord( doKind ) );
				if( addSearch[0] != '\0' && label.Find( addSearch, false ) < 0 )
				{
					continue;
				}
				if( lastGroup != GROUP_DO )
				{
					ImGui::SeparatorText( "Do" );
					lastGroup = GROUP_DO;
				}
				if( ImGui::Selectable( Rules::DoWord( doKind ) ) )
				{
					node_t node = NewNode( NODE_DO );
					node.act.kind = doKind;
					node.act.arg = Rules::DoDefaultArg( doKind );
					AddNode( node, addAt, addWire );
					ImGui::CloseCurrentPopup();
				}
				UI::Tip( Rules::DoHelp( doKind ) );
			}
			continue;
		}
		const idStr label = KindWord( kind );
		if( addSearch[0] != '\0' && label.Find( addSearch, false ) < 0 )
		{
			continue;
		}
		if( KindGroup( kind ) != lastGroup )
		{
			ImGui::SeparatorText( GroupWord( KindGroup( kind ) ) );
			lastGroup = KindGroup( kind );
		}
		if( ImGui::Selectable( KindWord( kind ) ) )
		{
			AddNode( NewNode( kind ), addAt, addWire );
			ImGui::CloseCurrentPopup();
		}
		UI::Tip( KindHelp( kind ) );
	}
	if( addSearch[0] != '\0' && ImGui::IsKeyPressed( ImGuiKey_Enter, false ) )
	{
		ImGui::CloseCurrentPopup();
	}
}

/*
===============================================================================

	Drawing a node

===============================================================================
*/

static float PulseAmount( const char* id )
{
	const int now = Sys_Milliseconds();
	float best = 0.0f;
	for( int i = 0; i < pulses.Num(); i++ )
	{
		if( pulses[i].owner.Icmp( owner ) == 0 && pulses[i].node.Icmp( id ) == 0 )
		{
			const float age = ( now - pulses[i].time ) / 1000.0f;
			best = Max( best, 1.0f - age / 1.2f );
		}
	}
	return Max( 0.0f, best );
}

static void DrawNode( ImDrawList* draw, const node_t& node, int hoveredPort )
{
	const ImRect r = NodeRect( node );
	const float rounding = 6.0f * zoom;
	const bool isSelected = IsSelected( node.id );
	const float fontSize = FontSize();
	ImFont* font = ImGui::GetFont();
	ImFont* bold = UI::Font( UI::FONT_BOLD );
	const idStr problem = NodeProblem( node );

	// a glow when it goes off while playing
	const float glow = PulseAmount( node.id );
	if( glow > 0.0f )
	{
		draw->AddRect( ImVec2( r.Min.x - 4.0f, r.Min.y - 4.0f ), ImVec2( r.Max.x + 4.0f, r.Max.y + 4.0f ), UI::AccentU32( glow ), rounding + 4.0f, 0, 4.0f * zoom );
	}

	if( node.kind == NODE_NOTE )
	{
		draw->AddRectFilled( r.Min, r.Max, ImGui::GetColorU32( ImVec4( 0.98f, 0.90f, 0.55f, 0.92f ) ), rounding );
		draw->AddText( font, fontSize, ImVec2( r.Min.x + 8.0f * zoom, r.Min.y + 7.0f * zoom ), IM_COL32( 40, 34, 20, 255 ), node.text.c_str(), NULL, ( NODE_WIDTH - 16.0f ) * zoom );
		if( isSelected )
		{
			draw->AddRect( r.Min, r.Max, UI::AccentU32(), rounding, 0, 2.0f );
		}
		return;
	}

	// body and header
	draw->AddRectFilled( ImVec2( r.Min.x + 2.0f, r.Min.y + 3.0f ), ImVec2( r.Max.x + 2.0f, r.Max.y + 3.0f ), IM_COL32( 0, 0, 0, 70 ), rounding );
	draw->AddRectFilled( r.Min, r.Max, UI::RaisedBg(), rounding );
	draw->AddRectFilled( r.Min, ImVec2( r.Max.x, r.Min.y + HEADER * zoom ), GroupColor( KindGroup( node.kind ) ), rounding, ImDrawFlags_RoundCornersTop );
	idStr title = node.kind == NODE_DO ? idStr( Rules::DoWord( node.act.kind ) ) : idStr( KindWord( node.kind ) );
	if( node.kind == NODE_WHEN )
	{
		title = owner;
	}
	if( !IsNative( graph, node ) )
	{
		title += "  " ICON_ADVANCED;
	}
	draw->PushClipRect( r.Min, ImVec2( r.Max.x - 14.0f * zoom, r.Min.y + HEADER * zoom ), true );
	draw->AddText( bold != NULL ? bold : font, fontSize, ImVec2( r.Min.x + 9.0f * zoom, r.Min.y + ( HEADER * zoom - fontSize ) * 0.5f ), IM_COL32( 16, 18, 22, 255 ), title.c_str() );
	draw->PopClipRect();

	// what it does, in words
	const idStr text = BodyText( node );
	draw->AddText( font, fontSize, ImVec2( r.Min.x + 8.0f * zoom, r.Min.y + ( HEADER + 5.0f ) * zoom ), ImGui::GetColorU32( ImGuiCol_Text ), text.c_str(), NULL, ( NODE_WIDTH - 16.0f ) * zoom );

	// a problem: red edge, and a mark in the corner
	ImU32 edge = isSelected ? UI::AccentU32() : ImGui::GetColorU32( ImGuiCol_Border );
	if( problem.Length() > 0 )
	{
		edge = isSelected ? UI::AccentU32() : ImGui::GetColorU32( UI::Warn() );
		draw->AddText( font, fontSize, ImVec2( r.Max.x - fontSize - 4.0f * zoom, r.Min.y + ( HEADER + 5.0f ) * zoom ), ImGui::GetColorU32( UI::Warn() ), ICON_WARNING );
	}
	draw->AddRect( r.Min, r.Max, edge, rounding, 0, isSelected ? 2.5f : 1.0f );

	// pins: the input on the left, the outputs on the right
	const float pin = PIN * zoom;
	if( KindTakesInput( node.kind ) )
	{
		const ImVec2 at = InputPin( node );
		draw->AddCircleFilled( at, pin, UI::RaisedBg() );
		draw->AddCircle( at, pin, ImGui::GetColorU32( ImVec4( 0.85f, 0.87f, 0.92f, 1.0f ) ), 0, 2.0f );
		if( graph.Inputs( node.id ) > 0 )
		{
			draw->AddCircleFilled( at, pin * 0.55f, ImGui::GetColorU32( ImVec4( 0.85f, 0.87f, 0.92f, 1.0f ) ) );
		}
	}
	const bool rows = PortCount( node ) > 1;
	for( int p = 0; p < PORT_NUM; p++ )
	{
		if( !KindHasPort( node.kind, ( port_t )p ) )
		{
			continue;
		}
		const ImVec2 at = OutputPin( node, p );
		if( rows )
		{
			idStr label = PortWord( ( port_t )p );
			label[0] = idStr::ToUpper( label[0] );
			const ImVec2 size = font->CalcTextSizeA( fontSize, FLT_MAX, 0.0f, label.c_str() );
			draw->AddText( font, fontSize, ImVec2( at.x - size.x - 12.0f * zoom, at.y - size.y * 0.5f ), PortColor( p ), label.c_str() );
		}
		const bool hot = hoveredPort == p;
		draw->AddCircleFilled( at, hot ? pin * 1.3f : pin, node.out[p].Num() > 0 || hot ? PortColor( p ) : UI::RaisedBg() );
		draw->AddCircle( at, hot ? pin * 1.3f : pin, PortColor( p ), 0, 2.0f );
	}
}

/*
===============================================================================

	The details: the selected node's settings

===============================================================================
*/

// a drag is one undo step: it opens when the drag starts
static bool Bracket()
{
	if( ImGui::IsItemActivated() )
	{
		document.BeginChange( "Change node" );
	}
	if( ImGui::IsItemDeactivated() && !ImGui::IsItemDeactivatedAfterEdit() && document.IsChangeOpen() )
	{
		document.CancelChange();
	}
	return ImGui::IsItemActive();
}

static void NumberPicker( node_t& node, bool& changed )
{
	idStrList names;
	idList<float> values;
	Numbers( document.Map(), names, values );
	ImGui::SetNextItemWidth( -FLT_MIN );
	if( ImGui::BeginCombo( "##number", node.name.Length() > 0 ? node.name.c_str() : "Pick a number" ) )
	{
		for( int i = 0; i < names.Num(); i++ )
		{
			if( ImGui::Selectable( names[i], names[i].Icmp( node.name ) == 0 ) )
			{
				node.name = names[i];
				changed = true;
			}
		}
		if( names.Num() == 0 )
		{
			ImGui::TextDisabled( "The level has no numbers yet: make one below." );
		}
		ImGui::EndCombo();
	}
	UI::Tip( "A level-wide number: any graph in the level can set it, add to it and check it" );
}

static void DrawNumbers()
{
	UI::SectionLabel( "The level's numbers" );
	idMapFile* map = document.Map();
	if( map == NULL || map->GetNumEntities() == 0 )
	{
		return;
	}
	idMapEntity* world = map->GetEntity( 0 );
	idStrList names;
	idList<float> values;
	Numbers( map, names, values );
	for( int i = 0; i < names.Num(); i++ )
	{
		ImGui::PushID( i );
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted( names[i] );
		ImGui::SameLine( ImGui::GetContentRegionAvail().x * 0.55f );
		float start = values[i];
		ImGui::SetNextItemWidth( ImGui::GetFontSize() * 5.0f );
		if( ImGui::DragFloat( "##start", &start, 0.1f, 0.0f, 0.0f, "starts at %g" ) )
		{
			if( !ImGui::IsItemActive() )
			{
				document.BeginChange( "Number's start" );
			}
			world->epairs.SetFloat( va( VAR_PREFIX "%s", names[i].c_str() ), start );
			document.EndChange();
		}
		Bracket();
		ImGui::SameLine();
		if( UI::IconButton( "remove", ICON_CLOSE, "Take this number away (nodes that use it are left without one)" ) )
		{
			document.BeginChange( "Remove a number" );
			world->epairs.Delete( va( VAR_PREFIX "%s", names[i].c_str() ) );
			document.EndChange();
		}
		ImGui::PopID();
	}
	static char newName[32];
	ImGui::SetNextItemWidth( ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize( "Add" ).x - ImGui::GetStyle().FramePadding.x * 4.0f );
	const bool enter = ImGui::InputTextWithHint( "##newnumber", "A new number's name", newName, sizeof( newName ), ImGuiInputTextFlags_EnterReturnsTrue );
	ImGui::SameLine();
	if( ( ImGui::Button( "Add" ) || enter ) && newName[0] != '\0' )
	{
		idStr name = newName;
		name.Replace( " ", "_" );
		document.BeginChange( "Add a number" );
		world->epairs.Set( va( VAR_PREFIX "%s", name.c_str() ), "0" );
		document.EndChange();
		newName[0] = '\0';
	}
	UI::Hint( "Numbers keep a score, a switch (0 or 1), or how many are left. Set, Add and \"If a number\" use them." );
}

static void ThingPicker( node_t& node, bool& changed )
{
	idMapFile* map = document.Map();
	ImGui::SetNextItemWidth( -FLT_MIN );
	if( ImGui::BeginCombo( "##thing", node.act.thing.Length() > 0 ? node.act.thing.c_str() : "Pick a thing", ImGuiComboFlags_HeightLarge ) )
	{
		static char filter[48];
		if( ImGui::IsWindowAppearing() )
		{
			filter[0] = '\0';
			ImGui::SetKeyboardFocusHere();
		}
		UI::SearchField( "##thingfilter", filter, sizeof( filter ), "Find by name" );
		for( int e = 1; map != NULL && e < map->GetNumEntities(); e++ )
		{
			const idMapEntity* ent = map->GetEntity( e );
			const char* name = ent->epairs.GetString( "name" );
			if( name[0] == '\0' || Rules::IsHelper( ent ) )
			{
				continue;
			}
			if( filter[0] != '\0' && idStr::FindText( name, filter, false ) < 0 )
			{
				continue;
			}
			if( ImGui::Selectable( name, node.act.thing.Icmp( name ) == 0 ) )
			{
				node.act.thing = name;
				changed = true;
			}
			if( ImGui::IsItemHovered() )
			{
				ImGui::SetTooltip( "%s", ent->epairs.GetString( "classname" ) );
			}
		}
		ImGui::EndCombo();
	}
	if( node.act.thing.Length() > 0 && FindThing( node.act.thing ) >= 0 && hooks.selectThing != NULL )
	{
		if( ImGui::SmallButton( va( ICON_FOCUS "  Show %s", node.act.thing.c_str() ) ) )
		{
			hooks.selectThing( node.act.thing );
		}
	}
}

static void DrawDetails()
{
	const int depth = UI::Depth();
	if( selected.Num() != 1 )
	{
		if( selected.Num() > 1 )
		{
			ImGui::Text( "%d nodes selected", selected.Num() );
			if( ImGui::Button( "Delete them" ) )
			{
				DeleteSelected();
			}
			ImGui::Spacing();
		}
		else
		{
			UI::Hint( "Pick a node to change it. Right-click the canvas, or drag from a node's right edge, to add one." );
		}
		DrawNumbers();
		return;
	}
	const int index = graph.Find( selected[0] );
	if( index < 0 )
	{
		return;
	}
	node_t edit = graph.nodes[index];
	bool changed = false;
	bool dragging = false;

	ImGui::PushFont( UI::Font( UI::FONT_BOLD ) );
	ImGui::TextColored( ImGui::ColorConvertU32ToFloat4( GroupColor( KindGroup( edit.kind ) ) ), "%s", edit.kind == NODE_DO ? "Do" : KindWord( edit.kind ) );
	ImGui::PopFont();
	ImGui::PushTextWrapPos( 0.0f );
	ImGui::TextDisabled( "%s", edit.kind == NODE_DO ? Rules::DoHelp( edit.act.kind ) : KindHelp( edit.kind ) );
	ImGui::PopTextWrapPos();
	ImGui::Spacing();

	const float field = ImGui::GetFontSize() * 6.0f;
	switch( edit.kind )
	{
		case NODE_WHEN:
		{
			const idMapEntity* ent = Owner();
			ImGui::TextWrapped( "%s", ent != NULL ? WhenOf( ent ).c_str() : "" );
			UI::Hint( "This is what the thing notices. Change it on the thing's own card." );
			if( hooks.selectThing != NULL && ImGui::SmallButton( va( ICON_FOCUS "  Show %s", owner.c_str() ) ) )
			{
				hooks.selectThing( owner );
			}
			break;
		}
		case NODE_WAIT:
		{
			bool range = edit.b > edit.a;
			ImGui::SetNextItemWidth( field );
			if( ImGui::DragFloat( range ? "to##a" : "seconds##a", &edit.a, 0.05f, 0.0f, 600.0f, "%.2f" ) )
			{
				edit.a = Max( 0.0f, edit.a );
				edit.b = range ? Max( edit.a, edit.b ) : edit.a;
				changed = true;
			}
			dragging |= Bracket();
			if( range )
			{
				ImGui::SameLine();
				ImGui::SetNextItemWidth( field );
				if( ImGui::DragFloat( "seconds##b", &edit.b, 0.05f, edit.a, 600.0f, "%.2f" ) )
				{
					edit.b = Max( edit.a, edit.b );
					changed = true;
				}
				dragging |= Bracket();
			}
			if( ImGui::Checkbox( "A random time between two", &range ) )
			{
				edit.b = range ? edit.a + 1.0f : edit.a;
				changed = true;
			}
			if( range && edit.a <= 0.0f )
			{
				UI::Hint( "From 0 seconds this needs the rules script; from a little more, DOOM 3 does it itself." );
			}
			break;
		}
		case NODE_COUNT:
		{
			int n = Max( 1, ( int )edit.a );
			ImGui::SetNextItemWidth( field );
			if( ImGui::DragInt( "time##n", &n, 0.05f, 1, 999, edit.repeat ? "every %d" : "only the %d" ) )
			{
				edit.a = ( float )Max( 1, n );
				changed = true;
			}
			dragging |= Bracket();
			changed |= ImGui::Checkbox( "Again and again (every Nth time)", &edit.repeat );
			break;
		}
		case NODE_REPEAT:
		{
			int n = Max( 1, ( int )edit.a );
			ImGui::SetNextItemWidth( field );
			if( ImGui::DragInt( "times", &n, 0.05f, 1, 999 ) )
			{
				edit.a = ( float )Max( 1, n );
				changed = true;
			}
			dragging |= Bracket();
			ImGui::SetNextItemWidth( field );
			if( ImGui::DragFloat( "seconds apart", &edit.b, 0.05f, 0.0f, 600.0f, "%.2f" ) )
			{
				edit.b = Max( 0.0f, edit.b );
				changed = true;
			}
			dragging |= Bracket();
			break;
		}
		case NODE_CHANCE:
			ImGui::SetNextItemWidth( -FLT_MIN );
			if( ImGui::SliderFloat( "##chance", &edit.a, 0.0f, 100.0f, "%.0f%% of the time" ) )
			{
				changed = true;
			}
			dragging |= Bracket();
			break;
		case NODE_HAS:
		{
			static char item[64];
			static idStr itemFor;
			if( itemFor.Icmp( edit.id ) != 0 || !ImGui::IsAnyItemActive() )
			{
				idStr::Copynz( item, edit.text.c_str(), sizeof( item ) );
				itemFor = edit.id;
			}
			ImGui::SetNextItemWidth( -FLT_MIN );
			ImGui::InputTextWithHint( "##item", "The item's name, e.g. a key card's", item, sizeof( item ) );
			if( ImGui::IsItemDeactivatedAfterEdit() )
			{
				edit.text = item;
				changed = true;
			}
			// the key cards in the level
			idMapFile* map = document.Map();
			for( int e = 1; map != NULL && e < map->GetNumEntities(); e++ )
			{
				const char* key = map->GetEntity( e )->epairs.GetString( "inv_name" );
				if( key[0] != '\0' && edit.text.Icmp( key ) != 0 )
				{
					if( ImGui::SmallButton( key ) )
					{
						edit.text = key;
						changed = true;
					}
					ImGui::SameLine();
				}
			}
			ImGui::NewLine();
			break;
		}
		case NODE_COMPARE:
		{
			NumberPicker( edit, changed );
			ImGui::SetNextItemWidth( ImGui::GetFontSize() * 7.0f );
			if( ImGui::BeginCombo( "##op", CompareWord( edit.op ) ) )
			{
				for( int op = 0; op < CMP_NUM; op++ )
				{
					if( ImGui::Selectable( CompareWord( ( compare_t )op ), op == edit.op ) )
					{
						edit.op = ( compare_t )op;
						changed = true;
					}
				}
				ImGui::EndCombo();
			}
			ImGui::SameLine();
			ImGui::SetNextItemWidth( -FLT_MIN );
			changed |= ImGui::DragFloat( "##value", &edit.a, 0.1f, 0.0f, 0.0f, "%g" );
			dragging |= Bracket();
			break;
		}
		case NODE_SET:
		case NODE_ADD:
			NumberPicker( edit, changed );
			ImGui::SetNextItemWidth( -FLT_MIN );
			changed |= ImGui::DragFloat( "##value", &edit.a, 0.1f, 0.0f, 0.0f, edit.kind == NODE_SET ? "to %g" : "add %g" );
			dragging |= Bracket();
			break;
		case NODE_DO:
		{
			ImGui::SetNextItemWidth( -FLT_MIN );
			if( ImGui::BeginCombo( "##do", Rules::DoWord( edit.act.kind ), ImGuiComboFlags_HeightLarge ) )
			{
				for( int k = 0; k < Rules::DO_NUM; k++ )
				{
					const Rules::doKind_t kind = ( Rules::doKind_t )k;
					if( Rules::DoDepth( kind ) > depth && kind != edit.act.kind )
					{
						continue;
					}
					if( ImGui::Selectable( Rules::DoWord( kind ), kind == edit.act.kind ) && kind != edit.act.kind )
					{
						if( Rules::DoArg( kind ) != Rules::DoArg( edit.act.kind ) )
						{
							edit.act.arg = Rules::DoDefaultArg( kind );
						}
						if( !Rules::DoNeedsThing( kind ) )
						{
							edit.act.thing.Clear();
						}
						edit.act.kind = kind;
						changed = true;
					}
					UI::Tip( Rules::DoHelp( kind ) );
				}
				ImGui::EndCombo();
			}
			if( Rules::DoNeedsThing( edit.act.kind ) )
			{
				ThingPicker( edit, changed );
			}
			if( Rules::DoArg( edit.act.kind ) != Rules::ARG_NONE && hooks.doValue != NULL )
			{
				changed |= hooks.doValue( edit.act, index );
				dragging |= ImGui::IsAnyItemActive() && changed;
			}
			break;
		}
		case NODE_NOTE:
		{
			static char words[512];
			static idStr wordsFor;
			if( wordsFor.Icmp( edit.id ) != 0 || !ImGui::IsAnyItemActive() )
			{
				idStr::Copynz( words, edit.text.c_str(), sizeof( words ) );
				wordsFor = edit.id;
			}
			ImGui::InputTextMultiline( "##note", words, sizeof( words ), ImVec2( -FLT_MIN, ImGui::GetTextLineHeight() * 5.0f ) );
			if( ImGui::IsItemDeactivatedAfterEdit() )
			{
				edit.text = words;
				changed = true;
			}
			break;
		}
		default:
			break;
	}

	// the ways out, by name, with a way to take one away
	if( edit.kind != NODE_NOTE )
	{
		for( int p = 0; p < PORT_NUM; p++ )
		{
			for( int o = 0; o < edit.out[p].Num(); o++ )
			{
				const int to = graph.Find( edit.out[p][o] );
				if( to < 0 )
				{
					continue;
				}
				ImGui::PushID( p * 1000 + o );
				ImGui::TextColored( ImGui::ColorConvertU32ToFloat4( PortColor( p ) ), "%s %s", ICON_CHEVRON_RIGHT, PortWord( ( port_t )p ) );
				ImGui::SameLine();
				ImGui::TextUnformatted( Sentence( graph.nodes[to] ).c_str() );
				ImGui::SameLine( ImGui::GetContentRegionMax().x - ImGui::GetFrameHeight() );
				if( UI::IconButton( "unwire", ICON_CLOSE, "Take this wire away" ) )
				{
					edit.out[p].RemoveIndex( o );
					changed = true;
				}
				ImGui::PopID();
			}
		}
	}

	const idStr problem = NodeProblem( edit );
	if( problem.Length() > 0 )
	{
		ImGui::TextColored( UI::Warn(), ICON_WARNING "  %s", problem.c_str() );
	}

	// Control: the line as stored, and what the build makes of it
	if( depth >= 2 && edit.kind != NODE_WHEN )
	{
		ImGui::Spacing();
		UI::SectionLabel( "As saved" );
		const bool card = ChainOf( edit.id ).Length() > 0;
		ImGui::PushTextWrapPos( 0.0f );
		if( card )
		{
			ImGui::TextDisabled( "Part of the card line %s (a card can show it, so it's kept as the card's key)", ChainOf( edit.id ).c_str() );
		}
		else
		{
			ImGui::TextDisabled( "%s \"%s\"", edit.id.c_str(), Format( edit ).c_str() );
		}
		if( edit.kind != NODE_NOTE )
		{
			if( IsNative( graph, edit ) )
			{
				ImGui::TextDisabled( "Builds into %s, a DOOM 3 helper", BuiltName( owner, edit.id ).c_str() );
			}
			else
			{
				ImGui::TextDisabled( "Builds into " RULES_NAMESPACE "::%s in the level's rules script, set off by the helper %s", BuiltName( owner, edit.id ).c_str(), BuiltName( owner, edit.id ).c_str() );
			}
		}
		ImGui::PopTextWrapPos();
	}

	if( changed )
	{
		// a drag is one undo step: it opens when the drag starts (Bracket) and the first change records it
		graph.nodes[index] = edit;
		idMapEntity* ent = Owner();
		if( ent != NULL )
		{
			if( !ImGui::IsAnyItemActive() )
			{
				document.BeginChange( "Change node" );
			}
			if( hooks.ensureName != NULL )
			{
				hooks.ensureName( ent );
			}
			graph.owner = ent->epairs.GetString( "name" );
			Store( ent, graph );
			document.EndChange();
			if( !dragging )
			{
				Reload();
			}
		}
	}
}

/*
===============================================================================

	The canvas

===============================================================================
*/

// "Set off by": boxes left of the When for the things that act on this one
static ImRect GhostRect( int i )
{
	const idVec2 when = graph.nodes.Num() > 0 ? graph.nodes[0].at : vec2_zero;
	const float h = HEADER + 30.0f;
	const idVec2 at( when.x - NODE_WIDTH - 90.0f, when.y + ( i - ( ghosts.Num() - 1 ) * 0.5f ) * ( h + 14.0f ) );
	const ImVec2 a = ToScreen( at );
	return ImRect( a, ImVec2( a.x + NODE_WIDTH * zoom, a.y + h * zoom ) );
}

static int GhostAt( const ImVec2& mouse )
{
	for( int i = 0; i < ghosts.Num(); i++ )
	{
		if( GhostRect( i ).Contains( mouse ) )
		{
			return i;
		}
	}
	return -1;
}

static void DrawGhosts( ImDrawList* draw, int hovered )
{
	if( graph.nodes.Num() == 0 )
	{
		return;
	}
	const ImRect when = NodeRect( graph.nodes[0] );
	const float fontSize = FontSize();
	for( int i = 0; i < ghosts.Num(); i++ )
	{
		const ImRect r = GhostRect( i );
		const float rounding = 6.0f * zoom;
		const ImU32 faded = ImGui::GetColorU32( ImGuiCol_Text, i == hovered ? 0.9f : 0.55f );
		Bezier( draw, ImVec2( r.Max.x, r.Min.y + HEADER * 0.5f * zoom ), ImVec2( when.Min.x, when.Min.y + HEADER * 0.5f * zoom ), ImGui::GetColorU32( ImGuiCol_Text, 0.3f ), 1.5f * Max( 0.6f, zoom ) );
		draw->AddRectFilled( r.Min, r.Max, ImGui::GetColorU32( ImGuiCol_FrameBg, 0.9f ), rounding );
		draw->AddRect( r.Min, r.Max, ImGui::GetColorU32( ImGuiCol_Border, i == hovered ? 1.0f : 0.6f ), rounding, 0, 1.0f );
		draw->AddText( UI::Font( UI::FONT_BOLD ), fontSize, ImVec2( r.Min.x + 8.0f * zoom, r.Min.y + 4.0f * zoom ), faded, ghosts[i].thing.c_str() );
		draw->AddText( ImGui::GetFont(), fontSize, ImVec2( r.Min.x + 8.0f * zoom, r.Min.y + ( HEADER + 4.0f ) * zoom ), faded, ghosts[i].does.c_str(), NULL, ( NODE_WIDTH - 16.0f ) * zoom );
	}
}

struct hit_t
{
	int			node = -1;
	int			outPort = -1;		// over an output pin
	bool		inPin = false;		// over the input pin
	wireRef_t	wire;				// over a wire
};

static hit_t HitTest( const ImVec2& mouse )
{
	hit_t hit;
	const float pinRadius = Max( 9.0f, PIN * zoom * 1.8f );
	// the topmost first: the last drawn
	for( int i = graph.nodes.Num() - 1; i >= 0; i-- )
	{
		const node_t& node = graph.nodes[i];
		for( int p = 0; p < PORT_NUM; p++ )
		{
			if( KindHasPort( node.kind, ( port_t )p ) && ImLengthSqr( ImVec2( mouse.x - OutputPin( node, p ).x, mouse.y - OutputPin( node, p ).y ) ) < pinRadius * pinRadius )
			{
				hit.node = i;
				hit.outPort = p;
				return hit;
			}
		}
		if( KindTakesInput( node.kind ) && ImLengthSqr( ImVec2( mouse.x - InputPin( node ).x, mouse.y - InputPin( node ).y ) ) < pinRadius * pinRadius )
		{
			hit.node = i;
			hit.inPin = true;
			return hit;
		}
		if( NodeRect( node ).Contains( mouse ) )
		{
			hit.node = i;
			return hit;
		}
	}
	// wires
	float best = 6.0f;
	for( int i = 0; i < graph.nodes.Num(); i++ )
	{
		const node_t& node = graph.nodes[i];
		for( int p = 0; p < PORT_NUM; p++ )
		{
			for( int o = 0; o < node.out[p].Num(); o++ )
			{
				const int to = graph.Find( node.out[p][o] );
				if( to < 0 )
				{
					continue;
				}
				const float d = DistanceToBezier( OutputPin( node, p ), InputPin( graph.nodes[to] ), mouse );
				if( d < best )
				{
					best = d;
					hit.wire.from = node.id;
					hit.wire.port = p;
					hit.wire.to = graph.nodes[to].id;
				}
			}
		}
	}
	return hit;
}

static void Connect( const char* from, int port, const char* to )
{
	const int a = graph.Find( from );
	const int b = graph.Find( to );
	if( a < 0 || b < 0 || a == b || !KindHasPort( graph.nodes[a].kind, ( port_t )port ) || !KindTakesInput( graph.nodes[b].kind ) )
	{
		return;
	}
	graph.nodes[a].out[port].AddUnique( graph.nodes[b].id );
	Commit( "Wire nodes" );
}

static void DrawGrid( ImDrawList* draw )
{
	const float step = GRID * zoom;
	if( step < 6.0f )
	{
		return;
	}
	const ImU32 minor = ImGui::GetColorU32( ImGuiCol_Border, 0.25f );
	const ImU32 major = ImGui::GetColorU32( ImGuiCol_Border, 0.55f );
	const float startX = fmodf( pan.x * zoom, step );
	const float startY = fmodf( pan.y * zoom, step );
	int index = ( int )floorf( -pan.x / GRID );
	for( float x = canvasMin.x + startX; x < canvasMax.x; x += step, index++ )
	{
		draw->AddLine( ImVec2( x, canvasMin.y ), ImVec2( x, canvasMax.y ), ( index % 5 ) == 0 ? major : minor );
	}
	index = ( int )floorf( -pan.y / GRID );
	for( float y = canvasMin.y + startY; y < canvasMax.y; y += step, index++ )
	{
		draw->AddLine( ImVec2( canvasMin.x, y ), ImVec2( canvasMax.x, y ), ( index % 5 ) == 0 ? major : minor );
	}
}

static bool OverMinimap( const ImVec2& mouse )
{
	if( !showMinimap || graph.nodes.Num() == 0 )
	{
		return false;
	}
	return mouse.x >= canvasMax.x - 190.0f && mouse.x <= canvasMax.x - 10.0f && mouse.y >= canvasMax.y - 130.0f && mouse.y <= canvasMax.y - 10.0f;
}

static void DrawMinimap( ImDrawList* draw )
{
	if( !showMinimap || graph.nodes.Num() == 0 )
	{
		return;
	}
	box2_t box;
	box.Clear();
	for( int i = 0; i < graph.nodes.Num(); i++ )
	{
		box.AddPoint( graph.nodes[i].at );
		box.AddPoint( graph.nodes[i].at + NodeSize( graph.nodes[i] ) );
	}
	// and what the canvas shows
	const idVec2 viewMin = ToGraph( canvasMin );
	const idVec2 viewMax = ToGraph( canvasMax );
	box.AddPoint( viewMin );
	box.AddPoint( viewMax );
	const ImVec2 size( 180.0f, 120.0f );
	const ImVec2 mapMax( canvasMax.x - 10.0f, canvasMax.y - 10.0f );
	const ImVec2 mapMin( mapMax.x - size.x, mapMax.y - size.y );
	const idVec2 extent = box.maxs - box.mins;
	const float scale = Min( ( size.x - 8.0f ) / Max( 1.0f, extent.x ), ( size.y - 8.0f ) / Max( 1.0f, extent.y ) );
	auto toMap = [&]( const idVec2 & at ) -> ImVec2
	{
		return ImVec2( mapMin.x + 4.0f + ( at.x - box.mins.x ) * scale, mapMin.y + 4.0f + ( at.y - box.mins.y ) * scale );
	};
	draw->AddRectFilled( mapMin, mapMax, ImGui::GetColorU32( ImGuiCol_WindowBg, 0.85f ), 4.0f );
	draw->AddRect( mapMin, mapMax, ImGui::GetColorU32( ImGuiCol_Border ), 4.0f );
	for( int i = 0; i < graph.nodes.Num(); i++ )
	{
		const node_t& node = graph.nodes[i];
		draw->AddRectFilled( toMap( node.at ), toMap( node.at + NodeSize( node ) ), GroupColor( KindGroup( node.kind ), IsSelected( node.id ) ? 1.0f : 0.7f ), 1.0f );
	}
	draw->AddRect( toMap( viewMin ), toMap( viewMax ), UI::AccentU32(), 0.0f, 0, 1.5f );

	// click or drag on it to move the canvas there
	const ImVec2 mouse = ImGui::GetMousePos();
	const bool over = mouse.x >= mapMin.x && mouse.x <= mapMax.x && mouse.y >= mapMin.y && mouse.y <= mapMax.y;
	if( over && ImGui::IsMouseClicked( ImGuiMouseButton_Left ) && drag == DRAG_NONE )
	{
		drag = DRAG_MINIMAP;
	}
	if( drag == DRAG_MINIMAP )
	{
		const idVec2 at( box.mins.x + ( mouse.x - mapMin.x - 4.0f ) / scale, box.mins.y + ( mouse.y - mapMin.y - 4.0f ) / scale );
		const ImVec2 canvasSize( canvasMax.x - canvasMin.x, canvasMax.y - canvasMin.y );
		pan = ImVec2( canvasSize.x * 0.5f / zoom - at.x, canvasSize.y * 0.5f / zoom - at.y );
		if( !ImGui::IsMouseDown( ImGuiMouseButton_Left ) )
		{
			drag = DRAG_NONE;
		}
	}
}

static void DrawCanvas()
{
	canvasMin = ImGui::GetCursorScreenPos();
	ImVec2 avail = ImGui::GetContentRegionAvail();
	avail.x = Max( avail.x, 100.0f );
	avail.y = Max( avail.y, 100.0f );
	canvasMax = ImVec2( canvasMin.x + avail.x, canvasMin.y + avail.y );

	ImGui::InvisibleButton( "##canvas", avail, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle );
	UI::Mark( "graph_canvas" );
	const bool hovered = ImGui::IsItemHovered();
	const bool active = ImGui::IsItemActive();
	focused = ImGui::IsItemFocused() || ( hovered && ImGui::IsWindowFocused() );
	ImGuiIO& io = ImGui::GetIO();
	const ImVec2 mouse = io.MousePos;

	ImDrawList* draw = ImGui::GetWindowDrawList();
	draw->PushClipRect( canvasMin, canvasMax, true );
	draw->AddRectFilled( canvasMin, canvasMax, ImGui::GetColorU32( ImGuiCol_FrameBg, 0.6f ) );
	DrawGrid( draw );

	if( frameNext && graph.nodes.Num() > 0 )
	{
		FrameNodes( false );
		frameNext = false;
	}

	const hit_t hit = hovered && drag == DRAG_NONE ? HitTest( mouse ) : hit_t();

	// zoom about the mouse
	if( hovered && io.MouseWheel != 0.0f && drag != DRAG_WIRE )
	{
		const idVec2 before = ToGraph( mouse );
		zoom = idMath::ClampFloat( 0.3f, 2.0f, zoom * ( io.MouseWheel > 0.0f ? 1.12f : 1.0f / 1.12f ) );
		const idVec2 after = ToGraph( mouse );
		pan.x += after.x - before.x;
		pan.y += after.y - before.y;
	}

	// start a drag
	const bool spaceDown = ImGui::IsKeyDown( ImGuiKey_Space ) && !io.WantTextInput;
	if( hovered && drag == DRAG_NONE && !OverMinimap( mouse ) )
	{
		if( ImGui::IsMouseClicked( ImGuiMouseButton_Middle ) || ( spaceDown && ImGui::IsMouseClicked( ImGuiMouseButton_Left ) ) )
		{
			drag = DRAG_PAN;
		}
		else if( ImGui::IsMouseDragging( ImGuiMouseButton_Right, 4.0f ) )
		{
			drag = DRAG_PAN;
		}
		else if( ImGui::IsMouseClicked( ImGuiMouseButton_Left ) && hit.node < 0 && GhostAt( mouse ) >= 0 )
		{
			// a thing that acts on this one: open its graph
			Open( ghosts[GhostAt( mouse )].thing );
		}
		else if( ImGui::IsMouseClicked( ImGuiMouseButton_Left ) )
		{
			dragStart = mouse;
			selectedWire = wireRef_t();
			if( hit.outPort >= 0 )
			{
				dragWire.from = graph.nodes[hit.node].id;
				dragWire.port = hit.outPort;
				drag = DRAG_WIRE;
			}
			else if( hit.inPin && graph.Inputs( graph.nodes[hit.node].id ) > 0 )
			{
				// pick up the last wire into it, by its end
				const idStr to = graph.nodes[hit.node].id;
				for( int i = 0; i < graph.nodes.Num() && !dragWire.IsSet(); i++ )
				{
					for( int p = 0; p < PORT_NUM && !dragWire.IsSet(); p++ )
					{
						if( graph.nodes[i].out[p].FindIndex( to ) >= 0 )
						{
							dragWire.from = graph.nodes[i].id;
							dragWire.port = p;
							dragWire.to = to;
						}
					}
				}
				if( dragWire.IsSet() )
				{
					graph.nodes[graph.Find( dragWire.from )].out[dragWire.port].Remove( to );
					drag = DRAG_WIRE_BACK;
				}
			}
			else if( hit.node >= 0 )
			{
				const idStr id = graph.nodes[hit.node].id;
				if( io.KeyCtrl || io.KeyShift )
				{
					if( IsSelected( id ) )
					{
						selected.Remove( id );
					}
					else
					{
						selected.Append( id );
					}
				}
				else if( !IsSelected( id ) )
				{
					selected.Clear();
					selected.Append( id );
				}
				SelectChains();
				drag = DRAG_NODES;
			}
			else if( hit.wire.IsSet() )
			{
				selectedWire = hit.wire;
				selected.Clear();
				if( io.KeyAlt )
				{
					DeleteSelected();
				}
			}
			else
			{
				if( !io.KeyCtrl && !io.KeyShift )
				{
					selected.Clear();
				}
				drag = DRAG_BOX;
			}
		}
	}

	// a drag going on
	switch( drag )
	{
		case DRAG_PAN:
			pan.x += io.MouseDelta.x / zoom;
			pan.y += io.MouseDelta.y / zoom;
			if( !ImGui::IsMouseDown( ImGuiMouseButton_Middle ) && !ImGui::IsMouseDown( ImGuiMouseButton_Right ) && !ImGui::IsMouseDown( ImGuiMouseButton_Left ) )
			{
				drag = DRAG_NONE;
			}
			break;
		case DRAG_NODES:
			if( ImGui::IsMouseDragging( ImGuiMouseButton_Left, 2.0f ) )
			{
				for( int i = 0; i < selected.Num(); i++ )
				{
					const int index = graph.Find( selected[i] );
					if( index >= 0 )
					{
						graph.nodes[index].at.x += io.MouseDelta.x / zoom;
						graph.nodes[index].at.y += io.MouseDelta.y / zoom;
						graph.nodes[index].placed = true;
						dirtyPlaces = true;
					}
				}
			}
			if( !ImGui::IsMouseDown( ImGuiMouseButton_Left ) )
			{
				drag = DRAG_NONE;
				if( dirtyPlaces )
				{
					// snap to the grid, then one undo step for the move
					for( int i = 0; i < selected.Num(); i++ )
					{
						const int index = graph.Find( selected[i] );
						if( index >= 0 && !io.KeyAlt )
						{
							graph.nodes[index].at.x = idMath::Rint( graph.nodes[index].at.x / GRID ) * GRID;
							graph.nodes[index].at.y = idMath::Rint( graph.nodes[index].at.y / GRID ) * GRID;
						}
					}
					Commit( "Move nodes" );
				}
			}
			break;
		case DRAG_BOX:
		{
			const ImVec2 a( Min( dragStart.x, mouse.x ), Min( dragStart.y, mouse.y ) );
			const ImVec2 b( Max( dragStart.x, mouse.x ), Max( dragStart.y, mouse.y ) );
			draw->AddRectFilled( a, b, UI::AccentU32( 0.12f ) );
			draw->AddRect( a, b, UI::AccentU32( 0.8f ) );
			if( !ImGui::IsMouseDown( ImGuiMouseButton_Left ) )
			{
				const ImRect box( a, b );
				for( int i = 0; i < graph.nodes.Num(); i++ )
				{
					if( box.Overlaps( NodeRect( graph.nodes[i] ) ) )
					{
						selected.AddUnique( graph.nodes[i].id );
					}
				}
				SelectChains();
				drag = DRAG_NONE;
			}
			break;
		}
		default:
			break;
	}

	// wires
	for( int i = 0; i < graph.nodes.Num(); i++ )
	{
		const node_t& node = graph.nodes[i];
		for( int p = 0; p < PORT_NUM; p++ )
		{
			for( int o = 0; o < node.out[p].Num(); o++ )
			{
				const int to = graph.Find( node.out[p][o] );
				if( to < 0 )
				{
					continue;
				}
				const bool isSelected = selectedWire.IsSet() && selectedWire.from.Icmp( node.id ) == 0 && selectedWire.port == p && selectedWire.to.Icmp( graph.nodes[to].id ) == 0;
				const bool isHovered = hit.wire.IsSet() && hit.wire.from.Icmp( node.id ) == 0 && hit.wire.port == p && hit.wire.to.Icmp( graph.nodes[to].id ) == 0;
				const float glow = PulseAmount( graph.nodes[to].id );
				const float thickness = ( isSelected ? 4.0f : isHovered ? 3.0f : 2.0f ) * Max( 0.6f, zoom );
				Bezier( draw, OutputPin( node, p ), InputPin( graph.nodes[to] ), isSelected ? UI::AccentU32() : PortColor( p, 0.85f ), thickness );
				if( glow > 0.0f )
				{
					Bezier( draw, OutputPin( node, p ), InputPin( graph.nodes[to] ), UI::AccentU32( glow ), thickness + 3.0f );
				}
			}
		}
	}

	// the wire being drawn
	if( drag == DRAG_WIRE || drag == DRAG_WIRE_BACK )
	{
		const int from = graph.Find( dragWire.from );
		const hit_t over = HitTest( mouse );
		ImVec2 end = mouse;
		bool canDrop = false;
		if( over.node >= 0 && over.node != from && KindTakesInput( graph.nodes[over.node].kind ) )
		{
			end = InputPin( graph.nodes[over.node] );
			canDrop = true;
		}
		if( from >= 0 )
		{
			Bezier( draw, OutputPin( graph.nodes[from], dragWire.port ), end, PortColor( dragWire.port ), 2.5f * Max( 0.6f, zoom ) );
		}
		if( !ImGui::IsMouseDown( ImGuiMouseButton_Left ) )
		{
			drag = DRAG_NONE;
			if( canDrop )
			{
				graph.nodes[from].out[dragWire.port].AddUnique( graph.nodes[over.node].id );
				Commit( "Wire nodes" );
			}
			else if( over.node < 0 && from >= 0 )
			{
				// let go on empty canvas: add a node there, wired
				addAt = ToGraph( mouse );
				addAt.y -= HEADER * 0.5f;
				addWire = dragWire;
				if( dragWire.to.Length() > 0 )
				{
					// a wire carried off its input and dropped: it's taken away
					addWire = wireRef_t();
					Commit( "Take a wire away" );
				}
				else
				{
					ImGui::OpenPopup( "##addnode" );
				}
			}
			else if( dragWire.to.Length() > 0 )
			{
				Commit( "Take a wire away" );
			}
			dragWire = wireRef_t();
		}
	}

	const int ghostHovered = hovered && drag == DRAG_NONE && hit.node < 0 ? GhostAt( mouse ) : -1;
	DrawGhosts( draw, ghostHovered );
	if( ghostHovered >= 0 )
	{
		ImGui::SetTooltip( "%s: %s. Click to open its graph", ghosts[ghostHovered].thing.c_str(), ghosts[ghostHovered].does.c_str() );
	}

	// nodes, the selected ones on top
	for( int pass = 0; pass < 2; pass++ )
	{
		for( int i = 0; i < graph.nodes.Num(); i++ )
		{
			if( IsSelected( graph.nodes[i].id ) != ( pass == 1 ) )
			{
				continue;
			}
			DrawNode( draw, graph.nodes[i], hit.node == i ? hit.outPort : -1 );
		}
	}

	// tooltips
	if( hovered && drag == DRAG_NONE && hit.node >= 0 )
	{
		const node_t& node = graph.nodes[hit.node];
		const idStr problem = NodeProblem( node );
		if( hit.outPort >= 0 )
		{
			ImGui::SetTooltip( "Drag to wire the %s way to a node, or to empty canvas to add one", PortWord( ( port_t )hit.outPort ) );
		}
		else if( hit.inPin )
		{
			ImGui::SetTooltip( graph.Inputs( node.id ) > 0 ? "Drag to pick up the wire into it" : "Wires come in here" );
		}
		else if( problem.Length() > 0 )
		{
			ImGui::SetTooltip( "%s", problem.c_str() );
		}
	}
	else if( hovered && drag == DRAG_NONE && hit.wire.IsSet() )
	{
		ImGui::SetTooltip( "Click to pick this wire (Delete takes it away); Alt+click takes it away now" );
	}

	DrawMinimap( draw );

	// empty: say how to start
	if( graph.nodes.Num() <= 1 )
	{
		const char* hint = "Drag from the When's right edge, or right-click, to add what happens.";
		const ImVec2 size = ImGui::CalcTextSize( hint );
		draw->AddText( ImVec2( ( canvasMin.x + canvasMax.x - size.x ) * 0.5f, canvasMax.y - size.y - 16.0f ), ImGui::GetColorU32( ImGuiCol_TextDisabled ), hint );
	}
	draw->PopClipRect();

	// right-click: add, or a node's menu
	static int menuNode = -1;
	if( hovered && ImGui::IsMouseReleased( ImGuiMouseButton_Right ) && !ImGui::IsMouseDragPastThreshold( ImGuiMouseButton_Right ) && drag == DRAG_NONE )
	{
		const hit_t at = HitTest( mouse );
		if( at.node >= 0 )
		{
			menuNode = at.node;
			if( !IsSelected( graph.nodes[at.node].id ) )
			{
				selected.Clear();
				selected.Append( graph.nodes[at.node].id );
			}
			ImGui::OpenPopup( "##nodemenu" );
		}
		else
		{
			addAt = ToGraph( mouse );
			addWire = wireRef_t();
			ImGui::OpenPopup( "##addnode" );
		}
	}
	if( ImGui::BeginPopup( "##addnode" ) )
	{
		DrawAddMenu();
		ImGui::EndPopup();
	}
	if( ImGui::BeginPopup( "##nodemenu" ) )
	{
		const bool isWhen = menuNode == 0;
		if( menuNode >= 0 && menuNode < graph.nodes.Num() )
		{
			const node_t& node = graph.nodes[menuNode];
			ImGui::TextDisabled( "%s", Sentence( node ).c_str() );
			ImGui::Separator();
			if( node.kind == NODE_DO && node.act.thing.Length() > 0 && hooks.selectThing != NULL && ImGui::MenuItem( va( "Show %s", node.act.thing.c_str() ) ) )
			{
				hooks.selectThing( node.act.thing );
			}
		}
		if( ImGui::MenuItem( "Copy", "Ctrl+C", false, !isWhen ) )
		{
			CopySelected();
		}
		if( ImGui::MenuItem( "Duplicate", "Ctrl+D", false, !isWhen ) )
		{
			CopySelected();
			Paste( ToGraph( ImVec2( mouse.x + 30.0f, mouse.y + 30.0f ) ) );
		}
		if( ImGui::MenuItem( "Take its wires away", NULL, false, menuNode >= 0 ) )
		{
			const idStr id = graph.nodes[menuNode].id;
			graph.Disconnect( id );
			for( int p = 0; p < PORT_NUM; p++ )
			{
				graph.nodes[graph.Find( id )].out[p].Clear();
			}
			Commit( "Take wires away" );
		}
		if( ImGui::MenuItem( "Delete", "Delete", false, !isWhen ) )
		{
			DeleteSelected();
		}
		ImGui::EndPopup();
	}

	// keys
	if( focused && !io.WantTextInput && drag == DRAG_NONE )
	{
		if( ImGui::IsKeyPressed( ImGuiKey_Delete, false ) || ImGui::IsKeyPressed( ImGuiKey_Backspace, false ) )
		{
			DeleteSelected();
		}
		else if( io.KeyCtrl && ImGui::IsKeyPressed( ImGuiKey_C, false ) )
		{
			CopySelected();
		}
		else if( io.KeyCtrl && ImGui::IsKeyPressed( ImGuiKey_V, false ) )
		{
			Paste( hovered ? ToGraph( mouse ) : ToGraph( ImVec2( ( canvasMin.x + canvasMax.x ) * 0.5f, ( canvasMin.y + canvasMax.y ) * 0.5f ) ) );
		}
		else if( io.KeyCtrl && ImGui::IsKeyPressed( ImGuiKey_D, false ) )
		{
			CopySelected();
			Paste( ToGraph( ImVec2( mouse.x + 30.0f, mouse.y + 30.0f ) ) );
		}
		else if( io.KeyCtrl && ImGui::IsKeyPressed( ImGuiKey_A, false ) )
		{
			selected.Clear();
			for( int i = 0; i < graph.nodes.Num(); i++ )
			{
				selected.Append( graph.nodes[i].id );
			}
		}
		else if( ImGui::IsKeyPressed( ImGuiKey_F, false ) )
		{
			FrameNodes( selected.Num() > 0 );
		}
		else if( ImGui::IsKeyPressed( ImGuiKey_Escape, false ) )
		{
			selected.Clear();
			selectedWire = wireRef_t();
		}
	}
	( void )active;
}

/*
===============================================================================

	The panel

===============================================================================
*/

/*
===============================================================================

	The whole level: every thing with rules, and the things they act on

===============================================================================
*/

static int LevelFind( const char* thing )
{
	for( int i = 0; i < levelBoxes.Num(); i++ )
	{
		if( levelBoxes[i].thing.Icmp( thing ) == 0 )
		{
			return i;
		}
	}
	return -1;
}

static void BuildLevel()
{
	levelBoxes.Clear();
	levelRevision = document.Revision();
	idMapFile* map = document.Map();
	for( int e = 0; map != NULL && e < map->GetNumEntities(); e++ )
	{
		const idMapEntity* ent = map->GetEntity( e );
		const char* name = ent->epairs.GetString( "name" );
		if( name[0] == '\0' || Rules::IsHelper( ent ) )
		{
			continue;
		}
		graph_t g;
		Load( ent, g );
		if( g.nodes.Num() <= 1 )
		{
			continue;
		}
		levelBox_t box;
		box.thing = name;
		box.when = WhenOf( ent );
		box.steps = g.nodes.Num() - 1;
		for( int i = 1; i < g.nodes.Num(); i++ )
		{
			if( g.nodes[i].kind == NODE_DO && g.nodes[i].act.thing.Length() > 0 )
			{
				box.acts.AddUnique( g.nodes[i].act.thing );
			}
		}
		levelBoxes.Append( box );
	}
	// the things they act on, that have no rules of their own
	const int withRules = levelBoxes.Num();
	for( int i = 0; i < withRules; i++ )
	{
		for( int a = 0; a < levelBoxes[i].acts.Num(); a++ )
		{
			if( LevelFind( levelBoxes[i].acts[a] ) < 0 && FindThing( levelBoxes[i].acts[a] ) >= 0 )
			{
				levelBox_t box;
				box.thing = levelBoxes[i].acts[a];
				const idMapEntity* ent = document.Map()->GetEntity( FindThing( box.thing ) );
				box.when = WhenOf( ent );
				levelBoxes.Append( box );
			}
		}
	}
	// columns: steps from the things nothing acts on
	idList<int> column;
	column.SetNum( levelBoxes.Num() );
	for( int i = 0; i < column.Num(); i++ )
	{
		column[i] = -1;
	}
	idList<int> queue;
	for( int i = 0; i < levelBoxes.Num(); i++ )
	{
		bool actedOn = false;
		for( int j = 0; j < levelBoxes.Num() && !actedOn; j++ )
		{
			actedOn = j != i && levelBoxes[j].acts.FindIndex( levelBoxes[i].thing ) >= 0;
		}
		if( !actedOn )
		{
			column[i] = 0;
			queue.Append( i );
		}
	}
	for( int q = 0; q < queue.Num(); q++ )
	{
		const levelBox_t& box = levelBoxes[queue[q]];
		for( int a = 0; a < box.acts.Num(); a++ )
		{
			const int next = LevelFind( box.acts[a] );
			if( next >= 0 && column[next] < 0 )
			{
				column[next] = column[queue[q]] + 1;
				queue.Append( next );
			}
		}
	}
	idList<float> nextY;
	nextY.SetNum( levelBoxes.Num() + 1 );
	for( int i = 0; i < nextY.Num(); i++ )
	{
		nextY[i] = 0.0f;
	}
	for( int i = 0; i < levelBoxes.Num(); i++ )
	{
		// a loop nothing starts goes in the first column
		const int c = Max( 0, column[i] );
		levelBoxes[i].at = idVec2( 300.0f * c, nextY[c] );
		nextY[c] += 90.0f;
	}
	frameNext = true;
}

static ImRect LevelRect( const levelBox_t& box )
{
	const ImVec2 a = ToScreen( box.at );
	return ImRect( a, ImVec2( a.x + NODE_WIDTH * zoom, a.y + ( HEADER + 34.0f ) * zoom ) );
}

static void DrawLevelCanvas()
{
	canvasMin = ImGui::GetCursorScreenPos();
	ImVec2 avail = ImGui::GetContentRegionAvail();
	avail.x = Max( avail.x, 100.0f );
	avail.y = Max( avail.y, 100.0f );
	canvasMax = ImVec2( canvasMin.x + avail.x, canvasMin.y + avail.y );
	ImGui::InvisibleButton( "##levelcanvas", avail, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle );
	UI::Mark( "graph_level" );
	const bool hovered = ImGui::IsItemHovered();
	focused = false;
	ImGuiIO& io = ImGui::GetIO();
	const ImVec2 mouse = io.MousePos;
	if( levelRevision != document.Revision() )
	{
		BuildLevel();
	}

	ImDrawList* draw = ImGui::GetWindowDrawList();
	draw->PushClipRect( canvasMin, canvasMax, true );
	draw->AddRectFilled( canvasMin, canvasMax, ImGui::GetColorU32( ImGuiCol_FrameBg, 0.6f ) );
	DrawGrid( draw );

	if( frameNext && levelBoxes.Num() > 0 )
	{
		idVec2 mins( FLT_MAX, FLT_MAX );
		idVec2 maxs( -FLT_MAX, -FLT_MAX );
		for( int i = 0; i < levelBoxes.Num(); i++ )
		{
			mins.x = Min( mins.x, levelBoxes[i].at.x );
			mins.y = Min( mins.y, levelBoxes[i].at.y );
			maxs.x = Max( maxs.x, levelBoxes[i].at.x + NODE_WIDTH );
			maxs.y = Max( maxs.y, levelBoxes[i].at.y + HEADER + 34.0f );
		}
		const idVec2 extent = maxs - mins + idVec2( 80.0f, 80.0f );
		zoom = idMath::ClampFloat( 0.3f, 1.2f, Min( avail.x / extent.x, avail.y / extent.y ) );
		const idVec2 middle = ( mins + maxs ) * 0.5f;
		pan = ImVec2( avail.x * 0.5f / zoom - middle.x, avail.y * 0.5f / zoom - middle.y );
		frameNext = false;
	}

	// pan and zoom, as on a thing's graph
	if( hovered && io.MouseWheel != 0.0f )
	{
		const idVec2 before = ToGraph( mouse );
		zoom = idMath::ClampFloat( 0.3f, 2.0f, zoom * ( io.MouseWheel > 0.0f ? 1.12f : 1.0f / 1.12f ) );
		const idVec2 after = ToGraph( mouse );
		pan.x += after.x - before.x;
		pan.y += after.y - before.y;
	}
	if( hovered && ( ImGui::IsMouseDragging( ImGuiMouseButton_Middle ) || ImGui::IsMouseDragging( ImGuiMouseButton_Right ) || ImGui::IsMouseDragging( ImGuiMouseButton_Left ) ) )
	{
		pan.x += io.MouseDelta.x / zoom;
		pan.y += io.MouseDelta.y / zoom;
	}

	// wires: what acts on what
	for( int i = 0; i < levelBoxes.Num(); i++ )
	{
		const ImRect from = LevelRect( levelBoxes[i] );
		for( int a = 0; a < levelBoxes[i].acts.Num(); a++ )
		{
			const int to = LevelFind( levelBoxes[i].acts[a] );
			if( to >= 0 )
			{
				const ImRect r = LevelRect( levelBoxes[to] );
				Bezier( draw, ImVec2( from.Max.x, from.Min.y + HEADER * 0.5f * zoom ), ImVec2( r.Min.x, r.Min.y + HEADER * 0.5f * zoom ), PortColor( PORT_THEN, 0.7f ), 2.0f * Max( 0.6f, zoom ) );
			}
		}
	}
	// the things
	int over = -1;
	const float fontSize = FontSize();
	for( int i = 0; i < levelBoxes.Num(); i++ )
	{
		const levelBox_t& box = levelBoxes[i];
		const ImRect r = LevelRect( box );
		const bool isOwner = box.thing.Icmp( owner ) == 0;
		if( r.Contains( mouse ) && hovered )
		{
			over = i;
		}
		const float rounding = 6.0f * zoom;
		draw->AddRectFilled( r.Min, r.Max, UI::RaisedBg(), rounding );
		draw->AddRectFilled( r.Min, ImVec2( r.Max.x, r.Min.y + HEADER * zoom ), box.steps > 0 ? GroupColor( GROUP_WHEN ) : ImGui::GetColorU32( ImGuiCol_Border ), rounding, ImDrawFlags_RoundCornersTop );
		draw->AddText( UI::Font( UI::FONT_BOLD ), fontSize, ImVec2( r.Min.x + 8.0f * zoom, r.Min.y + ( HEADER * zoom - fontSize ) * 0.5f ), IM_COL32( 16, 18, 22, 255 ), box.thing.c_str() );
		const idStr body = box.steps > 0 ? idStr( va( "%s: %d step%s", box.when.Length() > 0 ? box.when.c_str() : "Its rules", box.steps, box.steps == 1 ? "" : "s" ) ) : idStr( box.when.Length() > 0 ? box.when.c_str() : "Acted on" );
		draw->AddText( ImGui::GetFont(), fontSize, ImVec2( r.Min.x + 8.0f * zoom, r.Min.y + ( HEADER + 5.0f ) * zoom ), ImGui::GetColorU32( ImGuiCol_Text ), body.c_str(), NULL, ( NODE_WIDTH - 16.0f ) * zoom );
		draw->AddRect( r.Min, r.Max, isOwner || over == i ? UI::AccentU32() : ImGui::GetColorU32( ImGuiCol_Border ), rounding, 0, isOwner ? 2.5f : 1.0f );
		// a glow when its When goes off while playing
		const int now = Sys_Milliseconds();
		for( int p = 0; p < pulses.Num(); p++ )
		{
			if( pulses[p].owner.Icmp( box.thing ) == 0 )
			{
				const float amount = 1.0f - ( now - pulses[p].time ) / 1200.0f;
				if( amount > 0.0f )
				{
					draw->AddRect( ImVec2( r.Min.x - 4.0f, r.Min.y - 4.0f ), ImVec2( r.Max.x + 4.0f, r.Max.y + 4.0f ), UI::AccentU32( amount ), rounding + 4.0f, 0, 4.0f * zoom );
				}
			}
		}
	}
	if( levelBoxes.Num() == 0 )
	{
		const char* hint = "Nothing in this level has rules yet. Give a trigger zone or a button a When / Do card.";
		const ImVec2 size = ImGui::CalcTextSize( hint );
		draw->AddText( ImVec2( ( canvasMin.x + canvasMax.x - size.x ) * 0.5f, ( canvasMin.y + canvasMax.y - size.y ) * 0.5f ), ImGui::GetColorU32( ImGuiCol_TextDisabled ), hint );
	}
	draw->PopClipRect();

	if( over >= 0 )
	{
		ImGui::SetTooltip( "%s\nDouble-click to open its graph", levelBoxes[over].thing.c_str() );
		if( ImGui::IsMouseDoubleClicked( ImGuiMouseButton_Left ) )
		{
			levelView = false;
			Open( levelBoxes[over].thing );
			if( hooks.selectThing != NULL )
			{
				hooks.selectThing( levelBoxes[over].thing );
			}
		}
	}
}

// the thing to show: the pinned one, or the selection when it has a When or a graph
static void FollowSelection()
{
	if( pinned && FindThing( owner ) >= 0 )
	{
		return;
	}
	pinned = false;
	const int index = hooks.selectedThing != NULL ? hooks.selectedThing() : -1;
	if( index <= 0 || document.Map() == NULL || index >= document.Map()->GetNumEntities() )
	{
		return;
	}
	const idMapEntity* ent = document.Map()->GetEntity( index );
	if( Rules::IsHelper( ent ) )
	{
		return;
	}
	if( WhenOf( ent ).Length() > 0 || HasNodes( ent ) )
	{
		const char* name = ent->epairs.GetString( "name" );
		if( name[0] != '\0' && owner.Icmp( name ) != 0 )
		{
			owner = name;
		}
	}
}

// This thing / Whole level
static void DrawScope()
{
	if( UI::ModeTab( ICON_MODE_LOGIC, "This thing", !levelView, "One thing's rules: its When and everything it leads to" ) )
	{
		levelView = false;
		frameNext = true;
	}
	ImGui::SameLine( 0.0f, 0.0f );
	if( UI::ModeTab( ICON_MAP_FILE, "Whole level", levelView, "Every thing with rules in the level, and what each acts on. Double-click one to open its graph" ) )
	{
		if( !levelView )
		{
			levelView = true;
			levelRevision = -1;
		}
	}
	ImGui::SameLine();
}

static void DrawToolbar()
{
	DrawScope();
	const idMapEntity* ent = Owner();
	ImGui::PushFont( UI::Font( UI::FONT_BOLD ) );
	ImGui::AlignTextToFramePadding();
	ImGui::TextUnformatted( ent != NULL ? owner.c_str() : "No thing picked" );
	ImGui::PopFont();
	if( ent != NULL )
	{
		ImGui::SameLine();
		ImGui::TextDisabled( "%s", Summary( graph, WhenOf( ent ) ).c_str() );
	}
	ImGui::SameLine();
	UI::IconToggle( "pin", ICON_LOCK, ICON_UNLOCK, &pinned, pinned ? "Kept on this thing: click to follow the selection again" : "Follows the selection: click to keep this thing's graph" );
	ImGui::SameLine();
	if( UI::IconButton( "add", ICON_PLUS, "Add a node (or right-click the canvas)", false, ent != NULL ) )
	{
		addAt = ToGraph( ImVec2( ( canvasMin.x + canvasMax.x ) * 0.5f, ( canvasMin.y + canvasMax.y ) * 0.5f ) );
		addWire = wireRef_t();
		if( selected.Num() == 1 )
		{
			const int index = graph.Find( selected[0] );
			if( index >= 0 && KindHasPort( graph.nodes[index].kind, PORT_THEN ) )
			{
				// after what's selected
				addWire.from = selected[0];
				addWire.port = PORT_THEN;
				addAt = graph.nodes[index].at + idVec2( NODE_WIDTH + 60.0f, 0.0f );
			}
		}
		ImGui::OpenPopup( "##toolbaradd" );
	}
	if( ImGui::BeginPopup( "##toolbaradd" ) )
	{
		DrawAddMenu();
		ImGui::EndPopup();
	}
	ImGui::SameLine();
	if( UI::IconButton( "tidy", ICON_GRID, "Tidy: lay every node out in columns, by steps from the When", false, ent != NULL ) )
	{
		Tidy();
	}
	ImGui::SameLine();
	if( UI::IconButton( "frame", ICON_FOCUS, "Frame: fit the graph in the panel (F)", false, ent != NULL ) )
	{
		FrameNodes( false );
	}
	ImGui::SameLine();
	UI::IconToggle( "minimap", ICON_MAP_FILE, ICON_MAP_FILE, &showMinimap, "Minimap" );
	ImGui::SameLine();
	UI::IconToggle( "details", ICON_INSPECTOR, ICON_INSPECTOR, &showDetails, "The selected node's details" );
	if( UI::Depth() >= 2 )
	{
		ImGui::SameLine();
		UI::IconToggle( "script", ICON_ADVANCED, ICON_ADVANCED, &showScript, "Control: the rules script saving writes for this level (read-only)" );
	}
	ImGui::SameLine();
	ImGui::TextDisabled( "%d%%", ( int )( zoom * 100.0f + 0.5f ) );
	ImGui::SameLine( Max( ImGui::GetCursorPosX(), ImGui::GetContentRegionMax().x - ImGui::GetFrameHeight() ) );
	UI::HelpButton( "panels/graph", "About the Graph" );
}

// Control: what saving writes in maps/<level>.rules.script, read-only (decision record 0008)
static void DrawScriptWindow()
{
	if( !showScript || UI::Depth() < 2 )
	{
		return;
	}
	if( scriptRevision != document.Revision() )
	{
		Expand( document.Map(), scriptText );
		Rules::Strip( document.Map() );
		scriptRevision = document.Revision();
	}
	ImGui::SetNextWindowSize( ImVec2( 620.0f, 520.0f ), ImGuiCond_FirstUseEver );
	if( ImGui::Begin( ICON_ADVANCED "  Rules script###Rules script", &showScript ) )
	{
		ImGui::PushTextWrapPos( 0.0f );
		ImGui::TextDisabled( "maps/%s.rules.script, made from the graphs on every save. It's read-only: your own script goes in the level's .script file.", document.Name() );
		ImGui::PopTextWrapPos();
		if( scriptText.Length() == 0 )
		{
			UI::Hint( "Nothing in this level needs script: every graph is plain DOOM 3 helpers." );
		}
		else
		{
			if( ImGui::SmallButton( "Copy" ) )
			{
				ImGui::SetClipboardText( scriptText.c_str() );
			}
			ImGui::BeginChild( "##scripttext", ImVec2( 0.0f, 0.0f ), true, ImGuiWindowFlags_HorizontalScrollbar );
			ImGui::PushFont( UI::Font( UI::FONT_SMALL ) );
			ImGui::TextUnformatted( scriptText.c_str() );
			ImGui::PopFont();
			ImGui::EndChild();
		}
	}
	ImGui::End();
}

void Draw( const char* title, bool* open )
{
	DrawScriptWindow();
	if( !ImGui::Begin( title, open ) )
	{
		focused = false;
		ImGui::End();
		return;
	}
	UI::Mark( "graph" );
	if( !document.IsOpen() )
	{
		UI::Hint( "Open a level to see its graphs." );
		focused = false;
		ImGui::End();
		return;
	}
	if( UI::Depth() < 1 )
	{
		ImGui::PushTextWrapPos( 0.0f );
		ImGui::TextUnformatted( "The graph shows a thing's rules as boxes and wires, with more than the cards can do: choices, chance, repeats, numbers." );
		ImGui::PopTextWrapPos();
		if( ImGui::Button( "Show it (Understand)" ) )
		{
			UI::SetDepth( 1 );
		}
		focused = false;
		ImGui::End();
		return;
	}

	if( levelView )
	{
		DrawScope();
		ImGui::TextDisabled( "%d with rules", LevelThings() );
		ImGui::SameLine( Max( ImGui::GetCursorPosX(), ImGui::GetContentRegionMax().x - ImGui::GetFrameHeight() ) );
		UI::HelpButton( "panels/graph", "About the Graph" );
		DrawLevelCanvas();
		ImGui::End();
		return;
	}

	FollowSelection();
	if( loadedOwner.Icmp( owner ) != 0 || ( loadedRevision != document.Revision() && drag != DRAG_NODES ) )
	{
		Reload();
	}

	DrawToolbar();
	const idMapEntity* ent = Owner();
	if( ent == NULL )
	{
		ImGui::PushTextWrapPos( 0.0f );
		ImGui::TextDisabled( "Pick something that notices: a trigger zone, a button, a timer, a counter, a mover, a monster... Its rules show here as a graph." );
		ImGui::PopTextWrapPos();
		focused = false;
		ImGui::End();
		return;
	}
	if( WhenOf( ent ).Length() == 0 && !HasNodes( ent ) )
	{
		ImGui::TextDisabled( "%s doesn't notice anything, so it has no graph.", owner.c_str() );
		focused = false;
		ImGui::End();
		return;
	}

	const float detailsWidth = showDetails ? Max( ImGui::GetFontSize() * 15.0f, ImGui::GetContentRegionAvail().x * 0.28f ) : 0.0f;
	ImGui::BeginChild( "##canvasarea", ImVec2( ImGui::GetContentRegionAvail().x - detailsWidth, 0.0f ), false, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse );
	DrawCanvas();
	ImGui::EndChild();
	if( showDetails )
	{
		ImGui::SameLine();
		ImGui::BeginChild( "##details", ImVec2( 0.0f, 0.0f ), true );
		DrawDetails();
		ImGui::EndChild();
	}
	ImGui::End();
}

} // namespace GraphView
} // namespace DaedalusEditor

#endif
