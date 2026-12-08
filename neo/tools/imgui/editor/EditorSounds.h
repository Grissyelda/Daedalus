/*
===========================================================================

Daedalus editor: sounds brought in

Copyright (C) 2026 the Daedalus authors

This file is part of Daedalus, which is based on the Doom 3 BFG Edition GPL
Source Code and RBDOOM-3-BFG. It is free software: you can redistribute it
and/or modify it under the terms of the GNU General Public License as
published by the Free Software Foundation, either version 3 of the License,
or (at your option) any later version.

===========================================================================
*/

#ifndef __EDITOR_SOUNDS_H__
#define __EDITOR_SOUNDS_H__

/*
===============================================================================

	Sounds brought in

	A .wav or .ogg dropped on the editor (or brought in with editorImportSound)
	becomes a sound the game can play:

		sound/imported/<name>_<hash>.wav		16-bit, as many channels as the
												file had (up to two)
		sound/imported/<name>_<hash>_mono.wav	the same mixed to one channel, made
												for stereo files: only one channel
												comes from a place in the level
		sound/imported_<name>.sndshd			the sound shader imported/<name>

	The first line inside the sound shader is the canonical settings:

		// daedalus-sound file "door_1a2b3c4d" channels 2 stereo 0 seconds 1.25 subtitle "A door creaks"

	The editor writes everything else in the file from it. The subtitle also
	goes in as the shader's "subtitle" line, which the game shows on screen
	while the sound plays (s_subtitles). The wave files are made once from the
	file brought in and never rewritten, so undo only needs the shader's text.

===============================================================================
*/

namespace DaedalusEditor
{
namespace Sounds
{

struct sound_t
{
	idStr		name;			// door_open
	idStr		file;			// door_open_1a2b3c4d (sound/imported/<file>.wav)
	int			channels = 1;
	bool		stereo = false;	// play both channels (music, nothing placed in the level); else the mono mix
	float		seconds = 0.0f;
	idStr		subtitle;		// the words on screen while it plays
	idStr		id;				// its identity (decision record 0007)
};

bool			IsSoundFile( const char* path );		// .wav or .ogg

idStr			ShaderName( const char* name );			// imported/<name>
idStr			FilePath( const char* name );			// sound/imported_<name>.sndshd
idStr			NameFromFile( const char* osPath );		// a clean name from the file's name

// the project's sounds, read again by Refresh (after undo, or a project opens)
const idList<sound_t>&	List();
void			Refresh();
const sound_t*	Find( const char* name );
const sound_t*	FindByShader( const char* shaderName );

// bring a file in as <name>; a sound of that name already there is replaced, keeping its
// settings. before/after are the shader file's text, for undo
bool			Import( const char* osPath, const char* name, idStr& message, bool& existedBefore, idStr* before = NULL, idStr* after = NULL );

// write a sound's shader from its settings
bool			Save( const sound_t& s, idStr& error, bool& existedBefore, idStr* before = NULL, idStr* after = NULL );

} // namespace Sounds
} // namespace DaedalusEditor

#endif // !__EDITOR_SOUNDS_H__
