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

#include "EditorGuiKit.h"
#include "EditorGuiDoc.h"	// bars fill with a game value (3.9d3)
#include "EditorIcons.h"
#include "../../../ui/UserInterface.h"	// DAEDALUS_GUI_LINE

namespace DaedalusEditor
{
namespace GuiKit
{

/*
===============================================================================

	Kinds: whole files

===============================================================================
*/

static const char* const kindWords[KIND_NUM] = { "HUD", "Menu", "Screen", "Readable", "PDA page" };
static const char* const kindNames[KIND_NUM] = { "hud", "menu", "screen", "readable", "pda" };
static const char* const kindHelps[KIND_NUM] =
{
	"Drawn over Play: health, armour and ammo bars the game fills in. Use it as the level's HUD.",
	"A screen with pages: buttons show one page and hide the other. Put it on a wall.",
	"A screen in the world with a title, words and a button that can set things off.",
	"A note, sign or poster on a wall: a title and words, nothing to click.",
	"A page laid out like DOOM 3's PDA: who from, a subject and the message. Shown on a Screen for now.",
};
static const char* const kindIcons[KIND_NUM] = { ICON_PLAYER, ICON_CARDS, ICON_VIEW_3D, ICON_BOOK, ICON_INFO };

const char* KindWord( kind_t kind )
{
	return kind >= 0 && kind < KIND_NUM ? kindWords[kind] : "";
}

const char* KindName( kind_t kind )
{
	return kind >= 0 && kind < KIND_NUM ? kindNames[kind] : "";
}

const char* KindHelp( kind_t kind )
{
	return kind >= 0 && kind < KIND_NUM ? kindHelps[kind] : "";
}

const char* KindIcon( kind_t kind )
{
	return kind >= 0 && kind < KIND_NUM ? kindIcons[kind] : ICON_NEW;
}

kind_t KindFromName( const char* name )
{
	for( int i = 0; i < KIND_NUM; i++ )
	{
		if( idStr::Icmp( name, kindNames[i] ) == 0 || idStr::Icmp( name, kindWords[i] ) == 0 )
		{
			return ( kind_t )i;
		}
	}
	return KIND_NUM;
}

// a button of the templates' look; the statements go in its onAction
static idStr ButtonLines( const char* name, const char* rect, const char* words, const char* indent, const char* action, const char* anchor = NULL, float corners = 0.0f )
{
	idStr out;
	out += va( "%swindowDef %s\n%s{\n", indent, name, indent );
	out += va( "%s\trect\t\t%s\n", indent, rect );
	if( anchor != NULL )
	{
		out += va( "%s\tanchor\t\t\"%s\"\n", indent, anchor );
	}
	if( corners > 0.0f )
	{
		out += va( "%s\tcorners\t\t%g\n", indent, corners );	// a Daedalus GUI's (the templates')
	}
	out += va( "%s\tbackcolor\t0.2, 0.83, 0.6, 1\n", indent );
	out += va( "%s\tforecolor\t0.04, 0.06, 0.07, 1\n", indent );
	out += va( "%s\ttext\t\t\"%s\"\n", indent, words );
	out += va( "%s\ttextscale\t0.4\n", indent );
	out += va( "%s\ttextalign\t1\n", indent );
	out += va( "%s\ttextaligny\t8\n\n", indent );
	// Daedalus (3.9d2): lighter while the mouse is over it, darker while pressed, fading between
	out += va( "%s\tstatetime\t100\n", indent );
	out += va( "%s\tstate hover\n%s\t{\n%s\t\tbackcolor\t0.45, 0.92, 0.75, 1\n%s\t}\n", indent, indent, indent, indent );
	out += va( "%s\tstate pressed\n%s\t{\n%s\t\tbackcolor\t0.12, 0.62, 0.45, 1\n%s\t}\n", indent, indent, indent, indent );
	out += va( "%s\tonAction\n%s\t{\n", indent, indent );
	if( action != NULL && action[0] != '\0' )
	{
		idStr lines = action;
		int from = 0;
		for( int i = 0; i <= lines.Length(); i++ )
		{
			if( i == lines.Length() || lines[i] == '\n' )
			{
				if( i > from )
				{
					out += va( "%s\t\t%s\n", indent, lines.Mid( from, i - from ).c_str() );
				}
				from = i + 1;
			}
		}
	}
	out += va( "%s\t}\n%s}\n", indent, indent );
	return out;
}

static idStr FillText( const char* value, const idVec4& full );

idStr KindText( kind_t kind )
{
	// every kind is a Daedalus GUI: it may use anchors and the rest (see IsDaedalusGui)
	idStr out = DAEDALUS_GUI_LINE "\n";
	switch( kind )
	{
		case KIND_HUD:
			out += "// A HUD, from Daedalus's HUD template. Make it the level's HUD in the GUI panel (\"Use as the level's HUD\").\n";
			out += "// The game sets these every frame: gui::player_health, gui::player_maxhealth, gui::player_armor,\n";
			out += "// gui::player_stamina, gui::player_ammo, gui::player_clips, gui::player_totalammo.\n";
			out += "windowDef Desktop\n{\n\trect\t\t0, 0, 640, 480\n\tmenugui\t\t0\n\tnoevents\t1\n\n";
			out += "\twindowDef Health\n\t{\n\t\trect\t\t24, 424, 208, 32\n\t\tanchor\t\t\"left bottom\"\n\t\tsafe\t\t1\n\t\tbackcolor\t0, 0, 0, 0.45\n\t\tbordersize\t1\n\t\tbordercolor\t1, 1, 1, 0.25\n\n";
			out += "\t\twindowDef HealthFill\n\t\t{\n\t\t\trect\t\t" + FillText( "player_health", idVec4( 4, 4, 200, 24 ) ) + "\n\t\t\tbackcolor\t0.85, 0.2, 0.2, 0.9\n\t\t}\n";
			out += "\t\twindowDef HealthWords\n\t\t{\n\t\t\trect\t\t8, 2, 192, 28\n\t\t\ttext\t\t\"gui::player_health\"\n\t\t\tforecolor\t1, 1, 1, 1\n\t\t\ttextscale\t0.35\n\t\t}\n\t}\n";
			out += "\twindowDef Armor\n\t{\n\t\trect\t\t24, 384, 208, 32\n\t\tanchor\t\t\"left bottom\"\n\t\tsafe\t\t1\n\t\tbackcolor\t0, 0, 0, 0.45\n\t\tbordersize\t1\n\t\tbordercolor\t1, 1, 1, 0.25\n\n";
			out += "\t\twindowDef ArmorFill\n\t\t{\n\t\t\trect\t\t" + FillText( "player_armor", idVec4( 4, 4, 200, 24 ) ) + "\n\t\t\tbackcolor\t0.25, 0.55, 0.95, 0.9\n\t\t}\n";
			out += "\t\twindowDef ArmorWords\n\t\t{\n\t\t\trect\t\t8, 2, 192, 28\n\t\t\ttext\t\t\"gui::player_armor\"\n\t\t\tforecolor\t1, 1, 1, 1\n\t\t\ttextscale\t0.35\n\t\t}\n\t}\n";
			out += "\twindowDef Ammo\n\t{\n\t\trect\t\t488, 416, 128, 40\n\t\tanchor\t\t\"right bottom\"\n\t\tsafe\t\t1\n\t\tbackcolor\t0, 0, 0, 0.45\n\t\tbordersize\t1\n\t\tbordercolor\t1, 1, 1, 0.25\n";
			out += "\t\ttext\t\t\"gui::player_ammo\"\n\t\tforecolor\t1, 0.85, 0.3, 1\n\t\ttextscale\t0.5\n\t\ttextalign\t2\n\t}\n}\n";
			break;
		case KIND_MENU:
			out += "// A menu, from Daedalus's menu template: two pages, and buttons that go between them.\n";
			out += "// Put it on a Screen. What a button does is its When/Do card in the GUI panel.\n";
			out += "windowDef Desktop\n{\n\trect\t\t0, 0, 640, 480\n\tbackcolor\t0.06, 0.08, 0.1, 1\n\tmenugui\t\t0\n\n";
			out += "\twindowDef Main\n\t{\n\t\trect\t\t0, 0, 640, 480\n\t\tanchor\t\t\"left right top bottom\"\n\t\tvisible\t\t1\n\n";
			out += "\t\twindowDef MainTitle\n\t\t{\n\t\t\trect\t\t32, 32, 576, 64\n\t\t\tanchor\t\t\"left right top\"\n\t\t\ttext\t\t\"Menu\"\n\t\t\tforecolor\t0.3, 0.7, 0.95, 1\n\t\t\ttextscale\t0.8\n\t\t\tnoevents\t1\n\t\t}\n";
			// the buttons in a column: one stamped in lines up under the others
			out += "\t\twindowDef MainButtons\n\t\t{\n\t\t\trect\t\t192, 176, 256, 136\n\t\t\tanchor\t\t\"hcenter vcenter\"\n\t\t\tlayout\t\t\"column\"\n\t\t\tgap\t\t\t24\n\n";
			out += ButtonLines( "Go", "0, 0, 256, 56", "Go", "\t\t\t", "", NULL, 10.0f );
			out += ButtonLines( "More", "0, 0, 256, 56", "More", "\t\t\t", "set \"Main::visible\" \"0\" ;\nset \"MorePage::visible\" \"1\" ;", NULL, 10.0f );
			out += "\t\t}\n";
			out += "\t}\n";
			out += "\twindowDef MorePage\n\t{\n\t\trect\t\t0, 0, 640, 480\n\t\tanchor\t\t\"left right top bottom\"\n\t\tvisible\t\t0\n\n";
			out += "\t\twindowDef MoreTitle\n\t\t{\n\t\t\trect\t\t32, 32, 576, 64\n\t\t\tanchor\t\t\"left right top\"\n\t\t\ttext\t\t\"More\"\n\t\t\tforecolor\t0.3, 0.7, 0.95, 1\n\t\t\ttextscale\t0.8\n\t\t\tnoevents\t1\n\t\t}\n";
			out += ButtonLines( "Back", "192, 336, 256, 56", "Back", "\t\t", "set \"MorePage::visible\" \"0\" ;\nset \"Main::visible\" \"1\" ;", "hcenter vcenter", 10.0f );
			out += "\t}\n}\n";
			break;
		case KIND_SCREEN:
			out += "// A screen, from Daedalus's screen template. What the button does is its When/Do card in the GUI panel.\n";
			out += "windowDef Desktop\n{\n\trect\t\t0, 0, 640, 480\n\tbackcolor\t0.06, 0.08, 0.1, 1\n\tmenugui\t\t0\n\n";
			out += "\twindowDef Title\n\t{\n\t\trect\t\t32, 32, 576, 64\n\t\ttext\t\t\"Screen\"\n\t\tforecolor\t0.3, 0.7, 0.95, 1\n\t\ttextscale\t0.8\n\t\tnoevents\t1\n\t}\n";
			out += "\twindowDef Words\n\t{\n\t\trect\t\t32, 112, 576, 192\n\t\ttext\t\t\"Press the button.\"\n\t\tforecolor\t0.85, 0.88, 0.9, 1\n\t\ttextscale\t0.4\n\t\tnoevents\t1\n\t}\n";
			out += ButtonLines( "Press", "192, 352, 256, 64", "Press", "\t", "", NULL, 10.0f );
			out += "}\n";
			break;
		case KIND_READABLE:
			out += "// A readable note, from Daedalus's readable template. Put it on a Screen.\n";
			out += "windowDef Desktop\n{\n\trect\t\t0, 0, 640, 480\n\tbackcolor\t0.86, 0.82, 0.7, 1\n\tmenugui\t\t0\n\tnoevents\t1\n\n";
			out += "\twindowDef Heading\n\t{\n\t\trect\t\t48, 40, 544, 56\n\t\ttext\t\t\"A note\"\n\t\tforecolor\t0.2, 0.15, 0.1, 1\n\t\ttextscale\t0.7\n\t}\n";
			out += "\twindowDef Rule\n\t{\n\t\trect\t\t48, 100, 544, 2\n\t\tbackcolor\t0.2, 0.15, 0.1, 0.6\n\t}\n";
			out += "\twindowDef Body\n\t{\n\t\trect\t\t48, 120, 544, 320\n\t\ttext\t\t\"Whoever finds this: the door code is on the other side of the hangar.\"\n\t\tforecolor\t0.2, 0.15, 0.1, 1\n\t\ttextscale\t0.38\n\t}\n}\n";
			break;
		case KIND_PDA:
			out += "// A PDA page, from Daedalus's PDA template: who it's from, the subject and the message.\n";
			out += "// It's shown on a Screen until the classic PDA can show .gui pages (audit item A6).\n";
			out += "windowDef Desktop\n{\n\trect\t\t0, 0, 640, 480\n\tbackcolor\t0.03, 0.06, 0.05, 1\n\tmenugui\t\t0\n\tnoevents\t1\n\n";
			out += "\twindowDef Header\n\t{\n\t\trect\t\t24, 24, 592, 88\n\t\tbackcolor\t0.1, 0.3, 0.2, 0.8\n\t\tbordersize\t1\n\t\tbordercolor\t0.4, 0.9, 0.6, 0.6\n\n";
			out += "\t\twindowDef From\n\t\t{\n\t\t\trect\t\t12, 8, 568, 32\n\t\t\ttext\t\t\"From: Security\"\n\t\t\tforecolor\t0.6, 1, 0.75, 1\n\t\t\ttextscale\t0.35\n\t\t}\n";
			out += "\t\twindowDef Subject\n\t\t{\n\t\t\trect\t\t12, 44, 568, 32\n\t\t\ttext\t\t\"Subject: Lockdown\"\n\t\t\tforecolor\t0.6, 1, 0.75, 1\n\t\t\ttextscale\t0.35\n\t\t}\n\t}\n";
			out += "\twindowDef Message\n\t{\n\t\trect\t\t36, 128, 568, 320\n\t\ttext\t\t\"Sector 2 is closed until further notice. Report to the security office.\"\n\t\tforecolor\t0.75, 0.95, 0.8, 1\n\t\ttextscale\t0.36\n\t}\n}\n";
			break;
		default:
			break;
	}
	return out;
}

/*
===============================================================================

	Stamps: widgets

===============================================================================
*/

static const char* const stampWords[STAMP_NUM] = { "Text", "Picture", "Button", "Bar", "List", "Slider", "Toggle", "Model view" };
static const char* const stampNames[STAMP_NUM] = { "text", "picture", "button", "bar", "list", "slider", "toggle", "model" };
static const char* const stampHelps[STAMP_NUM] =
{
	"Words. They can show a game value too, like gui::player_health.",
	"A picture or material.",
	"Something to press. What it does is a When/Do card.",
	"A bar that fills with a number: health at first.",
	"Rows the game fills in.",
	"A handle to drag between two numbers.",
	"Off and On, changed by a click.",
	"A 3D model drawn inside the GUI.",
};
static const char* const stampIcons[STAMP_NUM] = { ICON_DRAW, ICON_MATERIAL, ICON_PLAY, ICON_MINUS, ICON_OUTLINER, ICON_MOVE, ICON_OK, ICON_VIEW_3D };
static const idVec2 stampSizes[STAMP_NUM] =
{
	idVec2( 192, 40 ), idVec2( 128, 96 ), idVec2( 160, 48 ), idVec2( 208, 24 ), idVec2( 224, 160 ), idVec2( 208, 24 ), idVec2( 128, 40 ), idVec2( 160, 160 )
};

const char* StampWord( stamp_t stamp )
{
	return stamp >= 0 && stamp < STAMP_NUM ? stampWords[stamp] : "";
}

const char* StampName( stamp_t stamp )
{
	return stamp >= 0 && stamp < STAMP_NUM ? stampNames[stamp] : "";
}

const char* StampHelp( stamp_t stamp )
{
	return stamp >= 0 && stamp < STAMP_NUM ? stampHelps[stamp] : "";
}

const char* StampIcon( stamp_t stamp )
{
	return stamp >= 0 && stamp < STAMP_NUM ? stampIcons[stamp] : ICON_PLUS;
}

stamp_t StampFromName( const char* name )
{
	for( int i = 0; i < STAMP_NUM; i++ )
	{
		if( idStr::Icmp( name, stampNames[i] ) == 0 || idStr::Icmp( name, stampWords[i] ) == 0 )
		{
			return ( stamp_t )i;
		}
	}
	return STAMP_NUM;
}

idVec2 StampSize( stamp_t stamp )
{
	return stamp >= 0 && stamp < STAMP_NUM ? stampSizes[stamp] : idVec2( 160, 80 );
}

static idStr Num( float f )
{
	return idStr( ( int )idMath::Rint( f ) );
}

// a bar's rect, filling left to right with a game value out of 100
static idStr FillText( const char* value, const idVec4& full )
{
	GuiDoc::binding_t b;
	b.kind = GuiDoc::BIND_FILL;
	b.key = "rect";
	b.value = value;
	b.outOf = "100";
	b.full = full;
	return GuiDoc::BindingText( b );
}

idStr StampText( stamp_t stamp, const char* name, const idVec4& r )
{
	const idStr rect = va( "%s, %s, %s, %s", Num( r.x ).c_str(), Num( r.y ).c_str(), Num( r.z ).c_str(), Num( r.w ).c_str() );
	idStr out;
	switch( stamp )
	{
		case STAMP_TEXT:
			out += va( "windowDef %s\n{\n\trect\t\t%s\n\ttext\t\t\"Words\"\n\tforecolor\t1, 1, 1, 1\n\ttextscale\t0.4\n\tnoevents\t1\n}\n", name, rect.c_str() );
			break;
		case STAMP_PICTURE:
			out += va( "windowDef %s\n{\n\trect\t\t%s\n\tbackground\t\"guis/assets/white\"\n\tmatcolor\t0.3, 0.7, 0.95, 1\n\tnoevents\t1\n}\n", name, rect.c_str() );
			break;
		case STAMP_BUTTON:
			out += ButtonLines( name, rect, "Press", "", "" );
			break;
		case STAMP_BAR:
		{
			const idStr fill = FillText( "player_health", idVec4( 0, 0, r.z, r.w ) );	// va can't be inside another va
			out += va( "windowDef %s\n{\n\trect\t\t%s\n\tbackcolor\t0, 0, 0, 0.5\n\tbordersize\t1\n\tbordercolor\t1, 1, 1, 0.3\n\tnoevents\t1\n\n", name, rect.c_str() );
			out += va( "\t// fills with gui::player_health, from 0 to 100\n\twindowDef %sFill\n\t{\n\t\trect\t\t%s\n\t\tbackcolor\t0.85, 0.2, 0.2, 0.9\n\t}\n}\n",
					   name, fill.c_str() );
			break;
		}
		case STAMP_LIST:
			out += va( "listDef %s\n{\n\trect\t\t%s\n\tbackcolor\t0, 0, 0, 0.4\n\tbordersize\t1\n\tbordercolor\t1, 1, 1, 0.3\n\tforecolor\t1, 1, 1, 1\n\ttextscale\t0.3\n", name, rect.c_str() );
			out += va( "\t// rows: the game sets gui::%s_item_0, gui::%s_item_1 and on\n\tlistName\t\"%s\"\n}\n", name, name, name );
			break;
		case STAMP_SLIDER:
			out += va( "sliderDef %s\n{\n\trect\t\t%s\n\tbackcolor\t0, 0, 0, 0.5\n\tbordersize\t1\n\tbordercolor\t1, 1, 1, 0.3\n", name, rect.c_str() );
			out += "\tthumbShader\t\"guis/assets/white\"\n\tmatcolor\t0.3, 0.7, 0.95, 1\n\tlow\t\t0\n\thigh\t\t100\n\tstep\t\t1\n}\n";
			break;
		case STAMP_TOGGLE:
			out += va( "choiceDef %s\n{\n\trect\t\t%s\n\tbackcolor\t0, 0, 0, 0.5\n\tbordersize\t1\n\tbordercolor\t1, 1, 1, 0.3\n", name, rect.c_str() );
			out += "\tforecolor\t1, 1, 1, 1\n\ttextscale\t0.35\n\ttextalign\t1\n\tchoices\t\t\"Off;On\"\n\tchoiceType\t0\n}\n";
			break;
		case STAMP_MODEL:
			out += va( "renderDef %s\n{\n\trect\t\t%s\n\tbackcolor\t0, 0, 0, 0.3\n", name, rect.c_str() );
			out += "\tmodel\t\t\"models/daedalus/health.obj\"\n\tmodelRotate\t0, 30, 0, 0\n\tviewOffset\t-64, 0, 0, 0\n\tlightOrigin\t-128, 64, 128, 0\n\tlightColor\t1, 1, 1, 1\n\tneedsRender\t1\n}\n";
			break;
		default:
			break;
	}
	return out;
}

/*
===============================================================================

	A button's Dos

===============================================================================
*/

static const char* const doWords[GDO_NUM] = { "Set off in the level", "Show", "Hide", "Play a sound", "Play an animation", "Run a script function", "Script" };
static const char* const doHelps[GDO_NUM] =
{
	"Sets off this button's things in the level: open a door, start a lift, anything a When/Do card does",
	"Shows a window of this GUI (a page, a message)",
	"Hides a window of this GUI",
	"Plays a sound from the screen",
	"Plays one of this GUI's animations from its start (the timeline makes them)",
	"Runs a function of the level's script",
	"A line of gui script, kept as it's written",
};

const char* DoWord( doKind_t kind )
{
	return kind >= 0 && kind < GDO_NUM ? doWords[kind] : "";
}

const char* DoHelp( doKind_t kind )
{
	return kind >= 0 && kind < GDO_NUM ? doHelps[kind] : "";
}

// a statement's words, quotes taken off
static void Words( const idStr& statement, idStrList& words )
{
	words.Clear();
	int i = 0;
	const int n = statement.Length();
	while( i < n )
	{
		const char c = statement[i];
		if( c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == ';' )
		{
			i++;
			continue;
		}
		idStr word;
		if( c == '"' )
		{
			i++;
			while( i < n && statement[i] != '"' )
			{
				word += statement[i++];
			}
			i++;
		}
		else
		{
			while( i < n && statement[i] != ' ' && statement[i] != '\t' && statement[i] != ';' && statement[i] != '\r' && statement[i] != '\n' )
			{
				word += statement[i++];
			}
		}
		words.Append( word );
	}
}

static void Recognize( do_t& d )
{
	d.kind = GDO_SCRIPT;
	idStrList words;
	Words( d.text, words );
	if( words.Num() == 3 && words[0].Icmp( "resetTime" ) == 0 && idStr::Icmpn( words[1], ANIM_PREFIX, idStr::Length( ANIM_PREFIX ) ) == 0 && words[2] == "0" && d.text.Find( '{' ) < 0 )
	{
		d.kind = GDO_ANIMATE;
		d.arg = words[1].c_str() + idStr::Length( ANIM_PREFIX );
		return;
	}
	if( words.Num() < 3 || words[0].Icmp( "set" ) != 0 || d.text.Find( '{' ) >= 0 || d.text.Find( "//" ) >= 0 )
	{
		return;
	}
	if( words[1].Icmp( "cmd" ) == 0 )
	{
		// "activate name", or "activate" "name"
		idStrList cmd;
		Words( words[2], cmd );
		for( int i = 3; i < words.Num(); i++ )
		{
			cmd.Append( words[i] );
		}
		if( cmd.Num() == 2 && cmd[0].Icmp( "activate" ) == 0 )
		{
			d.kind = GDO_LEVEL;
			d.arg = cmd[1];
		}
		else if( cmd.Num() == 2 && cmd[0].Icmp( "play" ) == 0 )
		{
			d.kind = GDO_SOUND;
			d.arg = cmd[1];
		}
		else if( cmd.Num() == 2 && cmd[0].Icmp( "runScript" ) == 0 )
		{
			d.kind = GDO_FUNCTION;
			d.arg = cmd[1];
		}
		return;
	}
	const int sep = words[1].Find( "::" );
	if( words.Num() == 3 && sep > 0 && words[1].Icmp( words[1].Left( sep ) + "::visible" ) == 0 && ( words[2] == "1" || words[2] == "0" ) )
	{
		d.kind = words[2] == "1" ? GDO_SHOW : GDO_HIDE;
		d.arg = words[1].Left( sep );
	}
}

void ReadDos( const char* body, idList<do_t>& dos )
{
	dos.Clear();
	const idStr text = body;
	const int n = text.Length();
	int i = 0;
	while( i < n )
	{
		while( i < n && ( text[i] == ' ' || text[i] == '\t' || text[i] == '\r' || text[i] == '\n' ) )
		{
			i++;
		}
		if( i >= n )
		{
			break;
		}
		const int start = i;
		if( text[i] == '/' && i + 1 < n && text[i + 1] == '/' )
		{
			// a comment is a line of its own
			while( i < n && text[i] != '\n' )
			{
				i++;
			}
		}
		else
		{
			// to the ; at depth 0, or past a block and any else after it
			int depth = 0;
			bool quoted = false;
			while( i < n )
			{
				const char c = text[i++];
				if( c == '"' )
				{
					quoted = !quoted;
				}
				else if( quoted )
				{
					continue;
				}
				else if( c == '{' )
				{
					depth++;
				}
				else if( c == '}' )
				{
					depth--;
					if( depth <= 0 )
					{
						int k = i;
						while( k < n && ( text[k] == ' ' || text[k] == '\t' || text[k] == '\r' || text[k] == '\n' ) )
						{
							k++;
						}
						if( idStr::Icmpn( text.c_str() + k, "else", 4 ) != 0 )
						{
							break;
						}
					}
				}
				else if( c == ';' && depth == 0 )
				{
					break;
				}
			}
		}
		do_t d;
		d.text = text.Mid( start, i - start );
		d.text.StripTrailingWhitespace();
		Recognize( d );
		dos.Append( d );
	}
}

idStr Statement( const do_t& d )
{
	switch( d.kind )
	{
		case GDO_LEVEL:
			return va( "set \"cmd\" \"activate %s\" ;", d.arg.c_str() );
		case GDO_SHOW:
			return va( "set \"%s::visible\" \"1\" ;", d.arg.c_str() );
		case GDO_HIDE:
			return va( "set \"%s::visible\" \"0\" ;", d.arg.c_str() );
		case GDO_SOUND:
			return va( "set \"cmd\" \"play %s\" ;", d.arg.c_str() );
		case GDO_ANIMATE:
			return va( "resetTime \"%s%s\" \"0\" ;", ANIM_PREFIX, d.arg.c_str() );
		case GDO_FUNCTION:
			return va( "set \"cmd\" \"runScript %s\" ;", d.arg.c_str() );
		default:
			return d.text;
	}
}

idStr Sentence( const do_t& d )
{
	switch( d.kind )
	{
		case GDO_LEVEL:
			return "Sets off its things in the level";
		case GDO_SHOW:
			return va( "Show %s", d.arg.c_str() );
		case GDO_HIDE:
			return va( "Hide %s", d.arg.c_str() );
		case GDO_SOUND:
			return va( "Play %s", d.arg.c_str() );
		case GDO_ANIMATE:
			return va( "Play the animation %s", d.arg.c_str() );
		case GDO_FUNCTION:
			return va( "Run %s", d.arg.c_str() );
		default:
			return d.text;
	}
}

idStr RelayName( const char* guiPath, const char* window )
{
	idStr base = guiPath;
	base.BackSlashesToSlashes();
	base.StripPath();
	base.StripFileExtension();
	idStr out = base + "_" + window;
	for( int i = 0; i < out.Length(); i++ )
	{
		if( !idStr::CharIsAlpha( out[i] ) && !idStr::CharIsNumeric( out[i] ) && out[i] != '_' )
		{
			out[i] = '_';
		}
	}
	return out;
}

}
}

#endif
