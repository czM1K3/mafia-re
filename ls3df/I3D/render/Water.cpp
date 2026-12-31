// The reflective water (Water.h), Mafia.FusionFix's Water, WaterCommon and WaterD3D8

#include "I3D/I3D.h"
#include "I3D/render/Water.h"
#include "I3D/render/render.h"
#include "I3D/render/water_shaders.h"
#include "IGraph/IGraph.h"
#include "IGraph/Window.h"
#include "fusionfix.h"

#include <windows.h>
#include <ctype.h>
#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <algorithm>
#include <vector>

extern I3D_scene *pCurrentScene;
extern I3D_camera *pCurrentCamera;
extern bool renderCB;

bool renderReflection;
I3D_camera *pReflectionCamera;

// Direct3D 8's fields in a vertex, -1 for one that isn't there; the position is at 0
struct S_water_layout
{
    uint stride;
    int color, uv;
};

// The points p with normal.Dot(p) == distance; the normal points up
struct S_water_level
{
    S_vector normal;
    float distance;

    S_water_level() : normal(0.0f, 1.0f, 0.0f), distance(0.0f) {}
    float Above(const S_vector &p) const { return normal.x * p.x + normal.y * p.y + normal.z * p.z - distance; }
    float Height(float x, float z) const { return (distance - normal.x * x - normal.z * z) / normal.y; }
};

struct S_water_surface
{
    S_water_level level;
    float min_x, max_x, min_z, max_z;
};

// A water mesh seen, with its vertices; some missions move and tilt the water to rock it
struct S_water_mesh
{
    uint buffer;                        // the vertex buffer's number, 0 for one whose contents change
    uint first, count, stride;
    std::vector<S_vector> positions;
    bool flat;                          // the vertices lie on a plane, through the points
    S_vector points[3];
    S_matrix world;
    bool has_surface;
    S_water_surface surface;
};

// What was drawn as water in the last render of a scene through a camera
struct S_water_seen
{
    I3D_scene *scene;
    I3D_camera *camera;
    std::vector<S_water_surface> drawn;
};

struct S_water_shader
{
    S_water_layout layout;
    DWORD handle;
};

#define MAX_WATER_MESHES 64
#define MAX_WATER_SURFACES 64
#define WAVE_NORMAL_SIZE 256
#define NORMALIZER_SIZE 64
#define NUM_WAVES 64

static std::vector<ITexture *> water_textures;
static IDirect3DBaseTexture8 *stage_texture;
static bool stage_water;

static std::vector<S_water_mesh> meshes;
static std::vector<S_water_seen> seen;

static IDirect3DTexture8 *reflection;
static IDirect3DSurface8 *reflection_surface, *reflection_depth;
static uint reflection_width, reflection_height;
static IDirect3DTexture8 *waves;
static IDirect3DCubeTexture8 *normalizer;
static DWORD pixel_shader;
static std::vector<S_water_shader> vertex_shaders;
static int supported = -1;
static bool software_shaders, mixed_processing;

// The reflection of this frame
static bool reflection_ready;
static I3D_scene *reflection_scene;
static I3D_camera *reflection_camera;
static S_matrix reflection_matrix;
static S_water_level reflection_level;
static uint reflection_frame = 0x40000000;
// A copy of the camera, not constructed
static double mirror_data[(sizeof(I3D_camera) + 7) / 8];

static S_vector sun_direction(0.0f, 1.0f, 0.0f), sun_color(0.0f, 0.0f, 0.0f);
static bool sun_known;

// ---- The water's textures

static bool IsWaterName(const char *path)
{
    const char *name = path;
    for (const char *c = path; *c; c++)
        if (*c == '\\' || *c == '/')
            name = c + 1;
    char upper[64];
    int len = 0;
    for (; name[len] && len < sizeof(upper) - 1; len++)
        upper[len] = (char)toupper((uchar)name[len]);
    upper[len] = 0;
    // "waves" and "water" in Czech
    if (strstr(upper, "VLNY") || strstr(upper, "VODA"))
        return true;
    // The sea's animation frames: 00TEST00.BMP, 00TEST01.BMP and so on
    return len == 12 && !strncmp(upper, "00TEST", 6) && isdigit((uchar)upper[6]) && isdigit((uchar)upper[7]) &&
        !strcmp(upper + 8, ".BMP");
}

static bool IsWaterTexture(IDirect3DBaseTexture8 *texture)
{
    if (texture)
        for (int i = water_textures.size(); i--;)
            if (water_textures[i]->GetDirecXTexture() == texture)
                return true;
    return false;
}

void WaterTextureCreated(ITexture *texture, const char *name)
{
    for (int i = water_textures.size(); i--;)
        if (water_textures[i] == texture)
            water_textures.erase(water_textures.begin() + i);
    if (name && IsWaterName(name))
        water_textures.push_back(texture);
    stage_water = IsWaterTexture(stage_texture);
}

void WaterSetTexture(IDirect3DBaseTexture8 *texture)
{
    stage_texture = texture;
    stage_water = water_textures.size() && IsWaterTexture(texture);
}

// ---- What the device has

static bool IsWaterSupported()
{
    if (supported < 0) {
        D3DCAPS8 caps;
        D3DDEVICE_CREATION_PARAMETERS creation;
        memset(&caps, 0, sizeof(caps));
        memset(&creation, 0, sizeof(creation));
        m_pD3DDevice8->GetDeviceCaps(&caps);
        m_pD3DDevice8->GetCreationParameters(&creation);
        software_shaders = (creation.BehaviorFlags & D3DCREATE_SOFTWARE_VERTEXPROCESSING) != 0;
        mixed_processing = (creation.BehaviorFlags & D3DCREATE_MIXED_VERTEXPROCESSING) != 0;
        supported = (software_shaders || mixed_processing || caps.VertexShaderVersion >= D3DVS_VERSION(1, 1)) &&
            caps.PixelShaderVersion >= D3DPS_VERSION(1, 4) && caps.MaxSimultaneousTextures >= 6 &&
            (caps.TextureCaps & D3DPTEXTURECAPS_CUBEMAP);
    }
    return supported > 0;
}

static void ReleaseReflection()
{
    if (reflection_surface)
        reflection_surface->Release();
    if (reflection_depth)
        reflection_depth->Release();
    if (reflection)
        reflection->Release();
    reflection_surface = NULL;
    reflection_depth = NULL;
    reflection = NULL;
}

void ReleaseWater(bool all)
{
    reflection_ready = false;
    meshes.clear();
    seen.clear();
    ReleaseReflection();
    if (!all)
        return;
    if (m_pD3DDevice8) {
        if (pixel_shader)
            m_pD3DDevice8->DeletePixelShader(pixel_shader);
        for (int i = vertex_shaders.size(); i--;)
            m_pD3DDevice8->DeleteVertexShader(vertex_shaders[i].handle);
    }
    pixel_shader = 0;
    vertex_shaders.clear();
    if (waves)
        waves->Release();
    if (normalizer)
        normalizer->Release();
    waves = NULL;
    normalizer = NULL;
    supported = -1;
}

static bool CreateReflection(uint width, uint height)
{
    if (reflection) {
        if (reflection_width == width && reflection_height == height)
            return true;
        ReleaseReflection();
    }
    reflection_width = width;
    reflection_height = height;
    D3DFORMAT format = D3DFMT_D24S8;
    IDirect3DSurface8 *depth = NULL;
    if (SUCCEEDED(m_pD3DDevice8->GetDepthStencilSurface(&depth)) && depth) {
        D3DSURFACE_DESC desc;
        depth->GetDesc(&desc);
        format = desc.Format;
        depth->Release();
    }
    if (FAILED(m_pD3DDevice8->CreateTexture(width, height, 1, D3DUSAGE_RENDERTARGET, D3DFMT_X8R8G8B8, D3DPOOL_DEFAULT,
            &reflection))) {
        reflection = NULL;
        return false;
    }
    if (FAILED(reflection->GetSurfaceLevel(0, &reflection_surface)) ||
            FAILED(m_pD3DDevice8->CreateDepthStencilSurface(width, height, format, D3DMULTISAMPLE_NONE,
                &reflection_depth))) {
        ReleaseReflection();
        return false;
    }
    return true;
}

static uint EncodeNormal(float value)
{
    int i = (int)floor(value * 127.5f + 128.0f);
    return i < 0 ? 0 : i > 255 ? 255 : i;
}

static float Random()
{
    static uint seed = 1931;
    seed = seed * 214013 + 2531011;
    return ((seed >> 16) & 0x7fff) / 32767.0f;
}

// Tileable normals of the waves: a sum of waves whose frequencies fit the tile, so each mip level has those it can
// show instead of an average. A texel holds the normal's (x, z, up).
static bool CreateWaves()
{
    static struct S_wave {
        int kx, kz;
        float amplitude, phase;
    } list[NUM_WAVES];
    static float cos_u[NUM_WAVES][WAVE_NORMAL_SIZE], sin_u[NUM_WAVES][WAVE_NORMAL_SIZE];
    static float cos_v[NUM_WAVES][WAVE_NORMAL_SIZE], sin_v[NUM_WAVES][WAVE_NORMAL_SIZE];
    if (waves)
        return true;
    int i, n = 0;
    while (n < NUM_WAVES) {
        float angle = .35f + (Random() - .5f) * 2.4f;
        float frequency = 2.0f + (float)pow(Random(), 1.6f) * 58.0f;
        int kx = (int)floor(cos(angle) * frequency + .5f), kz = (int)floor(sin(angle) * frequency + .5f);
        if (!kx && !kz)
            continue;
        list[n].kx = kx;
        list[n].kz = kz;
        list[n].amplitude = (.6f + .4f * Random()) / (float)pow(sqrt((float)(kx * kx + kz * kz)), 1.25f);
        list[n].phase = Random() * 2.0f * PI;
        n++;
    }
    IDirect3DTexture8 *texture;
    if (FAILED(m_pD3DDevice8->CreateTexture(WAVE_NORMAL_SIZE, WAVE_NORMAL_SIZE, 0, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED,
            &texture)))
        return false;
    for (uint level = 0; level < texture->GetLevelCount(); level++) {
        int size = WAVE_NORMAL_SIZE >> level;
        if (!size)
            size = 1;
        float nyquist = size * .5f;
        float keep[NUM_WAVES];
        for (i = 0; i < NUM_WAVES; i++) {
            int reach = abs(list[i].kx) > abs(list[i].kz) ? abs(list[i].kx) : abs(list[i].kz);
            keep[i] = (nyquist - reach) / (nyquist * .25f + 1.0f);
            keep[i] = keep[i] < 0.0f ? 0.0f : keep[i] > 1.0f ? 1.0f : keep[i];
            // cos(u + v) from the cosines and the sines of both
            for (int j = 0; j < size; j++) {
                float t = 2.0f * PI * (j + .5f) / size;
                cos_u[i][j] = (float)cos(t * list[i].kx + list[i].phase);
                sin_u[i][j] = (float)sin(t * list[i].kx + list[i].phase);
                cos_v[i][j] = (float)cos(t * list[i].kz);
                sin_v[i][j] = (float)sin(t * list[i].kz);
            }
        }
        D3DLOCKED_RECT locked;
        if (FAILED(texture->LockRect(level, &locked, NULL, 0))) {
            texture->Release();
            return false;
        }
        for (int y = 0; y < size; y++) {
            DWORD *row = (DWORD *)((uchar *)locked.pBits + y * locked.Pitch);
            for (int x = 0; x < size; x++) {
                float dx = 0.0f, dz = 0.0f;
                for (i = 0; i < NUM_WAVES; i++) {
                    if (keep[i] <= 0.0f)
                        continue;
                    float slope = list[i].amplitude * keep[i] * (cos_u[i][x] * cos_v[i][y] - sin_u[i][x] * sin_v[i][y]);
                    dx += slope * list[i].kx;
                    dz += slope * list[i].kz;
                }
                S_vector normal(-dx * .11f, 1.0f, -dz * .11f);
                normal.Normalize();
                row[x] = 0xff000000 | EncodeNormal(normal.x) << 16 | EncodeNormal(normal.z) << 8 | EncodeNormal(normal.y);
            }
        }
        texture->UnlockRect(level);
    }
    waves = texture;
    return true;
}

// A cube map whose texels are their own direction: it normalizes vectors in the pixel shader
static bool CreateNormalizer()
{
    if (normalizer)
        return true;
    IDirect3DCubeTexture8 *texture;
    if (FAILED(m_pD3DDevice8->CreateCubeTexture(NORMALIZER_SIZE, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &texture)))
        return false;
    for (int face = 0; face < 6; face++) {
        D3DLOCKED_RECT locked;
        if (FAILED(texture->LockRect((D3DCUBEMAP_FACES)face, 0, &locked, NULL, 0))) {
            texture->Release();
            return false;
        }
        for (int y = 0; y < NORMALIZER_SIZE; y++) {
            DWORD *row = (DWORD *)((uchar *)locked.pBits + y * locked.Pitch);
            for (int x = 0; x < NORMALIZER_SIZE; x++) {
                float s = (x + .5f) / NORMALIZER_SIZE * 2.0f - 1.0f, t = (y + .5f) / NORMALIZER_SIZE * 2.0f - 1.0f;
                S_vector v;
                switch (face) {
                case D3DCUBEMAP_FACE_POSITIVE_X: v = S_vector(1.0f, -t, -s); break;
                case D3DCUBEMAP_FACE_NEGATIVE_X: v = S_vector(-1.0f, -t, s); break;
                case D3DCUBEMAP_FACE_POSITIVE_Y: v = S_vector(s, 1.0f, t); break;
                case D3DCUBEMAP_FACE_NEGATIVE_Y: v = S_vector(s, -1.0f, -t); break;
                case D3DCUBEMAP_FACE_POSITIVE_Z: v = S_vector(s, -t, 1.0f); break;
                default: v = S_vector(-s, -t, -1.0f); break;
                }
                v.Normalize();
                row[x] = 0xff000000 | EncodeNormal(v.x) << 16 | EncodeNormal(v.y) << 8 | EncodeNormal(v.z);
            }
        }
        texture->UnlockRect((D3DCUBEMAP_FACES)face, 0);
    }
    normalizer = texture;
    return true;
}

static DWORD GetVertexShader(const S_water_layout &layout)
{
    for (int i = vertex_shaders.size(); i--;)
        if (!memcmp(&vertex_shaders[i].layout, &layout, sizeof(layout)))
            return vertex_shaders[i].handle;
    // The color and the texture coordinates in their order, with what lies between them skipped
    struct S_element {
        int offset, reg, type, size;
    } elements[3] = {{0, 0, D3DVSDT_FLOAT3, 12}, {layout.color, 1, D3DVSDT_D3DCOLOR, 4},
        {layout.uv, 2, D3DVSDT_FLOAT2, 8}};
    if (layout.color > layout.uv) {
        S_element color = elements[1];
        elements[1] = elements[2];
        elements[2] = color;
    }
    DWORD decl[64];
    int n = 0, offset = 0;
    decl[n++] = D3DVSD_STREAM(0);
    for (int e = 0; e <= 3; e++) {
        int next = e < 3 ? elements[e].offset : (int)layout.stride;
        if (next < offset)
            return 0;
        for (int skip = (next - offset) / 4; skip > 0 && n < 60; skip -= 15)
            decl[n++] = D3DVSD_SKIP(skip < 15 ? skip : 15);
        if (e < 3) {
            decl[n++] = D3DVSD_REG(elements[e].reg, elements[e].type);
            offset = next + elements[e].size;
        }
    }
    decl[n++] = D3DVSD_END();
    S_water_shader shader;
    shader.layout = layout;
    shader.handle = 0;
    if (FAILED(m_pD3DDevice8->CreateVertexShader(decl, water_vs, &shader.handle,
            software_shaders ? D3DUSAGE_SOFTWAREPROCESSING : 0)))
        shader.handle = 0;
    vertex_shaders.push_back(shader);
    return shader.handle;
}

// ---- The water's surfaces

// The vertices of the current draw: their layout and their buffer's number
static bool GetLayout(S_water_layout &layout, uint &buffer)
{
    // {3bd7a2c6-5a7e-4a39-9d0c-6d2f1e8b7a41}: the number belongs to the buffer even when another reuses its address
    static const GUID mesh_id = {0x3bd7a2c6, 0x5a7e, 0x4a39, {0x9d, 0x0c, 0x6d, 0x2f, 0x1e, 0x8b, 0x7a, 0x41}};
    static uint next_id;
    IDirect3DVertexBuffer8 *vb = NULL;
    buffer = 0;
    layout.color = -1;
    layout.uv = -1;
    if (FAILED(m_pD3DDevice8->GetStreamSource(0, &vb, &layout.stride)) || !vb)
        return false;
    D3DVERTEXBUFFER_DESC desc;
    if (SUCCEEDED(vb->GetDesc(&desc)) && !(desc.Usage & D3DUSAGE_DYNAMIC)) {
        DWORD size = sizeof(buffer);
        if (FAILED(vb->GetPrivateData(mesh_id, &buffer, &size))) {
            buffer = ++next_id;
            if (FAILED(vb->SetPrivateData(mesh_id, &buffer, sizeof(buffer), 0)))
                buffer = 0;
        }
    }
    vb->Release();
    if (m_CurrVertexFormat == VF_LVERTEX || m_CurrVertexFormat == VF_LVERTEX2) {
        layout.color = 12;
        layout.uv = 16;
        return true;
    }
    DWORD shader = 0;
    m_pD3DDevice8->GetVertexShader(&shader);
    // A shader's handle has the low bit set, which no vertex format has
    if ((shader & 0x80000001) || (shader & D3DFVF_POSITION_MASK) != D3DFVF_XYZ)
        return false;
    int offset = 12;
    if (shader & D3DFVF_NORMAL)
        offset += 12;
    if (shader & D3DFVF_PSIZE)
        offset += 4;
    if (shader & D3DFVF_DIFFUSE) {
        layout.color = offset;
        offset += 4;
    }
    if (shader & D3DFVF_SPECULAR)
        offset += 4;
    if (((shader & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT) && ((shader >> 16) & 3) == D3DFVF_TEXTUREFORMAT2)
        layout.uv = offset;
    return layout.color >= 0 && layout.uv >= 0;
}

// The positions of the vertices: all up to 4096, evenly spread ones of more
static bool GetPositions(uint first, uint count, uint stride, std::vector<S_vector> &positions)
{
    IDirect3DVertexBuffer8 *vb = NULL;
    uint size;
    if (FAILED(m_pD3DDevice8->GetStreamSource(0, &vb, &size)) || !vb)
        return false;
    uchar *data = NULL;
    bool ok = false;
    if (stride >= sizeof(S_vector) && count &&
            SUCCEEDED(vb->Lock(first * stride, count * stride, &data, D3DLOCK_READONLY)) && data) {
        uint step = count / 4096;
        if (!step)
            step = 1;
        positions.clear();
        ok = true;
        for (uint i = 0; i < count; i += step) {
            const S_vector &p = *(const S_vector *)(data + i * stride);
            if (!_finite(p.x) || !_finite(p.y) || !_finite(p.z)) {
                ok = false;
                break;
            }
            positions.push_back(p);
        }
        vb->Unlock();
    }
    vb->Release();
    return ok;
}

// Three points of the plane the vertices lie on, if they do within 0.25 m: the plane through their center, across the
// direction they vary least in
static bool FindPlane(S_water_mesh &mesh)
{
    int count = mesh.positions.size();
    if (count < 3)
        return false;
    double center[3] = {0, 0, 0}, m[3][3], axes[3][3];
    memset(m, 0, sizeof(m));
    memset(axes, 0, sizeof(axes));
    int i, j, k;
    for (i = 0; i < 3; i++)
        axes[i][i] = 1.0;
    for (i = 0; i < count; i++)
        for (j = 0; j < 3; j++)
            center[j] += (&mesh.positions[i].x)[j] / (double)count;
    for (i = 0; i < count; i++) {
        const float *p = &mesh.positions[i].x;
        for (j = 0; j < 3; j++)
            for (k = 0; k < 3; k++)
                m[j][k] += (p[j] - center[j]) * (p[k] - center[k]) / count;
    }
    // The axes of the symmetric matrix, by Jacobi's rotations
    static const int pairs[3][2] = {{0, 1}, {0, 2}, {1, 2}};
    for (int sweep = 0; sweep < 24; sweep++) {
        for (i = 0; i < 3; i++) {
            int p = pairs[i][0], q = pairs[i][1];
            if (fabs(m[p][q]) < 1e-12)
                continue;
            double angle = .5 * atan2(2.0 * m[p][q], m[q][q] - m[p][p]);
            double c = cos(angle), s = sin(angle);
            for (k = 0; k < 3; k++) {
                double a = m[k][p], b = m[k][q];
                m[k][p] = c * a - s * b;
                m[k][q] = s * a + c * b;
            }
            for (k = 0; k < 3; k++) {
                double a = m[p][k], b = m[q][k];
                m[p][k] = c * a - s * b;
                m[q][k] = s * a + c * b;
            }
            for (k = 0; k < 3; k++) {
                double a = axes[k][p], b = axes[k][q];
                axes[k][p] = c * a - s * b;
                axes[k][q] = s * a + c * b;
            }
        }
    }
    int order[3] = {0, 1, 2};
    for (i = 0; i < 2; i++)
        for (j = i + 1; j < 3; j++)
            if (m[order[j]][order[j]] > m[order[i]][order[i]])
                std::swap(order[i], order[j]);
    // A strip too narrow doesn't tell how it is tilted across
    if (m[order[1]][order[1]] < 1.0 || m[order[2]][order[2]] > .25 * .25)
        return false;
    for (i = 0; i < 3; i++)
        for (k = 0; k < 3; k++)
            (&mesh.points[i].x)[k] = (float)(center[k] + (i ? axes[k][order[i - 1]] * 100.0 : 0.0));
    return true;
}

static S_vector TransformPoint(const S_vector &p, const D3DMATRIX &m)
{
    return S_vector(p.x * m.m[0][0] + p.y * m.m[1][0] + p.z * m.m[2][0] + m.m[3][0],
        p.x * m.m[0][1] + p.y * m.m[1][1] + p.z * m.m[2][1] + m.m[3][1],
        p.x * m.m[0][2] + p.y * m.m[1][2] + p.z * m.m[2][2] + m.m[3][2]);
}

// The mesh's surface in the world: the plane its vertices lie on, tilted by up to 15 degrees, else a level one at their
// median height if they are close to it. It is at least 8 m across: a glass or a bucket keeps the game's look.
static bool FindSurface(S_water_mesh &mesh)
{
    int count = mesh.positions.size();
    if (!count)
        return false;
    std::vector<float> heights(count);
    S_water_surface &surface = mesh.surface;
    surface.min_x = surface.min_z = FLT_MAX;
    surface.max_x = surface.max_z = -FLT_MAX;
    int i;
    for (i = 0; i < count; i++) {
        S_vector p = TransformPoint(mesh.positions[i], mesh.world);
        heights[i] = p.y;
        if (p.x < surface.min_x)
            surface.min_x = p.x;
        if (p.x > surface.max_x)
            surface.max_x = p.x;
        if (p.z < surface.min_z)
            surface.min_z = p.z;
        if (p.z > surface.max_z)
            surface.max_z = p.z;
    }
    float extent = surface.max_x - surface.min_x;
    if (surface.max_z - surface.min_z > extent)
        extent = surface.max_z - surface.min_z;
    if (extent < 8.0f)
        return false;
    if (mesh.flat) {
        S_vector p0 = TransformPoint(mesh.points[0], mesh.world);
        S_vector u = TransformPoint(mesh.points[1], mesh.world) - p0, v = TransformPoint(mesh.points[2], mesh.world) - p0;
        S_vector n(u.y * v.z - u.z * v.y, u.z * v.x - u.x * v.z, u.x * v.y - u.y * v.x);
        float length = (float)sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
        if (n.y < 0.0f)
            length = -length;
        if (length != 0.0f && n.y / length > .966f) {
            surface.level.normal = S_vector(n.x / length, n.y / length, n.z / length);
            surface.level.distance = 0.0f;
            surface.level.distance = surface.level.Above(p0);
            return true;
        }
    }
    std::sort(heights.begin(), heights.end());
    surface.level.normal = S_vector(0.0f, 1.0f, 0.0f);
    surface.level.distance = heights[count / 2];
    float spread = heights[count * 9 / 10] - heights[count / 10];
    return spread < 4.0f || spread < extent * .01f;
}

static bool GetSurface(uint num_verts, const S_matrix &world, uint buffer, uint stride, S_water_surface &surface)
{
    IDirect3DIndexBuffer8 *ib = NULL;
    uint first = 0;
    if (FAILED(m_pD3DDevice8->GetIndices(&ib, &first)))
        return false;
    if (ib)
        ib->Release();
    static S_water_mesh changing;
    S_water_mesh *mesh = NULL;
    for (int i = 0; i < meshes.size() && buffer; i++)
        if (meshes[i].buffer == buffer && meshes[i].first == first && meshes[i].count == num_verts &&
                meshes[i].stride == stride) {
            mesh = &meshes[i];
            break;
        }
    if (!mesh) {
        if (!GetPositions(first, num_verts, stride, changing.positions))
            return false;
        changing.buffer = buffer;
        changing.first = first;
        changing.count = num_verts;
        changing.stride = stride;
        changing.flat = FindPlane(changing);
        mesh = &changing;
        if (buffer) {
            if (meshes.size() >= MAX_WATER_MESHES)
                meshes.erase(meshes.begin());
            meshes.push_back(changing);
            mesh = &meshes.back();
        }
    } else if (!memcmp(&mesh->world, &world, sizeof(world))) {
        surface = mesh->surface;
        return mesh->has_surface;
    }
    mesh->world = world;
    mesh->has_surface = FindSurface(*mesh);
    surface = mesh->surface;
    return mesh->has_surface;
}

// ---- The draw

// Shader constants: row i is the matrix's column i
static void SetMatrix(int reg, const D3DMATRIX &m, int count)
{
    float rows[4][4];
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++)
            rows[i][j] = m.m[j][i];
    m_pD3DDevice8->SetVertexShaderConstant(reg, rows, count);
}

static void Multiply(const D3DMATRIX &a, const D3DMATRIX &b, D3DMATRIX &out)
{
    D3DMATRIX r;
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++)
            r.m[i][j] = a.m[i][0] * b.m[0][j] + a.m[i][1] * b.m[1][j] + a.m[i][2] * b.m[2][j] + a.m[i][3] * b.m[3][j];
    out = r;
}

// The first directional light that is on
static void FindSun()
{
    for (int i = 0; i < 8; i++) {
        BOOL enabled = FALSE;
        D3DLIGHT8 light;
        if (FAILED(m_pD3DDevice8->GetLightEnable(i, &enabled)) || !enabled || FAILED(m_pD3DDevice8->GetLight(i, &light)) ||
                light.Type != D3DLIGHT_DIRECTIONAL)
            continue;
        const D3DVECTOR &d = light.Direction;
        float length = (float)sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
        if (length < .0001f)
            continue;
        sun_direction = S_vector(-d.x / length, -d.y / length, -d.z / length);
        sun_color = S_vector(light.Diffuse.r, light.Diffuse.g, light.Diffuse.b);
        sun_known = true;
        return;
    }
}

static double GetSeconds()
{
    static LARGE_INTEGER frequency, start;
    LARGE_INTEGER now;
    if (!frequency.QuadPart) {
        QueryPerformanceFrequency(&frequency);
        QueryPerformanceCounter(&start);
    }
    QueryPerformanceCounter(&now);
    return (double)(now.QuadPart - start.QuadPart) / (double)frequency.QuadPart;
}

static float GetFloatState(D3DRENDERSTATETYPE state)
{
    DWORD value = 0;
    m_pD3DDevice8->GetRenderState(state, &value);
    return *(float *)&value;
}

static void SetConstants(const S_matrix &world)
{
    D3DMATRIX view, projection, m;
    m_pD3DDevice8->GetTransform(D3DTS_VIEW, &view);
    m_pD3DDevice8->GetTransform(D3DTS_PROJECTION, &projection);
    // c0-c3 to clip space
    Multiply(world, view, m);
    Multiply(m, projection, m);
    SetMatrix(0, m, 4);

    // The waves are laid out and lit as if the water was level: the smallest rotation that levels it, round the point of
    // the water below the camera
    S_vector camera = pCurrentCamera->GetWorldPos();
    const S_vector &n = reflection_level.normal;
    float k = 1.0f / (1.0f + n.y);
    D3DMATRIX level;
    memset(&level, 0, sizeof(level));
    level.m[0][0] = 1.0f - n.x * n.x * k;
    level.m[0][1] = n.x;
    level.m[0][2] = -n.x * n.z * k;
    level.m[1][0] = -n.x;
    level.m[1][1] = n.y;
    level.m[1][2] = -n.z;
    level.m[2][0] = -n.x * n.z * k;
    level.m[2][1] = n.z;
    level.m[2][2] = 1.0f - n.z * n.z * k;
    level.m[3][3] = 1.0f;
    S_vector sun = TransformPoint(sun_direction, level);
    S_vector below(camera.x, reflection_level.Height(camera.x, camera.z), camera.z);
    S_vector moved = TransformPoint(below, level);
    level.m[3][0] = below.x - moved.x;
    level.m[3][1] = below.y - moved.y;
    level.m[3][2] = below.z - moved.z;
    // c4-c6 to the leveled world, c7 the camera in it
    Multiply(world, level, m);
    SetMatrix(4, m, 3);
    S_vector eye = TransformPoint(camera, level);
    float camera_const[4] = {eye.x, eye.y, eye.z, 1.0f};
    m_pD3DDevice8->SetVertexShaderConstant(7, camera_const, 1);

    // c8-c11 to the reflection's texture as (u w, v w, w, w), scaled down to stay in pixel shader 1.4's range. A pixel
    // farther from the waterline, where the mirrored walls and shores end
    const float scale = .01f;
    float half_x = .5f / reflection_width, half_y = .5f / reflection_height;
    D3DMATRIX texture;
    memset(&texture, 0, sizeof(texture));
    texture.m[0][0] = .5f * scale;
    texture.m[1][1] = -.5f * scale;
    texture.m[3][0] = (.5f + half_x) * scale;
    texture.m[3][1] = (.5f - half_y * 2.0f) * scale;
    texture.m[3][2] = scale;
    texture.m[3][3] = scale;
    Multiply(world, reflection_matrix, m);
    Multiply(m, texture, m);
    SetMatrix(8, m, 4);

    // c12-c15 two layers of waves, tiles of 15 and 6.5 m that drift with the wind
    static const struct {
        float size, angle, speed_u, speed_v;
    } layers[2] = {{15.0f, .35f, .011f, .004f}, {6.5f, 1.25f, -.009f, .016f}};
    double time = GetSeconds();
    float wave_const[4][4];
    for (int i = 0; i < 2; i++) {
        float c = (float)cos(layers[i].angle) / layers[i].size, s = (float)sin(layers[i].angle) / layers[i].size;
        float *u = wave_const[i * 2], *v = wave_const[i * 2 + 1];
        u[0] = c;
        u[1] = -s;
        u[2] = (float)fmod(time * layers[i].speed_u, 1.0);
        u[3] = 0.0f;
        v[0] = s;
        v[1] = c;
        v[2] = (float)fmod(time * layers[i].speed_v, 1.0);
        v[3] = 0.0f;
    }
    m_pD3DDevice8->SetVertexShaderConstant(12, wave_const, 4);
    float numbers[4] = {0.0f, 1.0f, .01f, 2.0f};
    m_pD3DDevice8->SetVertexShaderConstant(16, numbers, 1);
    float start = GetFloatState(D3DRS_FOGSTART), end = GetFloatState(D3DRS_FOGEND);
    float fog[4] = {end, end > start ? 1.0f / (end - start) : 0.0f, 0.0f, 0.0f};
    m_pD3DDevice8->SetVertexShaderConstant(17, fog, 1);
    float shine = sun_known && sun_direction.y > 0.0f ? .6f : 0.0f;
    float sun_const[4] = {sun.x, sun.y, sun.z, shine};
    m_pD3DDevice8->SetVertexShaderConstant(18, sun_const, 1);

    // The pixel shader's: the waves' distortion of the reflection, the game's water's color (a quarter of what the
    // engine's texture stage makes of it: the shader takes it four times), the fresnel's scale, the sun, the fresnel's
    // bias
    DWORD op = D3DTOP_MODULATE;
    m_pD3DDevice8->GetTextureStageState(0, D3DTSS_COLOROP, &op);
    float tint = op == D3DTOP_MODULATE4X ? 1.0f : op == D3DTOP_MODULATE2X ? .5f : .25f;
    float ps[5][4] = {
        {.012f, .012f, 0.0f, 0.0f},
        {.95f * tint, .97f * tint, tint, .6f},
        {.6f, .6f, .6f, 0.0f},
        {sun_color.x * shine, sun_color.y * shine, sun_color.z * shine, 0.0f},
        {.03f, .03f, .03f, 0.0f},
    };
    m_pD3DDevice8->SetPixelShaderConstant(0, ps, 5);
}

static bool DrawWater(const S_water_layout &layout, const S_matrix &world, uint num_verts, uint first_index,
    uint num_faces)
{
    if (!reflection || !CreateWaves() || !CreateNormalizer())
        return false;
    if (!pixel_shader && FAILED(m_pD3DDevice8->CreatePixelShader(water_ps, &pixel_shader)))
        pixel_shader = 0;
    DWORD vertex_shader = GetVertexShader(layout);
    if (!pixel_shader || !vertex_shader)
        return false;
    FindSun();
    SetConstants(world);

    static const D3DTEXTURESTAGESTATETYPE states[] = {D3DTSS_ADDRESSU, D3DTSS_ADDRESSV, D3DTSS_MAGFILTER,
        D3DTSS_MINFILTER, D3DTSS_MIPFILTER, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTSS_TEXCOORDINDEX};
    const int num_states = sizeof(states) / sizeof(states[0]);
    DWORD saved[6][num_states];
    IDirect3DBaseTexture8 *textures[6];
    int stage, i;
    for (stage = 0; stage < 6; stage++) {
        textures[stage] = NULL;
        m_pD3DDevice8->GetTexture(stage, &textures[stage]);
        for (i = 0; i < num_states; i++)
            m_pD3DDevice8->GetTextureStageState(stage, states[i], &saved[stage][i]);
    }
    DWORD saved_vs = 0, saved_ps = 0, saved_software = FALSE;
    m_pD3DDevice8->GetVertexShader(&saved_vs);
    m_pD3DDevice8->GetPixelShader(&saved_ps);
    if (mixed_processing) {
        m_pD3DDevice8->GetRenderState(D3DRS_SOFTWAREVERTEXPROCESSING, &saved_software);
        m_pD3DDevice8->SetRenderState(D3DRS_SOFTWAREVERTEXPROCESSING, FALSE);
    }

    m_pD3DDevice8->SetTexture(3, textures[0]);
    m_pD3DDevice8->SetTexture(0, reflection);
    m_pD3DDevice8->SetTexture(1, waves);
    m_pD3DDevice8->SetTexture(2, waves);
    m_pD3DDevice8->SetTexture(4, normalizer);
    m_pD3DDevice8->SetTexture(5, normalizer);
    for (stage = 0; stage < 6; stage++) {
        DWORD u = D3DTADDRESS_CLAMP, v = D3DTADDRESS_CLAMP;
        if (stage == 1 || stage == 2)
            u = v = D3DTADDRESS_WRAP;
        else if (stage == 3) {
            u = saved[0][0];
            v = saved[0][1];
        }
        m_pD3DDevice8->SetTextureStageState(stage, D3DTSS_ADDRESSU, u);
        m_pD3DDevice8->SetTextureStageState(stage, D3DTSS_ADDRESSV, v);
        m_pD3DDevice8->SetTextureStageState(stage, D3DTSS_MAGFILTER, D3DTEXF_LINEAR);
        m_pD3DDevice8->SetTextureStageState(stage, D3DTSS_MINFILTER, D3DTEXF_LINEAR);
        m_pD3DDevice8->SetTextureStageState(stage, D3DTSS_MIPFILTER,
            stage == 0 || stage > 3 ? D3DTEXF_NONE : D3DTEXF_LINEAR);
        m_pD3DDevice8->SetTextureStageState(stage, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
        m_pD3DDevice8->SetTextureStageState(stage, D3DTSS_TEXCOORDINDEX, stage);
    }
    m_pD3DDevice8->SetVertexShader(vertex_shader);
    m_pD3DDevice8->SetPixelShader(pixel_shader);
    HRESULT hr = m_pD3DDevice8->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, num_verts, first_index, num_faces);

    m_pD3DDevice8->SetVertexShader(saved_vs);
    m_pD3DDevice8->SetPixelShader(saved_ps);
    if (mixed_processing)
        m_pD3DDevice8->SetRenderState(D3DRS_SOFTWAREVERTEXPROCESSING, saved_software);
    for (stage = 0; stage < 6; stage++) {
        m_pD3DDevice8->SetTexture(stage, textures[stage]);
        if (textures[stage])
            textures[stage]->Release();
        for (i = 0; i < num_states; i++)
            m_pD3DDevice8->SetTextureStageState(stage, states[i], saved[stage][i]);
    }
    return SUCCEEDED(hr);
}

static float Clamp(float value, float low, float high)
{
    return value < low ? low : value > high ? high : value;
}

// The water is drawn with the reflection, and not at all while the reflection is rendered
static bool TryDrawWater(uint num_verts, uint first_index, uint num_faces)
{
    if (renderReflection)
        return true;
    S_water_layout layout;
    uint buffer;
    if (!pCurrentScene || !GetLayout(layout, buffer))
        return false;
    S_matrix world;
    m_pD3DDevice8->GetTransform(D3DTS_WORLD, &world);
    S_water_surface surface;
    if (!GetSurface(num_verts, world, buffer, layout.stride, surface))
        return false;
    int i = seen.size();
    while (i-- && (seen[i].scene != pCurrentScene || seen[i].camera != pCurrentCamera));
    if (i < 0) {
        S_water_seen s;
        s.scene = pCurrentScene;
        s.camera = pCurrentCamera;
        // The scenes come and go
        if (seen.size() >= 16)
            seen.erase(seen.begin());
        seen.push_back(s);
        i = seen.size() - 1;
    }
    if (seen[i].drawn.size() < MAX_WATER_SURFACES)
        seen[i].drawn.push_back(surface);
    if (!reflection_ready || pCurrentScene != reflection_scene || pCurrentCamera != reflection_camera)
        return false;
    // Only the water the reflection is for: its nearest point lies on the plane
    S_vector pos = pCurrentCamera->GetWorldPos();
    S_vector nearest(Clamp(pos.x, surface.min_x, surface.max_x), 0.0f, Clamp(pos.z, surface.min_z, surface.max_z));
    nearest.y = surface.level.Height(nearest.x, nearest.z);
    if (fabs(reflection_level.Above(nearest)) > 1.5f)
        return false;
    return DrawWater(layout, world, num_verts, first_index, num_faces);
}

HRESULT DrawVisualTriangles(uint num_verts, uint first_index, uint num_faces)
{
    if (stage_water && LS3DGetFusion()->settings.water && TryDrawWater(num_verts, first_index, num_faces))
        return D3D_OK;
    return m_pD3DDevice8->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, num_verts, first_index, num_faces);
}

// ---- The reflection

// Of the surfaces drawn in the last render of the scene the one closest to the camera, the larger one of equally close
static bool FindLevel(I3D_scene *scene, I3D_camera *camera, const S_vector &pos, S_water_level &level)
{
    int i = seen.size();
    while (i-- && (seen[i].scene != scene || seen[i].camera != camera));
    if (i < 0 || !seen[i].drawn.size())
        return false;
    float best = FLT_MAX, best_area = 0.0f;
    for (int j = 0; j < seen[i].drawn.size(); j++) {
        const S_water_surface &s = seen[i].drawn[j];
        float dx = pos.x - Clamp(pos.x, s.min_x, s.max_x), dz = pos.z - Clamp(pos.z, s.min_z, s.max_z);
        float distance = (float)sqrt(dx * dx + dz * dz);
        float area = (s.max_x - s.min_x) * (s.max_z - s.min_z);
        if (distance < best - .5f || distance < best + .5f && area > best_area) {
            level = s.level;
            best = distance;
            best_area = area;
        }
    }
    seen[i].drawn.clear();
    return true;
}

static float Sign(float value)
{
    return value > 0.0f ? 1.0f : value < 0.0f ? -1.0f : 0.0f;
}

// Moves a projection's near plane onto a plane in view space: nothing below the water is drawn
static void MoveNearPlane(S_matrix &proj, const float plane[4])
{
    float dot = plane[0] * Sign(plane[0]) / proj.m[0][0] + plane[1] * Sign(plane[1]) / proj.m[1][1] + plane[2] +
        plane[3] * (1.0f - proj.m[2][2]) / proj.m[3][2];
    if (fabs(dot) < 1e-6f)
        return;
    for (int i = 0; i < 4; i++)
        proj.m[i][2] = plane[i] / dot;
}

static uint ColorByte(float value)
{
    return (uint)(Clamp(value, 0.0f, 1.0f) * 255.0f);
}

void RenderWaterReflection(I3D_scene *scene)
{
    reflection_ready = false;
    int quality = LS3DGetFusion()->settings.water;
    I3D_camera *camera = scene->current_camera;
    if (!quality || !camera || camera->orthogonal)
        return;
    S_vector pos = camera->GetWorldPos();
    S_water_level level;
    if (!FindLevel(scene, camera, pos, level) || level.Above(pos) < .2f || !IsWaterSupported())
        return;
    const S_vector &n = level.normal;

    // The camera mirrored at the water, turned upside down so that it stays a rotation: the picture is flipped, which
    // the water's projection onto it takes into account. It stays in the camera's sector
    memcpy(mirror_data, camera, sizeof(I3D_camera));
    I3D_camera *mirror = (I3D_camera *)mirror_data;
    pReflectionCamera = mirror;
    float above = level.Above(pos);
    float along[3];
    int i, row;
    for (row = 0; row < 3; row++) {
        float *axis = mirror->m_Matrix.m[row];
        along[row] = axis[0] * n.x + axis[1] * n.y + axis[2] * n.z;
        float flip = row == 1 ? -1.0f : 1.0f;
        for (i = 0; i < 3; i++)
            axis[i] = (axis[i] - 2.0f * along[row] * (&n.x)[i]) * flip;
    }
    for (i = 0; i < 3; i++)
        mirror->m_Matrix.m[3][i] -= 2.0f * above * (&n.x)[i];
    mirror->UpdateV();
    mirror->last_update_count = mirror->m_UpdateCount - 1;

    float plane[4] = {-along[0], along[1], -along[2], .05f - above};
    MoveNearPlane(mirror->m_proj, plane);
    MoveNearPlane(mirror->m_near_proj, plane);
    mirror->m_view_proj.Make4X4(mirror->m_view, mirror->m_proj);
    mirror->m_near_view_proj.Make4X4(mirror->m_view, mirror->m_near_proj);
    reflection_matrix = mirror->m_view_proj;

    RECT viewport = scene->viewport;
    int sx = viewport.right - viewport.left, sy = viewport.bottom - viewport.top;
    if (quality < 2) {
        sx /= 2;
        sy /= 2;
    }
    if (sx < 16)
        sx = 16;
    if (sy < 16)
        sy = 16;
    D3DVIEWPORT8 saved_viewport;
    IDirect3DSurface8 *saved_target = NULL, *saved_depth = NULL;
    if (viewport.right <= viewport.left || viewport.bottom <= viewport.top || !CreateReflection(sx, sy) ||
            FAILED(m_pD3DDevice8->GetViewport(&saved_viewport)) ||
            FAILED(m_pD3DDevice8->GetRenderTarget(&saved_target))) {
        pReflectionCamera = NULL;
        return;
    }
    m_pD3DDevice8->GetDepthStencilSurface(&saved_depth);
    if (SUCCEEDED(m_pD3DDevice8->SetRenderTarget(reflection_surface, reflection_depth)) &&
            SUCCEEDED(m_pD3DDevice8->Clear(0, NULL, D3DCLEAR_TARGET | (m_HardwareCaps & HWCAPS_STENCIL ?
                D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL : D3DCLEAR_ZBUFFER), 0xff000000 | ColorByte(scene->bg_color.x) << 16 |
                ColorByte(scene->bg_color.y) << 8 | ColorByte(scene->bg_color.z), 1.0f, 0))) {
        uint frame = scene->m_RenderNumber, number = RenderNumber, last_number = RenderNumberMinus1;
        D3DVIEWPORT8 engine_viewport = m_D3DViewPort8;
        // The frame numbers of its own keep the frame's visibility apart
        scene->m_RenderNumber = reflection_frame;
        scene->SetViewport(0, 0, sx, sy);
        scene->current_camera = mirror;
        renderCB = true;
        renderReflection = true;
        pI3DDriver->Render(scene);
        renderReflection = false;
        renderCB = false;
        reflection_frame = scene->m_RenderNumber;
        scene->current_camera = camera;
        scene->m_RenderNumber = frame;
        scene->SetViewport(viewport.left, viewport.top, viewport.right, viewport.bottom);
        RenderNumber = number;
        RenderNumberMinus1 = last_number;
        m_D3DViewPort8 = engine_viewport;
        pCurrentCamera = camera;
        pCurrentScene = scene;
        // The objects transformed in software keep their vertices while the camera is still: these are the mirror's now
        camera->last_update_count = camera->m_UpdateCount - 1;
        reflection_ready = true;
        reflection_scene = scene;
        reflection_camera = camera;
        reflection_level = level;
    }
    pReflectionCamera = NULL;
    m_pD3DDevice8->SetRenderTarget(saved_target, saved_depth);
    m_pD3DDevice8->SetViewport(&saved_viewport);
    saved_target->Release();
    if (saved_depth)
        saved_depth->Release();
}
