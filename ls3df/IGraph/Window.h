#pragma once

// What the widescreen fix adds to IGraph (Window.cpp; none of it is in the original)

#include "IGraph/IGraph.h"

bool IsGameWindow();
bool IsScreenResized();
void PrepareGameWindow(IGRAPH_INIT_DESC *desc);
HCURSOR LoadGameCursor();
HWND CreateGameWindow(HINSTANCE hinstance);
void PreparePresentParams();
bool GameWindowMessage(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam, LRESULT *result);
void ReadWindowKeys(uchar *keys);
void UpdateGameWindow();
void CloseGameWindow();

void ResetStageFilters();
HRESULT SetStageTexture(int stage, IDirect3DBaseTexture8 *texture);
void SetStageFilter(int stage, D3DTEXTURESTAGESTATETYPE type, DWORD value);

const void *ScaleTransformedVertices(D3DPRIMITIVETYPE *type, uint *num_prims, const void *verts);
