#pragma once

#include "types.h"

struct S_control;

// The XInput gamepad, ported from ThirteenAG's Mafia.FusionFix (WidescreenFixesPack): the ready-made layouts, the menus'
// and the pause's buttons, the right stick's look and the vibration of the Xbox version. A pad without XInput goes on
// through IJoy and the profile's bindings.

// C_pad::Frame's: which loop reads the pad
enum {
    PAD_GAME,
    PAD_MENU,
    PAD_MOVIE,
};

// C_pad::Vibrate's effects, the Xbox version's
enum {
    VIBRATION_SHOT,
    VIBRATION_HIT,
    VIBRATION_LANDING,
    VIBRATION_IMPACT,
    VIBRATION_SLIP,
    NUM_VIBRATIONS,
};

// What the player looks around with, since the last C_controls::Update. The mouse's is the controls' value, which the
// profile's sensitivity scales; the stick's is a speed in radians a second, positive right and down.
struct S_pad_look
{
    float mouse_x, mouse_y;
    float stick_x, stick_y;
};

// The binding numbers of the layouts' tables. The sticks' halves and the triggers have a value, the others are buttons
enum E_pad_input {
    PAD_NONE,
    PAD_A, PAD_B, PAD_X, PAD_Y, PAD_LB, PAD_RB, PAD_LT, PAD_RT, PAD_BACK, PAD_START, PAD_LS, PAD_RS,
    PAD_UP, PAD_RIGHT, PAD_DOWN, PAD_LEFT,
    PAD_LSTICK_UP, PAD_LSTICK_DOWN, PAD_LSTICK_LEFT, PAD_LSTICK_RIGHT,
    PAD_RSTICK_X, PAD_RSTICK_Y,
    PAD_LT_AXIS, PAD_RT_AXIS,
};

class C_pad
{
public:
    C_pad();
    // Reads the pads once a frame. Returns the DIK code of the key the pad stands for: the menus' keys in PAD_MENU,
    // Escape for Start in PAD_GAME, any key that ends the video in PAD_MOVIE; 0 for none
    uchar Frame(int loop);
    // The keyboard's key if there is one, otherwise the pad's (Frame)
    uchar ReadKey(uchar key, int loop);
    // Called at the end of C_controls::Update: puts the layout's values over the controls' and sets look
    void UpdateControls(const S_control *bindings, float *values, float *pressed, int count);
    // The look not yet taken; the camera takes each input once
    S_pad_look TakeLook();
    // The key X stands for in the menu that runs (DIK_H by default)
    void SetScreenKey(uchar key) { screen_key = key; }
    // Whether the player used the pad last, not the keyboard or the mouse
    bool IsLastUsed() const { return last_used; }
    // Whether a layout's bindings are in use: there is one and an XInput pad for it
    bool HasLayout() const;
    // The layout's input of a control on foot and in general, PAD_NONE without one
    int GetInput(int control) const;
    // Whether a menu ran since the last call
    bool TakeMenuShown();

    void Vibrate(int effect);
    void TickVibration(uint time);
    void StopVibration();

    S_pad_look look;
    bool stick_walk;                    // the left stick is tilted too little to run

private:
    struct S_slot
    {
        bool connected, active;
        uint next_probe;
        uint buttons;                   // XInput's and the triggers
        float lx, ly, rx, ry, lt, rt;   // -1..1, y up; the sticks' without the dead zones
    };
    struct S_effect
    {
        int type;
        int elapsed;
    };

    void ReadSlots();
    float GetValue(int input) const;
    uint GetButton(int input) const;
    const uchar *GetLayout() const;
    void SetStickLook(float x, float y, float speed_x, float speed_y);
    void SetMotors(int low, int high);

    S_slot slots[4];
    int slot;                           // the pad in use, -1 for none
    S_pad_look camera_look;
    bool last_used;
    bool wait_neutral;                  // the buttons held since before must be let go first
    bool in_menu, menu_shown;
    int last_loop;
    uint frame_buttons;                 // the buttons in the last Frame
    uint control_buttons;               // in the last UpdateControls
    uint menu_buttons;                  // pressed in a menu or for a video and still held: they do nothing in the game
    int direction;
    uint repeat_time;
    uchar screen_key;
    bool walk;
    S_effect effects[16];
    int num_effects;
    int motor_slot, motor_low, motor_high;
};

extern C_pad pad;
