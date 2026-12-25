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

#include "../../imgui/BFGimgui.h"
#include "../../../d3xp/anim/Anim.h"
#include "EditorAnim.h"
#include "EditorDocument.h"
#include "EditorView.h"
#include "EditorIcons.h"
#include "EditorHelp.h"
#include "EditorImport.h"
#include "EditorSounds.h"
#include "EditorTheme.h"

namespace DaedalusEditor
{
namespace Anims
{

void ( *previewSound )( const char* shader ) = NULL;
void ( *practiceFigure )() = NULL;

/*
-------------------------------------------------------------------------------
	reading
-------------------------------------------------------------------------------
*/

static const idDeclModelDef* FindDef( const char* name )
{
	return name[0] == '\0' ? NULL : static_cast<const idDeclModelDef*>( declManager->FindType( DECL_MODELDEF, name, false ) );
}

static idStr ValueOf( const idMapEntity* ent, const char* key )
{
	const idDeclEntityDef* def = static_cast<const idDeclEntityDef*>( declManager->FindType( DECL_ENTITYDEF, ent->epairs.GetString( "classname" ), false ) );
	return ent->epairs.GetString( key, def != NULL ? def->dict.GetString( key ) : "" );
}

idStr DefOf( const idMapEntity* ent )
{
	if( Import::FindByRagdollClass( ent->epairs.GetString( "classname" ) ) != NULL )
	{
		return "";		// it falls instead
	}
	const idStr model = ValueOf( ent, "model" );
	const Import::model_t* m = Import::FindByModel( model );
	const idStr name = m != NULL && m->animations.Num() > 0 ? Import::AnimatedClass( m->name ) : model;
	const idDeclModelDef* def = FindDef( name );
	return def != NULL && def->GetState() != DS_DEFAULTED && def->NumAnims() > 1 ? name : idStr();
}

// the sound an event plays, "" when it's something else
static idStr SoundOf( const idMapEntity* ent, const idStr& line )
{
	idLexer src( line.c_str(), line.Length(), "event", DECL_LEXER_FLAGS | LEXFL_NOERRORS | LEXFL_NOWARNINGS );
	idToken word, shader;
	if( !src.ReadToken( &word ) || word.IcmpPrefix( "sound" ) != 0 || !src.ReadToken( &shader ) )
	{
		return "";
	}
	return shader.IcmpPrefix( "snd_" ) == 0 ? ValueOf( ent, shader ) : idStr( shader );
}

// an animation as the definition's text has it
struct scan_t
{
	idStr			name;
	int				open = -1;		// just after its "{", or -1
	int				close = -1;		// at its "}"
	int				after = 0;		// just after its files: where a "{" would go
	idList<event_t>	events;
};

static idStr DefText( const idDecl* decl )
{
	idList<char> text;
	text.SetNum( decl->GetTextLength() + 1 );
	decl->GetText( text.Ptr() );
	return idStr( text.Ptr() );
}

static void Scan( const idStr& text, idList<scan_t>& anims, idStr& inherits )
{
	anims.Clear();
	inherits.Clear();
	idLexer src( text.c_str(), text.Length(), "model", DECL_LEXER_FLAGS | LEXFL_NOERRORS | LEXFL_NOWARNINGS );
	idToken token;
	src.SkipUntilString( "{" );
	while( src.ReadToken( &token ) && token != "}" )
	{
		if( token == "inherit" )
		{
			src.ReadToken( &token );
			inherits = token;
			continue;
		}
		if( token != "anim" || !src.ReadToken( &token ) )
		{
			continue;
		}
		scan_t& s = anims.Alloc();
		s = scan_t();
		s.name = token;
		do
		{
			if( src.CheckTokenString( "[" ) )
			{
				while( src.ReadToken( &token ) && token != "]" )
				{
				}
			}
			src.ReadToken( &token );
			s.after = src.GetFileOffset();
		}
		while( src.CheckTokenString( "," ) );
		if( !src.CheckTokenString( "{" ) )
		{
			continue;
		}
		s.open = src.GetFileOffset();
		while( src.ReadToken( &token ) )
		{
			if( token == "}" )
			{
				s.close = src.GetFileOffset() - 1;
				break;
			}
			if( token != "frame" )
			{
				continue;
			}
			event_t e;
			e.start = src.GetFileOffset() - 5;
			e.end = src.GetFileOffset();
			int from = -1;
			bool closed = false;
			while( src.ReadTokenOnLine( &token ) )
			{
				if( token == "}" )
				{
					s.close = src.GetFileOffset() - 1;
					closed = true;
					break;
				}
				if( from < 0 )
				{
					e.frame = token.GetIntValue();
					from = src.GetFileOffset();
				}
				e.end = src.GetFileOffset();
			}
			if( from >= 0 )
			{
				e.line = text.Mid( from, e.end - from );
				e.line.Strip( ' ' );
				e.line.Strip( '\t' );
				s.events.Append( e );
			}
			if( closed )
			{
				break;
			}
		}
	}
}

// where an animation is written: in the definition itself, or in one it inherits from
static bool FindAnim( const char* def, const char* anim, idStr& owner, scan_t& found )
{
	idStr name = def;
	for( int depth = 0; depth < 16; depth++ )
	{
		const idDeclModelDef* decl = FindDef( name );
		if( decl == NULL )
		{
			return false;
		}
		idList<scan_t> anims;
		idStr inherits;
		Scan( DefText( decl ), anims, inherits );
		for( int i = 0; i < anims.Num(); i++ )
		{
			if( anims[i].name.Icmp( anim ) == 0 )
			{
				owner = name;
				found = anims[i];
				return true;
			}
		}
		if( inherits.IsEmpty() )
		{
			return false;
		}
		name = inherits;
	}
	return false;
}

static int animListStale = 0;	// a definition changed: read it again

bool List( const char* def, idList<anim_t>& anims )
{
	// asked for every frame while the panel or the card shows; the files can change outside the editor
	static idStr listedDef;
	static idList<anim_t> listed;
	static int listedAt = -1;
	const int now = Sys_Milliseconds();
	if( listedDef.Icmp( def ) == 0 && listedAt >= 0 && now - listedAt < 1000 && !animListStale )
	{
		anims = listed;
		return anims.Num() > 0;
	}
	animListStale = 0;
	listedDef = def;
	listedAt = now;
	listed.Clear();
	const idDeclModelDef* decl = FindDef( def );
	if( decl != NULL && decl->GetState() != DS_DEFAULTED )
	{
		// each definition in the line of them once: the nearest one to have an animation is where it is
		idList<idList<scan_t>> scans;
		idStrList names;
		idStr name = def;
		while( name.Length() > 0 && names.Num() < 16 && FindDef( name ) != NULL )
		{
			idStr inherits;
			names.Append( name );
			Scan( DefText( FindDef( name ) ), scans.Alloc(), inherits );
			name = inherits;
		}
		for( int i = 1; i < decl->NumAnims(); i++ )
		{
			const idAnim* a = decl->GetAnim( i );
			if( a == NULL || idStr::Icmp( a->FullName(), "af_pose" ) == 0 )
			{
				continue;
			}
			anim_t& to = listed.Alloc();
			to = anim_t();
			to.name = a->FullName();
			to.frames = a->NumFrames();
			to.ms = a->Length();
			for( int d = 0; d < scans.Num() && to.owner.IsEmpty(); d++ )
			{
				for( int s = 0; s < scans[d].Num(); s++ )
				{
					if( scans[d][s].name.Icmp( to.name ) == 0 )
					{
						to.owner = names[d];
						to.events = scans[d][s].events;
						break;
					}
				}
			}
		}
	}
	anims = listed;
	return anims.Num() > 0;
}

bool Has( const char* def, const char* anim )
{
	const idDeclModelDef* decl = FindDef( def );
	return decl != NULL && decl->GetState() != DS_DEFAULTED && decl->HasAnim( anim );
}

void SoundsOf( const idMapEntity* ent, idStrList& shaders )
{
	idList<anim_t> anims;
	const idStr def = DefOf( ent );
	if( def.IsEmpty() || !List( def, anims ) )
	{
		return;
	}
	for( int i = 0; i < anims.Num(); i++ )
	{
		for( int k = 0; k < anims[i].events.Num(); k++ )
		{
			const idStr shader = SoundOf( ent, anims[i].events[k].line );
			if( shader.Length() > 0 )
			{
				shaders.AddUnique( shader );
			}
		}
	}
}

idStr IdleOf( const idStrList& anims )
{
	const char* const words[] = { "idle", "stand", "breath", "rest" };
	for( int w = 0; w < 4; w++ )
	{
		for( int i = 0; i < anims.Num(); i++ )
		{
			if( anims[i].Find( words[w], false ) >= 0 )
			{
				return anims[i];
			}
		}
	}
	return "";
}

/*
-------------------------------------------------------------------------------
	changing
-------------------------------------------------------------------------------
*/

static idStr problem;		// what went wrong with the last change, for the panel

// definitions that inherit from one have copies of its animations
static void ReadHeirs( const char* def, int depth = 0 )
{
	idStrList files, heirs;
	for( int i = 0; i < declManager->GetNumDecls( DECL_MODELDEF ); i++ )
	{
		const idDecl* decl = declManager->DeclByIndex( DECL_MODELDEF, i, false );
		if( decl == NULL || decl->GetState() != DS_PARSED )
		{
			continue;
		}
		idList<scan_t> anims;
		idStr inherits;
		const idStr text = DefText( decl );
		if( text.Find( "inherit" ) < 0 )
		{
			continue;
		}
		Scan( text, anims, inherits );
		if( inherits.Icmp( def ) == 0 )
		{
			files.AddUnique( decl->GetFileName() );
			heirs.Append( decl->GetName() );
		}
	}
	for( int i = 0; i < files.Num(); i++ )
	{
		declManager->ReloadFile( files[i], true );
	}
	for( int i = 0; i < heirs.Num() && depth < 8; i++ )
	{
		ReadHeirs( heirs[i], depth + 1 );
	}
}

static bool ReadText( const char* path, idStr& text )
{
	char* buffer = NULL;
	if( fileSystem->ReadFile( path, ( void** )&buffer ) < 0 || buffer == NULL )
	{
		return false;
	}
	text = buffer;
	fileSystem->FreeFile( buffer );
	return true;
}

static bool WriteText( const char* path, const idStr& text )
{
	return fileSystem->WriteFile( path, text.c_str(), text.Length(), "fs_basepath" ) == text.Length();
}

// a definition with other text, in its file, as one step to undo. If the game can't read it, nothing changes
static bool ReplaceDef( const char* def, const idStr& was, const idStr& now, const char* label )
{
	const idDecl* decl = FindDef( def );
	const idStr path = decl->GetFileName();
	idStr before;
	if( !ReadText( path, before ) )
	{
		problem = va( "Couldn't read %s.", path.c_str() );
		return false;
	}
	const int at = before.Find( was.c_str() );
	if( at < 0 )
	{
		problem = va( "%s has changed since it was read. Try again.", path.c_str() );
		declManager->ReloadFile( path, true );
		animListStale = 1;
		return false;
	}
	const idStr after = before.Left( at ) + now + before.Right( before.Length() - at - was.Length() );
	if( !WriteText( path, after ) )
	{
		problem = va( "Couldn't write %s.", path.c_str() );
		return false;
	}
	Stop();
	declManager->ReloadFile( path, true );
	animListStale = 1;
	decl = FindDef( def );
	if( decl == NULL || decl->GetState() == DS_DEFAULTED )
	{
		WriteText( path, before );
		declManager->ReloadFile( path, true );
		problem = "The game can't read that, so nothing changed. The console (~) says why.";
		return false;
	}
	ReadHeirs( def );
	document.BeginChange( label );
	document.RecordFileWrite( path, true, before, after );
	document.EndChange();
	problem.Clear();
	return true;
}

// index -1 adds one; an empty line takes it away
static bool SetEvent( const char* def, const char* anim, int index, int frame, const char* line )
{
	idStr owner;
	scan_t s;
	if( !FindAnim( def, anim, owner, s ) )
	{
		problem = va( "Couldn't find %s in %s.", anim, def );
		return false;
	}
	const idStr was = DefText( FindDef( owner ) );
	const idStr text = va( "frame %d\t%s", frame, line );
	idStr now;
	if( index >= 0 )
	{
		if( index >= s.events.Num() )
		{
			problem = va( "%s has %d events.", anim, s.events.Num() );
			return false;
		}
		int start = s.events[index].start;
		int end = s.events[index].end;
		if( line[0] == '\0' )
		{
			// its whole line goes, when there's nothing else on it
			int from = start;
			while( from > 0 && ( was[from - 1] == ' ' || was[from - 1] == '\t' ) )
			{
				from--;
			}
			int to = end;
			while( to < was.Length() && ( was[to] == ' ' || was[to] == '\t' || was[to] == '\r' ) )
			{
				to++;
			}
			if( from > 0 && was[from - 1] == '\n' && to < was.Length() && was[to] == '\n' )
			{
				start = from;
				end = to + 1;
			}
		}
		now = was.Left( start ) + ( line[0] == '\0' ? "" : text.c_str() ) + was.Right( was.Length() - end );
	}
	else if( s.open >= 0 && s.close >= 0 )
	{
		// in its place in time
		int at = -1;
		for( int i = 0; i < s.events.Num() && at < 0; i++ )
		{
			if( s.events[i].frame > frame )
			{
				at = s.events[i].start;
			}
		}
		if( at >= 0 )
		{
			now = was.Left( at ) + text + "\n\t\t" + was.Right( was.Length() - at );
		}
		else
		{
			int end = s.close;
			while( end > s.open && ( was[end - 1] == ' ' || was[end - 1] == '\t' || was[end - 1] == '\r' || was[end - 1] == '\n' ) )
			{
				end--;
			}
			now = was.Left( end ) + "\n\t\t" + text + "\n\t" + was.Right( was.Length() - s.close );
		}
	}
	else
	{
		now = was.Left( s.after ) + " {\n\t\t" + text + "\n\t}" + was.Right( was.Length() - s.after );
	}
	if( !ReplaceDef( owner, was, now, line[0] == '\0' ? "Take away an event" : index < 0 ? "Add an event" : "Change an event" ) )
	{
		return false;
	}
	if( index < 0 )
	{
		Help::Event( "animation.event" );
	}
	return true;
}

// a box around it that blocks the way, from how it stands at first; it doesn't follow the animation
static void SetSolid( idMapEntity* ent, bool solid )
{
	if( !solid )
	{
		ent->epairs.Delete( "mins" );
		ent->epairs.Delete( "maxs" );
		return;
	}
	const idStr def = DefOf( ent );
	const idDeclModelDef* decl = FindDef( def );
	idList<anim_t> anims;
	if( decl == NULL || decl->ModelHandle() == NULL || !List( def, anims ) )
	{
		return;
	}
	const idRenderModel* model = decl->ModelHandle();
	idJointMat* joints = ( idJointMat* )Mem_Alloc16( SIMD_ROUND_JOINTS( model->NumJoints() ) * sizeof( idJointMat ), TAG_JOINTMAT );
	idBounds bounds;
	const idStr start = ValueOf( ent, "start_anim" );
	if( Pose( def, start.Length() > 0 ? start.c_str() : anims[0].name.c_str(), 0, model, joints, bounds ) && !bounds.IsCleared() )
	{
		ent->epairs.Set( "mins", bounds[0].ToString( 0 ) );
		ent->epairs.Set( "maxs", bounds[1].ToString( 0 ) );
	}
	Mem_Free16( joints );
}

void MakePlayable( idMapEntity* ent )
{
	const Import::model_t* m = Import::FindByModel( ent->epairs.GetString( "model" ) );
	if( m == NULL || m->animations.Num() == 0 || idStr::Icmp( ent->epairs.GetString( "classname" ), "func_static" ) != 0 )
	{
		return;
	}
	ent->epairs.Set( "classname", Import::AnimatedClass( m->name ) );
	ent->epairs.Set( "model", Import::AnimatedClass( m->name ) );
	if( !ent->epairs.GetBool( "noclipmodel" ) && ent->epairs.GetBool( "solid", "1" ) )
	{
		SetSolid( ent, true );		// it was
	}
}

void FilesRestored( const idStrList& paths )
{
	for( int i = 0; i < paths.Num(); i++ )
	{
		idStr ext;
		paths[i].ExtractFileExtension( ext );
		if( ext.Icmp( "def" ) != 0 )
		{
			continue;
		}
		Stop();
		declManager->ReloadFile( paths[i], true );
		animListStale = 1;
		for( int d = 0; d < declManager->GetNumDecls( DECL_MODELDEF ); d++ )
		{
			const idDecl* decl = declManager->DeclByIndex( DECL_MODELDEF, d, false );
			if( decl != NULL && idStr::Icmp( decl->GetFileName(), paths[i] ) == 0 )
			{
				ReadHeirs( decl->GetName() );
			}
		}
	}
}

/*
-------------------------------------------------------------------------------
	showing
-------------------------------------------------------------------------------
*/

bool Pose( const char* def, const char* anim, int ms, const idRenderModel* model, idJointMat* joints, idBounds& bounds )
{
	const idDeclModelDef* decl = FindDef( def );
	if( decl == NULL || decl->GetState() == DS_DEFAULTED || model == NULL || decl->ModelHandle() == NULL || decl->ModelHandle()->NumJoints() != model->NumJoints() )
	{
		return false;
	}
	for( int i = 1; i < decl->NumAnims(); i++ )
	{
		const idAnim* a = decl->GetAnim( i );
		if( a == NULL || idStr::Icmp( a->FullName(), anim ) != 0 || a->MD5Anim( 0 ) == NULL || a->MD5Anim( 0 )->NumJoints() != model->NumJoints() )
		{
			continue;
		}
		gameEdit->ANIM_CreateAnimFrame( model, a->MD5Anim( 0 ), model->NumJoints(), joints, ms, decl->GetVisualOffset(), true );
		a->MD5Anim( 0 )->GetBounds( bounds, ms, 1 );
		bounds.TranslateSelf( decl->GetVisualOffset() );
		return true;
	}
	return false;
}

// what the panel is about: the thing it was opened on, and where it is in the animation
static idStr	thing;
static idStr	anim;
static float	playhead = 0.0f;		// ms
static bool		playing = false;
static bool		looping = true;
static int		lastTick = 0;
static int		lastFrame = 0;
static bool		posing = false;			// the thing in the view shows the panel's pose

static int ThingIndex()
{
	const idMapFile* map = document.Map();
	for( int i = 1; map != NULL && thing.Length() > 0 && i < map->GetNumEntities(); i++ )
	{
		if( thing.Icmp( map->GetEntity( i )->epairs.GetString( "name" ) ) == 0 )
		{
			return i;
		}
	}
	return -1;
}

static const anim_t* Find( const idList<anim_t>& anims, const char* name )
{
	for( int i = 0; i < anims.Num(); i++ )
	{
		if( anims[i].name.Icmp( name ) == 0 )
		{
			return &anims[i];
		}
	}
	return NULL;
}

static int FrameAt( const anim_t& a, float ms )
{
	return a.frames < 2 || a.ms <= 0 ? 1 : idMath::ClampInt( 1, a.frames, 1 + idMath::Ftoi( ms * ( a.frames - 1 ) / a.ms + 0.01f ) );
}

static float TimeOf( const anim_t& a, int frame )
{
	return a.frames < 2 ? 0.0f : ( float )( frame - 1 ) * a.ms / ( a.frames - 1 );
}

static void Show()
{
	const int e = ThingIndex();
	if( e > 0 && anim.Length() > 0 )
	{
		view.Animate( e, DefOf( document.Map()->GetEntity( e ) ), anim, idMath::Ftoi( playhead ) );
		posing = true;
	}
}

void Stop()
{
	playing = false;
	if( posing )
	{
		posing = false;
		view.StopAnimating();
	}
}

static void Play( const char* name )
{
	anim = name;
	playhead = 0.0f;
	lastFrame = 0;
	lastTick = Sys_Milliseconds();
	playing = true;
}

void Update()
{
	if( !playing )
	{
		if( posing )
		{
			Show();		// the view may have been built again meanwhile
		}
		return;
	}
	const int e = ThingIndex();
	idList<anim_t> anims;
	const anim_t* a = e > 0 && List( DefOf( document.Map()->GetEntity( e ) ), anims ) ? Find( anims, anim ) : NULL;
	if( a == NULL )
	{
		Stop();
		return;
	}
	const int now = Sys_Milliseconds();
	playhead += Min( now - lastTick, 200 );
	lastTick = now;
	if( playhead >= a->ms )
	{
		if( looping && a->ms > 0 )
		{
			playhead = fmodf( playhead, a->ms );
			lastFrame = 0;
		}
		else
		{
			playhead = a->ms;
			playing = false;
		}
	}
	const int frame = FrameAt( *a, playhead );
	for( int i = 0; i < a->events.Num() && previewSound != NULL; i++ )
	{
		if( a->events[i].frame > lastFrame && a->events[i].frame <= frame )
		{
			const idStr shader = a->events[i].line.Find( "foot" ) >= 0 ? ValueOf( document.Map()->GetEntity( e ), "snd_footstep" ) : SoundOf( document.Map()->GetEntity( e ), a->events[i].line );
			if( shader.Length() > 0 )
			{
				previewSound( shader );
			}
		}
	}
	lastFrame = frame;
	Show();
}

bool Pick( const char* id, const idMapEntity* ent, const char* none, idStr& name )
{
	bool changed = false;
	idList<anim_t> anims;
	const idStr def = ent != NULL ? DefOf( ent ) : idStr();
	List( def, anims );
	const bool gone = name.Length() > 0 && Find( anims, name ) == NULL && !Has( def, name );
	if( gone )
	{
		ImGui::PushStyleColor( ImGuiCol_Text, UI::Warn() );
	}
	const bool opened = ImGui::BeginCombo( id, name.IsEmpty() ? none : gone ? va( "%s (it has none called that)", name.c_str() ) : name.c_str(), ImGuiComboFlags_HeightLarge );
	if( gone )
	{
		ImGui::PopStyleColor();
	}
	if( !opened )
	{
		return false;
	}
	if( ImGui::Selectable( none, name.IsEmpty() ) )
	{
		changed = name.Length() > 0;
		name.Clear();
	}
	ImGui::Separator();
	for( int i = 0; i < anims.Num(); i++ )
	{
		if( ImGui::Selectable( va( "%s##%d", anims[i].name.c_str(), i ), name.Icmp( anims[i].name ) == 0 ) )
		{
			changed = true;
			name = anims[i].name;
		}
		ImGui::SameLine();
		ImGui::TextDisabled( "%.1f s", anims[i].ms / 1000.0f );
	}
	ImGui::EndCombo();
	return changed;
}

// a thing's own animation keys: start_anim plays from the start and loops, anim plays when it's set off
static void SetAnimKey( idMapEntity* ent, const char* key, const char* value )
{
	document.BeginChange( idStr::Icmp( key, "anim" ) == 0 ? "Animation when set off" : "Animation from the start" );
	if( value[0] != '\0' )
	{
		ent->epairs.Set( key, value );
	}
	else
	{
		ent->epairs.Delete( key );
	}
	MakePlayable( ent );		// after, so its box is round how it starts
	document.EndChange();
	Help::Event( idStr::Icmp( key, "anim" ) == 0 ? "animation.setoff" : "animation.start" );
}

static bool PickSound( const char* id, const char* none, idStr& shader );

static bool PlaysByItself( const idMapEntity* ent )
{
	const Import::model_t* m = Import::FindByModel( ent->epairs.GetString( "model" ) );
	return ValueOf( ent, "spawnclass" ).Icmp( "idAnimated" ) == 0
		   || ( m != NULL && m->animations.Num() > 0 && idStr::Icmp( ent->epairs.GetString( "classname" ), "func_static" ) == 0 );
}

bool DrawCard( idMapEntity* ent )
{
	const idStr def = DefOf( ent );
	idList<anim_t> anims;
	if( def.IsEmpty() || !List( def, anims ) )
	{
		return false;
	}
	bool openPanel = false;
	if( UI::BeginCard( "animation", ICON_PLAY, "Animation", "What its model can do: walk, wave, open. Pick what it does here, and the Animation panel shows each one and puts sounds on its frames." ) )
	{
		if( PlaysByItself( ent ) )
		{
			const int turns = atoi( ValueOf( ent, "num_anims" ) );
			if( turns > 0 )
			{
				UI::Hint( va( "Plays %d animations in turn, one each time it's set off (anim1 to anim%d, in Advanced).", turns, turns ) );
			}
			else
			{
				idStr start = ValueOf( ent, "start_anim" );
				UI::FieldLabel( "At the start" );
				ImGui::SetNextItemWidth( -FLT_MIN );
				if( Pick( "##startanim", ent, "Stands still", start ) )
				{
					SetAnimKey( ent, "start_anim", start );
				}
				UI::Mark( "animation_start" );
				UI::Tip( "Plays over and over from when the level starts" );
				idStr setOff = ValueOf( ent, "anim" );
				if( setOff.Icmp( "af_pose" ) == 0 )
				{
					setOff.Clear();
				}
				UI::FieldLabel( "When set off" );
				ImGui::SetNextItemWidth( -FLT_MIN );
				if( Pick( "##anim", ent, "Nothing", setOff ) )
				{
					SetAnimKey( ent, "anim", setOff );
				}
				UI::Tip( "A button, a trigger zone or a rule sets it off: it plays this once, then goes back to what it did. A rule's Play animation can play any of them" );
			}
			bool steps = false;
			for( int i = 0; i < anims.Num(); i++ )
			{
				for( int k = 0; k < anims[i].events.Num(); k++ )
				{
					steps |= anims[i].events[k].line.Find( "foot" ) >= 0;
				}
			}
			if( steps )
			{
				idStr shader = ValueOf( ent, "snd_footstep" );
				UI::FieldLabel( "Footsteps" );
				ImGui::SetNextItemWidth( -FLT_MIN );
				if( PickSound( "##footstep", "Silent: pick a sound...", shader ) )
				{
					document.BeginChange( "Footstep sound" );
					MakePlayable( ent );
					ent->epairs.Set( "snd_footstep", shader );
					document.EndChange();
				}
				UI::Tip( "The sound of its Footstep events" );
			}
			if( ValueOf( ent, "spawnclass" ).Icmp( "idAnimated" ) == 0 )
			{
				bool solid = ValueOf( ent, "mins" ).Length() > 0 && ValueOf( ent, "maxs" ).Length() > 0;
				if( ImGui::Checkbox( "Blocks the way", &solid ) )
				{
					document.BeginChange( "Blocks the way" );
					SetSolid( ent, solid );
					document.EndChange();
				}
				UI::Tip( "Nobody can walk through it: a box around how it stands at first. The box stays there while it moves" );
			}
		}
		else
		{
			UI::Hint( "It decides by itself which to play. A rule's Play animation can ask it for one." );
		}
		if( ImGui::Button( va( ICON_PLAY "  Its %d animation%s", anims.Num(), anims.Num() == 1 ? "" : "s" ) ) )
		{
			openPanel = true;
			thing = ent->epairs.GetString( "name" );
			if( Find( anims, anim ) == NULL )
			{
				const idStr start = ValueOf( ent, "start_anim" );
				anim = Find( anims, start ) != NULL ? start : anims[0].name;
			}
		}
		UI::Mark( "animation_open" );
		UI::Tip( "Opens the Animation panel, where they're played, with sounds and other events on their frames" );
	}
	UI::EndCard();
	return openPanel;
}

/*
-------------------------------------------------------------------------------
	the panel
-------------------------------------------------------------------------------
*/

enum eventArg_t
{
	EV_NONE,
	EV_SOUND,
	EV_THING,
	EV_TEXT
};

struct eventKind_t
{
	const char*	word;		// in the definition
	const char*	label;
	int			depth;
	eventArg_t	arg;
	const char*	hint;		// in the empty field
	const char*	help;
};

static const eventKind_t eventKinds[] =
{
	{ "sound",				"Play a sound",			0, EV_SOUND,	"",								"A sound at this moment, from where it is" },
	{ "footstep",			"Footstep",				0, EV_NONE,		"",								"Its footstep sound. Characters pick one for the floor they're on" },
	{ "leftfoot",			"Left footstep",		1, EV_NONE,		"",								"As Footstep, for the left foot" },
	{ "rightfoot",			"Right footstep",		1, EV_NONE,		"",								"As Footstep, for the right foot" },
	{ "trigger",			"Set off",				1, EV_THING,	"",								"Sets off a thing in the level. Everything with this model does it" },
	{ "sound_voice",		"Say",					1, EV_SOUND,	"",								"A sound from its mouth: only one at a time" },
	{ "sound_weapon",		"Weapon sound",			2, EV_SOUND,	"",								"A sound from its weapon: only one at a time" },
	{ "sound_body",			"Body sound",			2, EV_SOUND,	"",								"A sound from its body: only one at a time" },
	{ "fx",					"Effect",				1, EV_TEXT,		"fx/smoke",						"Starts an effect (an fx file)" },
	{ "skin",				"Change its skin",		1, EV_TEXT,		"skins/mine",					"Shows it in another skin; none puts its own back" },
	{ "attack_begin",		"Attack begins",		1, EV_TEXT,		"melee_zombie_hand",			"From here until Attack ends, what it touches is hurt (a damage definition)" },
	{ "attack_end",			"Attack ends",			1, EV_NONE,		"",								"Stops what Attack begins started" },
	{ "melee",				"Hit up close",			1, EV_TEXT,		"melee_zombie_hand",			"Hits an enemy in reach, once (a damage definition)" },
	{ "launch_missile",		"Fire from",			1, EV_TEXT,		"a bone, or barrel",			"Fires its projectile from one of its bones" },
	{ "create_missile",		"Hold a projectile at",	2, EV_TEXT,		"a bone",						"Makes its projectile in its hand, to fire later" },
	{ "muzzle_flash",		"Muzzle flash at",		1, EV_TEXT,		"a bone",						"The light of its gun going off" },
	{ "triggerSmokeParticle", "Smoke",				1, EV_TEXT,		"smoke_name.prt",				"Puffs a particle" },
	{ "call",				"Run a function",		2, EV_TEXT,		"map_mylevel::my_function",		"Runs a script function" },
	{ "object_call",		"Run its function",		2, EV_TEXT,		"my_function",					"Runs a function of its own script object" },
};
static const int NUM_EVENT_KINDS = sizeof( eventKinds ) / sizeof( eventKinds[0] );

static int SplitEvent( const idStr& line, idStr& arg )
{
	idLexer src( line.c_str(), line.Length(), "event", DECL_LEXER_FLAGS | LEXFL_NOERRORS | LEXFL_NOWARNINGS );
	idToken token;
	arg.Clear();
	if( !src.ReadToken( &token ) )
	{
		return -1;
	}
	const int after = src.GetFileOffset();
	for( int i = 0; i < NUM_EVENT_KINDS; i++ )
	{
		if( token.Icmp( eventKinds[i].word ) == 0 )
		{
			arg = line.Right( line.Length() - after );
			arg.Strip( ' ' );
			arg.Strip( '\t' );
			arg.Strip( '"' );
			return i;
		}
	}
	return -1;
}

static idStr EventLabel( const idStr& line )
{
	idStr arg;
	const int kind = SplitEvent( line, arg );
	if( kind < 0 )
	{
		return line;
	}
	arg.StripLeadingOnce( "imported/" );
	return arg.IsEmpty() ? idStr( eventKinds[kind].label ) : idStr( eventKinds[kind].label ) + " " + arg;
}

static bool PickSound( const char* id, const char* none, idStr& shader )
{
	bool changed = false;
	idStr shown = shader;
	shown.StripLeadingOnce( "imported/" );
	if( !ImGui::BeginCombo( id, shown.IsEmpty() ? none : shown.c_str(), ImGuiComboFlags_HeightLarge ) )
	{
		return false;
	}
	const idList<Sounds::sound_t>& sounds = Sounds::List();
	for( int i = 0; i < sounds.Num(); i++ )
	{
		const idStr name = Sounds::ShaderName( sounds[i].name );
		if( ImGui::Selectable( sounds[i].name, name.Icmp( shader ) == 0 ) )
		{
			shader = name;
			changed = true;
			if( previewSound != NULL )
			{
				previewSound( name );
			}
		}
	}
	if( sounds.Num() == 0 )
	{
		ImGui::TextDisabled( "No sounds brought in yet: drop a .wav or .ogg on the editor." );
	}
	ImGui::EndCombo();
	return changed;
}

static bool TextField( const char* id, const char* hint, idStr& value )
{
	static char buffer[256];
	static ImGuiID editing = 0;
	const ImGuiID me = ImGui::GetID( id );
	if( editing != me )
	{
		idStr::Copynz( buffer, value, sizeof( buffer ) );
	}
	char shown[256];
	idStr::Copynz( shown, editing == me ? buffer : value.c_str(), sizeof( shown ) );
	ImGui::InputTextWithHint( id, hint, shown, sizeof( shown ) );
	if( ImGui::IsItemActive() )
	{
		editing = me;
		idStr::Copynz( buffer, shown, sizeof( buffer ) );
	}
	else if( editing == me )
	{
		editing = 0;
	}
	if( ImGui::IsItemDeactivatedAfterEdit() )
	{
		value = shown;
		value.Strip( ' ' );
		return true;
	}
	return false;
}

// one event's kind and what goes with it. True when line is to be written
static bool EditEvent( idStr& line, bool& incomplete )
{
	idStr arg;
	const int kind = SplitEvent( line, arg );
	bool changed = false;
	incomplete = false;
	const float width = ImGui::GetFontSize() * 9.5f;
	if( kind < 0 )
	{
		ImGui::SetNextItemWidth( ImGui::GetFontSize() * 18.0f );
		changed = TextField( "##own", "as in DOOM 3's definitions", line );
		incomplete = line.IsEmpty();
		return changed;
	}
	ImGui::SetNextItemWidth( width );
	int now = kind;
	if( ImGui::BeginCombo( "##kind", eventKinds[kind].label, ImGuiComboFlags_HeightLarge ) )
	{
		for( int i = 0; i < NUM_EVENT_KINDS; i++ )
		{
			if( eventKinds[i].depth > UI::Depth() && i != kind )
			{
				continue;
			}
			if( ImGui::Selectable( eventKinds[i].label, i == kind ) && i != kind )
			{
				now = i;
				changed = true;
				if( eventKinds[i].arg != eventKinds[kind].arg || eventKinds[i].arg == EV_TEXT )
				{
					arg.Clear();
				}
			}
			UI::Tip( eventKinds[i].help );
		}
		ImGui::EndCombo();
	}
	if( eventKinds[now].arg != EV_NONE )
	{
		ImGui::SameLine();
		ImGui::SetNextItemWidth( ImGui::GetFontSize() * 13.0f );
	}
	switch( eventKinds[now].arg )
	{
		case EV_SOUND:
		{
			changed |= PickSound( "##sound", "Pick a sound...", arg );
			if( UI::Depth() >= 2 )
			{
				ImGui::SameLine();
				ImGui::SetNextItemWidth( ImGui::GetFontSize() * 12.0f );
				changed |= TextField( "##shader", "or any sound shader", arg );
			}
			break;
		}
		case EV_THING:
			if( ImGui::BeginCombo( "##thing", arg.IsEmpty() ? "Pick a thing..." : arg.c_str(), ImGuiComboFlags_HeightLarge ) )
			{
				const idMapFile* map = document.Map();
				for( int i = 1; map != NULL && i < map->GetNumEntities(); i++ )
				{
					const char* name = map->GetEntity( i )->epairs.GetString( "name" );
					if( name[0] != '\0' && ImGui::Selectable( name, arg.Icmp( name ) == 0 ) )
					{
						arg = name;
						changed = true;
					}
				}
				ImGui::EndCombo();
			}
			break;
		case EV_TEXT:
			changed |= TextField( "##text", eventKinds[now].hint, arg );
			break;
		default:
			arg.Clear();
			break;
	}
	line = eventKinds[now].word;
	if( eventKinds[now].arg != EV_NONE )
	{
		incomplete = arg.IsEmpty();
		const bool quote = arg.Find( ' ' ) >= 0 && idStr::Icmp( eventKinds[now].word, "call" ) != 0 && idStr::Icmp( eventKinds[now].word, "object_call" ) != 0;
		line += " ";
		line += quote ? idStr( "\"" ) + arg + "\"" : arg;
	}
	return changed;
}

// the animation's length, with a mark for each event; dragging looks through it
static void DrawStrip( const anim_t& a )
{
	const float line = ImGui::GetFrameHeight();
	const ImVec2 at = ImGui::GetCursorScreenPos();
	const ImVec2 size( Max( 80.0f, ImGui::GetContentRegionAvail().x ), line * 1.6f );
	ImGui::InvisibleButton( "##strip", size );
	const bool held = ImGui::IsItemActive();
	const float pad = 8.0f * UI::Scale();
	const float width = size.x - 2.0f * pad;
	if( held && a.frames > 1 )
	{
		const float where = idMath::ClampFloat( 0.0f, 1.0f, ( ImGui::GetIO().MousePos.x - at.x - pad ) / width );
		playing = false;
		playhead = TimeOf( a, 1 + idMath::Ftoi( where * ( a.frames - 1 ) + 0.5f ) );
		Show();
	}
	ImDrawList* draw = ImGui::GetWindowDrawList();
	draw->AddRectFilled( at, ImVec2( at.x + size.x, at.y + size.y ), UI::RaisedBg(), 6.0f * UI::Scale() );
	int step = 1;
	const int steps[] = { 1, 2, 5, 10, 20, 50, 100, 200, 500, 1000 };
	for( int i = 0; i < 10 && width / Max( 1, a.frames / step ) < ImGui::GetFontSize() * 2.5f; i++ )
	{
		step = steps[i];
	}
	for( int f = 1; f <= a.frames; f += ( f == 1 && step > 1 ) ? step - 1 : step )
	{
		const float x = at.x + pad + ( a.frames > 1 ? width * ( f - 1 ) / ( a.frames - 1 ) : 0.0f );
		draw->AddLine( ImVec2( x, at.y + size.y * 0.72f ), ImVec2( x, at.y + size.y ), ImGui::GetColorU32( ImGuiCol_Border ) );
		if( x + ImGui::GetFontSize() * 2.0f < at.x + size.x )
		{
			draw->AddText( ImVec2( x + 3.0f, at.y + size.y - ImGui::GetFontSize() ), ImGui::GetColorU32( ImGuiCol_TextDisabled ), va( "%d", f ) );
		}
	}
	for( int i = 0; i < a.events.Num(); i++ )
	{
		const float x = at.x + pad + ( a.frames > 1 ? width * ( a.events[i].frame - 1 ) / ( a.frames - 1 ) : 0.0f );
		const float y = at.y + size.y * 0.32f;
		const float r = line * 0.24f;
		draw->AddQuadFilled( ImVec2( x, y - r ), ImVec2( x + r, y ), ImVec2( x, y + r ), ImVec2( x - r, y ), ImGui::GetColorU32( UI::Warn() ) );
		const ImVec2 mouse = ImGui::GetIO().MousePos;
		if( ImGui::IsItemHovered() && !held && fabsf( mouse.x - x ) <= r && fabsf( mouse.y - y ) <= r * 1.5f )
		{
			ImGui::SetTooltip( "Frame %d: %s", a.events[i].frame, EventLabel( a.events[i].line ).c_str() );
		}
	}
	const float x = at.x + pad + ( a.ms > 0 ? width * Min( 1.0f, playhead / a.ms ) : 0.0f );
	draw->AddLine( ImVec2( x, at.y ), ImVec2( x, at.y + size.y ), UI::AccentU32(), 2.0f * UI::Scale() );
}

void Draw( const char* title, bool* open )
{
	const bool visible = ImGui::Begin( title, open );
	UI::Mark( "animation_panel" );
	if( !visible || !*open )
	{
		ImGui::End();
		if( !*open )
		{
			Stop();
		}
		return;
	}
	// it follows the selection to anything that has animations
	const Selection picked = document.selection.Primary();
	if( !picked.IsEmpty() && picked.entity > 0 && document.Map() != NULL && picked.entity < document.Map()->GetNumEntities() )
	{
		const idMapEntity* ent = document.Map()->GetEntity( picked.entity );
		if( thing.Icmp( ent->epairs.GetString( "name" ) ) != 0 && DefOf( ent ).Length() > 0 )
		{
			Stop();
			thing = ent->epairs.GetString( "name" );
			problem.Clear();
		}
	}
	const int e = ThingIndex();
	const idStr def = e > 0 ? DefOf( document.Map()->GetEntity( e ) ) : idStr();
	idList<anim_t> anims;
	if( def.IsEmpty() || !List( def, anims ) )
	{
		ImGui::PushTextWrapPos( 0.0f );
		ImGui::TextDisabled( "Pick something with animations in the level: a character, or a model brought in from a .glb file that has some." );
		ImGui::PopTextWrapPos();
		if( practiceFigure != NULL && document.Map() != NULL )
		{
			if( ImGui::Button( ICON_PLUS "  Bring in the practice figure" ) )
			{
				practiceFigure();
			}
			UI::Tip( "A wooden figure that stands, walks, waves and nods, to try this with" );
		}
		ImGui::End();
		return;
	}
	const anim_t* a = Find( anims, anim );
	if( a == NULL )
	{
		Stop();
		a = &anims[0];
		anim = a->name;
		playhead = 0.0f;
	}

	// what it can do
	ImGui::BeginChild( "##list", ImVec2( ImGui::GetFontSize() * 13.0f, 0.0f ), true );
	static char filter[64] = "";
	if( anims.Num() > 12 )
	{
		UI::SearchField( "##animfilter", filter, sizeof( filter ), "Search" );
	}
	else
	{
		filter[0] = '\0';
	}
	for( int i = 0; i < anims.Num(); i++ )
	{
		if( filter[0] != '\0' && idStr::FindText( anims[i].name, filter, false ) < 0 )
		{
			continue;
		}
		ImGui::PushID( i );
		if( ImGui::Selectable( anims[i].name, a == &anims[i] ) )
		{
			problem.Clear();
			Play( anims[i].name );
			Help::Event( "animation.played" );
			a = &anims[i];
		}
		if( anims[i].events.Num() > 0 )
		{
			UI::Tip( va( "%.1f seconds, %d event%s", anims[i].ms / 1000.0f, anims[i].events.Num(), anims[i].events.Num() == 1 ? "" : "s" ) );
		}
		ImGui::PopID();
	}
	ImGui::EndChild();
	ImGui::SameLine();
	ImGui::BeginChild( "##one", ImVec2( 0.0f, 0.0f ), false );

	if( UI::ColorButton( playing ? ICON_PAUSE "  Pause" : ICON_PLAY "  Play", UI::Accent() ) )
	{
		if( playing )
		{
			playing = false;
		}
		else
		{
			const float from = playhead >= a->ms - 1.0f ? 0.0f : playhead;
			Play( anim );
			playhead = from;
			lastFrame = from > 0.0f ? FrameAt( *a, from ) : 0;
		}
	}
	UI::Mark( "animation_play" );
	UI::Tip( "Plays it on the thing in the level. It stays on the spot, even if it's a walk" );
	ImGui::SameLine();
	ImGui::Checkbox( "Over and over", &looping );
	ImGui::SameLine();
	ImGui::BeginDisabled( !posing );
	if( ImGui::Button( ICON_STOP "  Stop" ) )
	{
		Stop();
		playhead = 0.0f;
	}
	ImGui::EndDisabled();
	UI::Tip( "Puts it back as it stands in the level" );
	ImGui::SameLine();
	const int frame = FrameAt( *a, playhead );
	ImGui::TextDisabled( "%s   frame %d of %d   %.2f s", thing.c_str(), frame, a->frames, a->ms / 1000.0f );

	DrawStrip( *a );

	// what happens on its frames
	if( ImGui::Button( ICON_PLUS "  Something happens here" ) )
	{
		ImGui::OpenPopup( "##newevent" );
	}
	UI::Mark( "animation_add" );
	UI::Tip( "Adds an event on this frame: drag along the bar above to pick another" );
	static int adding = 0;
	static idStr addingLine;
	if( ImGui::BeginPopup( "##newevent" ) )
	{
		if( ImGui::IsWindowAppearing() )
		{
			adding = frame;
			addingLine = "sound";
		}
		ImGui::TextDisabled( "On frame %d", adding );
		if( UI::Depth() >= 2 )
		{
			idStr arg;
			bool own = SplitEvent( addingLine, arg ) < 0;
			if( ImGui::Checkbox( "In DOOM 3's words", &own ) )
			{
				addingLine = own ? "" : "sound";
			}
		}
		bool incomplete = false;
		EditEvent( addingLine, incomplete );
		ImGui::BeginDisabled( incomplete );
		if( UI::ColorButton( "Add", UI::Accent() ) )
		{
			SetEvent( def, anim, -1, adding, addingLine );
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndDisabled();
		ImGui::EndPopup();
	}
	if( problem.Length() > 0 )
	{
		ImGui::PushTextWrapPos( 0.0f );
		ImGui::TextColored( UI::Warn(), ICON_WARNING "  %s", problem.c_str() );
		ImGui::PopTextWrapPos();
	}

	for( int i = 0; i < a->events.Num(); i++ )
	{
		ImGui::PushID( i );
		int at = a->events[i].frame;
		ImGui::SetNextItemWidth( ImGui::GetFontSize() * 5.0f );
		static int dragged = 0;
		static int draggedEvent = -1;
		int shown = draggedEvent == i ? dragged : at;
		if( ImGui::DragInt( "##frame", &shown, 0.2f, 1, a->frames, "frame %d" ) )
		{
			dragged = idMath::ClampInt( 1, a->frames, shown );
			draggedEvent = i;
			playing = false;
			playhead = TimeOf( *a, dragged );
			Show();
		}
		bool done = false;
		if( ImGui::IsItemDeactivated() && draggedEvent == i )
		{
			done = dragged != at;
			at = dragged;
			draggedEvent = -1;
		}
		ImGui::SameLine();
		idStr line = a->events[i].line;
		bool incomplete = false;
		// a kind just picked waits for what goes with it
		static int waiting = -1;
		static idStr waitingAnim, waitingLine;
		if( waiting == i && waitingAnim.Icmp( anim ) == 0 )
		{
			line = waitingLine;
		}
		if( EditEvent( line, incomplete ) )
		{
			waiting = -1;
			if( incomplete )
			{
				waiting = i;
				waitingAnim = anim;
				waitingLine = line;
			}
			else
			{
				done = true;
			}
		}
		ImGui::SameLine();
		const bool gone = ImGui::Button( ICON_DELETE "##goaway" );
		UI::Tip( "Take it away" );
		ImGui::PopID();
		if( gone || done )
		{
			SetEvent( def, anim, i, at, gone ? "" : line.c_str() );
			break;		// they were read again
		}
	}
	if( a->events.Num() == 0 )
	{
		UI::Hint( "Nothing happens on its frames yet. A walk wants a footstep each time a foot lands." );
	}
	if( UI::Depth() >= 1 && a->owner.Length() > 0 )
	{
		UI::Hint( a->owner.Icmp( def ) == 0 ? va( "Everything with this model shares these (%s, in %s).", a->owner.c_str(), FindDef( a->owner )->GetFileName() )
				  : va( "This animation comes from %s, in %s. Everything that uses it shares its events.", a->owner.c_str(), FindDef( a->owner )->GetFileName() ) );
	}
	ImGui::EndChild();
	ImGui::End();
}

/*
-------------------------------------------------------------------------------
	problems and commands
-------------------------------------------------------------------------------
*/

void AddProblems( const idMapFile* map, idList<Problems::problem_t>& out )
{
	for( int e = 1; map != NULL && e < map->GetNumEntities(); e++ )
	{
		const idMapEntity* ent = map->GetEntity( e );
		if( ValueOf( ent, "spawnclass" ).Icmp( "idAnimated" ) != 0 )
		{
			continue;
		}
		const char* keys[] = { "start_anim", "anim" };
		for( int k = 0; k < 2; k++ )
		{
			const char* wanted = ent->epairs.GetString( keys[k] );
			if( wanted[0] == '\0' || Has( ValueOf( ent, "model" ), wanted ) )
			{
				continue;
			}
			Problems::problem_t& p = out.Alloc();
			p = Problems::problem_t();
			p.code = "animation_missing";
			p.severity = Problems::SEV_ERROR;
			p.where = Selection( e );
			p.subject = wanted;
			p.text = va( "%s plays the animation %s, and its model has none called that.", ent->epairs.GetString( "name" ), wanted );
			p.next = "Pick another in its Animation card: the level won't start with one that isn't there.";
		}
	}
}

static idMapEntity* CommandThing()
{
	const Selection s = document.selection.Primary();
	return s.IsEmpty() || s.entity < 1 || document.Map() == NULL ? NULL : document.Map()->GetEntity( s.entity );
}

// editorAnim [list | play <name> | at <frame> | bones | stop | add <frame> <event...> | set <n> <frame> <event...> | remove <n> | start <name|none> | setoff <name|none>]
static void EditorAnim_f( const idCmdArgs& args )
{
	idMapEntity* ent = CommandThing();
	const idStr def = ent != NULL ? DefOf( ent ) : idStr();
	idList<anim_t> anims;
	if( def.IsEmpty() || !List( def, anims ) )
	{
		common->Printf( "editorAnim: select something with animations first\n" );
		return;
	}
	const idStr what = args.Argc() > 1 ? args.Argv( 1 ) : "list";
	const idStr name = ent->epairs.GetString( "name" );
	if( thing.Icmp( name ) != 0 )
	{
		Stop();
		thing = name;
	}
	idStr line;
	for( int i = what == "set" ? 4 : 3; i < args.Argc(); i++ )
	{
		line += i > ( what == "set" ? 4 : 3 ) ? " " : "";
		line += args.Argv( i );
	}
	bool ok = true;
	if( what == "play" )
	{
		Play( args.Argv( 2 ) );
		common->Printf( "%s plays %s\n", thing.c_str(), anim.c_str() );
	}
	else if( what == "at" )
	{
		const anim_t* a = Find( anims, anim );
		if( a != NULL )
		{
			playing = false;
			playhead = TimeOf( *a, atoi( args.Argv( 2 ) ) );
			Show();
			common->Printf( "%s is at frame %d of %s\n", thing.c_str(), FrameAt( *a, playhead ), anim.c_str() );
		}
	}
	else if( what == "stop" )
	{
		Stop();
	}
	else if( what == "bones" )
	{
		// where the bones are at the panel's time
		const idDeclModelDef* decl = FindDef( def );
		const idRenderModel* model = decl->ModelHandle();
		idJointMat* joints = ( idJointMat* )Mem_Alloc16( SIMD_ROUND_JOINTS( model->NumJoints() ) * sizeof( idJointMat ), TAG_JOINTMAT );
		idBounds bounds;
		if( Pose( def, anim, idMath::Ftoi( playhead ), model, joints, bounds ) )
		{
			for( int i = 0; i < model->NumJoints(); i++ )
			{
				const idVec3 at = joints[i].ToVec3();
				common->Printf( "bone %s at %.0f %.0f %.0f\n", model->GetJointName( ( jointHandle_t )i ), at.x + 0.001f, at.y + 0.001f, at.z + 0.001f );
			}
			common->Printf( "it takes up %.0f %.0f %.0f to %.0f %.0f %.0f\n", bounds[0].x, bounds[0].y, bounds[0].z, bounds[1].x, bounds[1].y, bounds[1].z );
		}
		Mem_Free16( joints );
	}
	else if( what == "add" )
	{
		ok = SetEvent( def, anim, -1, atoi( args.Argv( 2 ) ), line );
	}
	else if( what == "set" )
	{
		ok = SetEvent( def, anim, atoi( args.Argv( 2 ) ) - 1, atoi( args.Argv( 3 ) ), line );
	}
	else if( what == "remove" )
	{
		ok = SetEvent( def, anim, atoi( args.Argv( 2 ) ) - 1, 1, "" );
	}
	else if( what == "start" || what == "setoff" )
	{
		const idStr to = idStr::Icmp( args.Argv( 2 ), "none" ) == 0 ? "" : args.Argv( 2 );
		SetAnimKey( ent, what == "start" ? "start_anim" : "anim", to );
		common->Printf( "%s is a %s: start '%s', set off '%s'\n", name.c_str(), ent->epairs.GetString( "classname" ), ent->epairs.GetString( "start_anim" ), ent->epairs.GetString( "anim" ) );
	}
	else
	{
		common->Printf( "%s has %d animations, in %s\n", name.c_str(), anims.Num(), def.c_str() );
		for( int i = 0; i < anims.Num(); i++ )
		{
			common->Printf( "animation %s: %d frames, %.2f s, %d events, from %s\n", anims[i].name.c_str(), anims[i].frames, anims[i].ms / 1000.0f, anims[i].events.Num(), anims[i].owner.c_str() );
			for( int k = 0; k < anims[i].events.Num(); k++ )
			{
				common->Printf( "event %s %d: frame %d %s\n", anims[i].name.c_str(), k + 1, anims[i].events[k].frame, EventLabel( anims[i].events[k].line ).c_str() );
			}
		}
	}
	if( !ok )
	{
		common->Printf( "editorAnim: %s\n", problem.c_str() );
	}
}

void RegisterCommands()
{
	cmdSystem->AddCommand( "editorAnim", EditorAnim_f, CMD_FL_SYSTEM, "the selected thing's animations: editorAnim [list | play <name> | at <frame> | stop | add <frame> <event> | set <n> <frame> <event> | remove <n> | start <name>|none | setoff <name>|none]" );
}

} // namespace Anims
} // namespace DaedalusEditor

#endif
