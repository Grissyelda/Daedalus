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

#include "global_inc.hlsl"
#include "renderParmSet4.inc.hlsl"

// a picture of the level (a monitor's, a reflection's) drawn into an image of its own: see idRenderBackend::CopyCapture

// *INDENT-OFF*
struct VS_IN
{
	float4 position	: POSITION;
	float2 texcoord	: TEXCOORD0;
	float4 normal	: NORMAL;
	float4 tangent	: TANGENT;
	float4 color	: COLOR0;
	float4 color2	: COLOR1;
};

struct VS_OUT
{
	float4 position	: SV_Position;
	float2 texcoord0 : TEXCOORD0_centroid;
};
// *INDENT-ON*

void main( VS_IN vertex, out VS_OUT result )
{
	result.position.x = dot4( vertex.position, pc.rpMVPmatrixX );
	result.position.y = dot4( vertex.position, pc.rpMVPmatrixY );
	result.position.z = dot4( vertex.position, pc.rpMVPmatrixZ );
	result.position.w = dot4( vertex.position, pc.rpMVPmatrixW );

	result.texcoord0.x = dot4( vertex.texcoord.xy, pc.rpTextureMatrixS );
	result.texcoord0.y = dot4( vertex.texcoord.xy, pc.rpTextureMatrixT );
}
