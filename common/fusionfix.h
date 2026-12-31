#pragma once

#include "types.h"

// The settings of the widescreen fix and its other additions, ported from ThirteenAG's Mafia.FusionFix
// (WidescreenFixesPack), and what the game and the engine tell each other for them. LS3DF.dll holds the one copy
// (LS3DGetFusion in ls3df.h) and reads the settings from Mafia.FusionFix.ini next to the executable; a key that isn't
// there keeps its default. The sections and keys are the original plugin's.

// S_fusion_settings::window_mode
enum {
    WINDOW_FULLSCREEN,
    WINDOW_WINDOWED,
    WINDOW_BORDERLESS,
};

// S_fusion_settings::cutscene_borders, bits
#define BORDERS_LETTERBOX 1
#define BORDERS_PILLARBOX 2

// S_fusion_settings::controller_layout
enum {
    PAD_LAYOUT_ORIGINAL,
    PAD_LAYOUT_MODERN,
    PAD_LAYOUT_MAFIA2,
};

struct S_fusion_settings
{
    // [MAIN]
    int window_mode;                // WindowMode, WINDOW_*
    int res_x, res_y;               // ResX, ResY; 0: the desktop's
    int fps_limit;                  // FPSLimit; 0: none, -1: the monitor's refresh rate
    float hud_aspect;               // HudAspectRatioConstraint, "16:9" or a number; 0 for Auto, the screen's
    float fov_factor;               // FOVFactor
    int cutscene_borders;           // CutsceneBorders, BORDERS_*
    bool animated_borders;          // AnimatedCutsceneBorders
    bool wide_cutscene_fov;         // IncreasedCutsceneFOV
    bool fmv_fill;                  // FMVWidescreenMode
    bool skip_intro;                // SkipIntro
    bool pause_on_focus_loss;       // PauseOnFocusLoss
    bool confine_cursor;            // ConfineCursor
    bool raw_mouse;                 // RawInputMouse
    bool toggle_crouch;             // ToggleCrouch
    float left_dead_zone;           // LeftStickDeadzone, a share of the stick's way
    float right_dead_zone;          // RightStickDeadzone
    float pad_camera_speed;         // GamepadCameraSpeed
    bool pad_invert_y;              // InvertGamepadY
    bool vibration;                 // Vibration
    int controller_layout;          // ControllerLayout, PAD_LAYOUT_*
    // [CAMERA]
    bool free_camera;               // FreeCamera, in the car
    bool free_camera_on_foot;       // FreeCameraOnFoot
    float camera_return_timeout;    // CameraReturnTimeout, in seconds
    float camera_return_speed;      // CameraReturnSpeed
    // [GRAPHICS]
    int water;                      // Water; 0: the game's, 1: reflections of half the size, 2: of the full size
    int msaa;                       // MSAA, samples
    int anisotropy;                 // AnisotropicFiltering
    int shadow_resolution;          // ShadowResolution; 128 for all shadows, others leave the game's
    bool car_scratches;             // RestoreCarScratches
    float draw_distance;            // DrawDistance
    // [DRAW_DISTANCE]
    bool change_draw_distance;      // Enable
    float skip_min_distance;        // SkipMinDistance
    float skip_max_distance;        // SkipMaxDistance
    // [HUD], [WIDESCREEN], [GAMEPLAY]
    bool radar_map;                 // RadarMap
    bool widescreen_map;            // WidescreenMap
    bool original_race_difficulty;  // OriginalRaceDifficulty

    // What a camera's range becomes: DrawDistance for those between the limits
    float GetDrawDistance(float range) const
    {
        return change_draw_distance && range > skip_min_distance && range < skip_max_distance ? draw_distance : range;
    }
};

class I3D_camera;

struct S_fusion
{
    S_fusion_settings settings;
    // Set by the game for the engine's cameras: the camera the player sees the game through (FOVFactor is for it alone),
    // whether a cutscene with its black bars runs, and the ratio of the picture between them
    I3D_camera *gameplay_camera;
    bool cutscene;
    float cutscene_ratio;
    // Set by the engine when the window got another size; the game lays out its HUD and menus again and clears it
    bool resized;
    // Set by the game: whether the pad ends the video that plays, which the engine asks once a frame
    bool (*movie_skip)();
};
