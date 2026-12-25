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

#include "EditorView.h"
#include "EditorAnim.h"
#include "EditorProblems.h"
#include "EditorCutscene.h"

#include "../../imgui/BFGimgui.h"
#include "../../imgui/ImGui_Hooks.h"
#include "renderer/RenderCommon.h"

namespace DaedalusEditor
{

// a curve cut into triangles the way the level build does it
void TessellatePatch( const idMapPatch* patch, idSurface_Patch& surface, bool normals )
{
	if( patch->GetExplicitlySubdivided() )
	{
		surface.SubdivideExplicit( patch->GetHorzSubdivisions(), patch->GetVertSubdivisions(), normals );
	}
	else
	{
		surface.Subdivide( DEFAULT_CURVE_MAX_ERROR, DEFAULT_CURVE_MAX_ERROR, DEFAULT_CURVE_MAX_LENGTH, normals );
	}
}

View view;

static const idVec4 COLOR_SELECTED( 0.20f, 0.83f, 0.60f, 1.0f );	// the emerald accent
static const idVec4 COLOR_WIRE( 0.75f, 0.78f, 0.82f, 1.0f );
static const idVec4 COLOR_FACE( 0.2f, 0.9f, 1.0f, 1.0f );
static const idVec4 COLOR_DOOR( 0.72f, 0.55f, 1.0f, 1.0f );	// violet, apart from the selection
static const char* TOOL_MATERIAL = "editor/toolsurface";
static const char* TRIGGER_MATERIAL = "editor/triggersurface";

idCVar editor_toolSurfaces( "editor_toolSurfaces", "0", CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_BOOL | CVAR_NOCHEAT, "show surfaces that are invisible in the game (caulk, clip, portals, triggers) in the editor view" );
idCVar editor_triggerSurfaces( "editor_triggerSurfaces", "1", CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_BOOL | CVAR_NOCHEAT, "show trigger zones (surfaces that notice the player, invisible in the game) in see-through amber in the editor view" );
idCVar editor_loadInParts( "editor_loadInParts", "1", CVAR_SYSTEM | CVAR_BOOL | CVAR_NOCHEAT, "a big level goes into the view a part each frame, with a bar showing how far it is" );
idCVar editor_useAreas( "editor_useAreas", "1", CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_BOOL | CVAR_NOCHEAT, "the editor view uses the areas and portals of the level's last build (its .proc) to draw only what the camera can see, as the game does" );
idCVar editor_lightDistance( "editor_lightDistance", "2048", CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_FLOAT | CVAR_NOCHEAT, "for a level with no build, the editor view leaves out lights whose reach is further than this from the camera (0 shows every light); with a build, its areas and portals decide", 0.0f, 100000.0f );
idCVar editor_lookSensitivity( "editor_lookSensitivity", "1", CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_FLOAT | CVAR_NOCHEAT, "how fast the editor camera turns with the mouse", 0.1f, 10.0f );

/*
===============================================================================

	Camera

===============================================================================
*/

idMat3 EditorCamera::Axis() const
{
	return idAngles( pitch, yaw, roll ).ToMat3();
}

void EditorCamera::Focus( const idBounds& bounds )
{
	if( bounds.IsCleared() )
	{
		return;
	}
	const float radius = Max( bounds.GetRadius(), 32.0f );
	origin = bounds.GetCenter() - Axis()[0] * ( radius * 1.6f + 32.0f );
}

/*
===============================================================================

	View

===============================================================================
*/

View::View()
{
	world = NULL;
	builtRevision = -1;
	builtMap = NULL;
}

void View::Shutdown()
{
	FreeAll();
	FreeGrid();
	if( world != NULL )
	{
		renderSystem->FreeRenderWorld( world );
		world = NULL;
	}
}

void View::FreeAll()
{
	previewed.Clear();
	animated = -1;
	for( int i = 0; i < built.Num(); i++ )
	{
		if( world != NULL && built[i].entityDef >= 0 )
		{
			world->FreeEntityDef( built[i].entityDef );
		}
		if( world != NULL && built[i].lightDef >= 0 )
		{
			world->FreeLightDef( built[i].lightDef );
		}
		if( built[i].model != NULL )
		{
			renderModelManager->FreeModel( built[i].model );
		}
		if( world != NULL && built[i].ghostDef >= 0 )
		{
			world->FreeEntityDef( built[i].ghostDef );
		}
		if( built[i].ghostModel != NULL )
		{
			renderModelManager->FreeModel( built[i].ghostModel );
		}
		if( built[i].joints != NULL )
		{
			Mem_Free16( built[i].joints );
		}
	}
	built.Clear();
	for( int i = 0; i < chunkModels.Num(); i++ )
	{
		if( world != NULL && chunkDefs[i] >= 0 )
		{
			world->FreeEntityDef( chunkDefs[i] );
		}
		renderModelManager->FreeModel( chunkModels[i] );
	}
	chunkModels.Clear();
	chunkDefs.Clear();
	for( int i = 0; i < remotes.Num(); i++ )
	{
		delete remotes[i].view;
	}
	remotes.Clear();
}

void View::UpdateRemotes( const Document& doc, const renderView_t& own )
{
	const idMapFile* map = doc.Map();
	for( int i = 0; map != NULL && i < remotes.Num(); i++ )
	{
		// what it can't show is left as the view was; without a camera it isn't here (BuildEntity)
		renderView_t rv = own;
		if( remotes[i].entity < map->GetNumEntities() && Cutscene::CameraView( map->GetEntity( remotes[i].entity )->epairs.GetString( "cameraTarget" ), rv ) )
		{
			*remotes[i].view = rv;
		}
	}
}

static const idDeclEntityDef* EntityDefFor( const idMapEntity* ent )
{
	return static_cast<const idDeclEntityDef*>( declManager->FindType( DECL_ENTITYDEF, ent->epairs.GetString( "classname" ), false ) );
}

// spawn arguments as the game would see them: the definition's defaults, then the entity's own keys
static void MergedArgs( const idMapEntity* ent, idDict& args )
{
	args.Clear();
	const idDeclEntityDef* def = EntityDefFor( ent );
	if( def != NULL )
	{
		args = def->dict;
	}
	for( int i = 0; i < ent->epairs.GetNumKeyVals(); i++ )
	{
		const idKeyValue* kv = ent->epairs.GetKeyVal( i );
		args.Set( kv->GetKey(), kv->GetValue() );
	}
}

bool View::InFocus( const idDict& dict ) const
{
	return focusOwners.FindIndex( dict.GetString( "prefab_owner" ) ) >= 0;
}

idRenderModel* View::BuildBrushModel( const idMapEntity* ent, int entityNum, int focus, const idList<int>* prims, int chunk )
{
	struct Bucket
	{
		const idMaterial*		material;
		idList<idDrawVert>		verts;
		idList<triIndex_t>		indexes;
	};
	idList<Bucket*> buckets;

	const idMaterial* toolMaterial = declManager->FindMaterial( TOOL_MATERIAL );
	const idMaterial* triggerMaterial = declManager->FindMaterial( TRIGGER_MATERIAL );

	// indexes are 16 bits: a big level's worldspawn can pass that in one material (caulk),
	// so a full bucket hands on to a new one with the same material
	const int maxBucketVerts = 0xffff;
	auto bucketFor = [&]( const char* materialName, int numVerts ) -> Bucket*
	{
		const idMaterial* material = declManager->FindMaterial( materialName );
		if( material != NULL && !material->IsDrawn() && ( material->GetContentFlags() & CONTENTS_TRIGGER ) != 0 && editor_triggerSurfaces.GetBool() )
		{
			// trigger zones: invisible in the game, but what they cover is what they notice
			material = triggerMaterial;
		}
		else if( material == NULL || !material->IsDrawn() )
		{
			// caulk, clip, visportals and the like are invisible in the game: shown as tool surfaces
			// only when asked (a DOOM 3 level has them in every doorway and corridor)
			if( !editor_toolSurfaces.GetBool() )
			{
				return NULL;
			}
			material = toolMaterial;
		}
		// a mirror reflects by its plane, so each face is a surface of its own (as "discrete" asks)
		const bool alone = material->HasSubview() || material->IsDiscrete();
		for( int b = 0; !alone && b < buckets.Num(); b++ )
		{
			if( buckets[b]->material == material && buckets[b]->verts.Num() + numVerts <= maxBucketVerts )
			{
				return buckets[b];
			}
		}
		Bucket* bucket = new Bucket;
		bucket->material = material;
		buckets.Append( bucket );
		return bucket;
	};

	const int numPrims = prims != NULL ? prims->Num() : ent->GetNumPrimitives();
	for( int n = 0; n < numPrims; n++ )
	{
		const int p = prims != NULL ? ( *prims )[n] : n;
		const idMapPrimitive* prim = ent->GetPrimitive( p );
		if( prim->GetType() == idMapPrimitive::TYPE_PATCH )
		{
			// curves (pipes, arches, terrain): tessellated the way the level build does it
			const idMapPatch* patch = static_cast<const idMapPatch*>( prim );
			if( focus != 0 && InFocus( patch->epairs ) != ( focus == 1 ) )
			{
				continue;
			}
			if( patch->GetWidth() < 2 || patch->GetHeight() < 2 )
			{
				continue;
			}
			idSurface_Patch surface( *patch );
			TessellatePatch( patch, surface, true );
			if( surface.GetNumVertices() > maxBucketVerts )
			{
				continue;
			}
			Bucket* bucket = bucketFor( patch->GetMaterial(), surface.GetNumVertices() );
			if( bucket == NULL )
			{
				continue;
			}
			const int base = bucket->verts.Num();
			for( int i = 0; i < surface.GetNumVertices(); i++ )
			{
				idDrawVert v = surface[i];
				v.SetColor( 0xffffffff );
				bucket->verts.Append( v );
			}
			// the same corner order the level build uses for curves
			const int* indexes = surface.GetIndexes();
			for( int i = 0; i + 2 < surface.GetNumIndexes(); i += 3 )
			{
				bucket->indexes.Append( base + indexes[i + 1] );
				bucket->indexes.Append( base + indexes[i + 2] );
				bucket->indexes.Append( base + indexes[i + 0] );
			}
			continue;
		}
		if( prim->GetType() != idMapPrimitive::TYPE_BRUSH )
		{
			continue;
		}
		const idMapBrush* brush = static_cast<const idMapBrush*>( prim );
		if( focus != 0 && InFocus( brush->epairs ) != ( focus == 1 ) )
		{
			continue;
		}

		for( int s = 0; s < brush->GetNumSides(); s++ )
		{
			idWinding w;
			if( !BrushSideWinding( brush, s, w ) )
			{
				continue;
			}

			const idMapBrushSide* side = brush->GetSide( s );
			Bucket* bucket = bucketFor( side->GetMaterial(), w.GetNumPoints() );
			if( bucket == NULL )
			{
				continue;
			}
			const idMaterial* material = bucket->material;

			idVec4 texVec[2];
			side->GetTextureVectors( texVec );
			float width = 1.0f, height = 1.0f;
			if( side->GetProjectionType() == idMapBrushSide::PROJECTION_VALVE220 )
			{
				// Valve 220 texture vectors are in pixels
				width = Max( 1.0f, ( float )material->GetImageWidth() );
				height = Max( 1.0f, ( float )material->GetImageHeight() );
			}

			const idVec3 normal = side->GetPlane().Normal();
			idVec3 tangent = texVec[0].ToVec3() - normal * ( normal * texVec[0].ToVec3() );
			idVec3 bitangent = texVec[1].ToVec3() - normal * ( normal * texVec[1].ToVec3() );
			tangent.Normalize();
			bitangent.Normalize();

			const int base = bucket->verts.Num();
			for( int i = 0; i < w.GetNumPoints(); i++ )
			{
				const idVec3 xyz = w[i].ToVec3();
				idDrawVert v;
				v.Clear();
				v.xyz = xyz;
				v.SetTexCoord( ( xyz * texVec[0].ToVec3() + texVec[0][3] ) / width, ( xyz * texVec[1].ToVec3() + texVec[1][3] ) / height );
				v.SetNormal( normal );
				v.SetTangent( tangent );
				v.SetBiTangent( bitangent );
				v.SetColor( 0xffffffff );
				bucket->verts.Append( v );
			}

			// triangle fan, ordered so the face points out of the brush
			for( int i = 2; i < w.GetNumPoints(); i++ )
			{
				const idVec3& a = w[0].ToVec3();
				const idVec3& b = w[i - 1].ToVec3();
				const idVec3& c = w[i].ToVec3();
				const bool frontFacing = ( ( c - a ).Cross( b - a ) * normal ) >= 0.0f;
				bucket->indexes.Append( base );
				bucket->indexes.Append( base + ( frontFacing ? i - 1 : i ) );
				bucket->indexes.Append( base + ( frontFacing ? i : i - 1 ) );
			}
		}
	}

	if( buckets.Num() == 0 )
	{
		return NULL;
	}

	idRenderModel* model = renderModelManager->AllocModel();
	if( chunk >= 0 )
	{
		model->InitEmpty( va( "_daedaluseditor_entity%d_chunk%d", entityNum, chunk ) );
	}
	else
	{
		model->InitEmpty( va( focus == 2 ? "_daedaluseditor_ghost%d" : "_daedaluseditor_entity%d", entityNum ) );
	}

	for( int b = 0; b < buckets.Num(); b++ )
	{
		Bucket* bucket = buckets[b];
		if( bucket->indexes.Num() > 0 )
		{
			srfTriangles_t* tri = R_AllocStaticTriSurf();
			R_AllocStaticTriSurfVerts( tri, bucket->verts.Num() );
			R_AllocStaticTriSurfIndexes( tri, bucket->indexes.Num() );
			tri->numVerts = bucket->verts.Num();
			tri->numIndexes = bucket->indexes.Num();
			memcpy( tri->verts, bucket->verts.Ptr(), sizeof( idDrawVert ) * tri->numVerts );
			memcpy( tri->indexes, bucket->indexes.Ptr(), sizeof( triIndex_t ) * tri->numIndexes );
			tri->tangentsCalculated = true;
			R_BoundTriSurf( tri );

			modelSurface_t surf;
			surf.id = 0;
			surf.shader = bucket->material;
			surf.geometry = tri;
			model->AddSurface( surf );
		}
		delete bucket;
	}

	model->FinishSurfaces( false );
	return model;
}

/*
	The level's own brushes as one model reach right across the level, so every light
	lit and shadowed all of them: DOOM 3's mars_city1 (469 lights, 6000 brushes) drew
	at 3 frames a second. They're split into cubes of space instead, by where each
	brush or curve sits, and a light only touches the cubes it reaches.
*/
static const float LEVEL_CHUNK_SIZE = 1024.0f;

void View::SortLevelChunks( const idMapEntity* ent )
{
	chunkPrims.Clear();
	idList<int> chunkCells;
	idHashIndex cellHash;
	for( int p = 0; p < ent->GetNumPrimitives(); p++ )
	{
		idBounds bounds;
		if( !PrimitiveBounds( ent->GetPrimitive( p ), bounds ) )
		{
			bounds.Zero();
		}
		const idVec3 center = bounds.GetCenter();
		const int cx = idMath::Ftoi( floorf( center.x / LEVEL_CHUNK_SIZE ) );
		const int cy = idMath::Ftoi( floorf( center.y / LEVEL_CHUNK_SIZE ) );
		const int cz = idMath::Ftoi( floorf( center.z / LEVEL_CHUNK_SIZE ) );
		const int cell = ( ( cx & 0x3ff ) << 20 ) | ( ( cy & 0x3ff ) << 10 ) | ( cz & 0x3ff );
		int chunk = -1;
		for( int c = cellHash.First( cell ); c != -1; c = cellHash.Next( c ) )
		{
			if( chunkCells[c] == cell )
			{
				chunk = c;
				break;
			}
		}
		if( chunk < 0 )
		{
			chunk = chunkCells.Append( cell );
			chunkPrims.Alloc();
			cellHash.Add( cell, chunk );
		}
		chunkPrims[chunk].Append( p );
	}
}

void View::BuildLevelChunk( const idMapEntity* ent, int chunk )
{
	idRenderModel* model = BuildBrushModel( ent, 0, 0, &chunkPrims[chunk], chunk );
	if( model == NULL )
	{
		return;
	}
	renderEntity_t re;
	memset( &re, 0, sizeof( re ) );
	re.hModel = model;
	re.axis = mat3_identity;
	re.bounds = model->Bounds();
	re.entityNum = 0;
	re.shaderParms[ SHADERPARM_RED ] = 1.0f;
	re.shaderParms[ SHADERPARM_GREEN ] = 1.0f;
	re.shaderParms[ SHADERPARM_BLUE ] = 1.0f;
	re.shaderParms[ SHADERPARM_ALPHA ] = 1.0f;
	chunkModels.Append( model );
	chunkDefs.Append( world->AddEntityDef( &re ) );
}

/*
	Opening DOOM 3's mars_city1 took ten seconds in one frame: 1.4 for its areas, 3 for its
	models, the rest for their pictures and its lights. Big levels go in a part each frame.
*/
static const int LOAD_BIG_ENTITIES = 400;		// this many things, or
static const int LOAD_BIG_PROC = 2 << 20;		// this many bytes of built level, make a level big
static const int LOAD_FRAME_MS = 60;			// how long a frame goes on adding things

float View::LoadingProgress() const
{
	if( loading == LOAD_DONE )
	{
		return 1.0f;
	}
	const int total = chunkPrims.Num() + loadOrder.Num();
	return loading == LOAD_START || total == 0 ? 0.02f : 0.1f + 0.9f * ( loadChunk + loadEntity ) / ( float )total;
}

const char* View::LoadingStage() const
{
	if( loading == LOAD_START )
	{
		return "Reading its rooms";
	}
	return loadChunk < chunkPrims.Num() ? va( "Walls and floors: %d of %d parts", loadChunk, chunkPrims.Num() ) : va( "Lights and things: %d of %d", loadEntity, loadOrder.Num() );
}

// start from an empty world: this also frees the light/entity interaction table.
// With the level's last build, the world takes its areas and portals (not its geometry, the
// view draws its own brushes), so lights and models are culled by area as in the game; a big
// level has hundreds of lights. Reloading the same build is cheap: only the defs are freed.
void View::LoadAreas( const Document& doc )
{
	static_cast<idRenderWorldLocal*>( world )->structureOnly = true;
	const idStr procName = va( "maps/%s", doc.Name() );
	if( !editor_useAreas.GetBool() || doc.Name()[0] == '\0' || fileSystem->GetFileLength( procName + ".proc" ) <= 0 || !world->InitFromMap( procName ) )
	{
		world->InitFromMap( NULL );
	}
}

// Lights look up their interactions in a table that GenerateAllInteractions() normally
// creates at map load. That call uploads geometry and can't run in the middle of a frame,
// so allocate the (empty) table here and let interactions be created as lights need them,
// as they are for moving entities in the game.
void View::AllocInteractions()
{
	idRenderWorldLocal* rw = static_cast<idRenderWorldLocal*>( world );
	if( rw->interactionTable == NULL )
	{
		rw->interactionTableWidth = Max( rw->entityDefs.Num(), loadOrder.Num() + chunkPrims.Num() ) + 100;
		rw->interactionTableHeight = Max( rw->lightDefs.Num(), loadOrder.Num() ) + 100;
		const int size = rw->interactionTableWidth * rw->interactionTableHeight * sizeof( *rw->interactionTable );
		rw->interactionTable = ( idInteraction** )R_ClearedStaticAlloc( size );
	}
}

void View::LoadSome( const Document& doc )
{
	const idMapFile* map = doc.Map();
	loadFrames++;
	loadLongest = Max( loadLongest, Sys_Milliseconds() - loadLastTime );
	loadLastTime = Sys_Milliseconds();
	if( loading == LOAD_START )
	{
		if( loadFrames < 3 )
		{
			return;		// what's drawn now is on screen a frame later
		}
		LoadAreas( doc );
		SortLevelChunks( map->GetEntity( 0 ) );
		loadOrder.Clear();
		for( int pass = 0; pass < 2; pass++ )
		{
			for( int i = 1; i < map->GetNumEntities(); i++ )
			{
				const bool light = idStr::Icmp( map->GetEntity( i )->epairs.GetString( "classname" ), "light" ) == 0;
				if( light == ( pass == 0 ) )
				{
					loadOrder.Append( i );
				}
			}
		}
		AllocInteractions();
		loading = LOAD_PARTS;
		return;
	}
	const int start = Sys_Milliseconds();
	while( Sys_Milliseconds() - start < LOAD_FRAME_MS )
	{
		if( loadChunk < chunkPrims.Num() )
		{
			BuildLevelChunk( map->GetEntity( 0 ), loadChunk++ );
		}
		else if( loadEntity < loadOrder.Num() )
		{
			BuildEntity( map, loadOrder[loadEntity++] );
		}
		else
		{
			loading = LOAD_DONE;
			common->Printf( "Editor: %s is all in the view (%d frames, %.1f s, the longest %.1f s)\n", doc.Name(), loadFrames, ( Sys_Milliseconds() - loadStartTime ) * 0.001f, loadLongest * 0.001f );
			loadOrder.Clear();
			chunkPrims.Clear();
			return;
		}
	}
}

void View::ModelsBack()
{
	int back = 0;
	for( int i = 0; i < built.Num() && world != NULL; i++ )
	{
		Built& b = built[i];
		const renderEntity_t* shown = b.entityDef >= 0 ? world->GetRenderEntity( b.entityDef ) : NULL;
		if( shown == NULL || shown->hModel == NULL || !shown->hModel->IsReloadable() )
		{
			continue;
		}
		if( !shown->hModel->IsLoaded() )
		{
			// a character's definition keeps its model and never asks for it again, so ask here
			renderModelManager->FindModel( shown->hModel->Name() );
		}
		const renderEntity_t re = *shown;
		world->FreeEntityDef( b.entityDef );
		b.entityDef = world->AddEntityDef( &re );
		back += re.hModel->IsLoaded() ? 1 : 0;
	}
	if( back > 0 )
	{
		common->Printf( "Editor: %d models from files are back in the view\n", back );
	}
}

void View::Sync( const Document& doc )
{
	if( seenLevelLoads != renderModelManager->NumLevelLoads() )
	{
		seenLevelLoads = renderModelManager->NumLevelLoads();
		ModelsBack();
	}
	if( world == NULL )
	{
		world = renderSystem->AllocRenderWorld();
		world->InitFromMap( NULL );
	}

	idStr focus;
	for( int i = 0; i < focusOwners.Num(); i++ )
	{
		focus += focusOwners[i] + " ";
	}
	if( doc.Map() == builtMap && doc.Revision() == builtRevision && focus == builtFocus && editor_toolSurfaces.GetBool() == builtToolSurfaces && editor_triggerSurfaces.GetBool() == builtTriggerSurfaces )
	{
		if( loading != LOAD_DONE )
		{
			LoadSome( doc );
		}
		return;
	}
	// a change while a big level is still going in starts that again
	const bool opened = doc.Map() != builtMap || loading != LOAD_DONE;
	builtFocus = focus;
	builtToolSurfaces = editor_toolSurfaces.GetBool();
	builtTriggerSurfaces = editor_triggerSurfaces.GetBool();

	FreeAll();
	FreeGrid();		// the world is cleared below; the grid goes back in on the next draw
	builtMap = doc.Map();
	builtRevision = doc.Revision();

	loading = LOAD_DONE;
	loadOrder.Clear();
	chunkPrims.Clear();
	loadChunk = loadEntity = loadFrames = 0;
	const idMapFile* map = doc.Map();
	if( map == NULL )
	{
		LoadAreas( doc );
		return;
	}

	built.SetNum( map->GetNumEntities() );
	if( opened && focusOwners.Num() == 0 && editor_loadInParts.GetBool() && map->GetNumEntities() > 0
			&& ( map->GetNumEntities() >= LOAD_BIG_ENTITIES || fileSystem->GetFileLength( va( "maps/%s.proc", doc.Name() ) ) >= LOAD_BIG_PROC ) )
	{
		world->InitFromMap( NULL );
		loading = LOAD_START;
		loadStartTime = loadLastTime = Sys_Milliseconds();
		loadLongest = 0;
		return;
	}

	LoadAreas( doc );
	for( int i = 0; i < map->GetNumEntities(); i++ )
	{
		BuildEntity( map, i );
	}
	AllocInteractions();
	chunkPrims.Clear();
}

// how a model with joints is shown: the way it starts when it has an animation from the start, the way a
// character stands, or as it was modelled
static idBounds StandingPose( const idDict& args, const idRenderModel* model, idJointMat* joints )
{
	idBounds bounds;
	const char* def = args.GetString( "model" );
	const bool plays = idStr::Icmp( args.GetString( "spawnclass" ), "idAnimated" ) == 0;
	const char* const names[] = { args.GetString( "start_anim" ), plays ? args.GetString( "anim" ) : "idle", plays ? "" : "stand", plays ? "" : "initial" };
	for( int i = 0; i < 4; i++ )
	{
		if( names[i][0] != '\0' && Anims::Pose( def, names[i], 0, model, joints, bounds ) )
		{
			return bounds;
		}
	}
	// a pose is kept from each joint to the one above it, so they're put together as the game's animator does
	const int numJoints = model->NumJoints();
	const idMD5Joint* modelJoints = model->GetJoints();
	SIMDProcessor->ConvertJointQuatsToJointMats( joints, model->GetDefaultPose(), numJoints );
	for( int j = 1; j < numJoints && modelJoints != NULL; j++ )
	{
		const int above = modelJoints[j].parent != NULL ? ( int )( modelJoints[j].parent - modelJoints ) : -1;
		if( above >= 0 && above < j )
		{
			joints[j] *= joints[above];
		}
	}
	return model->Bounds( NULL );	// an md5 model takes the entity's, when it's asked with one
}

void View::Animate( int entity, const char* modelDef, const char* anim, int ms )
{
	if( animated != entity )
	{
		StopAnimating();
	}
	if( world == NULL || entity <= 0 || entity >= built.Num() || built[entity].entityDef < 0 || built[entity].joints == NULL )
	{
		return;
	}
	Built& b = built[entity];
	renderEntity_t re = *world->GetRenderEntity( b.entityDef );
	if( re.hModel == NULL || !Anims::Pose( modelDef, anim, ms, re.hModel, b.joints, re.bounds ) )
	{
		return;
	}
	re.joints = b.joints;
	re.forceUpdate = 1;
	world->UpdateEntityDef( b.entityDef, &re );
	animated = entity;
}

void View::StopAnimating()
{
	const int entity = animated;
	animated = -1;
	if( world == NULL || entity <= 0 || entity >= built.Num() || built[entity].entityDef < 0 || built[entity].joints == NULL )
	{
		return;
	}
	Built& b = built[entity];
	renderEntity_t re = *world->GetRenderEntity( b.entityDef );
	idDict args;
	if( re.hModel == NULL || document.Map() == NULL || entity >= document.Map()->GetNumEntities() )
	{
		return;
	}
	args = document.Map()->GetEntity( entity )->epairs;
	const idDecl* def = declManager->FindType( DECL_ENTITYDEF, args.GetString( "classname" ), false );
	if( def != NULL )
	{
		args.SetDefaults( &static_cast<const idDeclEntityDef*>( def )->dict );
	}
	re.bounds = StandingPose( args, re.hModel, b.joints );
	re.joints = b.joints;
	re.forceUpdate = 1;
	world->UpdateEntityDef( b.entityDef, &re );
}

void View::Preview( int entity, const idVec3& pivot, const idVec3& moved, const idMat3& turn, const idVec3* color )
{
	if( world == NULL || entity <= 0 || entity >= built.Num() )
	{
		return;
	}
	Built& b = built[entity];
	int index = -1;
	for( int i = 0; i < previewed.Num(); i++ )
	{
		if( previewed[i].entity == entity )
		{
			index = i;
		}
	}
	if( index < 0 )
	{
		previewed_t kept;
		memset( &kept, 0, sizeof( kept ) );
		kept.entity = entity;
		if( b.entityDef >= 0 )
		{
			kept.re = *world->GetRenderEntity( b.entityDef );
		}
		kept.light = b.light;
		index = previewed.Append( kept );
	}
	if( b.entityDef >= 0 )
	{
		renderEntity_t re = previewed[index].re;
		re.origin = ( re.origin - pivot ) * turn + pivot + moved;
		re.axis = re.axis * turn;
		world->UpdateEntityDef( b.entityDef, &re );
	}
	if( b.isLight )
	{
		b.light = previewed[index].light;
		b.light.origin = ( b.light.origin - pivot ) * turn + pivot + moved;
		b.light.axis = b.light.axis * turn;
		if( color != NULL )
		{
			b.light.shaderParms[SHADERPARM_RED] = color->x;
			b.light.shaderParms[SHADERPARM_GREEN] = color->y;
			b.light.shaderParms[SHADERPARM_BLUE] = color->z;
		}
		if( b.lightDef >= 0 )
		{
			world->UpdateLightDef( b.lightDef, &b.light );
		}
	}
}

void View::ClearPreview()
{
	for( int i = 0; i < previewed.Num(); i++ )
	{
		Built& b = built[previewed[i].entity];
		if( b.entityDef >= 0 )
		{
			world->UpdateEntityDef( b.entityDef, &previewed[i].re );
		}
		if( b.isLight )
		{
			b.light = previewed[i].light;
			if( b.lightDef >= 0 )
			{
				world->UpdateLightDef( b.lightDef, &b.light );
			}
		}
	}
	previewed.Clear();
}

// a thing's brushes, light or model in the view
void View::BuildEntity( const idMapFile* map, int i )
{
	const idMapEntity* ent = map->GetEntity( i );
	Built& b = built[i];

	// while a piece is edited in place, everything outside it is a ghost
	const bool focusing = focusOwners.Num() > 0;
	const bool ghost = focusing && i > 0 && !InFocus( ent->epairs );
	if( i == 0 && !focusing && ent->GetNumPrimitives() > 0 )
	{
		SortLevelChunks( ent );
		for( int c = 0; c < chunkPrims.Num(); c++ )
		{
			BuildLevelChunk( ent, c );
		}
		return;
	}
	if( ent->GetNumPrimitives() > 0 )
	{
		b.model = BuildBrushModel( ent, i, ( focusing && i == 0 ) ? 1 : 0 );
		if( b.model != NULL )
		{
			renderEntity_t re;
			memset( &re, 0, sizeof( re ) );
			re.hModel = b.model;
			re.axis = mat3_identity;
			re.bounds = b.model->Bounds();
			re.entityNum = i;
			re.shaderParms[ SHADERPARM_RED ] = 1.0f;
			re.shaderParms[ SHADERPARM_GREEN ] = 1.0f;
			re.shaderParms[ SHADERPARM_BLUE ] = 1.0f;
			re.shaderParms[ SHADERPARM_ALPHA ] = 1.0f;
			if( ghost )
			{
				re.customShader = declManager->FindMaterial( "editor/ghost" );
			}
			AddRemote( ent, i, re );
			b.entityDef = world->AddEntityDef( &re );
		}
		if( focusing && i == 0 )
		{
			b.ghostModel = BuildBrushModel( ent, i, 2 );
			if( b.ghostModel != NULL )
			{
				renderEntity_t re;
				memset( &re, 0, sizeof( re ) );
				re.hModel = b.ghostModel;
				re.axis = mat3_identity;
				re.bounds = b.ghostModel->Bounds();
				re.entityNum = i;
				re.shaderParms[ SHADERPARM_RED ] = 1.0f;
				re.shaderParms[ SHADERPARM_GREEN ] = 1.0f;
				re.shaderParms[ SHADERPARM_BLUE ] = 1.0f;
				re.shaderParms[ SHADERPARM_ALPHA ] = 1.0f;
				re.customShader = declManager->FindMaterial( "editor/ghost" );
				b.ghostDef = world->AddEntityDef( &re );
			}
		}
		return;
	}

	idDict args;
	MergedArgs( ent, args );
	const idDeclEntityDef* def = EntityDefFor( ent );
	const idStr spawnClass = args.GetString( "spawnclass" );

	if( spawnClass == "idLight" || idStr::Icmp( ent->epairs.GetString( "classname" ), "light" ) == 0 )
	{
		renderLight_t rl;
		memset( &rl, 0, sizeof( rl ) );
		gameEdit->ParseSpawnArgsToRenderLight( &args, &rl );
		b.lightDef = world->AddLightDef( &rl );
		b.isLight = true;
		b.light = rl;
		b.lightReach = rl.pointLight ? rl.lightRadius.Length() : ( rl.target.Length() + rl.right.Length() + rl.up.Length() + rl.end.Length() );
	}
	else if( args.GetString( "model" )[0] != '\0' && args.GetString( "model" )[0] != '*' )
	{
		renderEntity_t re;
		memset( &re, 0, sizeof( re ) );
		gameEdit->ParseSpawnArgsToRenderEntity( &args, &re, def );
		if( re.hModel != NULL && re.joints == NULL && re.hModel->NumJoints() > 0 && re.hModel->GetDefaultPose() != NULL )
		{
			// an animated model (DOOM 3's characters, machines) draws nothing without a pose,
			// and the renderer warned about it every frame: show the pose it was modelled in
			const int numJoints = re.hModel->NumJoints();
			b.joints = ( idJointMat* )Mem_Alloc16( SIMD_ROUND_JOINTS( numJoints ) * sizeof( idJointMat ), TAG_JOINTMAT );
			re.bounds = StandingPose( args, re.hModel, b.joints );
			re.numJoints = numJoints;
			re.joints = b.joints;
		}
		if( re.hModel != NULL )
		{
			re.entityNum = i;
			if( ghost )
			{
				re.customShader = declManager->FindMaterial( "editor/ghost" );
			}
			AddRemote( ent, i, re );
			b.entityDef = world->AddEntityDef( &re );
		}
	}
}

// a thing whose screen shows what a camera sees
void View::AddRemote( const idMapEntity* ent, int entity, renderEntity_t& re )
{
	renderView_t rv;
	BuildRenderView( rv );
	if( Cutscene::CameraView( ent->epairs.GetString( "cameraTarget" ), rv ) )
	{
		remote_t& remote = remotes.Alloc();
		remote.entity = entity;
		remote.view = new( TAG_RENDER ) renderView_t;
		*remote.view = rv;
		re.remoteRenderView = remote.view;
	}
}

void View::BuildRenderView( renderView_t& rv ) const
{
	memset( &rv, 0, sizeof( rv ) );

	const ImVec2 size = ImGui::GetIO().DisplaySize;
	const float aspect = ( size.x > 0.0f && size.y > 0.0f ) ? size.y / size.x : 9.0f / 16.0f;

	rv.fov_x = camera.fov;
	rv.fov_y = RAD2DEG( atanf( tanf( DEG2RAD( camera.fov * 0.5f ) ) * aspect ) ) * 2.0f;
	rv.vieworg = camera.origin;
	rv.vieworg_weapon = camera.origin;
	rv.viewaxis = camera.Axis();
	rv.time[0] = rv.time[1] = Sys_Milliseconds();
}

void View::ScreenRay( float x, float y, idVec3& start, idVec3& dir ) const
{
	renderView_t rv;
	BuildRenderView( rv );

	const ImVec2 size = ImGui::GetIO().DisplaySize;
	const float nx = ( size.x > 0.0f ) ? ( 2.0f * x / size.x - 1.0f ) : 0.0f;
	const float ny = ( size.y > 0.0f ) ? ( 1.0f - 2.0f * y / size.y ) : 0.0f;

	// view axis: [0] forward, [1] left, [2] up
	start = rv.vieworg;
	dir = rv.viewaxis[0]
		  - rv.viewaxis[1] * ( nx * tanf( DEG2RAD( rv.fov_x * 0.5f ) ) )
		  + rv.viewaxis[2] * ( ny * tanf( DEG2RAD( rv.fov_y * 0.5f ) ) );
	dir.Normalize();
}

// The floor grid is a real surface: a big translucent quad with a grid texture, so walls
// and floors hide it the way they hide everything else. One texture repeat is 8 grid steps.
static const char* GRID_MATERIAL = "editor/floorgrid";
static const float GRID_EXTENT = 32768.0f;

void View::FreeGrid()
{
	if( world != NULL && gridEntity >= 0 )
	{
		world->FreeEntityDef( gridEntity );
	}
	gridEntity = -1;
	if( gridModel != NULL )
	{
		renderModelManager->FreeModel( gridModel );
		gridModel = NULL;
	}
}

void View::UpdateGrid()
{
	const float step = idMath::ClampFloat( 1.0f, 4096.0f, gridSize );
	if( !showGrid )
	{
		FreeGrid();
		return;
	}
	if( gridEntity >= 0 && gridBuiltStep == step && gridBuiltZ == gridZ )
	{
		return;
	}
	FreeGrid();
	gridBuiltStep = step;
	gridBuiltZ = gridZ;

	const float repeat = step * 8.0f;
	const float z = gridZ + 0.1f;		// a hair above, so floors built on it don't flicker through
	const idVec2 corners[4] = { idVec2( -GRID_EXTENT, -GRID_EXTENT ), idVec2( GRID_EXTENT, -GRID_EXTENT ), idVec2( GRID_EXTENT, GRID_EXTENT ), idVec2( -GRID_EXTENT, GRID_EXTENT ) };

	srfTriangles_t* tri = R_AllocStaticTriSurf();
	R_AllocStaticTriSurfVerts( tri, 4 );
	R_AllocStaticTriSurfIndexes( tri, 6 );
	tri->numVerts = 4;
	tri->numIndexes = 6;
	for( int i = 0; i < 4; i++ )
	{
		idDrawVert& v = tri->verts[i];
		v.Clear();
		v.xyz.Set( corners[i].x, corners[i].y, z );
		v.SetTexCoord( corners[i].x / repeat, -corners[i].y / repeat );
		v.SetNormal( idVec3( 0, 0, 1 ) );
		v.SetTangent( idVec3( 1, 0, 0 ) );
		v.SetBiTangent( idVec3( 0, -1, 0 ) );
		v.SetColor( 0xffffffff );
	}
	// facing up: (c - a) x (b - a) points along +Z
	const triIndex_t indexes[6] = { 0, 2, 1, 0, 3, 2 };
	memcpy( tri->indexes, indexes, sizeof( indexes ) );
	tri->tangentsCalculated = true;
	R_BoundTriSurf( tri );

	gridModel = renderModelManager->AllocModel();
	gridModel->InitEmpty( "_daedaluseditor_floorgrid" );
	modelSurface_t surf;
	surf.id = 0;
	surf.shader = declManager->FindMaterial( GRID_MATERIAL );
	surf.geometry = tri;
	gridModel->AddSurface( surf );
	gridModel->FinishSurfaces( false );

	renderEntity_t re;
	memset( &re, 0, sizeof( re ) );
	re.hModel = gridModel;
	re.axis = mat3_identity;
	re.bounds = gridModel->Bounds();
	re.noShadow = true;
	re.shaderParms[ SHADERPARM_RED ] = 1.0f;
	re.shaderParms[ SHADERPARM_GREEN ] = 1.0f;
	re.shaderParms[ SHADERPARM_BLUE ] = 1.0f;
	re.shaderParms[ SHADERPARM_ALPHA ] = 1.0f;
	gridEntity = world->AddEntityDef( &re );
}

bool View::WorldToScreen( const idVec3& point, idVec2& screen ) const
{
	renderView_t rv;
	BuildRenderView( rv );
	const idVec3 d = point - rv.vieworg;
	const float forward = d * rv.viewaxis[0];
	if( forward < 1.0f )
	{
		return false;
	}

	// the inverse of ScreenRay
	const ImVec2 size = ImGui::GetIO().DisplaySize;
	const float nx = -( d * rv.viewaxis[1] ) / ( forward * tanf( DEG2RAD( rv.fov_x * 0.5f ) ) );
	const float ny = ( d * rv.viewaxis[2] ) / ( forward * tanf( DEG2RAD( rv.fov_y * 0.5f ) ) );
	screen.x = ( nx + 1.0f ) * 0.5f * size.x;
	screen.y = ( 1.0f - ny ) * 0.5f * size.y;
	return true;
}

// distance along the ray to a convex brush, or -1 when it misses; hitSide is the face it enters
// where a ray first crosses a curve, either side; -1 when it misses
static float RayPatch( const idMapPatch* patch, const idVec3& start, const idVec3& dir, idVec3* hitNormal = NULL )
{
	if( patch->GetWidth() < 2 || patch->GetHeight() < 2 )
	{
		return -1.0f;
	}
	idSurface_Patch surface( *patch );
	TessellatePatch( patch, surface, false );
	const int* indexes = surface.GetIndexes();
	float best = -1.0f;
	for( int i = 0; i + 2 < surface.GetNumIndexes(); i += 3 )
	{
		const idVec3& a = surface[indexes[i + 0]].xyz;
		const idVec3& b = surface[indexes[i + 1]].xyz;
		const idVec3& c = surface[indexes[i + 2]].xyz;
		const idVec3 e1 = b - a;
		const idVec3 e2 = c - a;
		const idVec3 p = dir.Cross( e2 );
		const float det = e1 * p;
		if( idMath::Fabs( det ) < 1e-8f )
		{
			continue;
		}
		const float inv = 1.0f / det;
		const idVec3 t = start - a;
		const float u = ( t * p ) * inv;
		if( u < 0.0f || u > 1.0f )
		{
			continue;
		}
		const idVec3 q = t.Cross( e1 );
		const float v = ( dir * q ) * inv;
		if( v < 0.0f || u + v > 1.0f )
		{
			continue;
		}
		const float dist = ( e2 * q ) * inv;
		if( dist >= 0.0f && ( best < 0.0f || dist < best ) )
		{
			best = dist;
			if( hitNormal != NULL )
			{
				*hitNormal = e1.Cross( e2 );
				hitNormal->Normalize();
				if( *hitNormal * dir > 0.0f )
				{
					*hitNormal = -*hitNormal;	// the side the ray came from
				}
			}
		}
	}
	return best;
}

static float RayBrush( const idMapBrush* brush, const idVec3& start, const idVec3& dir, int* hitSide = NULL )
{
	float enter = 0.0f;
	float leave = idMath::INFINITUM;
	float lastEnter = -idMath::INFINITUM;
	int enterSide = -1;

	for( int i = 0; i < brush->GetNumSides(); i++ )
	{
		const idPlane& plane = brush->GetSide( i )->GetPlane();
		const float d = plane.Distance( start );
		const float facing = plane.Normal() * dir;

		if( idMath::Fabs( facing ) < 1e-6f )
		{
			if( d > 0.0f )
			{
				return -1.0f;	// parallel and outside
			}
			continue;
		}

		const float t = -d / facing;
		if( facing < 0.0f )
		{
			if( t > lastEnter )
			{
				lastEnter = t;
				enterSide = i;
			}
			enter = Max( enter, t );
		}
		else
		{
			leave = Min( leave, t );
		}

		if( enter > leave )
		{
			return -1.0f;
		}
	}

	if( hitSide != NULL )
	{
		*hitSide = enterSide;
	}
	return enter;
}

Selection View::Pick( const Document& doc, float x, float y, bool faces ) const
{
	Selection best;
	const idMapFile* map = doc.Map();
	if( map == NULL )
	{
		return best;
	}

	idVec3 start, dir;
	ScreenRay( x, y, start, dir );

	float bestDist = idMath::INFINITUM;

	for( int i = 0; i < map->GetNumEntities(); i++ )
	{
		const idMapEntity* ent = map->GetEntity( i );

		if( ent->GetNumPrimitives() == 0 )
		{
			if( faces || ( focusOwners.Num() > 0 && !InFocus( ent->epairs ) ) )
			{
				continue;	// ghosts can't be picked
			}
			idBounds bounds;
			EntityBounds( ent, bounds );
			float scale;
			if( bounds.RayIntersection( start, dir, scale ) && scale >= 0.0f && scale < bestDist )
			{
				bestDist = scale;
				best = Selection( i );
			}
			continue;
		}

		for( int p = 0; p < ent->GetNumPrimitives(); p++ )
		{
			const idMapPrimitive* prim = ent->GetPrimitive( p );
			if( focusOwners.Num() > 0 && !InFocus( i == 0 ? prim->epairs : ent->epairs ) )
			{
				continue;
			}
			float dist = -1.0f;
			int side = -1;
			if( prim->GetType() == idMapPrimitive::TYPE_BRUSH )
			{
				dist = RayBrush( static_cast<const idMapBrush*>( prim ), start, dir, &side );
			}
			else if( !faces )
			{
				// the box first, then the curve itself: a tunnel's box holds the whole hall
				idBounds bounds;
				float scale;
				if( PrimitiveBounds( prim, bounds ) )
				{
					bounds.ExpandSelf( 1.0f );
					if( bounds.RayIntersection( start, dir, scale ) && scale < bestDist )
					{
						dist = RayPatch( static_cast<const idMapPatch*>( prim ), start, dir );
					}
				}
			}

			if( dist >= 0.0f && dist < bestDist && ( !faces || side >= 0 ) )
			{
				bestDist = dist;
				if( faces )
				{
					best = Selection( i, p, side );
				}
				else
				{
					// level brushes are picked one at a time; an entity's brushes pick the whole entity
					best = Selection( i, ( i == 0 ) ? p : -1 );
				}
			}
		}
	}

	return best;
}

bool View::Trace( const Document& doc, float x, float y, idVec3& point, idVec3& normal ) const
{
	if( doc.Map() == NULL )
	{
		return false;
	}
	const Selection hit = Pick( doc, x, y, true );
	idVec3 start, dir;
	ScreenRay( x, y, start, dir );
	float bestDist = -1.0f;
	if( hit.IsFace() )
	{
		const idMapBrush* brush = static_cast<const idMapBrush*>( doc.Map()->GetEntity( hit.entity )->GetPrimitive( hit.primitive ) );
		bestDist = RayBrush( brush, start, dir );
		if( bestDist >= 0.0f )
		{
			normal = brush->GetSide( hit.side )->GetPlane().Normal();
		}
	}

	// curves are surfaces too: floors of terrain, pipes to put things on
	const idMapFile* map = doc.Map();
	for( int i = 0; i < map->GetNumEntities(); i++ )
	{
		const idMapEntity* ent = map->GetEntity( i );
		for( int p = 0; p < ent->GetNumPrimitives(); p++ )
		{
			const idMapPrimitive* prim = ent->GetPrimitive( p );
			if( prim->GetType() != idMapPrimitive::TYPE_PATCH || ( focusOwners.Num() > 0 && !InFocus( i == 0 ? prim->epairs : ent->epairs ) ) )
			{
				continue;
			}
			idBounds bounds;
			float scale;
			if( !PrimitiveBounds( prim, bounds ) )
			{
				continue;
			}
			bounds.ExpandSelf( 1.0f );
			if( !bounds.RayIntersection( start, dir, scale ) || ( bestDist >= 0.0f && scale > bestDist ) )
			{
				continue;
			}
			idVec3 patchNormal;
			const float dist = RayPatch( static_cast<const idMapPatch*>( prim ), start, dir, &patchNormal );
			if( dist >= 0.0f && ( bestDist < 0.0f || dist < bestDist ) )
			{
				bestDist = dist;
				normal = patchNormal;
			}
		}
	}

	if( bestDist < 0.0f )
	{
		return false;
	}
	point = start + dir * bestDist;
	return true;
}

/*
====================
View::UpdateCamera

Unreal-style navigation:
	right mouse held		look around; WASD fly, Q/E down/up, Shift faster, wheel sets speed
	middle mouse held		pan
	Alt + left mouse held	orbit around orbitPivot
	wheel					move forward and back

While a button is held the pointer is hidden and kept in place, so it can't run
into the edge of the screen.
====================
*/
bool View::UpdateCamera( bool viewportHovered )
{
	ImGuiIO& io = ImGui::GetIO();
	const float dt = idMath::ClampFloat( 0.0f, 0.1f, io.DeltaTime );

	// which drag, if any, is moving the camera
	if( navMode == NAV_NONE && viewportHovered )
	{
		if( ImGui::IsMouseClicked( ImGuiMouseButton_Right ) )
		{
			navMode = NAV_LOOK;
		}
		else if( ImGui::IsMouseClicked( ImGuiMouseButton_Middle ) )
		{
			navMode = NAV_PAN;
		}
		else if( io.KeyAlt && ImGui::IsMouseClicked( ImGuiMouseButton_Left ) )
		{
			navMode = NAV_ORBIT;
		}
		if( navMode != NAV_NONE )
		{
			navAnchor.Set( io.MousePos.x, io.MousePos.y );
		}
	}
	if( ( navMode == NAV_LOOK && !ImGui::IsMouseDown( ImGuiMouseButton_Right ) ) ||
			( navMode == NAV_PAN && !ImGui::IsMouseDown( ImGuiMouseButton_Middle ) ) ||
			( navMode == NAV_ORBIT && !ImGui::IsMouseDown( ImGuiMouseButton_Left ) ) )
	{
		navMode = NAV_NONE;
	}

	// While a drag moves the camera the pointer is held still and hidden, and the raw
	// movement of the mouse (no pointer acceleration) drives the camera, as in a game.
	idVec2 delta( 0, 0 );
	if( navMode != NAV_NONE )
	{
		if( !navCaptured )
		{
			Sys_CaptureMouseForLook( true, ( int )navAnchor.x, ( int )navAnchor.y );
			navCaptured = true;
		}
		Sys_GetMouseLookDelta( delta.x, delta.y );
		delta *= editor_lookSensitivity.GetFloat();
		ImGuiHook::SetMousePos( navAnchor.x, navAnchor.y );
		ImGui::SetMouseCursor( ImGuiMouseCursor_None );
	}
	else if( navCaptured )
	{
		Sys_CaptureMouseForLook( false, ( int )navAnchor.x, ( int )navAnchor.y );
		ImGuiHook::SetMousePos( navAnchor.x, navAnchor.y );
		navCaptured = false;
	}

	const idMat3 axis = camera.Axis();

	switch( navMode )
	{
		case NAV_LOOK:
		{
			camera.yaw -= delta.x * 0.11f;
			camera.pitch = idMath::ClampFloat( -89.0f, 89.0f, camera.pitch + delta.y * 0.11f );

			float speed = camera.speed * ( io.KeyShift ? 3.0f : 1.0f );
			idVec3 move = vec3_zero;
			if( ImGui::IsKeyDown( ImGuiKey_W ) )
			{
				move += axis[0];
			}
			if( ImGui::IsKeyDown( ImGuiKey_S ) )
			{
				move -= axis[0];
			}
			if( ImGui::IsKeyDown( ImGuiKey_A ) )
			{
				move += axis[1];
			}
			if( ImGui::IsKeyDown( ImGuiKey_D ) )
			{
				move -= axis[1];
			}
			if( ImGui::IsKeyDown( ImGuiKey_E ) )
			{
				move += idVec3( 0, 0, 1 );
			}
			if( ImGui::IsKeyDown( ImGuiKey_Q ) )
			{
				move -= idVec3( 0, 0, 1 );
			}
			camera.origin += move * speed * dt;

			// the wheel changes flying speed while looking around
			if( io.MouseWheel != 0.0f )
			{
				camera.speed = idMath::ClampFloat( 32.0f, 4096.0f, camera.speed * ( io.MouseWheel > 0.0f ? 1.25f : 0.8f ) );
			}
			break;
		}

		case NAV_PAN:
		{
			// faster when far from what's in front, like dragging the world by hand
			const float scale = Max( 0.25f, camera.speed / 384.0f ) * 0.75f;
			camera.origin += axis[1] * delta.x * scale;
			camera.origin += axis[2] * delta.y * scale;
			break;
		}

		case NAV_ORBIT:
		{
			const float distance = Max( 16.0f, ( orbitPivot - camera.origin ).Length() );
			camera.yaw -= delta.x * 0.15f;
			camera.pitch = idMath::ClampFloat( -89.0f, 89.0f, camera.pitch + delta.y * 0.15f );
			camera.origin = orbitPivot - camera.Axis()[0] * distance;
			break;
		}

		default:
		{
			if( viewportHovered && io.MouseWheel != 0.0f )
			{
				// toward or away from what's under the pointer
				idVec3 start, dir;
				ScreenRay( io.MousePos.x, io.MousePos.y, start, dir );
				camera.origin += dir * io.MouseWheel * Max( 32.0f, camera.speed * 0.25f );
			}
			break;
		}
	}

	return navMode != NAV_NONE;
}

void View::ClearOutlines()
{
	if( world != NULL )
	{
		world->DebugClearLines( 0 );
	}
}

void View::Draw( const Document& doc )
{
	Sync( doc );

	// the level's fill light (the game sets the same from worldspawn when it loads)
	{
		const idMapFile* map = doc.Map();
		const float fill = ( map != NULL && map->GetNumEntities() > 0 ) ? map->GetEntity( 0 )->epairs.GetFloat( "fill_light", "0.12" ) : 0.12f;
		if( cvarSystem->GetCVarFloat( "r_fillLight" ) != fill )
		{
			cvarSystem->SetCVarFloat( "r_fillLight", fill );
		}
	}

	if( world == NULL )
	{
		return;
	}

	// Outlines are debug lines, which the game clears every frame. Nothing else does
	// while editing, so clear them here or they pile up until the buffer is full.
	world->DebugClearLines( 0 );

	// the leak: a line from inside the level out through the gap
	for( int i = 0; i + 1 < leakPath.Num(); i++ )
	{
		world->DebugLine( colorRed, leakPath[i], leakPath[i + 1], 0, false );
	}
	if( leakPath.Num() > 0 )
	{
		world->DebugArrow( colorRed, leakPath[leakPath.Num() - 2 >= 0 ? leakPath.Num() - 2 : 0], leakPath[leakPath.Num() - 1], 12 );
	}

	// portals between areas, each outlined with a cross so it reads as a doorway's "window"
	if( showAreas )
	{
		for( int i = 0; i < portals.Num(); i++ )
		{
			const idList<idVec3>& pts = portals[i].points;
			for( int j = 0; j < pts.Num(); j++ )
			{
				world->DebugLine( colorCyan, pts[j], pts[( j + 1 ) % pts.Num()], 0, true );
			}
			if( pts.Num() >= 4 )
			{
				world->DebugLine( idVec4( 0.0f, 1.0f, 1.0f, 0.4f ), pts[0], pts[2], 0, true );
				world->DebugLine( idVec4( 0.0f, 1.0f, 1.0f, 0.4f ), pts[1], pts[3], 0, true );
			}
		}
	}

	const idMapFile* map = doc.Map();
	if( map != NULL )
	{
		// point entities: coloured boxes, as their definitions ask
		for( int i = 0; i < map->GetNumEntities(); i++ )
		{
			const idMapEntity* ent = map->GetEntity( i );
			if( ent->GetNumPrimitives() > 0 )
			{
				continue;
			}
			idBounds bounds;
			EntityBounds( ent, bounds );
			idVec3 color( 0.5f, 0.5f, 1.0f );
			const idDeclEntityDef* def = EntityDefFor( ent );
			if( def != NULL )
			{
				def->dict.GetVector( "editor_color", "0.5 0.5 1", color );
			}
			const bool selected = doc.selection.Contains( Selection( i ) );
			const idVec4 boxColor = selected ? COLOR_SELECTED : idVec4( color.x, color.y, color.z, 1.0f );

			// turned with the entity, with an arrow for the way it faces
			idMat3 axis;
			const bool turned = EntityAxis( ent, axis );
			const idVec3 origin = ent->epairs.GetVector( "origin" );
			world->DebugBox( boxColor, idBox( idBounds( bounds[0] - origin, bounds[1] - origin ), origin, axis ) );
			if( turned || idStr::Icmp( ent->epairs.GetString( "classname" ), "info_player_start" ) == 0 )
			{
				const float length = Max( 24.0f, ( bounds[1].x - bounds[0].x ) * 1.25f );
				const idVec3 center = bounds.GetCenter();
				world->DebugArrow( boxColor, center, center + axis[0] * length, 6 );
			}
		}



		DrawLinks( doc );

		// brush outlines: all of them in wireframe mode, otherwise just the selection
		for( int i = 0; i < map->GetNumEntities(); i++ )
		{
			const idMapEntity* ent = map->GetEntity( i );
			for( int p = 0; p < ent->GetNumPrimitives(); p++ )
			{
				const bool selected = ( i != 0 && doc.selection.Contains( Selection( i ) ) ) || doc.selection.Contains( Selection( i, p ) );
				const bool selectedWorldBrush = false;
				if( !wireframe && !selected && !selectedWorldBrush )
				{
					continue;
				}

				const idMapPrimitive* prim = ent->GetPrimitive( p );
				if( prim->GetType() == idMapPrimitive::TYPE_PATCH && selected )
				{
					// a selected curve shows its own shape, row by row and column by column
					const idMapPatch* patch = static_cast<const idMapPatch*>( prim );
					if( patch->GetWidth() >= 2 && patch->GetHeight() >= 2 )
					{
						idSurface_Patch surface( *patch );
						TessellatePatch( patch, surface, false );
						const int w = surface.GetWidth();
						const int h = surface.GetHeight();
						for( int r = 0; r < h; r++ )
						{
							for( int c = 0; c < w; c++ )
							{
								if( c + 1 < w )
								{
									world->DebugLine( COLOR_SELECTED, surface[r * w + c].xyz, surface[r * w + c + 1].xyz );
								}
								if( r + 1 < h )
								{
									world->DebugLine( COLOR_SELECTED, surface[r * w + c].xyz, surface[( r + 1 ) * w + c].xyz );
								}
							}
						}
					}
					continue;
				}
				if( prim->GetType() != idMapPrimitive::TYPE_BRUSH )
				{
					idBounds bounds;
					if( PrimitiveBounds( prim, bounds ) )
					{
						world->DebugBounds( ( selected || selectedWorldBrush ) ? COLOR_SELECTED : COLOR_WIRE, bounds );
					}
					continue;
				}

				const idMapBrush* brush = static_cast<const idMapBrush*>( prim );
				for( int s = 0; s < brush->GetNumSides(); s++ )
				{
					idWinding w;
					if( BrushSideWinding( brush, s, w ) )
					{
						world->DebugWinding( ( selected || selectedWorldBrush ) ? COLOR_SELECTED : COLOR_WIRE, w, vec3_origin, mat3_identity );
					}
				}
			}
		}
	}

	// doors show which way they open and how far
	if( map != NULL && !doc.selection.IsFaces() )
	{
		for( int i = 0; i < doc.selection.Num(); i++ )
		{
			const Selection& sel = doc.selection[i];
			if( sel.entity <= 0 || sel.entity >= map->GetNumEntities() )
			{
				continue;
			}
			const idMapEntity* ent = map->GetEntity( sel.entity );
			if( idStr::Icmp( ent->epairs.GetString( "classname" ), "func_door" ) != 0 )
			{
				continue;
			}
			const idDeclEntityDef* def = EntityDefFor( ent );
			idDict args;
			if( def != NULL )
			{
				args.Copy( def->dict );
			}
			args.Copy( ent->epairs );

			const float dir = args.GetFloat( "movedir", args.GetString( "angle", "0" ) );
			idVec3 move;
			if( dir == -1.0f )
			{
				move.Set( 0, 0, 1 );
			}
			else if( dir == -2.0f )
			{
				move.Set( 0, 0, -1 );
			}
			else
			{
				move = idAngles( 0, dir, 0 ).ToForward();
			}

			idBounds bounds;
			EntityBounds( ent, bounds );
			const idVec3 size = bounds[1] - bounds[0];
			const float travel = idMath::Fabs( move.x ) * size.x + idMath::Fabs( move.y ) * size.y + idMath::Fabs( move.z ) * size.z - args.GetFloat( "lip", "8" );
			const idVec3 start = bounds.GetCenter();
			world->DebugArrow( COLOR_DOOR, start, start + move * Max( travel, 16.0f ), 8 );
			world->DebugBounds( COLOR_DOOR, bounds, move * Max( travel, 0.0f ) );
		}
	}

	// selected faces: their outline, plus a slightly smaller one inside so they stand out
	if( map != NULL && doc.selection.IsFaces() )
	{
		for( int i = 0; i < doc.selection.Num(); i++ )
		{
			const Selection& sel = doc.selection[i];
			if( sel.entity >= map->GetNumEntities() || sel.primitive >= map->GetEntity( sel.entity )->GetNumPrimitives() )
			{
				continue;
			}
			const idMapPrimitive* prim = map->GetEntity( sel.entity )->GetPrimitive( sel.primitive );
			if( prim->GetType() != idMapPrimitive::TYPE_BRUSH )
			{
				continue;
			}
			idWinding w;
			if( !BrushSideWinding( static_cast<const idMapBrush*>( prim ), sel.side, w ) )
			{
				continue;
			}
			world->DebugWinding( COLOR_FACE, w, vec3_origin, mat3_identity );

			const idVec3 center = w.GetCenter();
			const idVec3 lift = static_cast<const idMapBrush*>( prim )->GetSide( sel.side )->GetPlane().Normal() * 0.5f;
			for( int j = 0; j < w.GetNumPoints(); j++ )
			{
				w[j].ToVec3() = center + ( w[j].ToVec3() - center ) * 0.92f + lift;
			}
			world->DebugWinding( COLOR_FACE, w, vec3_origin, mat3_identity );
		}
	}

	UpdateGrid();

	renderView_t rv;
	BuildRenderView( rv );
	CullLights( rv.vieworg );
	UpdateRemotes( doc, rv );
	world->RenderScene( &rv );
}

bool IsLinkKey( const char* key, const char* value )
{
	if( value == NULL || value[0] == '\0' )
	{
		return false;
	}
	const bool named = idStr::Icmpn( key, "target", 6 ) == 0 || idStr::Icmp( key, "bind" ) == 0 || idStr::Icmpn( key, "guitarget", 9 ) == 0 || idStr::Icmp( key, "cameraTarget" ) == 0;
	if( !named )
	{
		return false;
	}
	float a, b, c;
	return sscanf( value, "%f %f %f", &a, &b, &c ) != 3;
}

void View::DrawLinks( const Document& doc )
{
	const idMapFile* map = doc.Map();
	if( map == NULL )
	{
		return;
	}
	if( map != linkNamesMap || doc.Revision() != linkNamesRevision )
	{
		linkNames.Clear();
		for( int i = 0; i < map->GetNumEntities(); i++ )
		{
			const char* name = map->GetEntity( i )->epairs.GetString( "name" );
			if( name[0] != '\0' )
			{
				linkNames.Set( name, i );
			}
		}
		linkNamesMap = map;
		linkNamesRevision = doc.Revision();
	}

	static const idVec4 COLOR_LINK_OUT( 1.0f, 0.85f, 0.2f, 1.0f );		// from the selection
	static const idVec4 COLOR_LINK_IN( 1.0f, 0.5f, 0.1f, 1.0f );		// to the selection
	static const idVec4 COLOR_LINK( 0.35f, 0.75f, 0.85f, 1.0f );		// the rest, with showLinks

	idBounds from, to;
	for( int i = 1; i < map->GetNumEntities(); i++ )
	{
		const idMapEntity* ent = map->GetEntity( i );
		const bool sourceSelected = doc.selection.Contains( Selection( i ) );
		for( int k = 0; k < ent->epairs.GetNumKeyVals(); k++ )
		{
			const idKeyValue* kv = ent->epairs.GetKeyVal( k );
			if( !IsLinkKey( kv->GetKey(), kv->GetValue() ) )
			{
				continue;
			}
			int* target = NULL;
			if( !linkNames.Get( kv->GetValue(), &target ) || *target == i )
			{
				continue;
			}
			const bool targetSelected = doc.selection.Contains( Selection( *target ) );
			if( !showLinks && !sourceSelected && !targetSelected )
			{
				continue;
			}
			EntityBounds( ent, from );
			EntityBounds( map->GetEntity( *target ), to );
			const idVec4& color = sourceSelected ? COLOR_LINK_OUT : ( targetSelected ? COLOR_LINK_IN : COLOR_LINK );
			world->DebugArrow( color, from.GetCenter(), to.GetCenter(), 8 );
		}
	}
}

void View::CullLights( const idVec3& eye )
{
	// with a build's areas the renderer already leaves out lights the camera can't see
	const bool hasAreas = static_cast<idRenderWorldLocal*>( world )->numPortalAreas > 1;
	const float limit = hasAreas ? 0.0f : editor_lightDistance.GetFloat();
	for( int i = 0; i < built.Num(); i++ )
	{
		Built& b = built[i];
		if( !b.isLight )
		{
			continue;
		}
		const bool inReach = limit <= 0.0f || ( b.light.origin - eye ).Length() - b.lightReach <= limit;
		if( inReach && b.lightDef < 0 )
		{
			b.lightDef = world->AddLightDef( &b.light );
		}
		else if( !inReach && b.lightDef >= 0 )
		{
			world->FreeLightDef( b.lightDef );
			b.lightDef = -1;
		}
	}
}

} // namespace DaedalusEditor

#endif // DAEDALUS_EDITOR
