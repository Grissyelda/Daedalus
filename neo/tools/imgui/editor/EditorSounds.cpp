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

#include "precompiled.h"
#pragma hdrstop

#if defined( DAEDALUS_EDITOR )

#include "EditorSounds.h"
#include "EditorAssets.h"

#include "../../../libs/oggvorbis/ogg/ogg.h"
#include "../../../libs/oggvorbis/vorbis/vorbisfile.h"

// sound/snd_decoder.cpp: opens an Ogg Vorbis stream over an engine file
extern int ov_openFile( idFile* f, OggVorbis_File* vf );

namespace DaedalusEditor
{
namespace Sounds
{

static const char* SETTINGS_MARK = "daedalus-sound";
static const int MAX_SECONDS = 600;		// ten minutes: longer files are cut there

static idList<sound_t> sounds;
static bool soundsRead = false;

bool IsSoundFile( const char* path )
{
	idStr ext;
	idStr( path ).ExtractFileExtension( ext );
	return ext.Icmp( "wav" ) == 0 || ext.Icmp( "ogg" ) == 0;
}

idStr ShaderName( const char* name )
{
	return va( "imported/%s", name );
}

idStr FilePath( const char* name )
{
	return va( "sound/imported_%s.sndshd", name );
}

idStr NameFromFile( const char* osPath )
{
	idStr stem = osPath;
	stem.BackSlashesToSlashes();
	stem.StripPath();
	stem.StripFileExtension();
	idStr out;
	for( int i = 0; i < stem.Length(); i++ )
	{
		const char c = idStr::ToLower( stem[i] );
		if( ( c >= 'a' && c <= 'z' ) || ( c >= '0' && c <= '9' ) )
		{
			out += c;
		}
		else if( out.Length() > 0 && out[out.Length() - 1] != '_' )
		{
			out += '_';
		}
	}
	out.StripTrailing( '_' );
	return out.Length() > 0 ? out : idStr( "sound" );
}

/*
-------------------------------------------------------------------------------
	reading sound files: everything comes out as 16-bit samples, interleaved
-------------------------------------------------------------------------------
*/

struct pcm_t
{
	int				rate = 0;
	int				channels = 0;		// 1 or 2
	idList<short>	samples;			// frames * channels
};

static bool ReadOsFile( const char* osPath, idList<byte>& bytes )
{
	idFile* f = fileSystem->OpenExplicitFileRead( osPath );
	if( f == NULL )
	{
		return false;
	}
	bytes.SetNum( f->Length() );
	const int read = bytes.Num() > 0 ? f->Read( bytes.Ptr(), bytes.Num() ) : 0;
	fileSystem->CloseFile( f );
	return read == bytes.Num() && bytes.Num() > 0;
}

static unsigned int U32( const byte* p )
{
	return p[0] | ( p[1] << 8 ) | ( p[2] << 16 ) | ( ( unsigned int )p[3] << 24 );
}

static unsigned short U16( const byte* p )
{
	return ( unsigned short )( p[0] | ( p[1] << 8 ) );
}

static short ToShort( float v )
{
	return ( short )idMath::ClampInt( -32768, 32767, idMath::Ftoi( v * 32767.0f ) );
}

// one sample of a frame, from any PCM or float layout, as -1..1
static float ReadSample( const byte* p, int bits, bool isFloat )
{
	if( isFloat )
	{
		if( bits == 64 )
		{
			double d;
			memcpy( &d, p, 8 );
			return ( float )d;
		}
		float f;
		memcpy( &f, p, 4 );
		return f;
	}
	switch( bits )
	{
		case 8:
			return ( p[0] - 128 ) / 128.0f;
		case 16:
			return ( short )U16( p ) / 32768.0f;
		case 24:
		{
			int v = p[0] | ( p[1] << 8 ) | ( p[2] << 16 );
			if( v & 0x800000 )
			{
				v |= ~0xFFFFFF;
			}
			return v / 8388608.0f;
		}
		case 32:
			return ( int )U32( p ) / 2147483648.0f;
	}
	return 0.0f;
}

static bool ReadWav( const idList<byte>& bytes, pcm_t& pcm, idStr& error )
{
	const byte* data = bytes.Ptr();
	const int size = bytes.Num();
	if( size < 12 || memcmp( data, "RIFF", 4 ) != 0 || memcmp( data + 8, "WAVE", 4 ) != 0 )
	{
		error = "isn't a wave file the editor can read (no RIFF/WAVE header)";
		return false;
	}
	int format = 0, channels = 0, rate = 0, bits = 0, blockAlign = 0;
	const byte* samples = NULL;
	int sampleBytes = 0;
	for( int at = 12; at + 8 <= size; )
	{
		const unsigned int chunkSize = U32( data + at + 4 );
		const byte* chunk = data + at + 8;
		const int available = Min( ( int )Min( chunkSize, ( unsigned int )0x7fffffff ), size - at - 8 );
		if( memcmp( data + at, "fmt ", 4 ) == 0 && available >= 16 )
		{
			format = U16( chunk );
			channels = U16( chunk + 2 );
			rate = U32( chunk + 4 );
			blockAlign = U16( chunk + 12 );
			bits = U16( chunk + 14 );
			if( format == 0xFFFE && available >= 26 )
			{
				format = U16( chunk + 24 );		// the sub-format's first two bytes
			}
		}
		else if( memcmp( data + at, "data", 4 ) == 0 )
		{
			samples = chunk;
			sampleBytes = available;
		}
		at += 8 + ( int )( ( chunkSize + 1 ) & ~1u );
		if( chunkSize > ( unsigned int )size )
		{
			break;
		}
	}
	const bool isFloat = format == 3;
	if( format != 1 && format != 3 )
	{
		error = format == 2 || format == 0x11 ? "is a compressed (ADPCM) wave file: save it as plain PCM or as .ogg" : "is a wave file in a kind the editor can't read: save it as plain 16-bit PCM or as .ogg";
		return false;
	}
	if( channels < 1 || rate < 4000 || rate > 192000 || samples == NULL || ( isFloat && bits != 32 && bits != 64 ) || ( !isFloat && bits != 8 && bits != 16 && bits != 24 && bits != 32 ) )
	{
		error = "is a wave file the editor can't read (its format block or sound data is missing or odd)";
		return false;
	}
	const int frameBytes = blockAlign > 0 ? blockAlign : channels * bits / 8;
	const int frames = Min( sampleBytes / frameBytes, rate * MAX_SECONDS );
	pcm.rate = rate;
	pcm.channels = Min( channels, 2 );
	pcm.samples.SetNum( frames * pcm.channels );
	for( int f = 0; f < frames; f++ )
	{
		const byte* frame = samples + f * frameBytes;
		for( int c = 0; c < pcm.channels; c++ )
		{
			pcm.samples[f * pcm.channels + c] = ToShort( ReadSample( frame + c * bits / 8, bits, isFloat ) );
		}
	}
	return frames > 0;
}

static bool ReadOgg( const char* osPath, pcm_t& pcm, idStr& error )
{
	idFile* f = fileSystem->OpenExplicitFileRead( osPath );
	if( f == NULL )
	{
		error = "couldn't be opened";
		return false;
	}
	OggVorbis_File vf;
	memset( &vf, 0, sizeof( vf ) );
	// the stream reads through the engine file, which stays ours to close
	if( ov_openFile( f, &vf ) < 0 )
	{
		fileSystem->CloseFile( f );
		error = "isn't an Ogg Vorbis file the editor can read";
		return false;
	}
	vorbis_info* info = ov_info( &vf, -1 );
	if( info == NULL || info->channels < 1 || info->rate < 4000 )
	{
		ov_clear( &vf );
		fileSystem->CloseFile( f );
		error = "is an Ogg file with no sound the editor can read";
		return false;
	}
	pcm.rate = info->rate;
	pcm.channels = Min( info->channels, 2 );
	const int maxFrames = pcm.rate * MAX_SECONDS;
	int frames = 0;
	int section = 0;
	for( ;; )
	{
		float** channelData = NULL;
		const long got = ov_read_float( &vf, &channelData, 4096, &section );
		if( got <= 0 )
		{
			break;
		}
		for( long i = 0; i < got && frames < maxFrames; i++, frames++ )
		{
			for( int c = 0; c < pcm.channels; c++ )
			{
				pcm.samples.Append( ToShort( channelData[c][i] ) );
			}
		}
		if( frames >= maxFrames )
		{
			break;
		}
	}
	ov_clear( &vf );
	fileSystem->CloseFile( f );
	if( frames == 0 )
	{
		error = "has no sound in it";
		return false;
	}
	return true;
}

static void PutU32( idList<byte>& out, unsigned int v )
{
	out.Append( v & 255 );
	out.Append( ( v >> 8 ) & 255 );
	out.Append( ( v >> 16 ) & 255 );
	out.Append( ( v >> 24 ) & 255 );
}

static void PutU16( idList<byte>& out, unsigned int v )
{
	out.Append( v & 255 );
	out.Append( ( v >> 8 ) & 255 );
}

static void PutTag( idList<byte>& out, const char* tag )
{
	for( int i = 0; i < 4; i++ )
	{
		out.Append( tag[i] );
	}
}

// a plain 16-bit PCM wave file, the kind every sound back end here reads
static bool WriteWav( const char* relativePath, const short* samples, int frames, int channels, int rate )
{
	const int dataBytes = frames * channels * 2;
	idList<byte> out;
	out.SetGranularity( 1024 );
	PutTag( out, "RIFF" );
	PutU32( out, 36 + dataBytes );
	PutTag( out, "WAVE" );
	PutTag( out, "fmt " );
	PutU32( out, 16 );
	PutU16( out, 1 );
	PutU16( out, channels );
	PutU32( out, rate );
	PutU32( out, rate * channels * 2 );
	PutU16( out, channels * 2 );
	PutU16( out, 16 );
	PutTag( out, "data" );
	PutU32( out, dataBytes );
	const int header = out.Num();
	out.SetNum( header + dataBytes );
	for( int i = 0; i < frames * channels; i++ )
	{
		out[header + i * 2] = samples[i] & 255;
		out[header + i * 2 + 1] = ( samples[i] >> 8 ) & 255;
	}
	return fileSystem->WriteFile( relativePath, out.Ptr(), out.Num(), "fs_basepath" ) == out.Num();
}

/*
-------------------------------------------------------------------------------
	the sound shader and its settings line
-------------------------------------------------------------------------------
*/

static bool ReadText( const char* relativePath, idStr& text )
{
	void* buffer = NULL;
	const int length = fileSystem->ReadFile( relativePath, &buffer );
	if( length < 0 || buffer == NULL )
	{
		text.Clear();
		return false;
	}
	text = idStr( ( const char* )buffer ).Left( length );
	fileSystem->FreeFile( buffer );
	return true;
}

static idStr Quoted( const idStr& text )
{
	idStr out = text;
	out.Replace( "\"", "'" );
	out.Replace( "\n", " " );
	out.Replace( "\r", " " );
	return out;
}

static idStr ShaderText( const sound_t& s )
{
	idStr text;
	text += "/*\n";
	text += va( "\tThe sound \"%s\", brought into the Daedalus editor.\n", s.name.c_str() );
	text += "\tThe editor writes this file from the daedalus-sound line: change the\n";
	text += "\tsound in the editor (or that line), or make a sound shader of your own\n";
	text += "\twith another name.\n";
	text += "*/\n\n";
	text += ShaderName( s.name ) + "\n{\n";
	const idStr id = s.id.Length() > 0 ? idStr( va( " id \"%s\"", s.id.c_str() ) ) : idStr();
	text += va( "\t// %s%s file \"%s\" channels %d stereo %d seconds %.2f subtitle \"%s\"\n", SETTINGS_MARK, id.c_str(), s.file.c_str(), s.channels, s.stereo ? 1 : 0, s.seconds, Quoted( s.subtitle ).c_str() );
	if( s.subtitle.Length() > 0 )
	{
		text += va( "\tsubtitle \"%s\"\n", Quoted( s.subtitle ).c_str() );
	}
	const bool mono = s.channels > 1 && !s.stereo;
	text += va( "\tsound/imported/%s%s.wav\n", s.file.c_str(), mono ? "_mono" : "" );
	text += "}\n";
	return text;
}

static bool ParseSettings( const idStr& text, sound_t& s )
{
	// the settings line itself, a comment: the file's header names the mark too
	const idStr mark = va( "// %s ", SETTINGS_MARK );
	const int at = text.Find( mark );
	if( at < 0 )
	{
		return false;
	}
	int end = at;
	while( end < text.Length() && text[end] != '\n' && text[end] != '\r' )
	{
		end++;
	}
	const idStr line = text.Mid( at + mark.Length(), end - at - mark.Length() );
	idLexer src( line.c_str(), line.Length(), "sound settings", LEXFL_NOERRORS | LEXFL_NOWARNINGS | LEXFL_ALLOWPATHNAMES | LEXFL_NOSTRINGCONCAT );
	idToken key, value;
	while( src.ReadToken( &key ) )
	{
		if( !src.ReadToken( &value ) )
		{
			break;
		}
		if( key == "id" )
		{
			s.id = value;
		}
		else if( key == "file" )
		{
			s.file = value;
		}
		else if( key == "channels" )
		{
			s.channels = atoi( value );
		}
		else if( key == "stereo" )
		{
			s.stereo = atoi( value ) != 0;
		}
		else if( key == "seconds" )
		{
			s.seconds = ( float )atof( value );
		}
		else if( key == "subtitle" )
		{
			s.subtitle = value;
		}
	}
	return s.file.Length() > 0;
}

const idList<sound_t>& List()
{
	if( !soundsRead )
	{
		Refresh();
	}
	return sounds;
}

void Refresh()
{
	soundsRead = true;
	sounds.Clear();
	// the project's own folder, read from disk: the engine's file list doesn't see files written since it started
	idStrList files;
	Sys_ListFiles( fileSystem->RelativePathToOSPath( "sound", "fs_basepath" ), "", files );
	files.SortWithTemplate( idSort_PathStr() );
	for( int i = 0; i < files.Num(); i++ )
	{
		idStr file = files[i];
		file.BackSlashesToSlashes();
		idStr ext;
		file.ExtractFileExtension( ext );
		if( file.IcmpPrefix( "imported_" ) != 0 || ext.Icmp( "sndshd" ) != 0 )
		{
			continue;
		}
		sound_t s;
		s.name = file.Right( file.Length() - 9 );
		s.name.StripFileExtension();
		idStr text;
		if( ReadText( FilePath( s.name ), text ) && ParseSettings( text, s ) )
		{
			sounds.Append( s );
		}
	}
}

const sound_t* Find( const char* name )
{
	List();
	for( int i = 0; i < sounds.Num(); i++ )
	{
		if( sounds[i].name.Icmp( name ) == 0 )
		{
			return &sounds[i];
		}
	}
	return NULL;
}

const sound_t* FindByShader( const char* shaderName )
{
	if( shaderName == NULL || idStr::Icmpn( shaderName, "imported/", 9 ) != 0 )
	{
		return NULL;
	}
	return Find( shaderName + 9 );
}

bool Save( const sound_t& s, idStr& error, bool& existedBefore, idStr* before, idStr* after )
{
	idStr old;
	existedBefore = ReadText( FilePath( s.name ), old );
	// it keeps its identity across changes; a new sound gets one
	sound_t withId = s;
	if( withId.id.Length() == 0 )
	{
		withId.id = existedBefore ? Assets::IdOnLine( old, SETTINGS_MARK ) : idStr();
		if( withId.id.Length() == 0 )
		{
			withId.id = Assets::NewId();
		}
	}
	const idStr text = ShaderText( withId );
	if( before != NULL )
	{
		*before = existedBefore ? old : idStr();
	}
	if( after != NULL )
	{
		*after = text;
	}
	if( !existedBefore || old != text )
	{
		if( fileSystem->WriteFile( FilePath( s.name ), text.c_str(), text.Length(), "fs_basepath" ) != text.Length() )
		{
			error = va( "Couldn't write %s.", FilePath( s.name ).c_str() );
			return false;
		}
		declManager->ReloadFile( FilePath( s.name ), true );
	}
	Refresh();
	return true;
}

bool Import( const char* osPath, const char* name, idStr& message, bool& existedBefore, idStr* before, idStr* after )
{
	idStr ext;
	idStr( osPath ).ExtractFileExtension( ext );
	idStr shown = osPath;
	shown.BackSlashesToSlashes();
	shown.StripPath();

	pcm_t pcm;
	idStr error;
	bool ok;
	if( ext.Icmp( "ogg" ) == 0 )
	{
		ok = ReadOgg( osPath, pcm, error );
	}
	else
	{
		idList<byte> bytes;
		if( !ReadOsFile( osPath, bytes ) )
		{
			message = va( "Couldn't read %s.", shown.c_str() );
			return false;
		}
		ok = ReadWav( bytes, pcm, error );
	}
	if( !ok )
	{
		message = va( "%s %s.", shown.c_str(), error.c_str() );
		return false;
	}

	sound_t s;
	const sound_t* old = Find( name );
	if( old != NULL )
	{
		s = *old;
	}
	s.name = name;
	s.channels = pcm.channels;
	const int frames = pcm.samples.Num() / pcm.channels;
	s.seconds = frames / ( float )pcm.rate;
	const unsigned int hash = MD5_BlockChecksum( pcm.samples.Ptr(), pcm.samples.Num() * sizeof( short ) ) ^ ( unsigned int )pcm.rate;
	s.file = va( "%s_%08x", name, hash );

	// the files are named by what's in them, so a sound that changed is a new file the game hasn't cached
	const idStr wavPath = va( "sound/imported/%s.wav", s.file.c_str() );
	if( fileSystem->ReadFile( wavPath, NULL, NULL ) <= 0 && !WriteWav( wavPath, pcm.samples.Ptr(), frames, pcm.channels, pcm.rate ) )
	{
		message = va( "Couldn't write %s.", wavPath.c_str() );
		return false;
	}
	if( pcm.channels > 1 )
	{
		const idStr monoPath = va( "sound/imported/%s_mono.wav", s.file.c_str() );
		if( fileSystem->ReadFile( monoPath, NULL, NULL ) <= 0 )
		{
			idList<short> mono;
			mono.SetNum( frames );
			for( int f = 0; f < frames; f++ )
			{
				mono[f] = ( short )( ( pcm.samples[f * 2] + pcm.samples[f * 2 + 1] ) / 2 );
			}
			if( !WriteWav( monoPath, mono.Ptr(), frames, 1, pcm.rate ) )
			{
				message = va( "Couldn't write %s.", monoPath.c_str() );
				return false;
			}
		}
	}

	if( !Save( s, error, existedBefore, before, after ) )
	{
		message = error;
		return false;
	}
	message = va( "%s the sound %s: %.1f s, %s.", existedBefore ? "Updated" : "Brought in", name, s.seconds, pcm.channels > 1 ? "stereo" : "mono" );
	return true;
}

} // namespace Sounds
} // namespace DaedalusEditor

#endif // DAEDALUS_EDITOR
