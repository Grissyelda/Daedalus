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

#include "CameraPath.h"

namespace CameraPath
{

static const char* const easeNames[EASE_NUM] = { "step", "linear", "in", "out", "inout" };

const char* EaseName( ease_t ease )
{
	return ease >= 0 && ease < EASE_NUM ? easeNames[ease] : easeNames[EASE_LINEAR];
}

ease_t EaseFromName( const char* name )
{
	for( int i = 0; i < EASE_NUM; i++ )
	{
		if( idStr::Icmp( name, easeNames[i] ) == 0 )
		{
			return ( ease_t )i;
		}
	}
	return EASE_LINEAR;
}

static idStr Short( float value )
{
	idStr text = va( "%.3f", value );
	text.StripTrailing( '0' );
	text.StripTrailing( '.' );
	if( text.Icmp( "-0" ) == 0 )
	{
		text = "0";
	}
	return text;
}

static const int CHANNELS = 7;

static void ToChannels( const key_t& key, float* c )
{
	c[0] = key.origin.x;
	c[1] = key.origin.y;
	c[2] = key.origin.z;
	c[3] = key.angles.pitch;
	c[4] = key.angles.yaw;
	c[5] = key.angles.roll;
	c[6] = key.fov;
}

static void FromChannels( const float* c, key_t& key )
{
	key.origin.Set( c[0], c[1], c[2] );
	key.angles.Set( c[3], c[4], c[5] );
	key.fov = c[6];
}

// the time, this many of the values, and the ease
static idStr FormatValues( const key_t& key, int count )
{
	float values[CHANNELS];
	ToChannels( key, values );
	idStr text = va( "%d", key.time );
	for( int i = 0; i < count; i++ )
	{
		text += " ";
		text += Short( values[i] );
	}
	text += " ";
	text += EaseName( key.ease );
	return text;
}

// false with fewer than least values. rest: what's after the ease
static bool ParseValues( const char* text, int least, int count, key_t& key, idStr* rest )
{
	key = key_t();
	float values[CHANNELS];
	ToChannels( key, values );
	idStr left = text;
	int word = 0;
	int read = 0;
	bool eased = false;
	while( true )
	{
		left.StripLeading( ' ' );
		if( left.IsEmpty() || eased )
		{
			break;
		}
		const int space = left.Find( ' ' );
		const idStr token = space > 0 ? left.Left( space ) : left;
		left = space > 0 ? left.Right( left.Length() - space ) : idStr();
		if( word == 0 )
		{
			key.time = Max( atoi( token ), 0 );
		}
		else if( read < count && token.IsNumeric() )
		{
			values[read++] = atof( token );
		}
		else
		{
			key.ease = EaseFromName( token );
			eased = true;
		}
		word++;
	}
	FromChannels( values, key );
	if( rest != NULL )
	{
		*rest = left;
	}
	return read >= least;
}

idStr Format( const key_t& key )
{
	idStr text = FormatValues( key, CHANNELS );
	if( key.look.Length() > 0 )
	{
		text += " ";
		text += key.look;
	}
	if( key.ride.Length() > 0 )
	{
		text += " @";
		text += key.ride;
	}
	return text;
}

bool Parse( const char* text, key_t& key )
{
	idStr look;
	if( !ParseValues( text, 6, CHANNELS, key, &look ) )
	{
		return false;
	}
	look.StripLeading( ' ' );
	const int at = look.Find( '@' );
	if( at >= 0 && ( at == 0 || look[at - 1] == ' ' ) )
	{
		key.ride = look.Right( look.Length() - at - 1 );
		look.CapLength( at );
		look.StripTrailing( ' ' );
	}
	key.look = look;
	key.fov = idMath::ClampFloat( 1.0f, 170.0f, key.fov );
	return true;
}

// "camera12" for the prefix "camera": its number, or 0 when it isn't one (cameraTarget is DOOM 3's)
static int Numbered( const char* key, const char* prefix )
{
	const int length = idStr::Length( prefix );
	if( idStr::Icmpn( key, prefix, length ) != 0 || key[length] == '\0' )
	{
		return 0;
	}
	for( const char* c = key + length; *c != '\0'; c++ )
	{
		if( *c < '0' || *c > '9' )
		{
			return 0;
		}
	}
	return atoi( key + length );
}

static bool IsCameraKey( const char* key )
{
	return Numbered( key, "camera" ) > 0;
}

static void Sort( idList<key_t>& keys )
{
	// few of them, and nearly in order: views at one time keep their order
	for( int i = 1; i < keys.Num(); i++ )
	{
		for( int j = i; j > 0 && keys[j].time < keys[j - 1].time; j-- )
		{
			const key_t swap = keys[j];
			keys[j] = keys[j - 1];
			keys[j - 1] = swap;
		}
	}
}

void Read( const idDict& dict, idList<key_t>& keys )
{
	keys.Clear();
	for( int i = 0; i < dict.GetNumKeyVals(); i++ )
	{
		const idKeyValue* kv = dict.GetKeyVal( i );
		key_t key;
		if( IsCameraKey( kv->GetKey() ) && Parse( kv->GetValue(), key ) )
		{
			keys.Append( key );
		}
	}
	Sort( keys );
}

void Write( idDict& dict, idList<key_t>& keys )
{
	for( int i = dict.GetNumKeyVals() - 1; i >= 0; i-- )
	{
		const idStr name = dict.GetKeyVal( i )->GetKey();
		if( IsCameraKey( name ) )
		{
			dict.Delete( name );
		}
	}
	Sort( keys );
	for( int i = 0; i < keys.Num(); i++ )
	{
		dict.Set( va( "camera%d", i + 1 ), Format( keys[i] ) );
	}
}

// b's angles, taken the short way round from a's
static void Unwrap( const float* a, float* b )
{
	for( int i = 3; i < 6; i++ )
	{
		b[i] = a[i] + idMath::AngleNormalize180( b[i] - a[i] );
	}
}

// how fast a value goes through the key between two steps: never past the key and back,
// so a camera that waits at a view stays still
static float Speed( float stepA, float timeA, float stepB, float timeB )
{
	if( stepA * stepB <= 0.0f || timeA <= 0.0f || timeB <= 0.0f )
	{
		return 0.0f;
	}
	const float a = stepA / timeA;
	const float b = stepB / timeB;
	// the weighted harmonic mean (Fritsch and Butland)
	const float wa = 2.0f * timeB + timeA;
	const float wb = timeB + 2.0f * timeA;
	return ( wa + wb ) / ( wa / a + wb / b );
}

static float EaseFraction( ease_t ease, float f )
{
	switch( ease )
	{
		case EASE_IN:
			return f * f * ( 2.0f - f );				// from still to full speed
		case EASE_OUT:
			return 1.0f - ( 1.0f - f ) * ( 1.0f - f ) * ( 1.0f + f );
		case EASE_INOUT:
			return f * f * ( 3.0f - 2.0f * f );
		default:
			return f;
	}
}

bool At( const idList<key_t>& keys, int time, key_t& out )
{
	if( keys.Num() == 0 )
	{
		return false;
	}
	// the view it's coming from: the last one whose time has come
	int from = -1;
	for( int i = 0; i < keys.Num() && keys[i].time <= time; i++ )
	{
		from = i;
	}
	if( from < 0 || from == keys.Num() - 1 || keys[from + 1].ease == EASE_STEP )
	{
		out = keys[Max( from, 0 )];
		out.time = time;
		return true;
	}

	const key_t& a = keys[from];
	const key_t& b = keys[from + 1];
	const float span = ( float )( b.time - a.time );
	float va[CHANNELS], vb[CHANNELS], before[CHANNELS], after[CHANNELS];
	ToChannels( a, va );
	ToChannels( b, vb );
	Unwrap( va, vb );
	// the views on either side bend the way, unless there's a cut between
	const bool hasBefore = from > 0 && a.ease != EASE_STEP && a.time > keys[from - 1].time;
	const bool hasAfter = from + 2 < keys.Num() && keys[from + 2].ease != EASE_STEP && keys[from + 2].time > b.time;
	if( hasBefore )
	{
		ToChannels( keys[from - 1], before );
		Unwrap( va, before );
	}
	if( hasAfter )
	{
		ToChannels( keys[from + 2], after );
		Unwrap( vb, after );
	}

	const float f = EaseFraction( b.ease, ( time - a.time ) / span );
	const float f2 = f * f;
	const float f3 = f2 * f;
	float v[CHANNELS];
	for( int i = 0; i < CHANNELS; i++ )
	{
		const float step = vb[i] - va[i];
		const float even = step / span;
		const float speedA = hasBefore ? Speed( va[i] - before[i], a.time - keys[from - 1].time, step, span ) : even;
		const float speedB = hasAfter ? Speed( step, span, after[i] - vb[i], keys[from + 2].time - b.time ) : even;
		v[i] = ( 2.0f * f3 - 3.0f * f2 + 1.0f ) * va[i] + ( f3 - 2.0f * f2 + f ) * span * speedA
			   + ( -2.0f * f3 + 3.0f * f2 ) * vb[i] + ( f3 - f2 ) * span * speedB;
	}
	out = key_t();
	out.time = time;
	FromChannels( v, out );
	out.angles.Normalize180();
	out.ease = b.ease;
	return true;
}

// the angles from one place to another
static idAngles Aim( const idVec3& from, const idVec3& to )
{
	idVec3 dir = to - from;
	if( dir.Normalize() < 0.01f )
	{
		return ang_zero;
	}
	return dir.ToAngles();
}

key_t Ride( const key_t& key, const idVec3& pivot, const idVec3& moved, const idMat3& turned )
{
	key_t out = key;
	out.origin = ( key.origin - pivot ) * turned + pivot + moved;
	if( !turned.IsIdentity() )
	{
		out.angles = ( key.angles.ToMat3() * turned ).ToAngles();
	}
	return out;
}

key_t Unride( const key_t& key, const idVec3& pivot, const idVec3& moved, const idMat3& turned )
{
	key_t out = key;
	out.origin = ( key.origin - pivot - moved ) * turned.Transpose() + pivot;
	if( !turned.IsIdentity() )
	{
		out.angles = ( key.angles.ToMat3() * turned.Transpose() ).ToAngles();
	}
	return out;
}

bool SoundAt( const track_t& track, int time, float& decibels )
{
	key_t at;
	if( track.keys.Num() == 0 || time < track.keys[0].time || !At( track.keys, time, at ) )
	{
		return false;
	}
	const float loud = idMath::ClampFloat( 0.0f, 1.0f, at.origin.x );
	decibels = loud > 0.001f ? 20.0f * log10f( loud ) : -60.0f;
	return true;
}

bool AtLooking( const idList<key_t>& views, int time, findPlace_t find, findMove_t move, key_t& out )
{
	idList<key_t> keys = views;
	for( int i = 0; move != NULL && i < keys.Num(); i++ )
	{
		idVec3 pivot, moved;
		idMat3 turned;
		if( keys[i].ride.Length() > 0 && move( keys[i].ride, pivot, moved, turned ) )
		{
			keys[i] = Ride( keys[i], pivot, moved, turned );
		}
	}
	if( !At( keys, time, out ) )
	{
		return false;
	}
	bool looks = false;
	for( int i = 0; i < keys.Num(); i++ )
	{
		looks |= keys[i].look.Length() > 0;
	}
	if( !looks || find == NULL )
	{
		return true;
	}
	// where the camera is doesn't depend on its angles: aim every such view from there, then turn between them
	const idVec3 from = out.origin;
	idList<key_t> aimed = keys;
	for( int i = 0; i < aimed.Num(); i++ )
	{
		idVec3 at;
		if( aimed[i].look.Length() > 0 && find( aimed[i].look, at ) )
		{
			const float roll = aimed[i].angles.roll;
			aimed[i].angles = Aim( from, at );
			aimed[i].angles.roll = roll;
		}
	}
	return At( aimed, time, out );
}

static const char* const trackNames[TRACK_NUM] = { "thing", "light", "sound", "fade" };
static const int trackValues[TRACK_NUM] = { 6, 3, 1, 4 };

static void ReadKeys( const idDict& dict, const char* prefix, int count, idList<key_t>& keys )
{
	keys.Clear();
	for( int i = 0; i < dict.GetNumKeyVals(); i++ )
	{
		const idKeyValue* kv = dict.GetKeyVal( i );
		key_t key;
		if( Numbered( kv->GetKey(), prefix ) > 0 && ParseValues( kv->GetValue(), count, count, key, NULL ) )
		{
			keys.Append( key );
		}
	}
	Sort( keys );
}

void ReadTracks( const idDict& dict, idList<track_t>& tracks )
{
	tracks.Clear();
	for( int kind = 0; kind < TRACK_FADE; kind++ )
	{
		for( int n = 1; n <= 256; n++ )
		{
			if( dict.FindKey( va( "%s%d", trackNames[kind], n ) ) == NULL )
			{
				continue;		// one taken out by hand doesn't lose the rest
			}
			track_t& track = tracks.Alloc();
			track = track_t();
			track.kind = ( trackKind_t )kind;
			track.thing = dict.GetString( va( "%s%d", trackNames[kind], n ) );
			const idStr prefix = va( "%s%d_", trackNames[kind], n );
			ReadKeys( dict, prefix, trackValues[kind], track.keys );
		}
	}
	track_t fade;
	fade.kind = TRACK_FADE;
	ReadKeys( dict, trackNames[TRACK_FADE], trackValues[TRACK_FADE], fade.keys );
	if( fade.keys.Num() > 0 )
	{
		tracks.Append( fade );
	}
}

static bool IsTrackKey( const char* key )
{
	for( int kind = 0; kind < TRACK_NUM; kind++ )
	{
		idStr name = key;
		const int under = name.Find( '_' );
		if( under > 0 && kind != TRACK_FADE && Numbered( key + under, "_" ) > 0 )
		{
			name.CapLength( under );
		}
		if( Numbered( name, trackNames[kind] ) > 0 )
		{
			return true;
		}
	}
	return false;
}

void WriteTracks( idDict& dict, idList<track_t>& tracks )
{
	for( int i = dict.GetNumKeyVals() - 1; i >= 0; i-- )
	{
		const idStr name = dict.GetKeyVal( i )->GetKey();
		if( IsTrackKey( name ) )
		{
			dict.Delete( name );
		}
	}
	int numbers[TRACK_NUM] = {};
	for( int i = 0; i < tracks.Num(); i++ )
	{
		track_t& track = tracks[i];
		if( track.keys.Num() == 0 )
		{
			continue;
		}
		Sort( track.keys );
		idStr prefix = trackNames[track.kind];
		if( track.kind != TRACK_FADE )
		{
			prefix += va( "%d", ++numbers[track.kind] );
			dict.Set( prefix, track.thing );
			prefix += "_";
		}
		for( int k = 0; k < track.keys.Num(); k++ )
		{
			dict.Set( va( "%s%d", prefix.c_str(), k + 1 ), FormatValues( track.keys[k], trackValues[track.kind] ) );
		}
	}
}

bool TrackAt( const track_t& track, int time, const key_t* start, key_t& out )
{
	if( start == NULL || track.keys.Num() == 0 || track.keys[0].time <= 0 )
	{
		return At( track.keys, time, out );
	}
	idList<key_t> keys;
	keys.Append( *start );
	keys[0].time = 0;
	keys.Append( track.keys );
	return At( keys, time, out );
}

int LastTime( const idList<key_t>& views, const idList<track_t>& tracks )
{
	int last = views.Num() > 0 ? views[views.Num() - 1].time : 0;
	for( int i = 0; i < tracks.Num(); i++ )
	{
		if( tracks[i].keys.Num() > 0 )
		{
			last = Max( last, tracks[i].keys[tracks[i].keys.Num() - 1].time );
		}
	}
	return last;
}

void AddKey( idList<key_t>& keys, key_t key, bool gently )
{
	const int last = keys.Num() - 1;
	if( gently )
	{
		key.ease = EASE_INOUT;
		if( last >= 0 && key.time > keys[last].time )
		{
			// a camera's first view is where it starts, so the second is its first move; a thing's first key is a move already
			const bool cut = ( last == 0 && keys[last].ease == EASE_LINEAR ) || keys[last].ease == EASE_STEP;
			if( keys[last].ease == EASE_INOUT )
			{
				keys[last].ease = EASE_IN;
			}
			else if( keys[last].ease == EASE_OUT )
			{
				keys[last].ease = EASE_LINEAR;
			}
			key.ease = cut ? EASE_INOUT : EASE_OUT;
		}
		else
		{
			// between two others: it's gone through, not stopped at
			for( int i = 0; i < keys.Num(); i++ )
			{
				if( keys[i].time > key.time )
				{
					if( keys[i].ease == EASE_INOUT || keys[i].ease == EASE_IN )
					{
						key.ease = EASE_IN;
						keys[i].ease = keys[i].ease == EASE_INOUT ? EASE_OUT : EASE_LINEAR;
					}
					else if( keys[i].ease != EASE_STEP )
					{
						key.ease = EASE_LINEAR;
					}
					break;
				}
			}
		}
	}
	keys.Append( key );
	Sort( keys );
}

key_t ToWorld( const key_t& key, const idVec3& origin, const idMat3& axis )
{
	key_t out = key;
	out.origin = origin + key.origin * axis;
	if( !axis.IsIdentity() )
	{
		out.angles = ( key.angles.ToMat3() * axis ).ToAngles();
	}
	return out;
}

key_t FromWorld( const key_t& key, const idVec3& origin, const idMat3& axis )
{
	key_t out = key;
	out.origin = ( key.origin - origin ) * axis.Transpose();
	if( !axis.IsIdentity() )
	{
		out.angles = ( key.angles.ToMat3() * axis.Transpose() ).ToAngles();
	}
	return out;
}

void Simplify( idList<key_t>& keys, float distance, float degrees )
{
	if( keys.Num() < 3 )
	{
		return;
	}
	idList<bool> keep;
	keep.SetNum( keys.Num() );
	for( int i = 0; i < keep.Num(); i++ )
	{
		keep[i] = i == 0 || i == keys.Num() - 1;
	}
	// add the view that's furthest off, until none is far off
	for( ;; )
	{
		idList<key_t> kept;
		for( int i = 0; i < keys.Num(); i++ )
		{
			if( keep[i] )
			{
				kept.Append( keys[i] );
			}
		}
		int worst = -1;
		float worstOff = 1.0f;
		for( int i = 0; i < keys.Num(); i++ )
		{
			key_t at;
			if( keep[i] || !At( kept, keys[i].time, at ) )
			{
				continue;
			}
			float off = ( at.origin - keys[i].origin ).Length() / distance;
			for( int a = 0; a < 3; a++ )
			{
				off = Max( off, idMath::Fabs( idMath::AngleNormalize180( at.angles[a] - keys[i].angles[a] ) ) / degrees );
			}
			off = Max( off, idMath::Fabs( at.fov - keys[i].fov ) / ( degrees * 2.0f ) );
			if( off > worstOff )
			{
				worstOff = off;
				worst = i;
			}
		}
		if( worst < 0 )
		{
			keys = kept;
			return;
		}
		keep[worst] = true;
	}
}

void SimplifyShots( idList<key_t>& keys, float distance, float degrees )
{
	idList<key_t> all, shot;
	for( int i = 0; i <= keys.Num(); i++ )
	{
		if( i == keys.Num() || ( i > 0 && keys[i].ease == EASE_STEP ) )
		{
			Simplify( shot, distance, degrees );
			// a camera that stands still needs one view
			if( shot.Num() == 2 && shot[0].origin.Compare( shot[1].origin, 0.05f ) && idMath::Fabs( shot[0].fov - shot[1].fov ) < 0.1f
					&& ( shot[0].angles - shot[1].angles ).Normalize180().Compare( ang_zero, 0.05f ) && i < keys.Num() )
			{
				shot.SetNum( 1 );
			}
			all.Append( shot );
			shot.Clear();
		}
		if( i < keys.Num() )
		{
			shot.Append( keys[i] );
		}
	}
	keys = all;
}

bool ReadMD5Camera( const char* filename, const idVec3& offset, idList<key_t>& keys, idStr& error )
{
	keys.Clear();
	idStr path = filename;
	path.SetFileExtension( ".md5camera" );
	idLexer src( LEXFL_ALLOWPATHNAMES | LEXFL_NOSTRINGESCAPECHARS | LEXFL_NOSTRINGCONCAT | LEXFL_NOFATALERRORS );
	if( !src.LoadFile( path ) )
	{
		error = va( "%s isn't there", path.c_str() );
		return false;
	}
	error = va( "%s isn't a camera DOOM 3 can read", path.c_str() );
	idToken token;
	if( !src.ExpectTokenString( "MD5Version" ) || src.ParseInt() != 10 || !src.ExpectTokenString( "commandline" ) || !src.ReadToken( &token ) || !src.ExpectTokenString( "numFrames" ) )
	{
		return false;
	}
	const int frames = src.ParseInt();
	if( !src.ExpectTokenString( "frameRate" ) )
	{
		return false;
	}
	const int rate = src.ParseInt();
	if( !src.ExpectTokenString( "numCuts" ) )
	{
		return false;
	}
	const int numCuts = src.ParseInt();
	if( frames <= 0 || frames > 100000 || rate <= 0 || numCuts < 0 || numCuts > frames || !src.ExpectTokenString( "cuts" ) || !src.ExpectTokenString( "{" ) )
	{
		return false;
	}
	idList<int> cuts;
	for( int i = 0; i < numCuts; i++ )
	{
		cuts.Append( src.ParseInt() );
	}
	if( !src.ExpectTokenString( "}" ) || !src.ExpectTokenString( "camera" ) || !src.ExpectTokenString( "{" ) )
	{
		return false;
	}
	// a cut's frame ends the shot before it, and the one after it begins the next at the same moment (as
	// idCameraAnim::GetViewParms plays them)
	int cut = 0;
	for( int i = 0; i < frames; i++ )
	{
		key_t key;
		idCQuat turn;
		if( !src.Parse1DMatrix( 3, key.origin.ToFloatPtr() ) || !src.Parse1DMatrix( 3, turn.ToFloatPtr() ) )
		{
			keys.Clear();
			return false;
		}
		key.fov = src.ParseFloat();
		key.origin += offset;
		key.angles = turn.ToQuat().ToMat3().ToAngles();
		if( cut < cuts.Num() && i > cuts[cut] )
		{
			cut++;
			key.ease = EASE_STEP;
		}
		key.time = ( int )( ( i - cut ) * 1000.0f / rate + 0.5f );
		keys.Append( key );
	}
	error.Clear();
	return true;
}

}
