// What the widescreen fix adds to IGraph (common/fusionfix.h, none of it is in the original): the window's modes, Alt+Enter,
// the window's size, the cursor held in the window, multisampling, anisotropic filtering, the lines' thickness and
// stand-ins for buffers a lost device doesn't lock. The names are ours. IGraph.cpp calls it.

// The monitors' functions
#define WINVER 0x0500
#define DIRECTINPUT_VERSION 0x0800
#include <windows.h>
#include <dinput.h>
#include "I3D/I3d_math.h"
#include "IGraph/IGraph.h"
#include "IGraph/Window.h"
#include "I3D/render/Water.h"
#include "I3D/I3D.h"
#include "I3D/render/render.h"
#include "fusionfix.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

extern IGRAPH_INIT_DESC m_InitDesc;
extern D3DPRESENT_PARAMETERS m_D3DPresentParams;
extern IDirect3D8 *m_pD3D8;
extern IDirect3DDevice8 *m_pD3DDevice8;
extern D3DVIEWPORT8 m_D3DViewPort8;
extern D3DDEVTYPE m_D3DDevType;
extern HWND m_MainHWnd;

LS3D_RESULT ResetDevice(bool reset);

// The window the game asked for, not a tool's with a child window or a menu
static bool game_window;
static int window_mode;                 // WINDOW_*
static int last_window_mode = WINDOW_WINDOWED;
static bool changing;                   // the device is being reset for another mode or size
static bool toggle_requested;           // Alt+Enter
static bool resize_requested;           // the window's border was dragged, or it was maximized or restored
static bool maximized;
static bool moving;                     // the window is being moved or sized
static bool screen_resized;             // since then the cameras' aspect ratio has to be looked at
static RECT window_rect;                // the window's from before full screen
static bool have_window_rect;
static D3DFORMAT window_format, fullscreen_format;
static uint fullscreen_interval, fullscreen_refresh;
// What the engine asked for
static D3DMULTISAMPLE_TYPE engine_samples;
static D3DSWAPEFFECT engine_swap_effect;
static bool clip_owned;
static RECT clip_rect;

// Whether the settings of the window are for this window
bool IsGameWindow()
{
    return game_window;
}

bool IsScreenResized()
{
    return screen_resized;
}

// Init's description: the size and the mode. A size of 0 is the desktop's.
void PrepareGameWindow(IGRAPH_INIT_DESC *desc)
{
    game_window = !(desc->flags & (IGRAPH_CHILD_WINDOW | IGRAPH_MENU));
    if (!game_window)
        return;
    window_mode = desc->flags & IGRAPH_FULLSCREEN ? WINDOW_FULLSCREEN :
        LS3DGetFusion()->settings.window_mode == WINDOW_BORDERLESS ? WINDOW_BORDERLESS : WINDOW_WINDOWED;
    if (window_mode)
        last_window_mode = window_mode;
    if (window_mode == WINDOW_BORDERLESS || desc->width <= 0 || desc->height <= 0) {
        desc->width = GetSystemMetrics(SM_CXSCREEN);
        desc->height = GetSystemMetrics(SM_CYSCREEN);
    }
}

// The arrow in the size of the HUD, one for the window class's lifetime
HCURSOR LoadGameCursor()
{
    HCURSOR cursor = LoadCursorA(NULL, IDC_ARROW);
    float scale = m_InitDesc.height / 600.0f;
    if (!game_window || scale <= 1.0f)
        return cursor;
    HCURSOR scaled = (HCURSOR)CopyImage(cursor, IMAGE_CURSOR, (int)(GetSystemMetrics(SM_CXCURSOR) * scale + .5f),
        (int)(GetSystemMetrics(SM_CYCURSOR) * scale + .5f), 0);
    return scaled ? scaled : cursor;
}

static DWORD WindowStyle(int mode)
{
    return mode == WINDOW_WINDOWED ? WS_OVERLAPPEDWINDOW : WS_POPUP;
}

static void GetMonitor(HWND hwnd, MONITORINFO *info)
{
    info->cbSize = sizeof(*info);
    if (hwnd && GetMonitorInfo(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), info))
        return;
    SetRect(&info->rcMonitor, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
    SystemParametersInfo(SPI_GETWORKAREA, 0, &info->rcWork, 0);
}

// Where the window of the mode goes: over the monitor, or in the middle of its work area around the client size, which
// is made smaller, in its proportions, if it doesn't fit there
static void PlaceWindow(HWND hwnd, int mode, RECT *rc)
{
    MONITORINFO info;
    GetMonitor(hwnd, &info);
    if (mode != WINDOW_WINDOWED) {
        *rc = info.rcMonitor;
        return;
    }
    RECT frame = {0, 0, 0, 0};
    AdjustWindowRectEx(&frame, WindowStyle(mode), FALSE, 0);
    int frame_x = frame.right - frame.left;
    int frame_y = frame.bottom - frame.top;
    int max_x = info.rcWork.right - info.rcWork.left - frame_x;
    int max_y = info.rcWork.bottom - info.rcWork.top - frame_y;
    double scale = 1.0;
    if (m_InitDesc.width > max_x)
        scale = (double)max_x / m_InitDesc.width;
    if (m_InitDesc.height * scale > max_y)
        scale = (double)max_y / m_InitDesc.height;
    int sx = (int)(m_InitDesc.width * scale + .5) + frame_x;
    int sy = (int)(m_InitDesc.height * scale + .5) + frame_y;
    rc->left = (info.rcWork.left + info.rcWork.right - sx) / 2;
    rc->top = (info.rcWork.top + info.rcWork.bottom - sy) / 2;
    rc->right = rc->left + sx;
    rc->bottom = rc->top + sy;
}

// The window for the windowed and borderless modes. The picture gets the size of its client area.
HWND CreateGameWindow(HINSTANCE hinstance)
{
    RECT rc;
    PlaceWindow(NULL, window_mode, &rc);
    HWND hwnd = CreateWindowExA(0, "LS3D", "LS3D engine", WindowStyle(window_mode) | WS_VISIBLE, rc.left, rc.top,
        rc.right - rc.left, rc.bottom - rc.top, NULL, NULL, hinstance, NULL);
    RECT client;
    if (hwnd && GetClientRect(hwnd, &client) && client.right > 0 && client.bottom > 0) {
        m_InitDesc.width = client.right;
        m_InitDesc.height = client.bottom;
    }
    return hwnd;
}

// The highest number of samples up to the setting that the card has with both formats, else the engine's own
static void ApplyMultisampling(D3DPRESENT_PARAMETERS *params)
{
    params->MultiSampleType = engine_samples;
    params->SwapEffect = engine_swap_effect;
    for (int samples = LS3DGetFusion()->settings.msaa; samples > 1; samples /= 2) {
        D3DMULTISAMPLE_TYPE type = (D3DMULTISAMPLE_TYPE)samples;
        if (FAILED(m_pD3D8->CheckDeviceMultiSampleType(m_InitDesc.adapter, m_D3DDevType, params->BackBufferFormat,
                params->Windowed, type)) ||
            FAILED(m_pD3D8->CheckDeviceMultiSampleType(m_InitDesc.adapter, m_D3DDevType,
                params->AutoDepthStencilFormat, params->Windowed, type)))
            continue;
        params->MultiSampleType = type;
        // The only one a multisampled back buffer can have
        params->SwapEffect = D3DSWAPEFFECT_DISCARD;
        return;
    }
}

// The description has one byte for the refresh rate, which makes 24 of 280 Hz. A rate the adapter has at this size
// stays; else the one above 255 with the same low byte is taken, or the default.
static uint FullRefreshRate(uint rate, const D3DPRESENT_PARAMETERS *params)
{
    if (!rate)
        return 0;
    uint wrapped = 0;
    uint count = m_pD3D8->GetAdapterModeCount(m_InitDesc.adapter);
    for (uint i = 0; i < count; i++) {
        D3DDISPLAYMODE mode;
        if (FAILED(m_pD3D8->EnumAdapterModes(m_InitDesc.adapter, i, &mode)) || mode.Width != params->BackBufferWidth ||
                mode.Height != params->BackBufferHeight || mode.Format != params->BackBufferFormat)
            continue;
        if (mode.RefreshRate == rate)
            return rate;
        if (mode.RefreshRate > 255 && (mode.RefreshRate & 0xff) == rate && mode.RefreshRate > wrapped)
            wrapped = mode.RefreshRate;
    }
    return wrapped;
}

// Before Init creates the device
void PreparePresentParams()
{
    engine_samples = m_D3DPresentParams.MultiSampleType;
    engine_swap_effect = m_D3DPresentParams.SwapEffect;
    if (!game_window)
        return;
    D3DPRESENT_PARAMETERS *params = &m_D3DPresentParams;
    params->BackBufferWidth = m_InitDesc.width;
    params->BackBufferHeight = m_InitDesc.height;
    fullscreen_interval = m_InitDesc.flags & IGRAPH_VSYNC ? D3DPRESENT_INTERVAL_ONE : D3DPRESENT_INTERVAL_IMMEDIATE;
    fullscreen_refresh = m_InitDesc.refresh_rate;
    window_format = fullscreen_format = params->BackBufferFormat;
    if (params->Windowed) {
        params->BackBufferCount = 1;
        if (fullscreen_format == D3DFMT_A8R8G8B8)
            fullscreen_format = D3DFMT_X8R8G8B8;
    } else {
        D3DDISPLAYMODE mode;
        if (SUCCEEDED(m_pD3D8->GetAdapterDisplayMode(m_InitDesc.adapter, &mode)))
            window_format = mode.Format;
        params->FullScreen_RefreshRateInHz = FullRefreshRate(fullscreen_refresh, params);
    }
    ApplyMultisampling(params);
}

static bool SameRect(const RECT *a, const RECT *b)
{
    return !memcmp(a, b, sizeof(RECT));
}

static void ReleaseCursor()
{
    if (!clip_owned)
        return;
    clip_owned = false;
    RECT current;
    // Unless somebody else has taken it over
    if (GetClipCursor(&current) && SameRect(&current, &clip_rect))
        ClipCursor(NULL);
}

// Holds the cursor in the window while it is the active one
static void ConfineCursor()
{
    if (!LS3DGetFusion()->settings.confine_cursor || moving || IsIconic(m_MainHWnd) ||
            GetForegroundWindow() != m_MainHWnd) {
        ReleaseCursor();
        return;
    }
    RECT client, current, desktop;
    if (!GetClientRect(m_MainHWnd, &client) || client.right <= 0 || client.bottom <= 0 || !GetClipCursor(&current)) {
        ReleaseCursor();
        return;
    }
    MapWindowPoints(m_MainHWnd, NULL, (POINT *)&client, 2);
    desktop.left = GetSystemMetrics(SM_XVIRTUALSCREEN);
    desktop.top = GetSystemMetrics(SM_YVIRTUALSCREEN);
    desktop.right = desktop.left + GetSystemMetrics(SM_CXVIRTUALSCREEN);
    desktop.bottom = desktop.top + GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if (!IntersectRect(&client, &client, &desktop)) {
        ReleaseCursor();
        return;
    }
    // Another program's (an overlay's) stays
    if (!SameRect(&current, &desktop) && !SameRect(&current, &client) &&
            !(clip_owned && SameRect(&current, &clip_rect))) {
        clip_owned = false;
        return;
    }
    if (SameRect(&current, &client) || ClipCursor(&client)) {
        clip_rect = client;
        clip_owned = true;
    }
}

// The window's messages before WindowProc sees them; true if the result is the message's
bool GameWindowMessage(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam, LRESULT *result)
{
    if (!game_window || hwnd != m_MainHWnd)
        return false;
    switch (msg) {
    case WM_ENTERSIZEMOVE:
        moving = true;
        ReleaseCursor();
        break;
    case WM_EXITSIZEMOVE:
        moving = false;
        if (window_mode == WINDOW_WINDOWED && !changing)
            resize_requested = true;
        break;
    case WM_SIZE:
        if (window_mode == WINDOW_WINDOWED && !changing && wparam != SIZE_MINIMIZED) {
            if (wparam == SIZE_MAXIMIZED || maximized)
                resize_requested = true;
            maximized = wparam == SIZE_MAXIMIZED;
        }
        break;
    case WM_KILLFOCUS:
        ReleaseCursor();
        break;
    case WM_SYSKEYDOWN:
    case WM_SYSKEYUP:
        if (wparam != VK_RETURN)
            break;
        // lParam's bits 29 and 30: Alt is down, the key was down before
        if (!pGlobalIGraph->IsKeyboardInit() && msg == WM_SYSKEYDOWN && (lparam & 0x20000000) &&
                !(lparam & 0x40000000))
            toggle_requested = true;
        *result = 0;
        return true;
    case WM_ACTIVATE:
        // Reset activates the window while the device isn't ready
        if (changing) {
            *result = DefWindowProcA(hwnd, msg, wparam, lparam);
            return true;
        }
        break;
    }
    return false;
}

// Alt+Enter in the keys DirectInput read: the game has the keyboard exclusively, so the window gets no messages of it.
// The game doesn't see that Enter until it is released.
void ReadWindowKeys(uchar *keys)
{
    static bool enter_down, taken;
    if (!game_window)
        return;
    bool enter = (keys[DIK_RETURN] & 0x80) != 0;
    if (enter && !enter_down && ((keys[DIK_LMENU] | keys[DIK_RMENU]) & 0x80)) {
        toggle_requested = true;
        taken = true;
    }
    if (!enter)
        taken = false;
    enter_down = enter;
    if (taken)
        keys[DIK_RETURN] = 0;
}

static void ApplyWindow(int mode)
{
    RECT rc;
    SetWindowLongA(m_MainHWnd, GWL_EXSTYLE, GetWindowLongA(m_MainHWnd, GWL_EXSTYLE) & ~WS_EX_TOPMOST);
    SetWindowLongA(m_MainHWnd, GWL_STYLE, WindowStyle(mode) | WS_VISIBLE);
    if (mode == WINDOW_WINDOWED && have_window_rect)
        rc = window_rect;
    else
        PlaceWindow(m_MainHWnd, mode, &rc);
    SetWindowPos(m_MainHWnd, HWND_NOTOPMOST, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top,
        SWP_FRAMECHANGED | SWP_NOACTIVATE);
}

// The scenes that filled the picture fill it again
static void ScreenResized(int old_sx, int old_sy)
{
    m_D3DViewPort8.X = 0;
    m_D3DViewPort8.Y = 0;
    m_D3DViewPort8.Width = m_InitDesc.width;
    m_D3DViewPort8.Height = m_InitDesc.height;
    const C_list<I3D_scene *> &scenes = pI3DDriver->GetScenes();
    for (int i = 0; i < scenes.size(); i++) {
        RECT *rc = &scenes[i]->viewport;
        if (!rc->left && !rc->top && rc->right == old_sx && rc->bottom == old_sy)
            scenes[i]->SetViewport(0, 0, m_InitDesc.width, m_InitDesc.height);
    }
    screen_resized = true;
    LS3DGetFusion()->resized = true;
}

static bool ResetPresentation()
{
    if (ResetDevice(true) < 0)
        return false;
    if (m_InitDesc.flags & IGRAPH_RENDER_THREAD)
        RestoreManagedTextures(m_InitDesc.flags);
    return true;
}

// Before each Present: another mode after Alt+Enter, another picture size after the window's changed. If the device
// can't be reset to it, everything goes back.
static void ChangePresentation()
{
    bool toggle = toggle_requested;
    bool resize = resize_requested && window_mode == WINDOW_WINDOWED;
    if ((!toggle && !resize) || changing || moving || IsIconic(m_MainHWnd))
        return;
    toggle_requested = false;
    resize_requested = false;
    if ((toggle && GetForegroundWindow() != m_MainHWnd) || m_pD3DDevice8->TestCooperativeLevel() != D3D_OK)
        return;

    int old_sx = m_InitDesc.width;
    int old_sy = m_InitDesc.height;
    RECT client;
    bool resized = resize && !toggle && GetClientRect(m_MainHWnd, &client) && client.right > 0 && client.bottom > 0 &&
        (client.right != old_sx || client.bottom != old_sy);
    if (!toggle && !resized)
        return;
    D3DPRESENT_PARAMETERS saved = m_D3DPresentParams;
    uint flags = m_InitDesc.flags;
    int old_mode = window_mode;
    LONG style = GetWindowLongA(m_MainHWnd, GWL_STYLE);
    LONG ex_style = GetWindowLongA(m_MainHWnd, GWL_EXSTYLE);
    RECT old_rect;
    GetWindowRect(m_MainHWnd, &old_rect);
    if (old_mode == WINDOW_WINDOWED) {
        window_rect = old_rect;
        have_window_rect = true;
    }
    if (resized) {
        m_InitDesc.width = client.right;
        m_InitDesc.height = client.bottom;
    }

    changing = true;
    if (toggle)
        window_mode = old_mode ? WINDOW_FULLSCREEN : last_window_mode;
    D3DPRESENT_PARAMETERS *params = &m_D3DPresentParams;
    params->BackBufferWidth = m_InitDesc.width;
    params->BackBufferHeight = m_InitDesc.height;
    params->Windowed = window_mode != WINDOW_FULLSCREEN;
    params->hDeviceWindow = m_MainHWnd;
    if (window_mode) {
        m_InitDesc.flags &= ~IGRAPH_FULLSCREEN;
        params->BackBufferFormat = window_format;
        params->FullScreen_RefreshRateInHz = 0;
        params->FullScreen_PresentationInterval = 0;
    } else {
        m_InitDesc.flags |= IGRAPH_FULLSCREEN;
        params->BackBufferFormat = fullscreen_format;
        params->FullScreen_RefreshRateInHz = FullRefreshRate(fullscreen_refresh, params);
        params->FullScreen_PresentationInterval = fullscreen_interval;
    }
    ApplyMultisampling(params);
    if (toggle)
        ApplyWindow(window_mode);
    if (ResetPresentation()) {
        if (old_mode)
            last_window_mode = old_mode;
        if (resized)
            ScreenResized(old_sx, old_sy);
    } else {
        dbgPrintf("IGraph: no device for the new window, going back to the old one");
        m_InitDesc.width = old_sx;
        m_InitDesc.height = old_sy;
        m_InitDesc.flags = flags;
        window_mode = old_mode;
        SetWindowLongA(m_MainHWnd, GWL_STYLE, style);
        SetWindowLongA(m_MainHWnd, GWL_EXSTYLE, ex_style);
        SetWindowPos(m_MainHWnd, ex_style & WS_EX_TOPMOST ? HWND_TOPMOST : HWND_NOTOPMOST, old_rect.left, old_rect.top,
            old_rect.right - old_rect.left, old_rect.bottom - old_rect.top, SWP_FRAMECHANGED | SWP_NOACTIVATE);
        m_D3DPresentParams = saved;
        // Present waits for the device if it is lost now
        ResetPresentation();
    }
    changing = false;
}

void UpdateGameWindow()
{
    if (!game_window)
        return;
    ChangePresentation();
    ConfineCursor();
}

void CloseGameWindow()
{
    ReleaseCursor();
    toggle_requested = false;
    resize_requested = false;
    ResetStageFilters();
}

// ---- Texture filters

// The engine sets its filters once, for the scene and the HUD alike. The textures with mipmaps get the anisotropic
// filter where it asks for a linear one; the HUD, the fonts and the point filtered ones stay.
struct S_stage_filter {
    DWORD min_filter, mip_filter;       // what the engine asked for
    bool mipmaps;
    bool anisotropic;
};
static S_stage_filter stage_filters[2] = {{D3DTEXF_POINT, D3DTEXF_NONE}, {D3DTEXF_POINT, D3DTEXF_NONE}};
static int max_anisotropy = -1;

// The device has forgotten its states
void ResetStageFilters()
{
    max_anisotropy = -1;
    for (int i = 0; i < 2; i++) {
        stage_filters[i].min_filter = D3DTEXF_POINT;
        stage_filters[i].mip_filter = D3DTEXF_NONE;
        stage_filters[i].mipmaps = false;
        stage_filters[i].anisotropic = false;
    }
}

static void UpdateStageFilter(int stage)
{
    if (max_anisotropy < 0) {
        D3DCAPS8 caps;
        max_anisotropy = 0;
        if (SUCCEEDED(m_pD3DDevice8->GetDeviceCaps(&caps)) &&
                (caps.TextureFilterCaps & D3DPTFILTERCAPS_MINFANISOTROPIC)) {
            max_anisotropy = LS3DGetFusion()->settings.anisotropy;
            if (max_anisotropy > (int)caps.MaxAnisotropy)
                max_anisotropy = caps.MaxAnisotropy;
        }
    }
    S_stage_filter &filter = stage_filters[stage];
    bool anisotropic = max_anisotropy > 1 && filter.mipmaps && filter.min_filter == D3DTEXF_LINEAR &&
        filter.mip_filter != D3DTEXF_NONE;
    if (anisotropic == filter.anisotropic)
        return;
    filter.anisotropic = anisotropic;
    if (anisotropic)
        m_pD3DDevice8->SetTextureStageState(stage, D3DTSS_MAXANISOTROPY, max_anisotropy);
    m_pD3DDevice8->SetTextureStageState(stage, D3DTSS_MINFILTER, anisotropic ? D3DTEXF_ANISOTROPIC : filter.min_filter);
}

// The device's SetTexture
HRESULT SetStageTexture(int stage, IDirect3DBaseTexture8 *texture)
{
    HRESULT hr = m_pD3DDevice8->SetTexture(stage, texture);
    if (!stage)
        WaterSetTexture(texture);
    if (texture) {
        stage_filters[stage].mipmaps = texture->GetLevelCount() > 1;
        UpdateStageFilter(stage);
    }
    return hr;
}

// The device's SetTextureStageState for D3DTSS_MINFILTER and D3DTSS_MIPFILTER
void SetStageFilter(int stage, D3DTEXTURESTAGESTATETYPE type, DWORD value)
{
    m_pD3DDevice8->SetTextureStageState(stage, type, value);
    if (type == D3DTSS_MINFILTER) {
        stage_filters[stage].min_filter = value;
        stage_filters[stage].anisotropic = false;
    } else
        stage_filters[stage].mip_filter = value;
    UpdateStageFilter(stage);
}

// ---- The HUD's primitives

static LS3D_TLVERTEX *GetVertices(uint count)
{
    static LS3D_TLVERTEX *vertices;
    static uint capacity;
    if (count > capacity) {
        LS3D_TLVERTEX *v = (LS3D_TLVERTEX *)realloc(vertices, count * sizeof(*v));
        if (!v)
            return NULL;
        vertices = v;
        capacity = count;
    }
    return vertices;
}

// Direct3D's lines are a pixel thick. The HUD's get the thickness of 640x480's, as two triangles each; the crosshair's
// dot, a line of a pixel, becomes a square.
static const void *ThickenLines(D3DPRIMITIVETYPE *type, uint *num_prims, const LS3D_TLVERTEX *verts, float scale)
{
    LS3D_TLVERTEX *triangles = GetVertices(*num_prims * 6);
    if (!triangles)
        return verts;
    LS3D_TLVERTEX *t = triangles;
    for (uint i = 0; i < *num_prims; i++, t += 6) {
        const LS3D_TLVERTEX &a = verts[*type == D3DPT_LINELIST ? i * 2 : i];
        const LS3D_TLVERTEX &b = verts[*type == D3DPT_LINELIST ? i * 2 + 1 : i + 1];
        float dx = b.x - a.x, dy = b.y - a.y;
        float length = (float)sqrt(dx * dx + dy * dy);
        LS3D_TLVERTEX tl = a, tr = b, bl = a, br = b;
        if (length <= 1.5f) {
            float x = (a.x + b.x) * .5f, y = (a.y + b.y) * .5f;
            tl.x = bl.x = x - scale * .5f;
            tr.x = br.x = x + scale * .5f;
            tl.y = tr.y = y - scale * .5f;
            bl.y = br.y = y + scale * .5f;
        } else {
            float x = -dy * scale * .5f / length, y = dx * scale * .5f / length;
            tl.x -= x;
            tl.y -= y;
            tr.x -= x;
            tr.y -= y;
            bl.x += x;
            bl.y += y;
            br.x += x;
            br.y += y;
        }
        t[0] = tl;
        t[1] = tr;
        t[2] = bl;
        t[3] = tr;
        t[4] = br;
        t[5] = bl;
    }
    *type = D3DPT_TRIANGLELIST;
    *num_prims *= 2;
    return triangles;
}

static inline bool AtScreenEdge(float f)
{
    return f > -.5f && f <= 0.0f;
}

// Pictures over the whole screen start at 0, the centre of the first pixels. With multisampling they miss the samples
// left of it and above it, where the scene shows as a bright line: such vertices go to the pixels' edge.
static const void *CoverScreenEdge(D3DPRIMITIVETYPE type, uint num_prims, const LS3D_TLVERTEX *verts)
{
    uint count = type == D3DPT_TRIANGLELIST ? num_prims * 3 : num_prims + 2;
    uint i;
    for (i = 0; i < count; i++) {
        if (AtScreenEdge(verts[i].x) || AtScreenEdge(verts[i].y))
            break;
    }
    if (i == count)
        return verts;
    LS3D_TLVERTEX *covering = GetVertices(count);
    if (!covering)
        return verts;
    memcpy(covering, verts, count * sizeof(*covering));
    for (; i < count; i++) {
        if (AtScreenEdge(covering[i].x))
            covering[i].x = -.5f;
        if (AtScreenEdge(covering[i].y))
            covering[i].y = -.5f;
    }
    return covering;
}

const void *ScaleTransformedVertices(D3DPRIMITIVETYPE *type, uint *num_prims, const void *verts)
{
    if (!game_window)
        return verts;
    if (*type == D3DPT_LINELIST || *type == D3DPT_LINESTRIP) {
        float scale = m_InitDesc.height / 600.0f;
        return scale > 1.0f ? ThickenLines(type, num_prims, (const LS3D_TLVERTEX *)verts, scale) : verts;
    }
    if (*type != D3DPT_POINTLIST && m_D3DPresentParams.MultiSampleType > D3DMULTISAMPLE_NONE)
        return CoverScreenEdge(*type, *num_prims, (const LS3D_TLVERTEX *)verts);
    return verts;
}

// ---- Buffers

// A lost device may refuse to lock a buffer, which the engine doesn't expect. It gets zeros of the buffer's size then,
// which as indices stay inside every mesh.
static uchar *StandInBuffer(uint size)
{
    static uchar *memory;
    static uint capacity;
    if (size > capacity) {
        // The one before may still be in use
        uint new_capacity = size > 0x100000 ? size : 0x100000;
        uchar *m = (uchar *)calloc(new_capacity, 1);
        if (!m)
            return NULL;
        memory = m;
        capacity = new_capacity;
        dbgPrintf("IGraph: buffer not locked, using stand-in memory");
    } else
        memset(memory, 0, size);
    return memory;
}

void LockWholeBuffer(IDirect3DVertexBuffer8 *vb, uchar **data, uint flags)
{
    if (SUCCEEDED(vb->Lock(0, 0, data, flags)) && *data)
        return;
    D3DVERTEXBUFFER_DESC desc;
    *data = StandInBuffer(SUCCEEDED(vb->GetDesc(&desc)) ? desc.Size : 0x100000);
}

void LockWholeBuffer(IDirect3DIndexBuffer8 *ib, uchar **data, uint flags)
{
    if (SUCCEEDED(ib->Lock(0, 0, data, flags)) && *data)
        return;
    D3DINDEXBUFFER_DESC desc;
    *data = StandInBuffer(SUCCEEDED(ib->GetDesc(&desc)) ? desc.Size : 0x100000);
}
