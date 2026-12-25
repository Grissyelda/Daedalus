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

#ifndef __DAEDALUS_EDITOR_VIEW_H__
#define __DAEDALUS_EDITOR_VIEW_H__

#include "EditorDocument.h"

/*
===============================================================================

	The editor's 3D view.

	Renders the open document live, without compiling it: every brush becomes
	a render model with its real materials, lights and models are added as in
	the game, and point entities are drawn as coloured boxes. Rebuilt whenever
	the document's revision changes.

	The camera flies like other editors: hold the right mouse button to look,
	WASD/QE to move while it's held, mouse wheel to move forward and back.

===============================================================================
*/

namespace DaedalusEditor
{

// a curve cut into triangles the way the level build does it (surface starts as a copy of patch)
void TessellatePatch( const idMapPatch* patch, idSurface_Patch& surface, bool normals );

class EditorCamera
{
public:
	idVec3			origin = idVec3( 0, 0, 64 );
	float			yaw = 0.0f;
	float			pitch = 0.0f;
	float			speed = 384.0f;		// units per second
	float			roll = 0.0f;		// only a cutscene's camera leans
	float			fov = 90.0f;

	idMat3			Axis() const;
	void			Focus( const idBounds& bounds );
};

// a key that names another thing: target, target1..., bind, guitarget... (a projected
// light's "target" is a vector, not a link)
bool			IsLinkKey( const char* key, const char* value );

class View
{
public:
	View();

	EditorCamera	camera;

	// rebuild from the document when it has changed
	void			Sync( const Document& doc );

	// build again on the next Sync even if the document hasn't changed (a model it uses was reloaded)
	void			Rebuild()
	{
		builtRevision = -1;
	}

	// a big level that was just opened goes in a part each frame, so the editor can show how far it is
	bool			IsLoading() const
	{
		return loading != LOAD_DONE;
	}
	float			LoadingProgress() const;	// 0 to 1
	const char*		LoadingStage() const;

	// render the 3D view (fills the screen behind the editor panels)
	void			Draw( const Document& doc );

	// the outlines are debug lines, which every view draws; clear them when the game takes over
	void			ClearOutlines();

	// camera movement; call once per frame with ImGui's input state. True while a mouse
	// drag is moving the camera, when clicks mustn't select or edit anything.
	bool			UpdateCamera( bool viewportHovered );
	bool			IsNavigating() const
	{
		return navMode != NAV_NONE;
	}

	// what Alt + left drag orbits around; the shell sets it when an orbit starts
	idVec3			orbitPivot = vec3_origin;

	// what's under the screen position (pixels), or an empty selection;
	// with faces set, the brush face itself
	Selection		Pick( const Document& doc, float x, float y, bool faces = false ) const;

	// the first surface (brush face or curve) under the screen position; false when the ray hits nothing
	bool			Trace( const Document& doc, float x, float y, idVec3& point, idVec3& normal ) const;

	// where a point lands on screen (pixels); false when it's behind the camera
	bool			WorldToScreen( const idVec3& point, idVec2& screen ) const;

	// a ray through the screen position (pixels)
	void			ScreenRay( float x, float y, idVec3& start, idVec3& dir ) const;

	// fills a renderView_t for the current camera and screen
	void			BuildRenderView( renderView_t& view ) const;

	void			Shutdown();

	// shows a thing somewhere else for now (a cutscene's times being looked through): moved, and turned
	// about pivot; a light in another colour (NULL: its own). The level itself doesn't change
	void			Preview( int entity, const idVec3& pivot, const idVec3& moved, const idMat3& turn, const idVec3* color );
	void			ClearPreview();

	// shows a thing in an animation, at a time in it (the Animation panel), until it's put back
	void			Animate( int entity, const char* modelDef, const char* anim, int ms );
	void			StopAnimating();

	idList<idVec3>	leakPath;				// the last build's leak, from inside out to the void (drawn in red)

	// the last build's areas and the portals between them (from <level>.proc)
	struct portal_t
	{
		idList<idVec3>	points;
		int				areas[2];
	};
	idList<portal_t>	portals;
	int				numAreas = 0;
	bool			showAreas = false;		// draw the portals
	bool			showLinks = false;		// draw every link in the level, not just the selection's
	idStrList		focusOwners;			// a piece being edited: things not owned by these are drawn as ghosts
	bool			wireframe = false;		// draw triangle outlines over everything
	bool			showGrid = true;		// a grid on the floor plane
	float			gridSize = 8.0f;		// the editor's grid step, set by the shell
	float			gridZ = 0.0f;			// height of the floor grid

private:
	enum navMode_t
	{
		NAV_NONE,
		NAV_LOOK,
		NAV_PAN,
		NAV_ORBIT
	};
	navMode_t		navMode = NAV_NONE;
	idVec2			navAnchor;
	bool			navCaptured = false;

	struct Built
	{
		idRenderModel* 	model = NULL;
		qhandle_t		entityDef = -1;
		qhandle_t		lightDef = -1;
		idRenderModel* 	ghostModel = NULL;		// the level's brushes outside the piece being edited
		qhandle_t		ghostDef = -1;
		idJointMat* 	joints = NULL;			// the pose an animated model is shown in
		bool			isLight = false;		// a light, kept so it can leave and rejoin the view
		renderLight_t	light;
		float			lightReach = 0.0f;
	};

	// loading a level (the main menu after Play is one too) takes every model that comes from a
	// file out of all views: put them back
	void			ModelsBack();
	int				seenLevelLoads = 0;

	// lights whose reach is further than editor_lightDistance from the camera are left out
	void			CullLights( const idVec3& eye );

	// screens that show what a camera sees, and that camera's view, kept up to date for the renderer
	struct remote_t
	{
		int				entity;
		renderView_t* 	view;
	};
	idList<remote_t>	remotes;
	void			UpdateRemotes( const Document& doc, const renderView_t& own );

	// arrows from things to what they link to
	void			DrawLinks( const Document& doc );
	idHashTable<int> linkNames;				// thing name -> entity index, for the links
	const idMapFile* linkNamesMap = NULL;
	int				linkNamesRevision = -1;

	void			FreeAll();
	void			FreeGrid();
	void			UpdateGrid();

	idRenderModel* 	gridModel = NULL;
	qhandle_t		gridEntity = -1;
	float			gridBuiltStep = 0.0f;
	float			gridBuiltZ = 0.0f;
	// focus: 0 all, 1 in the piece, 2 outside it; prims: only these primitives (NULL for all)
	idRenderModel* 	BuildBrushModel( const idMapEntity* ent, int entityNum, int focus = 0, const idList<int>* prims = NULL, int chunk = -1 );
	void			SortLevelChunks( const idMapEntity* ent );
	void			BuildLevelChunk( const idMapEntity* ent, int chunk );
	void			BuildEntity( const idMapFile* map, int entity );
	void			AddRemote( const idMapEntity* ent, int entity, renderEntity_t& re );
	void			LoadAreas( const Document& doc );
	void			AllocInteractions();
	void			LoadSome( const Document& doc );

	enum loading_t
	{
		LOAD_DONE,
		LOAD_START,			// nothing in yet: a frame to say so
		LOAD_PARTS			// the level's brushes, then its lights and things
	};
	loading_t				loading = LOAD_DONE;
	idList<int>				loadOrder;		// the entities still to go in, lights first
	int						loadChunk = 0;
	int						loadEntity = 0;
	int						loadFrames = 0;
	int						loadStartTime = 0;
	int						loadLastTime = 0;
	int						loadLongest = 0;	// the longest frame while it went in
	idList<idList<int>>		chunkPrims;		// the level's brushes and curves, by the cube they're in

	// the level's own brushes, in pieces of space, so a light only lights (and shadows) what's near it
	idList<idRenderModel*>	chunkModels;
	idList<qhandle_t>		chunkDefs;
	bool			InFocus( const idDict& dict ) const;

	idRenderWorld* 	world;
	idList<Built>	built;
	struct previewed_t
	{
		int				entity;
		renderEntity_t	re;			// as it was
		renderLight_t	light;
	};
	idList<previewed_t>	previewed;
	int				animated = -1;			// the thing in an animation, -1 for none
	int				builtRevision;
	const idMapFile* builtMap;
	idStr			builtFocus;
	bool			builtToolSurfaces = false;
	bool			builtTriggerSurfaces = true;
};

extern View view;

}

#endif /* !__DAEDALUS_EDITOR_VIEW_H__ */
