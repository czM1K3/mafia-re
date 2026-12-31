#pragma once

// The reflective water, ported from ThirteenAG's Mafia.FusionFix (WidescreenFixesPack); none of it is in the original.
// The scene is rendered once more into a texture before the frame, through a copy of the camera mirrored at the water.
// The water is then drawn with animated waves, a mix of the reflection and the game's own water texture, and the sun's
// highlight: vertex shader 1.1 and pixel shader 1.4.

#include "I3D/I3d_common.h"

struct IDirect3DBaseTexture8;
class ITexture;

// Set while the reflection is rendered, and the camera it is rendered through
extern bool renderReflection;
extern I3D_camera *pReflectionCamera;

// Renders the reflection, from the driver's Render once it began the frame
void RenderWaterReflection(I3D_scene *scene);
// The device's DrawIndexedPrimitive of triangles, for the visuals that may be water
HRESULT DrawVisualTriangles(uint num_verts, uint first_index, uint num_faces);
// SetStageTexture's stage 0
void WaterSetTexture(IDirect3DBaseTexture8 *texture);
// A texture was created from the file, or is closed (name NULL)
void WaterTextureCreated(ITexture *texture, const char *name);
// Before a reset, and with everything before the device is released
void ReleaseWater(bool all);
