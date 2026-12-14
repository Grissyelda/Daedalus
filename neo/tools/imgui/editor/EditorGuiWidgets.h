/*
===========================================================================

Daedalus: GUI widgets of your own (3.9e1)

A window (with what's in it) made into a widget: kept in its own file, guis/widgets/<Name>.gui, a GUI that
opens in the GUI panel like any other. Stamped from Yours, each one is a copy in the file it's put in,
marked widget "Name" (a key the engine skips). What a copy changes is its own (overrides "text; Label.text"):
everything else follows the widget, brought up to date when the GUI is opened. Copies' windows are named
<Copy>_<Window>, so each copy's scripts reach its own windows.

Daedalus GUIs only: the keys widget and overrides are a Daedalus GUI's.

===========================================================================
*/

#ifndef __EDITOR_GUI_WIDGETS_H__
#define __EDITOR_GUI_WIDGETS_H__

#include "EditorGuiDoc.h"

namespace DaedalusEditor
{
namespace GuiWidgets
{

#define WIDGET_FOLDER "guis/widgets"

// guis/widgets/<name>.gui
idStr			WidgetPath( const char* name );
bool			IsWidgetPath( const char* path );
// the widgets in the project, by name
void			ListWidgets( idStrList& names );
// what the editor knows of the widget files is read again (after one is saved)
void			Forget();

// the widget a copy follows ("" when the window isn't a copy's top window)
idStr			WidgetOf( const GuiDoc::doc_t& doc, int window );
// the copy a window is in (itself, or what holds it): -1 when none
int				CopyOf( const GuiDoc::doc_t& doc, int window );
// what the copy changed: "text", "Label.text", "onAction", "Label.state hover", "+Extra", "-Gone"
void			Overrides( const GuiDoc::doc_t& doc, int copy, idStrList& entries );
// the entries for one window of a copy (its own keys, events and states)
void			OverridesOf( const GuiDoc::doc_t& doc, int window, idStrList& entries );
// what an entry says, in plain words ("Label's text")
idStr			EntryWords( const char* entry );

// the window made into a widget: its file written, and the window made its first copy (its windows renamed
// <Copy>_<Window>, the references to them too). False with why
bool			MakeWidget( GuiDoc::doc_t& doc, int window, const char* name, idStr& why );
// a copy put in parent at rect's x, y (its size the widget's); the new window, or -1 with why
int				StampWidget( GuiDoc::doc_t& doc, int parent, const char* name, float x, float y, idStr& why );
// a copy made again from its widget, keeping what it changed; false when nothing changed
bool			Sync( GuiDoc::doc_t& doc, int copy, idStr& report );
// every copy in the file; how many changed
int				SyncAll( GuiDoc::doc_t& doc, idStr& report );
// after a change: what differs from the widget is noted as the copy's own; true when the file changed
bool			NoteOverrides( GuiDoc::doc_t& doc );
// an entry given back to the widget
bool			Revert( GuiDoc::doc_t& doc, int copy, const char* entry );
// no longer a copy: it keeps what it is, and no longer follows
bool			Unlink( GuiDoc::doc_t& doc, int copy );
// "Name" renamed in text: windowDef Name, "Name::key", and focus or resetTime "Name"
idStr			RenameIn( const char* text, const idStrList& from, const idStrList& to );

}
}

#endif
