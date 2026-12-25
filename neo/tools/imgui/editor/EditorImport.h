/*
===========================================================================

Daedalus editor: bringing models in

Copyright (C) 2026 the Daedalus authors

This file is part of Daedalus, which is based on the Doom 3 BFG Edition GPL
Source Code and RBDOOM-3-BFG. It is free software: you can redistribute it
and/or modify it under the terms of the GNU General Public License as
published by the Free Software Foundation, either version 3 of the License,
or (at your option) any later version.

===========================================================================
*/

#ifndef DAEDALUS_EDITOR_IMPORT_H
#define DAEDALUS_EDITOR_IMPORT_H

/*
===============================================================================

	Model import

	A model file from anywhere (a .glb, .gltf or .obj, say from Blender) is
	brought into the project as one folder:

		models/imported/<name>/<name>.glb	the model (a .gltf becomes a .glb with
											everything inside it; an .obj is turned
											to stand up the game's way)
		models/imported/<name>/textures/	its textures as .png files
		models/imported/<name>/<name>.import	where it came from and its settings
		materials/imported_<name>.mtr		a material for each of its materials

	The file it came from is watched: saving it again (from Blender, say)
	updates the model in the editor and in a paused game a moment later.
	Files saved into the project's "import" folder come in by themselves.

===============================================================================
*/

namespace DaedalusEditor
{
namespace Import
{

// what a model was made in, which sets how big it comes out
enum madeIn_t
{
	MADE_IN_METERS,			// glTF and most tools (the default)
	MADE_IN_CENTIMETERS,	// some FBX and Unreal exports
	MADE_IN_INCHES,			// game units: 1 unit is an inch
	MADE_IN_CUSTOM,
	MADE_IN_COUNT
};

const char*	MadeInLabel( madeIn_t madeIn );
float		MadeInScale( madeIn_t madeIn, float custom );

struct model_t
{
	idStr		name;			// the folder name under models/imported
	idStr		model;			// the model path the game loads, e.g. models/imported/crate/crate.glb
	idStr		source;			// where it came from: an OS path, or one relative to the project
	idStr		sourceType;		// glb, gltf or obj
	madeIn_t	madeIn = MADE_IN_METERS;
	float		customScale = 1.0f;
	float		turn = 0.0f;	// extra turn in degrees, for models that face the wrong way
	int			materials = 0;
	int			textures = 0;
	int			meshes = 0;
	bool		skinned = false;
	bool		addOrigin = false;	// a skinned glTF without an "origin" joint: the engine adds one (set on import)
	int			skeleton = 0;	// how its skeleton was written: older ones are brought in again (SKELETON_VERSION)
	idStrList	animations;		// a skinned glTF's, by the names they're played by (not the pose Daedalus adds)
	idStrList	warnings;		// things the import couldn't do, shown in Problems
	idStr		id;				// its identity (decision record 0007)
	ID_TIME_T	importedTime = 0;	// the source's time when it was last brought in (0: not known)

	// watching the source
	ID_TIME_T	sourceTime = 0;
	int			sourceLength = 0;
	ID_TIME_T	pendingTime = 0;	// a change was seen at this time and length...
	int			pendingLength = -1;
	int			pendingSince = 0;	// ...this many ms ago; it's imported once it stops changing
	bool		sourceMissing = false;

	// written again, with a skeleton: the game's copy follows (see CharacterChanged)
	bool		reloading = false;
	bool		waitsForStop = false;	// its bones changed while the game runs: once that stops
};

// bring a model in. A file already brought in (the same source) is updated instead.
// model is the path to give a thing's "model" key; message says what happened.
bool			ImportFile( const char* sourcePath, idStr& name, idStr& message );

// bring a model in again from its source, with its current settings
bool			Reimport( const char* name, idStr& message );

// change what a model was made in (its size) or its turn, and update it
bool			SetMadeIn( const char* name, madeIn_t madeIn, float customScale, idStr& message );
bool			SetTurn( const char* name, float degrees, idStr& message );

// a model's settings are kept in these files (project paths); the undo step of a change to them has
// their text. When undo puts any back, FilesRestored brings those models in again to match: true if any did
void			SettingsFiles( const char* name, idStrList& paths );
bool			FilesRestored( const idStrList& paths );

// everything brought in so far (read from models/imported when the editor starts)
const idList<model_t>& Models();
void			Refresh();
const model_t*	FindByName( const char* name );
const model_t*	FindByModel( const char* modelPath );

// ragdolls, for models with a skeleton brought in as glTF. MakeRagdoll writes the model's
// ragdoll (af/imported_<name>.af and def/imported_<name>.def, with a thing called
// RagdollClass( name ) to place) and loads it; it's written again when the model updates.
bool			MakeRagdoll( const char* name, idStr& message );
void			CharacterChanged( const char* name );	// its model has reloaded: its animations and definitions follow
bool			HasRagdoll( const char* name );
idStr			RagdollName( const char* name );	// the articulated figure and model def: imported_<name>
idStr			RagdollClass( const char* name );	// the thing: ragdoll_<name>
const model_t*	FindByRagdollClass( const char* classname );

// a skinned glTF model's animations: a thing that plays them, written when the model comes in
// (def/animated_<name>.def, holding a model definition and a thing of the same name)
idStr			AnimatedDefFile( const char* name );
idStr			AnimatedClass( const char* name );	// both: animated_<name>
const model_t*	FindByAnimatedClass( const char* classname );

// is this the path of a model the game can load?
bool			IsModelFile( const char* path );

// the project's import folder, as an OS path; it's made if it isn't there
idStr			ImportFolder();

// call once a frame: watches sources and the import folder, and does the work
// queued by them and by dropped files. Returns true when a model changed.
bool			Poll();

// what the last Poll() did, for the status line ("" when nothing)
const char*		LastActivity();

// files dropped on the window from the desktop; safe to call from any thread
void			QueueDroppedFile( const char* osPath );
bool			TakeDroppedFile( idStr& osPath );

// open a folder in the system's file browser
void			ShowFolder( const char* osPath );

// ask the system for a model file to bring in; false if cancelled or not possible here
bool			BrowseForModel( idStr& osPath );

} // namespace Import
} // namespace DaedalusEditor

#endif
