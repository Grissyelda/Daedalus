/*
===========================================================================

Copyright (C) 2026 the Daedalus authors

This file is part of Daedalus, which is based on the Doom 3 BFG Edition GPL
Source Code and RBDOOM-3-BFG. It is free software: you can redistribute it
and/or modify it under the terms of the GNU General Public License as
published by the Free Software Foundation, either version 3 of the License,
or (at your option) any later version.

===========================================================================
*/


#include "precompiled.h"
#pragma hdrstop

#if defined( DAEDALUS_EDITOR )

#include "../../imgui/BFGimgui.h"
#include "EditorDocument.h"
#include "EditorHelp.h"
#include "EditorPdas.h"
#include "EditorRules.h"
#include "EditorSounds.h"
#include "EditorTheme.h"

namespace DaedalusEditor
{
namespace Pdas
{

const char* const	FILE_NAME = "newpdas/daedalus_pdas.pda";

static content_t	content;
static bool			contentRead = false;
static idStr		selected;			// a PDA's id, or one of the two below
static const char* const SEL_SEND = "*send";
static const char* const SEL_VIDEOS = "*videos";

/*
-------------------------------------------------------------------------------
	the file
-------------------------------------------------------------------------------
*/

// one string of the file: it can't hold a double quote, and a backslash starts a code
static idStr Quoted( const idStr& text )
{
	idStr out = text;
	out.Replace( "\\", "/" );
	out.Replace( "\"", "'" );
	out.Replace( "\r", "" );
	out.Replace( "\n", "\\n" );
	out.Replace( "\t", " " );
	return idStr( "\"" ) + out + "\"";
}

static void Line( idStr& out, const char* key, const idStr& value )
{
	if( value.Length() > 0 )
	{
		out += "\t";
		out += key;
		out += "\t\t";
		out += Quoted( value );
		out += "\n";
	}
}

static idStr FileText( const content_t& c )
{
	idStr text = "// PDAs, messages, audio logs and videos. Written by Daedalus (Content > PDAs).\n";
	for( int i = 0; i < c.pdas.Num(); i++ )
	{
		const pda_t& p = c.pdas[i];
		text += va( "\npda %s\n{\n", p.id.c_str() );
		Line( text, "name", p.name );
		Line( text, "fullname", p.fullName );
		Line( text, "title", p.title );
		Line( text, "post", p.post );
		Line( text, "id", p.number );
		Line( text, "security", p.security );
		Line( text, "icon", p.icon );
		for( int j = 0; j < p.messages.Num(); j++ )
		{
			text += va( "\tpda_email\t%s\n", p.messages[j].c_str() );
		}
		for( int j = 0; j < p.logs.Num(); j++ )
		{
			text += va( "\tpda_audio\t%s\n", p.logs[j].c_str() );
		}
		for( int j = 0; j < p.videos.Num(); j++ )
		{
			text += va( "\tpda_video\t%s\n", p.videos[j].c_str() );
		}
		text += "}\n";
	}
	for( int i = 0; i < c.messages.Num(); i++ )
	{
		const message_t& m = c.messages[i];
		text += va( "\nemail %s\n{\n", m.id.c_str() );
		Line( text, "from", m.from );
		Line( text, "to", m.to );
		Line( text, "subject", m.subject );
		Line( text, "date", m.date );
		// a line of the message to a line of the file
		text += "\ttext {\n";
		int from = 0;
		while( from < m.text.Length() )
		{
			int end = m.text.Find( '\n', from );
			end = end < 0 ? m.text.Length() : end + 1;
			text += "\t\t";
			text += Quoted( m.text.Mid( from, end - from ) );
			text += "\n";
			from = end;
		}
		text += "\t}\n}\n";
	}
	for( int i = 0; i < c.logs.Num(); i++ )
	{
		const log_t& l = c.logs[i];
		text += va( "\naudio %s\n{\n", l.id.c_str() );
		Line( text, "name", l.name );
		Line( text, "audio", l.sound );
		Line( text, "info", l.info );
		text += "}\n";
	}
	for( int i = 0; i < c.videos.Num(); i++ )
	{
		const video_t& v = c.videos[i];
		text += va( "\nvideo %s\n{\n", v.id.c_str() );
		Line( text, "name", v.name );
		Line( text, "video", v.material );
		Line( text, "preview", v.still );
		Line( text, "audio", v.sound );
		Line( text, "info", v.info );
		text += "}\n";
	}
	return text;
}

// a field by the name the file has for it; NULL when there's no such field
static idStr* Field( pda_t& p, const char* name )
{
	return idStr::Icmp( name, "name" ) == 0 ? &p.name : idStr::Icmp( name, "fullname" ) == 0 ? &p.fullName :
		   idStr::Icmp( name, "title" ) == 0 ? &p.title : idStr::Icmp( name, "post" ) == 0 ? &p.post :
		   idStr::Icmp( name, "id" ) == 0 ? &p.number : idStr::Icmp( name, "security" ) == 0 ? &p.security :
		   idStr::Icmp( name, "icon" ) == 0 ? &p.icon : NULL;
}

static idStr* Field( message_t& m, const char* name )
{
	return idStr::Icmp( name, "from" ) == 0 ? &m.from : idStr::Icmp( name, "to" ) == 0 ? &m.to :
		   idStr::Icmp( name, "subject" ) == 0 ? &m.subject : idStr::Icmp( name, "date" ) == 0 ? &m.date :
		   idStr::Icmp( name, "text" ) == 0 ? &m.text : NULL;
}

static idStr* Field( log_t& l, const char* name )
{
	return idStr::Icmp( name, "name" ) == 0 ? &l.name : idStr::Icmp( name, "audio" ) == 0 ? &l.sound :
		   idStr::Icmp( name, "info" ) == 0 ? &l.info : NULL;
}

static idStr* Field( video_t& v, const char* name )
{
	return idStr::Icmp( name, "name" ) == 0 ? &v.name : idStr::Icmp( name, "video" ) == 0 ? &v.material :
		   idStr::Icmp( name, "preview" ) == 0 ? &v.still : idStr::Icmp( name, "audio" ) == 0 ? &v.sound :
		   idStr::Icmp( name, "info" ) == 0 ? &v.info : NULL;
}

template<class T>
static void ReadFields( idLexer& src, T& item )
{
	idToken key, value;
	while( src.ReadToken( &key ) && key != "}" )
	{
		if( !src.ReadToken( &value ) )
		{
			return;
		}
		idStr* field = Field( item, key );
		if( value == "{" )
		{
			// a message's text: strings one after another
			while( src.ReadToken( &value ) && value != "}" )
			{
				if( field != NULL )
				{
					*field += value;
				}
			}
		}
		else if( field != NULL )
		{
			*field = value;
		}
	}
}

static void ReadPda( idLexer& src, pda_t& p )
{
	idToken key, value;
	while( src.ReadToken( &key ) && key != "}" && src.ReadToken( &value ) )
	{
		idStr* field = Field( p, key );
		if( field != NULL )
		{
			*field = value;
		}
		else if( key.Icmp( "pda_email" ) == 0 )
		{
			p.messages.Append( value );
		}
		else if( key.Icmp( "pda_audio" ) == 0 )
		{
			p.logs.Append( value );
		}
		else if( key.Icmp( "pda_video" ) == 0 )
		{
			p.videos.Append( value );
		}
	}
}

static void ReadFile( content_t& c )
{
	c = content_t();
	char* text = NULL;
	if( fileSystem->ReadFile( FILE_NAME, ( void** )&text ) <= 0 || text == NULL )
	{
		return;
	}
	idLexer src( text, idStr::Length( text ), FILE_NAME, LEXFL_NOERRORS | LEXFL_NOWARNINGS | LEXFL_NOSTRINGCONCAT | LEXFL_ALLOWPATHNAMES );
	idToken type, name, brace;
	while( src.ReadToken( &type ) && src.ReadToken( &name ) && src.ReadToken( &brace ) && brace == "{" )
	{
		if( type.Icmp( "pda" ) == 0 )
		{
			pda_t& p = c.pdas.Alloc();
			p = pda_t();
			p.id = name;
			ReadPda( src, p );
		}
		else if( type.Icmp( "email" ) == 0 )
		{
			message_t& m = c.messages.Alloc();
			m = message_t();
			m.id = name;
			ReadFields( src, m );
		}
		else if( type.Icmp( "audio" ) == 0 )
		{
			log_t& l = c.logs.Alloc();
			l = log_t();
			l.id = name;
			ReadFields( src, l );
		}
		else if( type.Icmp( "video" ) == 0 )
		{
			video_t& v = c.videos.Alloc();
			v = video_t();
			v.id = name;
			ReadFields( src, v );
		}
		else
		{
			src.SkipBracedSection( false );
		}
	}
	fileSystem->FreeFile( text );
}

const content_t& All()
{
	if( !contentRead )
	{
		contentRead = true;
		ReadFile( content );
	}
	return content;
}

static bool Write( const content_t& c, const char* label )
{
	// with no file yet, undo goes back to an empty one: a file taken away would leave what was read in memory
	idStr before = FileText( content_t() );
	char* old = NULL;
	if( fileSystem->ReadFile( FILE_NAME, ( void** )&old ) >= 0 && old != NULL )
	{
		before = old;
		fileSystem->FreeFile( old );
	}
	const idStr after = FileText( c );
	if( fileSystem->WriteFile( FILE_NAME, after.c_str(), after.Length(), "fs_basepath" ) != after.Length() )
	{
		common->Warning( "Couldn't write %s", FILE_NAME );
		return false;
	}
	declManager->ReloadFile( FILE_NAME, true );
	content = c;
	contentRead = true;
	if( document.IsOpen() && !document.IsChangeOpen() )
	{
		document.BeginChange( label );
		document.RecordFileWrite( FILE_NAME, true, before, after );
		document.EndChange();
	}
	return true;
}

void FilesRestored()
{
	if( fileSystem->ReadFile( FILE_NAME, NULL, NULL ) > 0 )
	{
		declManager->ReloadFile( FILE_NAME, true );
	}
	contentRead = false;
}

/*
-------------------------------------------------------------------------------
	changes
-------------------------------------------------------------------------------
*/

template<class T>
static int IndexOf( const idList<T>& list, const char* id )
{
	for( int i = 0; i < list.Num(); i++ )
	{
		if( list[i].id.Icmp( id ) == 0 )
		{
			return i;
		}
	}
	return -1;
}

// a name the .pda file can use, that nothing else has: "guard_1"
static idStr FreeId( const content_t& c, declType_t type, const char* words )
{
	idStr base;
	for( const char* s = words; *s != '\0' && base.Length() < 32; s++ )
	{
		const char ch = idStr::ToLower( *s );
		if( ( ch >= 'a' && ch <= 'z' ) || ( ch >= '0' && ch <= '9' ) )
		{
			base += ch;
		}
		else if( base.Length() > 0 && base[base.Length() - 1] != '_' )
		{
			base += '_';
		}
	}
	base.StripTrailing( '_' );
	if( base.IsEmpty() || ( base[0] >= '0' && base[0] <= '9' ) )
	{
		base = idStr( "pda_" ) + base;
	}
	for( int n = 1; ; n++ )
	{
		const idStr id = va( "%s_%d", base.c_str(), n );
		if( declManager->FindType( type, id, false ) == NULL && IndexOf( c.pdas, id ) < 0 && IndexOf( c.messages, id ) < 0 && IndexOf( c.logs, id ) < 0 && IndexOf( c.videos, id ) < 0 )
		{
			return id;
		}
	}
}

idStr AddPda( const char* name )
{
	content_t c = All();
	pda_t& p = c.pdas.Alloc();
	p = pda_t();
	p.id = FreeId( c, DECL_PDA, name );
	p.name = name;
	p.fullName = name;
	const idStr id = p.id;
	return Write( c, "New PDA" ) ? id : idStr();
}

idStr AddMessage( const char* pda )
{
	content_t c = All();
	const int at = pda != NULL ? IndexOf( c.pdas, pda ) : -1;
	if( pda != NULL && at < 0 )
	{
		return "";
	}
	message_t m;
	m.id = FreeId( c, DECL_EMAIL, pda != NULL ? va( "%s_message", pda ) : "message" );
	m.subject = "Subject";
	m.from = pda != NULL ? "" : "Unknown";
	c.messages.Append( m );
	if( at >= 0 )
	{
		c.pdas[at].messages.Append( m.id );
	}
	return Write( c, "New message" ) ? m.id : idStr();
}

idStr AddLog( const char* pda )
{
	content_t c = All();
	const int at = IndexOf( c.pdas, pda );
	if( at < 0 )
	{
		return "";
	}
	log_t l;
	l.id = FreeId( c, DECL_AUDIO, va( "%s_log", pda ) );
	l.name = "Audio log";
	c.logs.Append( l );
	c.pdas[at].logs.Append( l.id );
	return Write( c, "New audio log" ) ? l.id : idStr();
}

idStr AddVideo()
{
	content_t c = All();
	video_t v;
	v.id = FreeId( c, DECL_VIDEO, "video" );
	v.name = "Video";
	c.videos.Append( v );
	return Write( c, "New video" ) ? v.id : idStr();
}

static void RemoveMessage( content_t& c, const char* id )
{
	const int at = IndexOf( c.messages, id );
	if( at >= 0 )
	{
		c.messages.RemoveIndex( at );
	}
}

static void RemoveLog( content_t& c, const char* id )
{
	const int at = IndexOf( c.logs, id );
	if( at >= 0 )
	{
		c.logs.RemoveIndex( at );
	}
}

static void RemoveName( idStrList& list, const char* id )
{
	for( int i = list.Num() - 1; i >= 0; i-- )
	{
		if( list[i].Icmp( id ) == 0 )
		{
			list.RemoveIndex( i );
		}
	}
}

bool Remove( const char* id )
{
	content_t c = All();
	const int pda = IndexOf( c.pdas, id );
	const char* label = "Delete PDA";
	if( pda >= 0 )
	{
		const pda_t p = c.pdas[pda];
		c.pdas.RemoveIndex( pda );
		for( int i = 0; i < p.messages.Num(); i++ )
		{
			RemoveMessage( c, p.messages[i] );
		}
		for( int i = 0; i < p.logs.Num(); i++ )
		{
			RemoveLog( c, p.logs[i] );
		}
	}
	else if( IndexOf( c.messages, id ) >= 0 )
	{
		label = "Delete message";
		RemoveMessage( c, id );
		for( int i = 0; i < c.pdas.Num(); i++ )
		{
			RemoveName( c.pdas[i].messages, id );
		}
	}
	else if( IndexOf( c.logs, id ) >= 0 )
	{
		label = "Delete audio log";
		RemoveLog( c, id );
		for( int i = 0; i < c.pdas.Num(); i++ )
		{
			RemoveName( c.pdas[i].logs, id );
		}
	}
	else if( IndexOf( c.videos, id ) >= 0 )
	{
		label = "Delete video";
		c.videos.RemoveIndex( IndexOf( c.videos, id ) );
		for( int i = 0; i < c.pdas.Num(); i++ )
		{
			RemoveName( c.pdas[i].videos, id );
		}
	}
	else
	{
		return false;
	}
	return Write( c, label );
}

bool Set( const char* id, const char* name, const char* value )
{
	content_t c = All();
	idStr* field = NULL;
	int at;
	if( ( at = IndexOf( c.pdas, id ) ) >= 0 )
	{
		field = Field( c.pdas[at], name );
	}
	else if( ( at = IndexOf( c.messages, id ) ) >= 0 )
	{
		field = Field( c.messages[at], name );
	}
	else if( ( at = IndexOf( c.logs, id ) ) >= 0 )
	{
		field = Field( c.logs[at], name );
	}
	else if( ( at = IndexOf( c.videos, id ) ) >= 0 )
	{
		field = Field( c.videos[at], name );
	}
	if( field == NULL || field->Cmp( value ) == 0 )
	{
		return false;
	}
	*field = value;
	return Write( c, "Change PDA" );
}

/*
-------------------------------------------------------------------------------
	what others ask
-------------------------------------------------------------------------------
*/

bool IsInAPda( const char* message )
{
	const content_t& c = All();
	for( int i = 0; i < c.pdas.Num(); i++ )
	{
		for( int j = 0; j < c.pdas[i].messages.Num(); j++ )
		{
			if( c.pdas[i].messages[j].Icmp( message ) == 0 )
			{
				return true;
			}
		}
	}
	return false;
}

bool MessageExists( const char* message )
{
	return message[0] != '\0' && ( IndexOf( All().messages, message ) >= 0 || declManager->FindType( DECL_EMAIL, message, false ) != NULL );
}

bool PdaExists( const char* pda )
{
	return pda[0] != '\0' && ( IndexOf( All().pdas, pda ) >= 0 || declManager->FindType( DECL_PDA, pda, false ) != NULL );
}

idStr MessageWords( const char* message )
{
	idStr subject, from;
	const int at = IndexOf( All().messages, message );
	if( at >= 0 )
	{
		subject = content.messages[at].subject;
		from = content.messages[at].from;
	}
	else if( message[0] != '\0' )
	{
		const idDeclEmail* email = static_cast<const idDeclEmail*>( declManager->FindType( DECL_EMAIL, message, false ) );
		if( email != NULL )
		{
			subject = email->GetSubject();
			from = email->GetFrom();
		}
	}
	if( subject.IsEmpty() )
	{
		return message;
	}
	return from.IsEmpty() ? subject : idStr( va( "%s, from %s", subject.c_str(), from.c_str() ) );
}

idStr PdaWords( const char* pda )
{
	const int at = IndexOf( All().pdas, pda );
	if( at >= 0 )
	{
		return content.pdas[at].name.Length() > 0 ? content.pdas[at].name : content.pdas[at].id;
	}
	const idDeclPDA* decl = pda[0] != '\0' ? static_cast<const idDeclPDA*>( declManager->FindType( DECL_PDA, pda, false ) ) : NULL;
	return decl != NULL && decl->GetPdaName()[0] != '\0' ? decl->GetPdaName() : pda;
}

void Sounds( idStrList& shaders )
{
	const content_t& c = All();
	for( int i = 0; i < c.logs.Num(); i++ )
	{
		shaders.AddUnique( c.logs[i].sound );
	}
	for( int i = 0; i < c.videos.Num(); i++ )
	{
		shaders.AddUnique( c.videos[i].sound );
	}
}

void AddProblems( const idMapFile* map, idList<Problems::problem_t>& out )
{
	if( map == NULL )
	{
		return;
	}
	const content_t& c = All();
	idStrList given;
	idList<Rules::do_t> dos;
	for( int e = 0; e < map->GetNumEntities(); e++ )
	{
		Rules::Read( map->GetEntity( e ), dos );
		for( int i = 0; i < dos.Num(); i++ )
		{
			if( dos[i].kind == Rules::DO_OBJECTIVE )
			{
				given.Append( Rules::ObjectiveTitle( dos[i].arg ) );
			}
		}
	}
	for( int e = 0; e < map->GetNumEntities(); e++ )
	{
		const idMapEntity* ent = map->GetEntity( e );
		const char* name = ent->epairs.GetString( "name" );
		const char* classname = ent->epairs.GetString( "classname" );
		if( idStr::Icmp( classname, "daedalus_pda" ) == 0 )
		{
			const char* pda = ent->epairs.GetString( "pda_name" );
			if( pda[0] == '\0' || !PdaExists( pda ) )
			{
				Problems::problem_t& p = out.Alloc();
				p = Problems::problem_t();
				p.code = "missing_pda";
				p.where = Selection( e );
				p.subject = pda;
				p.text = pda[0] == '\0' ? va( "%s isn't anybody's PDA yet, so there's nothing on it.", name ) : va( "%s is the PDA %s, which isn't there.", name, pda );
				p.next = "Pick whose it is on its PDA card. Content > PDAs makes them.";
			}
		}
		Rules::Read( ent, dos );
		for( int i = 0; i < dos.Num(); i++ )
		{
			if( dos[i].kind == Rules::DO_SEND && dos[i].arg.Length() > 0 && !MessageExists( dos[i].arg ) )
			{
				Problems::problem_t& p = out.Alloc();
				p = Problems::problem_t();
				p.code = "missing_message";
				p.where = Selection( e );
				p.subject = dos[i].arg;
				p.text = va( "%s sends the message %s, which isn't there.", name, dos[i].arg.c_str() );
				p.next = "Pick another on its Send a message card, or write one in Content > PDAs.";
			}
			else if( dos[i].kind == Rules::DO_OBJECTIVE_DONE && dos[i].arg.Length() > 0 )
			{
				bool found = false;
				for( int j = 0; j < given.Num(); j++ )
				{
					found |= given[j].Icmp( dos[i].arg ) == 0;
				}
				if( !found )
				{
					Problems::problem_t& p = out.Alloc();
					p = Problems::problem_t();
					p.code = "objective_not_given";
					p.where = Selection( e );
					p.subject = dos[i].arg;
					p.text = va( "%s finishes the objective '%s', which no Do in this level gives, so nothing happens.", name, dos[i].arg.c_str() );
					p.next = "Pick one from the list on its card, or add a Give an objective. Each level has its own objectives.";
				}
			}
		}
	}
	// what's on the PDAs: a log that can't be heard
	for( int i = 0; i < c.logs.Num(); i++ )
	{
		if( c.logs[i].sound.IsEmpty() || declManager->FindType( DECL_SOUND, c.logs[i].sound, false ) == NULL )
		{
			Problems::problem_t& p = out.Alloc();
			p = Problems::problem_t();
			p.code = "log_no_sound";
			p.subject = c.logs[i].id;
			const idStr lacks = c.logs[i].sound.IsEmpty() ? idStr( "no sound yet" ) : idStr( va( "the sound %s, which isn't there", c.logs[i].sound.c_str() ) );
			p.text = va( "The audio log '%s' has %s.", c.logs[i].name.c_str(), lacks.c_str() );
			p.next = "Pick its sound in Content > PDAs. Drop a .wav or .ogg on the editor to bring one in.";
		}
	}
}

/*
-------------------------------------------------------------------------------
	the Content tab
-------------------------------------------------------------------------------
*/

void Select( const char* id )
{
	selected = id;
}

// a text field that writes when it's left; true when it changed
static bool EditText( const char* label, const char* hint, const idStr& value, idStr& changed, int lines = 1 )
{
	static char buffer[8192];
	static ImGuiID editing = 0;
	UI::FieldLabel( label );
	ImGui::PushID( label );
	const ImGuiID id = ImGui::GetID( "##field" );
	char* text = buffer;
	char shown[8192];
	bool longText = false;
	if( editing != id )
	{
		idStr::Copynz( shown, value.c_str(), sizeof( shown ) );
		text = shown;
	}
	ImGui::SetNextItemWidth( -FLT_MIN );
	if( lines > 1 )
	{
		ImGui::InputTextMultiline( "##field", text, sizeof( buffer ), ImVec2( -FLT_MIN, ImGui::GetTextLineHeight() * ( lines + 1 ) ) );
		// the field doesn't wrap: with a line too long for it, the words as they'll be read
		if( ImGui::CalcTextSize( text ).x > ImGui::GetItemRectSize().x )
		{
			longText = true;
		}
	}
	else
	{
		ImGui::InputTextWithHint( "##field", hint, text, sizeof( buffer ) );
	}
	bool done = false;
	if( ImGui::IsItemActivated() )
	{
		editing = id;
		idStr::Copynz( buffer, text, sizeof( buffer ) );
	}
	if( ImGui::IsItemDeactivated() )
	{
		if( ImGui::IsItemDeactivatedAfterEdit() && value.Cmp( text ) != 0 )
		{
			changed = text;
			done = true;
		}
		if( editing == id )
		{
			editing = 0;
		}
	}
	if( longText )
	{
		ImGui::PushStyleColor( ImGuiCol_Text, UI::Muted() );
		ImGui::TextWrapped( "%s", text );
		ImGui::PopStyleColor();
	}
	ImGui::PopID();
	return done;
}

// a sound for a log: the ones brought in, then (Understand) any the game has, by its name
static bool PickSound( const char* label, const idStr& value, idStr& changed )
{
	UI::FieldLabel( label );
	ImGui::PushID( label );
	bool done = false;
	idStr shown = value;
	if( shown.IcmpPrefix( "imported/" ) == 0 )
	{
		shown = shown.Right( shown.Length() - 9 );
	}
	ImGui::SetNextItemWidth( -FLT_MIN );
	if( ImGui::BeginCombo( "##sound", shown.Length() > 0 ? shown.c_str() : "Pick a sound..." ) )
	{
		const idList<Sounds::sound_t>& sounds = DaedalusEditor::Sounds::List();
		for( int i = 0; i < sounds.Num(); i++ )
		{
			const idStr shader = DaedalusEditor::Sounds::ShaderName( sounds[i].name );
			if( ImGui::Selectable( sounds[i].name.c_str(), shader.Icmp( value ) == 0 ) )
			{
				changed = shader;
				done = true;
			}
		}
		if( sounds.Num() == 0 )
		{
			ImGui::TextDisabled( "No sounds brought in yet: drop a .wav or .ogg on the editor." );
		}
		if( UI::Depth() >= 1 )
		{
			ImGui::Separator();
			static char name[128];
			ImGui::SetNextItemWidth( 260.0f * UI::Scale() );
			if( ImGui::InputTextWithHint( "##soundname", "or a game sound, by its name", name, sizeof( name ), ImGuiInputTextFlags_EnterReturnsTrue ) && name[0] != '\0' )
			{
				changed = name;
				done = true;
				name[0] = '\0';
				ImGui::CloseCurrentPopup();
			}
		}
		ImGui::EndCombo();
	}
	ImGui::PopID();
	return done;
}

struct change_t
{
	idStr	id;
	idStr	field;
	idStr	value;
	idStr	remove;			// an id
	bool	addMessage = false;
	bool	addLog = false;
	bool	addVideo = false;
};

static void EditField( change_t& change, const char* id, const char* field, const char* label, const char* hint, const idStr& value, int lines = 1 )
{
	idStr changed;
	if( EditText( label, hint, value, changed, lines ) )
	{
		change.id = id;
		change.field = field;
		change.value = changed;
	}
}

static void DrawMessage( const message_t& m, change_t& change )
{
	ImGui::PushID( m.id );
	if( UI::BeginCard( m.id, ICON_BOOK, m.subject.Length() > 0 ? m.subject.c_str() : "(no subject)" ) )
	{
		EditField( change, m.id, "from", "From", "who sent it", m.from );
		if( UI::Depth() >= 1 )
		{
			EditField( change, m.id, "to", "To", "who it was sent to", m.to );
			EditField( change, m.id, "date", "Date", "shown beside it in the list", m.date );
		}
		EditField( change, m.id, "subject", "Subject", "what it's about", m.subject );
		EditField( change, m.id, "text", "Message", "", m.text, 6 );
		if( UI::Depth() >= 2 )
		{
			ImGui::TextDisabled( "email %s in %s", m.id.c_str(), FILE_NAME );
		}
		if( ImGui::SmallButton( ICON_DELETE "  Delete message" ) )
		{
			change.remove = m.id;
		}
	}
	UI::EndCard();
	ImGui::PopID();
}

static void DrawLog( const log_t& l, change_t& change )
{
	ImGui::PushID( l.id );
	if( UI::BeginCard( l.id, ICON_PLAY, l.name.Length() > 0 ? l.name.c_str() : "(no name)" ) )
	{
		EditField( change, l.id, "name", "Name", "in the list", l.name );
		idStr sound;
		if( PickSound( "Sound", l.sound, sound ) )
		{
			change.id = l.id;
			change.field = "audio";
			change.value = sound;
		}
		EditField( change, l.id, "info", "Words", "", l.info, 4 );
		UI::Tip( "Shown under it: what's said, for players who can't hear it." );
		if( UI::Depth() >= 2 )
		{
			ImGui::TextDisabled( "audio %s in %s", l.id.c_str(), FILE_NAME );
		}
		if( ImGui::SmallButton( ICON_DELETE "  Delete audio log" ) )
		{
			change.remove = l.id;
		}
	}
	UI::EndCard();
	ImGui::PopID();
}

static void DrawVideo( const video_t& v, change_t& change )
{
	ImGui::PushID( v.id );
	if( UI::BeginCard( v.id, ICON_VIEW_3D, v.name.Length() > 0 ? v.name.c_str() : "(no name)" ) )
	{
		EditField( change, v.id, "name", "Name", "in the list", v.name );
		EditField( change, v.id, "video", "Video", "a material with a videoMap", v.material );
		EditField( change, v.id, "preview", "Still", "the material shown before it plays", v.still );
		idStr sound;
		if( PickSound( "Sound", v.sound, sound ) )
		{
			change.id = v.id;
			change.field = "audio";
			change.value = sound;
		}
		EditField( change, v.id, "info", "Words", "", v.info, 3 );
		if( UI::Depth() >= 2 )
		{
			ImGui::TextDisabled( "video %s in %s", v.id.c_str(), FILE_NAME );
		}
		if( ImGui::SmallButton( ICON_DELETE "  Delete video" ) )
		{
			change.remove = v.id;
		}
	}
	UI::EndCard();
	ImGui::PopID();
}

static void DrawPda( const pda_t& p, change_t& change, idStr& place )
{
	if( ImGui::Button( ICON_PLUS "  Put it in the level" ) )
	{
		place = p.id;
	}
	UI::Tip( "Where the middle of the view points. The player picks it up and reads it." );
	ImGui::SameLine();
	if( ImGui::Button( ICON_DELETE "  Delete PDA" ) )
	{
		change.remove = p.id;
	}
	UI::Tip( "Its messages and audio logs go with it. Undo brings them back." );
	ImGui::Spacing();

	EditField( change, p.id, "name", "Name", "in the player's list", p.name );
	EditField( change, p.id, "fullname", "Full name", "Dr. Kim Vale", p.fullName );
	EditField( change, p.id, "title", "Job", "Night guard", p.title );
	EditField( change, p.id, "post", "Place", "Loading dock", p.post );
	if( UI::Depth() >= 1 )
	{
		EditField( change, p.id, "security", "Clearance", "shown on the player's own PDA once they have it", p.security );
	}
	if( UI::Depth() >= 2 )
	{
		EditField( change, p.id, "id", "Number", "", p.number );
		EditField( change, p.id, "icon", "Picture", "a material", p.icon );
		ImGui::TextDisabled( "pda %s in %s", p.id.c_str(), FILE_NAME );
	}

	ImGui::Spacing();
	UI::SectionLabel( "Messages" );
	for( int i = 0; i < p.messages.Num(); i++ )
	{
		const int at = IndexOf( content.messages, p.messages[i] );
		if( at >= 0 )
		{
			DrawMessage( content.messages[at], change );
		}
	}
	change.addMessage = ImGui::Button( ICON_PLUS "  New message" );
	ImGui::Spacing();
	UI::SectionLabel( "Audio logs" );
	for( int i = 0; i < p.logs.Num(); i++ )
	{
		const int at = IndexOf( content.logs, p.logs[i] );
		if( at >= 0 )
		{
			DrawLog( content.logs[at], change );
		}
	}
	change.addLog = ImGui::Button( ICON_PLUS "  New audio log" );
}

idStr Draw()
{
	const content_t& c = All();
	idStr place;
	change_t change;

	ImGui::BeginChild( "pdalist", ImVec2( 200.0f * UI::Scale(), 0.0f ), true );
	const bool add = ImGui::Button( ICON_PLUS "  New PDA", ImVec2( -FLT_MIN, 0.0f ) );
	UI::Tip( "Something to find: who left it, their messages and their audio logs" );
	ImGui::Spacing();
	if( selected != SEL_SEND && selected != SEL_VIDEOS && IndexOf( c.pdas, selected ) < 0 )
	{
		selected = c.pdas.Num() > 0 ? c.pdas[0].id.c_str() : "";
	}
	for( int i = 0; i < c.pdas.Num(); i++ )
	{
		if( ImGui::Selectable( va( ICON_BOOK "  %s##%s", c.pdas[i].name.c_str(), c.pdas[i].id.c_str() ), selected == c.pdas[i].id ) )
		{
			selected = c.pdas[i].id;
		}
	}
	if( c.pdas.Num() > 0 )
	{
		ImGui::Separator();
	}
	if( ImGui::Selectable( ICON_INFO "  Messages to send", selected == SEL_SEND ) )
	{
		selected = SEL_SEND;
	}
	UI::Tip( "Messages that come to the player's own PDA when a Do sends them" );
	if( UI::Depth() >= 1 && ImGui::Selectable( ICON_VIEW_3D "  Videos", selected == SEL_VIDEOS ) )
	{
		selected = SEL_VIDEOS;
	}
	ImGui::EndChild();
	ImGui::SameLine();

	ImGui::BeginChild( "pdapage" );
	if( selected == SEL_SEND )
	{
		UI::Hint( "On a door, button or trigger zone, Do: Send a message puts one of these on the player's own PDA." );
		for( int i = 0; i < c.messages.Num(); i++ )
		{
			if( !IsInAPda( c.messages[i].id ) )
			{
				DrawMessage( c.messages[i], change );
			}
		}
		change.addMessage = ImGui::Button( ICON_PLUS "  New message" );
	}
	else if( selected == SEL_VIDEOS )
	{
		UI::Hint( "Videos go on the player's own PDA: with a PDA that has them (its pda_video), or an item with a \"video\" setting, as DOOM 3's do." );
		for( int i = 0; i < c.videos.Num(); i++ )
		{
			DrawVideo( c.videos[i], change );
		}
		change.addVideo = ImGui::Button( ICON_PLUS "  New video" );
	}
	else if( IndexOf( c.pdas, selected ) >= 0 )
	{
		DrawPda( c.pdas[IndexOf( c.pdas, selected )], change, place );
	}
	else
	{
		UI::Hint( "PDAs are how DOOM 3 tells its story: something somebody left, with their messages and voice on it. Make one, write a message, and put it in the level. The player opens theirs with Tab." );
	}
	ImGui::EndChild();

	// after drawing: a change replaces the lists
	if( change.id.Length() > 0 )
	{
		Set( change.id, change.field, change.value );
	}
	if( change.remove.Length() > 0 )
	{
		Remove( change.remove );
	}
	if( add )
	{
		selected = AddPda( "Somebody" );
		Help::Event( "pda.new" );
	}
	if( change.addMessage )
	{
		AddMessage( selected == SEL_SEND ? NULL : idStr( selected ).c_str() );
		Help::Event( "pda.message" );
	}
	if( change.addLog )
	{
		AddLog( idStr( selected ) );
	}
	if( change.addVideo )
	{
		AddVideo();
	}
	return place;
}

/*
-------------------------------------------------------------------------------
	console commands, for tests and scripts
-------------------------------------------------------------------------------
*/

static void EditorPdas_f( const idCmdArgs& args )
{
	const idStr what = args.Argc() > 1 ? args.Argv( 1 ) : "";
	if( what == "new" && args.Argc() == 3 )
	{
		common->Printf( "pdas: made %s\n", AddPda( args.Argv( 2 ) ).c_str() );
	}
	else if( what == "message" && args.Argc() <= 3 )
	{
		common->Printf( "pdas: made %s\n", AddMessage( args.Argc() == 3 ? args.Argv( 2 ) : NULL ).c_str() );
	}
	else if( what == "log" && args.Argc() == 3 )
	{
		common->Printf( "pdas: made %s\n", AddLog( args.Argv( 2 ) ).c_str() );
	}
	else if( what == "video" )
	{
		common->Printf( "pdas: made %s\n", AddVideo().c_str() );
	}
	else if( what == "set" && args.Argc() == 5 )
	{
		idStr value = args.Argv( 4 );
		value.Replace( "|", "\n" );		// a config file can't hold a line break
		if( !Set( args.Argv( 2 ), args.Argv( 3 ), value ) )
		{
			common->Printf( "pdas: nothing changed\n" );
		}
	}
	else if( what == "remove" && args.Argc() == 3 )
	{
		if( !Remove( args.Argv( 2 ) ) )
		{
			common->Printf( "pdas: no %s\n", args.Argv( 2 ) );
		}
	}
	else if( what.Length() > 0 )
	{
		common->Printf( "usage: editorPdas [new <name>] [message [<pda>]] [log <pda>] [video] [set <id> <field> <value>] [remove <id>]\n" );
		return;
	}
	const content_t& c = All();
	int sending = 0;
	for( int i = 0; i < c.messages.Num(); i++ )
	{
		sending += IsInAPda( c.messages[i].id ) ? 0 : 1;
	}
	common->Printf( "pdas: %d PDAs, %d messages (%d to send), %d audio logs, %d videos\n", c.pdas.Num(), c.messages.Num(), sending, c.logs.Num(), c.videos.Num() );
}

void RegisterCommands()
{
	cmdSystem->AddCommand( "editorPdas", EditorPdas_f, CMD_FL_SYSTEM, "lists or changes the project's PDAs: editorPdas [new|message|log|video|set|remove] ..." );
}

} // namespace Pdas
} // namespace DaedalusEditor

#endif
