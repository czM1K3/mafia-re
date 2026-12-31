// The free cameras (free_camera.h), Mafia.FusionFix's Camera and FootCamera

#include "I3D/I3d_math.h"
#include "camera/free_camera.h"
#include "camera/g_camera.h"

#include "actors/C_human.h"
#include "actors/C_player.h"
#include "collision/g_colls.h"
#include "g_material.h"
#include "input/controls.h"
#include "input/pad.h"
#include "mission/Mission.h"
#include "ui/g_indicators.h"
#include "ui/g_loadsave.h"
#include "vehicles/C_car.h"

#include <math.h>
#include <string.h>
#include <windows.h>

#include "IGraph/IGraph.h"
#include "I3D/I3D.h"
#include "fusionfix.h"

C_free_camera free_camera;

static float Clamp(float value, float low, float high)
{
    return value < low ? low : value > high ? high : value;
}

// An angle within half a turn
static float Wrap(float angle)
{
    return angle - (float)floor((angle + PI) / (2 * PI)) * (2 * PI);
}

static float Approach(float speed, float time)
{
    return 1.0f - (float)exp(-speed * time);
}

static float MoveTo(float value, float target, float step)
{
    if (value < target)
        return value + step < target ? value + step : target;
    return value - step > target ? value - step : target;
}

static float Mix(float a, float b, float share)
{
    return a + (b - a) * share;
}

static float Smooth(float value)
{
    return value * value * (3.0f - 2.0f * value);
}

static float Larger(float a, float b)
{
    return a > b ? a : b;
}

// The pitch is a share of half a turn, from straight up to straight down
static S_vector ViewDirection(float angle, float pitch)
{
    float level = (float)sin(pitch * PI);
    return S_vector(level * (float)sin(angle), (float)cos(pitch * PI), level * (float)cos(angle));
}

static bool IsMenu()
{
    return (mafiaIndicators.GetShowFlags() & INDF_MENU) != 0;
}

C_free_camera::C_free_camera()
{
    dt = 0.0f;
    camera_tick = 0;
    look_request = 0.0f;
    car_yaw = car_pitch = 0.0f;
    yaw = turn = actor_yaw = head_yaw = distance = kick = 0.0f;
    Reset();
}

void C_free_camera::ResetCar()
{
    owner = NULL;
    vehicle = NULL;
    engaged = false;
    rear_turn = 0.0f;
    idle_time = 0.0f;
}

void C_free_camera::Reset()
{
    ResetCar();
    camera = NULL;
    player = NULL;
    steering = locked = facing = shot_waiting = returning = crosshair_hidden = false;
    weight = shoulder = follow = 0.0f;
}

// Decides whether the car's view is the free one, and turns to the back round the car. That turn takes the place of
// LookAround's, which moves the camera through the car
void C_free_camera::BeginTick(G_Camera &cam, uint time)
{
    dt = (time < 83 ? time : 83) * .001f;
    crosshair_hidden = false;
    look_request = 0.0f;
    bool free = LS3DGetFusion()->settings.free_camera;
    // Both keys ask for the half turn; the views to the sides are the game's
    bool back = fabs(cam.look_around_want) == 1.0f;
    if (cam.mode < CAMERA_C_BEHIND_HELLBOY || cam.mode > CAMERA_C_BEHIND3 || !cam.car || cam.frozen || IsMenu() ||
        (!back && rear_turn == 0.0f &&
            (!free || cam.look_around_want != 0.0f || fabs(cam.look_around) > .001f)))
    {
        if (owner)
            ResetCar();
        return;
    }
    uint now = GetTickCount();
    if (owner != &cam || vehicle != cam.car || now - camera_tick > 250)
        ResetCar();
    camera_tick = now;
    owner = &cam;
    vehicle = cam.car;
    if (!free)
        engaged = false;
    if (!back && rear_turn == 0.0f)
        return;
    // Takes over a turn the first key began, at the game's eight half turns a second
    look_request = cam.look_around_want;
    cam.look_around_want = 0.0f;
    if (rear_turn == 0.0f)
    {
        rear_turn = cam.look_around;
        cam.look_around = 0.0f;
    }
    float amount = Clamp((float)fabs(rear_turn) + (back ? dt : -dt) * 8.0f, 0.0f, 1.0f);
    float side = rear_turn != 0.0f ? rear_turn : look_request;
    rear_turn = side < 0.0f ? -amount : amount;
}

// And tells the engine which camera FOVFactor is for
void C_free_camera::EndTick(G_Camera &cam)
{
    if (look_request != 0.0f)
        cam.look_around_want = look_request;
    bool gameplay = cam.camera && !IsMenu() && !cam.frozen && !cam.free_look && fabs(cam.look_around) <= .001f &&
        (cam.mode == CAMERA_P_BEHIND || cam.mode >= CAMERA_C_BEHIND_HELLBOY && cam.mode <= CAMERA_C_BEHIND3);
    LS3DGetFusion()->gameplay_camera = gameplay ? cam.camera : NULL;
}

bool C_free_camera::GetCarLook(G_Camera &cam, const S_vector &look, S_vector &orbit)
{
    if (owner != &cam || !vehicle || (dt <= 0.0f && rear_turn == 0.0f))
        return false;
    const S_fusion_settings &settings = LS3DGetFusion()->settings;
    float horizontal = (float)sqrt(look.x * look.x + look.z * look.z);
    float radius = (float)sqrt(horizontal * horizontal + look.y * look.y);
    if (!(radius >= .001f && radius < 1000000.0f))
        return false;
    float native_yaw = (float)atan2(look.x, look.z);
    float native_pitch = (float)atan2(-look.y, horizontal);
    if (rear_turn != 0.0f)
    {
        if (!cam.free_look)
            pad.TakeLook();
        float share = (float)fabs(rear_turn);
        float angle = engaged ? car_yaw + Wrap(native_yaw - car_yaw + PI) * share : native_yaw + PI * rear_turn;
        float tilt = engaged ? Mix(car_pitch, native_pitch, share) : native_pitch;
        float level = radius * (float)cos(tilt);
        orbit = S_vector(level * (float)sin(angle), -radius * (float)sin(tilt), level * (float)cos(angle));
        return true;
    }
    if (!settings.free_camera)
        return false;
    float x = 0.0f, y = 0.0f;
    if (!cam.free_look)
    {
        const S_profile_settings &profile = mafiaLoadSave.GetSettings();
        S_pad_look moved = pad.TakeLook();
        x = moved.mouse_x * profile.aiming_sensitivity_x * 3.0f + moved.stick_x * dt;
        y = moved.mouse_y * profile.aiming_sensitivity_y * 2.0f + moved.stick_y * dt;
        if (profile.mouse_inverted)
            y = -y;
    }
    if (!engaged)
    {
        car_yaw = native_yaw;
        car_pitch = native_pitch;
    }
    if (fabs(x) + fabs(y) > .00001f)
    {
        engaged = true;
        idle_time = 0.0f;
        car_yaw = Wrap(car_yaw + x);
        car_pitch = Clamp(car_pitch + y, -.15f, 1.3f);
    }
    else if (!cam.free_look)
    {
        idle_time += dt;
        // The view stays while the car stands or he aims, and goes back the shorter way round once it drives
        if (engaged && idle_time > settings.camera_return_timeout && fabs(vehicle->GetSpeed()) > .5f)
        {
            float blend = Approach(settings.camera_return_speed, dt);
            car_yaw += Wrap(native_yaw - car_yaw) * blend;
            car_pitch += (native_pitch - car_pitch) * blend;
            if (fabs(Wrap(native_yaw - car_yaw)) < .0001f && fabs(native_pitch - car_pitch) < .0001f)
                engaged = false;
        }
    }
    if (!engaged)
        return false;
    float level = radius * (float)cos(car_pitch);
    orbit = S_vector(level * (float)sin(car_yaw), -radius * (float)sin(car_pitch), level * (float)cos(car_yaw));
    return true;
}

bool C_free_camera::IsFree(C_human *actor) const
{
    return LS3DGetFusion()->settings.free_camera_on_foot && camera && player == actor &&
        actor->GetType() == ACTOR_PLAYER && camera->mode == CAMERA_P_BEHIND && !camera->car && !camera->free_look &&
        !actor->car && !actor->using_car;
}

static float Direction(C_human *actor)
{
    S_vector dir = actor->GetDir();
    return (float)atan2(dir.x, dir.z);
}

void C_free_camera::TurnView(C_player *actor, float time)
{
    const S_profile_settings &profile = mafiaLoadSave.GetSettings();
    float current = Direction(actor);
    // A script turned the player, or the view was the game's until now: it starts behind him
    if (weight == 0.0f || fabs(Wrap(current - actor_yaw)) > .35f)
    {
        yaw = current;
        returning = false;
    }
    actor_yaw = current;
    float x = pad.look.mouse_x * profile.aiming_sensitivity_x * 5.0f + pad.look.stick_x * time;
    float y = pad.look.mouse_y * profile.aiming_sensitivity_y + pad.look.stick_y * time / PI;
    yaw = Wrap(yaw + x);
    actor->tilt = Clamp(actor->tilt + (profile.mouse_inverted ? -y : y), .1f, .85f);
    if (fabs(x) > .001f)
        returning = false;
    if (returning)
    {
        float rest = Wrap(current - yaw);
        yaw = Wrap(yaw + rest * Approach(10.0f, time));
        returning = fabs(rest) > .01f;
    }
}

bool C_free_camera::Steer(C_player *actor, uint elapsed, float *values, float *pressed)
{
    if (!IsFree(actor) || IsMenu())
    {
        shoulder = 0.0f;
        follow = 0.0f;
        steering = shot_waiting = locked = facing = false;
        return false;
    }
    float time = (elapsed < 83 ? elapsed : 83) * .001f;
    if (pressed[CTRL_CAMERA] != 0.0f)
        returning = true;
    TurnView(actor, time);

    int weapon = actor->weapon_kind;
    bool firearm = weapon == WEAPON_KIND_PISTOL || weapon == WEAPON_KIND_RIFLE || weapon == WEAPON_KIND_SMG;
    bool thrown = weapon == WEAPON_KIND_THROWN;
    bool fire = values[CTRL_FIRE] > .25f || values[CTRL_FIRE + CTRL_SECONDARY] > .25f;
    bool aim = values[CTRL_SNIPER] > .25f;
    if (firearm && aim)
    {
        if (!actor->aimed)
            actor->Do_Aimed(true);
        if (actor->aim_time < 200)
            actor->aim_time = 200;
    }
    else if (!fire && !shot_waiting && actor->aim_time > 1000)
        actor->aim_time = 1000;

    locked = aim || fire || shot_waiting || (actor->aimed && actor->aim_time > 0);
    shoulder = MoveTo(shoulder, locked && (firearm || thrown) ? 1.0f : 0.0f, time * 5.0f);

    float ahead = Larger(values[CTRL_FORWARD], values[CTRL_FORWARD + CTRL_SECONDARY]) -
        Larger(values[CTRL_BACKWARD], values[CTRL_BACKWARD + CTRL_SECONDARY]);
    float side = Larger(values[CTRL_RIGHT], values[CTRL_RIGHT + CTRL_SECONDARY]) -
        Larger(values[CTRL_LEFT], values[CTRL_LEFT + CTRL_SECONDARY]);
    float tilt = (float)sqrt(ahead * ahead + side * side);
    bool moving = tilt > .25f;
    // With a pad the view turns after a player who walks to the side, so he goes round a corner with one stick
    if (moving && pad.IsLastUsed() && !locked && !returning && pad.look.stick_x == 0.0f && pad.look.mouse_x == 0.0f)
        follow = Mix(follow, 1.3f * (tilt < 1.0f ? tilt : 1.0f) * side / tilt, Approach(6.0f, time));
    else
        follow = 0.0f;
    yaw = Wrap(yaw + follow * time);
    float heading = actor_yaw;
    if (locked)
        heading = yaw;
    else if (moving)
        heading = yaw + (float)atan2(side, ahead);
    float rest = Wrap(heading - actor_yaw);
    facing = locked && (facing || fabs(rest) < .03f);
    float limit = (locked ? 16.0f : 9.0f) * time;
    if (facing || fabs(rest) < .005f)
        turn = rest;
    else
        turn = Clamp(rest * Approach(locked ? 25.0f : 12.0f, time), -limit, limit);

    if (!locked)
    {
        for (int i = CTRL_FORWARD; i < CTRL_RIGHT + 2; i++)
        {
            values[i] = 0.0f;
            pressed[i] = 0.0f;
        }
        if (moving)
            values[CTRL_FORWARD] = 1.0f;
    }

    // A shot or a blow waits until he faces the crosshair, unless he is hit, falls or jumps meanwhile. A throw is
    // wound up on the way there
    int state = actor->action_state;
    if (facing || fabs(rest - turn) < .12f)
    {
        if (shot_waiting)
            values[CTRL_FIRE] = 1.0f;
        shot_waiting = false;
    }
    else
    {
        shot_waiting = (state == HUMAN_ACTION_STAND || state == HUMAN_ACTION_WALK || state == HUMAN_ACTION_CAR) &&
            (shot_waiting || fire);
        if (shot_waiting && thrown)
            values[CTRL_FIRE] = 1.0f;
        else
        {
            values[CTRL_FIRE] = 0.0f;
            values[CTRL_FIRE + CTRL_SECONDARY] = 0.0f;
            pressed[CTRL_FIRE] = 0.0f;
            pressed[CTRL_FIRE + CTRL_SECONDARY] = 0.0f;
        }
        pressed[CTRL_SNIPER] = 0.0f;
    }
    float relative = Wrap(yaw - actor_yaw - turn);
    head_yaw += ((fabs(relative) > 2.0f ? 0.0f : relative) - head_yaw) * Approach(8.0f, time);
    steering = true;
    return true;
}

void C_free_camera::EndSteer(C_player *actor)
{
    actor_yaw = Direction(actor);
}

void C_free_camera::LimitTarget(C_human *actor, float limit, S_vector &target)
{
    if (actor != player || !steering || facing)
        return;
    target = actor->GetPos() + S_vector(0.0f, 1.6f, 0.0f) +
        ViewDirection(actor_yaw + turn + Clamp(head_yaw, -limit, limit), actor->tilt) * 10.0f;
}

static bool Sweep(const S_vector &from, const S_vector &path, float radius, S_vector &end, S_vector &normal)
{
    end = from + path;
    return gifCollision.TestSphereB(from, path, radius, &end, &normal, DYNCOLLF_UPPER | DYNCOLLF_HUMAN,
        COLF2_SEE_THROUGH) != 0;
}

// Off the wall, but not into the next one. The smaller sphere is clear of the wall it leaves
static S_vector Lift(const S_vector &from, const S_vector &off)
{
    S_vector stop, other;
    return Sweep(from, off, .27f, stop, other) ? stop : from + off;
}

// The camera's sphere on its way, against the walls the game's camera stops at. One that touches a wall from the start
// would stay there: it is lifted off it first. The gap is what it keeps from a wall in the end
static S_vector Slide(const S_vector &from, const S_vector &path, float gap)
{
    S_vector end, normal;
    if (!Sweep(from, path, .29f, end, normal))
        return from + path;
    if ((end - from).Magnitude() < .01f)
    {
        S_vector lifted = Lift(from, normal * gap);
        if (!Sweep(lifted, path, .29f, end, normal))
            return lifted + path;
    }
    return Lift(end, normal * gap);
}

bool C_free_camera::GetFootView(G_Camera &cam, const S_vector &target, const S_vector &eye, const S_vector &view,
    float time, S_vector &place, S_vector &direction)
{
    steering = false;
    camera = NULL;
    if (cam.mode != CAMERA_P_BEHIND || !cam.player || cam.player->GetType() != ACTOR_PLAYER ||
        (!LS3DGetFusion()->settings.free_camera_on_foot && weight == 0.0f))
    {
        weight = 0.0f;
        return false;
    }
    camera = &cam;
    player = cam.player;
    bool active = IsFree(player);
    // The view also stays while a menu runs, and turns with him if a script turns him
    if (active && weight > 0.0f && IsMenu())
    {
        float current = Direction(player), change = Wrap(current - actor_yaw);
        yaw = fabs(change) > .35f ? current : Wrap(yaw + change);
        actor_yaw = current;
    }
    float native_yaw = (float)atan2(view.x, view.z);
    // The recoil lifts the view and lets it sink softly, as the game's filter does; looking around stays direct
    float recoil = ((C_player *)player)->GetRecoil() * .1f;
    if (cam.mode_changed || weight == 0.0f)
        kick = recoil;
    else
        kick += (recoil - kick) * (time * 40.0f < 1.0f ? time * 40.0f : 1.0f) * cam.params[CAMV_DIR_FILTER];
    if (cam.mode_changed)
    {
        weight = active ? 1.0f : 0.0f;
        yaw = native_yaw;
        distance = 100.0f;
    }
    else if (weight == 0.0f)
        distance = 2.0f;
    weight = MoveTo(weight, active ? 1.0f : 0.0f, time * 2.0f);
    if (weight == 0.0f)
        return false;

    float share = Smooth(weight), side = Smooth(shoulder);
    float angle = native_yaw + Wrap(yaw - native_yaw) * share;
    direction = ViewDirection(angle, cam.tilt + recoil - kick);
    float native_distance = 5.0f - 10.0f * cam.params[CAMV_P_ALONG], native_height = 5.0f * cam.params[CAMV_P_BEHIND];
    float length = Mix(native_distance, Mix(3.6f, 1.6f, side), share);
    float height = Mix(native_height, Mix(.1f, .2f, side), share), aside = .45f * side * share;
    S_vector anchor = Slide(target, S_vector(aside * (float)cos(angle), height, -aside * (float)sin(angle)), .1f);
    S_vector end = Slide(anchor, direction * -length, .03f);
    float room = (anchor - end).Dot(direction);
    if (room < 0.0f)
        room = 0.0f;
    // Towards the player quickly, away from him slowly
    if (distance > room)
    {
        distance = Mix(distance, room, Approach(20.0f, time));
        if (distance > room + .15f)
            distance = room + .15f;
    }
    else
    {
        distance = Mix(distance, length, Approach(6.0f, time));
        if (distance > room)
            distance = room;
    }
    place = anchor - direction * distance;
    // A hit can push his head into a wall, but never his body: the camera stays on its side
    S_vector inside = player->GetPos();
    inside.y = target.y;
    S_vector stop, wall;
    if (Sweep(inside, place - inside, .25f, stop, wall))
        place = stop;
    crosshair_hidden = active && !locked;
    return true;
}
