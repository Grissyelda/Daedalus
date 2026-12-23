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
	idStr text = va( "%.2f", value );
	text.StripTrailing( '0' );
	text.StripTrailing( '.' );
	if( text.Icmp( "-0" ) == 0 )
	{
		text = "0";
	}
	return text;
}

idStr Format( const key_t& key )
{
	const float values[7] = { key.origin.x, key.origin.y, key.origin.z, key.angles.pitch, key.angles.yaw, key.angles.roll, key.fov };
	idStr text = va( "%d", key.time );
	for( int i = 0; i < 7; i++ )
	{
		text += " ";
		text += Short( values[i] );
	}
	text += " ";
	text += EaseName( key.ease );
	return text;
}

bool Parse( const char* text, key_t& key )
{
	key = key_t();
	char ease[16] = "";
	const int read = sscanf( text, "%d %f %f %f %f %f %f %f %15s", &key.time, &key.origin.x, &key.origin.y, &key.origin.z,
							 &key.angles.pitch, &key.angles.yaw, &key.angles.roll, &key.fov, ease );
	if( read < 7 )
	{
		return false;
	}
	key.time = Max( key.time, 0 );
	key.fov = read >= 8 ? idMath::ClampFloat( 1.0f, 170.0f, key.fov ) : 90.0f;
	key.ease = EaseFromName( ease );
	return true;
}

static bool IsCameraKey( const char* key )
{
	if( idStr::Icmpn( key, "camera", 6 ) != 0 || key[6] == '\0' )
	{
		return false;
	}
	for( const char* c = key + 6; *c != '\0'; c++ )
	{
		if( *c < '0' || *c > '9' )
		{
			return false;		// cameraTarget is DOOM 3's
		}
	}
	return true;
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
	out.time = time;
	out.origin.Set( v[0], v[1], v[2] );
	out.angles.Set( v[3], v[4], v[5] );
	out.angles.Normalize180();
	out.fov = v[6];
	out.ease = b.ease;
	return true;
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

}
