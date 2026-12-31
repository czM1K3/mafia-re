// The XInput gamepad (pad.h), Mafia.FusionFix's Controller and Vibration

#include "input/pad.h"

#include "Main.h"
#include "camera/g_camera.h"
#include "actors/C_human.h"
#include "actors/C_player.h"
#include "input/controls.h"
#include "mission/Mission.h"
#include "mission/game.h"
#include "ui/g_loadsave.h"
#include "IGraph/IGraph.h"
#include "fusionfix.h"

#include <math.h>
#include <string.h>
#include <windows.h>
#include <dinput.h>

C_pad pad;

// XInput's, which the compiler's SDK doesn't have
#define XI_DPAD_UP 0x1
#define XI_DPAD_DOWN 0x2
#define XI_DPAD_LEFT 0x4
#define XI_DPAD_RIGHT 0x8
#define XI_START 0x10
#define XI_BACK 0x20
#define XI_LEFT_THUMB 0x40
#define XI_RIGHT_THUMB 0x80
#define XI_LEFT_SHOULDER 0x100
#define XI_RIGHT_SHOULDER 0x200
#define XI_A 0x1000
#define XI_B 0x2000
#define XI_X 0x4000
#define XI_Y 0x8000
// The triggers as buttons above them
#define XI_LEFT_TRIGGER 0x10000
#define XI_RIGHT_TRIGGER 0x20000
#define XI_TRIGGER_THRESHOLD 30

struct S_xinput_state
{
    DWORD packet;
    WORD buttons;
    BYTE left_trigger, right_trigger;
    short lx, ly, rx, ry;
};

struct S_xinput_vibration
{
    WORD low, high;
};

typedef DWORD (WINAPI *XINPUT_GET_STATE)(DWORD, S_xinput_state *);
typedef DWORD (WINAPI *XINPUT_SET_STATE)(DWORD, S_xinput_vibration *);

static XINPUT_GET_STATE get_state;
static XINPUT_SET_STATE set_state;

static void LoadXInput()
{
    static bool loaded = false;
    if (loaded)
        return;
    loaded = true;
    static const char *const names[] = {"xinput1_4.dll", "xinput9_1_0.dll", "xinput1_3.dll"};
    for (int i = 0; i < 3 && !get_state; i++)
    {
        HMODULE dll = LoadLibrary(names[i]);
        if (!dll)
            continue;
        get_state = (XINPUT_GET_STATE)GetProcAddress(dll, "XInputGetState");
        set_state = (XINPUT_SET_STATE)GetProcAddress(dll, "XInputSetState");
    }
}

// The layouts: a control's input on foot, in a car with the automatic and in one with the manual gears. The first
// column is also the one the menus and the hints name
enum {
    LAYOUT_FOOT,
    LAYOUT_DRIVING,
    LAYOUT_SHIFTING,
    NUM_LAYOUT_COLUMNS,
};

struct S_layout_row
{
    int control;
    uchar inputs[NUM_LAYOUT_COLUMNS];
};

static const S_layout_row modern_layout[] = {
    {CTRL_FORWARD, {PAD_LSTICK_UP, 0, 0}},
    {CTRL_BACKWARD, {PAD_LSTICK_DOWN, 0, 0}},
    {CTRL_LEFT, {PAD_LSTICK_LEFT, 0, 0}},
    {CTRL_RIGHT, {PAD_LSTICK_RIGHT, 0, 0}},
    {CTRL_AIM, {PAD_RSTICK_X, PAD_RSTICK_X, PAD_RSTICK_X}},
    {CTRL_AIM + CTRL_SECONDARY, {PAD_RSTICK_Y, PAD_RSTICK_Y, PAD_RSTICK_Y}},
    {CTRL_FIRE, {PAD_RT, PAD_RB, PAD_RB}},
    {CTRL_SNIPER, {PAD_LT, 0, 0}},
    {CTRL_MAP, {PAD_BACK, PAD_BACK, PAD_BACK}},
    {CTRL_WALK, {PAD_LS, 0, 0}},
    {CTRL_ACTION, {PAD_Y, PAD_Y, PAD_Y}},
    {CTRL_CROUCH, {PAD_B, 0, 0}},
    {CTRL_JUMP, {PAD_A, 0, 0}},
    {CTRL_CYCLE_UP, {PAD_RB, PAD_DOWN, PAD_DOWN}},
    {CTRL_CYCLE_DOWN, {PAD_LB, PAD_LB, 0}},
    {CTRL_HIDE_WEAPON, {PAD_RS, 0, 0}},
    {CTRL_RELOAD, {PAD_X, PAD_RS, PAD_RS}},
    {CTRL_INVENTORY, {PAD_UP, 0, 0}},
    {CTRL_DROP_WEAPON, {PAD_DOWN, 0, 0}},
    {CTRL_TOGGLE_RUN, {PAD_LEFT, 0, 0}},
    {CTRL_OBJECTIVES, {PAD_RIGHT, 0, 0}},
    {CTRL_ACCELERATE, {PAD_RT_AXIS, PAD_RT_AXIS, PAD_RT_AXIS}},
    {CTRL_BRAKE, {PAD_LT_AXIS, PAD_LT_AXIS, PAD_LT_AXIS}},
    {CTRL_STEER_LEFT, {PAD_LSTICK_LEFT, PAD_LSTICK_LEFT, PAD_LSTICK_LEFT}},
    {CTRL_STEER_RIGHT, {PAD_LSTICK_RIGHT, PAD_LSTICK_RIGHT, PAD_LSTICK_RIGHT}},
    {CTRL_HANDBRAKE, {PAD_A, PAD_A, PAD_A}},
    {CTRL_GEAR_UP, {PAD_X, PAD_X, PAD_X}},
    {CTRL_GEAR_DOWN, {PAD_B, PAD_B, PAD_B}},
    {CTRL_HORN, {PAD_LS, PAD_LS, PAD_LS}},
    // The clutch does nothing with the automatic gears, so its button changes the weapon there
    {CTRL_CLUTCH, {PAD_LB, 0, PAD_LB}},
    {CTRL_SPEED_LIMITER, {PAD_UP, PAD_UP, PAD_UP}},
    {CTRL_GEARING, {PAD_LEFT, PAD_LEFT, PAD_LEFT}},
    {CTRL_CAMERA, {PAD_RIGHT, PAD_RIGHT, PAD_RIGHT}},
};

// Mafia II's default controls; what it doesn't have is on the buttons it leaves free
static const S_layout_row mafia2_layout[] = {
    {CTRL_FORWARD, {PAD_LSTICK_UP, 0, 0}},
    {CTRL_BACKWARD, {PAD_LSTICK_DOWN, 0, 0}},
    {CTRL_LEFT, {PAD_LSTICK_LEFT, 0, 0}},
    {CTRL_RIGHT, {PAD_LSTICK_RIGHT, 0, 0}},
    {CTRL_AIM, {PAD_RSTICK_X, PAD_RSTICK_X, PAD_RSTICK_X}},
    {CTRL_AIM + CTRL_SECONDARY, {PAD_RSTICK_Y, PAD_RSTICK_Y, PAD_RSTICK_Y}},
    {CTRL_FIRE, {PAD_RT, PAD_RB, PAD_RB}},
    {CTRL_SNIPER, {PAD_LT, 0, 0}},
    {CTRL_MAP, {PAD_BACK, PAD_BACK, PAD_BACK}},
    {CTRL_ACTION, {PAD_Y, PAD_Y, PAD_Y}},
    {CTRL_CROUCH, {PAD_A, 0, 0}},
    {CTRL_JUMP, {PAD_LB, 0, 0}},
    {CTRL_RELOAD, {PAD_RB, PAD_DOWN, PAD_DOWN}},
    // Left and right change the gears with the manual gears, otherwise the weapon
    {CTRL_CYCLE_UP, {PAD_RIGHT, PAD_RIGHT, 0}},
    {CTRL_CYCLE_DOWN, {PAD_LEFT, PAD_LEFT, 0}},
    {CTRL_HIDE_WEAPON, {PAD_B, 0, 0}},
    {CTRL_OBJECTIVES, {PAD_RS, 0, 0}},
    {CTRL_INVENTORY, {PAD_LS, PAD_LS, PAD_LS}},
    {CTRL_DROP_WEAPON, {PAD_DOWN, 0, 0}},
    {CTRL_ACCELERATE, {PAD_RT_AXIS, PAD_RT_AXIS, PAD_RT_AXIS}},
    {CTRL_BRAKE, {PAD_LT_AXIS, PAD_LT_AXIS, PAD_LT_AXIS}},
    {CTRL_STEER_LEFT, {PAD_LSTICK_LEFT, PAD_LSTICK_LEFT, PAD_LSTICK_LEFT}},
    {CTRL_STEER_RIGHT, {PAD_LSTICK_RIGHT, PAD_LSTICK_RIGHT, PAD_LSTICK_RIGHT}},
    {CTRL_HANDBRAKE, {PAD_B, PAD_B, PAD_B}},
    {CTRL_SPEED_LIMITER, {PAD_A, PAD_A, PAD_A}},
    {CTRL_HORN, {PAD_X, PAD_X, PAD_X}},
    {CTRL_LOOK_LEFT, {PAD_LB, PAD_LB, PAD_LB}},
    {CTRL_LOOK_RIGHT, {PAD_LB, PAD_LB, PAD_LB}},
    {CTRL_CAMERA, {PAD_RS, PAD_RS, PAD_RS}},
    {CTRL_GEAR_UP, {PAD_RIGHT, 0, PAD_RIGHT}},
    {CTRL_GEAR_DOWN, {PAD_LEFT, 0, PAD_LEFT}},
    {CTRL_GEARING, {PAD_UP, PAD_UP, PAD_UP}},
};

static uchar layout_inputs[NUM_LAYOUT_COLUMNS][NUM_CONTROLS];

static void BuildLayout()
{
    static bool built = false;
    if (built)
        return;
    built = true;
    const S_layout_row *rows = modern_layout;
    int count = sizeof(modern_layout) / sizeof(modern_layout[0]);
    if (LS3DGetFusion()->settings.controller_layout == PAD_LAYOUT_MAFIA2)
    {
        rows = mafia2_layout;
        count = sizeof(mafia2_layout) / sizeof(mafia2_layout[0]);
    }
    for (int i = 0; i < count; i++)
        for (int column = 0; column < NUM_LAYOUT_COLUMNS; column++)
            layout_inputs[column][rows[i].control] = rows[i].inputs[column];
}

// The turn of a stick pushed all the way, in radians a second
#define STICK_YAW_SPEED 3.2f
#define STICK_PITCH_SPEED 2.0f
// The profile's default aiming sensitivity
#define DEFAULT_SENSITIVITY .5f
// The stick's push that moves in the menus
#define STICK_DIRECTION .6f

// The strengths go from the start to the end over the effect's length; low is the strong motor
struct S_vibration
{
    int priority, duration;
    int low, low_end, high, high_end;
};

static const S_vibration vibrations[NUM_VIBRATIONS] = {
    {30, 300, 0x7fff, 0x7fff, 0, 0},
    {50, 300, 0x7fff, 0x7fff, 0x7fff, 0x7fff},
    {40, 500, 0xcfff, 0, 0, 0},
    {10, 300, 30000, 30000, 30000, 30000},
    {0, 300, 18000, 18000, 0, 0},
};

C_pad::C_pad()
{
    memset(this, 0, sizeof(*this));
    slot = -1;
    motor_slot = -1;
    wait_neutral = true;
    screen_key = DIK_H;
    walk = true;
}

static void SetStick(float &x, float &y, short raw_x, short raw_y, float dead_zone)
{
    x = raw_x / 32767.0f;
    y = raw_y / 32767.0f;
    float length = (float)sqrt(x * x + y * y);
    if (dead_zone >= 1.0f || length <= dead_zone || length == 0.0f)
    {
        x = 0.0f;
        y = 0.0f;
        return;
    }
    float scale = (length - dead_zone) / (1.0f - dead_zone);
    if (scale > 1.0f)
        scale = 1.0f;
    x *= scale / length;
    y *= scale / length;
}

// The pads' states, and the one in use: it stays until another one is pressed while it rests
void C_pad::ReadSlots()
{
    LoadXInput();
    const S_fusion_settings &settings = LS3DGetFusion()->settings;
    uint now = GetTickCount();
    int pressed = -1, idle = -1;
    for (int i = 0; i < 4; i++)
    {
        S_slot &s = slots[i];
        if (!s.connected && s.next_probe && (int)(now - s.next_probe) < 0)
            continue;
        S_xinput_state state;
        memset(&state, 0, sizeof(state));
        if (!get_state || get_state(i, &state) != ERROR_SUCCESS)
        {
            memset(&s, 0, sizeof(s));
            // Asking for a pad that isn't there is slow
            s.next_probe = now + 1000;
            continue;
        }
        s.buttons = state.buttons;
        if (state.left_trigger > XI_TRIGGER_THRESHOLD)
            s.buttons |= XI_LEFT_TRIGGER;
        if (state.right_trigger > XI_TRIGGER_THRESHOLD)
            s.buttons |= XI_RIGHT_TRIGGER;
        s.lt = state.left_trigger / 255.0f;
        s.rt = state.right_trigger / 255.0f;
        SetStick(s.lx, s.ly, state.lx, state.ly, settings.left_dead_zone);
        SetStick(s.rx, s.ry, state.rx, state.ry, settings.right_dead_zone);
        bool active = s.buttons || fabs(s.lx) >= STICK_DIRECTION || fabs(s.ly) >= STICK_DIRECTION ||
            fabs(s.rx) >= STICK_DIRECTION || fabs(s.ry) >= STICK_DIRECTION;
        // What is held on a pad just connected must be let go first
        if (active && s.connected && !s.active && pressed < 0)
            pressed = i;
        if (!active && idle < 0)
            idle = i;
        s.active = active;
        s.connected = true;
    }
    int wanted;
    if (slot >= 0 && slots[slot].connected)
        wanted = slots[slot].active || pressed < 0 ? slot : pressed;
    else
        wanted = pressed >= 0 ? pressed : idle;
    if (wanted != slot)
    {
        slot = wanted;
        // The press that chose the pad counts, unless the buttons are to be let go first
        frame_buttons = 0;
        control_buttons = 0;
        menu_buttons = 0;
        direction = 0;
    }
}

uchar C_pad::Frame(int loop)
{
    ReadSlots();
    in_menu = loop == PAD_MENU;
    if (in_menu)
    {
        menu_shown = true;
        memset(&look, 0, sizeof(look));
        camera_look = look;
        stick_walk = false;
    }
    // A button held since before the video must be let go first
    if (loop == PAD_MOVIE && last_loop != PAD_MOVIE)
        wait_neutral = true;
    bool was_menu = last_loop != PAD_GAME;
    last_loop = loop;
    if (loop != PAD_GAME)
        StopVibration();
    uchar key_x = screen_key;
    if (slot < 0)
    {
        wait_neutral = true;
        StopVibration();
        return 0;
    }
    const S_slot &s = slots[slot];
    uint pressed = s.buttons & ~frame_buttons;
    frame_buttons = s.buttons;
    int dir = 0;
    if (s.buttons & XI_DPAD_UP)
        dir = DIK_UP;
    else if (s.buttons & XI_DPAD_DOWN)
        dir = DIK_DOWN;
    else if (s.buttons & XI_DPAD_LEFT)
        dir = DIK_LEFT;
    else if (s.buttons & XI_DPAD_RIGHT)
        dir = DIK_RIGHT;
    else if (fabs(s.ly) >= STICK_DIRECTION)
        dir = s.ly > 0.0f ? DIK_UP : DIK_DOWN;
    else if (fabs(s.lx) >= STICK_DIRECTION)
        dir = s.lx < 0.0f ? DIK_LEFT : DIK_RIGHT;
    // The press that closed the menu may come first in the frame after it
    if (loop != PAD_GAME || was_menu)
        menu_buttons |= pressed;
    menu_buttons &= s.buttons;
    if (GetForegroundWindow() != (HWND)igraph->GetMainHWND())
    {
        direction = 0;
        wait_neutral = true;
        StopVibration();
        return 0;
    }
    if (wait_neutral)
    {
        wait_neutral = dir || (s.buttons & (XI_A | XI_B | XI_Y | XI_START));
        return 0;
    }
    if (pressed)
        last_used = true;
    if (loop == PAD_MOVIE)
        return pressed & (XI_A | XI_B | XI_START) ? DIK_ESCAPE : 0;
    if (loop == PAD_GAME)
    {
        direction = dir;
        return pressed & XI_START ? DIK_ESCAPE : 0;
    }
    uchar key = 0;
    if (pressed & (XI_B | XI_START))
        key = DIK_ESCAPE;
    else if (pressed & XI_A)
        key = DIK_RETURN;
    else if (pressed & XI_Y)
        key = DIK_F1;
    else if (pressed & XI_X)
        key = key_x;
    else if (pressed & XI_BACK)
        key = DIK_F2;
    uint now = GetTickCount();
    if (dir && (dir != direction || (int)(now - repeat_time) >= 0))
    {
        if (!key)
            key = (uchar)dir;
        repeat_time = now + (dir == direction ? 100 : 350);
    }
    direction = dir;
    if (key)
        last_used = true;
    return key;
}

uchar C_pad::ReadKey(uchar key, int loop)
{
    uchar pad_key = Frame(loop);
    if (!key)
        return pad_key;
    last_used = false;
    return key;
}

bool C_pad::HasLayout() const
{
    return slot >= 0 && LS3DGetFusion()->settings.controller_layout != PAD_LAYOUT_ORIGINAL;
}

int C_pad::GetInput(int control) const
{
    if (!HasLayout() || control < 0 || control >= NUM_CONTROLS)
        return PAD_NONE;
    BuildLayout();
    return layout_inputs[LAYOUT_FOOT][control];
}

const uchar *C_pad::GetLayout() const
{
    BuildLayout();
    if (act_mission && act_mission->GetGame())
    {
        const G_Camera &camera = act_mission->GetGame()->GetCamera();
        // The car is set in every car camera
        if (camera.car && !camera.frozen)
        {
            C_human *player = camera.player;
            if (player && player->GetType() == ACTOR_PLAYER && ((C_player *)player)->IsManualGearing() &&
                !player->GetSeat())
                return layout_inputs[LAYOUT_SHIFTING];
            return layout_inputs[LAYOUT_DRIVING];
        }
    }
    return layout_inputs[LAYOUT_FOOT];
}

uint C_pad::GetButton(int input) const
{
    static const uint bits[] = {0, XI_A, XI_B, XI_X, XI_Y, XI_LEFT_SHOULDER, XI_RIGHT_SHOULDER, XI_LEFT_TRIGGER,
        XI_RIGHT_TRIGGER, XI_BACK, XI_START, XI_LEFT_THUMB, XI_RIGHT_THUMB, XI_DPAD_UP, XI_DPAD_RIGHT, XI_DPAD_DOWN,
        XI_DPAD_LEFT};
    return input < sizeof(bits) / sizeof(bits[0]) ? bits[input] : 0;
}

float C_pad::GetValue(int input) const
{
    const S_slot &s = slots[slot];
    switch (input)
    {
    case PAD_LSTICK_UP:
        return s.ly > 0.0f ? s.ly : 0.0f;
    case PAD_LSTICK_DOWN:
        return s.ly < 0.0f ? -s.ly : 0.0f;
    case PAD_LSTICK_LEFT:
        return s.lx < 0.0f ? -s.lx : 0.0f;
    case PAD_LSTICK_RIGHT:
        return s.lx > 0.0f ? s.lx : 0.0f;
    case PAD_RSTICK_X:
        return s.rx;
    case PAD_RSTICK_Y:
        return -s.ry;
    case PAD_LT_AXIS:
        return s.buttons & XI_LEFT_TRIGGER ? s.lt : 0.0f;
    case PAD_RT_AXIS:
        return s.buttons & XI_RIGHT_TRIGGER ? s.rt : 0.0f;
    }
    return s.buttons & GetButton(input) ? 1.0f : 0.0f;
}

// Slow near the center: the push to the power of 1.5
void C_pad::SetStickLook(float x, float y, float speed_x, float speed_y)
{
    float length = (float)sqrt(x * x + y * y);
    float response = length > 1.0f ? 1.0f / length : (float)sqrt(length);
    look.stick_x = x * response * STICK_YAW_SPEED * speed_x;
    look.stick_y = y * response * STICK_PITCH_SPEED * speed_y;
}

void C_pad::UpdateControls(const S_control *bindings, float *values, float *pressed, int count)
{
    const S_fusion_settings &settings = LS3DGetFusion()->settings;
    const S_profile_settings &profile = mafiaLoadSave.GetSettings();
    const int look_x = CTRL_AIM, look_y = CTRL_AIM + CTRL_SECONDARY;
    memset(&look, 0, sizeof(look));
    stick_walk = false;
    if (count < NUM_CONTROLS)
    {
        camera_look = look;
        return;
    }
    int i;
    if (GetForegroundWindow() != (HWND)igraph->GetMainHWND())
    {
        for (i = 0; i < NUM_CONTROLS; i++)
        {
            values[i] = 0.0f;
            pressed[i] = 0.0f;
        }
        camera_look = look;
        return;
    }
    if (!HasLayout())
    {
        bool stick_x = bindings[look_x].device == CONTROL_JOY, stick_y = bindings[look_y].device == CONTROL_JOY;
        if (!stick_x)
            look.mouse_x = values[look_x];
        if (!stick_y)
            look.mouse_y = values[look_y];
        // The stick bound in the menu follows the profile's sensitivity
        SetStickLook(stick_x ? values[look_x] : 0.0f, stick_y ? values[look_y] : 0.0f,
            profile.aiming_sensitivity_x / DEFAULT_SENSITIVITY, profile.aiming_sensitivity_y / DEFAULT_SENSITIVITY);
        for (i = 0; i < NUM_CONTROLS; i++)
        {
            bool joy_control = bindings[i].device == CONTROL_JOY;
            float limit = joy_control ? .3f : i == look_x || i == look_y ? .1f : .5f;
            if (bindings[i].device != CONTROL_NONE && fabs(values[i]) > limit)
                last_used = joy_control;
        }
        camera_look = look;
        return;
    }
    const uchar *inputs = GetLayout();
    const S_slot &s = slots[slot];
    uint new_buttons = s.buttons & ~control_buttons;
    control_buttons = s.buttons;
    if (bindings[look_x].device != CONTROL_JOY)
        look.mouse_x = values[look_x];
    if (bindings[look_y].device != CONTROL_JOY)
        look.mouse_y = values[look_y];
    SetStickLook(s.rx, -s.ry, settings.pad_camera_speed,
        settings.pad_invert_y ? -settings.pad_camera_speed : settings.pad_camera_speed);
    // Tilted a little the stick walks, all the way it runs; between the two limits the pace stays
    if (inputs[CTRL_FORWARD] != PAD_NONE)
    {
        float tilt = (float)sqrt(s.lx * s.lx + s.ly * s.ly);
        walk = tilt <= .25f || tilt < (walk ? .8f : .7f);
        stick_walk = walk && tilt > .25f;
    }
    for (i = 0; i < NUM_CONTROLS; i++)
    {
        // The layout takes the place of the profile's joystick bindings
        if (bindings[i].device == CONTROL_JOY)
        {
            values[i] = 0.0f;
            pressed[i] = 0.0f;
        }
        uint button = GetButton(inputs[i]);
        float value = 0.0f, press = 0.0f;
        // What was pressed in a menu does nothing in the game until it is let go
        if (inputs[i] != PAD_NONE && !(button & menu_buttons))
        {
            value = GetValue(inputs[i]);
            if (i == look_y && settings.pad_invert_y)
                value = -value;
            if (button)
                press = button & new_buttons ? 1.0f : 0.0f;
        }
        float limit = i == look_x || i == look_y ? .1f : .5f;
        if (fabs(value) > .3f)
            last_used = true;
        else if (fabs(values[i]) > limit)
            last_used = false;
        if (fabs(value) > fabs(values[i]))
            values[i] = value;
        if (press > pressed[i])
            pressed[i] = press;
    }
    camera_look = look;
}

S_pad_look C_pad::TakeLook()
{
    S_pad_look taken = camera_look;
    memset(&camera_look, 0, sizeof(camera_look));
    return taken;
}

bool C_pad::TakeMenuShown()
{
    bool shown = menu_shown;
    menu_shown = false;
    return shown;
}

void C_pad::SetMotors(int low, int high)
{
    if (!set_state)
        return;
    S_xinput_vibration vibration;
    if (motor_slot != slot && (motor_low || motor_high))
    {
        vibration.low = 0;
        vibration.high = 0;
        set_state(motor_slot, &vibration);
        motor_low = 0;
        motor_high = 0;
    }
    if (slot < 0 || (motor_low == low && motor_high == high))
        return;
    vibration.low = (WORD)low;
    vibration.high = (WORD)high;
    if (set_state(slot, &vibration) != ERROR_SUCCESS)
        return;
    motor_slot = slot;
    motor_low = low;
    motor_high = high;
}

void C_pad::StopVibration()
{
    num_effects = 0;
    SetMotors(0, 0);
}

void C_pad::Vibrate(int effect)
{
    if (!last_used || slot < 0 || !LS3DGetFusion()->settings.vibration ||
        num_effects >= sizeof(effects) / sizeof(effects[0]))
        return;
    effects[num_effects].type = effect;
    effects[num_effects].elapsed = 0;
    num_effects++;
}

// Only the effect with the highest priority plays
void C_pad::TickVibration(uint time)
{
    if (!last_used)
    {
        StopVibration();
        return;
    }
    int strongest = -1;
    int i = 0;
    while (i < num_effects)
    {
        effects[i].elapsed += time;
        const S_vibration &v = vibrations[effects[i].type];
        if (effects[i].elapsed >= v.duration)
        {
            effects[i] = effects[--num_effects];
            continue;
        }
        if (strongest < 0 || v.priority > vibrations[effects[strongest].type].priority)
            strongest = i;
        i++;
    }
    if (strongest < 0)
    {
        SetMotors(0, 0);
        return;
    }
    const S_vibration &v = vibrations[effects[strongest].type];
    int low = v.low + (v.low_end - v.low) * effects[strongest].elapsed / v.duration;
    int high = v.high + (v.high_end - v.high) * effects[strongest].elapsed / v.duration;
    // One and a half times the Xbox's strength
    low = low < 0xaaa9 ? low : 0xaaa9;
    high = high < 0xaaa9 ? high : 0xaaa9;
    SetMotors(low + low / 2, high + high / 2);
}
