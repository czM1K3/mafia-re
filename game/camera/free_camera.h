#pragma once

#include "types.h"

class G_Camera;
class C_car;
class C_human;
class C_player;
struct S_vector;

// The free cameras, ported from ThirteenAG's Mafia.FusionFix (WidescreenFixesPack). In the car the mouse and the right
// stick turn the view round it, and after a while of driving it goes back behind the car. On foot (FreeCameraOnFoot)
// the view turns round the player, who walks where he is steered relative to it; while he aims, shoots or fights he
// faces where the view does, and with a weapon in hand the camera moves over his shoulder. The game's own controls,
// animations and speeds do the moving.
class C_free_camera
{
public:
    C_free_camera();
    // A level or a saved game starts
    void Reset();

    // Round G_Camera::Tick
    void BeginTick(G_Camera &cam, uint time);
    void EndTick(G_Camera &cam);
    // The view the car's camera is to have instead of look; false: the game's
    bool GetCarLook(G_Camera &cam, const S_vector &look, S_vector &orbit);
    // The place and the direction of the camera behind the player; false: the game's
    bool GetFootView(G_Camera &cam, const S_vector &target, const S_vector &eye, const S_vector &view, float time,
        S_vector &place, S_vector &direction);
    // The frame's time in seconds
    float GetTime() const { return dt; }

    // Replaces the controls' values for a tick of the player on foot, if the free camera has him; EndSteer after it
    bool Steer(C_player *actor, uint time, float *values, float *pressed);
    void EndSteer(C_player *actor);
    // Whether the free camera turns the player itself in this tick, and by which angle
    bool IsSteering() const { return steering; }
    float GetTurn() const { return turn; }
    // Where the player's head and weapon point: to the crosshair, as far as his body allows
    void LimitTarget(C_human *actor, float limit, S_vector &target);
    // The crosshair is for aiming; in the free view it would be on the player's back
    bool IsCrosshairHidden() const { return crosshair_hidden; }

private:
    void ResetCar();
    bool IsFree(C_human *actor) const;
    void TurnView(C_player *actor, float time);

    float dt;
    // In the car: the camera and the car the view is for, the view's angles (engaged: it isn't the game's), the time
    // without a move and the turn to the back, a share of half a turn
    G_Camera *owner;
    C_car *vehicle;
    uint camera_tick;
    float car_yaw, car_pitch, idle_time, rear_turn;
    bool engaged;
    float look_request;

    // On foot: the camera of the last tick, while it is the one behind the player
    G_Camera *camera;
    C_human *player;
    bool steering;
    float yaw, turn, actor_yaw, head_yaw;
    // How far the view is the free one and how far it is over the shoulder, 0 to 1
    float weight, shoulder;
    float distance;
    // How far the recoil lifts the view, as a share of half a turn
    float kick;
    // How fast the view turns after a player steered to the side, in radians a second
    float follow;
    bool locked, facing, shot_waiting, returning, crosshair_hidden;
};

extern C_free_camera free_camera;
