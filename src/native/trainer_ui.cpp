#include <algorithm>
#include "reticle_overlay.h"
#include "trainer_ui.h"
#include "axis_hook.h"
#include "view_offset_hook.h"
#include "camera_hook.h"

#include "runtime_config.h"
#include "mouse_look_model.h"
#include "camera_memory_model.h"
#include "camera_collision_model.h"

#include <commctrl.h>
#include <windowsx.h>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <atomic>
#include <string>
#include <vector>
#include <fstream>

#pragma comment(lib, "comctl32.lib")

namespace poe2tpc
{
// Globals owned by runtime.cpp (the pump consumes them per tick).
extern RuntimeConfig g_config;
extern void* g_camera;
extern MouseLookModel* g_mouse;
extern CollisionModel* g_collision;
extern float g_rig_yaw;
extern float g_rig_yaw_target;
extern float g_rig_elevation;
extern float g_rig_elevation_target;
extern float g_rig_radius_live;
extern float g_last_walk_angle, g_last_walk_distance;
extern float g_raw_px, g_raw_py;
extern bool g_rig_swing_enabled;
extern float g_dbg_last_pitch_delta;
extern int g_dbg_last_arb;
extern int g_dbg_last_cap;

// persistence (v88.7): ini writers live in runtime.cpp
void trainer_save_ini(const wchar_t* sec, const wchar_t* key, double v, bool is_int);
void trainer_save_locks(std::uint32_t mask);
// v90: directory holding runtime.ini (presets.ini lives beside it)
const wchar_t* trainer_config_dir() noexcept;

namespace
{

constexpr COLORREF kColBg = RGB(28, 25, 24);
constexpr COLORREF kColPanel = RGB(45, 34, 31);
constexpr COLORREF kColCtl = RGB(48, 42, 38);
constexpr COLORREF kColText = RGB(244, 235, 215);
constexpr COLORREF kColDim = RGB(196, 181, 155);
constexpr COLORREF kColGold = RGB(224, 183, 113);
constexpr COLORREF kColGoldDim = RGB(144, 109, 68);
constexpr COLORREF kColBorder = RGB(89, 74, 59);
constexpr COLORREF kColGreen = RGB(154, 207, 160);
constexpr int kLabelX = 22, kLabelW = 172, kTrackX = 196, kTrackW = 259;
constexpr int kValX = 459, kValW = 88, kLockX = 580, kLockBase = 400;
constexpr int kTitleH = 72, kWinW = 626, kWinH = 530;
constexpr int kTabFirst = 510, kResetView = 514, kPresetLabel = 515;
constexpr int kLabelBase = 600, kRowTop = 154, kRowH = 34;
constexpr const wchar_t* kTabs[] = {L"Camera", L"Controls", L"Advanced", L"Presets"};
constexpr const wchar_t* kSections[] = {
    L"Over-the-shoulder framing", L"Mouse and reticle", L"Limits and visibility", L"Your camera presets"
};
int g_page = 0;
HWND g_owner{};
struct Knob
{
    int id;
    const wchar_t* label;
    float lo, hi;      // engineering range
    int scale;         // slider units = value * scale
    int target;        // 0 live global, 1 config float, 2 mouse rate, 3 collision cfg
    int which;
    const wchar_t* sec; // v88.7 persistence: ini section
    const wchar_t* key; // v88.7 persistence: ini key
    int div;           // saved value = knob value / div
};

const Knob kKnobs[] = {
    {100, L"Camera distance", 420.0F, 2000.0F, 1, 0, 0, L"rig", L"radius", 1},
    {101, L"Camera pitch", minimum_orbit_degrees, 48.0F, 1, 0, 1, L"rig", L"elevation_deg", 1},
    {102, L"Orbit heading", -180.0F, 180.0F, 1, 0, 2, L"rig", L"yaw_deg", 1},
    {103, L"Look ahead", -500.0F, 2000.0F, 1, 1, 0, L"rig", L"target_ahead", 1},
    {104, L"Aim height", -500.0F, 500.0F, 1, 1, 1, L"rig", L"target_up", 1},
    {105, L"Pivot height", 0.0F, 600.0F, 1, 1, 2, L"rig", L"orbit_height", 1},
    {106, L"Floor clearance", 0.0F, 600.0F, 1, 1, 3, L"rig", L"ground_margin", 1},
    {107, L"Shoulder offset", -300.0F, 300.0F, 1, 1, 4, L"rig", L"shoulder_offset", 1},
    {108, L"Auto-orbit speed", 0.0F, 0.5F, 100, 1, 5, L"rig", L"swing_rate", 1},
    {109, L"Legacy blend", 0.05F, 1.0F, 100, 1, 6, L"rig", L"smooth", 1},
    {110, L"Horizontal sensitivity", 0.5F, 20.0F, 10, 2, 0, L"mouse", L"yaw_radians_per_pixel", 1000},
    {111, L"Vertical sensitivity", 0.5F, 20.0F, 10, 2, 1, L"mouse", L"pitch_radians_per_pixel", 1000},
    {112, L"Wall clearance", 0.0F, 300.0F, 1, 3, 0, L"rig", L"collision_margin", 1},
    {113, L"Wall minimum distance", 0.0F, 600.0F, 1, 3, 1, L"rig", L"collision_min_radius", 1},
    {114, L"Wall probe interval", 1.0F, 60.0F, 1, 3, 2, L"rig", L"collision_probe_every", 1},
    {115, L"Reticle shape", 0.0F, 5.0F, 1, 1, 7, L"rig", L"reticle_style", 1},
    {116, L"Reticle color", 0.0F, 6.0F, 1, 1, 8, L"rig", L"reticle_colour", 1},
    {117, L"Movement angle", -20.0F, 20.0F, 1, 1, 9, L"rig", L"move_offset_deg", 1},
    {118, L"Upward pitch limit", minimum_orbit_degrees, 48.0F, 1, 1, 10, L"rig", L"elevation_min_deg", 1},
    {119, L"Downward pitch limit", minimum_orbit_degrees, 85.0F, 1, 1, 11, L"rig", L"elevation_max_deg", 1},
    {120, L"Decoration distance", 0.0F, 5.0F, 1, 1, 12, L"culling", L"decoration_level", 1},
    {121, L"Orbit response", 0.0F, 60.0F, 1, 1, 13, L"rig", L"damp_rot", 1},
    {122, L"Terrain distance", 0.0F, 19800.0F, 1, 1, 14, L"culling", L"terrain_distance", 1},
    {123, L"Look-up reach", shortest_ground_aim, longest_ground_aim, 1, 1, 15, L"rig", L"ground_aim_reach", 1},
};
constexpr int kKnobCount = int(sizeof(kKnobs) / sizeof(kKnobs[0]));

constexpr int kChkAutoSwing = 200;
constexpr int kChkReticle = 201;
constexpr int kChkInvX = 202;
constexpr int kChkInvY = 203;
constexpr int kChkCollision = 204, kRemoveFog = 205;
constexpr int kChkLabelBase = 220;  // 220..224 label statics
constexpr int kReadout = 300;

constexpr int kBindShoulder=355, kAltCursorMode=356, kProjectileAim=357, kSwitchView=358;
bool g_listening_key{};
constexpr int kCombo = 350;
constexpr int kNameEdit = 351;
constexpr int kBtnLoad = 352;
constexpr int kBtnSave = 353;
constexpr int kBtnDelete = 354;
constexpr int kValEdit = 900;   // v90: transient numeric-entry edit over a value label
int g_edit_knob = -1;           // v90: knob index being numerically edited

HWND g_hwnd = nullptr;
HFONT g_font = nullptr;
HFONT g_font_bold = nullptr;
HFONT g_font_title = nullptr;
bool g_locked[kKnobCount] = {};
float knob_value(const Knob& k) noexcept;

void set_lock_mask(std::uint32_t mask) noexcept
{
    for (int i = 0; i < kKnobCount; ++i)
    {
        g_locked[i] = (mask >> i) & 1u ? true : false;
    }
}

std::uint32_t lock_mask() noexcept
{
    std::uint32_t m = 0;
    for (int i = 0; i < kKnobCount; ++i)
    {
        if (g_locked[i]) { m |= (1u << i); }
    }
    return m;
}

void save_knob(const Knob& k) noexcept
{
    const float v = knob_value(k);
    const bool is_int = k.id == 114;
    trainer_save_ini(k.sec, k.key, static_cast<double>(v) / static_cast<double>(k.div), is_int);
    if (k.id == 118) trainer_save_ini(L"rig", L"pitch_limit_revision", 1, true);
}

HBRUSH g_brush_bg = nullptr;   // dark panel background
HBRUSH g_brush_ctl = nullptr;  // dark control background
bool g_open = false;
std::atomic_bool g_view_switch_requested{};
unsigned g_tick_count = 0;
int g_drag_id = 0;
bool g_tp = false;             // v90: third-person status chip


// ---- v90 named presets ----
constexpr int kPresetFields = 27;
const wchar_t* const kFieldNames[kPresetFields] = {
    L"radius", L"elevation_deg", L"yaw_deg", L"target_ahead", L"target_up",
    L"orbit_height", L"ground_margin", L"shoulder_offset", L"swing_rate",
    L"smooth", L"yaw_rate", L"pitch_rate", L"coll_margin", L"coll_min",
    L"probe", L"reticle_style", L"reticle_colour", L"auto_swing", L"reticle",
    L"inv_x", L"inv_y", L"collision", L"lookup_floor", L"damp_rot", L"damp_xz",
    L"damp_y", L"culling_distance",
};
// ini section + key for persisting the non-knob extras on preset LOAD
struct ExtraKey
{
    int field;
    const wchar_t* sec;
    const wchar_t* key;
};
const ExtraKey kExtraKeys[] = {
    {17, L"rig", L"auto_swing"}, {18, L"rig", L"reticle"},
    {19, L"rig", L"invert_mouse_x"}, {20, L"rig", L"invert_mouse_y"},
    {21, L"features", L"collision"}, {22, L"rig", L"lookup_floor"},
    {23, L"rig", L"damp_rot"}, {24, L"rig", L"damp_xz"}, {25, L"rig", L"damp_y"},
};

struct PresetRec
{
    std::wstring name;
    bool built_in{};
    float f[kPresetFields] = {};
};

std::vector<PresetRec> g_presets;
wchar_t g_preset_path[MAX_PATH] = {};

float knob_value(const Knob& k) noexcept
{
    switch (k.target)
    {
    case 0: // live globals
        switch (k.which)
        {
        case 0: return g_rig_radius_live;
        case 1: return g_rig_elevation * 57.29578F;
        case 2: return g_rig_yaw_target * 57.29578F;
        default: return 0.0F;
        }
    case 1: // config floats
        switch (k.which)
        {
        case 0: return g_config.rig_target_ahead;
        case 1: return g_config.rig_target_up;
        case 2: return g_config.rig_orbit_height;
        case 3: return g_config.rig_ground_margin;
        case 4: return g_config.rig_shoulder_offset;
        case 5: return g_config.rig_swing_rate;
        case 6: return g_config.rig_smooth;
        case 7: return g_config.rig_reticle_style;
        case 8: return g_config.rig_reticle_colour;
        case 9: return g_config.rig_move_offset_deg;
        case 10: return g_config.rig_elevation_min_deg;
        case 11: return g_config.rig_elevation_max_deg;
        case 12: return g_config.decoration_level;
        case 13: return g_config.rig_damp_rot;
        case 14: return g_config.terrain_distance;
        case 15: return g_config.rig_ground_aim_reach;
        default: return 0.0F;
        }
    case 2: // mouse rates
        return k.which == 0 ? g_config.mouse.yaw_radians_per_pixel * 1000.0F
                            : g_config.mouse.pitch_radians_per_pixel * 1000.0F;
    case 3: // collision cfg
        switch (k.which)
        {
        case 0: return g_config.rig_collision_margin;
        case 1: return g_config.rig_collision_min_radius;
        case 2: return static_cast<float>(g_config.rig_collision_probe_every);
        default: return 0.0F;
        }
    default: return 0.0F;
    }
}

void knob_write(const Knob& k, float v) noexcept
{
    switch (k.target)
    {
    case 0:
        switch (k.which)
        {
        case 0: g_rig_radius_live = v; g_config.rig_radius = v; break;
        case 1:
            g_rig_elevation_target = v * 0.0174532925F;
            g_rig_elevation = g_rig_elevation_target;
            break;
        case 2: g_rig_yaw_target = v * 0.0174532925F; break;
        default: break;
        }
        break;
    case 1:
        switch (k.which)
        {
        case 0: g_config.rig_target_ahead = v; break;
        case 1: g_config.rig_target_up = v; break;
        case 2: g_config.rig_orbit_height = v; break;
        case 3: g_config.rig_ground_margin = v; break;
        case 4: g_config.rig_shoulder_offset = v; break;
        case 5: g_config.rig_swing_rate = v; break;
        case 6: g_config.rig_smooth = v; break;
        case 7: g_config.rig_reticle_style = v; reticle_set_style(static_cast<int>(v), static_cast<int>(g_config.rig_reticle_colour)); break;
        case 8: g_config.rig_reticle_colour = v; reticle_set_style(static_cast<int>(g_config.rig_reticle_style), static_cast<int>(v)); break;
        case 9: g_config.rig_move_offset_deg = v; break;
        case 10: // keep min below max: dragging min up pushes max with it
            g_config.rig_elevation_min_deg = v;
            if (g_config.rig_elevation_max_deg < v)
            {
                g_config.rig_elevation_max_deg = v;
            }
            break;
        case 11: // keep max above min
            g_config.rig_elevation_max_deg = v;
            if (g_config.rig_elevation_min_deg > v)
            {
                g_config.rig_elevation_min_deg = v;
            }
            break;
        case 12:
            g_config.decoration_level = std::round(v);
            break;
        case 13: g_config.rig_damp_rot = v; break;
        case 14: g_config.terrain_distance = std::round(v); break;
        case 15: g_config.rig_ground_aim_reach = std::round(v); break;
        default: break;
        }
        break;
    case 2:
        if (g_mouse != nullptr)
        {
            if (k.which == 0)
            {
                g_config.mouse.yaw_radians_per_pixel = v * 0.001F;
                g_mouse->set_rates(g_config.mouse.yaw_radians_per_pixel,
                                   g_config.mouse.pitch_radians_per_pixel);
            }
            else
            {
                g_config.mouse.pitch_radians_per_pixel = v * 0.001F;
                g_mouse->set_rates(g_config.mouse.yaw_radians_per_pixel,
                                   g_config.mouse.pitch_radians_per_pixel);
            }
        }
        break;
    case 3:
        switch (k.which)
        {
        case 0: g_config.rig_collision_margin = v; break;
        case 1: g_config.rig_collision_min_radius = v; break;
        case 2: g_config.rig_collision_probe_every = static_cast<std::uint32_t>(v); break;
        default: break;
        }
        break;
    default: break;
    }
}

void set_value_text(HWND label_val, const Knob& k, float v) noexcept
{
    wchar_t buf[48];
    if (k.id == 115)
    {
        static const wchar_t* const kStyles[6] = {
            L"chevron", L"diamond", L"cross", L"dot", L"ring", L"triangle"};
        const int s = v < 0 ? 0 : (v > 5 ? 5 : static_cast<int>(v + 0.5F));
        std::swprintf(buf, 48, L"%s", kStyles[s]);
        SetWindowTextW(label_val, buf);
        return;
    }
    if (k.id == 122 && v == 0.0F) { SetWindowTextW(label_val,L"Map default"); return; }
    if (k.id == 120) {
        constexpr const wchar_t* names[]={L"Game",L"+2 tiles",L"+3 tiles",L"+4 tiles",L"+5 tiles",L"+15 tiles"};
        SetWindowTextW(label_val,names[std::clamp(static_cast<int>(std::lround(v)),0,5)]);
        return;
    }
    if (k.id == 116)
    {
        static const wchar_t* const kCols[7] = {
            L"white", L"cyan", L"yellow", L"green", L"red", L"orange", L"magenta"};
        const int s = v < 0 ? 0 : (v > 6 ? 6 : static_cast<int>(v + 0.5F));
        std::swprintf(buf, 48, L"%s", kCols[s]);
        SetWindowTextW(label_val, buf);
        return;
    }
    if (k.scale == 100)
    {
        std::swprintf(buf, 48, L"%.2f", v);
    }
    else if (k.id >= 100 && k.id <= 102)
    {
        std::swprintf(buf, 48, L"%.0f", v);
    }
    else
    {
        std::swprintf(buf, 48, L"%.1f", v);
    }
    SetWindowTextW(label_val, buf);
}

void sync_all_sliders() noexcept
{
    if (g_hwnd == nullptr) { return; }
    for (int i = 0; i < kKnobCount; ++i)
    {
        const Knob& k = kKnobs[i];
        const float v = knob_value(k);
        HWND tr = GetDlgItem(g_hwnd, k.id);
        HWND vt = GetDlgItem(g_hwnd, k.id + 1000);
        if (tr != nullptr)
        {
            int pos = static_cast<int>((v - k.lo) * k.scale);
            pos = pos < 0 ? 0 : pos;
            int mx = static_cast<int>((k.hi - k.lo) * k.scale);
            if (pos > mx) { pos = mx; }
            SendMessageW(tr, TBM_SETRANGE, 0, MAKELPARAM(0, mx));
            SendMessageW(tr, TBM_SETPOS, TRUE, pos);
        }
        if (vt != nullptr) { set_value_text(vt, k, v); }
    }
    auto set_chk = [&](int id, bool on)
    {
        HWND c = GetDlgItem(g_hwnd, id);
        if (c != nullptr) { SendMessageW(c, BM_SETCHECK, on ? BST_CHECKED : BST_UNCHECKED, 0); }
    };
    set_chk(kChkAutoSwing, g_config.rig_auto_swing);
    set_chk(kChkReticle, g_config.rig_reticle);
    set_chk(kChkInvX, g_config.rig_invert_mouse_x);
    set_chk(kChkInvY, g_config.rig_invert_mouse_y);
    set_chk(kChkCollision, g_config.collision_enabled);
    set_chk(kRemoveFog, g_config.remove_fog);
}

// ---- v90 preset engine ----
std::wstring preset_file_path() noexcept
{
    if (g_preset_path[0] != 0) { return g_preset_path; }
    std::wstring dir = trainer_config_dir();
    if (dir.empty()) { dir = L".\\"; }
    std::wstring p = dir;
    if (!p.empty() && (p.back() != L'\\' && p.back() != L'/')) { p += L'\\'; }
    p += L"presets.ini";
    wcsncpy(g_preset_path, p.c_str(), MAX_PATH - 1);
    return g_preset_path;
}

void capture_current(PresetRec& p) noexcept
{
    p.f[0] = g_rig_radius_live;
    p.f[1] = g_rig_elevation * 57.29578F;
    p.f[2] = g_rig_yaw_target * 57.29578F;
    p.f[3] = g_config.rig_target_ahead;
    p.f[4] = g_config.rig_target_up;
    p.f[5] = g_config.rig_orbit_height;
    p.f[6] = g_config.rig_ground_margin;
    p.f[7] = g_config.rig_shoulder_offset;
    p.f[8] = g_config.rig_swing_rate;
    p.f[9] = g_config.rig_smooth;
    p.f[10] = g_config.mouse.yaw_radians_per_pixel * 1000.0F;
    p.f[11] = g_config.mouse.pitch_radians_per_pixel * 1000.0F;
    p.f[12] = g_config.rig_collision_margin;
    p.f[13] = g_config.rig_collision_min_radius;
    p.f[14] = static_cast<float>(g_config.rig_collision_probe_every);
    p.f[15] = g_config.rig_reticle_style;
    p.f[16] = g_config.rig_reticle_colour;
    p.f[17] = g_config.rig_auto_swing ? 1.0F : 0.0F;
    p.f[18] = g_config.rig_reticle ? 1.0F : 0.0F;
    p.f[19] = g_config.rig_invert_mouse_x ? 1.0F : 0.0F;
    p.f[20] = g_config.rig_invert_mouse_y ? 1.0F : 0.0F;
    p.f[21] = g_config.collision_enabled ? 1.0F : 0.0F;
    p.f[22] = g_config.rig_lookup_floor;
    p.f[23] = g_config.rig_damp_rot;
    p.f[24] = g_config.rig_damp_xz;
    p.f[25] = g_config.rig_damp_y;
    p.f[26] = g_config.culling_distance;
}

void apply_preset(const PresetRec& p, bool persist) noexcept
{
    g_rig_radius_live = p.f[0];
    g_config.rig_radius = p.f[0];
    g_rig_elevation_target = p.f[1] * 0.0174532925F;
    g_rig_elevation = g_rig_elevation_target;
    g_rig_yaw_target = p.f[2] * 0.0174532925F;
    g_config.rig_target_ahead = p.f[3];
    g_config.rig_target_up = p.f[4];
    g_config.rig_orbit_height = p.f[5];
    g_config.rig_ground_margin = p.f[6];
    g_config.rig_shoulder_offset = p.f[7];
    g_config.rig_swing_rate = p.f[8];
    g_rig_swing_enabled = p.f[8] > 0.0F;
    g_config.rig_smooth = p.f[9];
    g_config.mouse.yaw_radians_per_pixel = p.f[10] * 0.001F;
    g_config.mouse.pitch_radians_per_pixel = p.f[11] * 0.001F;
    if (g_mouse != nullptr)
    {
        g_mouse->set_rates(g_config.mouse.yaw_radians_per_pixel, g_config.mouse.pitch_radians_per_pixel);
    }
    g_config.rig_collision_margin = p.f[12];
    g_config.rig_collision_min_radius = p.f[13];
    g_config.rig_collision_probe_every = static_cast<std::uint32_t>(p.f[14]);
    g_config.rig_reticle_style = p.f[15];
    g_config.rig_reticle_colour = p.f[16];
    reticle_set_style(static_cast<int>(p.f[15]), static_cast<int>(p.f[16]));
    g_config.rig_auto_swing = p.f[17] > 0.5F;
    g_rig_swing_enabled = g_config.rig_auto_swing;
    g_config.rig_reticle = p.f[18] > 0.5F;
    g_config.rig_invert_mouse_x = p.f[19] > 0.5F;
    g_config.rig_invert_mouse_y = p.f[20] > 0.5F;
    g_config.collision_enabled = p.f[21] > 0.5F;
    g_config.rig_lookup_floor = p.f[22];
    g_config.rig_damp_rot = p.f[23];
    g_config.rig_damp_xz = p.f[24];
    g_config.rig_damp_y = p.f[25];
    if (p.f[26] >= 1.0F && p.f[26] <= 4096.0F) { g_config.culling_distance = p.f[26]; }
    if (persist)
    {
        for (int i = 0; i < kKnobCount; ++i)
        {
            save_knob(kKnobs[i]);
        }
        for (const ExtraKey& ek : kExtraKeys)
        {
            // bools must stay integer-formatted in the ini: the strict parser's
            // get_u32 requires a full-string integer parse ("1.000000" rejects).
            const bool is_int = ek.field >= 17 && ek.field <= 21;
            trainer_save_ini(ek.sec, ek.key, static_cast<double>(p.f[ek.field]), is_int);
        }
    }
    sync_all_sliders();
}

bool load_presets_file() noexcept
{
    g_presets.clear();
    const std::wstring path = preset_file_path();
    std::wifstream in(path);
    if (!in.good()) { return false; }
    std::wstring line;
    PresetRec cur;
    bool in_sec = false;
    while (std::getline(in, line))
    {
        if (!line.empty() && line.back() == L'\r') { line.pop_back(); }
        if (line.empty()) { continue; }
        if (line[0] == L'[')
        {
            if (in_sec && !cur.name.empty()) { g_presets.push_back(cur); }
            cur = PresetRec{};
            const size_t close = line.find(L']');
            if (close != std::wstring::npos && close > 1)
            {
                cur.name = line.substr(1, close - 1);
                in_sec = true;
            }
            else
            {
                in_sec = false;
            }
            continue;
        }
        if (!in_sec) { continue; }
        const size_t eq = line.find(L'=');
        if (eq == std::wstring::npos) { continue; }
        const std::wstring key = line.substr(0, eq);
        for (int i = 0; i < kPresetFields; ++i)
        {
            if (key == kFieldNames[i])
            {
                cur.f[i] = static_cast<float>(std::wcstod(line.c_str() + eq + 1, nullptr));
                break;
            }
        }
    }
    if (in_sec && !cur.name.empty()) { g_presets.push_back(cur); }
    return !g_presets.empty();
}

void save_presets_file() noexcept
{
    const std::wstring path = preset_file_path();
    std::wofstream o(path, std::ios::trunc);
    if (!o.good()) { return; }
    o << L"; Poe2Tpc named camera presets (trainer-owned; edit from the F10 panel)\n";
    for (const PresetRec& p : g_presets)
    {
        if (p.built_in) continue;
        o << L"[" << p.name << L"]\n";
        for (int i = 0; i < kPresetFields; ++i)
        {
            wchar_t buf[64];
            std::swprintf(buf, 64, L"%s=%.6f\n", kFieldNames[i], static_cast<double>(p.f[i]));
            o << buf;
        }
        o << L"\n";
    }
}

void add_view_presets()
{
    struct View { const wchar_t* name; float radius, pitch, ahead, rise, pivot, shoulder; };
    static constexpr View views[]{
        {L"Right shoulder - standard",1021,9,260,33,169,62},
        {L"Left shoulder - standard",1021,9,260,33,169,-62},
        {L"Right shoulder - close",790,12,245,28,160,62},
        {L"Left shoulder - close",790,12,245,28,160,-62},
        {L"Right shoulder - wide",1430,16,275,32,184,76},
        {L"Left shoulder - wide",1430,16,275,32,184,-76},
        {L"Centered follow",1090,12,270,32,168,0},
        {L"Low cinematic",1250,3,360,16,190,44},
        {L"High exploration",1610,32,205,25,178,38},
        {L"Tactical overhead",1780,45,95,10,148,0}
    };
    std::vector<PresetRec> all;
    for(const View& view:views) {
        PresetRec preset{};
        preset.built_in=true; preset.name=view.name;
        preset.f[0]=view.radius; preset.f[1]=view.pitch; preset.f[3]=view.ahead;
        preset.f[4]=view.rise; preset.f[5]=view.pivot; preset.f[7]=view.shoulder;
        all.push_back(preset);
    }
    all.insert(all.end(),g_presets.begin(),g_presets.end());
    g_presets.swap(all);
}

void rebuild_combo() noexcept
{
    HWND cb = GetDlgItem(g_hwnd, kCombo);
    if (cb == nullptr) { return; }
    SendMessageW(cb, CB_RESETCONTENT, 0, 0);
    for (const PresetRec& p : g_presets)
    {
        SendMessageW(cb, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(p.name.c_str()));
    }
    if (!g_presets.empty()) { SendMessageW(cb, CB_SETCURSEL, 0, 0); }
}

int selected_preset_index() noexcept
{
    HWND cb = GetDlgItem(g_hwnd, kCombo);
    if (cb == nullptr) { return -1; }
    const LRESULT sel = SendMessageW(cb, CB_GETCURSEL, 0, 0);
    return sel == CB_ERR ? -1 : static_cast<int>(sel);
}

void activate_preset(HWND h, int sel) noexcept
{
    if (sel == 1) // LOAD
    {
        const int idx = selected_preset_index();
        if (idx >= 0 && idx < static_cast<int>(g_presets.size()))
        {
            // v90: an explicit LOAD applies everything, locks included —
            // the user asked to return to this state.
            if(g_presets[idx].built_in) {
                for(int i:{0,1,3,4,5,7}) { knob_write(kKnobs[i],g_presets[idx].f[i]); save_knob(kKnobs[i]); }
                sync_all_sliders();
            } else apply_preset(g_presets[idx], true);
            poe2tpc_trace("preset loaded");
        }
    }
    else if (sel == 2) // SAVE
    {
        wchar_t namebuf[128] = {};
        HWND ne = GetDlgItem(h, kNameEdit);
        if (ne != nullptr) { GetWindowTextW(ne, namebuf, 127); }
        std::wstring name = namebuf;
        if (name.empty())
        {
            const int idx = selected_preset_index();
            if (idx >= 0 && idx < static_cast<int>(g_presets.size())) { name = g_presets[idx].name; }
        }
        if (name.empty()) { name = L"Preset"; }
        if (name.find_first_of(L"[]\r\n") != std::wstring::npos) { MessageBeep(MB_ICONWARNING); return; }
        PresetRec rec;
        rec.name = name;
        capture_current(rec);
        bool found = false;
        for (PresetRec& p : g_presets)
        {
            if (p.name == name) { if(p.built_in) { SetDlgItemTextW(h,kNameEdit,(name+L" custom").c_str()); SetFocus(ne); return; } p = rec; found = true; break; }
        }
        if (!found) { g_presets.push_back(rec); }
        save_presets_file();
        rebuild_combo();
        HWND cb = GetDlgItem(h, kCombo);
        for (int i = 0; i < static_cast<int>(g_presets.size()); ++i)
        {
            if (g_presets[i].name == name)
            {
                SendMessageW(cb, CB_SETCURSEL, i, 0);
                break;
            }
        }
        poe2tpc_trace("preset saved");
    }
    else if (sel == 3) // DELETE
    {
        const int idx = selected_preset_index();
        if (idx >= 0 && idx < static_cast<int>(g_presets.size()))
        {
            if(g_presets[idx].built_in) return;
            g_presets.erase(g_presets.begin() + idx);
            save_presets_file();
            rebuild_combo();
        }
    }
}

void fill(HDC dc, RECT rect, COLORREF color) noexcept
{
    SetDCBrushColor(dc, color);
    FillRect(dc, &rect, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
}

void line(HDC dc, int x, int y, int x2, int y2, COLORREF color) noexcept
{
    auto old = SelectObject(dc, GetStockObject(DC_PEN));
    SetDCPenColor(dc, color);
    MoveToEx(dc, x, y, nullptr);
    LineTo(dc, x2, y2);
    SelectObject(dc, old);
}

void caption(HDC dc, const wchar_t* value, RECT rect, HFONT font, COLORREF color, UINT alignment = DT_LEFT) noexcept
{
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, color);
    SelectObject(dc, font);
    DrawTextW(dc, value, -1, &rect, alignment | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
}

void draw_compass(HDC dc, int x, int y) noexcept
{
    const auto pen = SelectObject(dc, GetStockObject(DC_PEN));
    const auto brush = SelectObject(dc, GetStockObject(NULL_BRUSH));
    SetDCPenColor(dc, kColGoldDim);
    Ellipse(dc, x - 17, y - 17, x + 18, y + 18);
    POINT points[] = {{x,y-26},{x+6,y-7},{x+20,y},{x+6,y+6},{x,y+26},{x-6,y+6},{x-20,y},{x-6,y-7},{x,y-26}};
    SetDCPenColor(dc, kColGold);
    Polyline(dc, points, 9);
    POINT jewel[] = {{x,y-10},{x+5,y},{x,y+10},{x-5,y}};
    SelectObject(dc, GetStockObject(DC_BRUSH));
    SetDCBrushColor(dc, RGB(143,61,48));
    Polygon(dc, jewel, 4);
    SelectObject(dc, brush);
    SelectObject(dc, pen);
}

void paint_panel(HDC dc, int w, int height) noexcept
{
    fill(dc, {0,0,w,height}, kColBg);
    fill(dc, {0,0,w,kTitleH}, kColPanel);
    line(dc, 0, kTitleH-2, w, kTitleH-2, kColGoldDim);
    draw_compass(dc, 43, 35);
    caption(dc, L"PATH OF EXILE 2", {81,6,350,27}, g_font_bold, kColGold);
    caption(dc, L"Third-person camera", {79,25,400,65}, g_font_title, kColText);
    caption(dc, g_tp ? L"Third person active" : L"Native camera", {408,18,w-22,55}, g_font, g_tp ? kColGreen : kColDim, DT_RIGHT);
    caption(dc, kSections[g_page], {kLabelX,110,480,145}, g_font_bold, kColGold);
    if (g_page < 3)
        caption(dc, L"Lock", {kLockX-14,111,w-12,145}, g_font, kColDim, DT_CENTER);
    line(dc, kLabelX, 145, w-20, 145, kColBorder);
    if (g_page == 0)
        caption(dc,g_config.rig_projectile_aim ? L"Turn projectile aim off for precise ground-targeted spells."
                                               : L"Turn on distant projectile aim for forward-firing skills.",
                {22,414,w-20,443},g_font,kColDim);
    if (g_page == 2)
        caption(dc, L"Scenery distance and fog settings apply on the next launch.",
                {22,451,w-20,481},g_font,kColDim);
    if (g_page == 3) {
        caption(dc,L"Saved views", {22,154,240,181},g_font,kColDim);
        caption(dc,L"Preset name", {22,247,240,276},g_font,kColDim);
        caption(dc,L"Save stores the current camera settings under the name above.",{22,346,w-19,380},g_font,kColDim);
    }
    line(dc, 22, height-39, w-22, height-39, kColBorder);
    caption(dc,L"F8  Camera mode       F10  Close       Alt  Free cursor", {22,height-36,w-20,height-5},g_font,kColDim);
}

void layout_page(HWND h) noexcept
{
    constexpr int rows[][10] = {
        {0,7,1,2,5,3,4,23,-1}, {10,11,21,8,17,15,16,-1,-1},
        {22,20,18,19,6,9,12,13,14,-1}, {-1,-1,-1,-1,-1,-1,-1,-1,-1}
    };
    for (int i=0;i<kKnobCount;++i) {
        int row=0;
        while (rows[g_page][row] >= 0 && rows[g_page][row] != i) ++row;
        const bool visible = rows[g_page][row] == i;
        const int spacing = g_page==2 ? 30 : (g_page==0 ? 32 : kRowH);
        const int y = kRowTop + spacing*row;
        const bool depth = i>=12 && i<=14;
        const bool active = 
                            !(i==9 && g_config.rig_damp_rot>0) && !(depth && !g_config.collision_enabled);
        struct Cell {int id, x, width, dy, height;};
        const Cell cells[] = {{kLabelBase+i,kLabelX,kLabelW,1,25},{100+i,kTrackX,kTrackW,0,25},
                              {1100+i,kValX,kValW,1,25},{kLockBase+i,kLockX,22,1,23}};
        for (const auto& c : cells) {
            HWND ctl = GetDlgItem(h,c.id);
            if (visible) {
                SetWindowPos(ctl,nullptr,c.x,y+c.dy,c.width,c.height,SWP_NOZORDER | SWP_NOACTIVATE);
                EnableWindow(ctl,active);
            }
            ShowWindow(ctl,visible ? SW_SHOWNA : SW_HIDE);
        }
    }
    for (int i=0;i<6;++i) {
        bool visible = (g_page==1 && i<4) || (g_page==2 && (i==5 || (i==4 && g_config.collision_enabled)));
        int x = 22+((i%2)*297), y = (g_page==1 ? 408+(i/2)*32 : 426);
        SetWindowPos(GetDlgItem(h,200+i),nullptr,x,y,20,24,SWP_NOZORDER | SWP_NOACTIVATE);
        SetWindowPos(GetDlgItem(h,220+i),nullptr,x+24,y,245,24,SWP_NOZORDER | SWP_NOACTIVATE);
        ShowWindow(GetDlgItem(h,200+i),visible?SW_SHOWNA:SW_HIDE);
        ShowWindow(GetDlgItem(h,220+i),visible?SW_SHOWNA:SW_HIDE);
    }
    for (int id : {kCombo,kNameEdit,kBtnLoad,kBtnSave,kBtnDelete})
        ShowWindow(GetDlgItem(h,id),g_page==3?SW_SHOWNA:SW_HIDE);
    ShowWindow(GetDlgItem(h,kBindShoulder),g_page==1 ? SW_SHOWNA : SW_HIDE);
    SetDlgItemTextW(h,kAltCursorMode,g_config.alt_cursor_toggle ? L"Left Alt cursor: Toggle" : L"Left Alt cursor: Hold");
    ShowWindow(GetDlgItem(h,kAltCursorMode),g_page==1 ? SW_SHOWNA : SW_HIDE);
    ShowWindow(GetDlgItem(h,kResetView), g_page==0 ? SW_SHOWNA : SW_HIDE);
    SetDlgItemTextW(h,kProjectileAim,g_config.rig_projectile_aim ? L"Distant projectile aim: On" : L"Distant projectile aim: Off");
    ShowWindow(GetDlgItem(h,kProjectileAim), g_page==0 ? SW_SHOWNA : SW_HIDE);
    ShowWindow(GetDlgItem(h,kSwitchView), g_page==0 ? SW_SHOWNA : SW_HIDE);
    RedrawWindow(h,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);
}

// ---- v90 numeric entry: click a value label, type the exact number ----
LRESULT CALLBACK val_edit_proc(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) noexcept
{
    if (m == WM_KEYDOWN && w == VK_RETURN)
    {
        SetFocus(GetParent(h)); // triggers EN_KILLFOCUS -> commit
        return 0;
    }
    if (m == WM_KEYDOWN && w == VK_ESCAPE)
    {
        SetWindowTextW(h, L"");
        SetFocus(GetParent(h)); // empty text cancels the commit
        return 0;
    }
    return DefSubclassProc(h, m, w, l);
}

void shoulder_key_caption(HWND button)
{
    wchar_t name[48]{};
    const auto vk=g_config.swap_shoulder_key;
    if (vk) GetKeyNameTextW(static_cast<LONG>(MapVirtualKeyW(vk,MAPVK_VK_TO_VSC)<<16),name,48);
    std::wstring label=L"Swap shoulder key   ";
    label+=vk ? (name[0]?name:L"Key") : L"Unbound";
    SetWindowTextW(button,label.c_str());
}
LRESULT CALLBACK shoulder_key_proc(HWND button,UINT m,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR)
{
    if(g_listening_key && (m==WM_KEYDOWN || m==WM_SYSKEYDOWN)) {
        const auto vk=static_cast<unsigned>(w);
        if(vk==VK_ESCAPE) { g_listening_key=false; shoulder_key_caption(button); return 0; }
        if(vk==VK_SHIFT || vk==VK_CONTROL || vk==VK_MENU || vk==VK_LWIN || vk==VK_RWIN) return 0;
        if(vk==g_config.toggle_key || vk==g_config.trainer_key || vk==g_config.shoulder_key ||
           vk==g_config.preset1_key || vk==g_config.preset2_key || vk==g_config.preset3_key ||
           vk=='W' || vk=='A' || vk=='S' || vk=='D') { SetWindowTextW(button,L"Already used - choose another key"); return 0; }
        g_config.swap_shoulder_key=vk==VK_BACK ? 0 : vk;
        trainer_save_ini(L"hotkeys",L"swap_shoulder",g_config.swap_shoulder_key,true);
        g_listening_key=false; shoulder_key_caption(button); SetFocus(GetParent(button));
        return 0;
    }
    if(m==WM_KILLFOCUS && g_listening_key) { g_listening_key=false; shoulder_key_caption(button); }
    return DefSubclassProc(button,m,w,l);
}

void commit_val_edit(HWND dlg) noexcept
{
    HWND ed = GetDlgItem(dlg, kValEdit);
    if (ed == nullptr || g_edit_knob < 0) { return; }
    wchar_t buf[64] = {};
    GetWindowTextW(ed, buf, 63);
    const int ki = g_edit_knob;
    g_edit_knob = -1;
    DestroyWindow(ed);
    if (ki < 0 || ki >= kKnobCount) { return; }
    const Knob& k = kKnobs[ki];
    const wchar_t* end = nullptr;
    const float v = static_cast<float>(std::wcstod(buf, const_cast<wchar_t**>(&end)));
    while (end && iswspace(*end)) { ++end; }
    if (end == buf || !end || *end || !std::isfinite(v) || !buf[0]) { return; } // garbage or empty: keep the old value
    const float cv = v < k.lo ? k.lo : (v > k.hi ? k.hi : v);
    knob_write(k, cv);
    save_knob(k); // numeric edits persist like slider releases
    HWND vt = GetDlgItem(dlg, k.id + 1000);
    if (vt != nullptr) { set_value_text(vt, k, cv); }
    sync_all_sliders();
    poe2tpc_trace("numeric value committed");
}

void begin_val_edit(HWND dlg, int ki) noexcept
{
    if (ki < 0 || ki >= kKnobCount) { return; }
    const Knob& k = kKnobs[ki];
    HWND vt = GetDlgItem(dlg, k.id + 1000);
    if (vt == nullptr) { return; }
    RECT r{};
    GetWindowRect(vt, &r);
    MapWindowPoints(HWND_DESKTOP, dlg, reinterpret_cast<POINT*>(&r), 2);
    HWND ed = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                              r.left, r.top, r.right - r.left, r.bottom - r.top, dlg,
                              reinterpret_cast<HMENU>(static_cast<INT_PTR>(kValEdit)),
                              GetModuleHandleW(nullptr), nullptr);
    if (ed == nullptr) { return; }
    SendMessageW(ed, WM_SETFONT, (WPARAM)g_font, TRUE);
    SetWindowSubclass(ed, val_edit_proc, 1, 0);
    wchar_t buf[48] = {};
    const float v = knob_value(k);
    if (k.scale == 100)
    {
        std::swprintf(buf, 48, L"%.3f", v);
    }
    else
    {
        std::swprintf(buf, 48, L"%.2f", v);
    }
    SetWindowTextW(ed, buf);
    g_edit_knob = ki;
    SetFocus(ed);
    SendMessageW(ed, EM_SETSEL, 0, -1);
}

LRESULT CALLBACK wnd_proc(HWND h, UINT msg, WPARAM w, LPARAM l) noexcept
{
    switch (msg)
    {
    case WM_SETCURSOR:
        if (LOWORD(l) == HTCLIENT)
        {
            wchar_t klass[32]{};
            GetClassNameW(reinterpret_cast<HWND>(w), klass, 32);
            const bool editing = _wcsicmp(klass, L"Edit") == 0;
            SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(editing ? 32513 : 32512)));
            return TRUE;
        }
        break;
    case WM_PAINT:
    {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(h, &ps);
        RECT cl{};
        GetClientRect(h, &cl);
        paint_panel(dc, cl.right, cl.bottom);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_DRAWITEM:
    {
        const DRAWITEMSTRUCT* di = reinterpret_cast<const DRAWITEMSTRUCT*>(l);
        if (di == nullptr || (di->CtlType != ODT_BUTTON)) { break; }
        const int id = static_cast<int>(di->CtlID);
        const bool tab = id >= kTabFirst && id < kTabFirst + 4;
        const bool selected = (tab && id-kTabFirst == g_page) || (di->itemState & ODS_SELECTED);
        wchar_t label[64]{};
        GetWindowTextW(di->hwndItem,label,64);
        RECT r = di->rcItem;
        fill(di->hDC,r,selected ? kColPanel : (tab ? kColBg : kColCtl));
        line(di->hDC,r.left,r.bottom-2,r.right,r.bottom-2,selected ? kColGold : kColBorder);
        caption(di->hDC,label,r,g_font_bold,selected ? kColGold : kColText,DT_CENTER);
        if (di->itemState & ODS_FOCUS) { InflateRect(&r,-3,-3); DrawFocusRect(di->hDC,&r); }
        return TRUE;
    }
    case WM_NOTIFY:
    {
        const auto* note=reinterpret_cast<NMCUSTOMDRAW*>(l);
        if (!note || note->hdr.code!=NM_CUSTOMDRAW || note->hdr.idFrom<100 || note->hdr.idFrom>=100+kKnobCount) break;
        if (note->dwDrawStage==CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
        if (note->dwDrawStage!=CDDS_ITEMPREPAINT) break;
        const RECT r=note->rc;
        if (note->dwItemSpec==TBCD_CHANNEL) {
            const int y=(r.top+r.bottom)/2;
            fill(note->hdc,{r.left,y-1,r.right,y+2},kColBorder);
            RECT thumb{};
            SendMessageW(note->hdr.hwndFrom,TBM_GETTHUMBRECT,0,reinterpret_cast<LPARAM>(&thumb));
            fill(note->hdc,{r.left,y-1,(thumb.left+thumb.right)/2,y+2}, IsWindowEnabled(note->hdr.hwndFrom)?kColGoldDim:kColBorder);
            return CDRF_SKIPDEFAULT;
        }
        if (note->dwItemSpec==TBCD_THUMB) {
            const int x=(r.left+r.right)/2, y=(r.top+r.bottom)/2;
            POINT v[]={{x,y-6},{x+5,y},{x,y+6},{x-5,y}};
            auto pen=SelectObject(note->hdc,GetStockObject(DC_PEN));
            auto brush=SelectObject(note->hdc,GetStockObject(DC_BRUSH));
            SetDCPenColor(note->hdc,kColBorder);
            SetDCBrushColor(note->hdc,IsWindowEnabled(note->hdr.hwndFrom)?kColGold:kColBorder);
            Polygon(note->hdc,v,4);
            SelectObject(note->hdc,brush);SelectObject(note->hdc,pen);
            return CDRF_SKIPDEFAULT;
        }
        break;
    }
    case WM_HSCROLL:
    {
        const HWND tr = (HWND)l;
        if (tr == nullptr) { break; }
        const int id = GetDlgCtrlID(tr);
        const Knob* k = nullptr;
        for (int i = 0; i < kKnobCount; ++i)
        {
            if (kKnobs[i].id == id) { k = &kKnobs[i]; break; }
        }
        if (k == nullptr) { break; }
        int pos = static_cast<int>(SendMessageW(tr, TBM_GETPOS, 0, 0));
        if (LOWORD(w) == TB_THUMBPOSITION || LOWORD(w) == TB_THUMBTRACK)
        {
            g_drag_id = id;
        }
        const float v = k->lo + static_cast<float>(pos) / static_cast<float>(k->scale);
        knob_write(*k, v);
        HWND vt = GetDlgItem(h, id + 1000);
        if (vt != nullptr) { set_value_text(vt, *k, v); }
        if (id == 121 && LOWORD(w) == TB_ENDTRACK) layout_page(h);
        if (LOWORD(w) == TB_ENDTRACK)
        {
            g_drag_id = 0;
            save_knob(*k);  // v88.7: trainer edits persist through games
        }
        return 0;
    }
    case WM_COMMAND:
    {
        const int id = LOWORD(w);
        if (id>=kTabFirst && id<kTabFirst+4) {
            if (g_edit_knob>=0) commit_val_edit(h);
            g_page=id-kTabFirst;
            layout_page(h);
            return 0;
        }
        if (id>=kBtnLoad && id<=kBtnDelete) { activate_preset(h,id-kBtnLoad+1); return 0; }
        if (id>=kChkLabelBase && id<kChkLabelBase+6 && HIWORD(w)==STN_CLICKED) {
            SendMessageW(GetDlgItem(h,kChkAutoSwing+id-kChkLabelBase),BM_CLICK,0,0);
            return 0;
        }
        switch (id)
        {
        case kSwitchView:
            g_view_switch_requested.store(true,std::memory_order_relaxed);
            SendMessageW(h,WM_CLOSE,0,0);
            return 0;
        case kProjectileAim:
            g_config.rig_projectile_aim = !g_config.rig_projectile_aim;
            trainer_save_ini(L"rig",L"projectile_aim",g_config.rig_projectile_aim ? 1 : 0,true);
            layout_page(h);
            return 0;
        case kAltCursorMode:
            g_config.alt_cursor_toggle = !g_config.alt_cursor_toggle;
            trainer_save_ini(L"mouse",L"alt_cursor_toggle",g_config.alt_cursor_toggle ? 1 : 0,true);
            layout_page(h);
            return 0;
        case kBindShoulder: {
            HWND b=GetDlgItem(h,kBindShoulder); SetFocus(b); g_listening_key=true;
            SetWindowTextW(b,L"Press a key   |   Esc cancels"); return 0;
        }
        case kResetView: {
            const float home[] = {1021,9,0,260,33,169,0,62};
            for (int i=0;i<8;++i) {
                if (g_locked[i]) continue;
                knob_write(kKnobs[i],home[i]);
                save_knob(kKnobs[i]);
            }
            sync_all_sliders();
            return 0;
        }
        case kChkAutoSwing:
            g_config.rig_auto_swing = (SendMessageW(GetDlgItem(h, id), BM_GETCHECK, 0, 0) == BST_CHECKED);
            g_rig_swing_enabled = g_config.rig_auto_swing;
            trainer_save_ini(L"rig", L"auto_swing", g_config.rig_auto_swing ? 1 : 0, true);
            return 0;
        case kChkReticle:
            g_config.rig_reticle = (SendMessageW(GetDlgItem(h, id), BM_GETCHECK, 0, 0) == BST_CHECKED);
            trainer_save_ini(L"rig", L"reticle", g_config.rig_reticle ? 1 : 0, true);
            return 0;
        case kChkInvX:
            g_config.rig_invert_mouse_x = (SendMessageW(GetDlgItem(h, id), BM_GETCHECK, 0, 0) == BST_CHECKED);
            trainer_save_ini(L"rig", L"invert_mouse_x", g_config.rig_invert_mouse_x ? 1 : 0, true);
            return 0;
        case kChkInvY:
            g_config.rig_invert_mouse_y = (SendMessageW(GetDlgItem(h, id), BM_GETCHECK, 0, 0) == BST_CHECKED);
            trainer_save_ini(L"rig", L"invert_mouse_y", g_config.rig_invert_mouse_y ? 1 : 0, true);
            return 0;
        case kRemoveFog:
            g_config.remove_fog = SendMessageW(GetDlgItem(h,id),BM_GETCHECK,0,0)==BST_CHECKED;
            trainer_save_ini(L"culling",L"remove_fog",g_config.remove_fog ? 1 : 0,true);
            break;
        case kChkCollision:
            g_config.collision_enabled = (SendMessageW(GetDlgItem(h, id), BM_GETCHECK, 0, 0) == BST_CHECKED);
            trainer_save_ini(L"features", L"collision", g_config.collision_enabled ? 1 : 0, true);
            return 0;
        case kCombo:
            if (HIWORD(w) == CBN_SELCHANGE)
            {
                const int idx = selected_preset_index();
                if (idx >= 0 && idx < static_cast<int>(g_presets.size()))
                {
                    HWND ne = GetDlgItem(h, kNameEdit);
                    if (ne != nullptr) { SetWindowTextW(ne, g_presets[idx].name.c_str()); }
                }
            }
            return 0;
        case kValEdit:
            if (HIWORD(w) == EN_KILLFOCUS)
            {
                commit_val_edit(h);
            }
            return 0;
        default:
            // v90 numeric entry: clicking a value label opens a text edit.
            if (id >= 1100 && id < 1100 + kKnobCount && HIWORD(w) == STN_CLICKED)
            {
                begin_val_edit(h, id - 1100);
                break;
            }
            if (id >= kLockBase && id < kLockBase + kKnobCount)
            {
                const int ki = id - kLockBase;
                g_locked[ki] =
                    (SendMessageW(GetDlgItem(h, id), BM_GETCHECK, 0, 0) == BST_CHECKED);
                save_knob(kKnobs[ki]);            // lock saves the selected value
                trainer_save_locks(lock_mask());  // and the lock set itself
            }
            break;
        }
        break;
    }
    case WM_CTLCOLORDLG:
    case WM_ERASEBKGND:
    {
        if (g_brush_bg == nullptr)
        {
            g_brush_bg = CreateSolidBrush(kColBg);
        }
        if (msg == WM_ERASEBKGND)
        {
            RECT rc;
            GetClientRect(h, &rc);
            FillRect((HDC)w, &rc, g_brush_bg);
            return 1;
        }
        return (LRESULT)g_brush_bg;
    }
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN:
    case WM_CTLCOLOREDIT:
    {
        if (g_brush_ctl == nullptr)
        {
            g_brush_ctl = CreateSolidBrush(kColBg);
        }
        HDC dc = (HDC)w;
        SetTextColor(dc, kColText);
        SetBkColor(dc, kColBg);
        return (LRESULT)g_brush_ctl;
    }
    case WM_CTLCOLORLISTBOX:
    {
        if (g_brush_ctl == nullptr)
        {
            g_brush_ctl = CreateSolidBrush(kColBg);
        }
        HDC dc = (HDC)w;
        SetTextColor(dc, kColText);
        SetBkColor(dc, kColBg);
        return (LRESULT)g_brush_ctl;
    }
    case WM_CLOSE:
        ShowWindow(h, SW_HIDE);
        g_open = false;
        if (g_owner) SetForegroundWindow(g_owner);
        return 0;
    default:
        break;
    }
    return DefWindowProcW(h, msg, w, l);
}

HWND create_window(int client_w, int client_h) noexcept
{
    WNDCLASSW wc = {};
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"Poe2TpcTrainer";
    wc.hCursor = LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_ARROW));
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    RegisterClassW(&wc);
    auto font = [](int size,int weight,const wchar_t* face) {
        return CreateFontW(-size,0,0,0,weight,0,0,0,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,
                           CLEARTYPE_QUALITY,DEFAULT_PITCH,face);
    };
    g_font=font(16,FW_NORMAL,L"Segoe UI");
    g_font_bold=font(16,FW_SEMIBOLD,L"Segoe UI");
    g_font_title=font(29,FW_NORMAL,L"Georgia");
    load_presets_file();
    add_view_presets();
    MONITORINFO mon{sizeof(mon)};
    GetMonitorInfoW(MonitorFromWindow(g_owner,MONITOR_DEFAULTTONEAREST),&mon);
    const DWORD style=WS_POPUP|WS_CAPTION|WS_SYSMENU|WS_CLIPCHILDREN;
    RECT size{0,0,kWinW,kWinH};
    AdjustWindowRectEx(&size,style,FALSE,WS_EX_TOPMOST);
    const int w=size.right-size.left, ht=size.bottom-size.top;
    int x=mon.rcWork.right-w-18, y=mon.rcWork.top+((mon.rcWork.bottom-mon.rcWork.top-ht)/2);
    x=x<mon.rcWork.left?mon.rcWork.left:x;
    y=y<mon.rcWork.top?mon.rcWork.top:y;
    HWND h=CreateWindowExW(WS_EX_TOPMOST,L"Poe2TpcTrainer",L"Third-person camera  |  F10",style,
                           x,y,w,ht,nullptr,nullptr,wc.hInstance,nullptr);
    if (!h) return nullptr;
    g_hwnd=h;
    auto child = [&](int id,const wchar_t* type,const wchar_t* label,DWORD flags,int x0,int y0,int width,int height) {
        HWND c=CreateWindowW(type,label,WS_CHILD|flags,x0,y0,width,height,h,
                             reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),wc.hInstance,nullptr);
        if (c) SendMessageW(c,WM_SETFONT,reinterpret_cast<WPARAM>(g_font),TRUE);
        return c;
    };
    for (int i=0;i<4;++i)
        child(kTabFirst+i,L"BUTTON",kTabs[i],WS_VISIBLE|BS_OWNERDRAW|WS_TABSTOP,18+i*148,77,145,30);
    HWND bind=child(kBindShoulder,L"BUTTON",L"Swap shoulder key",BS_OWNERDRAW|WS_TABSTOP,22,383,293,25);
    child(kAltCursorMode,L"BUTTON",L"",BS_OWNERDRAW|WS_TABSTOP,319,383,283,25);
    SetWindowSubclass(bind,shoulder_key_proc,2,0); shoulder_key_caption(bind);
    child(kResetView,L"BUTTON",L"Reset framing",BS_OWNERDRAW|WS_TABSTOP,22,446,145,32);
    child(kProjectileAim,L"BUTTON",L"",BS_OWNERDRAW|WS_TABSTOP,180,446,296,32);
    child(kSwitchView,L"BUTTON",L"Switch view",BS_OWNERDRAW|WS_TABSTOP,488,446,114,32);
    child(kCombo,L"COMBOBOX",L"",CBS_DROPDOWNLIST|WS_VSCROLL|WS_TABSTOP,22,185,330,200);
    child(kBtnLoad,L"BUTTON",L"Apply",BS_OWNERDRAW|WS_TABSTOP,363,183,111,31);
    child(kBtnDelete,L"BUTTON",L"Delete",BS_OWNERDRAW|WS_TABSTOP,483,183,119,31);
    child(kNameEdit,L"EDIT",L"",WS_BORDER|ES_AUTOHSCROLL|WS_TABSTOP,22,280,330,29);
    child(kBtnSave,L"BUTTON",L"Save preset",BS_OWNERDRAW|WS_TABSTOP,363,279,152,31);
    rebuild_combo();
    if (!g_presets.empty()) SetDlgItemTextW(h,kNameEdit,g_presets[0].name.c_str());
    SendDlgItemMessageW(h,kNameEdit,EM_SETLIMITTEXT,80,0);
    for (int i=0;i<kKnobCount;++i) {
        const auto& k=kKnobs[i];
        child(kLabelBase+i,L"STATIC",k.label,SS_CENTERIMAGE,0,0,1,1);
        HWND tr=child(k.id,TRACKBAR_CLASSW,L"",TBS_NOTICKS|WS_TABSTOP,0,0,1,1);
        HWND vt=child(k.id+1000,L"STATIC",L"",SS_RIGHT|SS_NOTIFY|SS_CENTERIMAGE,0,0,1,1);
        HWND lock=child(kLockBase+i,L"BUTTON",L"",BS_AUTOCHECKBOX|WS_TABSTOP,0,0,1,1);
        SendMessageW(lock,BM_SETCHECK,g_locked[i]?BST_CHECKED:BST_UNCHECKED,0);
        const int max=static_cast<int>((k.hi-k.lo)*k.scale);
        SendMessageW(tr,TBM_SETRANGE,0,MAKELPARAM(0,max));
        SendMessageW(tr,TBM_SETPOS,TRUE,static_cast<int>(std::lround((knob_value(k)-k.lo)*k.scale)));
        set_value_text(vt,k,knob_value(k));
    }
    const wchar_t* flags[]={L"Auto-orbit",L"Show reticle",L"Invert horizontal",L"Invert vertical",L"Depth-based wall collision",L"Remove environmental fog"};
    for (int i=0;i<6;++i) {
        child(200+i,L"BUTTON",L"",BS_AUTOCHECKBOX|WS_TABSTOP,0,0,1,1);
        child(220+i,L"STATIC",flags[i],SS_CENTERIMAGE|SS_NOTIFY,0,0,1,1);
    }
    child(kReadout,L"STATIC",L"",SS_LEFT,0,0,0,0);
    layout_page(h);
    return h;
}

// Same process: the camera object is a plain pointer; read it directly under SEH
// (the trainer only needs the live values for its read-out).
std::uint32_t read_u32(void* obj, std::uintptr_t off) noexcept
{
    std::uint32_t v = 0;
    if (obj == nullptr) { return v; }
    __try
    {
        std::memcpy(&v, reinterpret_cast<char*>(obj) + off, sizeof(v));
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        v = 0;
    }
    return v;
}

float read_f32(void* obj, std::uintptr_t off) noexcept
{
    float v = 0.0F;
    if (obj == nullptr) { return v; }
    __try
    {
        std::memcpy(&v, reinterpret_cast<char*>(obj) + off, sizeof(v));
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        v = 0.0F;
    }
    return v;
}
} // namespace

namespace trainer_ui
{
bool take_view_switch() noexcept { return g_view_switch_requested.exchange(false,std::memory_order_relaxed); }

bool open() noexcept { return g_open; }


bool knob_locked(int id) noexcept
{
    for (int i = 0; i < kKnobCount; ++i)
    {
        if (kKnobs[i].id == id) { return g_locked[i]; }
    }
    return false;
}

HWND hwnd() noexcept { return g_hwnd; }

void set_lock_mask(std::uint32_t mask) noexcept
{
    for (int i = 0; i < kKnobCount; ++i)
    {
        g_locked[i] = (mask >> i) & 1u ? true : false;
    }
}

bool toggle(std::uintptr_t game_hwnd, int client_w, int client_h) noexcept
{
    poe2tpc_trace(g_open ? "v88: toggle close" : "v88: toggle open");
    g_owner = reinterpret_cast<HWND>(game_hwnd);
    if (g_hwnd == nullptr)
    {
        const auto previous = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_UNAWARE_GDISCALED);
        g_hwnd = create_window(client_w, client_h);
        if (previous) SetThreadDpiAwarenessContext(previous);
        if (g_hwnd == nullptr) { return false; }
    }
    if (g_open)
    {
        ShowWindow(g_hwnd, SW_HIDE);
        g_open = false;
        SetForegroundWindow(reinterpret_cast<HWND>(static_cast<std::uintptr_t>(game_hwnd)));
        return false;
    }
    sync_all_sliders();
    ShowWindow(g_hwnd, SW_SHOW);
    // v88.3: pop-out window - topmost but never steals the game's foreground, so
    // the game keeps third person and focus while the panel is up.
    SetWindowPos(g_hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    g_open = true;
    SetForegroundWindow(g_hwnd);
    SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32512)));
    return true;
}

void tick(float cam_view_yaw, float cam_view_elev, bool third_person, float uphill_grade, float ground_offset) noexcept
{
    if (third_person != g_tp)
    {
        g_tp = third_person;
        if (g_hwnd != nullptr) { InvalidateRect(g_hwnd, nullptr, TRUE); }
    }
    if (!g_open || g_hwnd == nullptr) { return; }
    if ((++g_tick_count & 31) != 0) { return; }
    // keep sliders honest when a preset hotkey moved values underneath the panel
    if (g_drag_id == 0) { sync_all_sliders(); }
    const auto views = view_offset_hook_pass_counts();
    float back_x{}, back_y{};
    (void)view_offset_hook_view_fwd(back_x,back_y);
    wchar_t buf[1400];
    std::swprintf(buf, sizeof(buf) / sizeof(buf[0]),
                  L"W/S travel vs view  %+.2f deg over %.1f units\n"
                  L"Player views %u   other views %u   target gap %.0f\n"
                  L"  +0x3A8/AC/B0  A = (%8.1f,%8.1f,%8.1f)\n"
                  L"  +0x3B4/B8/BC  B = (%8.1f,%8.1f,%8.1f)\n"
                  L"  +0x3D8/DC/E0  follow = (%8.1f,%8.1f,%8.1f)\n"
                  L"  +0x240        eye = (%8.1f,%8.1f,%8.1f)\n"
                  L"  +0x260 dist in = %8.2f   +0x254 dist out = %8.3f\n"
                  L"  +0x270/274    screen = %u x %u\n"
                  L"  rig yaw = %7.1f deg   rig elev = %7.1f deg\n"
                  L"  live radius = %8.1f   swing = %s   arm = %7.1f  blk = %d\n"
                  L"  cfg swing=%.3f smooth=%.3f yawpp=%.4f pitchpp=%.4f\n"
                  L"  cfg collm=%.1f collmin=%.1f probe=%u follow=%d lock=%d warp=%d\n"
                  L"  dbg pd=%.4f arb=%d lockE=%d yaw_t=%.3f elev_t=%.3f mo=%d cap=%d\n"
                  L"Player XY %.2f %.2f   view XY %.5f %.5f   neutral releases %u\n"
                  L"Aim uphill grade %.5f   ground offset %.2f",
                  g_last_walk_angle, g_last_walk_distance,
                  views.near_player, views.distant, views.target_xy_gap,
                  read_f32(g_camera, g_config.rig_offset_x),
                  read_f32(g_camera, g_config.rig_offset_y),
                  read_f32(g_camera, g_config.rig_offset_z),
                  read_f32(g_camera, g_config.rig_offset_x + 12),
                  read_f32(g_camera, g_config.rig_offset_y + 12),
                  read_f32(g_camera, g_config.rig_offset_z + 12),
                  read_f32(g_camera, 0x3D8), read_f32(g_camera, 0x3DC), read_f32(g_camera, 0x3E0),
                  read_f32(g_camera, 0x240), read_f32(g_camera, 0x244), read_f32(g_camera, 0x248),
                  read_f32(g_camera, 0x260), read_f32(g_camera, 0x254),
                  read_u32(g_camera, 0x270), read_u32(g_camera, 0x274),
                  cam_view_yaw * 57.29578F, cam_view_elev * 57.29578F,
                  g_rig_radius_live, g_rig_swing_enabled ? L"on" : L"off",
                  g_collision != nullptr ? g_collision->arm() : 0.0F,
                  g_collision != nullptr && g_collision->shortened() ? 1 : 0,
                  g_config.rig_swing_rate, g_config.rig_smooth,
                  g_config.mouse.yaw_radians_per_pixel, g_config.mouse.pitch_radians_per_pixel,
                  g_config.rig_collision_margin, g_config.rig_collision_min_radius,
                  g_config.rig_collision_probe_every,
                  g_config.rig_reticle_follow ? 1 : 0,
                  g_config.rig_reticle_lock ? 1 : 0,
                  g_config.rig_reticle_warp_cursor ? 1 : 0,
                  g_dbg_last_pitch_delta, static_cast<int>(g_dbg_last_arb),
                  g_locked[1] ? 1 : 0, g_rig_yaw_target, g_rig_elevation_target,
                  g_config.rig_mouse_orbit ? 1 : 0,
                  g_dbg_last_cap ? 1 : 0, g_raw_px, g_raw_py, -back_x, -back_y, axis_release_samples(),
                  uphill_grade,ground_offset);
    HWND ro = GetDlgItem(g_hwnd, kReadout);
    if (ro != nullptr) { SetWindowTextW(ro, buf); }
}
}
}
