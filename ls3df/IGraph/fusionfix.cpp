// The settings of common/fusionfix.h, read from Mafia.FusionFix.ini at the first use

#include "ls3df.h"
#include "fusionfix.h"

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static S_fusion fusion;
static bool fusion_loaded;
static char ini_path[MAX_PATH];

static float ReadFloat(const char *section, const char *key, float def, float low, float high)
{
    char text[64];
    if (!GetPrivateProfileString(section, key, "", text, sizeof(text), ini_path))
        return def;
    char *end;
    double value = strtod(text, &end);
    if (end == text || !(value >= low && value <= high))
        return def;
    return (float)value;
}

static int ReadInt(const char *section, const char *key, int def, int low, int high)
{
    return (int)ReadFloat(section, key, (float)def, (float)low, (float)high);
}

static bool ReadBool(const char *section, const char *key, bool def)
{
    return ReadInt(section, key, def, 0, 1) != 0;
}

// "Auto", "16:9", "16/9" or "1.78"
static float ReadAspect(const char *section, const char *key)
{
    char text[64];
    GetPrivateProfileString(section, key, "Auto", text, sizeof(text), ini_path);
    char *end;
    double value = strtod(text, &end);
    if (end == text || value <= 0.0)
        return 0.0f;
    if (*end == ':' || *end == '/')
    {
        double height = strtod(end + 1, NULL);
        if (height <= 0.0)
            return 0.0f;
        value /= height;
    }
    return (float)value;
}

static void LoadFusionSettings()
{
    DWORD len = GetModuleFileName(NULL, ini_path, sizeof(ini_path));
    if (len && len < sizeof(ini_path))
    {
        char *name = strrchr(ini_path, '\\');
        name = name ? name + 1 : ini_path;
        if (name - ini_path + sizeof("Mafia.FusionFix.ini") <= sizeof(ini_path))
            strcpy(name, "Mafia.FusionFix.ini");
    }

    S_fusion_settings &s = fusion.settings;
    s.window_mode = ReadInt("MAIN", "WindowMode", WINDOW_FULLSCREEN, WINDOW_FULLSCREEN, WINDOW_BORDERLESS);
    s.res_x = ReadInt("MAIN", "ResX", 0, 0, 16384);
    s.res_y = ReadInt("MAIN", "ResY", 0, 0, 16384);
    s.fps_limit = ReadInt("MAIN", "FPSLimit", 60, -1, 1000);
    if (s.fps_limit > 0 && s.fps_limit < 30)
        s.fps_limit = 30;
    s.hud_aspect = ReadAspect("MAIN", "HudAspectRatioConstraint");
    s.fov_factor = ReadFloat("MAIN", "FOVFactor", 1.0f, .5f, 2.0f);
    s.cutscene_borders = ReadInt("MAIN", "CutsceneBorders", BORDERS_LETTERBOX | BORDERS_PILLARBOX, 0, 3);
    s.animated_borders = ReadBool("MAIN", "AnimatedCutsceneBorders", true);
    s.wide_cutscene_fov = ReadBool("MAIN", "IncreasedCutsceneFOV", false);
    s.fmv_fill = ReadBool("MAIN", "FMVWidescreenMode", true);
    s.skip_intro = ReadBool("MAIN", "SkipIntro", true);
    s.pause_on_focus_loss = ReadBool("MAIN", "PauseOnFocusLoss", true);
    s.confine_cursor = ReadBool("MAIN", "ConfineCursor", true);
    s.raw_mouse = ReadBool("MAIN", "RawInputMouse", true);
    s.toggle_crouch = ReadBool("MAIN", "ToggleCrouch", false);
    s.left_dead_zone = ReadFloat("MAIN", "LeftStickDeadzone", 10.0f, 0.0f, 100.0f) * .01f;
    s.right_dead_zone = ReadFloat("MAIN", "RightStickDeadzone", 10.0f, 0.0f, 100.0f) * .01f;
    s.pad_camera_speed = ReadFloat("MAIN", "GamepadCameraSpeed", 1.0f, .25f, 3.0f);
    s.pad_invert_y = ReadBool("MAIN", "InvertGamepadY", false);
    s.vibration = ReadBool("MAIN", "Vibration", true);
    s.controller_layout = ReadInt("MAIN", "ControllerLayout", PAD_LAYOUT_MODERN, PAD_LAYOUT_ORIGINAL, PAD_LAYOUT_MAFIA2);
    s.free_camera = ReadBool("CAMERA", "FreeCamera", true);
    s.free_camera_on_foot = ReadBool("CAMERA", "FreeCameraOnFoot", false);
    s.camera_return_timeout = ReadFloat("CAMERA", "CameraReturnTimeout", 3.0f, 0.0f, 60.0f);
    s.camera_return_speed = ReadFloat("CAMERA", "CameraReturnSpeed", 2.0f, 0.0f, 20.0f);
    s.water = ReadInt("GRAPHICS", "Water", 2, 0, 2);
    s.msaa = ReadInt("GRAPHICS", "MSAA", 4, 0, 16);
    s.anisotropy = ReadInt("GRAPHICS", "AnisotropicFiltering", 16, 0, 16);
    s.shadow_resolution = ReadInt("GRAPHICS", "ShadowResolution", 128, 0, 2048);
    s.car_scratches = ReadBool("GRAPHICS", "RestoreCarScratches", true);
    s.draw_distance = ReadFloat("GRAPHICS", "DrawDistance", 600.0f, 100.0f, 10000.0f);
    s.change_draw_distance = ReadBool("DRAW_DISTANCE", "Enable", true);
    s.skip_min_distance = ReadFloat("DRAW_DISTANCE", "SkipMinDistance", 20.0f, 0.0f, 10000.0f);
    s.skip_max_distance = ReadFloat("DRAW_DISTANCE", "SkipMaxDistance", 450.0f, 0.0f, 10000.0f);
    s.radar_map = ReadBool("HUD", "RadarMap", true);
    s.widescreen_map = ReadBool("WIDESCREEN", "WidescreenMap", true);
    s.original_race_difficulty = ReadBool("GAMEPLAY", "OriginalRaceDifficulty", false);

    fusion.cutscene_ratio = .540540516376495f;
}

LS3D_EXPORT S_fusion *__cdecl LS3DGetFusion()
{
    if (!fusion_loaded)
    {
        fusion_loaded = true;
        LoadFusionSettings();
    }
    return &fusion;
}
