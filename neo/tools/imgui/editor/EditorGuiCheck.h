/*
===========================================================================

Daedalus: checks on a GUI (decision record 0010, 3.9f2)

What would trouble a player: text too small to read on a TV or a Steam Deck, text that's hard to make out
on what's behind it, buttons the gamepad can't get to, values nothing sets, windows off the screen, and
fonts and pictures that aren't there. Shown in the GUI panel for the open file, and in Problems for the
GUIs the level uses (its HUD and its Screens). A classic file (stock DOOM 3's) gets notes, not warnings,
except for what's missing.

===========================================================================
*/

#ifndef __EDITOR_GUI_CHECK_H__
#define __EDITOR_GUI_CHECK_H__

#include "EditorGuiDoc.h"
#include "EditorProblems.h"

class idWindow;
class idMapFile;

namespace DaedalusEditor
{
namespace GuiCheck
{

struct issue_t
{
	Problems::severity_t	severity = Problems::SEV_WARNING;
	idStr		code;		// "small_text", "low_contrast", "pad_unreachable", "unset_value", "off_screen", "missing_font", "missing_picture"
	idStr		window;		// "" for the file as a whole
	int			line = 0;
	idStr		text;
	idStr		next;
};

// the open document; desktop is the engine's copy of it (for the gamepad), NULL to leave that out.
// onWall: a Screen in the world (read up close: text size isn't checked)
void			Check( const GuiDoc::doc_t& doc, idWindow* desktop, bool onWall, idList<issue_t>& out );
// a file as saved (read again only when it changed)
void			CheckFile( const char* path, bool onWall, idList<issue_t>& out );
// saved: read it afresh next time
void			Forget( const char* path );
// the GUIs the level uses: its HUD and each thing's gui, gui2 and gui3 (fix: FIX_OPEN_GUI, subject "path|window")
void			AddLevelProblems( const idMapFile* map, idList<Problems::problem_t>& out );
// the game's values (the HUD's player_health and the rest)
bool			IsGameValue( const char* name );

}
}

#endif
