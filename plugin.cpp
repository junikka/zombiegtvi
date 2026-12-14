// SPDX-License-Identifier: MIT
// GTA VI (1.0.2.1) Zombie Apocalypse — Prototype v0.9.15-vise5 (VISE 0.5.0 / C ABI 1.5)
//
// Core & Upgrades:
//   - Classic v0.5.6 emergent zombie combat, natural civilian panic/911, and GPU decal recycling
//   - Single 4-Speed-Tier Real-Civilian Crowd-Pocket Director (-): 34..160m ahead with strict
//     ground collision checks (zero empty-highway or half-sunk asphalt spawns)
//   - Periodic Infected Drivers subsystem: solo civilian drivers lose control, swerve/crash into
//     oncoming lanes or curbs (up to 185m ahead when cruising), scramble out & charge on foot
//   - Eruption-Moment Long-Range Police (0, Tiers 1..5):
//     * Ambient cruiser diversion first (40..180m, Tiers 1..3, zero pop-in)
//     * Off-screen PATH road-node spawns (115..162m live ped bubble) outside camera FOV & true
//       travel corridor (safe while driving, passenger, or truck-bed surfing)
//     * Instant frame-1 rolling crew seating + natural RAGE arrival handoff + driverless-van guard
//     * Active Riot Vans stay anchored through combat (never despawned under fighting officers)
//   - Native vise-menu Submenu (Extensions ABI 1.2) + hot-reload-safe shutdown (enable_plugin_watch)

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <vise.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

// ============================================================================
// 0. VISE 0.5.0 Menu Extension ABI 1.2 (C11, dynamically resolved from vise-menu.asi)
// ============================================================================

extern "C" {

#define VISE_MENU_EXT_ABI_MAJOR 1
#define VISE_MENU_EXT_ABI_MINOR 2

typedef uint64_t vise_menu_ext_handle_t;
typedef void (VISE_CALL *vise_menu_action_fn)(void* user);
typedef void (VISE_CALL *vise_menu_toggle_fn)(void* user, int32_t enabled);
typedef void (VISE_CALL *vise_menu_int_fn)(void* user, int32_t value);
typedef void (VISE_CALL *vise_menu_float_fn)(void* user, float value);

typedef struct vise_menu_ext_v1 {
    uint32_t size;
    uint16_t abi_major;
    uint16_t abi_minor;

    vise_status_t (VISE_CALL *register_submenu)(
        const char* page_id, const char* title, const char* description,
        vise_menu_ext_handle_t* out_handle);
    vise_status_t (VISE_CALL *unregister_submenu)(vise_menu_ext_handle_t handle);
    vise_status_t (VISE_CALL *register_action)(
        const char* page_id, const char* label, const char* description,
        vise_menu_action_fn fn, void* user, vise_menu_ext_handle_t* out_handle);
    vise_status_t (VISE_CALL *register_toggle)(
        const char* page_id, const char* label, const char* description,
        int32_t initial_value, vise_menu_toggle_fn fn, void* user,
        vise_menu_ext_handle_t* out_handle);
    vise_status_t (VISE_CALL *unregister_item)(vise_menu_ext_handle_t handle);
    vise_status_t (VISE_CALL *set_toggle_state)(vise_menu_ext_handle_t handle, int32_t enabled);

    // ABI 1.1
    int32_t (VISE_CALL *is_menu_open)(void);

    // ABI 1.2
    vise_status_t (VISE_CALL *register_int)(
        const char* page_id, const char* label, const char* description,
        int32_t initial_value, int32_t min_value, int32_t max_value, int32_t step,
        vise_menu_int_fn fn, void* user, vise_menu_ext_handle_t* out_handle);
    vise_status_t (VISE_CALL *register_float)(
        const char* page_id, const char* label, const char* description,
        float initial_value, float min_value, float max_value, float step,
        vise_menu_float_fn fn, void* user, vise_menu_ext_handle_t* out_handle);
    vise_status_t (VISE_CALL *register_list)(
        const char* page_id, const char* label, const char* description,
        const char* const* options, uint32_t option_count, int32_t initial_index,
        vise_menu_int_fn fn, void* user, vise_menu_ext_handle_t* out_handle);
    vise_status_t (VISE_CALL *register_header)(
        const char* page_id, const char* label, vise_menu_ext_handle_t* out_handle);
    vise_status_t (VISE_CALL *set_int)(vise_menu_ext_handle_t handle, int32_t value);
    vise_status_t (VISE_CALL *set_float)(vise_menu_ext_handle_t handle, float value);
    vise_status_t (VISE_CALL *set_list_index)(vise_menu_ext_handle_t handle, int32_t index);
    vise_status_t (VISE_CALL *register_info)(
        const char* page_id, const char* label, const char* text,
        vise_menu_ext_handle_t* out_handle);
    vise_status_t (VISE_CALL *set_info_text)(vise_menu_ext_handle_t handle, const char* text);
    vise_status_t (VISE_CALL *set_label)(vise_menu_ext_handle_t handle, const char* label);
    vise_status_t (VISE_CALL *set_description)(vise_menu_ext_handle_t handle, const char* description);
    vise_status_t (VISE_CALL *set_visible)(vise_menu_ext_handle_t handle, int32_t visible);
} vise_menu_ext_v1;

typedef const vise_menu_ext_v1* (VISE_CALL *vise_menu_get_ext_v1_fn)(void);

} // extern "C"

namespace {

// ============================================================================
// 1. Verified GTA VI 1.0.2.1 Engine RVAs, Constants & Native Hashes
// ============================================================================

constexpr uint32_t kTargetImageSize     = 0x0B06D000u;
constexpr uint32_t kTargetCoffTimestamp = 0x6AF783D4u;
constexpr float    kPi                  = 3.14159265358979323846f;

constexpr uintptr_t kRvaGetModelIdFromHash64     = 0x000BF810u;
constexpr uintptr_t kRvaEntityToGuid             = 0x002A6520u;
constexpr uintptr_t kRvaGetPedInvAlt             = 0x004DD470u;
constexpr uintptr_t kRvaPickRandomMetapedOutfit  = 0x0075F0E0u;
constexpr uintptr_t kRvaPedParamsCtor            = 0x009AC2E0u;
constexpr uintptr_t kRvaDestroyEntity            = 0x009EA7E0u;
constexpr uintptr_t kRvaAddPedToWorld            = 0x00CB5900u;
constexpr uintptr_t kRvaC4AGet                   = 0x00D01E10u;
constexpr uintptr_t kRvaVfxPedDamageEvents       = 0x00FB16C0u;
constexpr uintptr_t kRvaGetPedMetapedData        = 0x00FE83B0u;
constexpr uintptr_t kRvaSetPedRandomVariation    = 0x0128AC60u;
constexpr uintptr_t kRvaFindIncidentById         = 0x01397390u;
constexpr uintptr_t kRvaGiveWeaponInner          = 0x019B0140u;
constexpr uintptr_t kRvaApplyMetapedOutfitDirect = 0x019E4E60u;
constexpr uintptr_t kRvaStreamApplyMetapedOutfit = 0x02797AE0u;
constexpr uintptr_t kRvaInvAddWeapon             = 0x02EE4C60u;
constexpr uintptr_t kRvaSetDispatchCops          = 0x02F52320u;
constexpr uintptr_t kRvaCreatePedDirect          = 0x03B6A750u;
constexpr uintptr_t kRvaResetEntityAlpha         = 0x03C28C50u;
constexpr uintptr_t kRvaEquipPedWeapon           = 0x04AA2E50u;
constexpr uintptr_t kRvaVehicleCreateSubmit      = 0x04ABE250u;
constexpr uintptr_t kRvaApplyPedDamagePack       = 0x04BEF5A0u;
constexpr uintptr_t kRvaVfxPedLookup2            = 0x04F205D0u;
constexpr uintptr_t kRvaVfxPedLookup1            = 0x04F54FA0u;
constexpr uintptr_t kRvaGetPedInventory          = 0x050AB0D0u;
constexpr uintptr_t kRvaResolveIncidentHandle    = 0x052FB8A0u;
constexpr uintptr_t kRvaC4AAddComponent          = 0x05834B80u;
constexpr uintptr_t kRvaC4ARemoveComponent       = 0x05C1C0C0u;
constexpr uintptr_t kRvaC4AMgrVtable             = 0x06564340u;
constexpr uintptr_t kRvaRelGroupArray            = 0x092DAFF0u;
constexpr uintptr_t kRvaRelGroupCount            = 0x092DAFF8u;
constexpr uintptr_t kRvaC4AMgrSingleton          = 0x099545C0u;
constexpr uintptr_t kRvaC4APool                  = 0x099AB248u;
constexpr uintptr_t kRvaRawPedPool               = 0x0ABB6918u;
constexpr uintptr_t kRvaRawVehiclePool           = 0x0ABBE8C8u;

struct HordeCapPreset {
    size_t      max_active;
    int         ambient_target;
    int         pocket_min;
    int         pocket_max;
    float       director_sec;
    float       spawn_pace_sec;
    const char* label;
};

constexpr std::array<HordeCapPreset, 4> kHordePresets = {{
    {10u,  8, 2, 3, 4.0f, 0.32f, "DEFAULT (10 max)"},
    {18u, 14, 3, 4, 3.2f, 0.28f, "MEDIUM (18 max)"},
    {28u, 22, 4, 5, 2.5f, 0.22f, "HEAVY HORDE (28 max)"},
    {40u, 32, 5, 6, 2.0f, 0.18f, "SWARM (40 max)"},
}};

constexpr size_t kInfectionOverflowBuffer        = 4u;
constexpr size_t kMaxDispatchedCops              = 10u;
constexpr size_t kMaxDispatchedVans              = 3u;
constexpr size_t kMaxPersistentCorpses           = 60u;
constexpr float  kZombieDespawnDist              = 160.0f;
constexpr float  kZombieCruiseAheadMaxDist       = 195.0f; // Headroom for 100..160m speed-tiered crowd pockets
constexpr float  kZombieBehindCruisingReap       = 95.0f;  // Reap trailing zombies behind your car
constexpr float  kCopDespawnDist                 = 165.0f;
constexpr float  kCopEnRouteMaxDist              = 215.0f;
constexpr float  kCopIdleReapDist                = 55.0f;
constexpr float  kCopIdleReapSec                 = 25.0f;
constexpr float  kVanDespawnDist                 = 165.0f;
constexpr float  kVanEnRouteMaxDist              = 215.0f;
constexpr float  kVanIdleReapDist                = 95.0f;
constexpr float  kVanIdleReapSec                 = 45.0f;
constexpr float  kCorpseFarReapDist              = 150.0f;
constexpr float  kGlobal911CooldownSec           = 12.0f;
constexpr float  kGlobalGroanCooldownSec         = 2.0f;
constexpr float  kGroanAudibleRange              = 28.0f;

// GPU Ped Damage Decal Budget
constexpr size_t kMaxLiveGoreZombies             = 18u;
constexpr size_t kMaxGoreCorpses                 = 8u;
constexpr float  kGoreApplyRadius                = 48.0f;
constexpr float  kGoreClearRadius                = 58.0f;
constexpr float  kCorpseGoreRadius               = 24.0f;

// Classic v0.5.6 Native Combat & Simultaneous Swarm Queue-Breaker thresholds
constexpr float  kCatchupNavDist                 = 16.0f;
constexpr float  kReturnCombatDist               = 10.0f;
constexpr float  kSprintBoostCutoffDist          = 2.4f;
constexpr float  kQueueRingMinDist               = 1.8f;
constexpr float  kQueueRingMaxDist               = 11.0f;
constexpr float  kQueueStallThresholdSec         = 0.70f;
constexpr float  kQueueBreakCooldownSec          = 1.65f;

// Classic v0.5.6 Corpse & Severely Wounded Reanimation thresholds
constexpr float   kReanimProximityDist           = 4.5f;
constexpr int32_t kReanimSevereHpCutoff          = 75;

constexpr std::array<int32_t, 4> kGroanPainIds = {{1, 2, 6, 7}};

constexpr uint32_t kScenStandCellphone           = 0xA98783F1u;
constexpr uint32_t kScenStandCellphoneCamera     = 0xF7356024u;

struct CopModelDef {
    uint64_t    hash;
    const char* name;
};

constexpr std::array<CopModelDef, 3> kVcpdOfficerModels = {{
    {0x8DD19707AD86545DULL, "vcpd_officer_m"},
    {0xBD638A89425A3A0EULL, "vcpd_officer_f"},
    {0x3544D53F5E91B166ULL, "vcpd_patrol_m"},
}};

constexpr std::array<CopModelDef, 2> kSwatOfficerModels = {{
    {0xE30935864A8FDB5AULL, "s_m_x_aa_armoredswat_00"},
    {0xF3DE794C9BFD8990ULL, "s_m_x_aa_lightarmoredswat_00"},
}};

struct CopWeaponDef {
    uint32_t    hash;
    const char* name;
};

constexpr std::array<CopWeaponDef, 3> kVcpdWeapons = {{
    {0x58A6DAA2u, "Klose K17 MCD"},
    {0x298D4E30u, "Duke 556"},
    {0x8A47693Cu, "Goodwin Comshot 12"},
}};

constexpr uint32_t kWeaponAddReason              = 0xE5191663u;
constexpr uint32_t kDefaultSlotHash              = 0xA1212100u;
constexpr uint64_t kModelRiotVan                 = 0x0BB9FDEFC4BDE3DBULL; // Brute Police Riot
constexpr uint64_t kModelPatrolSuv               = 0xEAA63C6E490A96D5ULL; // Declasse Granger 3600LX Tactical SUV
constexpr uint64_t kModelFireTruck               = 0x9F174535F0776A5BULL; // MTL Fire Pumper
constexpr uint64_t kModelApc                     = 0x3E44C05A19E2EBBDULL; // Hauners APC

constexpr uint32_t kRelZombieBuiltin             = 0x00F2BFE2u;
constexpr uint32_t kRelPlayer                    = 0x6F0783F5u;
constexpr uint32_t kRelCop                       = 0xA49E591Cu;
constexpr uint32_t kRelLaw                       = 0x11CA4541u;
constexpr uint32_t kRelMilitary                  = 0xAD7B8C13u;
constexpr uint32_t kRelPrisoner                  = 0x7EA26372u;
constexpr uint32_t kRelMission2                  = 0x80401068u;
constexpr uint32_t kRelNoneSentinel              = 0x252FF97Du;
constexpr uint32_t kWeaponUnarmed                = 0xA2719263u;
constexpr uint32_t kWeatherThunder               = 0xB677829Fu;
constexpr uint32_t kWeatherFog                   = 0xD61BDE01u;

constexpr int32_t kPcfDisableExitThroughWindscreen = 6; // Seatbelt flag (inverted: false = fly through windscreen!)
constexpr int32_t kPcfFallsOutOfVehicleWhenKilled  = 21; // Vanilla fall-out when killed (renumbered from GTA V 128)
constexpr int32_t kPcfDisableMelee               = 25;
constexpr int32_t kPcfCanAttackFriendly          = 33;
constexpr int32_t kPcfPreventAllMeleeTaunts      = 42;
constexpr int32_t kPcfShouldChargeNow            = 86;
constexpr int32_t kPcfForceMeleeDamage           = 145;
constexpr int32_t kPcfInfiniteStamina            = 540;
constexpr int32_t kPcfDisableTalk                = 634;

constexpr uint8_t kAcqRespect                    = 1u;
constexpr uint8_t kAcqHate                       = 5u;

constexpr int32_t kCombatAttrAlwaysFight         = 7;
constexpr int32_t kCombatAttrAlwaysFlee          = 8;
constexpr int32_t kCombatAttrCanCharge           = 16;
constexpr int32_t kCombatAttrDisableFlee         = 43;
constexpr int32_t kCombatAttrLeaveVehicles       = 75;
constexpr int32_t kCombatAttrPermitChargeArea    = 80;
constexpr int32_t kCombatAttrPreferMelee         = 85;
constexpr int32_t kCombatAttrUseInfiniteClips    = 107;
constexpr int32_t kCombatAttrUseVehicle          = 115;

constexpr int32_t kCombatFloatFightProficiency   = 20;
constexpr int32_t kCombatFloatMinDistToTarget    = 44;

constexpr uint32_t joaat32(std::string_view s) noexcept {
    uint32_t h = 0;
    for (char c : s) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + ('a' - 'A'));
        h += static_cast<uint8_t>(c);
        h += (h << 10);
        h ^= (h >> 6);
    }
    h += (h << 3);
    h ^= (h >> 11);
    h += (h << 15);
    return h;
}

namespace nat {
constexpr uint64_t PLAYER_PED_ID                         = 0x6471F11FF69D8A77ULL;
constexpr uint64_t IS_PLAYER_PLAYING                     = 0x93551A734004CA67ULL;
constexpr uint64_t IS_SCREEN_FADED_IN                    = 0x0430B50DC8065BD9ULL;
constexpr uint64_t SET_PLAYER_WANTED_LEVEL               = 0x88C97E5E37D82C5FULL;
constexpr uint64_t CLEAR_PLAYER_WANTED_LEVEL             = 0x6D738559B1B46693ULL;
constexpr uint64_t SET_DISABLE_PLAYER_WANTED_LEVEL       = 0xC6E004E4798B2EC7ULL;
constexpr uint64_t SET_POLICE_IGNORE_PLAYER              = 0x3CDC5451252F7504ULL;
constexpr uint64_t REPORT_POLICE_SPOTTED_PLAYER          = 0x05963394343308C0ULL;

constexpr uint64_t GET_GAMEPLAY_CAM_COORD                = 0xF467A691A6ACDFDFULL;

constexpr uint64_t DOES_ENTITY_EXIST                     = 0xD1F0E9882BD42914ULL;
constexpr uint64_t GET_ENTITY_COORDS                     = 0x6C660BB25792A0F9ULL;
constexpr uint64_t GET_ENTITY_FORWARD_VECTOR             = 0xA44F6468DBED263FULL;
constexpr uint64_t GET_ENTITY_HEADING                    = 0x91D0AAF83DCF226AULL;
constexpr uint64_t GET_ENTITY_SPEED                      = 0x5ACC207E04945AEFULL;
constexpr uint64_t SET_ENTITY_COORDS_NO_OFFSET           = 0x53E25C7ADC65CCAEULL;
constexpr uint64_t SET_ENTITY_VELOCITY                   = 0x91692E90E3664484ULL;
constexpr uint64_t SET_ENTITY_HEALTH                     = 0x742054EA53D89812ULL;
constexpr uint64_t RESET_ENTITY_ALPHA                    = 0xB88626548BB4610BULL;
constexpr uint64_t SET_ENTITY_AS_MISSION_ENTITY          = 0xF7D1A79123E63D77ULL;
constexpr uint64_t DELETE_ENTITY                         = 0x42E65B68B32C7387ULL;

constexpr uint64_t REQUEST_MODEL                         = 0x9DB903CF05D701C5ULL;
constexpr uint64_t HAS_MODEL_LOADED                      = 0x622A2E49ED7C4747ULL;
constexpr uint64_t SET_MODEL_AS_NO_LONGER_NEEDED         = 0xD742B065B5269106ULL;

constexpr uint64_t SET_CREATE_RANDOM_COPS                = 0xFDB2AC92EFD1974DULL;
constexpr uint64_t IS_PED_DEAD_OR_DYING                  = 0x7736AFC7CCE82124ULL;
constexpr uint64_t GET_VEHICLE_PED_IS_USING              = 0xE5D157829F6B52FEULL;
constexpr uint64_t SET_PED_INTO_VEHICLE                  = 0x61E3F9C208A4F29DULL;
constexpr uint64_t KNOCK_PED_OFF_VEHICLE                 = 0x83D657BEBA443458ULL;
constexpr uint64_t IS_PED_IN_COMBAT                      = 0x9959D871B7A60E03ULL;
constexpr uint64_t IS_PED_FLEEING                        = 0xC7E07B7D44331FF4ULL;
constexpr uint64_t IS_PED_PERFORMING_MELEE_ACTION        = 0x0667F0282335E6E2ULL;
constexpr uint64_t GET_MELEE_TARGET_FOR_PED              = 0xED6802C6E75C1611ULL;
constexpr uint64_t CLEAR_PED_BLOOD_DAMAGE                = 0x5A5BA7E8701DD98AULL;
constexpr uint64_t IS_PED_BLOODY                         = 0xE63EAC6E775AA9B4ULL;
constexpr uint64_t RESURRECT_PED                         = 0x74639FCA8E43717CULL;
constexpr uint64_t REVIVE_INJURED_PED                    = 0x773266317275327CULL;
constexpr uint64_t REVIVE_DYING_PED                      = 0x645D354421E46E97ULL;
constexpr uint64_t REQUEST_RAGDOLL_FOR_PED               = 0x54B629567F80CD9AULL;
constexpr uint64_t GET_PED_RELATIONSHIP_GROUP_HASH       = 0x9D26A0FB82422FB7ULL;
constexpr uint64_t SET_PED_RELATIONSHIP_GROUP_HASH       = 0x7D62226D37F58B53ULL;
constexpr uint64_t SET_PED_RELATIONSHIP_GROUP_DEFAULT    = 0xAE786617524C0DF9ULL;
constexpr uint64_t GET_RELATIONSHIP_BETWEEN_PEDS         = 0xF1508EDE145A52C5ULL;
constexpr uint64_t SET_BLOCKING_OF_NON_TEMPORARY_EVENTS  = 0x9268240B607556B2ULL;
constexpr uint64_t SET_PED_COMBAT_ATTRIBUTES             = 0xF86A1FE660886B8CULL;
constexpr uint64_t SET_PED_COMBAT_ABILITY                = 0xC94D0257389DD3F2ULL;
constexpr uint64_t SET_PED_COMBAT_MOVEMENT               = 0x65042FA8B2635EFFULL;
constexpr uint64_t SET_PED_COMBAT_RANGE                  = 0x4DC1B684C39F98B8ULL;
constexpr uint64_t SET_COMBAT_FLOAT                      = 0xBE1267E300BE4B4EULL;
constexpr uint64_t SET_PED_KEEP_TASK                     = 0xF043FD1068E2C789ULL;
constexpr uint64_t SET_PED_MOVE_RATE_OVERRIDE            = 0x5AF5C62EF7A407F0ULL;
constexpr uint64_t SET_OUTFIT_DIRT_LEVEL                 = 0x93CA7214A2F6FBF2ULL;
constexpr uint64_t FORCE_SET_PED_ARMOUR_ON_BODY_PART     = 0xD4074D363491668FULL;

constexpr uint64_t TASK_COMBAT_PED                       = 0xF8453B7B0E991B7BULL;
constexpr uint64_t TASK_FLEE_PED                         = 0x9202831602BAE8A5ULL;
constexpr uint64_t TASK_VEHICLE_DRIVE_TO_COORD           = 0x9A6288581D5D55D0ULL;
constexpr uint64_t TASK_VEHICLE_DRIVE_STRAIGHT_TO_POINT  = 0x69A0F5D6F7600D04ULL;
constexpr uint64_t TASK_LEAVE_ANY_VEHICLE                = 0xC090DDB8AFB2AB20ULL;
constexpr uint64_t CLEAR_PED_TASKS_IMMEDIATELY           = 0x834CDF67555CB075ULL;
constexpr uint64_t TASK_WARP_PED_INTO_VEHICLE            = 0xEE3A097B6582F6EBULL;
constexpr uint64_t TASK_FOLLOW_TO_OFFSET_OF_ENTITY       = 0xCA847381CFB51BD1ULL;
constexpr uint64_t TASK_SET_PED_DESIRED_MOVE_BLEND_RATIO = 0x8E96ED3AE167D537ULL;
constexpr uint64_t TASK_START_SCENARIO_IN_PLACE_HASH     = 0xEDD6EAB0ADB4ABC9ULL;

constexpr uint64_t IS_PED_ARMED                          = 0xF5C1568E3496F097ULL;
constexpr uint64_t REMOVE_ALL_PED_WEAPONS_OF_CATEGORY    = 0xB6BD7F776A5B4AECULL;
constexpr uint64_t SET_CURRENT_PED_WEAPON                = 0xAB6883F352096D4DULL;
constexpr uint64_t REFILL_AMMO_CURRENT_WEAPON            = 0x543FAA0BF5D54848ULL;

constexpr uint64_t SET_VEHICLE_FORWARD_SPEED             = 0x60ED09180606D50BULL;
constexpr uint64_t SET_VEHICLE_STEER_BIAS                = 0x1611B03C7B2551EEULL;
constexpr uint64_t SET_VEHICLE_CHEAT_POWER_INCREASE      = 0xAD41E5E73182066BULL;
constexpr uint64_t MODIFY_VEHICLE_TOP_SPEED              = 0x8B353295CA526C73ULL;
constexpr uint64_t SET_VEHICLE_REDUCE_GRIP               = 0x119635536CC86D8EULL;
constexpr uint64_t PLAY_VEHICLE_HORN_FOR_DURATION        = 0x73018455AC002583ULL;
constexpr uint64_t STOP_VEHICLE_HORN                     = 0xF11E7CCD193A47CCULL;
constexpr uint64_t SET_VEHICLE_SIREN                     = 0xBF8DB1700AE93DC1ULL;
constexpr uint64_t SET_VEHICLE_DOORS_LOCKED              = 0xF8A2AA2669087595ULL;
constexpr uint64_t SET_VEHICLE_DOOR_OPEN                 = 0x5B98DBEDAAF31C6DULL;
constexpr uint64_t GET_VEHICLE_DOOR_LOCK_STATUS          = 0xB0DB962C379802EBULL;
constexpr uint64_t IS_VEHICLE_SEAT_FREE                  = 0x355B131B1FAD3E4EULL;
constexpr uint64_t SET_VEHICLE_ALL_LIGHTS_ON             = 0x330984446DA4D737ULL;
constexpr uint64_t SET_MIN_PETROL_LEVEL_FRACTION         = 0x6B5AE56CDDA2D72AULL;
constexpr uint64_t SET_VEH_DENSITY_THIS_FRAME            = 0x03D84ECC9F9C8B14ULL;
constexpr uint64_t SET_VEH_DENSITY_ON_ROADS_THIS_FRAME   = 0x48E24B3273B0167DULL;
constexpr uint64_t SET_VEH_DENSITY_CAP                   = 0x5500241FDEFFE663ULL;
constexpr uint64_t CLEAR_AMBIENT_VEH_POP                 = 0xDDC1721536129101ULL;

constexpr uint64_t SET_WEATHER_TYPE                      = 0x01F6A4A5A6E8B0E5ULL;
constexpr uint64_t CLEAR_OVERRIDE_WEATHER                = 0x9001C33C7F5C670EULL;
constexpr uint64_t SET_WETNESS_OVERRIDE                  = 0xA0A82DD5D52BBF6EULL;
constexpr uint64_t CLEAR_WETNESS_OVERRIDE                = 0xA117AF47CF2C2E11ULL;
constexpr uint64_t GET_GROUND_Z_AND_NORMAL               = 0x9CE61954D5D63565ULL;
constexpr uint64_t GET_FRAME_TIME                        = 0xEB31C3C7A18DFDD6ULL;
constexpr uint64_t OVERRIDE_OCEAN_BEAUFORT               = 0x077EC09603F21411ULL;

constexpr uint64_t LAW_SET_ALLOW_INCIDENT                = 0xA60F156AFF14261AULL;
constexpr uint64_t LAW_CREATE_DISPATCH_FOR_COORDS        = 0x5B81B0768A340DF4ULL;
constexpr uint64_t LAW_GET_WANTED_INCIDENT_FOR_PED       = 0xC6083B9EAAA46238ULL;
constexpr uint64_t AUDIO_SET_POLICE_REPORTING_ENABLED    = 0x363CA2A4A1B8B6E3ULL;
constexpr uint64_t AUDIO_SET_AMBIENT_REPORTS_DISABLED    = 0x1AED1E50F066E3A8ULL;
constexpr uint64_t AUDIO_QUEUE_LAW_REPORT_WITNESS        = 0xF625BBF071B1E61DULL;
constexpr uint64_t AUDIO_QUEUE_LAW_REPORT_INCIDENT_COORD = 0xD9C01B4B8F539DCAULL;
constexpr uint64_t AUDIO_SET_SPEECH_DISABLED_FOR_PED     = 0xEF70C8D858ADD389ULL;
constexpr uint64_t AUDIO_STOP_PED_SPEAKING               = 0xAADF1C2C629B28BFULL;
constexpr uint64_t AUDIO_PLAY_PAIN                       = 0xFC75A31343651E99ULL;
constexpr uint64_t EVENT_ADD_SHOCKING_EVENT_AT_POS       = 0xF64ADA162607BAABULL;
} // namespace nat

// Dynamically resolved verified 1.0.2.1 & VISE 0.5.0 built-in natives
uint64_t g_hash_vise_show_hint          = 0;
uint64_t g_hash_vise_create_vehicle     = 0;
uint64_t g_hash_clear_ped_tasks         = 0;
uint64_t g_hash_is_mission_entity       = 0;
uint64_t g_hash_set_invincible          = 0;
uint64_t g_hash_get_entity_health       = 0;
uint64_t g_hash_is_ped_human            = 0;
uint64_t g_hash_is_ped_ragdoll          = 0;
uint64_t g_hash_set_ped_config_flag     = 0;
uint64_t g_hash_set_can_switch_weapon   = 0;
uint64_t g_hash_set_drops_weapons       = 0;
uint64_t g_hash_remove_all_weapons      = 0;
uint64_t g_hash_has_ped_got_weapon      = 0;
uint64_t g_hash_path_closest_veh_node   = 0;
uint64_t g_hash_law_set_suppressed      = 0;
uint64_t g_hash_law_set_all_ignore      = 0;
uint64_t g_hash_law_set_all_pol_ignore  = 0;
uint64_t g_hash_law_set_amb_ignore      = 0;
uint64_t g_hash_law_set_ignore          = 0;

uint32_t g_cached_gore_packs[8]{};
int      g_cached_gore_count = 0;

struct alignas(16) ScrGuid {
    uint64_t lo = 0;
    uint64_t hi = 0;
    [[nodiscard]] bool valid() const noexcept { return lo != 0 || hi != 0; }
    [[nodiscard]] bool equals(ScrGuid o) const noexcept { return lo == o.lo && hi == o.hi; }
};
static_assert(sizeof(ScrGuid) == 16);

struct GuidKey {
    uint64_t lo = 0;
    uint64_t hi = 0;
    [[nodiscard]] bool operator==(const GuidKey& o) const noexcept { return lo == o.lo && hi == o.hi; }
};

struct GuidKeyHash {
    size_t operator()(const GuidKey& k) const noexcept {
        return static_cast<size_t>(k.lo ^ (k.hi * 0x9E3779B97F4A7C15ULL));
    }
};

struct alignas(16) Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float pad = 0.0f;
};
static_assert(sizeof(Vec3) == 16);

struct alignas(16) Mat44 {
    float m[16]{};
};
static_assert(sizeof(Mat44) == 64);

struct alignas(16) PedCreationParams {
    uint8_t raw[0x180]{};
};
static_assert(sizeof(PedCreationParams) == 0x180);

struct alignas(16) WeaponAddDesc {
    uint8_t raw[0x90]{};
};
static_assert(sizeof(WeaponAddDesc) == 0x90);

struct alignas(16) InvZeroCallback {
    uint8_t raw[0x110]{};
};
static_assert(sizeof(InvZeroCallback) == 0x110);

struct RawEntityPool {
    uintptr_t storage;
    uint32_t  stride;
    uint32_t  capacity;
    uint32_t  used;
    uint32_t  reserved;
    uintptr_t pages;
    uint64_t  free_head;
    uintptr_t slots;
    uint32_t  mask;
    uint32_t  padding;
};
static_assert(sizeof(RawEntityPool) == 0x38);

struct alignas(16) VehicleCreateRequest {
    uint64_t  model = 0;
    uint32_t  random_type = 0;
    uint32_t  reserved0 = 0;
    void*     variation = nullptr;
    uint32_t  variation_hash = 0;
    int32_t   region = -1;
    Vec3      position{};
    float     heading = 0.0f;
    float     ground_offset = 0.0f;
    uint8_t   flags[0x18]{};
    float     tuning = 0.0f;
    float     placement_radius = 3.0f;
    uint64_t  reserved1 = 0;
    uint32_t  mod_capacity = 9;
    uint32_t  mod_count = 0;
    uint32_t* mods = nullptr;
    uint32_t  inline_mods[9]{};
    uint32_t  reserved2[3]{};
    Vec3      rotation{};
    uint32_t  script_hash = 0;
    int32_t   source_index = -1;
    float     extra_tuning = 0.0f;
    uint32_t  reserved3 = 0;
};
static_assert(sizeof(VehicleCreateRequest) == 0xC0);

struct alignas(16) MetaPedOutfitHandle {
    uint32_t raw[4]{};
};

struct alignas(16) AlignedZero32 {
    uint8_t b[32]{};
};

struct DirectPedResult {
    ScrGuid   guid{};
    uintptr_t cped         = 0u;
    uintptr_t draw_handler = 0u;
    uint64_t  mi_hash64    = 0u;
    uint32_t  ecs_id       = 0u;
    uint32_t  outfit_hash  = 0u;
    bool      has_metaped  = false;
    bool      outfit_ok    = false;
};

// ============================================================================
// 2. Host Logging, HUD Hints, NativeCall Wrapper & Menu ABI 1.2 Bridge
// ============================================================================

const vise_host_api_v1* g_host = nullptr;
vise_handle_t           g_tick_handle{0, 0};
bool                    g_has_natives = false;
uintptr_t               g_game_base   = 0;

// Thread-safe vise-menu extension state (callbacks write atomics; on_tick applies!)
const vise_menu_ext_v1* g_menu_ext          = nullptr;
bool                    g_menu_mounted      = false;
float                   g_menu_retry_timer  = 0.0f;
float                   g_menu_info_timer   = 0.0f;
vise_menu_ext_handle_t  g_mh_submenu        = 0u;
vise_menu_ext_handle_t  g_mh_status_info    = 0u;
vise_menu_ext_handle_t  g_mh_director       = 0u;
vise_menu_ext_handle_t  g_mh_street_sweep   = 0u;
vise_menu_ext_handle_t  g_mh_horde_cap      = 0u;
vise_menu_ext_handle_t  g_mh_response_tier  = 0u;
vise_menu_ext_handle_t  g_mh_fear_mode      = 0u;
vise_menu_ext_handle_t  g_mh_world_mode     = 0u;
vise_menu_ext_handle_t  g_mh_cop_duty       = 0u;
vise_menu_ext_handle_t  g_mh_native_c4a     = 0u;
std::vector<vise_menu_ext_handle_t> g_menu_items;

std::atomic<int32_t> g_cmd_director{-1};
std::atomic<int32_t> g_cmd_street_sweep{-1};
std::atomic<int32_t> g_cmd_horde_cap{-1};
std::atomic<int32_t> g_cmd_response_tier{-1};
std::atomic<int32_t> g_cmd_fear_mode{-1};
std::atomic<int32_t> g_cmd_world_mode{-1};
std::atomic<int32_t> g_cmd_cop_duty{-1};
std::atomic<int32_t> g_cmd_native_c4a{-1};
std::atomic<bool>    g_cmd_spawn_wave{false};
std::atomic<bool>    g_cmd_dispatch_unit{false};
std::atomic<bool>    g_cmd_personal_van{false};
std::atomic<bool>    g_cmd_refresh_gore{false};
std::atomic<bool>    g_cmd_dump_diag{false};
std::atomic<bool>    g_cmd_clear_all{false};

vise_str_view_t make_view(std::string_view s) noexcept {
    return vise_str_view_t{s.data(), s.size()};
}

void log_fmt(vise_log_level_t level, const char* fmt, ...) noexcept {
    if (!g_host || !g_host->log) return;
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    const int n = std::vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (n > 0) {
        const size_t len = (static_cast<size_t>(n) < sizeof(buf))
                               ? static_cast<size_t>(n)
                               : (sizeof(buf) - 1u);
        g_host->log(g_host->ctx, level, vise_str_view_t{buf, len});
    }
}

bool is_vise_menu_open() noexcept {
    if (!g_menu_ext) return false;
    if (g_menu_ext->size >= (offsetof(vise_menu_ext_v1, is_menu_open) + sizeof(g_menu_ext->is_menu_open)) &&
        g_menu_ext->is_menu_open) {
        return g_menu_ext->is_menu_open() != 0;
    }
    return false;
}

struct NativeCall {
    vise_native_ctx_v1 ctx{};

    NativeCall() noexcept { ctx.size = sizeof(vise_native_ctx_v1); }

    void push_u64(uint64_t v) noexcept {
        if (ctx.arg_count < VISE_NATIVE_MAX_ARGS) ctx.args[ctx.arg_count++] = v;
    }
    void push_u32(uint32_t v) noexcept { push_u64(static_cast<uint64_t>(v)); }
    void push_i32(int32_t v) noexcept { push_u64(static_cast<uint64_t>(static_cast<uint32_t>(v))); }
    void push_bool(bool v) noexcept { push_u64(v ? 1ULL : 0ULL); }
    void push_f32(float v) noexcept { push_u64(static_cast<uint64_t>(std::bit_cast<uint32_t>(v))); }
    void push_ptr(const void* p) noexcept { push_u64(reinterpret_cast<uintptr_t>(p)); }
    void push_handle(ScrGuid h) noexcept { push_u64(h.lo); push_u64(h.hi); }
    void push_vec3(Vec3 v) noexcept {
        const uint64_t lo = static_cast<uint64_t>(std::bit_cast<uint32_t>(v.x)) |
                            (static_cast<uint64_t>(std::bit_cast<uint32_t>(v.y)) << 32);
        const uint64_t hi = static_cast<uint64_t>(std::bit_cast<uint32_t>(v.z));
        push_u64(lo);
        push_u64(hi);
    }

    [[nodiscard]] vise_status_t invoke_status(uint64_t hash) noexcept {
        if (!g_host || !g_host->invoke_native || !g_has_natives || hash == 0) {
            return VISE_ERR_UNAVAILABLE;
        }
        return g_host->invoke_native(g_host->ctx, hash, &ctx);
    }

    [[nodiscard]] bool invoke(uint64_t hash) noexcept {
        return invoke_status(hash) == VISE_OK;
    }

    [[nodiscard]] uint32_t ret_u32() const noexcept { return static_cast<uint32_t>(ctx.returns[0]); }
    [[nodiscard]] int32_t  ret_i32() const noexcept { return static_cast<int32_t>(static_cast<uint32_t>(ctx.returns[0])); }
    [[nodiscard]] bool     ret_bool() const noexcept { return static_cast<uint32_t>(ctx.returns[0]) != 0; }
    [[nodiscard]] float    ret_f32() const noexcept { return std::bit_cast<float>(static_cast<uint32_t>(ctx.returns[0])); }
    [[nodiscard]] ScrGuid  ret_handle() const noexcept { return ScrGuid{ctx.returns[0], ctx.returns[1]}; }
    [[nodiscard]] Vec3     ret_vec3() const noexcept {
        Vec3 out{};
        out.x = std::bit_cast<float>(static_cast<uint32_t>(ctx.returns[0] & 0xFFFFFFFFULL));
        out.y = std::bit_cast<float>(static_cast<uint32_t>(ctx.returns[0] >> 32));
        out.z = std::bit_cast<float>(static_cast<uint32_t>(ctx.returns[1] & 0xFFFFFFFFULL));
        return out;
    }
};

void show_hud_hint_fmt(const char* title, float seconds, const char* fmt, ...) noexcept {
    if (g_hash_vise_show_hint == 0 || !fmt) return;
    char body[240];
    va_list ap;
    va_start(ap, fmt);
    const int n = std::vsnprintf(body, sizeof(body), fmt, ap);
    va_end(ap);
    if (n <= 0 || body[0] == '\0') return;

    NativeCall c;
    c.push_ptr(title ? title : "");
    c.push_ptr(body);
    c.push_f32(std::clamp(seconds, 0.5f, 15.0f));
    (void)c.invoke(g_hash_vise_show_hint);
}

// ============================================================================
// 3. POD-Only SEH Helpers (Model ID, Weapons, Ped Factory, Gore, Rel, Pools)
// ============================================================================

bool is_exec_addr(uintptr_t addr) noexcept {
    if (addr < 0x10000u) return false;
    MEMORY_BASIC_INFORMATION mbi{};
    if (VirtualQuery(reinterpret_cast<LPCVOID>(addr), &mbi, sizeof(mbi)) != sizeof(mbi)) return false;
    if (mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) != 0) return false;
    constexpr DWORD kExecMask = PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    return (mbi.Protect & kExecMask) != 0;
}

bool seh_check_pe(uintptr_t base) noexcept {
    __try {
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
        if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew <= 0 || dos->e_lfanew > 0x1000) return false;
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + static_cast<size_t>(dos->e_lfanew));
        return nt->Signature == IMAGE_NT_SIGNATURE &&
               nt->OptionalHeader.Magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC &&
               nt->OptionalHeader.SizeOfImage == kTargetImageSize &&
               nt->FileHeader.TimeDateStamp == kTargetCoffTimestamp;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

uintptr_t find_game_image_base() noexcept {
    uintptr_t addr = 0x10000u;
    MEMORY_BASIC_INFORMATION mbi{};
    while (VirtualQuery(reinterpret_cast<LPCVOID>(addr), &mbi, sizeof(mbi)) == sizeof(mbi)) {
        const uintptr_t base = reinterpret_cast<uintptr_t>(mbi.BaseAddress);
        const bool ok = mbi.State == MEM_COMMIT &&
                        (mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) == 0 &&
                        (mbi.Type == MEM_IMAGE || mbi.Type == MEM_PRIVATE);
        if (ok && mbi.RegionSize >= 0x1000u && base == reinterpret_cast<uintptr_t>(mbi.AllocationBase)) {
            if (seh_check_pe(base)) return base;
        }
        const uintptr_t next = base + mbi.RegionSize;
        if (next <= addr) break;
        addr = next;
    }
    return 0;
}

uint32_t seh_resolve_model_id_any(uintptr_t base, uint64_t hash64) noexcept {
    if (base == 0u || hash64 == 0ULL || !is_exec_addr(base + kRvaGetModelIdFromHash64)) return 0u;
    __try {
        using GetIdFn = void (*)(uint64_t, uint32_t*, uint32_t);
        const auto get_id = reinterpret_cast<GetIdFn>(base + kRvaGetModelIdFromHash64);
        uint32_t model_id = 0x3FFFFFu;
        get_id(hash64, &model_id, 0u);
        if ((model_id & 0x3FFFFFu) == 0x3FFFFFu) get_id(hash64, &model_id, 1u);
        return ((model_id & 0x3FFFFFu) == 0x3FFFFFu) ? 0u : model_id;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0u;
    }
}

bool seh_arm_ped_with_weapon(uintptr_t base, uintptr_t cped, uint32_t weapon_hash32,
                             uint32_t* out_mode) noexcept {
    if (out_mode) *out_mode = 0u;
    if (base == 0u || cped < 0x10000u || weapon_hash32 == 0u) return false;

    const bool has_inv_alt  = is_exec_addr(base + kRvaGetPedInvAlt);
    const bool has_inv_main = is_exec_addr(base + kRvaGetPedInventory);
    const bool has_add_wep  = is_exec_addr(base + kRvaInvAddWeapon);
    const bool has_inner    = is_exec_addr(base + kRvaGiveWeaponInner);
    const bool has_equip    = is_exec_addr(base + kRvaEquipPedWeapon);

    __try {
        const uint32_t ent_id = *reinterpret_cast<const uint32_t*>(cped + 0x9Cu);
        bool granted = false;

        if (ent_id != 0u && has_add_wep) {
            const uintptr_t inv_fns[2] = {
                has_inv_alt ? (base + kRvaGetPedInvAlt) : 0u,
                has_inv_main ? (base + kRvaGetPedInventory) : 0u,
            };
            using GetInvFn = uintptr_t (*)(uint32_t);
            using AddWepFn = void (*)(uintptr_t, uint32_t*, const WeaponAddDesc*, const InvZeroCallback*);
            const auto add_wep = reinterpret_cast<AddWepFn>(base + kRvaInvAddWeapon);

            for (uintptr_t fn_addr : inv_fns) {
                if (fn_addr == 0u) continue;
                const uintptr_t inv = reinterpret_cast<GetInvFn>(fn_addr)(ent_id);
                if (inv <= 0x10000u) continue;

                uint32_t inv_id = 0u;
                const uintptr_t vt = *reinterpret_cast<const uintptr_t*>(inv);
                if (vt > 0x10000u) {
                    const uintptr_t get_id_addr = *reinterpret_cast<const uintptr_t*>(vt + 8u);
                    if (is_exec_addr(get_id_addr)) {
                        using GetInvIdFn = uint32_t (*)(uintptr_t);
                        inv_id = reinterpret_cast<GetInvIdFn>(get_id_addr)(inv);
                    }
                }

                struct Attempt { uint32_t mode; size_t hash_off; uint32_t target_inv_id; uint8_t bypass; };
                const Attempt attempts[5] = {
                    {1u, 0x64u, inv_id, 0u},
                    {2u, 0x64u, 0u,     0u},
                    {3u, 0x64u, inv_id, 1u},
                    {4u, 0x64u, 0u,     1u},
                    {5u, 0x60u, inv_id, 0u},
                };

                InvZeroCallback zero_cb{};
                const uint32_t one = 1u, two = 2u;
                for (const auto& a : attempts) {
                    WeaponAddDesc desc{};
                    std::memcpy(desc.raw + 0x28u, &one, sizeof(one));
                    std::memcpy(desc.raw + 0x2Cu, &one, sizeof(one));
                    std::memcpy(desc.raw + a.hash_off, &weapon_hash32, sizeof(weapon_hash32));
                    std::memcpy(desc.raw + 0x6Cu, &a.target_inv_id, sizeof(a.target_inv_id));
                    std::memcpy(desc.raw + 0x70u, &kWeaponAddReason, sizeof(kWeaponAddReason));
                    std::memcpy(desc.raw + 0x78u, &kDefaultSlotHash, sizeof(kDefaultSlotHash));
                    std::memcpy(desc.raw + 0x7Cu, &two, sizeof(two));
                    desc.raw[0x81u] = a.bypass;

                    uint32_t tx = 0u;
                    add_wep(inv + 0x190u, &tx, &desc, &zero_cb);
                    if (tx != 0u) {
                        granted = true;
                        if (out_mode) *out_mode = a.mode;
                        break;
                    }
                }
                if (granted) break;
            }
        }

        if (!granted && has_inner) {
            uint32_t out_tx = 0u;
            uint64_t cb1[8]{}, cb2[8]{};
            using GiveInnerFn = void (*)(uint32_t*, uintptr_t, uint32_t, uint32_t,
                                         uint8_t, const uint64_t*, const uint64_t*);
            reinterpret_cast<GiveInnerFn>(base + kRvaGiveWeaponInner)(
                &out_tx, cped, weapon_hash32, kWeaponAddReason, 0u, cb1, cb2);
            if (out_tx != 0u) {
                granted = true;
                if (out_mode) *out_mode = 9u;
            }
        }

        if (has_equip) {
            using EquipFn = void (*)(uintptr_t, uint32_t, uint8_t, uint8_t, uint8_t, uint8_t, uint8_t);
            reinterpret_cast<EquipFn>(base + kRvaEquipPedWeapon)(
                cped, weapon_hash32, 1u, 0u, 1u, 1u, 0u);
        }
        return granted;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void seh_equip_ped_weapon_direct(uintptr_t base, uintptr_t cped, uint32_t weapon_hash32) noexcept {
    if (base == 0u || cped < 0x10000u || weapon_hash32 == 0u) return;
    if (!is_exec_addr(base + kRvaEquipPedWeapon)) return;
    __try {
        using EquipFn = void (*)(uintptr_t, uint32_t, uint8_t, uint8_t, uint8_t, uint8_t, uint8_t);
        reinterpret_cast<EquipFn>(base + kRvaEquipPedWeapon)(
            cped, weapon_hash32, 1u, 0u, 1u, 1u, 0u);
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

bool seh_create_ped_direct(uintptr_t base, uint32_t model_id, const Mat44* mat,
                           DirectPedResult* out) noexcept {
    *out = {};
    if (base == 0u || model_id == 0u || !mat) return false;
    if (!is_exec_addr(base + kRvaPedParamsCtor) ||
        !is_exec_addr(base + kRvaCreatePedDirect) ||
        !is_exec_addr(base + kRvaAddPedToWorld) ||
        !is_exec_addr(base + kRvaEntityToGuid)) {
        return false;
    }

    const bool has_rand       = is_exec_addr(base + kRvaSetPedRandomVariation);
    const bool has_mp_check   = is_exec_addr(base + kRvaGetPedMetapedData);
    const bool has_pick       = is_exec_addr(base + kRvaPickRandomMetapedOutfit);
    const bool has_stream     = is_exec_addr(base + kRvaStreamApplyMetapedOutfit);
    const bool has_direct     = is_exec_addr(base + kRvaApplyMetapedOutfitDirect);
    const bool has_reset_alph = is_exec_addr(base + kRvaResetEntityAlpha);

    __try {
        PedCreationParams params{};
        using CtorFn = uint8_t* (*)(PedCreationParams*, const uint32_t*, const Mat44*);
        (void)reinterpret_cast<CtorFn>(base + kRvaPedParamsCtor)(&params, &model_id, mat);

        const uint16_t v00 = 1u;
        const uint32_t v04 = 7u;
        const uint16_t v08 = 6u;
        std::memcpy(params.raw + 0x00u, &v00, sizeof(v00));
        std::memcpy(params.raw + 0x04u, &v04, sizeof(v04));
        std::memcpy(params.raw + 0x08u, &v08, sizeof(v08));
        params.raw[0x60u] = 0u;
        params.raw[0x64u] = 1u;
        params.raw[0x69u] = 1u;

        using CreateFn = uintptr_t (*)(PedCreationParams*);
        const uintptr_t cped = reinterpret_cast<CreateFn>(base + kRvaCreatePedDirect)(&params);
        if (cped < 0x10000u) return false;

        if (has_rand) {
            using RandVarFn = void (*)(uintptr_t, uint32_t, uint32_t);
            reinterpret_cast<RandVarFn>(base + kRvaSetPedRandomVariation)(cped, 0u, 0u);
        }

        using AddWorldFn = void (*)(uintptr_t, uint32_t, uint32_t, uint32_t, uint64_t, uint8_t);
        reinterpret_cast<AddWorldFn>(base + kRvaAddPedToWorld)(cped, 0u, 0u, 0u, 0ULL, 0u);

        const uint32_t ent_id = *reinterpret_cast<const uint32_t*>(cped + 0x9Cu);
        bool is_mp = true;
        if (has_mp_check && ent_id != 0u) {
            using CheckMpFn = uintptr_t (*)(uint32_t);
            is_mp = reinterpret_cast<CheckMpFn>(base + kRvaGetPedMetapedData)(ent_id) > 0x10000u;
        }
        out->has_metaped = is_mp;

        if (is_mp && has_pick) {
            const uintptr_t mi = *reinterpret_cast<const uintptr_t*>(cped + 0x20u);
            const uint32_t live_mid = (mi > 0x10000u)
                                          ? *reinterpret_cast<const uint32_t*>(mi + 0x5Cu)
                                          : model_id;
            MetaPedOutfitHandle oh{};
            using PickFn = MetaPedOutfitHandle* (*)(MetaPedOutfitHandle*, uint32_t, const uint8_t*);
            (void)reinterpret_cast<PickFn>(base + kRvaPickRandomMetapedOutfit)(&oh, live_mid, nullptr);
            out->outfit_hash = oh.raw[0];

            if (oh.raw[0] != 0u || oh.raw[1] != 0u) {
                AlignedZero32 zero_a{};
                if (has_stream) {
                    uint32_t out_token[4]{};
                    using StreamApplyFn = void (*)(uint32_t*, uintptr_t, uint8_t,
                                                   const MetaPedOutfitHandle*, uint8_t,
                                                   const AlignedZero32*);
                    reinterpret_cast<StreamApplyFn>(base + kRvaStreamApplyMetapedOutfit)(
                        out_token, cped, 2u, &oh, 0u, &zero_a);
                    out->outfit_ok = true;
                } else if (has_direct) {
                    AlignedZero32 zero_b{};
                    using DirectApplyFn = uint8_t (*)(uintptr_t, const MetaPedOutfitHandle*,
                                                      uint8_t, uint32_t,
                                                      const AlignedZero32*, const AlignedZero32*);
                    (void)reinterpret_cast<DirectApplyFn>(base + kRvaApplyMetapedOutfitDirect)(
                        cped, &oh, 2u, 0u, &zero_a, &zero_b);
                    out->outfit_ok = true;
                }
            }
        }

        if (has_reset_alph) {
            using ResetAlphaFn = void (*)(uintptr_t);
            reinterpret_cast<ResetAlphaFn>(base + kRvaResetEntityAlpha)(cped);
        }

        const uintptr_t mi = *reinterpret_cast<const uintptr_t*>(cped + 0x20u);
        out->cped         = cped;
        out->ecs_id       = ent_id;
        out->draw_handler = *reinterpret_cast<const uintptr_t*>(cped + 0x28u);
        out->mi_hash64    = (mi > 0x10000u) ? *reinterpret_cast<const uint64_t*>(mi + 0x60u) : 0ULL;

        using ToGuidFn = void (*)(void*, ScrGuid*, int);
        ScrGuid tmp{};
        reinterpret_cast<ToGuidFn>(base + kRvaEntityToGuid)(reinterpret_cast<void*>(cped), &tmp, 2);
        out->guid = tmp;
        return tmp.valid();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

uintptr_t seh_find_cped_by_guid(uintptr_t base, ScrGuid target, uint32_t* out_ecs) noexcept {
    if (out_ecs) *out_ecs = 0u;
    if (base == 0u || !target.valid()) return 0u;
    __try {
        const auto* pool = *reinterpret_cast<const RawEntityPool* const*>(base + kRvaRawPedPool);
        if (!pool || !pool->slots || !pool->storage || pool->capacity == 0 || pool->capacity > 16384u) return 0u;
        const auto* slots = reinterpret_cast<const uint32_t*>(pool->slots);
        using ToGuidFn = void (*)(void*, ScrGuid*, int);
        const auto to_guid = reinterpret_cast<ToGuidFn>(base + kRvaEntityToGuid);

        for (uint32_t i = 0; i < pool->capacity; ++i) {
            if ((slots[i] & pool->mask) != pool->mask) continue;
            const uintptr_t cped = pool->storage + static_cast<size_t>(i) * pool->stride;
            if (*reinterpret_cast<const uint8_t*>(cped + 0x30u) != 3u) continue;
            if (*reinterpret_cast<const uintptr_t*>(cped + 0x20u) == 0u) continue;
            ScrGuid g{};
            to_guid(reinterpret_cast<void*>(cped), &g, 2);
            if (g.lo == target.lo && g.hi == target.hi) {
                if (out_ecs) *out_ecs = *reinterpret_cast<const uint32_t*>(cped + 0x9Cu);
                return cped;
            }
        }
        return 0u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0u;
    }
}

bool seh_destroy_ped_by_guid(uintptr_t base, ScrGuid target) noexcept {
    if (base == 0u || !target.valid()) return false;
    if (!is_exec_addr(base + kRvaDestroyEntity) || !is_exec_addr(base + kRvaEntityToGuid)) return false;

    __try {
        const auto* pool = *reinterpret_cast<const RawEntityPool* const*>(base + kRvaRawPedPool);
        if (!pool || !pool->slots || !pool->storage || pool->capacity == 0 || pool->capacity > 16384u) return false;
        const auto* slots = reinterpret_cast<const uint32_t*>(pool->slots);
        using ToGuidFn = void (*)(void*, ScrGuid*, int);
        const auto to_guid = reinterpret_cast<ToGuidFn>(base + kRvaEntityToGuid);

        for (uint32_t i = 0; i < pool->capacity; ++i) {
            if ((slots[i] & pool->mask) != pool->mask) continue;
            const uintptr_t cped = pool->storage + static_cast<size_t>(i) * pool->stride;
            if (*reinterpret_cast<const uint8_t*>(cped + 0x30u) != 3u) continue;
            if (*reinterpret_cast<const uintptr_t*>(cped + 0x20u) == 0u) continue;
            ScrGuid g{};
            to_guid(reinterpret_cast<void*>(cped), &g, 2);
            if (g.lo == target.lo && g.hi == target.hi) {
                using DestroyFn = void (*)(uintptr_t, uint8_t);
                reinterpret_cast<DestroyFn>(base + kRvaDestroyEntity)(cped, 0u);
                return true;
            }
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

uint32_t seh_read_cped_model_id(uintptr_t cped) noexcept {
    if (cped < 0x10000u) return 0u;
    __try {
        const uintptr_t mi = *reinterpret_cast<const uintptr_t*>(cped + 0x20u);
        if (mi < 0x10000u) return 0u;
        return *reinterpret_cast<const uint32_t*>(mi + 0x5Cu);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0u;
    }
}

int seh_apply_all_zombie_gore_packs(uintptr_t base, uintptr_t cped, uint32_t* out_first_hash) noexcept {
    if (out_first_hash) *out_first_hash = 0u;
    if (base == 0u || cped < 0x10000u || !is_exec_addr(base + kRvaApplyPedDamagePack)) return 0;

    __try {
        uint32_t local_hashes[8]{};
        int local_count = 0;

        if (is_exec_addr(base + kRvaVfxPedLookup1) &&
            is_exec_addr(base + kRvaVfxPedLookup2) &&
            is_exec_addr(base + kRvaVfxPedDamageEvents)) {
            const uintptr_t mi = *reinterpret_cast<const uintptr_t*>(cped + 0x20u);
            if (mi >= 0x10000u) {
                const uint32_t id1 = *reinterpret_cast<const uint32_t*>(mi + 0x288u);
                using LookupFn = uintptr_t (*)(uint32_t);
                const uintptr_t e1 = reinterpret_cast<LookupFn>(base + kRvaVfxPedLookup1)(id1);
                if (e1 >= 0x10000u) {
                    const uint32_t id2 = *reinterpret_cast<const uint32_t*>(e1);
                    const uintptr_t e2 = reinterpret_cast<LookupFn>(base + kRvaVfxPedLookup2)(id2);
                    if (e2 >= 0x10000u) {
                        const uint32_t id3 = *reinterpret_cast<const uint32_t*>(e2 + 0x0Cu);
                        const uintptr_t ev = reinterpret_cast<LookupFn>(base + kRvaVfxPedDamageEvents)(id3);
                        if (ev >= 0x10000u) {
                            constexpr uintptr_t kOffsets[5] = {0x74u, 0x1Cu, 0x38u, 0x64u, 0x68u};
                            for (uintptr_t off : kOffsets) {
                                const uint32_t h = *reinterpret_cast<const uint32_t*>(ev + off);
                                if (h == 0u) continue;
                                bool dup_local = false;
                                for (int j = 0; j < local_count; ++j) {
                                    if (local_hashes[j] == h) { dup_local = true; break; }
                                }
                                if (!dup_local && local_count < 8) local_hashes[local_count++] = h;
                                bool dup_cache = false;
                                for (int j = 0; j < g_cached_gore_count; ++j) {
                                    if (g_cached_gore_packs[j] == h) { dup_cache = true; break; }
                                }
                                if (!dup_cache && g_cached_gore_count < 8) g_cached_gore_packs[g_cached_gore_count++] = h;
                            }
                        }
                    }
                }
            }
        }

        for (int i = 0; i < g_cached_gore_count && local_count < 8; ++i) {
            const uint32_t h = g_cached_gore_packs[i];
            if (h == 0u) continue;
            bool dup = false;
            for (int j = 0; j < local_count; ++j) {
                if (local_hashes[j] == h) { dup = true; break; }
            }
            if (!dup) local_hashes[local_count++] = h;
        }

        using ApplyPackFn = void (*)(uintptr_t, uint32_t, float, float);
        const auto apply_pack = reinterpret_cast<ApplyPackFn>(base + kRvaApplyPedDamagePack);
        for (int i = 0; i < local_count; ++i) {
            apply_pack(cped, local_hashes[i], 0.0f, 1.0f);
            if (i == 0 && out_first_hash) *out_first_hash = local_hashes[i];
        }
        return local_count;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

bool seh_arm_zombie_rel_matrix(uintptr_t base, uint32_t player_rel,
                               uint32_t* out_chosen_hash, uint32_t* out_total_groups,
                               uint32_t* out_pairs) noexcept {
    __try {
        const uintptr_t arr = *reinterpret_cast<const uintptr_t*>(base + kRvaRelGroupArray);
        const uint16_t  cnt = *reinterpret_cast<const uint16_t*>(base + kRvaRelGroupCount);
        if (!arr || cnt == 0 || cnt > 300u) return false;

        *out_total_groups = cnt;

        uint8_t* z_grp = nullptr;
        uint32_t z_hash = 0;
        uint16_t z_idx = 0xFFFFu;

        auto is_reserved = [player_rel](uint32_t h) {
            return h == 0 || h == player_rel || h == kRelPlayer || h == kRelCop ||
                   h == kRelLaw || h == kRelMilitary || h == kRelNoneSentinel;
        };

        for (uint16_t i = 0; i < cnt; ++i) {
            const uintptr_t e = arr + static_cast<size_t>(i) * 0x10u;
            const uint32_t h = *reinterpret_cast<const uint32_t*>(e);
            uint8_t* ptr = *reinterpret_cast<uint8_t* const*>(e + 0x08u);
            if (!ptr || h != kRelZombieBuiltin || is_reserved(h)) continue;
            if (*reinterpret_cast<const uint32_t*>(ptr + 0x10u) != h) continue;
            const uint16_t idx = *reinterpret_cast<const uint16_t*>(ptr + 0x146u);
            if (idx < 300u) { z_grp = ptr; z_hash = h; z_idx = idx; break; }
        }

        if (!z_grp) {
            for (uint16_t i = 0; i < cnt; ++i) {
                const uintptr_t e = arr + static_cast<size_t>(i) * 0x10u;
                const uint32_t h = *reinterpret_cast<const uint32_t*>(e);
                uint8_t* ptr = *reinterpret_cast<uint8_t* const*>(e + 0x08u);
                if (!ptr || is_reserved(h)) continue;
                if (*reinterpret_cast<const uint32_t*>(ptr + 0x10u) != h) continue;
                const uint16_t idx = *reinterpret_cast<const uint16_t*>(ptr + 0x146u);
                if (idx >= 300u) continue;
                if (h == kRelMission2 || h == kRelPrisoner) { z_grp = ptr; z_hash = h; z_idx = idx; break; }
                z_grp = ptr; z_hash = h; z_idx = idx;
            }
        }

        if (!z_grp || z_idx >= 300u) return false;

        z_grp[0x148u] &= static_cast<uint8_t>(~0x40u);
        z_grp[0x14u + z_idx] = kAcqRespect;

        uint32_t pairs = 0;
        for (uint16_t i = 0; i < cnt; ++i) {
            const uintptr_t e = arr + static_cast<size_t>(i) * 0x10u;
            const uint32_t h = *reinterpret_cast<const uint32_t*>(e);
            uint8_t* ptr = *reinterpret_cast<uint8_t* const*>(e + 0x08u);
            if (!ptr || h == 0 || h == z_hash || h == kRelNoneSentinel) continue;
            if (*reinterpret_cast<const uint32_t*>(ptr + 0x10u) != h) continue;
            const uint16_t idx = *reinterpret_cast<const uint16_t*>(ptr + 0x146u);
            if (idx >= 300u) continue;

            z_grp[0x14u + idx] = kAcqHate;
            ptr[0x14u + z_idx] = kAcqHate;
            ++pairs;
        }

        *out_chosen_hash = z_hash;
        *out_pairs       = pairs;
        return pairs > 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_read_pool_stats(uintptr_t base, uintptr_t pool_rva,
                         uint32_t* out_cap, uint32_t* out_used) noexcept {
    __try {
        const auto* pool = *reinterpret_cast<const RawEntityPool* const*>(base + pool_rva);
        if (!pool || !pool->slots || !pool->storage || pool->capacity == 0 || pool->capacity > 16384u) {
            return false;
        }
        *out_cap  = pool->capacity;
        *out_used = pool->used;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_snapshot_pool(uintptr_t base, uintptr_t pool_rva, uint32_t* out_slots, uint32_t cap) noexcept {
    __try {
        const auto* pool = *reinterpret_cast<const RawEntityPool* const*>(base + pool_rva);
        if (!pool || !pool->slots || !pool->storage || pool->capacity != cap) return false;
        std::memcpy(out_slots, reinterpret_cast<const void*>(pool->slots),
                    static_cast<size_t>(cap) * sizeof(uint32_t));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

uint32_t seh_collect_new_entities_by_model(uintptr_t base, uintptr_t pool_rva,
                                           const uint32_t* prev_slots, uint32_t prev_cap,
                                           uint64_t expected_model, uint8_t expected_type,
                                           uintptr_t* out_ents, uint32_t max_out) noexcept {
    __try {
        const auto* pool = *reinterpret_cast<const RawEntityPool* const*>(base + pool_rva);
        if (!pool || !pool->slots || !pool->storage || pool->capacity != prev_cap) return 0;
        const auto* slots = reinterpret_cast<const uint32_t*>(pool->slots);
        uint32_t n = 0;
        for (uint32_t i = 0; i < pool->capacity && n < max_out; ++i) {
            const uint32_t cur = slots[i];
            if ((cur & pool->mask) != pool->mask || cur == prev_slots[i]) continue;
            const uintptr_t ent = pool->storage + static_cast<size_t>(i) * pool->stride;
            if (expected_type != 0 && *reinterpret_cast<const uint8_t*>(ent + 0x30u) != expected_type) continue;
            const auto* mi = *reinterpret_cast<const uint8_t* const*>(ent + 0x20u);
            if (!mi) continue;
            if (*reinterpret_cast<const uint64_t*>(mi + 0x60u) != expected_model) continue;
            out_ents[n++] = ent;
        }
        return n;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

uint32_t seh_collect_live_peds(uintptr_t base, uintptr_t* out_cpeds, uint32_t* out_ecs, uint32_t max_out) noexcept {
    __try {
        const auto* pool = *reinterpret_cast<const RawEntityPool* const*>(base + kRvaRawPedPool);
        if (!pool || !pool->slots || !pool->storage || pool->capacity == 0 || pool->capacity > 16384u) return 0;
        const auto* slots = reinterpret_cast<const uint32_t*>(pool->slots);
        uint32_t n = 0;
        for (uint32_t i = 0; i < pool->capacity && n < max_out; ++i) {
            if ((slots[i] & pool->mask) != pool->mask) continue;
            const uintptr_t cped = pool->storage + static_cast<size_t>(i) * pool->stride;
            if (*reinterpret_cast<const uint8_t*>(cped + 0x30u) != 3u) continue;
            if (*reinterpret_cast<const uintptr_t*>(cped + 0x20u) == 0) continue;
            const uint32_t ecs = *reinterpret_cast<const uint32_t*>(cped + 0x9Cu);
            if ((ecs & 0x3E0000u) != 0x60000u) continue;
            out_cpeds[n] = cped;
            out_ecs[n]   = ecs;
            ++n;
        }
        return n;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

bool seh_read_ped_slot(uintptr_t base, uint32_t* io_cursor, uintptr_t* out_cped, uint32_t* out_ecs) noexcept {
    __try {
        const auto* pool = *reinterpret_cast<const RawEntityPool* const*>(base + kRvaRawPedPool);
        if (!pool || !pool->slots || !pool->storage || pool->capacity == 0) return false;
        if (*io_cursor >= pool->capacity) *io_cursor = 0;
        const uint32_t idx = (*io_cursor)++;
        const auto* slots = reinterpret_cast<const uint32_t*>(pool->slots);
        if ((slots[idx] & pool->mask) != pool->mask) return false;
        const uintptr_t cped = pool->storage + static_cast<size_t>(idx) * pool->stride;
        if (*reinterpret_cast<const uint8_t*>(cped + 0x30u) != 3u) return false;
        if (*reinterpret_cast<const uintptr_t*>(cped + 0x20u) == 0) return false;
        const uint32_t ecs = *reinterpret_cast<const uint32_t*>(cped + 0x9Cu);
        if ((ecs & 0x3E0000u) != 0x60000u) return false;
        *out_cped = cped;
        *out_ecs  = ecs;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_entity_to_guid(uintptr_t base, uintptr_t entity_ptr, ScrGuid* out_guid) noexcept {
    __try {
        using Fn = void (*)(void*, ScrGuid*, int);
        ScrGuid tmp{};
        reinterpret_cast<Fn>(base + kRvaEntityToGuid)(reinterpret_cast<void*>(entity_ptr), &tmp, 2);
        *out_guid = tmp;
        return tmp.valid();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_submit_vehicle_create(uintptr_t base, VehicleCreateRequest* req) noexcept {
    __try {
        using Fn = uint32_t (*)(VehicleCreateRequest*, const void*, int*);
        void* callbacks[12]{};
        int status = 0;
        const uint32_t id = reinterpret_cast<Fn>(base + kRvaVehicleCreateSubmit)(req, callbacks, &status);
        return id != 0xFFFFFFFFu && status == 5;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// ============================================================================
// 4. Prototype State & Unified Spawner Queues
// ============================================================================

enum class PedSpawnStage { Idle, Streaming, Pacing };
enum class PedSpawnRole  { CloseWave = 0, CrowdOutbreak = 1 };
enum class ZombieOrigin  { Crowd = 0, Wave = 1, Conv = 2, Infected = 3, Reanim = 4 };
enum class VehStage      { Idle, Streaming, WaitingPool };
enum class WorldMode     { Normal = 0, StormyPandemic = 1, GhostTown = 2 };
enum class FearMode {
    Natural911Only = 0,
    FleeAnd911     = 1,
    MassPanic100   = 2,
};

const char* fear_mode_name(FearMode m) noexcept {
    switch (m) {
        case FearMode::Natural911Only: return "0: NATURAL AI + 911 WITNESSES";
        case FearMode::FleeAnd911:     return "1: PANIC 80 pct + 911 WITNESSES";
        case FearMode::MassPanic100:   return "2: MASS PANIC 100 pct + 911";
    }
    return "Unknown";
}

const char* response_level_name(int lvl) noexcept {
    switch (lvl) {
        case 0: return "0: OFF (Ambient Cops Only)";
        case 1: return "1: TIER 1 (Cruiser / Tactical SUV)";
        case 2: return "2: TIER 2 (SUV / Fire Pumper)";
        case 3: return "3: TIER 3 (SUV / SWAT Riot)";
        case 4: return "4: TIER 4 (Heavy SWAT Riot & SUV)";
        case 5: return "5: TIER 5 (Hauners APC + SWAT Riot)";
    }
    return "Unknown";
}

const char* zombie_origin_tag(ZombieOrigin o) noexcept {
    switch (o) {
        case ZombieOrigin::Crowd:    return "[CROWD]";
        case ZombieOrigin::Wave:     return "[WAVE]";
        case ZombieOrigin::Conv:     return "[CONV]";
        case ZombieOrigin::Infected: return "[INFECT]";
        case ZombieOrigin::Reanim:   return "[REANIM]";
    }
    return "[INFECT]";
}

struct TrackedZombie {
    ScrGuid      handle{};
    uint32_t     ecs_handle           = 0;
    ScrGuid      current_target{};
    ZombieOrigin origin               = ZombieOrigin::Crowd;
    bool         is_direct_spawned    = false;
    bool         is_ambient_outbreak  = false;
    bool         nav_catching_up      = false;
    bool         closing_far          = true;
    bool         has_gore_applied     = false;
    int          gore_refresh_stage   = 0;
    float        gore_reapply_timer   = 0.0f;
    float        sprint_rate          = 1.28f;
    float        task_refresh_timer   = 0.0f;
    float        queue_stall_timer    = 0.0f;
    float        queue_break_cooldown = 0.0f;
    float        flank_rush_timer     = 0.0f;
    float        downed_stall_timer   = 0.0f;
    float        next_groan_timer     = 3.0f;
    bool         from_cop             = false;
};

struct PendingInfection {
    ScrGuid  handle{};
    uint32_t ecs_handle      = 0;
    uint32_t model_id        = 0;
    float    incubation_left = 5.0f;
    bool     was_cop         = false;
};

struct PendingReanimation {
    ScrGuid  handle{};
    uint32_t ecs_handle      = 0;
    uint32_t model_id        = 0;
    float    reanim_left     = 4.5f;
    bool     was_dead        = false;
    bool     was_cop         = false;
    bool     getting_up      = false;
    float    getup_timer     = 0.0f;
};

enum class DriverPhase { Lunge = 0, SlumpCrash = 1, DoorCheck = 2, OnGroundWait = 3 };

struct TurningDriver {
    ScrGuid     ped{};
    uint32_t    ecs           = 0u;
    uint32_t    model_id      = 0u;
    ScrGuid     veh{};
    DriverPhase phase         = DriverPhase::Lunge;
    float       phase_timer   = 0.0f;
    float       lunge_dur     = 0.70f;
    float       stopped_timer = 0.0f;
    float       steer_bias    = 0.0f;
    float       peak_speed    = 0.0f;
    bool        impacted      = false;
    bool        horn_stopped  = false;
    bool        phys_restored = false;
    bool        door_opened   = false;
    bool        fell_naturally = false;
};

struct TrackedCop {
    ScrGuid     handle{};
    ScrGuid     assigned_veh{};
    ScrGuid     current_target{};
    Vec3        drive_dest{};
    uint32_t    weapon_hash      = 0u;
    const char* weapon_name      = "";
    uint32_t    grant_mode       = 0u;
    int         equip_retries    = 8;
    float       drive_timer      = 0.0f;
    float       reroute_timer    = 0.0f;
    float       stuck_timer      = 0.0f;
    float       idle_clear_timer = 0.0f;
    bool        is_driver        = false;
    bool        en_route         = false;
    bool        area_clear       = false;
    bool        armed            = false;
    bool        equipped_live    = false;
    bool        is_swat          = false;
    bool        is_diverted      = false;
    float       bailout_timer    = 0.0f;
};

struct DispatchedVan {
    ScrGuid handle{};
    float   idle_timer  = 0.0f;
    bool    is_diverted = false;
};

struct PersistentCorpse {
    ScrGuid handle{};
    bool    has_gore = true;
};

struct QueuedPedItem {
    PedSpawnRole role     = PedSpawnRole::CloseWave;
    uint32_t     model_id = 0;
    const char*  name     = "";
    Vec3         pos{};
    Vec3         look_at{};
};

struct UnifiedPedSpawner {
    PedSpawnStage              stage = PedSpawnStage::Idle;
    std::vector<QueuedPedItem> queue;
    size_t                     index = 0;
    float                      timer = 0.0f;
};

struct PendingVehSpawn {
    VehStage              stage       = VehStage::Idle;
    uint64_t              model       = 0;
    Vec3                  pos{};
    float                 heading     = 0.0f;
    float                 timer       = 0.0f;
    bool                  is_dispatch = false;
    Vec3                  drive_dest{};
    int                   want_cops   = 0;
    bool                  use_swat    = false;
    std::vector<uint32_t> snap;
};

struct LivingHuman {
    ScrGuid  guid;
    uint32_t ecs;
    Vec3     pos;
};

// Forward declarations across Sections 7-10
void detach_alpha_c4a(const char* reason, bool keep_mode_on, float cooldown_sec = 1.0f) noexcept;
void tick_optional_native_c4a(ScrGuid player_ped, Vec3 ppos) noexcept;
void set_optional_native_c4a(ScrGuid player_ped, Vec3 ppos, bool enable) noexcept;
bool is_pos_in_player_travel_path(Vec3 cand, Vec3 ppos, float vx, float vy, float spd) noexcept;
bool is_pos_in_camera_fov(Vec3 cand, Vec3 ppos, float cam_fx, float cam_fy, float max_dist) noexcept;
bool pick_long_range_road_node(Vec3 ppos, float vx, float vy, float spd,
                               float cam_fx, float cam_fy,
                               Vec3 target_pos, Vec3* out_pos, float* out_heading_rad) noexcept;
void seat_ground_crew_immediately(ScrGuid veh, Vec3 drive_dest, int want_cops, bool use_swat, Vec3 ppos) noexcept;
void sync_menu_ui_values() noexcept;
void try_mount_vise_menu() noexcept;
void unmount_vise_menu() noexcept;

bool                         g_world_ready             = false;
float                        g_ready_timer             = 0.0f;
float                        g_session_time            = 0.0f;
float                        g_pe_retry_timer          = 0.0f;
int                          g_pe_retry_count          = 0;
bool                         g_has_prev_player_pos     = false;
Vec3                         g_prev_player_pos{};
float                        g_smooth_vel_x            = 0.0f;
float                        g_smooth_vel_y            = 0.0f;
float                        g_smooth_speed            = 0.0f;
float                        g_cam_fwd_x               = 0.0f;
float                        g_cam_fwd_y               = 1.0f;

bool                         g_ambient_horde_on        = false;
bool                         g_outbreak_on             = false;
FearMode                     g_fear_mode               = FearMode::FleeAnd911;
bool                         g_cop_duty                = false;
WorldMode                    g_world_mode              = WorldMode::Normal;
size_t                       g_horde_preset_idx        = 0u;
int                          g_response_level          = 1;
bool                         g_factions_ready          = false;
bool                         g_law_dispatch_armed      = false;
uint32_t                     g_zombie_rel_group        = 0;
uint32_t                     g_rel_pairs_armed         = 0;
uint32_t                     g_rng_state               = 0x6D2B79F5u;
float                        g_ambient_timer           = 0.0f;
float                        g_wave_cooldown           = 10.0f;
float                        g_brain_timer             = 0.0f;
int                          g_brain_tick_counter      = 0;
float                        g_weapon_lock_timer       = 0.0f;
float                        g_infection_timer         = 0.0f;
float                        g_gore_budget_timer       = 0.0f;
float                        g_cop_tick_timer          = 0.0f;
float                        g_law_dispatch_cooldown   = 0.0f;
float                        g_911_global_cooldown     = 0.0f;
float                        g_groan_global_cooldown   = 0.0f;
float                        g_driver_turn_timer       = 6.0f;
uint32_t                     g_flee_scan_cursor        = 0;

int                          g_total_converted         = 0;
int                          g_total_wave_spawn        = 0;
int                          g_total_ambient_spawn     = 0;
int                          g_total_cruising_converts = 0;
int                          g_total_infected_drivers  = 0;
int                          g_total_bite_turns        = 0;
int                          g_total_reanims           = 0;
int                          g_total_queue_breaks      = 0;
int                          g_total_gore_recycled     = 0;
int                          g_last_gore_live_count    = 0;
int                          g_last_gore_corpse_count  = 0;
int                          g_total_rel_fixes         = 0;
int                          g_total_groans            = 0;
int                          g_total_peds_destroyed    = 0;
int                          g_total_vans_deleted      = 0;
int                          g_total_weapons_stripped  = 0;
int                          g_total_911_calls         = 0;
int                          g_total_drivein_units     = 0;
int                          g_total_diverted_cruisers = 0;
int                          g_total_cops_spawned      = 0;
int                          g_total_safe_aborts       = 0;
int                          g_skipped_mission         = 0;
int                          g_total_retargets         = 0;
int                          g_total_flee_orders       = 0;
int                          g_total_driver_panics     = 0;
int                          g_total_brave_kept        = 0;
int                          g_total_riots             = 0;
bool                         g_offline_logged          = false;

std::vector<TrackedZombie>                    g_zombies;
std::vector<PendingInfection>                 g_incubating;
std::vector<PendingReanimation>               g_reanimating;
std::vector<TurningDriver>                    g_turning_drivers;
std::vector<TrackedCop>                       g_dispatched_cops;
std::vector<DispatchedVan>                    g_dispatched_vans;
std::vector<PersistentCorpse>                 g_dead_direct_peds;
std::vector<LivingHuman>                      g_cached_humans;
std::unordered_set<GuidKey, GuidKeyHash>      g_ever_zombie_keys;
std::unordered_set<uint32_t>                  g_ever_zombie_ecs;
std::unordered_set<uint32_t>                  g_turned_driver_ecs;
std::unordered_map<uint32_t, float>           g_flee_next_check;
std::unordered_map<uint32_t, int32_t>         g_civ_baseline_hp;
std::unordered_map<uint32_t, int>             g_wep_strip_attempts;
UnifiedPedSpawner                             g_ped_spawner{};
PendingVehSpawn                               g_veh_spawn{};

bool g_prev_minus = false, g_prev_eq = false, g_prev_nine = false, g_prev_zero = false, g_prev_del = false;
bool g_prev_f1 = false, g_prev_f3 = false, g_prev_f8 = false, g_prev_f9 = false, g_prev_f12 = false;
bool g_prev_lbr = false, g_prev_rbr = false, g_prev_bsl = false;

const HordeCapPreset& active_horde_preset() noexcept {
    return kHordePresets[g_horde_preset_idx % kHordePresets.size()];
}

bool key_just_pressed(int vk, bool& prev) noexcept {
    if (is_vise_menu_open()) {
        prev = (GetAsyncKeyState(vk) & 0x8000) != 0;
        return false;
    }
    const bool down = (GetAsyncKeyState(vk) & 0x8000) != 0;
    const bool edge = down && !prev;
    prev = down;
    return edge;
}

uint32_t next_rng() noexcept {
    uint32_t x = g_rng_state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    g_rng_state = x;
    return x;
}

float next_rng_01() noexcept {
    return static_cast<float>(next_rng() & 0x00FFFFFFu) / static_cast<float>(0x01000000u);
}

bool is_finite_vec3(Vec3 v) noexcept {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

float dist_sq(Vec3 a, Vec3 b) noexcept {
    const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return dx * dx + dy * dy + dz * dz;
}

bool is_known_law_rel_group(uint32_t rel) noexcept {
    return (rel == kRelCop || rel == kRelLaw || rel == kRelMilitary);
}

void mark_ever_zombie(ScrGuid h, uint32_t ecs) noexcept {
    if (g_ever_zombie_keys.size() > 4096u) {
        g_ever_zombie_keys.clear();
        g_ever_zombie_ecs.clear();
        for (const auto& z : g_zombies) {
            if (z.handle.valid()) g_ever_zombie_keys.insert(GuidKey{z.handle.lo, z.handle.hi});
            if (z.ecs_handle != 0u) g_ever_zombie_ecs.insert(z.ecs_handle);
        }
        for (const auto& d : g_dead_direct_peds) {
            if (d.handle.valid()) g_ever_zombie_keys.insert(GuidKey{d.handle.lo, d.handle.hi});
        }
    }
    if (h.valid()) g_ever_zombie_keys.insert(GuidKey{h.lo, h.hi});
    if (ecs != 0u) g_ever_zombie_ecs.insert(ecs);
}

bool was_ever_zombie(ScrGuid h, uint32_t ecs) noexcept {
    if (h.valid() && g_ever_zombie_keys.find(GuidKey{h.lo, h.hi}) != g_ever_zombie_keys.end()) return true;
    if (ecs != 0u && g_ever_zombie_ecs.find(ecs) != g_ever_zombie_ecs.end()) return true;
    return false;
}

bool snapshot_pool_vec(uintptr_t pool_rva, std::vector<uint32_t>& out) {
    uint32_t cap = 0, used = 0;
    if (!seh_read_pool_stats(g_game_base, pool_rva, &cap, &used)) return false;
    out.resize(cap);
    return seh_snapshot_pool(g_game_base, pool_rva, out.data(), cap);
}

bool has_ped_pool_headroom() noexcept {
    uint32_t cap = 0, used = 0;
    if (!seh_read_pool_stats(g_game_base, kRvaRawPedPool, &cap, &used) || cap == 0u) return false;
    return (used * 100u) < (cap * 82u);
}

bool has_veh_pool_headroom() noexcept {
    uint32_t cap = 0, used = 0;
    if (!seh_read_pool_stats(g_game_base, kRvaRawVehiclePool, &cap, &used) || cap == 0u) return false;
    return (used * 100u) < (cap * 85u);
}

// ============================================================================
// 5. Gameplay, Camera-Vector, Rolling-Start, Decal & Cleanup Helpers
// ============================================================================

ScrGuid get_player_ped() noexcept {
    NativeCall c;
    return c.invoke(nat::PLAYER_PED_ID) ? c.ret_handle() : ScrGuid{};
}

bool is_world_live_and_faded_in() noexcept {
    NativeCall faded;
    if (!faded.invoke(nat::IS_SCREEN_FADED_IN) || !faded.ret_bool()) return false;
    NativeCall playing;
    playing.push_i32(0);
    return playing.invoke(nat::IS_PLAYER_PLAYING) && playing.ret_bool();
}

bool does_entity_exist(ScrGuid h) noexcept {
    if (!h.valid()) return false;
    NativeCall c;
    c.push_handle(h);
    return c.invoke(nat::DOES_ENTITY_EXIST) && c.ret_bool();
}

bool is_mission_entity(ScrGuid h) noexcept {
    if (g_hash_is_mission_entity == 0 || !h.valid()) return false;
    NativeCall c;
    c.push_handle(h);
    return c.invoke(g_hash_is_mission_entity) && c.ret_bool();
}

bool is_ped_human(ScrGuid h) noexcept {
    if (g_hash_is_ped_human == 0 || !h.valid()) return true;
    NativeCall c;
    c.push_handle(h);
    return c.invoke(g_hash_is_ped_human) && c.ret_bool();
}

bool is_ped_ragdoll(ScrGuid h) noexcept {
    if (g_hash_is_ped_ragdoll == 0 || !h.valid()) return false;
    NativeCall c;
    c.push_handle(h);
    return c.invoke(g_hash_is_ped_ragdoll) && c.ret_bool();
}

void clear_ped_tasks_soft(ScrGuid h) noexcept {
    if (g_hash_clear_ped_tasks == 0 || !h.valid()) return;
    NativeCall c;
    c.push_handle(h);
    c.push_bool(false);
    c.push_bool(false);
    (void)c.invoke(g_hash_clear_ped_tasks);
}

void set_blocking_non_temp_events(ScrGuid ped, bool block) noexcept {
    if (!ped.valid()) return;
    NativeCall c;
    c.push_handle(ped);
    c.push_bool(block);
    (void)c.invoke(nat::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS);
}

void set_ped_config_flag_safe(ScrGuid h, int32_t flag, bool val) noexcept {
    if (g_hash_set_ped_config_flag == 0 || !h.valid()) return;
    NativeCall c;
    c.push_handle(h);
    c.push_i32(flag);
    c.push_bool(val);
    (void)c.invoke(g_hash_set_ped_config_flag);
}

int32_t get_entity_health(ScrGuid h) noexcept {
    if (g_hash_get_entity_health == 0 || !h.valid()) return -1;
    NativeCall c;
    c.push_handle(h);
    return c.invoke(g_hash_get_entity_health) ? c.ret_i32() : -1;
}

float get_entity_speed(ScrGuid h) noexcept {
    if (!h.valid()) return 0.0f;
    NativeCall c;
    c.push_handle(h);
    return c.invoke(nat::GET_ENTITY_SPEED) ? c.ret_f32() : 0.0f;
}

bool is_ped_performing_melee_action(ScrGuid h) noexcept {
    if (!h.valid()) return false;
    NativeCall c;
    c.push_handle(h);
    return c.invoke(nat::IS_PED_PERFORMING_MELEE_ACTION) && c.ret_bool();
}

ScrGuid get_melee_target_for_ped(ScrGuid h) noexcept {
    if (!h.valid()) return ScrGuid{};
    NativeCall c;
    c.push_handle(h);
    return c.invoke(nat::GET_MELEE_TARGET_FOR_PED) ? c.ret_handle() : ScrGuid{};
}

void clear_ped_blood_damage(ScrGuid h) noexcept {
    if (!h.valid()) return;
    NativeCall c;
    c.push_handle(h);
    (void)c.invoke(nat::CLEAR_PED_BLOOD_DAMAGE);
}

bool is_ped_bloody(ScrGuid h) noexcept {
    if (!h.valid()) return false;
    NativeCall c;
    c.push_handle(h);
    return c.invoke(nat::IS_PED_BLOODY) && c.ret_bool();
}

void set_entity_health_safe(ScrGuid h, int32_t hp) noexcept {
    if (!h.valid() || !does_entity_exist(h)) return;
    NativeCall c;
    c.push_handle(h);
    c.push_i32(hp);
    c.push_handle(ScrGuid{});
    c.push_bool(false);
    c.push_bool(false);
    (void)c.invoke(nat::SET_ENTITY_HEALTH);
}

Vec3 get_entity_coords(ScrGuid h) noexcept {
    NativeCall c;
    c.push_handle(h);
    c.push_bool(true);
    return c.invoke(nat::GET_ENTITY_COORDS) ? c.ret_vec3() : Vec3{};
}

Vec3 get_entity_forward(ScrGuid h) noexcept {
    NativeCall c;
    c.push_handle(h);
    return c.invoke(nat::GET_ENTITY_FORWARD_VECTOR) ? c.ret_vec3() : Vec3{0.0f, 1.0f, 0.0f, 0.0f};
}

void update_gameplay_cam_forward(ScrGuid player_ped, Vec3 ppos) noexcept {
    NativeCall cc;
    if (cc.invoke(nat::GET_GAMEPLAY_CAM_COORD)) {
        const Vec3 cam = cc.ret_vec3();
        if (is_finite_vec3(cam)) {
            const float dx = ppos.x - cam.x;
            const float dy = ppos.y - cam.y;
            const float len = std::sqrt(dx * dx + dy * dy);
            if (len >= 0.70f && len < 60.0f) {
                g_cam_fwd_x = dx / len;
                g_cam_fwd_y = dy / len;
                return;
            }
        }
    }
    const Vec3 fwd = get_entity_forward(player_ped);
    const float flen = std::sqrt(fwd.x * fwd.x + fwd.y * fwd.y);
    if (flen > 0.001f) {
        g_cam_fwd_x = fwd.x / flen;
        g_cam_fwd_y = fwd.y / flen;
    }
}

float get_entity_heading_rad(ScrGuid h) noexcept {
    NativeCall c;
    c.push_handle(h);
    return c.invoke(nat::GET_ENTITY_HEADING) ? c.ret_f32() : 0.0f;
}

bool is_ped_dead(ScrGuid h) noexcept {
    if (!h.valid()) return true;
    NativeCall c;
    c.push_handle(h);
    c.push_bool(true);
    return c.invoke(nat::IS_PED_DEAD_OR_DYING) && c.ret_bool();
}

ScrGuid get_vehicle_ped_is_using(ScrGuid ped) noexcept {
    if (!ped.valid()) return ScrGuid{};
    NativeCall c;
    c.push_handle(ped);
    c.push_bool(false);
    return c.invoke(nat::GET_VEHICLE_PED_IS_USING) ? c.ret_handle() : ScrGuid{};
}

bool is_ped_in_any_vehicle(ScrGuid h) noexcept {
    return get_vehicle_ped_is_using(h).valid();
}

bool is_ped_in_combat(ScrGuid ped, ScrGuid target) noexcept {
    if (!ped.valid() || !target.valid()) return false;
    NativeCall c;
    c.push_handle(ped);
    c.push_handle(target);
    return c.invoke(nat::IS_PED_IN_COMBAT) && c.ret_bool();
}

bool is_ped_fleeing(ScrGuid h) noexcept {
    NativeCall c;
    c.push_handle(h);
    return c.invoke(nat::IS_PED_FLEEING) && c.ret_bool();
}

bool is_ped_armed_firearm(ScrGuid h) noexcept {
    NativeCall c;
    c.push_handle(h);
    c.push_i32(4);
    return c.invoke(nat::IS_PED_ARMED) && c.ret_bool();
}

bool has_ped_got_weapon(ScrGuid h, uint32_t wep_hash) noexcept {
    if (g_hash_has_ped_got_weapon == 0 || !h.valid() || wep_hash == 0u) return false;
    NativeCall c;
    c.push_handle(h);
    c.push_u32(wep_hash);
    c.push_i32(0);
    c.push_bool(false);
    return c.invoke(g_hash_has_ped_got_weapon) && c.ret_bool();
}

void equip_and_refill_firearm(ScrGuid ped, uint32_t wep_hash) noexcept {
    if (!ped.valid() || wep_hash == 0u) return;
    {
        NativeCall eq;
        eq.push_handle(ped); eq.push_u32(wep_hash); eq.push_bool(true);
        eq.push_i32(0); eq.push_bool(false); eq.push_bool(false); eq.push_i32(4);
        (void)eq.invoke(nat::SET_CURRENT_PED_WEAPON);
    }
    { NativeCall rf; rf.push_handle(ped); (void)rf.invoke(nat::REFILL_AMMO_CURRENT_WEAPON); }
}

uint32_t get_ped_rel_group(ScrGuid h) noexcept {
    NativeCall c;
    c.push_handle(h);
    return c.invoke(nat::GET_PED_RELATIONSHIP_GROUP_HASH) ? c.ret_u32() : 0u;
}

int32_t get_rel_between_peds(ScrGuid a, ScrGuid b) noexcept {
    NativeCall c;
    c.push_handle(a);
    c.push_handle(b);
    return c.invoke(nat::GET_RELATIONSHIP_BETWEEN_PEDS) ? c.ret_i32() : -1;
}

int32_t law_get_wanted_incident_for_ped(ScrGuid ped) noexcept {
    if (!ped.valid()) return -1;
    NativeCall c;
    c.push_handle(ped);
    c.push_i32(0);
    c.push_bool(false);
    return c.invoke(nat::LAW_GET_WANTED_INCIDENT_FOR_PED) ? c.ret_i32() : -1;
}

void lock_zombie_faction(ScrGuid ped) noexcept {
    if (!ped.valid() || g_zombie_rel_group == 0u) return;
    { NativeCall def; def.push_handle(ped); def.push_u32(g_zombie_rel_group); (void)def.invoke(nat::SET_PED_RELATIONSHIP_GROUP_DEFAULT); }
    { NativeCall cur; cur.push_handle(ped); cur.push_u32(g_zombie_rel_group); (void)cur.invoke(nat::SET_PED_RELATIONSHIP_GROUP_HASH); }
}

void mute_zombie_human_speech(ScrGuid ped) noexcept {
    if (!ped.valid()) return;
    set_ped_config_flag_safe(ped, kPcfPreventAllMeleeTaunts, true);
    set_ped_config_flag_safe(ped, kPcfDisableTalk,           true);
    { NativeCall sp; sp.push_handle(ped); sp.push_bool(true); (void)sp.invoke(nat::AUDIO_SET_SPEECH_DISABLED_FOR_PED); }
    { NativeCall st; st.push_handle(ped); st.push_bool(true); (void)st.invoke(nat::AUDIO_STOP_PED_SPEAKING); }
}

void play_zombie_groan(ScrGuid ped) noexcept {
    if (!ped.valid()) return;
    const int32_t pain_id = kGroanPainIds[static_cast<size_t>(next_rng()) % kGroanPainIds.size()];
    NativeCall c;
    c.push_handle(ped);
    c.push_i32(pain_id);
    c.push_f32(0.0f);
    c.push_bool(true);
    if (c.invoke(nat::AUDIO_PLAY_PAIN)) ++g_total_groans;
}

struct alignas(16) RagdollRequestBlock {
    uint32_t type_hash = 0x4349E22Bu; // JOAAT32("relax")
    int32_t  min_ms    = 400;
    int32_t  max_ms    = 750;
    int32_t  mode      = 0;
    uint64_t pad[14]{};
};
static_assert(sizeof(RagdollRequestBlock) == 128);

bool request_relax_ragdoll(ScrGuid ped, int32_t min_ms, int32_t max_ms) noexcept {
    if (!ped.valid() || !does_entity_exist(ped)) return false;
    RagdollRequestBlock blk{};
    blk.type_hash = 0x4349E22Bu;
    blk.min_ms    = min_ms;
    blk.max_ms    = max_ms;
    blk.mode      = 0;
    NativeCall c;
    c.push_handle(ped);
    c.push_ptr(&blk);
    return c.invoke(nat::REQUEST_RAGDOLL_FOR_PED) && c.ret_bool();
}

bool try_revive_ped_in_place(ScrGuid ped, bool* out_ragdoll_getup = nullptr) noexcept {
    if (out_ragdoll_getup) *out_ragdoll_getup = false;
    if (!ped.valid() || !does_entity_exist(ped)) return false;
    { NativeCall r; r.push_handle(ped); (void)r.invoke(nat::REVIVE_INJURED_PED); }
    { NativeCall r; r.push_handle(ped); (void)r.invoke(nat::REVIVE_DYING_PED); }

    bool used_resurrect = false;
    if (is_ped_dead(ped)) {
        NativeCall r; r.push_handle(ped);
        (void)r.invoke(nat::RESURRECT_PED);
        used_resurrect = true;
    }
    set_entity_health_safe(ped, 200);
    if (is_ped_dead(ped) || get_entity_health(ped) <= 50) return false;

    // Immediately drop resurrected corpses into a short "relax" ragdoll on the exact same tick so
    // Euphoria plays a procedural getup off the asphalt instead of snapping straight into a sprint!
    if (used_resurrect) {
        const bool rag_ok = request_relax_ragdoll(ped, 380, 720);
        if (out_ragdoll_getup) *out_ragdoll_getup = rag_ok;
    } else if (out_ragdoll_getup) {
        *out_ragdoll_getup = is_ped_ragdoll(ped);
    }
    return true;
}

bool path_closest_vehicle_node_rad(Vec3 query_pos, Vec3* out_pos, float* out_heading_rad) noexcept {
    if (g_hash_path_closest_veh_node == 0 || !is_finite_vec3(query_pos)) return false;
    alignas(16) Vec3 node_pos{};
    float heading_rad = 0.0f;
    NativeCall c;
    c.push_vec3(query_pos);
    c.push_ptr(&node_pos);
    c.push_ptr(&heading_rad);
    c.push_i32(1);
    if (c.invoke(g_hash_path_closest_veh_node) && c.ret_bool() && is_finite_vec3(node_pos)) {
        *out_pos = node_pos;
        *out_heading_rad = heading_rad;
        return true;
    }
    return false;
}

void law_mark_zombie_visible_to_ambient_cops(ScrGuid ped) noexcept {
    if (!ped.valid()) return;
    if (g_hash_law_set_all_ignore != 0)     { NativeCall c; c.push_handle(ped); c.push_bool(false); (void)c.invoke(g_hash_law_set_all_ignore); }
    if (g_hash_law_set_all_pol_ignore != 0) { NativeCall c; c.push_handle(ped); c.push_bool(false); (void)c.invoke(g_hash_law_set_all_pol_ignore); }
    if (g_hash_law_set_amb_ignore != 0)     { NativeCall c; c.push_handle(ped); c.push_bool(false); (void)c.invoke(g_hash_law_set_amb_ignore); }
    if (g_hash_law_set_ignore != 0)         { NativeCall c; c.push_handle(ped); c.push_bool(false); (void)c.invoke(g_hash_law_set_ignore); }
}

bool destroy_direct_ped(ScrGuid player_ped, ScrGuid ped) noexcept {
    if (!ped.valid() || ped.equals(player_ped) || g_game_base == 0u) return false;
    if (seh_destroy_ped_by_guid(g_game_base, ped)) {
        ++g_total_peds_destroyed;
        return true;
    }
    return false;
}

bool delete_vehicle_safe(ScrGuid veh) noexcept {
    if (!veh.valid() || !does_entity_exist(veh)) return false;
    alignas(16) ScrGuid aligned = veh;
    {
        NativeCall claim;
        claim.push_handle(aligned); claim.push_bool(true); claim.push_bool(true);
        (void)claim.invoke(nat::SET_ENTITY_AS_MISSION_ENTITY);
    }
    NativeCall del;
    del.push_ptr(&aligned);
    if (del.invoke(nat::DELETE_ENTITY)) {
        ++g_total_vans_deleted;
        return true;
    }
    return false;
}

void release_converted_ped(ScrGuid ped) noexcept {
    if (!does_entity_exist(ped)) return;
    set_blocking_non_temp_events(ped, false);
    NativeCall kt; kt.push_handle(ped); kt.push_bool(false);
    (void)kt.invoke(nat::SET_PED_KEEP_TASK);
}

void clear_all_mod_entities(ScrGuid player_ped) noexcept {
    const ScrGuid player_veh = get_vehicle_ped_is_using(player_ped);
    int z_cleared = 0, c_cleared = 0, d_cleared = 0, v_cleared = 0;

    detach_alpha_c4a("Delete clear", false, 0.0f);

    for (const auto& z : g_zombies) {
        if (z.is_direct_spawned) {
            if (destroy_direct_ped(player_ped, z.handle)) ++z_cleared;
        } else {
            release_converted_ped(z.handle);
            ++z_cleared;
        }
    }
    g_zombies.clear();
    g_incubating.clear();
    g_reanimating.clear();
    g_civ_baseline_hp.clear();
    g_wep_strip_attempts.clear();
    g_ever_zombie_keys.clear();
    g_ever_zombie_ecs.clear();
    g_turning_drivers.clear();
    g_turned_driver_ecs.clear();

    for (const auto& cop : g_dispatched_cops) {
        if (cop.is_diverted) {
            release_converted_ped(cop.handle);
            ++c_cleared;
        } else if (destroy_direct_ped(player_ped, cop.handle)) {
            ++c_cleared;
        }
    }
    g_dispatched_cops.clear();

    for (const auto& dead : g_dead_direct_peds) {
        if (destroy_direct_ped(player_ped, dead.handle)) ++d_cleared;
    }
    g_dead_direct_peds.clear();

    for (const auto& van : g_dispatched_vans) {
        if (!van.is_diverted && !van.handle.equals(player_veh) && delete_vehicle_safe(van.handle)) ++v_cleared;
    }
    g_dispatched_vans.clear();

    g_ped_spawner.queue.clear();
    g_ped_spawner.index = 0;
    g_ped_spawner.stage = PedSpawnStage::Idle;
    g_flee_next_check.clear();
    sync_menu_ui_values();

    uint32_t cap = 0, used = 0;
    (void)seh_read_pool_stats(g_game_base, kRvaRawPedPool, &cap, &used);
    log_fmt(VISE_LOG_INFO,
            "[DELETE] Cleared mod entities (infected=%d corpses=%d cops=%d vans=%d) | PedPool=%u/%u",
            z_cleared, d_cleared, c_cleared, v_cleared, used, cap);
    show_hud_hint_fmt("OUTBREAK CLEARED", 3.5f,
                      "Cleared %d infected, %d corpses, %d cops, %d vans.",
                      z_cleared, d_cleared, c_cleared, v_cleared);
}

bool probe_ground_z(Vec3 pos, float* out_gz) noexcept {
    Vec3 probe = pos;
    probe.z += 25.0f;
    float gz = pos.z;
    alignas(16) Vec3 normal{};
    NativeCall c;
    c.push_vec3(probe);
    c.push_ptr(&gz);
    c.push_ptr(&normal);
    if (c.invoke(nat::GET_GROUND_Z_AND_NORMAL) && c.ret_bool()) {
        *out_gz = gz;
        return true;
    }
    return false;
}

Vec3 snap_to_ground(Vec3 pos, float fallback_z) noexcept {
    float gz = fallback_z;
    if (probe_ground_z(pos, &gz)) pos.z = gz + 0.3f;
    else                          pos.z = fallback_z + 0.35f;
    return pos;
}

void ensure_law_witness_dispatch() noexcept {
    if (g_law_dispatch_armed) return;
    g_law_dispatch_armed = true;
    { NativeCall c; c.push_bool(true);  (void)c.invoke(nat::SET_CREATE_RANDOM_COPS); }
    { NativeCall c; c.push_bool(true);  (void)c.invoke(nat::LAW_SET_ALLOW_INCIDENT); }
    { NativeCall c; c.push_bool(true);  (void)c.invoke(nat::AUDIO_SET_POLICE_REPORTING_ENABLED); }
    { NativeCall c; c.push_bool(false); (void)c.invoke(nat::AUDIO_SET_AMBIENT_REPORTS_DISABLED); }
    if (g_hash_law_set_suppressed != 0) {
        NativeCall c; c.push_bool(false);
        (void)c.invoke(g_hash_law_set_suppressed);
    }
}

void ensure_factions(ScrGuid player_ped) {
    ensure_law_witness_dispatch();
    if (g_factions_ready || g_game_base == 0) return;
    uint32_t player_rel = get_ped_rel_group(player_ped);
    if (player_rel == 0) player_rel = kRelPlayer;

    uint32_t chosen = 0, total = 0, pairs = 0;
    if (seh_arm_zombie_rel_matrix(g_game_base, player_rel, &chosen, &total, &pairs)) {
        g_zombie_rel_group = chosen;
        g_rel_pairs_armed  = pairs;
        g_factions_ready   = true;
        log_fmt(VISE_LOG_INFO,
                "[HOOK PASS] Two-way HATE matrix armed: infectedGroup=0x%08X <-> %u/%u groups (self=Respect)",
                chosen, pairs, total);
    } else {
        log_fmt(VISE_LOG_ERROR, "[HOOK FAIL] seh_arm_zombie_rel_matrix failed");
    }
}

bool is_already_zombie(ScrGuid ped) noexcept {
    for (const auto& z : g_zombies) {
        if (z.handle.equals(ped)) return true;
    }
    return false;
}

bool is_already_incubating(ScrGuid ped) noexcept {
    for (const auto& inc : g_incubating) {
        if (inc.handle.equals(ped)) return true;
    }
    return false;
}

bool is_already_reanimating(ScrGuid ped) noexcept {
    for (const auto& r : g_reanimating) {
        if (r.handle.equals(ped)) return true;
    }
    return false;
}

bool is_turning_driver(ScrGuid ped) noexcept {
    for (const auto& td : g_turning_drivers) {
        if (td.ped.equals(ped)) return true;
    }
    return false;
}

bool is_dispatched_cop(ScrGuid ped) noexcept {
    for (const auto& c : g_dispatched_cops) {
        if (c.handle.equals(ped)) return true;
    }
    return false;
}

bool is_dispatched_van(ScrGuid veh) noexcept {
    for (const auto& v : g_dispatched_vans) {
        if (v.handle.equals(veh)) return true;
    }
    return false;
}

void order_ped_combat(ScrGuid attacker, ScrGuid target) noexcept {
    if (!attacker.valid() || !target.valid()) return;
    NativeCall atk;
    atk.push_handle(attacker);
    atk.push_handle(target);
    atk.push_i32(0);
    atk.push_i32(16);
    atk.push_i32(0);
    atk.push_i32(0);
    (void)atk.invoke(nat::TASK_COMBAT_PED);
}

void order_zombie_nav_catchup(ScrGuid zombie, ScrGuid target, Vec3 offset, int32_t timeout_ms, float stop_range) noexcept {
    if (!zombie.valid() || !target.valid()) return;
    NativeCall fol;
    fol.push_handle(zombie);
    fol.push_handle(target);
    fol.push_vec3(offset);
    fol.push_f32(3.0f);
    fol.push_i32(timeout_ms);
    fol.push_f32(stop_range);
    fol.push_bool(true);
    fol.push_bool(false);
    fol.push_bool(false);
    fol.push_bool(false);
    fol.push_bool(false);
    (void)fol.invoke(nat::TASK_FOLLOW_TO_OFFSET_OF_ENTITY);
}

void enforce_zombie_unarmed(ScrGuid ped) noexcept {
    if (g_hash_remove_all_weapons != 0) {
        NativeCall r; r.push_handle(ped); r.push_bool(true);
        (void)r.invoke(g_hash_remove_all_weapons);
    }
    for (int32_t cat = 1; cat <= 3; ++cat) {
        NativeCall r; r.push_handle(ped); r.push_i32(cat); r.push_u32(0);
        (void)r.invoke(nat::REMOVE_ALL_PED_WEAPONS_OF_CATEGORY);
    }
    {
        NativeCall eq;
        eq.push_handle(ped); eq.push_u32(kWeaponUnarmed); eq.push_bool(true);
        eq.push_i32(0); eq.push_bool(false); eq.push_bool(false); eq.push_i32(0);
        (void)eq.invoke(nat::SET_CURRENT_PED_WEAPON);
    }
    if (g_hash_set_can_switch_weapon != 0) {
        NativeCall sw; sw.push_handle(ped); sw.push_bool(false);
        (void)sw.invoke(g_hash_set_can_switch_weapon);
    }
    if (g_hash_set_drops_weapons != 0) {
        NativeCall dr; dr.push_handle(ped); dr.push_bool(false);
        (void)dr.invoke(g_hash_set_drops_weapons);
    }
}

void apply_zombie_locomotion_frame(ScrGuid ped, float sprint_rate, bool closing_far) noexcept {
    if (closing_far) {
        { NativeCall dm; dm.push_handle(ped); dm.push_f32(3.0f); (void)dm.invoke(nat::TASK_SET_PED_DESIRED_MOVE_BLEND_RATIO); }
        { NativeCall mr; mr.push_handle(ped); mr.push_f32(sprint_rate); (void)mr.invoke(nat::SET_PED_MOVE_RATE_OVERRIDE); }
    } else {
        { NativeCall mr; mr.push_handle(ped); mr.push_f32(1.18f); (void)mr.invoke(nat::SET_PED_MOVE_RATE_OVERRIDE); }
    }
}

ScrGuid find_nearest_civilian_victim(ScrGuid player_ped, ScrGuid self_zombie, Vec3 zpos,
                                     float max_dist, bool allow_player_fallback) {
    if (g_game_base == 0) return allow_player_fallback ? player_ped : ScrGuid{};

    std::array<uintptr_t, 512> cpeds{};
    std::array<uint32_t, 512>  ecs_ids{};
    const uint32_t live_n = seh_collect_live_peds(g_game_base, cpeds.data(), ecs_ids.data(), 512u);

    ScrGuid best{};
    float best_d2 = max_dist * max_dist;
    for (uint32_t i = 0; i < live_n; ++i) {
        ScrGuid h{};
        if (!seh_entity_to_guid(g_game_base, cpeds[i], &h)) continue;
        if (h.equals(player_ped) || h.equals(self_zombie) || is_already_zombie(h)) continue;
        if (!does_entity_exist(h) || is_ped_dead(h) || is_ped_in_any_vehicle(h)) continue;
        if (!is_ped_human(h)) continue;
        const float d2 = dist_sq(get_entity_coords(h), zpos);
        if (d2 < best_d2) { best_d2 = d2; best = h; }
    }
    if (best.valid()) return best;
    return allow_player_fallback ? player_ped : ScrGuid{};
}

ScrGuid find_nearest_zombie_for_cop(Vec3 cpos, float max_dist) noexcept {
    ScrGuid best{};
    float best_d2 = max_dist * max_dist;
    for (const auto& z : g_zombies) {
        if (!does_entity_exist(z.handle) || is_ped_dead(z.handle)) continue;
        const float d2 = dist_sq(get_entity_coords(z.handle), cpos);
        if (d2 < best_d2) { best_d2 = d2; best = z.handle; }
    }
    return best;
}

bool stamp_zombie_gore_and_dirt(ScrGuid ped, uintptr_t known_cped, int* out_packs) noexcept {
    if (out_packs) *out_packs = 0;
    if (!ped.valid() || !does_entity_exist(ped)) return false;
    { NativeCall ra; ra.push_handle(ped); (void)ra.invoke(nat::RESET_ENTITY_ALPHA); }
    { NativeCall dt; dt.push_handle(ped); dt.push_f32(1.0f); (void)dt.invoke(nat::SET_OUTFIT_DIRT_LEVEL); }
    const uintptr_t cped = (known_cped != 0u) ? known_cped : seh_find_cped_by_guid(g_game_base, ped, nullptr);
    if (cped != 0u) {
        const int n = seh_apply_all_zombie_gore_packs(g_game_base, cped, nullptr);
        if (out_packs) *out_packs = n;
        return n > 0;
    }
    return false;
}

void configure_zombie(ScrGuid ped, ScrGuid initial_victim, bool is_direct_spawned,
                      float sprint_rate, bool apply_gore_now) noexcept {
    { NativeCall ra; ra.push_handle(ped); (void)ra.invoke(nat::RESET_ENTITY_ALPHA); }

    if (g_hash_set_invincible != 0) {
        NativeCall inv; inv.push_handle(ped); inv.push_bool(false);
        (void)inv.invoke(g_hash_set_invincible);
    }
    set_entity_health_safe(ped, 200);

    lock_zombie_faction(ped);
    enforce_zombie_unarmed(ped);
    law_mark_zombie_visible_to_ambient_cops(ped);
    set_blocking_non_temp_events(ped, false);
    mute_zombie_human_speech(ped);

    set_ped_config_flag_safe(ped, kPcfDisableMelee,      false);
    set_ped_config_flag_safe(ped, kPcfCanAttackFriendly, false);
    set_ped_config_flag_safe(ped, kPcfShouldChargeNow,   true);
    set_ped_config_flag_safe(ped, kPcfForceMeleeDamage,  true);
    set_ped_config_flag_safe(ped, kPcfInfiniteStamina,   true);
    set_ped_config_flag_safe(ped, 183, true);
    set_ped_config_flag_safe(ped, 77,  true);
    set_ped_config_flag_safe(ped, 193, false);
    set_ped_config_flag_safe(ped, 232, true);
    set_ped_config_flag_safe(ped, 233, true);
    set_ped_config_flag_safe(ped, 347, true);

    { NativeCall c; c.push_handle(ped); c.push_i32(kCombatAttrAlwaysFight);      c.push_bool(true);  (void)c.invoke(nat::SET_PED_COMBAT_ATTRIBUTES); }
    { NativeCall c; c.push_handle(ped); c.push_i32(kCombatAttrAlwaysFlee);       c.push_bool(false); (void)c.invoke(nat::SET_PED_COMBAT_ATTRIBUTES); }
    { NativeCall c; c.push_handle(ped); c.push_i32(kCombatAttrCanCharge);        c.push_bool(true);  (void)c.invoke(nat::SET_PED_COMBAT_ATTRIBUTES); }
    { NativeCall c; c.push_handle(ped); c.push_i32(kCombatAttrDisableFlee);      c.push_bool(true);  (void)c.invoke(nat::SET_PED_COMBAT_ATTRIBUTES); }
    { NativeCall c; c.push_handle(ped); c.push_i32(kCombatAttrLeaveVehicles);    c.push_bool(true);  (void)c.invoke(nat::SET_PED_COMBAT_ATTRIBUTES); }
    { NativeCall c; c.push_handle(ped); c.push_i32(kCombatAttrPermitChargeArea); c.push_bool(true);  (void)c.invoke(nat::SET_PED_COMBAT_ATTRIBUTES); }
    { NativeCall c; c.push_handle(ped); c.push_i32(kCombatAttrPreferMelee);      c.push_bool(true);  (void)c.invoke(nat::SET_PED_COMBAT_ATTRIBUTES); }
    { NativeCall c; c.push_handle(ped); c.push_i32(kCombatAttrUseVehicle);       c.push_bool(false); (void)c.invoke(nat::SET_PED_COMBAT_ATTRIBUTES); }

    { NativeCall cm; cm.push_handle(ped); cm.push_i32(3); (void)cm.invoke(nat::SET_PED_COMBAT_MOVEMENT); }
    { NativeCall cr; cr.push_handle(ped); cr.push_i32(0); (void)cr.invoke(nat::SET_PED_COMBAT_RANGE); }
    { NativeCall fp; fp.push_handle(ped); fp.push_i32(kCombatFloatFightProficiency); fp.push_f32(1.0f); (void)fp.invoke(nat::SET_COMBAT_FLOAT); }
    { NativeCall md; md.push_handle(ped); md.push_i32(kCombatFloatMinDistToTarget);  md.push_f32(0.0f); (void)md.invoke(nat::SET_COMBAT_FLOAT); }
    { NativeCall ca; ca.push_handle(ped); ca.push_i32(0); (void)ca.invoke(nat::SET_PED_COMBAT_ABILITY); }
    { NativeCall kt; kt.push_handle(ped); kt.push_bool(true); (void)kt.invoke(nat::SET_PED_KEEP_TASK); }
    { NativeCall dt; dt.push_handle(ped); dt.push_f32(1.0f); (void)dt.invoke(nat::SET_OUTFIT_DIRT_LEVEL); }

    if (apply_gore_now) (void)stamp_zombie_gore_and_dirt(ped, 0u, nullptr);
    if (!is_direct_spawned && !is_ped_ragdoll(ped)) clear_ped_tasks_soft(ped);

    bool closing_far = true;
    if (initial_victim.valid() && does_entity_exist(initial_victim)) {
        const float d2 = dist_sq(get_entity_coords(ped), get_entity_coords(initial_victim));
        closing_far = (d2 > (kSprintBoostCutoffDist * kSprintBoostCutoffDist));
        order_ped_combat(ped, initial_victim);
    }
    apply_zombie_locomotion_frame(ped, sprint_rate, closing_far);
}

// ============================================================================
// 6. Unified Real-Civilian Crowd-Pocket Outbreak Director & Wave Spawner
// ============================================================================

void ensure_cop_models_requested() noexcept {
    if (g_response_level <= 0) return;
    for (const auto& cop : kVcpdOfficerModels) {
        NativeCall loaded; loaded.push_u64(cop.hash);
        if (!(loaded.invoke(nat::HAS_MODEL_LOADED) && loaded.ret_bool())) {
            NativeCall req; req.push_u64(cop.hash);
            (void)req.invoke(nat::REQUEST_MODEL);
        }
    }
    if (g_response_level >= 3) {
        for (const auto& sw : kSwatOfficerModels) {
            NativeCall loaded; loaded.push_u64(sw.hash);
            if (!(loaded.invoke(nat::HAS_MODEL_LOADED) && loaded.ret_bool())) {
                NativeCall req; req.push_u64(sw.hash);
                (void)req.invoke(nat::REQUEST_MODEL);
            }
        }
    }
}

uint32_t resolve_ready_cop_model_id(bool use_swat, int slot_idx, const char** out_name) noexcept {
    if (use_swat) {
        for (size_t i = 0; i < kSwatOfficerModels.size(); ++i) {
            const auto& def = kSwatOfficerModels[(static_cast<size_t>(slot_idx) + i) % kSwatOfficerModels.size()];
            NativeCall loaded; loaded.push_u64(def.hash);
            if (loaded.invoke(nat::HAS_MODEL_LOADED) && loaded.ret_bool()) {
                const uint32_t mid = seh_resolve_model_id_any(g_game_base, def.hash);
                if (mid != 0u) { if (out_name) *out_name = def.name; return mid; }
            }
        }
    }
    for (size_t i = 0; i < kVcpdOfficerModels.size(); ++i) {
        const auto& def = kVcpdOfficerModels[(static_cast<size_t>(slot_idx) + i) % kVcpdOfficerModels.size()];
        NativeCall loaded; loaded.push_u64(def.hash);
        if (loaded.invoke(nat::HAS_MODEL_LOADED) && loaded.ret_bool()) {
            const uint32_t mid = seh_resolve_model_id_any(g_game_base, def.hash);
            if (mid != 0u) { if (out_name) *out_name = def.name; return mid; }
        }
    }
    std::array<uintptr_t, 512> cpeds{};
    std::array<uint32_t, 512>  ecs_ids{};
    const uint32_t live_n = seh_collect_live_peds(g_game_base, cpeds.data(), ecs_ids.data(), 512u);
    for (uint32_t i = 0; i < live_n; ++i) {
        ScrGuid h{};
        if (!seh_entity_to_guid(g_game_base, cpeds[i], &h)) continue;
        if (!does_entity_exist(h) || is_ped_dead(h)) continue;
        if (is_known_law_rel_group(get_ped_rel_group(h))) {
            const uint32_t mid = seh_read_cped_model_id(cpeds[i]);
            if (mid != 0u) { if (out_name) *out_name = "vcpd_ambient"; return mid; }
        }
    }
    return 0u;
}

std::vector<uint32_t> collect_loaded_civilian_model_ids(ScrGuid player_ped, size_t max_count) {
    std::vector<uint32_t> out;
    if (g_game_base == 0 || max_count == 0u) return out;

    std::array<uintptr_t, 512> cpeds{};
    std::array<uint32_t, 512>  ecs_ids{};
    const uint32_t live_n = seh_collect_live_peds(g_game_base, cpeds.data(), ecs_ids.data(), 512u);
    if (live_n == 0u) return out;

    const uint32_t start_off = next_rng() % live_n;
    for (uint32_t k = 0; k < live_n && out.size() < max_count; ++k) {
        const uint32_t i = (start_off + k) % live_n;
        ScrGuid h{};
        if (!seh_entity_to_guid(g_game_base, cpeds[i], &h)) continue;
        if (h.equals(player_ped) || is_already_zombie(h) || is_dispatched_cop(h)) continue;
        if (!does_entity_exist(h) || is_ped_dead(h) || !is_ped_human(h)) continue;

        const uint32_t rel = get_ped_rel_group(h);
        if (rel == g_zombie_rel_group || is_known_law_rel_group(rel)) continue;

        const uint32_t mid = seh_read_cped_model_id(cpeds[i]);
        if (mid == 0u) continue;
        if (std::find(out.begin(), out.end(), mid) != out.end()) continue;
        out.push_back(mid);
    }
    return out;
}

void enqueue_ped_spawn(QueuedPedItem item) {
    if (g_ped_spawner.queue.size() >= 24u) return;
    const bool was_idle = (g_ped_spawner.stage == PedSpawnStage::Idle);
    g_ped_spawner.queue.push_back(item);
    if (was_idle) {
        g_ped_spawner.index = 0;
        g_ped_spawner.timer = 99.0f;
        g_ped_spawner.stage = PedSpawnStage::Pacing;
    }
}

void trigger_unified_outbreak_pocket(ScrGuid player_ped, Vec3 ppos,
                                     float move_dx, float move_dy, float player_speed) {
    const auto& preset = active_horde_preset();
    if (g_game_base == 0 || g_zombies.size() >= preset.max_active) return;
    if (g_ped_spawner.stage != PedSpawnStage::Idle || !has_ped_pool_headroom()) return;

    const bool has_vel = (player_speed >= 5.0f && (move_dx * move_dx + move_dy * move_dy) > 0.25f);
    const float dir_x  = has_vel ? move_dx : g_cam_fwd_x;
    const float dir_y  = has_vel ? move_dy : g_cam_fwd_y;

    // Single real-civilian crowd-pocket system scaled across 4 speed tiers (capped at 160m live collision/navmesh limit)
    float min_d = 34.0f, max_d = 105.0f, lead_dist = 0.0f, min_fwd_dot = -1.0f;
    int speed_tier = 0;
    if (has_vel) {
        if (player_speed < 15.0f) {
            speed_tier = 1; min_d = 52.0f;  max_d = 125.0f; lead_dist = 82.0f;  min_fwd_dot = 0.30f;
        } else if (player_speed < 26.0f) {
            speed_tier = 2; min_d = 78.0f;  max_d = 145.0f; lead_dist = 115.0f; min_fwd_dot = 0.40f;
        } else {
            speed_tier = 3; min_d = 100.0f; max_d = 160.0f; lead_dist = 138.0f; min_fwd_dot = 0.45f;
        }
    }

    const Vec3  anchor{ppos.x + dir_x * lead_dist, ppos.y + dir_y * lead_dist, ppos.z, 0.0f};
    const float min_d2 = min_d * min_d;
    const float max_d2 = max_d * max_d;

    std::array<uintptr_t, 512> cpeds{};
    std::array<uint32_t, 512>  ecs_ids{};
    const uint32_t live_n = seh_collect_live_peds(g_game_base, cpeds.data(), ecs_ids.data(), 512u);

    struct CivPoint {
        Vec3  pos;
        float dist_player;
        float dist_anchor;
        float fwd_dot;
    };
    std::vector<CivPoint> civs;
    civs.reserve(96);

    for (uint32_t i = 0; i < live_n; ++i) {
        ScrGuid h{};
        if (!seh_entity_to_guid(g_game_base, cpeds[i], &h)) continue;
        if (h.equals(player_ped) || is_already_zombie(h) || is_dispatched_cop(h)) continue;
        if (!does_entity_exist(h) || is_ped_dead(h) || is_ped_in_any_vehicle(h)) continue;
        if (!is_ped_human(h) || is_ped_ragdoll(h) || is_mission_entity(h)) continue;
        if (get_entity_health(h) < 50) continue;

        const uint32_t rel = get_ped_rel_group(h);
        if (rel == g_zombie_rel_group || is_known_law_rel_group(rel)) continue;

        const Vec3 cp = get_entity_coords(h);
        const float dp2 = dist_sq(cp, ppos);
        if (dp2 < min_d2 || dp2 > max_d2) continue;
        if (std::fabs(cp.z - ppos.z) > 10.0f) continue;

        const float dp = std::sqrt(dp2);
        const float fwd_dot = ((cp.x - ppos.x) * dir_x + (cp.y - ppos.y) * dir_y) / std::max(dp, 0.001f);
        if (speed_tier > 0 && fwd_dot < min_fwd_dot) continue;

        bool near_existing_z = false;
        for (const auto& z : g_zombies) {
            if (does_entity_exist(z.handle) && dist_sq(get_entity_coords(z.handle), cp) < (16.0f * 16.0f)) {
                near_existing_z = true;
                break;
            }
        }
        if (near_existing_z) continue;

        civs.push_back(CivPoint{cp, dp, std::sqrt(dist_sq(cp, anchor)), fwd_dot});
    }

    // Strictly real civilian pockets only — zero spawns on empty highways or nature
    if (civs.empty()) return;

    int best_score = -9999;
    size_t best_idx = civs.size();
    for (size_t i = 0; i < civs.size(); ++i) {
        int neigh = 0;
        for (size_t j = 0; j < civs.size(); ++j) {
            if (i != j && dist_sq(civs[i].pos, civs[j].pos) <= (22.0f * 22.0f)) ++neigh;
        }
        int score = std::min(neigh, 6) * 10 + static_cast<int>(next_rng() % 7u);
        if (speed_tier > 0) {
            score += static_cast<int>(civs[i].fwd_dot * 28.0f);
            score -= static_cast<int>(civs[i].dist_anchor * 0.40f);
        } else {
            if (civs[i].dist_player <= 75.0f)      score += 35;
            else if (civs[i].dist_player <= 92.0f) score += 12;
            else                                   score -= 15;
            score += (civs[i].fwd_dot > 0.0f) ? 20 : -8;
        }
        if (score > best_score) { best_score = score; best_idx = i; }
    }
    if (best_idx >= civs.size()) return;

    ensure_factions(player_ped);

    const Vec3  crowd_center = civs[best_idx].pos;
    const float center_dist  = civs[best_idx].dist_player;
    const int span = std::max(1, preset.pocket_max - preset.pocket_min + 1);
    const int want_total = preset.pocket_min + static_cast<int>(next_rng() % static_cast<uint32_t>(span));
    const int budget = static_cast<int>(std::min<size_t>(
        static_cast<size_t>(want_total), preset.max_active - g_zombies.size()));
    if (budget <= 0) return;

    const std::vector<uint32_t> human_mids = collect_loaded_civilian_model_ids(player_ped, 8u);
    if (human_mids.empty()) return;

    const float min_keep_d2 = (speed_tier > 0) ? (min_d * min_d * 0.90f) : (32.0f * 32.0f);
    int queued = 0;
    for (int i = 0; i < budget; ++i) {
        const uint32_t mid = human_mids[static_cast<size_t>(i) % human_mids.size()];
        bool placed = false;
        Vec3 target{};
        for (int tries = 0; tries < 4; ++tries) {
            const float angle  = next_rng_01() * 6.2831853f;
            const float radius = 2.0f + next_rng_01() * 2.5f;
            Vec3 cand{crowd_center.x + std::cos(angle) * radius,
                      crowd_center.y + std::sin(angle) * radius,
                      crowd_center.z, 0.0f};
            if (dist_sq(cand, ppos) < min_keep_d2) continue;
            float gz = crowd_center.z;
            if (!probe_ground_z(cand, &gz)) continue;
            if (std::fabs(gz - crowd_center.z) > 2.5f) continue;
            cand.z = gz + 0.15f;
            target = cand;
            placed = true;
            break;
        }
        if (!placed) continue;

        enqueue_ped_spawn(QueuedPedItem{
            PedSpawnRole::CrowdOutbreak, mid, "infected_local", target, crowd_center});
        ++queued;
    }

    if (queued > 0 && speed_tier > 0) {
        g_total_cruising_converts += queued;
        log_fmt(VISE_LOG_INFO,
                "[DIRECTOR] Crowd pocket T%d (%.1fm/s) staging %d infected at %.1fm ahead",
                speed_tier, player_speed, queued, center_dist);
    }
}

void start_human_infected_wave(ScrGuid player_ped, Vec3 ppos) {
    const auto& preset = active_horde_preset();
    if (g_ped_spawner.stage != PedSpawnStage::Idle) {
        log_fmt(VISE_LOG_INFO, "[=] Spawner busy (%zu/%zu)...",
                g_ped_spawner.index, g_ped_spawner.queue.size());
        return;
    }
    if (g_zombies.size() >= preset.max_active) {
        log_fmt(VISE_LOG_WARN, "[=] Active infected cap reached (%zu/%zu)", g_zombies.size(), preset.max_active);
        show_hud_hint_fmt("INFECTED WAVE", 3.0f, "Cap reached (%zu/%zu). Raise cap or Delete to clear.",
                          g_zombies.size(), preset.max_active);
        return;
    }
    if (!has_ped_pool_headroom()) {
        log_fmt(VISE_LOG_WARN, "[=] Ped pool above 82 pct headroom; skipping spawn");
        return;
    }

    const std::vector<uint32_t> human_mids = collect_loaded_civilian_model_ids(player_ped, 8u);
    if (human_mids.empty()) {
        show_hud_hint_fmt("INFECTED WAVE", 3.0f, "No local civilian models loaded yet — move to a populated street.");
        return;
    }

    ensure_factions(player_ped);

    const Vec3 fwd = get_entity_forward(player_ped);
    const float flen = std::max(std::sqrt(fwd.x * fwd.x + fwd.y * fwd.y), 0.001f);
    const float fx = fwd.x / flen, fy = fwd.y / flen;
    const float rx = fy, ry = -fx;

    const int count = static_cast<int>(std::min<size_t>(6u, preset.max_active - g_zombies.size()));
    for (int i = 0; i < count; ++i) {
        const float denom = static_cast<float>(std::max(count - 1, 1));
        const float angle = (count == 1) ? 0.0f : (-0.85f + static_cast<float>(i) * (1.7f / denom));
        const float dist  = 8.5f + static_cast<float>(i % 3) * 2.0f;
        const float ca = std::cos(angle), sa = std::sin(angle);

        Vec3 target{ppos.x + (fx * ca + rx * sa) * dist,
                    ppos.y + (fy * ca + ry * sa) * dist,
                    ppos.z, 0.0f};
        target = snap_to_ground(target, ppos.z);

        const uint32_t mid = human_mids[static_cast<size_t>(i) % human_mids.size()];
        enqueue_ped_spawn(QueuedPedItem{
            PedSpawnRole::CloseWave, mid, "infected_human", target, ppos});
    }

    log_fmt(VISE_LOG_INFO, "[=] Spawning %d Sprinting Human Infected (8.5..12.5m ahead)...", count);
    show_hud_hint_fmt("INFECTED WAVE", 3.5f, "Spawning %d sprinting infected locals ahead.", count);
}

Mat44 make_facing_matrix(Vec3 pos, Vec3 look_at) noexcept {
    float dx = look_at.x - pos.x, dy = look_at.y - pos.y;
    const float len = std::sqrt(dx * dx + dy * dy);
    if (len > 0.001f) { dx /= len; dy /= len; }
    else              { dx = 0.0f; dy = 1.0f; }
    return Mat44{{
        dy,    -dx,   0.0f,  0.0f,
        dx,    dy,    0.0f,  0.0f,
        0.0f,  0.0f,  1.0f,  0.0f,
        pos.x, pos.y, pos.z, 0.0f,
    }};
}

Mat44 make_heading_matrix(Vec3 pos, float heading_rad) noexcept {
    const float fx = -std::sin(heading_rad);
    const float fy =  std::cos(heading_rad);
    return Mat44{{
        fy,    -fx,   0.0f,  0.0f,
        fx,    fy,    0.0f,  0.0f,
        0.0f,  0.0f,  1.0f,  0.0f,
        pos.x, pos.y, pos.z, 0.0f,
    }};
}

void tick_unified_ped_spawner(ScrGuid player_ped, Vec3 ppos, float dt) {
    if (g_ped_spawner.stage == PedSpawnStage::Idle || g_ped_spawner.index >= g_ped_spawner.queue.size()) {
        g_ped_spawner.queue.clear();
        g_ped_spawner.index = 0;
        g_ped_spawner.stage = PedSpawnStage::Idle;
        return;
    }

    const auto& preset = active_horde_preset();
    const float pace = (g_smooth_speed >= 5.0f) ? 0.06f : preset.spawn_pace_sec;
    g_ped_spawner.timer += dt;
    if (g_ped_spawner.timer < pace) return;
    g_ped_spawner.timer = 0.0f;

    const auto& item = g_ped_spawner.queue[g_ped_spawner.index];
    if (has_ped_pool_headroom() && item.model_id != 0u && g_zombies.size() < preset.max_active) {
        const Mat44 mat = make_facing_matrix(item.pos, item.look_at);
        DirectPedResult res{};
        if (seh_create_ped_direct(g_game_base, item.model_id, &mat, &res) && does_entity_exist(res.guid)) {
            const Vec3 actual = get_entity_coords(res.guid);
            const bool is_ambient = (item.role == PedSpawnRole::CrowdOutbreak);
            const float d_player = std::sqrt(dist_sq(actual, ppos));
            const bool apply_gore_now = (!is_ambient || d_player <= kGoreApplyRadius);
            const float sprint_rate = 1.24f + next_rng_01() * 0.10f;
            const ScrGuid victim = find_nearest_civilian_victim(
                player_ped, res.guid, actual, 55.0f, !is_ambient);
            configure_zombie(res.guid, victim, true, sprint_rate, false);

            int gore_packs = 0;
            bool gore_ok = false;
            if (apply_gore_now) gore_ok = stamp_zombie_gore_and_dirt(res.guid, res.cped, &gore_packs);

            mark_ever_zombie(res.guid, res.ecs_id);

            const float init_groan = 1.5f + next_rng_01() * 4.0f;
            g_zombies.push_back(TrackedZombie{
                res.guid, res.ecs_id, victim,
                is_ambient ? ZombieOrigin::Crowd : ZombieOrigin::Wave,
                true, is_ambient, false, true,
                gore_ok, apply_gore_now ? 2 : 0, apply_gore_now ? 1.2f : 0.0f,
                sprint_rate, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, init_groan, false});
            if (res.ecs_id != 0u) g_flee_next_check[res.ecs_id] = g_session_time + 9999.0f;

            if (is_ambient) {
                ++g_total_ambient_spawn;
                log_fmt(VISE_LOG_INFO,
                        "[HOOK PASS] [-] [CROWD] Human Infected #%d (mid=0x%X dist=%.1fm gore=%d active=%zu/%zu) target=%s",
                        g_total_ambient_spawn, item.model_id, d_player,
                        gore_packs, g_zombies.size(), preset.max_active,
                        victim.valid() ? "CIV_CROWD" : "WANDER");
            } else {
                ++g_total_wave_spawn;
                log_fmt(VISE_LOG_INFO,
                        "[HOOK PASS] [=] [WAVE] Human Infected #%d (mid=0x%X dist=%.1fm gore=%d active=%zu/%zu)",
                        g_total_wave_spawn, item.model_id, d_player,
                        gore_packs, g_zombies.size(), preset.max_active);
            }
        } else {
            log_fmt(VISE_LOG_WARN, "[SPAWN] seh_create_ped_direct failed for '%s' (mid=0x%X)",
                    item.name, item.model_id);
        }
    }

    ++g_ped_spawner.index;
    if (g_ped_spawner.index >= g_ped_spawner.queue.size()) {
        g_ped_spawner.queue.clear();
        g_ped_spawner.index = 0;
        g_ped_spawner.stage = PedSpawnStage::Idle;
    }
}

// === PART 2 OF 2 CONTINUES DIRECTLY BELOW THIS LINE ===

// ============================================================================
// 7. GPU Decal Pool Budget, Weapon-Lock, Contagion, Infected Drivers & Brains
// ============================================================================

void tick_gore_decal_budget(Vec3 ppos) noexcept {
    if (g_game_base == 0u) return;

    struct DistEntry { size_t idx; float d2; };

    std::vector<DistEntry> live_order;
    live_order.reserve(g_zombies.size());
    for (size_t i = 0; i < g_zombies.size(); ++i) {
        if (!does_entity_exist(g_zombies[i].handle) || is_ped_dead(g_zombies[i].handle)) continue;
        live_order.push_back(DistEntry{i, dist_sq(get_entity_coords(g_zombies[i].handle), ppos)});
    }
    std::sort(live_order.begin(), live_order.end(),
              [](const DistEntry& a, const DistEntry& b) { return a.d2 < b.d2; });

    const float apply_r2 = kGoreApplyRadius * kGoreApplyRadius;
    const float clear_r2 = kGoreClearRadius * kGoreClearRadius;

    int live_gore_active = 0;
    size_t kept_live = 0u;
    for (const auto& e : live_order) {
        auto& z = g_zombies[e.idx];
        const bool within_apply = (e.d2 <= apply_r2);
        const bool beyond_clear = (e.d2 > clear_r2);

        if (within_apply && kept_live < kMaxLiveGoreZombies) {
            ++kept_live;
            if (!z.has_gore_applied || !is_ped_bloody(z.handle)) {
                z.has_gore_applied = stamp_zombie_gore_and_dirt(z.handle, 0u, nullptr);
            }
            if (z.has_gore_applied) ++live_gore_active;
        } else if (z.has_gore_applied && (beyond_clear || kept_live >= kMaxLiveGoreZombies)) {
            clear_ped_blood_damage(z.handle);
            z.has_gore_applied   = false;
            z.gore_refresh_stage = 0;
            ++g_total_gore_recycled;
        } else if (z.has_gore_applied) {
            ++live_gore_active;
        }
    }

    std::vector<DistEntry> corpse_order;
    corpse_order.reserve(g_dead_direct_peds.size());
    for (size_t i = 0; i < g_dead_direct_peds.size(); ++i) {
        if (!does_entity_exist(g_dead_direct_peds[i].handle)) continue;
        corpse_order.push_back(DistEntry{i, dist_sq(get_entity_coords(g_dead_direct_peds[i].handle), ppos)});
    }
    std::sort(corpse_order.begin(), corpse_order.end(),
              [](const DistEntry& a, const DistEntry& b) { return a.d2 < b.d2; });

    const float corpse_r2 = kCorpseGoreRadius * kCorpseGoreRadius;
    int corpse_gore_active = 0;
    size_t kept_corpses = 0u;
    for (const auto& e : corpse_order) {
        auto& c = g_dead_direct_peds[e.idx];
        if (e.d2 <= corpse_r2 && kept_corpses < kMaxGoreCorpses) {
            ++kept_corpses;
            if (c.has_gore) ++corpse_gore_active;
        } else if (c.has_gore) {
            clear_ped_blood_damage(c.handle);
            c.has_gore = false;
            ++g_total_gore_recycled;
        }
    }

    g_last_gore_live_count   = live_gore_active;
    g_last_gore_corpse_count = corpse_gore_active;
}

void apply_gore_damage_packs_to_zombies(Vec3 ppos) noexcept {
    if (g_zombies.empty()) {
        log_fmt(VISE_LOG_WARN, "[\\] Turn '-', '=', or F1 ON first so there are active infected");
        show_hud_hint_fmt("GORE VFX", 3.0f, "No active infected. Press -, =, or F1 first.");
        return;
    }

    for (auto& c : g_dead_direct_peds) {
        if (c.has_gore && does_entity_exist(c.handle)) {
            clear_ped_blood_damage(c.handle);
            c.has_gore = false;
            ++g_total_gore_recycled;
        }
    }

    struct DistEntry { size_t idx; float d2; };
    std::vector<DistEntry> order;
    order.reserve(g_zombies.size());
    for (size_t i = 0; i < g_zombies.size(); ++i) {
        if (!does_entity_exist(g_zombies[i].handle) || is_ped_dead(g_zombies[i].handle)) continue;
        order.push_back(DistEntry{i, dist_sq(get_entity_coords(g_zombies[i].handle), ppos)});
    }
    std::sort(order.begin(), order.end(),
              [](const DistEntry& a, const DistEntry& b) { return a.d2 < b.d2; });

    int zombies_hit = 0, total_packs = 0;
    size_t applied_n = 0u;
    for (const auto& e : order) {
        auto& z = g_zombies[e.idx];
        if (applied_n < kMaxLiveGoreZombies) {
            int n = 0;
            z.has_gore_applied = stamp_zombie_gore_and_dirt(z.handle, 0u, &n);
            total_packs += n;
            ++zombies_hit;
            ++applied_n;
        } else if (z.has_gore_applied) {
            clear_ped_blood_damage(z.handle);
            z.has_gore_applied = false;
            ++g_total_gore_recycled;
        }
    }

    log_fmt(VISE_LOG_INFO, "[\\] Recycled corpse decals & stamped %d wound packs across %d closest infected",
            total_packs, zombies_hit);
    show_hud_hint_fmt("GORE VFX", 3.0f, "Restamped %d wound packs on %d closest infected.",
                      total_packs, zombies_hit);
}

void tick_zombie_per_frame_locomotion() noexcept {
    for (const auto& z : g_zombies) {
        if (!does_entity_exist(z.handle) || is_ped_dead(z.handle)) continue;
        const bool rush_now = z.closing_far || (z.flank_rush_timer > 0.0f);
        apply_zombie_locomotion_frame(z.handle, z.sprint_rate, rush_now);
    }
}

void tick_zombie_weapon_lock() noexcept {
    if (g_wep_strip_attempts.size() > 512u) g_wep_strip_attempts.clear();
    for (auto& z : g_zombies) {
        if (!does_entity_exist(z.handle) || is_ped_dead(z.handle)) continue;
        if (!is_ped_armed_firearm(z.handle)) continue;
        int& tries = g_wep_strip_attempts[z.ecs_handle];
        if (tries >= 3) continue;
        ++tries;
        enforce_zombie_unarmed(z.handle);
        ++g_total_weapons_stripped;
        if (tries == 1 && z.current_target.valid() && does_entity_exist(z.current_target) &&
            !is_ped_dead(z.current_target) && !is_already_zombie(z.current_target)) {
            order_ped_combat(z.handle, z.current_target);
        }
        log_fmt(VISE_LOG_INFO, "[WEAPON-LOCK] Stripped firearm from infected #%d (ecs=0x%X try=%d/3)",
                g_total_weapons_stripped, z.ecs_handle, tries);
    }
}

void tick_contagious_infection(ScrGuid player_ped, Vec3 ppos, float step_dt) {
    const auto& preset = active_horde_preset();
    const size_t hard_cap = preset.max_active + kInfectionOverflowBuffer;

    // 1. Living bite-incubation timers (4.0..8.5s)
    for (auto it = g_incubating.begin(); it != g_incubating.end();) {
        if (!does_entity_exist(it->handle) || is_ped_dead(it->handle) ||
            is_already_zombie(it->handle) || is_ped_in_any_vehicle(it->handle) ||
            was_ever_zombie(it->handle, it->ecs_handle)) {
            it = g_incubating.erase(it);
            continue;
        }
        if (get_entity_health(it->handle) <= 15) {
            it = g_incubating.erase(it);
            continue;
        }

        it->incubation_left -= step_dt;
        if (it->incubation_left <= 0.0f) {
            if (g_zombies.size() < hard_cap) {
                const Vec3 pos = get_entity_coords(it->handle);
                const float hdg = get_entity_heading_rad(it->handle);
                const float d_player = std::sqrt(dist_sq(pos, ppos));
                const bool apply_gore = (d_player <= kGoreApplyRadius);
                const float sprint_rate = 1.24f + next_rng_01() * 0.10f;

                bool swapped_cop = false;
                if (it->was_cop && it->model_id != 0u && has_ped_pool_headroom()) {
                    const Vec3 spawn_pos = snap_to_ground(pos, pos.z);
                    const Mat44 mat = make_heading_matrix(spawn_pos, hdg);
                    DirectPedResult res{};
                    if (seh_create_ped_direct(g_game_base, it->model_id, &mat, &res) && does_entity_exist(res.guid)) {
                        mark_ever_zombie(it->handle, it->ecs_handle);
                        (void)destroy_direct_ped(player_ped, it->handle);
                        const ScrGuid victim = find_nearest_civilian_victim(player_ped, res.guid, spawn_pos, 55.0f, true);
                        configure_zombie(res.guid, victim, true, sprint_rate, false);
                        int gp = 0;
                        const bool gore_ok = apply_gore ? stamp_zombie_gore_and_dirt(res.guid, res.cped, &gp) : false;
                        mark_ever_zombie(res.guid, res.ecs_id);

                        if (d_player <= kGroanAudibleRange && g_groan_global_cooldown <= 0.0f) {
                            play_zombie_groan(res.guid);
                            g_groan_global_cooldown = kGlobalGroanCooldownSec;
                        }
                        g_zombies.push_back(TrackedZombie{
                            res.guid, res.ecs_id, victim,
                            ZombieOrigin::Infected, true, true, false, true,
                            gore_ok, apply_gore ? 2 : 0, apply_gore ? 1.2f : 0.0f,
                            sprint_rate, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 4.0f + next_rng_01() * 4.0f, true});
                        if (res.ecs_id != 0u) g_flee_next_check[res.ecs_id] = g_session_time + 9999.0f;
                        ++g_total_bite_turns;
                        swapped_cop = true;

                        log_fmt(VISE_LOG_INFO,
                                "[INFECTED] Bitten COP #%d TURNED via SWAP! (mid=0x%X dist=%.1fm, active=%zu/%zu)",
                                g_total_bite_turns, it->model_id, d_player, g_zombies.size(), preset.max_active);
                    }
                }

                if (!swapped_cop && d_player <= 55.0f && get_entity_health(it->handle) >= 50) {
                    const ScrGuid victim = find_nearest_civilian_victim(player_ped, it->handle, pos, 55.0f, true);
                    configure_zombie(it->handle, victim, false, sprint_rate, apply_gore);
                    mark_ever_zombie(it->handle, it->ecs_handle);

                    if (d_player <= kGroanAudibleRange && g_groan_global_cooldown <= 0.0f) {
                        play_zombie_groan(it->handle);
                        g_groan_global_cooldown = kGlobalGroanCooldownSec;
                    }
                    g_zombies.push_back(TrackedZombie{
                        it->handle, it->ecs_handle, victim,
                        ZombieOrigin::Infected, false, true, false, true,
                        apply_gore, apply_gore ? 2 : 0, apply_gore ? 1.2f : 0.0f,
                        sprint_rate, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 4.0f + next_rng_01() * 4.0f, it->was_cop});
                    if (it->ecs_handle != 0u) g_flee_next_check[it->ecs_handle] = g_session_time + 9999.0f;
                    ++g_total_bite_turns;

                    log_fmt(VISE_LOG_INFO,
                            "[INFECTED] Bitten %s #%d TURNED! (dist=%.1fm, active=%zu/%zu, rel=0x%08X)",
                            it->was_cop ? "COP" : "civilian", g_total_bite_turns,
                            d_player, g_zombies.size(), preset.max_active,
                            get_ped_rel_group(it->handle));
                }
            }
            it = g_incubating.erase(it);
            continue;
        }
        ++it;
    }

    // 2. Dead & severely-wounded reanimation timers (with natural Euphoria stand-up wait!)
    for (auto it = g_reanimating.begin(); it != g_reanimating.end();) {
        if (!does_entity_exist(it->handle) || is_already_zombie(it->handle) ||
            (!it->getting_up && was_ever_zombie(it->handle, it->ecs_handle)) ||
            is_ped_in_any_vehicle(it->handle)) {
            it = g_reanimating.erase(it);
            continue;
        }

        // Stage B: Wait for Euphoria to finish standing the revived ped up before handing combat tasks!
        if (it->getting_up) {
            if (is_ped_dead(it->handle) || get_entity_health(it->handle) <= 20) {
                it = g_reanimating.erase(it);
                continue;
            }
            it->getup_timer += step_dt;
            const bool stood_up = (it->getup_timer >= 0.45f && !is_ped_ragdoll(it->handle)) ||
                                  (it->getup_timer >= 2.6f);
            if (!stood_up) {
                ++it;
                continue;
            }

            if (g_zombies.size() < hard_cap) {
                const Vec3 pos          = get_entity_coords(it->handle);
                const float d_player    = std::sqrt(dist_sq(pos, ppos));
                const bool apply_gore   = (d_player <= kGoreApplyRadius);
                const float sprint_rate = 1.24f + next_rng_01() * 0.10f;
                const ScrGuid victim    = find_nearest_civilian_victim(player_ped, it->handle, pos, 55.0f, true);
                configure_zombie(it->handle, victim, false, sprint_rate, apply_gore);
                mark_ever_zombie(it->handle, it->ecs_handle);

                if (d_player <= kGroanAudibleRange && g_groan_global_cooldown <= 0.0f) {
                    play_zombie_groan(it->handle);
                    g_groan_global_cooldown = kGlobalGroanCooldownSec;
                }
                g_zombies.push_back(TrackedZombie{
                    it->handle, it->ecs_handle, victim,
                    ZombieOrigin::Reanim, false, true, false, true,
                    apply_gore, apply_gore ? 2 : 0, apply_gore ? 1.2f : 0.0f,
                    sprint_rate, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 3.0f + next_rng_01() * 4.0f, false});
                if (it->ecs_handle != 0u) g_flee_next_check[it->ecs_handle] = g_session_time + 9999.0f;
                ++g_total_reanims;

                log_fmt(VISE_LOG_INFO,
                        "[REANIM] %s civilian stood up IN-PLACE #%d (dist=%.1fm, getup=%.1fs, active=%zu/%zu)",
                        it->was_dead ? "Dead" : "Downed", g_total_reanims,
                        d_player, it->getup_timer, g_zombies.size(), preset.max_active);
            }
            it = g_reanimating.erase(it);
            continue;
        }

        // Stage A: Countdown while lying still on asphalt
        it->reanim_left -= step_dt;
        if (it->reanim_left <= 0.0f) {
            if (g_zombies.size() < hard_cap) {
                const Vec3 pos       = get_entity_coords(it->handle);
                const float hdg      = get_entity_heading_rad(it->handle);
                const float d_player = std::sqrt(dist_sq(pos, ppos));
                const bool apply_gore = (d_player <= kGoreApplyRadius);
                const float sprint_rate = 1.24f + next_rng_01() * 0.10f;

                bool rag_getup = false;
                const bool revived_in_place = (!it->was_cop) && (d_player <= 65.0f) &&
                                              try_revive_ped_in_place(it->handle, &rag_getup);
                if (revived_in_place) {
                    // Pre-lock zombie faction & gore so nearby undead don't stomp them during getup
                    lock_zombie_faction(it->handle);
                    mute_zombie_human_speech(it->handle);
                    if (apply_gore) (void)stamp_zombie_gore_and_dirt(it->handle, 0u, nullptr);

                    if (rag_getup || is_ped_ragdoll(it->handle)) {
                        it->getting_up  = true;
                        it->getup_timer = 0.0f;
                        ++it;
                        continue;
                    }

                    const ScrGuid victim = find_nearest_civilian_victim(player_ped, it->handle, pos, 55.0f, true);
                    configure_zombie(it->handle, victim, false, sprint_rate, apply_gore);
                    mark_ever_zombie(it->handle, it->ecs_handle);
                    if (d_player <= kGroanAudibleRange && g_groan_global_cooldown <= 0.0f) {
                        play_zombie_groan(it->handle);
                        g_groan_global_cooldown = kGlobalGroanCooldownSec;
                    }
                    g_zombies.push_back(TrackedZombie{
                        it->handle, it->ecs_handle, victim,
                        ZombieOrigin::Reanim, false, true, false, true,
                        apply_gore, apply_gore ? 2 : 0, apply_gore ? 1.2f : 0.0f,
                        sprint_rate, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 3.0f + next_rng_01() * 4.0f, false});
                    if (it->ecs_handle != 0u) g_flee_next_check[it->ecs_handle] = g_session_time + 9999.0f;
                    ++g_total_reanims;

                    log_fmt(VISE_LOG_INFO,
                            "[REANIM] %s civilian rose IN-PLACE #%d (dist=%.1fm, active=%zu/%zu)",
                            it->was_dead ? "Dead" : "Downed", g_total_reanims,
                            d_player, g_zombies.size(), preset.max_active);
                } else if (it->model_id != 0u && has_ped_pool_headroom()) {
                    mark_ever_zombie(it->handle, it->ecs_handle);
                    const Vec3 spawn_pos = snap_to_ground(pos, pos.z);
                    const Mat44 mat = make_heading_matrix(spawn_pos, hdg);
                    DirectPedResult res{};
                    if (seh_create_ped_direct(g_game_base, it->model_id, &mat, &res) && does_entity_exist(res.guid)) {
                        (void)destroy_direct_ped(player_ped, it->handle);
                        const ScrGuid victim = find_nearest_civilian_victim(player_ped, res.guid, spawn_pos, 55.0f, true);
                        configure_zombie(res.guid, victim, true, sprint_rate, false);
                        int gp = 0;
                        const bool gore_ok = apply_gore ? stamp_zombie_gore_and_dirt(res.guid, res.cped, &gp) : false;
                        mark_ever_zombie(res.guid, res.ecs_id);

                        if (d_player <= kGroanAudibleRange && g_groan_global_cooldown <= 0.0f) {
                            play_zombie_groan(res.guid);
                            g_groan_global_cooldown = kGlobalGroanCooldownSec;
                        }
                        g_zombies.push_back(TrackedZombie{
                            res.guid, res.ecs_id, victim,
                            ZombieOrigin::Reanim, true, true, false, true,
                            gore_ok, apply_gore ? 2 : 0, apply_gore ? 1.2f : 0.0f,
                            sprint_rate, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 3.0f + next_rng_01() * 4.0f, it->was_cop});
                        if (res.ecs_id != 0u) g_flee_next_check[res.ecs_id] = g_session_time + 9999.0f;
                        ++g_total_reanims;

                        log_fmt(VISE_LOG_INFO,
                                "[REANIM] %s %s rose via SWAP #%d (mid=0x%X dist=%.1fm gore=%d active=%zu/%zu)",
                                it->was_dead ? "Dead" : "Downed", it->was_cop ? "COP" : "civilian",
                                g_total_reanims, it->model_id, d_player, gp, g_zombies.size(), preset.max_active);
                    }
                }
            }
            it = g_reanimating.erase(it);
            continue;
        }
        ++it;
    }

    if (g_zombies.empty() || g_game_base == 0u) return;

    std::array<Vec3, 48> z_pos{};
    size_t z_n = 0;
    for (const auto& z : g_zombies) {
        if (z_n >= z_pos.size()) break;
        if (!does_entity_exist(z.handle) || is_ped_dead(z.handle)) continue;
        z_pos[z_n++] = get_entity_coords(z.handle);
    }
    if (z_n == 0) return;

    size_t cop_zombies_now = 0u;
    for (const auto& z : g_zombies) {
        if (z.from_cop) ++cop_zombies_now;
    }
    const size_t max_cop_zombies = std::max<size_t>(2u, preset.max_active / 3u);

    // 3. Scan living nearby humans for fresh zombie bites
    if (!g_cached_humans.empty() && g_incubating.size() < 8u) {
        for (const auto& h : g_cached_humans) {
            if (h.ecs == 0u || is_already_zombie(h.guid) || is_already_incubating(h.guid) ||
                is_already_reanimating(h.guid) || is_dispatched_cop(h.guid) ||
                is_turning_driver(h.guid) || was_ever_zombie(h.guid, h.ecs)) {
                continue;
            }
            if (!does_entity_exist(h.guid) || is_ped_dead(h.guid) || is_ped_in_any_vehicle(h.guid)) continue;
            if (is_mission_entity(h.guid)) continue;

            const int32_t hp = get_entity_health(h.guid);
            if (hp <= 15) continue;

            auto base_it = g_civ_baseline_hp.find(h.ecs);
            if (base_it == g_civ_baseline_hp.end()) {
                g_civ_baseline_hp[h.ecs] = hp;
                continue;
            }
            if (hp > base_it->second) {
                base_it->second = hp;
                continue;
            }
            if ((base_it->second - hp) < 8) continue;

            const Vec3 cpos = get_entity_coords(h.guid);
            bool bitten = false;
            for (size_t zi = 0; zi < z_n; ++zi) {
                if (dist_sq(cpos, z_pos[zi]) <= (4.0f * 4.0f)) { bitten = true; break; }
            }
            if (bitten) {
                base_it->second = hp;
                const uint32_t rel = get_ped_rel_group(h.guid);
                const bool is_cop = is_known_law_rel_group(rel);
                if (is_cop && cop_zombies_now >= max_cop_zombies) continue;
                uint32_t mid = 0u;
                if (is_cop) {
                    const uintptr_t cp = seh_find_cped_by_guid(g_game_base, h.guid, nullptr);
                    if (cp != 0u) mid = seh_read_cped_model_id(cp);
                    ++cop_zombies_now;
                }
                const float delay = 4.0f + next_rng_01() * 4.5f;
                g_incubating.push_back(PendingInfection{h.guid, h.ecs, mid, delay, is_cop});
                if (g_incubating.size() >= 8u) break;
            }
        }
    }

    // 4. Scan pool for dead or severely wounded NON-ZOMBIE civilians near a live zombie (<=4.5m)
    if (g_reanimating.size() < 6u) {
        std::array<uintptr_t, 512> cpeds{};
        std::array<uint32_t, 512>  ecs_ids{};
        const uint32_t live_n = seh_collect_live_peds(g_game_base, cpeds.data(), ecs_ids.data(), 512u);
        const float prox_r2 = kReanimProximityDist * kReanimProximityDist;

        for (uint32_t i = 0; i < live_n && g_reanimating.size() < 6u; ++i) {
            ScrGuid h{};
            if (!seh_entity_to_guid(g_game_base, cpeds[i], &h)) continue;
            if (h.equals(player_ped) || is_already_zombie(h) || is_already_reanimating(h) ||
                is_already_incubating(h) || is_dispatched_cop(h) ||
                is_turning_driver(h) || was_ever_zombie(h, ecs_ids[i])) {
                continue;
            }
            if (!does_entity_exist(h) || is_ped_in_any_vehicle(h) || !is_ped_human(h)) continue;
            if (is_mission_entity(h)) continue;

            const bool dead_now = is_ped_dead(h);
            const int32_t hp = get_entity_health(h);
            const bool severely_wounded = !dead_now && ((hp > 0 && hp <= kReanimSevereHpCutoff) || is_ped_ragdoll(h));
            if (!dead_now && !severely_wounded) continue;

            const Vec3 cpos = get_entity_coords(h);
            if (dist_sq(cpos, ppos) > (110.0f * 110.0f)) continue;

            bool zombie_near = false;
            for (size_t zi = 0; zi < z_n; ++zi) {
                if (dist_sq(cpos, z_pos[zi]) <= prox_r2) { zombie_near = true; break; }
            }
            if (!zombie_near) continue;

            const uint32_t rel = get_ped_rel_group(h);
            const bool is_cop = is_known_law_rel_group(rel);
            if (is_cop && cop_zombies_now >= max_cop_zombies) {
                mark_ever_zombie(h, ecs_ids[i]);
                continue;
            }
            if (is_cop) ++cop_zombies_now;
            const uint32_t mid = seh_read_cped_model_id(cpeds[i]);
            const float delay = 3.5f + next_rng_01() * 3.5f;
            g_reanimating.push_back(PendingReanimation{h, ecs_ids[i], mid, delay, dead_now, is_cop});
        }
    }

    if (g_civ_baseline_hp.size() > 1024u) g_civ_baseline_hp.clear();
}

// Periodic Infected Driver Chaos (100% vanilla RAGE physics — ZERO teleports or artificial ejection forces!):
// Phase 1 (Lunge):        Seatbelt OFF (PCF 6=false) + FallsOutOfVehicleWhenKilled (PCF 21=true) + unlocked doors,
//                         blaring horn + native engine torque straight lunge (0.55..0.85s, zero AI braking).
// Phase 2 (SlumpCrash):   Driver dies behind wheel -> vanilla RAGE either tumbles them out the door (PCF 21) or
//                         launches them through the windshield (PCF 6=false) as steer bias + low grip skid the car!
// Phase 3 (DoorCheck):    If wreck stops at 0 m/s with body still inside, swing driver door open once for 1.4s
//                         so gravity can spill them out naturally; if wedged inside, leave as atmospheric wreck.
// Phase 4 (OnGroundWait): Once body settles on asphalt, hand to g_reanimating for smooth Euphoria stand-up!
void tick_infected_driver_chaos(ScrGuid player_ped, Vec3 ppos,
                                float move_dx, float move_dy, float player_speed, float dt) {
    if (g_game_base == 0u) return;

    const bool cruising_fast = (player_speed >= 8.0f && (move_dx * move_dx + move_dy * move_dy) > 0.25f);

    auto stop_horn_once = [](TurningDriver& td) noexcept {
        if (!td.horn_stopped && td.veh.valid() && does_entity_exist(td.veh)) {
            NativeCall sh;
            sh.push_handle(td.veh);
            (void)sh.invoke(nat::STOP_VEHICLE_HORN);
        }
        td.horn_stopped = true;
    };

    auto restore_veh_physics_once = [](TurningDriver& td) noexcept {
        if (!td.phys_restored && td.veh.valid() && does_entity_exist(td.veh)) {
            { NativeCall cp; cp.push_handle(td.veh); cp.push_f32(1.0f);  (void)cp.invoke(nat::SET_VEHICLE_CHEAT_POWER_INCREASE); }
            { NativeCall ts; ts.push_handle(td.veh); ts.push_f32(0.0f);  (void)ts.invoke(nat::MODIFY_VEHICLE_TOP_SPEED); }
            { NativeCall rg; rg.push_handle(td.veh); rg.push_bool(false); (void)rg.invoke(nat::SET_VEHICLE_REDUCE_GRIP); }
            { NativeCall sb; sb.push_handle(td.veh); sb.push_f32(0.0f);  (void)sb.invoke(nat::SET_VEHICLE_STEER_BIAS); }
        }
        td.phys_restored = true;
    };

    // 1. Advance active turning drivers
    for (auto it = g_turning_drivers.begin(); it != g_turning_drivers.end();) {
        if (!does_entity_exist(it->ped) || is_already_zombie(it->ped)) {
            stop_horn_once(*it);
            restore_veh_physics_once(*it);
            it = g_turning_drivers.erase(it);
            continue;
        }
        const Vec3 dpos = get_entity_coords(it->ped);
        const float d2  = dist_sq(dpos, ppos);
        const bool passed_behind = cruising_fast && (d2 > (75.0f * 75.0f)) &&
                                   (((dpos.x - ppos.x) * move_dx + (dpos.y - ppos.y) * move_dy) < -35.0f);
        if (d2 > (210.0f * 210.0f) || passed_behind) {
            stop_horn_once(*it);
            restore_veh_physics_once(*it);
            it = g_turning_drivers.erase(it);
            continue;
        }

        it->phase_timer += dt;
        const bool in_veh = is_ped_in_any_vehicle(it->ped);
        const bool dead   = is_ped_dead(it->ped);
        const bool veh_ok = it->veh.valid() && does_entity_exist(it->veh);
        const float vspd  = veh_ok ? get_entity_speed(it->veh) : 0.0f;

        if (it->phase == DriverPhase::Lunge) {
            if (vspd > it->peak_speed) it->peak_speed = vspd;

            if (!in_veh) {
                stop_horn_once(*it);
                restore_veh_physics_once(*it);
                it->fell_naturally = true;
                it->phase          = DriverPhase::OnGroundWait;
                it->phase_timer    = 0.0f;
                ++it;
                continue;
            }
            if (dead) {
                it->phase         = DriverPhase::SlumpCrash;
                it->phase_timer   = 0.0f;
                it->stopped_timer = 0.0f;
                ++it;
                continue;
            }

            const bool hard_hit = (it->phase_timer >= 0.25f && it->peak_speed >= 8.0f &&
                                   vspd <= it->peak_speed * 0.48f);
            if (hard_hit && !it->impacted) {
                it->impacted = true;
                NativeCall shk;
                shk.push_i32(101);
                shk.push_vec3(veh_ok ? get_entity_coords(it->veh) : dpos);
                shk.push_f32(28.0f);
                (void)shk.invoke(nat::EVENT_ADD_SHOCKING_EVENT_AT_POS);
            }

            if (hard_hit || it->phase_timer >= it->lunge_dur) {
                // Unlock doors + enable vanilla PCF_FallsOutOfVehicleWhenKilled (21) right before slumping!
                if (veh_ok) {
                    NativeCall ul; ul.push_handle(it->veh); ul.push_i32(1);
                    (void)ul.invoke(nat::SET_VEHICLE_DOORS_LOCKED);
                }
                set_ped_config_flag_safe(it->ped, kPcfDisableExitThroughWindscreen, false);
                set_ped_config_flag_safe(it->ped, kPcfFallsOutOfVehicleWhenKilled,  true);
                set_entity_health_safe(it->ped, 0);

                if (veh_ok) {
                    { NativeCall sb; sb.push_handle(it->veh); sb.push_f32(it->steer_bias); (void)sb.invoke(nat::SET_VEHICLE_STEER_BIAS); }
                    if (vspd >= 6.0f) {
                        NativeCall rg; rg.push_handle(it->veh); rg.push_bool(true);
                        (void)rg.invoke(nat::SET_VEHICLE_REDUCE_GRIP);
                    }
                }
                it->phase         = DriverPhase::SlumpCrash;
                it->phase_timer   = 0.0f;
                it->stopped_timer = 0.0f;
            }
            ++it;
            continue;
        }

        if (it->phase == DriverPhase::SlumpCrash) {
            if (vspd > it->peak_speed) it->peak_speed = vspd;

            if (veh_ok && in_veh && !it->impacted && vspd > 2.5f && it->phase_timer < 3.0f) {
                NativeCall sb;
                sb.push_handle(it->veh);
                sb.push_f32(it->steer_bias);
                (void)sb.invoke(nat::SET_VEHICLE_STEER_BIAS);
            }

            if (!it->impacted && it->phase_timer >= 0.20f && it->peak_speed >= 8.0f &&
                vspd <= it->peak_speed * 0.48f) {
                it->impacted = true;
                NativeCall shk;
                shk.push_i32(101);
                shk.push_vec3(veh_ok ? get_entity_coords(it->veh) : dpos);
                shk.push_f32(28.0f);
                (void)shk.invoke(nat::EVENT_ADD_SHOCKING_EVENT_AT_POS);
            }

            // Vanilla RAGE fall-out (PCF 21) or windshield ejection (PCF 6=false)!
            if (!in_veh) {
                stop_horn_once(*it);
                restore_veh_physics_once(*it);
                it->fell_naturally = true;
                it->phase          = DriverPhase::OnGroundWait;
                it->phase_timer    = 0.0f;
                ++it;
                continue;
            }

            if (vspd < 0.45f) it->stopped_timer += dt;
            else              it->stopped_timer  = 0.0f;

            if (it->stopped_timer >= 0.50f) {
                restore_veh_physics_once(*it);
                it->phase       = DriverPhase::DoorCheck;
                it->phase_timer = 0.0f;
                it->door_opened = false;
                ++it;
                continue;
            }

            if (it->phase_timer >= 7.5f) {
                stop_horn_once(*it);
                restore_veh_physics_once(*it);
                it = g_turning_drivers.erase(it);
                continue;
            }
            ++it;
            continue;
        }

        if (it->phase == DriverPhase::DoorCheck) {
            if (!in_veh) {
                stop_horn_once(*it);
                it->fell_naturally = true;
                it->phase          = DriverPhase::OnGroundWait;
                it->phase_timer    = 0.0f;
                ++it;
                continue;
            }
            if (!veh_ok) {
                it = g_turning_drivers.erase(it);
                continue;
            }

            if (!it->door_opened && it->phase_timer >= 0.40f) {
                { NativeCall ul; ul.push_handle(it->veh); ul.push_i32(1); (void)ul.invoke(nat::SET_VEHICLE_DOORS_LOCKED); }
                {
                    NativeCall op;
                    op.push_handle(it->veh); op.push_i32(0); op.push_bool(true); op.push_bool(false);
                    (void)op.invoke(nat::SET_VEHICLE_DOOR_OPEN);
                }
                it->door_opened = true;
                it->phase_timer = 0.0f;
                ++it;
                continue;
            }

            // If gravity didn't spill the corpse out naturally after 1.4s, leave them slumped in the wreck (zero pop-in!)
            if (it->door_opened && it->phase_timer >= 1.4f) {
                stop_horn_once(*it);
                log_fmt(VISE_LOG_INFO,
                        "[DRIVER-TURN] Dead driver remained slumped inside wreck (dist=%.1fm, zero pop-in)",
                        std::sqrt(d2));
                it = g_turning_drivers.erase(it);
                continue;
            }
            ++it;
            continue;
        }

        // Phase 4: OnGroundWait — wait until naturally-ejected/fallen corpse settles on asphalt -> g_reanimating!
        if (in_veh) {
            it = g_turning_drivers.erase(it);
            continue;
        }
        const float ped_spd = get_entity_speed(it->ped);
        const bool settled  = (it->phase_timer >= 0.70f && ped_spd < 0.65f) || (it->phase_timer >= 2.5f);
        if (!settled) {
            ++it;
            continue;
        }

        if (d2 <= (135.0f * 135.0f) && !is_already_reanimating(it->ped) && !was_ever_zombie(it->ped, it->ecs)) {
            const float delay = 1.6f + next_rng_01() * 1.4f;
            g_reanimating.push_back(PendingReanimation{it->ped, it->ecs, it->model_id, delay, dead, false, false, 0.0f});
            log_fmt(VISE_LOG_INFO,
                    "[DRIVER-TURN] Vanilla fall-out/eject settled on asphalt -> queued for Euphoria getup (dist=%.1fm, delay=%.1fs)",
                    std::sqrt(d2), delay);
        }
        it = g_turning_drivers.erase(it);
    }

    // 2. Periodically infect a solo civilian driver while '-' Director is ON
    if (!g_ambient_horde_on || g_world_mode == WorldMode::GhostTown) return;

    g_driver_turn_timer -= dt;
    if (g_driver_turn_timer > 0.0f) return;
    if (g_turning_drivers.size() >= 2u) {
        g_driver_turn_timer = 2.0f;
        return;
    }

    const ScrGuid player_veh = get_vehicle_ped_is_using(player_ped);
    const bool cruising      = cruising_fast;
    const float min_d        = cruising ? std::clamp(player_speed * 1.6f, 45.0f, 75.0f) : 20.0f;
    const float max_d        = cruising ? std::clamp(player_speed * 3.8f + 35.0f, 115.0f, 155.0f) : 90.0f;
    const float min_d2       = min_d * min_d;
    const float max_d2       = max_d * max_d;

    std::array<uintptr_t, 512> cpeds{};
    std::array<uint32_t, 512>  ecs_ids{};
    const uint32_t live_n = seh_collect_live_peds(g_game_base, cpeds.data(), ecs_ids.data(), 512u);

    std::unordered_map<GuidKey, int, GuidKeyHash> veh_occ;
    struct DriverCand {
        ScrGuid  ped;
        uint32_t ecs;
        uint32_t model_id;
        ScrGuid  veh;
        Vec3     pos;
        float    dist;
        float    speed;
        int      score;
    };
    std::vector<DriverCand> raw_cands;
    raw_cands.reserve(32);

    for (uint32_t i = 0; i < live_n; ++i) {
        ScrGuid h{};
        if (!seh_entity_to_guid(g_game_base, cpeds[i], &h)) continue;
        if (h.equals(player_ped)) continue;
        if (!does_entity_exist(h) || is_ped_dead(h)) continue;

        const ScrGuid veh = get_vehicle_ped_is_using(h);
        if (!veh.valid()) continue;
        ++veh_occ[GuidKey{veh.lo, veh.hi}];

        if (veh.equals(player_veh) || is_dispatched_van(veh) || is_mission_entity(veh)) continue;
        if (is_already_zombie(h) || is_dispatched_cop(h) || is_turning_driver(h) ||
            was_ever_zombie(h, ecs_ids[i]) || is_mission_entity(h) || !is_ped_human(h)) continue;
        if (g_turned_driver_ecs.find(ecs_ids[i]) != g_turned_driver_ecs.end()) continue;
        if (is_known_law_rel_group(get_ped_rel_group(h))) continue;
        if (get_entity_health(h) < 50) continue;

        const Vec3 vpos = get_entity_coords(veh);
        const float d2  = dist_sq(vpos, ppos);
        if (d2 < min_d2 || d2 > max_d2) continue;
        if (std::fabs(vpos.z - ppos.z) > 10.0f) continue;

        const float d   = std::sqrt(d2);
        const float rxv = vpos.x - ppos.x;
        const float ryv = vpos.y - ppos.y;
        const float dx  = rxv / std::max(d, 0.001f);
        const float dy  = ryv / std::max(d, 0.001f);
        const float spd = get_entity_speed(veh);

        if (cruising && spd < 4.0f) continue;

        int score = static_cast<int>(next_rng() % 14u);
        if (spd >= 8.0f) score += 36;

        if (cruising) {
            const float fwd_dot = dx * move_dx + dy * move_dy;
            const float lateral = std::fabs(rxv * (-move_dy) + ryv * move_dx);
            if (fwd_dot < 0.78f || lateral > 22.0f) continue;
            score += static_cast<int>(fwd_dot * 40.0f);
            score -= static_cast<int>(lateral * 1.4f);
            const float ideal = std::clamp(player_speed * 2.7f, 65.0f, 115.0f);
            score -= static_cast<int>(std::fabs(d - ideal) * 0.50f);
        } else {
            const float cam_dot = dx * g_cam_fwd_x + dy * g_cam_fwd_y;
            score += (cam_dot > 0.35f) ? 40 : -15;
            if (d >= 24.0f && d <= 68.0f) score += 20;
        }
        raw_cands.push_back(DriverCand{h, ecs_ids[i], seh_read_cped_model_id(cpeds[i]), veh, vpos, d, spd, score});
    }

    int solo_count = 0;
    size_t best_idx = raw_cands.size();
    int best_score = -9999;
    for (size_t i = 0; i < raw_cands.size(); ++i) {
        if (veh_occ[GuidKey{raw_cands[i].veh.lo, raw_cands[i].veh.hi}] != 1) continue;
        ++solo_count;
        if (raw_cands[i].score > best_score) {
            best_score = raw_cands[i].score;
            best_idx   = i;
        }
    }

    if (best_idx >= raw_cands.size()) {
        g_driver_turn_timer = cruising ? 1.5f : 3.5f;
        return;
    }

    const float base_cd = (cruising && player_speed >= 12.0f) ? 4.5f
                        : ((solo_count >= 5) ? 9.5f : 13.5f);
    g_driver_turn_timer = base_cd + next_rng_01() * (cruising ? 2.5f : 3.5f);

    const auto& pick = raw_cands[best_idx];
    ensure_factions(player_ped);

    if (g_turned_driver_ecs.size() > 512u) g_turned_driver_ecs.clear();
    g_turned_driver_ecs.insert(pick.ecs);
    g_flee_next_check[pick.ecs] = g_session_time + 9999.0f;

    // Pre-arm seatbelt OFF (6=false) and vanilla fall-out-when-killed (21=true)
    set_ped_config_flag_safe(pick.ped, kPcfDisableExitThroughWindscreen, false);
    set_ped_config_flag_safe(pick.ped, kPcfFallsOutOfVehicleWhenKilled,  true);

    const bool  moving_fast = (pick.speed >= 6.0f);
    const float torque_mult = moving_fast ? 4.0f : 2.2f;
    { NativeCall cp; cp.push_handle(pick.veh); cp.push_f32(torque_mult); (void)cp.invoke(nat::SET_VEHICLE_CHEAT_POWER_INCREASE); }
    { NativeCall ts; ts.push_handle(pick.veh); ts.push_f32(90.0f);       (void)ts.invoke(nat::MODIFY_VEHICLE_TOP_SPEED); }

    const Vec3  fwd  = get_entity_forward(pick.veh);
    const float flen = std::max(std::sqrt(fwd.x * fwd.x + fwd.y * fwd.y), 0.001f);
    const float fx   = fwd.x / flen;
    const float fy   = fwd.y / flen;
    const float rx   = fy;
    const float ry   = -fx;
    const float side = ((next_rng() & 1u) == 0u) ? 1.0f : -1.0f;
    const float lat  = 8.0f + next_rng_01() * 6.0f;

    const Vec3 surge_pt{pick.pos.x + fx * 180.0f + rx * side * lat,
                        pick.pos.y + fy * 180.0f + ry * side * lat,
                        pick.pos.z, 0.0f};

    {
        NativeCall ds;
        ds.push_handle(pick.ped);
        ds.push_handle(pick.veh);
        ds.push_vec3(surge_pt);
        ds.push_f32(60.0f);
        ds.push_f32(2.0f);
        ds.push_i32(0);
        ds.push_bool(false);
        (void)ds.invoke(nat::TASK_VEHICLE_DRIVE_STRAIGHT_TO_POINT);
    }
    { NativeCall hn; hn.push_handle(pick.veh); hn.push_i32(6500); (void)hn.invoke(nat::PLAY_VEHICLE_HORN_FOR_DURATION); }

    const float steer_bias = -side * (moving_fast ? (0.48f + next_rng_01() * 0.24f) : (0.35f + next_rng_01() * 0.18f));
    const float lunge_dur  = moving_fast ? (0.55f + next_rng_01() * 0.30f) : (0.75f + next_rng_01() * 0.30f);

    g_turning_drivers.push_back(TurningDriver{
        pick.ped, pick.ecs, pick.model_id, pick.veh,
        DriverPhase::Lunge, 0.0f, lunge_dur, 0.0f, steer_bias, pick.speed,
        false, false, false, false, false});
    ++g_total_infected_drivers;

    log_fmt(VISE_LOG_INFO,
            "[DRIVER-TURN] Driver #%d lunging then slumping at %.1fm (%s, vspd=%.1fm/s, pwr=%.1fx, bias=%.2f)!",
            g_total_infected_drivers, pick.dist,
            cruising ? "LANE-AHEAD" : "NEARBY", pick.speed, torque_mult, steer_bias);
}

void tick_dispatched_cops_arrival_and_weapons(Vec3 ppos, float step_dt) noexcept {
    if (g_dispatched_cops.empty() || g_game_base == 0u) return;

    for (auto& cop : g_dispatched_cops) {
        if (!does_entity_exist(cop.handle) || is_ped_dead(cop.handle)) continue;

        if (cop.en_route) {
            cop.drive_timer   += step_dt;
            cop.reroute_timer += step_dt;
            const Vec3 cpos = get_entity_coords(cop.handle);
            const ScrGuid nz = find_nearest_zombie_for_cop(cpos, 120.0f);
            const float nz_d2 = nz.valid() ? dist_sq(cpos, get_entity_coords(nz)) : 1e18f;
            const bool near_zombie = nz.valid() && (nz_d2 <= (34.0f * 34.0f));
            const bool near_dest   = (cop.drive_timer >= 3.5f) && (dist_sq(cpos, cop.drive_dest) <= (26.0f * 26.0f));
            const bool left_van    = !is_ped_in_any_vehicle(cop.handle);

            // Commit to our road node (no 3s U-turn ping-pong): only reroute if ZERO zombies remain within 60m (7s min interval)
            if (cop.is_driver && !near_zombie && !near_dest && !left_van && cop.reroute_timer >= 7.0f &&
                cop.assigned_veh.valid() && does_entity_exist(cop.assigned_veh)) {
                cop.reroute_timer = 0.0f;
                const ScrGuid z_at_dest = find_nearest_zombie_for_cop(cop.drive_dest, 60.0f);
                if (!z_at_dest.valid()) {
                    ScrGuid fresh_z = find_nearest_zombie_for_cop(cpos, 150.0f);
                    if (!fresh_z.valid()) fresh_z = find_nearest_zombie_for_cop(ppos, 120.0f);
                    if (fresh_z.valid()) {
                        Vec3 new_dest = get_entity_coords(fresh_z);
                        Vec3 road_nd{};
                        float road_hdg = 0.0f;
                        if (path_closest_vehicle_node_rad(new_dest, &road_nd, &road_hdg) &&
                            dist_sq(road_nd, new_dest) <= (45.0f * 45.0f)) {
                            new_dest = road_nd;
                        }
                        if (dist_sq(new_dest, cop.drive_dest) > (35.0f * 35.0f)) {
                            for (auto& mate : g_dispatched_cops) {
                                if (mate.assigned_veh.equals(cop.assigned_veh)) mate.drive_dest = new_dest;
                            }
                            NativeCall drv;
                            drv.push_handle(cop.handle);
                            drv.push_handle(cop.assigned_veh);
                            drv.push_vec3(new_dest);
                            drv.push_f32(25.0f);
                            drv.push_i32(0);
                            drv.push_u64(0ULL);
                            drv.push_i32(786492);
                            drv.push_f32(10.0f);
                            drv.push_f32(10.0f);
                            (void)drv.invoke(nat::TASK_VEHICLE_DRIVE_TO_COORD);
                        }
                    }
                }
            }

            if (cop.drive_timer >= 5.0f && get_entity_speed(cop.handle) < 0.8f && nz_d2 > (45.0f * 45.0f)) {
                cop.stuck_timer += step_dt;
            } else {
                cop.stuck_timer = 0.0f;
            }
            const bool stuck_bail = (cop.stuck_timer >= 6.0f);

            if (near_zombie || near_dest || left_van || stuck_bail || cop.drive_timer >= 32.0f) {
                // Classic v0.5.6 natural handoff: no fake braking or forced lockstep eject — let RAGE skid, stop & scramble out!
                cop.en_route = false;
                { NativeCall c; c.push_handle(cop.handle); c.push_i32(kCombatAttrUseVehicle); c.push_bool(false); (void)c.invoke(nat::SET_PED_COMBAT_ATTRIBUTES); }
                if (!cop.is_diverted && cop.weapon_hash != 0u) {
                    const uintptr_t cped = seh_find_cped_by_guid(g_game_base, cop.handle, nullptr);
                    if (cped != 0u) seh_equip_ped_weapon_direct(g_game_base, cped, cop.weapon_hash);
                    equip_and_refill_firearm(cop.handle, cop.weapon_hash);
                }
                if (nz.valid()) {
                    cop.current_target = nz; cop.area_clear = false; cop.idle_clear_timer = 0.0f;
                    order_ped_combat(cop.handle, nz);
                }
                if (cop.is_driver) {
                    log_fmt(VISE_LOG_INFO, "[VCPD-PATROL] %s unit arrived (%.1fs drive) — engaging naturally!",
                            cop.is_diverted ? "Diverted cruiser" : "Approaching", cop.drive_timer);
                }
            }
        } else if (cop.bailout_timer > 0.0f) {
            cop.bailout_timer -= step_dt;
            if (!is_ped_in_any_vehicle(cop.handle) || cop.bailout_timer <= 0.0f) {
                cop.bailout_timer = 0.0f;
                if (!cop.is_diverted && cop.weapon_hash != 0u) {
                    const uintptr_t cped = seh_find_cped_by_guid(g_game_base, cop.handle, nullptr);
                    if (cped != 0u) seh_equip_ped_weapon_direct(g_game_base, cped, cop.weapon_hash);
                    equip_and_refill_firearm(cop.handle, cop.weapon_hash);
                }
                const ScrGuid nz = find_nearest_zombie_for_cop(get_entity_coords(cop.handle), 105.0f);
                if (nz.valid()) {
                    cop.current_target = nz; cop.area_clear = false; cop.idle_clear_timer = 0.0f;
                    order_ped_combat(cop.handle, nz);
                }
            }
        }

        if (!cop.is_diverted && !cop.en_route && cop.bailout_timer <= 0.0f &&
            !cop.area_clear && !cop.equipped_live && cop.equip_retries > 0 && cop.weapon_hash != 0u) {
            if (is_ped_armed_firearm(cop.handle)) {
                cop.equipped_live = true;
                { NativeCall rf; rf.push_handle(cop.handle); (void)rf.invoke(nat::REFILL_AMMO_CURRENT_WEAPON); }
            } else {
                --cop.equip_retries;
                const uintptr_t cped = seh_find_cped_by_guid(g_game_base, cop.handle, nullptr);
                if (!cop.armed && cped != 0u) {
                    uint32_t mode = 0u;
                    cop.armed = seh_arm_ped_with_weapon(g_game_base, cped, cop.weapon_hash, &mode);
                    if (cop.armed) cop.grant_mode = mode;
                }
                if (has_ped_got_weapon(cop.handle, cop.weapon_hash) || cop.armed) {
                    if (cped != 0u) seh_equip_ped_weapon_direct(g_game_base, cped, cop.weapon_hash);
                    equip_and_refill_firearm(cop.handle, cop.weapon_hash);
                    if (is_ped_armed_firearm(cop.handle)) {
                        cop.equipped_live = true;
                        if (cop.current_target.valid() && does_entity_exist(cop.current_target) && !is_ped_dead(cop.current_target)) {
                            order_ped_combat(cop.handle, cop.current_target);
                        }
                    }
                }
            }
        }
    }
}

void refresh_living_humans_cache(ScrGuid player_ped, Vec3 ppos) {
    g_cached_humans.clear();
    if (g_game_base == 0) return;

    std::array<uintptr_t, 512> cpeds{};
    std::array<uint32_t, 512>  ecs_ids{};
    const uint32_t live_n = seh_collect_live_peds(g_game_base, cpeds.data(), ecs_ids.data(), 512u);
    g_cached_humans.reserve(64);
    for (uint32_t i = 0; i < live_n; ++i) {
        ScrGuid h{};
        if (!seh_entity_to_guid(g_game_base, cpeds[i], &h)) continue;
        if (h.equals(player_ped) || is_already_zombie(h)) continue;
        if (!does_entity_exist(h) || is_ped_dead(h) || is_ped_in_any_vehicle(h)) continue;
        if (!is_ped_human(h)) continue;
        const Vec3 hp = get_entity_coords(h);
        if (dist_sq(hp, ppos) > (135.0f * 135.0f)) continue;
        g_cached_humans.push_back(LivingHuman{h, ecs_ids[i], hp});
    }
}

void tick_zombie_and_cop_brains(ScrGuid player_ped, Vec3 ppos, float step_dt) {
    if (g_game_base == 0) return;

    const bool full_retarget_tick = ((g_brain_tick_counter % 3) == 0);
    ++g_brain_tick_counter;

    if (full_retarget_tick && !g_zombies.empty()) {
        refresh_living_humans_cache(player_ped, ppos);
    }

    if (!g_zombies.empty()) {
        const bool player_alive_on_foot = (!is_ped_dead(player_ped) && !is_ped_in_any_vehicle(player_ped));

        constexpr std::array<Vec3, 4> kFlankOffsets = {{
            { 0.95f,  0.35f, 0.0f, 0.0f},
            {-0.95f,  0.35f, 0.0f, 0.0f},
            { 0.55f, -0.95f, 0.0f, 0.0f},
            {-0.55f, -0.95f, 0.0f, 0.0f},
        }};

        for (size_t zi = 0; zi < g_zombies.size(); ++zi) {
            auto& z = g_zombies[zi];
            if (!does_entity_exist(z.handle) || is_ped_dead(z.handle)) continue;

            if (full_retarget_tick) {
                if (g_zombie_rel_group != 0u && get_ped_rel_group(z.handle) != g_zombie_rel_group) {
                    lock_zombie_faction(z.handle);
                    law_mark_zombie_visible_to_ambient_cops(z.handle);
                    ++g_total_rel_fixes;
                }
                set_ped_config_flag_safe(z.handle, kPcfCanAttackFriendly, false);
                mute_zombie_human_speech(z.handle);
            }

            if (z.gore_refresh_stage > 0) {
                z.gore_reapply_timer -= step_dt;
                if (z.gore_reapply_timer <= 0.0f) {
                    const Vec3 zp_tmp = get_entity_coords(z.handle);
                    if (dist_sq(zp_tmp, ppos) <= (kGoreApplyRadius * kGoreApplyRadius)) {
                        z.has_gore_applied = stamp_zombie_gore_and_dirt(z.handle, 0u, nullptr);
                    }
                    mute_zombie_human_speech(z.handle);
                    --z.gore_refresh_stage;
                    z.gore_reapply_timer = (z.gore_refresh_stage > 0) ? 1.4f : 0.0f;
                }
            }

            const int32_t cur_hp = get_entity_health(z.handle);
            const float cur_spd  = get_entity_speed(z.handle);
            if ((cur_hp > 0 && cur_hp <= 15 && cur_spd < 0.25f) ||
                (cur_hp > 0 && cur_hp <= 70 && cur_spd < 0.12f)) {
                z.downed_stall_timer += step_dt;
            } else {
                z.downed_stall_timer = 0.0f;
            }

            if (is_ped_ragdoll(z.handle)) continue;

            const Vec3 zp = get_entity_coords(z.handle);
            const float player_d2 = dist_sq(zp, ppos);

            z.next_groan_timer -= step_dt;
            if (z.next_groan_timer <= 0.0f) {
                z.next_groan_timer = 5.5f + next_rng_01() * 6.0f;
                if (player_d2 <= (kGroanAudibleRange * kGroanAudibleRange) &&
                    g_groan_global_cooldown <= 0.0f) {
                    play_zombie_groan(z.handle);
                    g_groan_global_cooldown = kGlobalGroanCooldownSec;
                }
            }

            z.task_refresh_timer += step_dt;
            if (z.queue_break_cooldown > 0.0f) z.queue_break_cooldown = std::max(0.0f, z.queue_break_cooldown - step_dt);
            if (z.flank_rush_timer > 0.0f)     z.flank_rush_timer     = std::max(0.0f, z.flank_rush_timer - step_dt);

            const ScrGuid live_melee_target = (cur_hp > 0 && player_d2 <= (65.0f * 65.0f))
                                                  ? get_melee_target_for_ped(z.handle)
                                                  : ScrGuid{};
            const bool hitting_teammate = live_melee_target.valid() && is_already_zombie(live_melee_target);
            const bool target_turned    = z.current_target.valid() && is_already_zombie(z.current_target);
            const bool target_invalid   = !z.current_target.valid() ||
                                          !does_entity_exist(z.current_target) ||
                                          is_ped_dead(z.current_target) ||
                                          target_turned ||
                                          hitting_teammate;
            if (target_turned || hitting_teammate) {
                clear_ped_tasks_soft(z.handle);
                z.current_target    = ScrGuid{};
                z.flank_rush_timer  = 0.0f;
                z.queue_stall_timer = 0.0f;
            }

            bool target_changed = false;
            if (full_retarget_tick || target_invalid) {
                ScrGuid closest_civ{};
                float best_civ_d2 = 55.0f * 55.0f;
                for (const auto& h : g_cached_humans) {
                    if (!does_entity_exist(h.guid) || is_ped_dead(h.guid) || is_already_zombie(h.guid)) continue;
                    const float d2 = dist_sq(zp, get_entity_coords(h.guid));
                    if (d2 < best_civ_d2) { best_civ_d2 = d2; closest_civ = h.guid; }
                }

                ScrGuid chosen = closest_civ;
                if (!z.is_ambient_outbreak) {
                    if (player_alive_on_foot && player_d2 < best_civ_d2 && player_d2 <= (45.0f * 45.0f)) chosen = player_ped;
                } else {
                    if (player_alive_on_foot && player_d2 <= (14.0f * 14.0f) && player_d2 < best_civ_d2) chosen = player_ped;
                }

                if (chosen.valid()) {
                    bool switch_target = target_invalid;
                    if (!switch_target) {
                        const float cur_d2 = dist_sq(zp, get_entity_coords(z.current_target));
                        if (cur_d2 > (40.0f * 40.0f)) {
                            switch_target = true;
                        } else if (z.current_target.equals(player_ped) && closest_civ.valid()) {
                            if ((best_civ_d2 < (9.0f * 9.0f) && best_civ_d2 < cur_d2) ||
                                (cur_d2 > (18.0f * 18.0f) && best_civ_d2 < (35.0f * 35.0f))) {
                                chosen = closest_civ;
                                switch_target = true;
                            }
                        } else if (!chosen.equals(z.current_target)) {
                            const float chosen_d2 = chosen.equals(player_ped) ? player_d2 : best_civ_d2;
                            if (chosen_d2 < (7.0f * 7.0f) && (chosen_d2 + 25.0f) < cur_d2) switch_target = true;
                        }
                    }

                    if (switch_target) {
                        z.current_target    = chosen;
                        z.nav_catching_up   = false;
                        z.flank_rush_timer  = 0.0f;
                        z.queue_stall_timer = 0.0f;
                        target_changed      = true;
                        ++g_total_retargets;
                    }
                }
            }

            if (!z.current_target.valid() || !does_entity_exist(z.current_target) ||
                is_ped_dead(z.current_target) || is_already_zombie(z.current_target)) {
                z.closing_far = false;
                continue;
            }

            const Vec3 tp = get_entity_coords(z.current_target);
            const float cur_d2 = dist_sq(zp, tp);
            z.closing_far = (cur_d2 > (kSprintBoostCutoffDist * kSprintBoostCutoffDist));

            const bool swinging = is_ped_performing_melee_action(z.handle);
            const bool in_queue_ring = (cur_d2 >= (kQueueRingMinDist * kQueueRingMinDist) &&
                                        cur_d2 <= (kQueueRingMaxDist * kQueueRingMaxDist));
            if (in_queue_ring && !swinging && cur_spd < 1.15f && z.flank_rush_timer <= 0.0f) {
                z.queue_stall_timer += step_dt;
            } else {
                z.queue_stall_timer = 0.0f;
            }

            if (z.flank_rush_timer > 0.0f) {
                if (cur_d2 <= (2.2f * 2.2f)) {
                    z.flank_rush_timer   = 0.0f;
                    z.task_refresh_timer = 0.0f;
                    set_ped_config_flag_safe(z.handle, kPcfShouldChargeNow, true);
                    order_ped_combat(z.handle, z.current_target);
                }
                continue;
            }

            if (z.queue_stall_timer >= kQueueStallThresholdSec && z.queue_break_cooldown <= 0.0f) {
                z.queue_stall_timer    = 0.0f;
                z.queue_break_cooldown = kQueueBreakCooldownSec;
                z.task_refresh_timer   = 0.0f;
                ++g_total_queue_breaks;

                if (cur_d2 <= (2.4f * 2.4f)) {
                    clear_ped_tasks_soft(z.handle);
                    set_ped_config_flag_safe(z.handle, kPcfShouldChargeNow, true);
                    order_ped_combat(z.handle, z.current_target);
                } else {
                    const Vec3 flank = kFlankOffsets[(zi + static_cast<size_t>(g_total_queue_breaks)) % kFlankOffsets.size()];
                    z.flank_rush_timer = 0.85f;
                    order_zombie_nav_catchup(z.handle, z.current_target, flank, 1400, 0.5f);
                }
                continue;
            }

            if (z.nav_catching_up) {
                if (cur_d2 <= (kReturnCombatDist * kReturnCombatDist)) {
                    z.nav_catching_up    = false;
                    z.task_refresh_timer = 0.0f;
                    order_ped_combat(z.handle, z.current_target);
                } else if (target_changed || z.task_refresh_timer >= 3.2f) {
                    z.task_refresh_timer = 0.0f;
                    order_zombie_nav_catchup(z.handle, z.current_target, Vec3{0.0f, 0.0f, 0.0f, 0.0f}, 4000, 2.0f);
                }
            } else {
                const bool in_combat = is_ped_in_combat(z.handle, z.current_target);
                if (cur_d2 > (kCatchupNavDist * kCatchupNavDist) && !in_combat && z.task_refresh_timer >= 1.5f) {
                    z.nav_catching_up    = true;
                    z.task_refresh_timer = 0.0f;
                    order_zombie_nav_catchup(z.handle, z.current_target, Vec3{0.0f, 0.0f, 0.0f, 0.0f}, 4000, 2.0f);
                } else if (target_changed || (z.task_refresh_timer >= 2.0f && !in_combat)) {
                    z.task_refresh_timer = 0.0f;
                    order_ped_combat(z.handle, z.current_target);
                }
            }
        }
    }

    if (!g_dispatched_cops.empty()) {
        for (auto& cop : g_dispatched_cops) {
            if (cop.en_route || cop.bailout_timer > 0.0f) continue;
            if (!does_entity_exist(cop.handle) || is_ped_dead(cop.handle)) continue;

            const Vec3 cpos = get_entity_coords(cop.handle);
            const ScrGuid nearest_z = find_nearest_zombie_for_cop(cpos, 95.0f);

            if (nearest_z.valid()) {
                cop.idle_clear_timer = 0.0f;
                const bool waking_up = cop.area_clear;
                if (waking_up) {
                    cop.area_clear = false;
                    { NativeCall a; a.push_handle(cop.handle); a.push_i32(kCombatAttrAlwaysFight); a.push_bool(true); (void)a.invoke(nat::SET_PED_COMBAT_ATTRIBUTES); }
                    { NativeCall k; k.push_handle(cop.handle); k.push_bool(true); (void)k.invoke(nat::SET_PED_KEEP_TASK); }
                }
                if (waking_up || full_retarget_tick) {
                    const bool target_gone = !cop.current_target.valid() ||
                                             !does_entity_exist(cop.current_target) ||
                                             is_ped_dead(cop.current_target);
                    if (waking_up || target_gone || !is_ped_in_combat(cop.handle, cop.current_target)) {
                        cop.current_target = nearest_z;
                        order_ped_combat(cop.handle, nearest_z);
                    }
                }
            } else {
                cop.idle_clear_timer += step_dt;
                if (!cop.area_clear && cop.idle_clear_timer >= 3.0f) {
                    cop.area_clear     = true;
                    cop.current_target = ScrGuid{};
                    { NativeCall a; a.push_handle(cop.handle); a.push_i32(kCombatAttrAlwaysFight); a.push_bool(false); (void)a.invoke(nat::SET_PED_COMBAT_ATTRIBUTES); }
                    { NativeCall k; k.push_handle(cop.handle); k.push_bool(false); (void)k.invoke(nat::SET_PED_KEEP_TASK); }
                    clear_ped_tasks_soft(cop.handle);
                    log_fmt(VISE_LOG_INFO, "[VCPD-PATROL] Street clear — officer lowering weapon & standing down");
                }
            }
        }
    }
}

// ============================================================================
// 8. Believable Long-Range Police Arrival, Ambient Diversion, F8 C4A & 911/Fear
// ============================================================================

bool is_pos_in_player_travel_path(Vec3 cand, Vec3 ppos, float vx, float vy, float spd) noexcept {
    const float dx = cand.x - ppos.x;
    const float dy = cand.y - ppos.y;
    const float d2 = dx * dx + dy * dy;

    if (d2 < (40.0f * 40.0f)) return true;
    if (spd < 2.5f) return false;

    const float inv_spd = 1.0f / spd;
    const float ux = vx * inv_spd;
    const float uy = vy * inv_spd;

    const float forward_proj = dx * ux + dy * uy;
    const float lateral_dist = std::fabs(dx * (-uy) + dy * ux);
    const float corridor_len = std::clamp(spd * 6.5f + 45.0f, 85.0f, 205.0f);

    if (forward_proj > -10.0f && forward_proj < corridor_len && lateral_dist < 28.0f) {
        return true;
    }

    const float dist = std::sqrt(d2);
    if (dist < (corridor_len * 0.85f) && forward_proj > 0.0f) {
        const float cos_ang = forward_proj / std::max(dist, 0.001f);
        if (cos_ang > 0.2588f) return true; // 75-degree forward travel cone
    }
    return false;
}

bool is_pos_in_camera_fov(Vec3 cand, Vec3 ppos, float cam_fx, float cam_fy, float max_dist) noexcept {
    const float dx = cand.x - ppos.x;
    const float dy = cand.y - ppos.y;
    const float d2 = dx * dx + dy * dy;
    if (d2 > (max_dist * max_dist)) return false;
    const float dist = std::sqrt(d2);
    if (dist < 1.0f) return true;
    const float cos_ang = (dx * cam_fx + dy * cam_fy) / dist;
    return cos_ang > 0.5736f; // cos(55 deg) -> reject entire 110-degree forward camera cone
}

// Strictly picks verified PATH road nodes inside the live ped bubble (115..162m primary, 88..122m fallback)
// outside BOTH camera FOV and true travel corridor — zero culled drivers or lane pop-in!
bool pick_long_range_road_node(Vec3 ppos, float vx, float vy, float spd,
                               float cam_fx, float cam_fy,
                               Vec3 target_pos, Vec3* out_pos, float* out_heading_rad) noexcept {
    const bool  moving   = (spd >= 2.5f);
    const float back_ang = moving ? std::atan2(-vy, -vx) : std::atan2(-cam_fy, -cam_fx);

    struct Ring { float min_r; float max_r; int probes; };
    const Ring rings[2] = {
        {115.0f, 162.0f, 16},
        {88.0f,  122.0f, 12},
    };

    for (const auto& ring : rings) {
        for (int attempt = 0; attempt < ring.probes; ++attempt) {
            const float ang = back_ang + (next_rng_01() - 0.5f) * (1.35f * kPi);
            const float r   = ring.min_r + next_rng_01() * (ring.max_r - ring.min_r);
            Vec3 probe{target_pos.x + std::cos(ang) * r, target_pos.y + std::sin(ang) * r, target_pos.z, 0.0f};

            Vec3 node_pos{};
            float node_hdg = 0.0f;
            if (!path_closest_vehicle_node_rad(probe, &node_pos, &node_hdg)) continue;

            const float dz  = std::fabs(node_pos.z - target_pos.z);
            const float dp2 = dist_sq(node_pos, ppos);
            const float dt2 = dist_sq(node_pos, target_pos);
            if (dz > 14.0f) continue;
            if (dp2 < (ring.min_r * ring.min_r * 0.80f) || dp2 > (175.0f * 175.0f)) continue;
            if (dt2 < (75.0f * 75.0f) || dt2 > (175.0f * 175.0f)) continue;
            if (is_pos_in_player_travel_path(node_pos, ppos, vx, vy, spd)) continue;
            if (is_pos_in_camera_fov(node_pos, ppos, cam_fx, cam_fy, 235.0f)) continue;

            const float fx = -std::sin(node_hdg), fy = std::cos(node_hdg);
            if ((fx * (target_pos.x - node_pos.x) + fy * (target_pos.y - node_pos.y)) < 0.0f) {
                node_hdg += kPi;
                if (node_hdg > 2.0f * kPi) node_hdg -= 2.0f * kPi;
            }
            *out_pos = node_pos;
            *out_heading_rad = node_hdg;
            return true;
        }
    }
    return false;
}

// Instantly seats all 2..4 officers in the same tick the responder vehicle spawns (deletes empty shell if driver fails!)
void seat_ground_crew_immediately(ScrGuid veh, Vec3 drive_dest, int want_cops, bool use_swat, Vec3 ppos) noexcept {
    if (!veh.valid() || !does_entity_exist(veh) || g_game_base == 0u) return;

    const Vec3 vpos = get_entity_coords(veh);
    constexpr int32_t kGroundSeats[4] = {-1, 0, 1, 2};
    const size_t cop_start_idx = g_dispatched_cops.size();
    int seated_count = 0;
    bool driver_seated = false;

    for (int i = 0; i < want_cops && i < 4 && g_dispatched_cops.size() < kMaxDispatchedCops; ++i) {
        if (!has_ped_pool_headroom()) break;
        const char* use_name = use_swat ? "swat" : "vcpd";
        const uint32_t mid = resolve_ready_cop_model_id(use_swat, g_total_drivein_units + i, &use_name);
        if (mid == 0u) continue;

        Vec3 off_pos = vpos;
        off_pos.x += (i % 2 == 0) ? 2.2f : -2.2f;
        off_pos.y += (i >= 2) ? 2.2f : 0.0f;
        off_pos.z += 0.3f;
        const Mat44 mat = make_facing_matrix(off_pos, drive_dest);

        DirectPedResult res{};
        if (!seh_create_ped_direct(g_game_base, mid, &mat, &res) || !does_entity_exist(res.guid)) continue;

        { NativeCall r; r.push_handle(res.guid); r.push_u32(kRelCop); (void)r.invoke(nat::SET_PED_RELATIONSHIP_GROUP_DEFAULT); }
        { NativeCall r; r.push_handle(res.guid); r.push_u32(kRelCop); (void)r.invoke(nat::SET_PED_RELATIONSHIP_GROUP_HASH); }
        set_entity_health_safe(res.guid, use_swat ? 240 : 200);
        if (use_swat) {
            for (int32_t zone = 0; zone < 6; ++zone) {
                NativeCall arm;
                arm.push_handle(res.guid); arm.push_f32(85.0f); arm.push_i32(zone); arm.push_bool(false);
                (void)arm.invoke(nat::FORCE_SET_PED_ARMOUR_ON_BODY_PART);
            }
        }
        { NativeCall c; c.push_handle(res.guid); c.push_i32(kCombatAttrAlwaysFight);      c.push_bool(true); (void)c.invoke(nat::SET_PED_COMBAT_ATTRIBUTES); }
        { NativeCall c; c.push_handle(res.guid); c.push_i32(kCombatAttrDisableFlee);      c.push_bool(true); (void)c.invoke(nat::SET_PED_COMBAT_ATTRIBUTES); }
        { NativeCall c; c.push_handle(res.guid); c.push_i32(kCombatAttrLeaveVehicles);    c.push_bool(true); (void)c.invoke(nat::SET_PED_COMBAT_ATTRIBUTES); }
        { NativeCall c; c.push_handle(res.guid); c.push_i32(kCombatAttrUseInfiniteClips); c.push_bool(true); (void)c.invoke(nat::SET_PED_COMBAT_ATTRIBUTES); }
        { NativeCall c; c.push_handle(res.guid); c.push_i32(kCombatAttrUseVehicle);       c.push_bool(true); (void)c.invoke(nat::SET_PED_COMBAT_ATTRIBUTES); }
        { NativeCall c; c.push_handle(res.guid); c.push_i32(2); (void)c.invoke(nat::SET_PED_COMBAT_ABILITY); }
        { NativeCall fp; fp.push_handle(res.guid); fp.push_i32(kCombatFloatFightProficiency); fp.push_f32(1.0f); (void)fp.invoke(nat::SET_COMBAT_FLOAT); }
        { NativeCall c; c.push_handle(res.guid); c.push_bool(true); (void)c.invoke(nat::SET_PED_KEEP_TASK); }
        if (g_hash_set_drops_weapons != 0) {
            NativeCall dr; dr.push_handle(res.guid); dr.push_bool(false);
            (void)dr.invoke(g_hash_set_drops_weapons);
        }

        const size_t wep_idx = use_swat
            ? (1u + (static_cast<size_t>(g_total_cops_spawned) % 2u))
            : (static_cast<size_t>(g_total_cops_spawned) % kVcpdWeapons.size());
        const auto& wep = kVcpdWeapons[wep_idx];
        uint32_t grant_mode = 0u;
        const bool armed = seh_arm_ped_with_weapon(g_game_base, res.cped, wep.hash, &grant_mode);
        equip_and_refill_firearm(res.guid, wep.hash);
        const bool live_firearm = is_ped_armed_firearm(res.guid);
        ++g_total_cops_spawned;

        bool seated = false;
        const bool is_driver = (i == 0);
        {
            NativeCall seat;
            seat.push_handle(res.guid); seat.push_handle(veh); seat.push_i32(kGroundSeats[i]);
            if (seat.invoke(nat::SET_PED_INTO_VEHICLE)) seated = is_ped_in_any_vehicle(res.guid);
        }
        if (seated) ++seated_count;

        if (seated && is_driver) {
            driver_seated = true;
            { NativeCall spd; spd.push_handle(veh); spd.push_f32(16.0f); (void)spd.invoke(nat::SET_VEHICLE_FORWARD_SPEED); }
            NativeCall drv;
            drv.push_handle(res.guid); drv.push_handle(veh);
            drv.push_vec3(drive_dest); drv.push_f32(25.0f);
            drv.push_i32(0); drv.push_u64(0ULL); drv.push_i32(786492);
            drv.push_f32(10.0f); drv.push_f32(10.0f);
            (void)drv.invoke(nat::TASK_VEHICLE_DRIVE_TO_COORD);
        }

        ScrGuid nearest_z{};
        if (!seated) {
            nearest_z = find_nearest_zombie_for_cop(vpos, 120.0f);
            if (nearest_z.valid()) order_ped_combat(res.guid, nearest_z);
        }

        g_dispatched_cops.push_back(TrackedCop{
            res.guid, veh, nearest_z, drive_dest,
            wep.hash, wep.name, grant_mode, live_firearm ? 0 : 8,
            0.0f, 0.0f, 0.0f, 0.0f, is_driver, seated, false, armed, live_firearm,
            use_swat, false, 0.0f});
        if (res.ecs_id != 0u) g_flee_next_check[res.ecs_id] = g_session_time + 9999.0f;
    }

    if (!driver_seated) {
        const ScrGuid pped = get_player_ped();
        while (g_dispatched_cops.size() > cop_start_idx) {
            (void)destroy_direct_ped(pped, g_dispatched_cops.back().handle);
            g_dispatched_cops.pop_back();
        }
        for (auto vit = g_dispatched_vans.begin(); vit != g_dispatched_vans.end();) {
            if (vit->handle.equals(veh)) vit = g_dispatched_vans.erase(vit);
            else                         ++vit;
        }
        (void)delete_vehicle_safe(veh);
        log_fmt(VISE_LOG_WARN, "[VCPD-PATROL] Driver failed to seat — deleted empty vehicle cleanly");
        return;
    }

    log_fmt(VISE_LOG_INFO,
            "[VCPD-PATROL] Rolling start! Seated %d/%d %s at %.1fm -> driving to outbreak (squad=%zu/%zu)",
            seated_count, want_cops, use_swat ? "Armored SWAT" : "VCPD",
            std::sqrt(dist_sq(vpos, ppos)), g_dispatched_cops.size(), kMaxDispatchedCops);
}

// Diverts an ALREADY-PATROLLING ambient police cruiser within 40..180m (100% organic, zero pop-in!)
bool try_divert_ambient_cruiser(ScrGuid player_ped, Vec3 ppos, Vec3 lead_pos, size_t tier_cop_cap) noexcept {
    if (g_game_base == 0u || g_dispatched_cops.size() + 1u >= tier_cop_cap) return false;

    const ScrGuid player_veh = get_vehicle_ped_is_using(player_ped);
    std::array<uintptr_t, 512> cpeds{};
    std::array<uint32_t, 512>  ecs_ids{};
    const uint32_t live_n = seh_collect_live_peds(g_game_base, cpeds.data(), ecs_ids.data(), 512u);

    ScrGuid best_veh{};
    float   best_d2 = 180.0f * 180.0f;

    struct AmbCop { ScrGuid ped; uint32_t ecs; ScrGuid veh; };
    std::vector<AmbCop> ambient_veh_cops;
    ambient_veh_cops.reserve(16);

    for (uint32_t i = 0; i < live_n; ++i) {
        ScrGuid h{};
        if (!seh_entity_to_guid(g_game_base, cpeds[i], &h)) continue;
        if (h.equals(player_ped) || is_already_zombie(h) || is_dispatched_cop(h)) continue;
        if (!does_entity_exist(h) || is_ped_dead(h) || is_mission_entity(h)) continue;
        if (!is_known_law_rel_group(get_ped_rel_group(h))) continue;

        const ScrGuid veh = get_vehicle_ped_is_using(h);
        if (!veh.valid() || veh.equals(player_veh) || is_dispatched_van(veh) || is_mission_entity(veh)) continue;

        const float d2 = dist_sq(get_entity_coords(veh), ppos);
        if (d2 < (40.0f * 40.0f) || d2 > (180.0f * 180.0f)) continue;

        ambient_veh_cops.push_back(AmbCop{h, ecs_ids[i], veh});
        if (d2 < best_d2) { best_d2 = d2; best_veh = veh; }
    }
    if (!best_veh.valid()) return false;

    Vec3 street_dest = lead_pos;
    Vec3 dest_node{};
    float dest_hdg = 0.0f;
    if (path_closest_vehicle_node_rad(lead_pos, &dest_node, &dest_hdg) &&
        dist_sq(dest_node, lead_pos) <= (45.0f * 45.0f)) {
        street_dest = dest_node;
    }

    { NativeCall s; s.push_handle(best_veh); s.push_bool(true); (void)s.invoke(nat::SET_VEHICLE_SIREN); }
    { NativeCall l; l.push_handle(best_veh); l.push_bool(true); (void)l.invoke(nat::SET_VEHICLE_ALL_LIGHTS_ON); }

    g_dispatched_vans.push_back(DispatchedVan{best_veh, 0.0f, true});
    int diverted_crew = 0;
    for (const auto& ac : ambient_veh_cops) {
        if (!ac.veh.equals(best_veh)) continue;
        if (g_dispatched_cops.size() >= tier_cop_cap) break;

        { NativeCall c; c.push_handle(ac.ped); c.push_i32(kCombatAttrAlwaysFight);   c.push_bool(true); (void)c.invoke(nat::SET_PED_COMBAT_ATTRIBUTES); }
        { NativeCall c; c.push_handle(ac.ped); c.push_i32(kCombatAttrDisableFlee);   c.push_bool(true); (void)c.invoke(nat::SET_PED_COMBAT_ATTRIBUTES); }
        { NativeCall c; c.push_handle(ac.ped); c.push_i32(kCombatAttrLeaveVehicles); c.push_bool(true); (void)c.invoke(nat::SET_PED_COMBAT_ATTRIBUTES); }
        { NativeCall c; c.push_handle(ac.ped); c.push_i32(kCombatAttrUseVehicle);    c.push_bool(true); (void)c.invoke(nat::SET_PED_COMBAT_ATTRIBUTES); }
        { NativeCall k; k.push_handle(ac.ped); k.push_bool(true); (void)k.invoke(nat::SET_PED_KEEP_TASK); }

        NativeCall drv;
        drv.push_handle(ac.ped); drv.push_handle(best_veh);
        drv.push_vec3(street_dest); drv.push_f32(25.0f);
        drv.push_i32(0); drv.push_u64(0ULL); drv.push_i32(786492);
        drv.push_f32(10.0f); drv.push_f32(10.0f);
        (void)drv.invoke(nat::TASK_VEHICLE_DRIVE_TO_COORD);

        g_dispatched_cops.push_back(TrackedCop{
            ac.ped, best_veh, ScrGuid{}, street_dest,
            0u, "Service Issue", 0u, 0,
            0.0f, 0.0f, 0.0f, 0.0f, (diverted_crew == 0), true, false, true, true,
            false, true, 0.0f});
        if (ac.ecs != 0u) g_flee_next_check[ac.ecs] = g_session_time + 9999.0f;
        ++diverted_crew;
    }

    if (diverted_crew > 0) {
        ++g_total_diverted_cruisers;
        log_fmt(VISE_LOG_INFO,
                "[VCPD-PATROL] Diverted real patrolling cruiser #%d from %.1fm (%d officer(s), zero pop-in)!",
                g_total_diverted_cruisers, std::sqrt(best_d2), diverted_crew);
        return true;
    }
    return false;
}

void dispatch_vcpd_for_response_level(ScrGuid player_ped, Vec3 ppos, Vec3 anchor_pos, bool forced) noexcept {
    if (g_response_level <= 0 || g_game_base == 0 || g_zombies.empty()) return;
    if (!forced && g_law_dispatch_cooldown > 0.0f) return;
    if (!forced && g_smooth_speed > 22.0f) return; // Only pause auto-dispatch during high-speed highway blasts
    if (!has_ped_pool_headroom()) return;

    size_t lead_idx = g_zombies.size();
    Vec3   lead_pos{};
    float  best_d2 = 130.0f * 130.0f;
    for (size_t i = 0; i < g_zombies.size(); ++i) {
        if (!does_entity_exist(g_zombies[i].handle) || is_ped_dead(g_zombies[i].handle)) continue;
        const Vec3 zp = get_entity_coords(g_zombies[i].handle);
        const float d2 = dist_sq(zp, anchor_pos);
        if (d2 < best_d2) { best_d2 = d2; lead_idx = i; lead_pos = zp; }
    }
    if (lead_idx >= g_zombies.size()) return;

    const int lvl = std::clamp(g_response_level, 1, 5);
    const size_t tier_van_cap = (lvl <= 2) ? 1u : 2u;
    const size_t tier_cop_cap = (lvl <= 2) ? 3u : ((lvl == 3) ? 5u : 6u);
    const float  tier_cd      = (lvl == 1) ? 36.0f : ((lvl == 2) ? 32.0f : ((lvl == 3) ? 28.0f : ((lvl == 4) ? 24.0f : 22.0f)));

    if (!forced && g_dispatched_cops.size() >= tier_cop_cap) return;
    if (g_dispatched_vans.size() >= tier_van_cap) return;

    const int room = static_cast<int>(tier_cop_cap - g_dispatched_cops.size());
    if (room < 2) return;

    // 1. On Tiers 1-3, try diverting an ALREADY-PATROLLING ambient cruiser first (100% organic, zero pop-in!)
    if (lvl <= 3 && try_divert_ambient_cruiser(player_ped, ppos, lead_pos, tier_cop_cap)) {
        g_law_dispatch_cooldown = tier_cd;
        return;
    }

    if (g_veh_spawn.stage != VehStage::Idle || !has_veh_pool_headroom()) return;

    // 2. Pick an off-screen PATH road node (115..162m) inside live ped bubble, outside camera FOV & travel corridor
    Vec3 road_pos{};
    float road_hdg = 0.0f;
    if (!pick_long_range_road_node(ppos, g_smooth_vel_x, g_smooth_vel_y, g_smooth_speed,
                                   g_cam_fwd_x, g_cam_fwd_y, lead_pos, &road_pos, &road_hdg)) {
        return;
    }

    g_law_dispatch_cooldown = tier_cd;
    ensure_cop_models_requested();

    uint64_t    veh_model = kModelPatrolSuv;
    const char* unit_tag  = "VCPD Tactical SUV";
    bool        use_swat  = false;
    int         want_crew = 3;

    if (lvl == 1) {
        veh_model = kModelPatrolSuv; unit_tag = "VCPD Tactical SUV"; want_crew = 3;
    } else if (lvl == 2) {
        if ((g_total_drivein_units % 2) == 1) {
            veh_model = kModelFireTruck; unit_tag = "MTL Fire Pumper"; want_crew = 2;
        } else {
            veh_model = kModelPatrolSuv; unit_tag = "VCPD Tactical SUV"; want_crew = 3;
        }
    } else if (lvl == 3) {
        if ((g_total_drivein_units % 2) == 0) {
            veh_model = kModelRiotVan; unit_tag = "SWAT Riot Van"; use_swat = true; want_crew = 3;
        } else {
            veh_model = kModelPatrolSuv; unit_tag = "VCPD Tactical SUV"; use_swat = false; want_crew = 3;
        }
    } else if (lvl == 4) {
        if ((g_total_drivein_units % 2) == 0) {
            veh_model = kModelRiotVan; unit_tag = "SWAT Riot Van"; use_swat = true; want_crew = 4;
        } else {
            veh_model = kModelPatrolSuv; unit_tag = "VCPD Tactical SUV"; use_swat = false; want_crew = 3;
        }
    } else {
        if ((g_total_drivein_units % 2) == 0) {
            veh_model = kModelApc; unit_tag = "Hauners APC"; use_swat = true; want_crew = 2;
        } else {
            veh_model = kModelRiotVan; unit_tag = "SWAT Riot Van"; use_swat = true; want_crew = 4;
        }
    }
    want_crew = std::min(want_crew, room);

    {
        NativeCall aud;
        aud.push_handle(g_zombies[lead_idx].handle);
        aud.push_vec3(lead_pos);
        aud.push_u32(joaat32("CRIME_ASSAULT_PED"));
        aud.push_i32(0);
        (void)aud.invoke(nat::AUDIO_QUEUE_LAW_REPORT_INCIDENT_COORD);
    }

    Vec3 street_dest = lead_pos;
    Vec3 dest_node{};
    float dest_hdg = 0.0f;
    if (path_closest_vehicle_node_rad(lead_pos, &dest_node, &dest_hdg) &&
        dist_sq(dest_node, lead_pos) <= (45.0f * 45.0f)) {
        street_dest = dest_node;
    }

    g_veh_spawn.model       = veh_model;
    g_veh_spawn.pos         = road_pos;
    g_veh_spawn.heading     = road_hdg;
    g_veh_spawn.timer       = 0.0f;
    g_veh_spawn.is_dispatch = true;
    g_veh_spawn.drive_dest  = street_dest;
    g_veh_spawn.want_cops   = want_crew;
    g_veh_spawn.use_swat    = use_swat;
    g_veh_spawn.stage       = VehStage::Streaming;

    NativeCall req; req.push_u64(veh_model);
    (void)req.invoke(nat::REQUEST_MODEL);
    ++g_total_drivein_units;

    log_fmt(VISE_LOG_INFO,
            "[VCPD-PATROL] Tier %d approaching %s #%d from %.1fm off-screen (%d %s)!",
            lvl, unit_tag, g_total_drivein_units, std::sqrt(dist_sq(road_pos, ppos)),
            want_crew, use_swat ? "Armored SWAT" : "VCPD");
}

// --- Optional [F8] Native GTA VI 2* Patrol via CPedECS_C4A (OFF by default) + Undead-Cop No-Arrest Guard ---

struct SavedPlayerC4A {
    uintptr_t c4a        = 0u;
    uint32_t  orig_flags = 0u;
    uint8_t   orig_misc  = 0u;
    bool      valid      = false;
};

struct AlphaC4AState {
    bool      want_active    = false;
    bool      attached       = false;
    int       dead_inc_ticks = 0;
    ScrGuid   guid{};
    uint32_t  ecs_handle     = 0u;
    uintptr_t c4a_ptr        = 0u;
    int32_t   inc_id         = -1;
    uint32_t  inc_handle     = 0x1FFFFu;
    float     log_timer      = 0.0f;
    float     retry_at       = 0.0f;
};

AlphaC4AState                g_alpha_c4a{};
SavedPlayerC4A               g_player_c4a_backup[4]{};
std::unordered_set<uint32_t> g_bad_alpha_ecs;

constexpr uint32_t kC4AAlphaClearMask  = 0x0FD41850u;
constexpr uint32_t kC4APlayerLawShield = 0x0FD40830u;
constexpr uint32_t kC4ACannotArrestBit = 0x00000020u;

struct LiveIncidentDiag {
    uintptr_t raw_ptr     = 0u;
    uintptr_t active_ptr  = 0u;
    int32_t   inc_id      = -1;
    int32_t   wanted_lvl  = 0;
    int32_t   b_disp_cops = -1;
};

struct C4AStateSnap {
    uint32_t wanted_lvl = 0u;
    uint32_t inc0       = 0x1FFFFu;
};

bool seh_c4a_query_pool_and_mgr(uintptr_t base, void** out_mgr, uint32_t* out_used,
                                uint32_t* out_cap, bool* out_has_free) noexcept {
    if (out_mgr)      *out_mgr = nullptr;
    if (out_used)     *out_used = 0u;
    if (out_cap)      *out_cap = 0u;
    if (out_has_free) *out_has_free = false;
    if (base == 0u) return false;
    __try {
        void* mgr = reinterpret_cast<void*>(base + kRvaC4AMgrSingleton);
        const uintptr_t vt = *reinterpret_cast<const uintptr_t*>(mgr);
        if (vt != base + kRvaC4AMgrVtable) return false;
        if (*reinterpret_cast<const uintptr_t*>(vt + 0x08u) != base + kRvaC4AAddComponent) return false;
        if (*reinterpret_cast<const uintptr_t*>(vt + 0x10u) != base + kRvaC4ARemoveComponent) return false;

        const uintptr_t pool = *reinterpret_cast<const uintptr_t*>(base + kRvaC4APool);
        if (pool <= 0x10000u) return false;
        const uint32_t cap  = *reinterpret_cast<const uint32_t*>(pool + 0x0Cu);
        const uint32_t used = *reinterpret_cast<const uint32_t*>(pool + 0x10u);
        const uint32_t fl   = *reinterpret_cast<const uint32_t*>(pool + 0x20u);

        if (out_mgr)      *out_mgr = mgr;
        if (out_used)     *out_used = used;
        if (out_cap)      *out_cap = cap;
        if (out_has_free) *out_has_free = (cap > 0u && used < cap && fl != 0x1FFFEu);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

uintptr_t seh_c4a_get(uintptr_t base, uint32_t ecs_h) noexcept {
    if (base == 0u || ecs_h == 0u) return 0u;
    __try {
        using FnGet = uintptr_t(__fastcall*)(uint32_t);
        return reinterpret_cast<FnGet>(base + kRvaC4AGet)(ecs_h);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0u;
    }
}

uintptr_t seh_c4a_attach(uintptr_t base, void* mgr, uintptr_t cped, uint32_t ecs_h) noexcept {
    __try {
        using FnAdd = uintptr_t(__fastcall*)(void*, void*, uint32_t, void*);
        return reinterpret_cast<FnAdd>(base + kRvaC4AAddComponent)(
            mgr, reinterpret_cast<void*>(cped), ecs_h, nullptr);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0u;
    }
}

bool seh_c4a_detach(uintptr_t base, void* mgr, uint32_t ecs_h, uintptr_t comp) noexcept {
    __try {
        using FnRem = void(__fastcall*)(void*, uint32_t, void*);
        reinterpret_cast<FnRem>(base + kRvaC4ARemoveComponent)(
            mgr, ecs_h, reinterpret_cast<void*>(comp));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void seh_c4a_guard_player_no_arrest(uintptr_t base, uintptr_t alpha_c4a, bool block_arrest) noexcept {
    if (base == 0u) return;
    __try {
        const uintptr_t pool = *reinterpret_cast<const uintptr_t*>(base + kRvaC4APool);
        if (pool <= 0x10000u) return;
        const uintptr_t storage = *reinterpret_cast<const uintptr_t*>(pool + 0x00u);
        const uint32_t  stride  = *reinterpret_cast<const uint32_t*>(pool + 0x08u);
        const uint32_t  cap     = *reinterpret_cast<const uint32_t*>(pool + 0x0Cu);
        const uint32_t* fl      = *reinterpret_cast<const uint32_t* const*>(pool + 0x28u);
        const uint32_t  mask    = *reinterpret_cast<const uint32_t*>(pool + 0x30u);
        if (storage <= 0x10000u || !fl || stride < 0xCC80u || cap == 0u || cap > 64u) return;

        for (uint32_t i = 0u; i < cap; ++i) {
            if (((~fl[i]) & mask) != 0u) continue;
            const uintptr_t c4a = storage + static_cast<size_t>(i) * stride;
            if (c4a == alpha_c4a) continue;
            uint32_t* pf = reinterpret_cast<uint32_t*>(c4a + 0x10u);
            if (block_arrest) *pf |= kC4ACannotArrestBit;
            else              *pf &= ~kC4ACannotArrestBit;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

uint32_t seh_c4a_shield_players(uintptr_t base, uintptr_t alpha_c4a, uint32_t alpha_ecs, bool enable) noexcept {
    if (base == 0u) return 0u;
    __try {
        if (!enable) {
            uint32_t restored = 0u;
            for (int i = 0; i < 4; ++i) {
                if (g_player_c4a_backup[i].valid && g_player_c4a_backup[i].c4a > 0x10000u) {
                    *reinterpret_cast<uint32_t*>(g_player_c4a_backup[i].c4a + 0x10u)  = g_player_c4a_backup[i].orig_flags;
                    *reinterpret_cast<uint8_t*>(g_player_c4a_backup[i].c4a + 0xCC64u) = g_player_c4a_backup[i].orig_misc;
                    ++restored;
                }
                g_player_c4a_backup[i] = SavedPlayerC4A{};
            }
            return restored;
        }

        const uintptr_t pool = *reinterpret_cast<const uintptr_t*>(base + kRvaC4APool);
        if (pool <= 0x10000u) return 0u;
        const uintptr_t storage = *reinterpret_cast<const uintptr_t*>(pool + 0x00u);
        const uint32_t  stride  = *reinterpret_cast<const uint32_t*>(pool + 0x08u);
        const uint32_t  cap     = *reinterpret_cast<const uint32_t*>(pool + 0x0Cu);
        const uint32_t* fl      = *reinterpret_cast<const uint32_t* const*>(pool + 0x28u);
        const uint32_t  mask    = *reinterpret_cast<const uint32_t*>(pool + 0x30u);
        if (storage <= 0x10000u || !fl || stride < 0xCC80u || cap == 0u || cap > 64u) return 0u;

        uint32_t shielded = 0u;
        for (uint32_t i = 0u; i < cap; ++i) {
            if (((~fl[i]) & mask) != 0u) continue;
            const uintptr_t c4a = storage + static_cast<size_t>(i) * stride;
            if (c4a == alpha_c4a) continue;
            const uintptr_t owner = (*reinterpret_cast<const uintptr_t*>(c4a + 0x08u)) & ~0xFull;
            if (owner <= 0x10000u) continue;
            if (alpha_ecs != 0u && *reinterpret_cast<const uint32_t*>(owner + 0x9Cu) == alpha_ecs) continue;

            bool found = false;
            for (int b = 0; b < 4; ++b) {
                if (g_player_c4a_backup[b].valid && g_player_c4a_backup[b].c4a == c4a) { found = true; break; }
            }
            if (!found) {
                for (int b = 0; b < 4; ++b) {
                    if (!g_player_c4a_backup[b].valid) {
                        g_player_c4a_backup[b].c4a        = c4a;
                        g_player_c4a_backup[b].orig_flags = *reinterpret_cast<const uint32_t*>(c4a + 0x10u);
                        g_player_c4a_backup[b].orig_misc  = *reinterpret_cast<const uint8_t*>(c4a + 0xCC64u);
                        g_player_c4a_backup[b].valid      = true;
                        break;
                    }
                }
            }

            uint32_t* pf = reinterpret_cast<uint32_t*>(c4a + 0x10u);
            uint8_t*  pm = reinterpret_cast<uint8_t*>(c4a + 0xCC64u);
            *pf = (*pf & ~0x00000040u) | kC4APlayerLawShield;
            *pm |= 0x04u;
            ++shielded;
        }
        return shielded;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0u;
    }
}

bool seh_c4a_force_and_read(uintptr_t base, uintptr_t c4a, C4AStateSnap* out) noexcept {
    if (out) *out = C4AStateSnap{};
    if (base == 0u || c4a <= 0x10000u) return false;
    __try {
        uint32_t* pf = reinterpret_cast<uint32_t*>(c4a + 0x10u);
        uint8_t*  pm = reinterpret_cast<uint8_t*>(c4a + 0xCC64u);
        *pf = (*pf & ~kC4AAlphaClearMask) | kC4ACannotArrestBit;
        *pm = static_cast<uint8_t>((*pm & ~0x0Cu) | 0x02u);
        if (out) {
            out->wanted_lvl = *reinterpret_cast<const uint32_t*>(c4a + 0x5F2Cu);
            out->inc0       = *reinterpret_cast<const uint32_t*>(c4a + 0x56F0u);
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_resolve_and_poke_incident(uintptr_t base, uint32_t inc_handle, int32_t inc_id,
                                   LiveIncidentDiag* out_diag) noexcept {
    if (out_diag) *out_diag = LiveIncidentDiag{};
    if (base == 0u) return false;
    __try {
        using FnResolve = uintptr_t(__fastcall*)(uint32_t, bool);
        using FnFindId  = uintptr_t(__fastcall*)(int32_t);
        using FnSetDisp = void(__fastcall*)(uintptr_t, bool);

        auto fn_resolve = reinterpret_cast<FnResolve>(base + kRvaResolveIncidentHandle);
        auto fn_find    = reinterpret_cast<FnFindId>(base + kRvaFindIncidentById);
        auto fn_setdisp = reinterpret_cast<FnSetDisp>(base + kRvaSetDispatchCops);

        uintptr_t act_ptr = (inc_handle != 0x1FFFFu) ? fn_resolve(inc_handle, false) : 0u;
        uintptr_t raw_ptr = (inc_handle != 0x1FFFFu) ? fn_resolve(inc_handle, true)  : 0u;
        if (raw_ptr <= 0x10000u && inc_id >= 0) raw_ptr = fn_find(inc_id);
        if (raw_ptr <= 0x10000u) return false;

        uint8_t* pdisp = reinterpret_cast<uint8_t*>(raw_ptr + 0x2C20u);
        *pdisp &= ~0x02u;
        uint64_t* pwf = reinterpret_cast<uint64_t*>(raw_ptr + 0xB240u);
        *pwf &= ~((1ULL << 33) | (1ULL << 45));
        *pwf |= (1ULL << 43);
        fn_setdisp(raw_ptr, true);
        if (inc_handle != 0x1FFFFu) act_ptr = fn_resolve(inc_handle, false);

        if (out_diag) {
            out_diag->raw_ptr    = raw_ptr;
            out_diag->active_ptr = act_ptr;
            out_diag->inc_id     = *reinterpret_cast<const int32_t*>(raw_ptr + 0x2C2Cu);
            out_diag->wanted_lvl = *reinterpret_cast<const int32_t*>(raw_ptr + 0xB224u);
            const uintptr_t sub  = *reinterpret_cast<const uintptr_t*>(raw_ptr + 0x2AA0u);
            if (sub > 0x10000u) {
                out_diag->b_disp_cops = static_cast<int32_t>(*reinterpret_cast<const uint8_t*>(sub + 0x4017u));
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void detach_alpha_c4a(const char* reason, bool keep_mode_on, float cooldown_sec) noexcept {
    if (g_alpha_c4a.attached) {
        if (does_entity_exist(g_alpha_c4a.guid)) {
            { NativeCall w; w.push_handle(g_alpha_c4a.guid); w.push_i32(0); (void)w.invoke(nat::SET_PLAYER_WANTED_LEVEL); }
            void* mgr = nullptr;
            uint32_t used = 0u, cap = 0u;
            bool has_free = false;
            const uintptr_t cur_c4a = seh_c4a_get(g_game_base, g_alpha_c4a.ecs_handle);
            if (cur_c4a != 0u && seh_c4a_query_pool_and_mgr(g_game_base, &mgr, &used, &cap, &has_free)) {
                (void)seh_c4a_detach(g_game_base, mgr, g_alpha_c4a.ecs_handle, cur_c4a);
            }
        }
        log_fmt(VISE_LOG_INFO, "[F8-C4A] Detached (%s)", reason);
    }

    g_alpha_c4a.attached       = false;
    g_alpha_c4a.dead_inc_ticks = 0;
    g_alpha_c4a.guid           = ScrGuid{};
    g_alpha_c4a.ecs_handle     = 0u;
    g_alpha_c4a.c4a_ptr        = 0u;
    g_alpha_c4a.inc_id         = -1;
    g_alpha_c4a.inc_handle     = 0x1FFFFu;

    if (!keep_mode_on) {
        g_alpha_c4a.want_active = false;
        (void)seh_c4a_shield_players(g_game_base, 0u, 0u, false);
    } else {
        g_alpha_c4a.retry_at = g_session_time + cooldown_sec;
    }
}

void try_attach_optional_alpha_c4a(ScrGuid player_ped, Vec3 ppos) noexcept {
    void* mgr = nullptr;
    uint32_t used = 0u, cap = 0u;
    bool has_free = false;
    if (!seh_c4a_query_pool_and_mgr(g_game_base, &mgr, &used, &cap, &has_free) || !has_free) {
        g_alpha_c4a.retry_at = g_session_time + 4.0f;
        return;
    }

    ScrGuid   target_guid{};
    uintptr_t target_cped = 0u;
    uint32_t  target_ecs  = 0u;
    float     best_d2     = 1e18f;
    for (const auto& z : g_zombies) {
        if (!does_entity_exist(z.handle) || is_ped_dead(z.handle)) continue;
        uint32_t ecs_id = 0u;
        const uintptr_t cped = seh_find_cped_by_guid(g_game_base, z.handle, &ecs_id);
        if (cped <= 0x10000u || (ecs_id & 0x3E0000u) != 0x60000u) continue;
        if (g_bad_alpha_ecs.find(ecs_id) != g_bad_alpha_ecs.end()) continue;
        if (seh_c4a_get(g_game_base, ecs_id) != 0u) continue;
        const float d2 = dist_sq(get_entity_coords(z.handle), ppos);
        if (d2 < best_d2) { best_d2 = d2; target_guid = z.handle; target_cped = cped; target_ecs = ecs_id; }
    }
    if (!target_guid.valid()) { g_alpha_c4a.retry_at = g_session_time + 2.0f; return; }

    const uintptr_t c4a = seh_c4a_attach(g_game_base, mgr, target_cped, target_ecs);
    if (c4a == 0u) { g_alpha_c4a.retry_at = g_session_time + 3.0f; return; }

    ensure_factions(player_ped);
    (void)seh_c4a_shield_players(g_game_base, c4a, target_ecs, true);

    C4AStateSnap snap{};
    (void)seh_c4a_force_and_read(g_game_base, c4a, &snap);

    const Vec3 zpos = get_entity_coords(target_guid);
    { NativeCall w; w.push_handle(target_guid); w.push_i32(2); (void)w.invoke(nat::SET_PLAYER_WANTED_LEVEL); }
    int32_t cr_inc = -1;
    {
        NativeCall cr;
        cr.push_handle(target_guid); cr.push_vec3(zpos);
        cr.push_i32(0); cr.push_i32(0); cr.push_u32(0u); cr.push_i32(0); cr.push_bool(true);
        if (cr.invoke(nat::LAW_CREATE_DISPATCH_FOR_COORDS)) cr_inc = cr.ret_i32();
    }
    { NativeCall sp; sp.push_handle(target_guid); sp.push_i32(0); (void)sp.invoke(nat::REPORT_POLICE_SPOTTED_PLAYER); }

    const int32_t get_inc = law_get_wanted_incident_for_ped(target_guid);
    const int32_t best_id = (get_inc >= 0) ? get_inc : cr_inc;
    (void)seh_c4a_force_and_read(g_game_base, c4a, &snap);

    g_alpha_c4a.attached       = true;
    g_alpha_c4a.dead_inc_ticks = 0;
    g_alpha_c4a.guid           = target_guid;
    g_alpha_c4a.ecs_handle     = target_ecs;
    g_alpha_c4a.c4a_ptr        = c4a;
    g_alpha_c4a.inc_id         = best_id;
    g_alpha_c4a.inc_handle     = snap.inc0;
    g_alpha_c4a.log_timer      = g_session_time + 3.0f;

    if (cr_inc < 0 && get_inc < 0 && snap.wanted_lvl == 0u) {
        if (g_bad_alpha_ecs.size() > 256u) g_bad_alpha_ecs.clear();
        g_bad_alpha_ecs.insert(target_ecs);
        detach_alpha_c4a("Ped rejected incident", true, 0.5f);
        return;
    }

    LiveIncidentDiag diag{};
    (void)seh_resolve_and_poke_incident(g_game_base, snap.inc0, best_id, &diag);
    log_fmt(VISE_LOG_INFO, "[F8-C4A] Native 2* Patrol ARMED on Alpha (dist=%.1fm inc=%d sub=%d)",
            std::sqrt(best_d2), best_id, diag.b_disp_cops);
}

void set_optional_native_c4a(ScrGuid player_ped, Vec3 ppos, bool enable) noexcept {
    if (!enable) {
        detach_alpha_c4a("Toggled OFF", false, 0.0f);
        show_hud_hint_fmt("NATIVE 2* PATROLS (F8)", 3.5f, "Optional Native C4A Patrols: OFF");
    } else {
        g_alpha_c4a.want_active = true;
        g_alpha_c4a.retry_at    = 0.0f;
        show_hud_hint_fmt("NATIVE 2* PATROLS (F8)", 4.0f, "Optional Native C4A 2* Patrols: ON (Player Shield Active)");
        if (!g_zombies.empty()) try_attach_optional_alpha_c4a(player_ped, ppos);
    }
    sync_menu_ui_values();
}

void tick_optional_native_c4a(ScrGuid player_ped, Vec3 ppos) noexcept {
    if (g_game_base == 0u || !player_ped.valid()) return;

    if (!g_alpha_c4a.want_active) {
        static bool prev_undead_cop_guard = false;
        bool has_undead_cop = false;
        for (const auto& z : g_zombies) {
            if (z.from_cop) { has_undead_cop = true; break; }
        }
        if (has_undead_cop || prev_undead_cop_guard) {
            seh_c4a_guard_player_no_arrest(g_game_base, 0u, has_undead_cop);
            prev_undead_cop_guard = has_undead_cop;
        }
        return;
    }

    if (!g_alpha_c4a.attached) {
        if (!g_zombies.empty() && g_session_time >= g_alpha_c4a.retry_at) {
            try_attach_optional_alpha_c4a(player_ped, ppos);
        }
        return;
    }

    if (!does_entity_exist(g_alpha_c4a.guid) || is_ped_dead(g_alpha_c4a.guid)) {
        detach_alpha_c4a("Alpha killed — 26s cooldown", true, 26.0f);
        return;
    }

    if (dist_sq(get_entity_coords(g_alpha_c4a.guid), ppos) > (85.0f * 85.0f)) {
        detach_alpha_c4a("Relocating Alpha", true, 2.0f);
        return;
    }

    if (g_session_time >= g_alpha_c4a.log_timer) {
        g_alpha_c4a.log_timer = g_session_time + 3.0f;
        (void)seh_c4a_shield_players(g_game_base, g_alpha_c4a.c4a_ptr, g_alpha_c4a.ecs_handle, true);
        const uintptr_t c4a = seh_c4a_get(g_game_base, g_alpha_c4a.ecs_handle);
        C4AStateSnap snap{};
        (void)seh_c4a_force_and_read(g_game_base, c4a, &snap);
        if (snap.inc0 != 0x1FFFFu) g_alpha_c4a.inc_handle = snap.inc0;
        if (snap.wanted_lvl == 0u || snap.inc0 == 0x1FFFFu) {
            detach_alpha_c4a("Incident expired — 26s cooldown", true, 26.0f);
            return;
        }
        const int32_t get_inc = law_get_wanted_incident_for_ped(g_alpha_c4a.guid);
        const int32_t best_id = (get_inc >= 0) ? get_inc : g_alpha_c4a.inc_id;
        LiveIncidentDiag diag{};
        const bool ok = seh_resolve_and_poke_incident(g_game_base, g_alpha_c4a.inc_handle, best_id, &diag);
        if (!ok || (diag.wanted_lvl == 0 && diag.b_disp_cops < 0)) {
            if (++g_alpha_c4a.dead_inc_ticks >= 2) detach_alpha_c4a("Stale w=0/0 reset", true, 5.0f);
        } else {
            g_alpha_c4a.dead_inc_ticks = 0;
        }
    }
}

void trigger_witness_911_call(ScrGuid player_ped, Vec3 ppos, ScrGuid witness, Vec3 fallback_zpos) noexcept {
    if (g_911_global_cooldown > 0.0f) return;
    g_911_global_cooldown = kGlobal911CooldownSec;

    Vec3 report_pos = fallback_zpos;
    float best_player_d2 = 55.0f * 55.0f;
    for (const auto& z : g_zombies) {
        if (!does_entity_exist(z.handle) || is_ped_dead(z.handle)) continue;
        const Vec3 zp = get_entity_coords(z.handle);
        const float d2 = dist_sq(zp, ppos);
        if (d2 < best_player_d2) { best_player_d2 = d2; report_pos = zp; }
    }

    ensure_law_witness_dispatch();
    {
        const bool film_camera = ((g_total_911_calls % 4) == 3);
        const uint32_t scen_hash = film_camera ? kScenStandCellphoneCamera : kScenStandCellphone;
        clear_ped_tasks_soft(witness);
        NativeCall sc;
        sc.push_handle(witness);
        sc.push_u32(scen_hash);
        sc.push_i32(8000);
        sc.push_bool(true);
        sc.push_u32(0u);
        sc.push_f32(0.0f);
        sc.push_bool(false);
        (void)sc.invoke(nat::TASK_START_SCENARIO_IN_PLACE_HASH);
    }
    {
        NativeCall rep;
        rep.push_handle(witness);
        rep.push_vec3(report_pos);
        rep.push_u32(joaat32("CRIME_ASSAULT_PED"));
        rep.push_i32(0);
        (void)rep.invoke(nat::AUDIO_QUEUE_LAW_REPORT_WITNESS);
    }
    {
        NativeCall shk;
        shk.push_i32(101);
        shk.push_vec3(report_pos);
        shk.push_f32(30.0f);
        (void)shk.invoke(nat::EVENT_ADD_SHOCKING_EVENT_AT_POS);
    }

    ++g_total_911_calls;
    if (g_response_level > 0) {
        dispatch_vcpd_for_response_level(player_ped, ppos, report_pos, false);
    }
}

void tick_civilian_fear_scanner(ScrGuid player_ped, Vec3 ppos) {
    if (g_game_base == 0 || g_zombies.empty()) return;

    std::array<Vec3, 48>    z_pos{};
    std::array<ScrGuid, 48> z_guid{};
    size_t z_n = 0;
    for (const auto& z : g_zombies) {
        if (z_n >= z_pos.size()) break;
        if (!does_entity_exist(z.handle) || is_ped_dead(z.handle)) continue;
        z_pos[z_n]  = get_entity_coords(z.handle);
        z_guid[z_n] = z.handle;
        ++z_n;
    }
    if (z_n == 0) return;

    const ScrGuid player_veh = get_vehicle_ped_is_using(player_ped);
    const bool mass_panic    = (g_fear_mode == FearMode::MassPanic100);
    const bool natural_only  = (g_fear_mode == FearMode::Natural911Only);
    const float fear_radius  = mass_panic ? 60.0f : 48.0f;
    const float fear_r2      = fear_radius * fear_radius;
    const int   scan_steps   = mass_panic ? 56 : 40;

    for (int step = 0; step < scan_steps; ++step) {
        uintptr_t cped = 0;
        uint32_t ecs = 0;
        if (!seh_read_ped_slot(g_game_base, &g_flee_scan_cursor, &cped, &ecs)) continue;
        if (ecs == 0) continue;

        auto it = g_flee_next_check.find(ecs);
        if (it != g_flee_next_check.end() && g_session_time < it->second) continue;

        ScrGuid civ{};
        if (!seh_entity_to_guid(g_game_base, cped, &civ)) continue;
        if (civ.equals(player_ped) || is_already_zombie(civ) || is_dispatched_cop(civ) || is_turning_driver(civ)) {
            g_flee_next_check[ecs] = g_session_time + 30.0f;
            continue;
        }
        if (!does_entity_exist(civ) || is_ped_dead(civ)) continue;
        if (is_mission_entity(civ) || !is_ped_human(civ)) {
            g_flee_next_check[ecs] = g_session_time + 30.0f;
            continue;
        }

        const uint32_t rel_grp = get_ped_rel_group(civ);
        if (rel_grp == g_zombie_rel_group || is_known_law_rel_group(rel_grp)) {
            g_flee_next_check[ecs] = g_session_time + 30.0f;
            continue;
        }

        const Vec3 cpos = get_entity_coords(civ);
        size_t nearest_z = z_n;
        float best_d2 = fear_r2;
        for (size_t zi = 0; zi < z_n; ++zi) {
            const float d2 = dist_sq(cpos, z_pos[zi]);
            if (d2 < best_d2) { best_d2 = d2; nearest_z = zi; }
        }
        if (nearest_z == z_n) continue;

        const ScrGuid veh = get_vehicle_ped_is_using(civ);
        if (veh.valid()) {
            g_flee_next_check[ecs] = g_session_time + 22.0f;
            if (!natural_only && !veh.equals(player_veh) && !is_mission_entity(veh) &&
                best_d2 <= (38.0f * 38.0f)) {
                const Vec3 fwd = get_entity_forward(veh);
                Vec3 escape_pos{cpos.x + fwd.x * 180.0f, cpos.y + fwd.y * 180.0f, cpos.z, 0.0f};
                NativeCall drv;
                drv.push_handle(civ);
                drv.push_handle(veh);
                drv.push_vec3(escape_pos);
                drv.push_f32(36.0f);
                drv.push_i32(0);
                drv.push_u64(0ULL);
                drv.push_i32(786492);
                drv.push_f32(12.0f);
                drv.push_f32(5.0f);
                if (drv.invoke(nat::TASK_VEHICLE_DRIVE_TO_COORD)) ++g_total_driver_panics;
            }
            continue;
        }

        if (is_ped_ragdoll(civ)) {
            g_flee_next_check[ecs] = g_session_time + 2.0f;
            continue;
        }

        if (is_ped_armed_firearm(civ)) {
            ++g_total_brave_kept;
            g_flee_next_check[ecs] = g_session_time + 30.0f;
            continue;
        }

        { NativeCall a; a.push_handle(civ); a.push_i32(kCombatAttrAlwaysFight); a.push_bool(false); (void)a.invoke(nat::SET_PED_COMBAT_ATTRIBUTES); }
        { NativeCall a; a.push_handle(civ); a.push_i32(kCombatAttrDisableFlee); a.push_bool(false); (void)a.invoke(nat::SET_PED_COMBAT_ATTRIBUTES); }
        { NativeCall a; a.push_handle(civ); a.push_i32(kCombatAttrAlwaysFlee);  a.push_bool(true);  (void)a.invoke(nat::SET_PED_COMBAT_ATTRIBUTES); }

        const bool is_witness_slot = (natural_only || ((ecs % 100u) < 25u));
        if (is_witness_slot && best_d2 >= (14.0f * 14.0f) && g_911_global_cooldown <= 0.0f) {
            trigger_witness_911_call(player_ped, ppos, civ, z_pos[nearest_z]);
            ++g_total_brave_kept;
            g_flee_next_check[ecs] = g_session_time + 15.0f;
            log_fmt(VISE_LOG_INFO, "[911-CALL] Witness #%d on stand_cellphone (dist=%.1fm)",
                    g_total_911_calls, std::sqrt(best_d2));
            continue;
        }

        if (natural_only) {
            g_flee_next_check[ecs] = g_session_time + 5.0f;
            continue;
        }

        g_flee_next_check[ecs] = g_session_time + 8.0f;
        if (is_ped_fleeing(civ)) continue;

        clear_ped_tasks_soft(civ);
        NativeCall fl;
        fl.push_handle(civ);
        fl.push_handle(z_guid[nearest_z]);
        fl.push_i32(3);
        fl.push_u64(15000ULL);
        if (fl.invoke(nat::TASK_FLEE_PED)) ++g_total_flee_orders;
    }

    if (g_flee_next_check.size() > 1024u) g_flee_next_check.clear();
}

// ============================================================================
// 9. Street Converter (F1), VISE::_CREATE_VEHICLE Spawner, Menu ABI 1.2 & Diag
// ============================================================================

struct PedCandidate {
    float    d2;
    ScrGuid  guid;
    uint32_t ecs;
    Vec3     pos;
};

int convert_street_peds_2x_radius(ScrGuid player_ped, Vec3 ppos, int max_to_convert) {
    if (g_game_base == 0) return 0;

    const auto& preset = active_horde_preset();
    std::array<uintptr_t, 512> cpeds{};
    std::array<uint32_t, 512>  ecs_ids{};
    const uint32_t live_n = seh_collect_live_peds(g_game_base, cpeds.data(), ecs_ids.data(), 512u);

    std::vector<PedCandidate> all_on_foot, outer_ring, inner_ring;
    all_on_foot.reserve(64);
    outer_ring.reserve(48);
    inner_ring.reserve(16);

    for (uint32_t i = 0; i < live_n; ++i) {
        ScrGuid ped{};
        if (!seh_entity_to_guid(g_game_base, cpeds[i], &ped)) continue;
        if (ped.equals(player_ped) || is_already_zombie(ped) || is_dispatched_cop(ped)) continue;
        if (!does_entity_exist(ped) || is_ped_dead(ped)) continue;
        if (is_ped_in_any_vehicle(ped) || !is_ped_human(ped) || is_ped_ragdoll(ped)) continue;
        if (is_mission_entity(ped)) { ++g_skipped_mission; continue; }
        if (get_entity_health(ped) < 50) continue;

        const Vec3 pos = get_entity_coords(ped);
        const float d2 = dist_sq(pos, ppos);
        if (d2 < (3.0f * 3.0f) || d2 > (55.0f * 55.0f)) continue;

        const PedCandidate cand{d2, ped, ecs_ids[i], pos};
        all_on_foot.push_back(cand);
        if (d2 >= (15.0f * 15.0f)) outer_ring.push_back(cand);
        else                       inner_ring.push_back(cand);
    }

    auto by_dist = [](const PedCandidate& a, const PedCandidate& b) { return a.d2 < b.d2; };
    std::sort(outer_ring.begin(), outer_ring.end(), by_dist);
    std::sort(inner_ring.begin(), inner_ring.end(), by_dist);

    std::vector<PedCandidate> chosen_list;
    chosen_list.insert(chosen_list.end(), outer_ring.begin(), outer_ring.end());
    chosen_list.insert(chosen_list.end(), inner_ring.begin(), inner_ring.end());

    int converted = 0;
    for (const auto& c : chosen_list) {
        if (converted >= max_to_convert || g_zombies.size() >= preset.max_active) break;

        ScrGuid victim{};
        float best_v2 = 35.0f * 35.0f;
        for (const auto& other : all_on_foot) {
            if (other.guid.equals(c.guid) || is_already_zombie(other.guid)) continue;
            const float vd2 = dist_sq(other.pos, c.pos);
            if (vd2 < best_v2) { best_v2 = vd2; victim = other.guid; }
        }
        if (!victim.valid()) victim = player_ped;

        const bool apply_gore = (c.d2 <= (kGoreApplyRadius * kGoreApplyRadius));
        const float sprint_rate = 1.24f + next_rng_01() * 0.10f;
        configure_zombie(c.guid, victim, false, sprint_rate, apply_gore);
        mark_ever_zombie(c.guid, c.ecs);

        g_zombies.push_back(TrackedZombie{
            c.guid, c.ecs, victim,
            ZombieOrigin::Conv, false, false, false, true,
            apply_gore, apply_gore ? 2 : 0, apply_gore ? 1.2f : 0.0f,
            sprint_rate, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 2.0f + next_rng_01() * 4.0f, false});
        g_flee_next_check[c.ecs] = g_session_time + 9999.0f;
        ++converted;
        ++g_total_converted;

        log_fmt(VISE_LOG_INFO,
                "[HOOK PASS] Converted [CONV] Human Infected #%d (dist=%.1fm, hp=%d) rel=%d target=%s",
                g_total_converted, std::sqrt(c.d2), get_entity_health(c.guid),
                get_rel_between_peds(c.guid, player_ped),
                victim.equals(player_ped) ? "PLAYER" : "CIVILIAN");
    }

    if (converted == 0) {
        log_fmt(VISE_LOG_WARN, "[F1] 0 killable full-LOD on-foot civilians within 55m (livePool=%u, skippedMission=%d)",
                live_n, g_skipped_mission);
    }
    return converted;
}

void request_riot_van(ScrGuid player_ped, Vec3 ppos) {
    if (g_veh_spawn.stage != VehStage::Idle || g_game_base == 0) return;
    if (g_smooth_speed >= 4.0f) {
        log_fmt(VISE_LOG_INFO, "[SAFE-SPAWN] Blocked personal Riot Van spawn while moving (%.1fm/s)", g_smooth_speed);
        show_hud_hint_fmt("RIOT VAN", 3.0f, "Slow down or stop to spawn your personal Riot Van safely.");
        return;
    }
    if (!has_veh_pool_headroom()) {
        show_hud_hint_fmt("RIOT VAN", 3.0f, "Vehicle pool busy; try again on a quieter street.");
        return;
    }
    const Vec3 fwd = get_entity_forward(player_ped);
    Vec3 target{ppos.x + fwd.x * 8.0f, ppos.y + fwd.y * 8.0f, ppos.z, 0.0f};
    target = snap_to_ground(target, ppos.z);

    g_veh_spawn.model       = kModelRiotVan;
    g_veh_spawn.pos         = target;
    g_veh_spawn.heading     = get_entity_heading_rad(player_ped);
    g_veh_spawn.timer       = 0.0f;
    g_veh_spawn.is_dispatch = false;
    g_veh_spawn.want_cops   = 0;
    g_veh_spawn.use_swat    = false;
    g_veh_spawn.stage       = VehStage::Streaming;

    NativeCall req; req.push_u64(kModelRiotVan);
    (void)req.invoke(nat::REQUEST_MODEL);
    log_fmt(VISE_LOG_INFO, "[[] Streaming personal Police Riot Van 8m ahead...");
    show_hud_hint_fmt("RIOT VAN", 3.0f, "Spawning Police Riot Van ahead...");
}

bool submit_vehicle_spawn_vise_or_seh(uint64_t model, Vec3 pos, float heading) noexcept {
    if (g_hash_vise_create_vehicle != 0u) {
        NativeCall vc;
        vc.push_u64(model);
        vc.push_vec3(pos);
        vc.push_f32(heading);
        if (vc.invoke(g_hash_vise_create_vehicle) && vc.ret_i32() >= 0) {
            return true;
        }
    }
    VehicleCreateRequest req{};
    req.model            = model;
    req.position         = pos;
    req.heading          = heading;
    req.flags[0x02]      = 1;
    req.flags[0x0D]      = 1;
    req.placement_radius = 3.0f;
    req.mod_capacity     = 9;
    req.mods             = req.inline_mods;
    return seh_submit_vehicle_create(g_game_base, &req);
}

void tick_veh_spawner(Vec3 ppos, float dt) {
    if (g_veh_spawn.stage == VehStage::Idle) return;
    g_veh_spawn.timer += dt;

    if (g_veh_spawn.stage == VehStage::Streaming) {
        NativeCall loaded; loaded.push_u64(g_veh_spawn.model);
        if (loaded.invoke(nat::HAS_MODEL_LOADED) && loaded.ret_bool()) {
            if (g_veh_spawn.is_dispatch) {
                const bool unsafe_path = is_pos_in_player_travel_path(
                    g_veh_spawn.pos, ppos, g_smooth_vel_x, g_smooth_vel_y, g_smooth_speed);
                const bool in_fov = is_pos_in_camera_fov(
                    g_veh_spawn.pos, ppos, g_cam_fwd_x, g_cam_fwd_y, 235.0f);
                if (unsafe_path || in_fov) {
                    Vec3 safe_pos{};
                    float safe_hdg = 0.0f;
                    if (pick_long_range_road_node(ppos, g_smooth_vel_x, g_smooth_vel_y, g_smooth_speed,
                                                  g_cam_fwd_x, g_cam_fwd_y,
                                                  g_veh_spawn.drive_dest, &safe_pos, &safe_hdg)) {
                        g_veh_spawn.pos     = safe_pos;
                        g_veh_spawn.heading = safe_hdg;
                    } else {
                        ++g_total_safe_aborts;
                        log_fmt(VISE_LOG_INFO,
                                "[SAFE-SPAWN] Aborted dispatch (%s, spd=%.1fm/s, aborts=%d)",
                                unsafe_path ? "travel-corridor" : "camera-FOV",
                                g_smooth_speed, g_total_safe_aborts);
                        NativeCall rel; rel.push_u64(g_veh_spawn.model);
                        (void)rel.invoke(nat::SET_MODEL_AS_NO_LONGER_NEEDED);
                        g_veh_spawn.stage = VehStage::Idle;
                        return;
                    }
                }
            } else if (g_smooth_speed >= 4.0f) {
                ++g_total_safe_aborts;
                NativeCall rel; rel.push_u64(g_veh_spawn.model);
                (void)rel.invoke(nat::SET_MODEL_AS_NO_LONGER_NEEDED);
                g_veh_spawn.stage = VehStage::Idle;
                return;
            }

            if (!snapshot_pool_vec(kRvaRawVehiclePool, g_veh_spawn.snap)) {
                g_veh_spawn.stage = VehStage::Idle;
                return;
            }
            if (submit_vehicle_spawn_vise_or_seh(g_veh_spawn.model, g_veh_spawn.pos, g_veh_spawn.heading)) {
                g_veh_spawn.timer = 0.0f;
                g_veh_spawn.stage = VehStage::WaitingPool;
            } else {
                g_veh_spawn.stage = VehStage::Idle;
            }
        } else if (g_veh_spawn.timer > 5.0f) {
            g_veh_spawn.stage = VehStage::Idle;
        }
        return;
    }

    if (g_veh_spawn.stage == VehStage::WaitingPool) {
        std::array<uintptr_t, 4> found_ents{};
        const uint32_t found_n = seh_collect_new_entities_by_model(
            g_game_base, kRvaRawVehiclePool, g_veh_spawn.snap.data(),
            static_cast<uint32_t>(g_veh_spawn.snap.size()), g_veh_spawn.model, 2u,
            found_ents.data(), 4u);

        if (found_n > 0 || g_veh_spawn.timer > 3.5f) {
            if (found_n > 0) {
                ScrGuid veh{};
                if (seh_entity_to_guid(g_game_base, found_ents[0], &veh) && does_entity_exist(veh)) {
                    { NativeCall s; s.push_handle(veh); s.push_bool(true); (void)s.invoke(nat::SET_VEHICLE_SIREN); }
                    { NativeCall h; h.push_handle(veh); h.push_bool(true); (void)h.invoke(nat::SET_VEHICLE_ALL_LIGHTS_ON); }
                    { NativeCall f; f.push_handle(veh); f.push_f32(1.0f); (void)f.invoke(nat::SET_MIN_PETROL_LEVEL_FRACTION); }
                    ++g_total_riots;

                    if (g_veh_spawn.is_dispatch) {
                        g_dispatched_vans.push_back(DispatchedVan{veh, 0.0f, false});
                        seat_ground_crew_immediately(veh, g_veh_spawn.drive_dest,
                                                     g_veh_spawn.want_cops, g_veh_spawn.use_swat, ppos);
                    } else {
                        log_fmt(VISE_LOG_INFO, "[HOOK PASS] [[] Personal Riot Van #%d spawned!", g_total_riots);
                    }
                }
            }
            NativeCall rel; rel.push_u64(g_veh_spawn.model); (void)rel.invoke(nat::SET_MODEL_AS_NO_LONGER_NEEDED);
            g_veh_spawn.stage = VehStage::Idle;
        }
    }
}

void apply_world_mode(WorldMode mode) noexcept {
    g_world_mode = mode;
    if (mode == WorldMode::Normal) {
        { NativeCall c; (void)c.invoke(nat::CLEAR_OVERRIDE_WEATHER); }
        { NativeCall c; (void)c.invoke(nat::CLEAR_WETNESS_OVERRIDE); }
        { NativeCall c; c.push_i32(-1); c.push_bool(false); (void)c.invoke(nat::OVERRIDE_OCEAN_BEAUFORT); }
        { NativeCall c; c.push_f32(1.0f); (void)c.invoke(nat::SET_VEH_DENSITY_CAP); }
        log_fmt(VISE_LOG_INFO, "[]] World Mode -> NORMAL");
        show_hud_hint_fmt("WORLD MODE", 3.0f, "Normal weather & traffic restored.");
    } else if (mode == WorldMode::StormyPandemic) {
        {
            NativeCall w;
            w.push_u32(kWeatherThunder); w.push_bool(true); w.push_bool(true);
            w.push_bool(false); w.push_f32(0.0f); w.push_bool(false); w.push_bool(false);
            (void)w.invoke(nat::SET_WEATHER_TYPE);
        }
        { NativeCall wet; wet.push_f32(1.0f); (void)wet.invoke(nat::SET_WETNESS_OVERRIDE); }
        { NativeCall oc; oc.push_i32(10); oc.push_bool(true); (void)oc.invoke(nat::OVERRIDE_OCEAN_BEAUFORT); }
        { NativeCall cap; cap.push_f32(0.5f); (void)cap.invoke(nat::SET_VEH_DENSITY_CAP); }
        log_fmt(VISE_LOG_INFO, "[]] World Mode -> STORMY PANDEMIC");
        show_hud_hint_fmt("WORLD MODE", 3.5f, "Stormy Pandemic (Thunderstorm + 50 pct traffic).");
    } else {
        {
            NativeCall w;
            w.push_u32(kWeatherFog); w.push_bool(true); w.push_bool(true);
            w.push_bool(false); w.push_f32(0.0f); w.push_bool(false); w.push_bool(false);
            (void)w.invoke(nat::SET_WEATHER_TYPE);
        }
        { NativeCall cap; cap.push_f32(0.0f); (void)cap.invoke(nat::SET_VEH_DENSITY_CAP); }
        { NativeCall clr; (void)clr.invoke(nat::CLEAR_AMBIENT_VEH_POP); }
        log_fmt(VISE_LOG_INFO, "[]] World Mode -> GHOST TOWN (0x traffic)");
        show_hud_hint_fmt("WORLD MODE", 3.5f, "Ghost Town (Fog + 0x traffic).");
    }
    sync_menu_ui_values();
}

// --- VISE 0.5.0 Menu Extension ABI 1.2 Callbacks (strictly thread-safe atomics!) ---

void VISE_CALL cb_menu_director(void* /*u*/, int32_t v)     { g_cmd_director.store(v ? 1 : 0, std::memory_order_release); }
void VISE_CALL cb_menu_street_sweep(void* /*u*/, int32_t v) { g_cmd_street_sweep.store(v ? 1 : 0, std::memory_order_release); }
void VISE_CALL cb_menu_horde_cap(void* /*u*/, int32_t idx)  { g_cmd_horde_cap.store(idx, std::memory_order_release); }
void VISE_CALL cb_menu_resp_tier(void* /*u*/, int32_t idx)  { g_cmd_response_tier.store(idx, std::memory_order_release); }
void VISE_CALL cb_menu_fear_mode(void* /*u*/, int32_t idx)  { g_cmd_fear_mode.store(idx, std::memory_order_release); }
void VISE_CALL cb_menu_world_mode(void* /*u*/, int32_t idx) { g_cmd_world_mode.store(idx, std::memory_order_release); }
void VISE_CALL cb_menu_cop_duty(void* /*u*/, int32_t v)     { g_cmd_cop_duty.store(v ? 1 : 0, std::memory_order_release); }
void VISE_CALL cb_menu_native_c4a(void* /*u*/, int32_t v)   { g_cmd_native_c4a.store(v ? 1 : 0, std::memory_order_release); }
void VISE_CALL cb_menu_spawn_wave(void* /*u*/)              { g_cmd_spawn_wave.store(true, std::memory_order_release); }
void VISE_CALL cb_menu_dispatch_now(void* /*u*/)            { g_cmd_dispatch_unit.store(true, std::memory_order_release); }
void VISE_CALL cb_menu_personal_van(void* /*u*/)            { g_cmd_personal_van.store(true, std::memory_order_release); }
void VISE_CALL cb_menu_refresh_gore(void* /*u*/)            { g_cmd_refresh_gore.store(true, std::memory_order_release); }
void VISE_CALL cb_menu_dump_diag(void* /*u*/)               { g_cmd_dump_diag.store(true, std::memory_order_release); }
void VISE_CALL cb_menu_clear_all(void* /*u*/)               { g_cmd_clear_all.store(true, std::memory_order_release); }

void sync_menu_ui_values() noexcept {
    if (!g_menu_mounted || !g_menu_ext) return;
    if (g_menu_ext->set_toggle_state) {
        if (g_mh_director)     (void)g_menu_ext->set_toggle_state(g_mh_director,     g_ambient_horde_on ? 1 : 0);
        if (g_mh_street_sweep) (void)g_menu_ext->set_toggle_state(g_mh_street_sweep, g_outbreak_on ? 1 : 0);
        if (g_mh_cop_duty)     (void)g_menu_ext->set_toggle_state(g_mh_cop_duty,     g_cop_duty ? 1 : 0);
        if (g_mh_native_c4a)   (void)g_menu_ext->set_toggle_state(g_mh_native_c4a,   g_alpha_c4a.want_active ? 1 : 0);
    }
    if (g_menu_ext->set_list_index) {
        if (g_mh_horde_cap)     (void)g_menu_ext->set_list_index(g_mh_horde_cap,     static_cast<int32_t>(g_horde_preset_idx));
        if (g_mh_response_tier) (void)g_menu_ext->set_list_index(g_mh_response_tier, g_response_level);
        if (g_mh_fear_mode)     (void)g_menu_ext->set_list_index(g_mh_fear_mode,     static_cast<int32_t>(g_fear_mode));
        if (g_mh_world_mode)    (void)g_menu_ext->set_list_index(g_mh_world_mode,    static_cast<int32_t>(g_world_mode));
    }
}

void update_menu_status_row() noexcept {
    if (!g_menu_mounted || !g_menu_ext || !g_mh_status_info || !g_menu_ext->set_info_text) return;
    char buf[96];
    std::snprintf(buf, sizeof(buf), "Z:%zu/%zu | Law:%zu/%zu | Drv:%d",
                  g_zombies.size(), active_horde_preset().max_active,
                  g_dispatched_cops.size(), g_dispatched_vans.size(),
                  g_total_infected_drivers);
    (void)g_menu_ext->set_info_text(g_mh_status_info, buf);
}

void try_mount_vise_menu() noexcept {
    if (g_menu_mounted) return;
    HMODULE mod = GetModuleHandleW(L"vise-menu.asi");
    if (!mod) return;
    const auto get_ext = reinterpret_cast<vise_menu_get_ext_v1_fn>(
        GetProcAddress(mod, "vise_menu_get_ext_v1"));
    if (!get_ext) return;

    const vise_menu_ext_v1* ext = get_ext();
    if (!ext || ext->abi_major != VISE_MENU_EXT_ABI_MAJOR ||
        ext->size < (offsetof(vise_menu_ext_v1, set_info_text) + sizeof(ext->set_info_text))) {
        return;
    }

    const char* page = "zombie_proto_v0915";
    vise_menu_ext_handle_t sub = 0u;
    if (ext->register_submenu(page, "Zombie Outbreak", "GTA VI Zombie Apocalypse v0.9.15", &sub) != VISE_OK) {
        return;
    }

    g_menu_ext     = ext;
    g_mh_submenu   = sub;
    g_menu_mounted = true;
    g_menu_items.clear();

    auto track = [](vise_menu_ext_handle_t h) { if (h != 0u) g_menu_items.push_back(h); };
    vise_menu_ext_handle_t h = 0u;

    if (ext->register_info && ext->register_info(page, "Live Status", "Idle", &h) == VISE_OK) {
        g_mh_status_info = h; track(h);
    }

    if (ext->register_header && ext->register_header(page, "Outbreak Director", &h) == VISE_OK) track(h);
    if (ext->register_toggle(page, "Outbreak Director (-)", "Crowd pockets + periodic infected drivers",
                             g_ambient_horde_on ? 1 : 0, &cb_menu_director, nullptr, &h) == VISE_OK) {
        g_mh_director = h; track(h);
    }
    if (ext->register_action(page, "Spawn Infected Wave (=)", "Spawn up to 6 sprinting locals ahead",
                             &cb_menu_spawn_wave, nullptr, &h) == VISE_OK) track(h);

    static constexpr const char* kCapOpts[4] = {"10 (Default)", "18 (Medium)", "28 (Heavy)", "40 (Swarm)"};
    if (ext->register_list && ext->register_list(page, "Max Infected Cap (9)", "Active zombie population cap",
                                                 kCapOpts, 4u, static_cast<int32_t>(g_horde_preset_idx),
                                                 &cb_menu_horde_cap, nullptr, &h) == VISE_OK) {
        g_mh_horde_cap = h; track(h);
    }
    if (ext->register_toggle(page, "Street Sweep (F1)", "Auto-convert up to 6 nearby on-foot civs (<=55m) when horde clears",
                             g_outbreak_on ? 1 : 0, &cb_menu_street_sweep, nullptr, &h) == VISE_OK) {
        g_mh_street_sweep = h; track(h);
    }

    if (ext->register_header && ext->register_header(page, "Police & Civilian AI", &h) == VISE_OK) track(h);
    static constexpr const char* kTierOpts[6] = {
        "0: OFF", "1: Cruiser/SUV", "2: SUV/Fire", "3: SUV/SWAT", "4: Heavy SWAT", "5: APC + SWAT"
    };
    if (ext->register_list && ext->register_list(page, "Ground Fleet Tier (0)", "Long-range approaching units & cruiser diversions",
                                                 kTierOpts, 6u, g_response_level,
                                                 &cb_menu_resp_tier, nullptr, &h) == VISE_OK) {
        g_mh_response_tier = h; track(h);
    }
    if (ext->register_action(page, "Dispatch Responder Now", "Call an approaching police unit from off-screen",
                             &cb_menu_dispatch_now, nullptr, &h) == VISE_OK) track(h);

    static constexpr const char* kFearOpts[3] = {"0: Natural + 911", "1: Panic 80% + 911", "2: Mass Panic 100%"};
    if (ext->register_list && ext->register_list(page, "Civilian Fear (F3)", "Crowd panic & 911 witness behavior",
                                                 kFearOpts, 3u, static_cast<int32_t>(g_fear_mode),
                                                 &cb_menu_fear_mode, nullptr, &h) == VISE_OK) {
        g_mh_fear_mode = h; track(h);
    }
    if (ext->register_toggle(page, "Optional Native 2* Patrol (F8)", "Layer native GTA VI C4A 2* dispatch (Player Shield ON)",
                             g_alpha_c4a.want_active ? 1 : 0, &cb_menu_native_c4a, nullptr, &h) == VISE_OK) {
        g_mh_native_c4a = h; track(h);
    }
    if (ext->register_toggle(page, "Volunteer Cop Duty (F9)", "Wanted disabled + 6-zone armour + ammo",
                             g_cop_duty ? 1 : 0, &cb_menu_cop_duty, nullptr, &h) == VISE_OK) {
        g_mh_cop_duty = h; track(h);
    }

    if (ext->register_header && ext->register_header(page, "World & Utilities", &h) == VISE_OK) track(h);
    static constexpr const char* kWorldOpts[3] = {"Normal", "Stormy Pandemic", "Ghost Town (0x Traffic)"};
    if (ext->register_list && ext->register_list(page, "World Mode (])", "Weather & traffic preset",
                                                 kWorldOpts, 3u, static_cast<int32_t>(g_world_mode),
                                                 &cb_menu_world_mode, nullptr, &h) == VISE_OK) {
        g_mh_world_mode = h; track(h);
    }
    if (ext->register_action(page, "Personal Riot Van ([)", "Spawn drivable Police Riot Van ahead (when stopped)",
                             &cb_menu_personal_van, nullptr, &h) == VISE_OK) track(h);
    if (ext->register_action(page, "Refresh Gore Decals (\\)", "Restamp wound packs on closest infected",
                             &cb_menu_refresh_gore, nullptr, &h) == VISE_OK) track(h);
    if (ext->register_action(page, "Dump Diagnostics (F12)", "Write live telemetry to vise.log",
                             &cb_menu_dump_diag, nullptr, &h) == VISE_OK) track(h);
    if (ext->register_action(page, "Clear All Entities (Del)", "Destroy & release all mod infected, cops & vans",
                             &cb_menu_clear_all, nullptr, &h) == VISE_OK) track(h);

    log_fmt(VISE_LOG_INFO, "[MENU] Mounted 'Zombie Outbreak' submenu inside vise-menu Extensions (%zu items)",
            g_menu_items.size());
}

void unmount_vise_menu() noexcept {
    if (!g_menu_mounted || !g_menu_ext) return;
    for (auto it = g_menu_items.rbegin(); it != g_menu_items.rend(); ++it) {
        if (*it != 0u && g_menu_ext->unregister_item) (void)g_menu_ext->unregister_item(*it);
    }
    g_menu_items.clear();
    if (g_mh_submenu != 0u && g_menu_ext->unregister_submenu) {
        (void)g_menu_ext->unregister_submenu(g_mh_submenu);
    }
    g_mh_submenu       = 0u;
    g_mh_status_info   = 0u;
    g_mh_director      = 0u;
    g_mh_street_sweep  = 0u;
    g_mh_horde_cap     = 0u;
    g_mh_response_tier = 0u;
    g_mh_fear_mode     = 0u;
    g_mh_world_mode    = 0u;
    g_mh_cop_duty      = 0u;
    g_mh_native_c4a    = 0u;
    g_menu_ext         = nullptr;
    g_menu_mounted     = false;
}

void dump_diagnostics(ScrGuid player_ped) noexcept {
    const auto& preset = active_horde_preset();
    const Vec3 pos = get_entity_coords(player_ped);
    uint32_t ped_cap = 0, ped_used = 0, veh_cap = 0, veh_used = 0;
    (void)seh_read_pool_stats(g_game_base, kRvaRawPedPool, &ped_cap, &ped_used);
    (void)seh_read_pool_stats(g_game_base, kRvaRawVehiclePool, &veh_cap, &veh_used);

    log_fmt(VISE_LOG_INFO, "=== ZOMBIE PROTO DIAGNOSTICS v0.9.15-vise5 (F12) ===");
    log_fmt(VISE_LOG_INFO, "PedPool=%u/%u VehPool=%u/%u | TravelSpd=%.2fm/s | Cap(9)=%s | Tier(0)=%s",
            ped_used, ped_cap, veh_used, veh_cap, g_smooth_speed,
            preset.label, response_level_name(g_response_level));
    log_fmt(VISE_LOG_INFO, "Active=%zu/%zu Cruise=%d DrvTurns=%d Incub=%zu ReanimQ=%zu Bites=%d Reanims=%d QBreaks=%d | Gore=%d+%d Recyc=%d",
            g_zombies.size(), preset.max_active, g_total_cruising_converts, g_total_infected_drivers,
            g_incubating.size(), g_reanimating.size(), g_total_bite_turns, g_total_reanims,
            g_total_queue_breaks, g_last_gore_live_count, g_last_gore_corpse_count, g_total_gore_recycled);
    log_fmt(VISE_LOG_INFO, "Squad=%zu/%zu Diverted=%d SafeAborts=%d | F8_C4A=%s | Drivers=%d Flee=%d Groans=%d Corpses=%zu/%zu | 911=%d",
            g_dispatched_cops.size(), g_dispatched_vans.size(), g_total_diverted_cruisers, g_total_safe_aborts,
            g_alpha_c4a.want_active ? "ON" : "OFF",
            g_total_driver_panics, g_total_flee_orders, g_total_groans,
            g_dead_direct_peds.size(), kMaxPersistentCorpses, g_total_911_calls);

    for (size_t i = 0; i < g_zombies.size() && i < 8; ++i) {
        const auto& z = g_zombies[i];
        const Vec3 zp = get_entity_coords(z.handle);
        const char* mode_str = (z.flank_rush_timer > 0.0f) ? "FLANK"
                                                           : (z.nav_catching_up ? "NAV"
                                                                                : (z.closing_far ? "CHASE" : "MELEE"));
        log_fmt(VISE_LOG_INFO, "  Infected[%zu] %s dist=%.1fm hp=%d spd=%.2fm/s mode=%s gore=%s rel=0x%08X target=%s",
                i, zombie_origin_tag(z.origin), std::sqrt(dist_sq(zp, pos)),
                get_entity_health(z.handle), get_entity_speed(z.handle),
                mode_str, z.has_gore_applied ? "Y" : "N",
                get_ped_rel_group(z.handle),
                z.current_target.equals(player_ped) ? "PLAYER" : (z.current_target.valid() ? "CIV" : "NONE"));
    }
    for (size_t i = 0; i < g_dispatched_cops.size(); ++i) {
        const auto& c = g_dispatched_cops[i];
        const Vec3 cp = get_entity_coords(c.handle);
        const char* st = c.en_route ? "APPROACHING" : (c.area_clear ? "CLEAR" : "COMBAT");
        log_fmt(VISE_LOG_INFO, "  VCPD[%zu] dist=%.1fm state=%s %s wep=%s live=%s",
                i, std::sqrt(dist_sq(cp, pos)), st, c.is_diverted ? "[DIVERTED]" : "[SPAWNED]",
                c.weapon_name, is_ped_armed_firearm(c.handle) ? "Y" : "N");
    }

    show_hud_hint_fmt("DIAGNOSTICS (F12)", 3.5f,
                      "Active %zu/%zu | DrvTurns %d | Squad %zu/%zu (Div %d) | SafeAborts %d",
                      g_zombies.size(), preset.max_active, g_total_infected_drivers,
                      g_dispatched_cops.size(), g_dispatched_vans.size(),
                      g_total_diverted_cruisers, g_total_safe_aborts);
}

// ============================================================================
// 10. Main Script-Thread Tick
// ============================================================================

void VISE_CALL on_tick(void*, double dt_seconds) {
    if (!g_has_natives) {
        if (!g_offline_logged) {
            log_fmt(VISE_LOG_INFO, "Offline host detected (natives=0); idling cleanly");
            g_offline_logged = true;
        }
        return;
    }

    float dt = static_cast<float>(dt_seconds);
    {
        NativeCall ft;
        if (ft.invoke(nat::GET_FRAME_TIME)) {
            const float fdt = ft.ret_f32();
            if (fdt <= 0.00001f) return; // Pause-menu freeze guard
            if (fdt < 0.5f) dt = fdt;
        }
    }
    dt = std::clamp(dt, 0.001f, 0.25f);
    g_session_time += dt;
    if (g_law_dispatch_cooldown > 0.0f) g_law_dispatch_cooldown = std::max(0.0f, g_law_dispatch_cooldown - dt);
    if (g_911_global_cooldown > 0.0f)   g_911_global_cooldown   = std::max(0.0f, g_911_global_cooldown - dt);
    if (g_groan_global_cooldown > 0.0f) g_groan_global_cooldown = std::max(0.0f, g_groan_global_cooldown - dt);

    if (!g_menu_mounted) {
        g_menu_retry_timer -= dt;
        if (g_menu_retry_timer <= 0.0f) {
            g_menu_retry_timer = 2.0f;
            try_mount_vise_menu();
        }
    }

    if (!g_world_ready) {
        if (!is_world_live_and_faded_in()) {
            g_ready_timer = 0.0f;
            return;
        }
        g_ready_timer += dt;
        if (g_ready_timer < 3.0f) return;

        g_world_ready = true;
        ensure_cop_models_requested();
        try_mount_vise_menu();
        log_fmt(VISE_LOG_INFO, "[READY] v0.9.15-vise5! Crowd Pockets + Infected Drivers + Long-Range Police + vise-menu");
        show_hud_hint_fmt("ZOMBIE OUTBREAK v0.9.15", 6.0f,
                          "Crowd Pockets + Infected Drivers + Far Police | vise-menu > Extensions");
    }

    if (g_game_base == 0 && g_pe_retry_count < 5) {
        g_pe_retry_timer -= dt;
        if (g_pe_retry_timer <= 0.0f) {
            g_pe_retry_timer = 3.0f;
            ++g_pe_retry_count;
            g_game_base = find_game_image_base();
            if (g_game_base != 0) {
                log_fmt(VISE_LOG_INFO, "[HOOK PASS] game_scarlett_master.exe mapped at 0x%llX",
                        static_cast<unsigned long long>(g_game_base));
            }
        }
    }

    const ScrGuid player_ped = get_player_ped();
    if (!player_ped.valid()) return;

    const Vec3 ppos = get_entity_coords(player_ped);
    update_gameplay_cam_forward(player_ped, ppos);

    // Smoothed world-space travel velocity (accurate while driving, passenger, or truck-bed surfing!)
    float move_dx = 0.0f, move_dy = 0.0f, player_speed = 0.0f;
    if (g_has_prev_player_pos && dt > 0.0001f) {
        const float raw_vx  = (ppos.x - g_prev_player_pos.x) / dt;
        const float raw_vy  = (ppos.y - g_prev_player_pos.y) / dt;
        const float raw_spd = std::sqrt(raw_vx * raw_vx + raw_vy * raw_vy);
        if (raw_spd < 110.0f) {
            const float alpha = (raw_spd > 1.0f) ? 0.25f : 0.35f;
            g_smooth_vel_x = g_smooth_vel_x * (1.0f - alpha) + raw_vx * alpha;
            g_smooth_vel_y = g_smooth_vel_y * (1.0f - alpha) + raw_vy * alpha;
            g_smooth_speed = std::sqrt(g_smooth_vel_x * g_smooth_vel_x + g_smooth_vel_y * g_smooth_vel_y);
        } else {
            g_smooth_vel_x = 0.0f;
            g_smooth_vel_y = 0.0f;
            g_smooth_speed = 0.0f;
        }
        player_speed = g_smooth_speed;
        if (player_speed > 0.5f) {
            move_dx = g_smooth_vel_x / player_speed;
            move_dy = g_smooth_vel_y / player_speed;
        }
    }
    g_prev_player_pos     = ppos;
    g_has_prev_player_pos = true;

    tick_optional_native_c4a(player_ped, ppos);

    if (g_world_mode == WorldMode::GhostTown) {
        NativeCall d1; d1.push_f32(0.0f); (void)d1.invoke(nat::SET_VEH_DENSITY_THIS_FRAME);
        NativeCall d2; d2.push_f32(0.0f); (void)d2.invoke(nat::SET_VEH_DENSITY_ON_ROADS_THIS_FRAME);
    }

    // Drain atomic commands queued from vise-menu Extensions UI
    if (const int32_t v = g_cmd_director.exchange(-1, std::memory_order_acq_rel); v >= 0) {
        ensure_factions(player_ped);
        ensure_cop_models_requested();
        g_ambient_horde_on = (v != 0);
        g_ambient_timer    = 0.0f;
        log_fmt(VISE_LOG_INFO, "[MENU] Unified Outbreak Director -> %s", g_ambient_horde_on ? "ON" : "OFF");
        if (g_ambient_horde_on) trigger_unified_outbreak_pocket(player_ped, ppos, move_dx, move_dy, player_speed);
    }
    if (const int32_t v = g_cmd_street_sweep.exchange(-1, std::memory_order_acq_rel); v >= 0) {
        ensure_factions(player_ped);
        g_outbreak_on = (v != 0);
        if (g_outbreak_on) { g_wave_cooldown = 10.0f; (void)convert_street_peds_2x_radius(player_ped, ppos, 6); }
    }
    if (const int32_t idx = g_cmd_horde_cap.exchange(-1, std::memory_order_acq_rel); idx >= 0) {
        g_horde_preset_idx = static_cast<size_t>(idx) % kHordePresets.size();
        log_fmt(VISE_LOG_INFO, "[MENU] Max Infected Cap -> %s", active_horde_preset().label);
    }
    if (const int32_t idx = g_cmd_response_tier.exchange(-1, std::memory_order_acq_rel); idx >= 0) {
        g_response_level        = std::clamp(static_cast<int>(idx), 0, 5);
        g_law_dispatch_cooldown = 0.0f;
        log_fmt(VISE_LOG_INFO, "[MENU] Ground Fleet Tier -> %s", response_level_name(g_response_level));
        if (g_response_level > 0) {
            ensure_cop_models_requested();
            if (!g_zombies.empty()) dispatch_vcpd_for_response_level(player_ped, ppos, ppos, true);
        }
    }
    if (const int32_t idx = g_cmd_fear_mode.exchange(-1, std::memory_order_acq_rel); idx >= 0) {
        g_fear_mode = static_cast<FearMode>(std::clamp(static_cast<int>(idx), 0, 2));
        g_flee_next_check.clear();
        log_fmt(VISE_LOG_INFO, "[MENU] Civilian Fear Mode -> %s", fear_mode_name(g_fear_mode));
    }
    if (const int32_t idx = g_cmd_world_mode.exchange(-1, std::memory_order_acq_rel); idx >= 0) {
        apply_world_mode(static_cast<WorldMode>(std::clamp(static_cast<int>(idx), 0, 2)));
    }
    if (const int32_t v = g_cmd_cop_duty.exchange(-1, std::memory_order_acq_rel); v >= 0) {
        g_cop_duty = (v != 0);
        if (g_cop_duty) {
            { NativeCall c; c.push_handle(player_ped); (void)c.invoke(nat::CLEAR_PLAYER_WANTED_LEVEL); }
            for (int32_t zone = 0; zone < 6; ++zone) {
                NativeCall arm;
                arm.push_handle(player_ped); arm.push_f32(100.0f); arm.push_i32(zone); arm.push_bool(false);
                (void)arm.invoke(nat::FORCE_SET_PED_ARMOUR_ON_BODY_PART);
            }
            { NativeCall rf; rf.push_handle(player_ped); (void)rf.invoke(nat::REFILL_AMMO_CURRENT_WEAPON); }
        }
        { NativeCall d; d.push_handle(player_ped); d.push_bool(g_cop_duty); (void)d.invoke(nat::SET_DISABLE_PLAYER_WANTED_LEVEL); }
        { NativeCall i; i.push_handle(player_ped); i.push_bool(g_cop_duty); (void)i.invoke(nat::SET_POLICE_IGNORE_PLAYER); }
    }
    if (const int32_t v = g_cmd_native_c4a.exchange(-1, std::memory_order_acq_rel); v >= 0) {
        set_optional_native_c4a(player_ped, ppos, v != 0);
    }
    if (g_cmd_spawn_wave.exchange(false, std::memory_order_acq_rel))    start_human_infected_wave(player_ped, ppos);
    if (g_cmd_dispatch_unit.exchange(false, std::memory_order_acq_rel)) dispatch_vcpd_for_response_level(player_ped, ppos, ppos, true);
    if (g_cmd_personal_van.exchange(false, std::memory_order_acq_rel))  request_riot_van(player_ped, ppos);
    if (g_cmd_refresh_gore.exchange(false, std::memory_order_acq_rel))  apply_gore_damage_packs_to_zombies(ppos);
    if (g_cmd_dump_diag.exchange(false, std::memory_order_acq_rel))     dump_diagnostics(player_ped);
    if (g_cmd_clear_all.exchange(false, std::memory_order_acq_rel))     clear_all_mod_entities(player_ped);

    // Keyboard hotkeys (automatically suppressed while vise-menu is open)
    if (key_just_pressed(VK_F12, g_prev_f12)) dump_diagnostics(player_ped);
    if (key_just_pressed(VK_DELETE, g_prev_del)) clear_all_mod_entities(player_ped);
    if (key_just_pressed('9', g_prev_nine)) {
        g_horde_preset_idx = (g_horde_preset_idx + 1u) % kHordePresets.size();
        const auto& preset = active_horde_preset();
        log_fmt(VISE_LOG_INFO, "[9] Max Infected Cap -> %s", preset.label);
        show_hud_hint_fmt("HORDE CAP (9)", 3.0f, "Max Infected: %s (target %d)", preset.label, preset.ambient_target);
        sync_menu_ui_values();
    }
    if (key_just_pressed('0', g_prev_zero)) {
        g_response_level = (g_response_level + 1) % 6;
        g_law_dispatch_cooldown = 0.0f;
        log_fmt(VISE_LOG_INFO, "[0] Ground Fleet Tier -> %s", response_level_name(g_response_level));
        show_hud_hint_fmt("GROUND RESPONDERS (0)", 3.5f, "%s", response_level_name(g_response_level));
        sync_menu_ui_values();
        if (g_response_level > 0) {
            ensure_cop_models_requested();
            if (!g_zombies.empty()) dispatch_vcpd_for_response_level(player_ped, ppos, ppos, true);
        }
    }
    if (key_just_pressed(VK_OEM_MINUS, g_prev_minus)) {
        ensure_factions(player_ped);
        ensure_cop_models_requested();
        g_ambient_horde_on = !g_ambient_horde_on;
        g_ambient_timer = 0.0f;
        log_fmt(VISE_LOG_INFO, "[-] Unified Outbreak Director -> %s", g_ambient_horde_on ? "ON" : "OFF");
        show_hud_hint_fmt("OUTBREAK DIRECTOR", 3.5f, "Outbreaks + Infected Drivers: %s (%s)",
                          g_ambient_horde_on ? "ON" : "OFF", active_horde_preset().label);
        sync_menu_ui_values();
        if (g_ambient_horde_on) trigger_unified_outbreak_pocket(player_ped, ppos, move_dx, move_dy, player_speed);
    }
    if (key_just_pressed(VK_OEM_PLUS, g_prev_eq)) start_human_infected_wave(player_ped, ppos);
    if (key_just_pressed(VK_F1, g_prev_f1)) {
        ensure_factions(player_ped);
        g_outbreak_on = !g_outbreak_on;
        log_fmt(VISE_LOG_INFO, "[F1] Street Infection Sweep (<=55m) -> %s", g_outbreak_on ? "ON" : "OFF");
        show_hud_hint_fmt("STREET SWEEP (F1)", 3.5f, "55m Civilian Infection: %s", g_outbreak_on ? "ON" : "OFF");
        sync_menu_ui_values();
        if (g_outbreak_on) { g_wave_cooldown = 10.0f; (void)convert_street_peds_2x_radius(player_ped, ppos, 6); }
    }
    if (key_just_pressed(VK_F3, g_prev_f3)) {
        g_fear_mode = static_cast<FearMode>((static_cast<int>(g_fear_mode) + 1) % 3);
        g_flee_next_check.clear();
        log_fmt(VISE_LOG_INFO, "[F3] Civilian Fear Mode -> %s", fear_mode_name(g_fear_mode));
        show_hud_hint_fmt("CIVILIAN FEAR (F3)", 3.5f, "%s", fear_mode_name(g_fear_mode));
        sync_menu_ui_values();
    }
    if (key_just_pressed(VK_F8, g_prev_f8)) {
        set_optional_native_c4a(player_ped, ppos, !g_alpha_c4a.want_active);
    }
    if (key_just_pressed(VK_OEM_4, g_prev_lbr)) request_riot_van(player_ped, ppos);
    if (key_just_pressed(VK_OEM_6, g_prev_rbr)) apply_world_mode(static_cast<WorldMode>((static_cast<int>(g_world_mode) + 1) % 3));
    if (key_just_pressed(VK_OEM_5, g_prev_bsl)) apply_gore_damage_packs_to_zombies(ppos);
    if (key_just_pressed(VK_F9, g_prev_f9)) {
        g_cop_duty = !g_cop_duty;
        if (g_cop_duty) {
            { NativeCall c; c.push_handle(player_ped); (void)c.invoke(nat::CLEAR_PLAYER_WANTED_LEVEL); }
            for (int32_t zone = 0; zone < 6; ++zone) {
                NativeCall arm;
                arm.push_handle(player_ped); arm.push_f32(100.0f); arm.push_i32(zone); arm.push_bool(false);
                (void)arm.invoke(nat::FORCE_SET_PED_ARMOUR_ON_BODY_PART);
            }
            { NativeCall rf; rf.push_handle(player_ped); (void)rf.invoke(nat::REFILL_AMMO_CURRENT_WEAPON); }
        }
        { NativeCall d; d.push_handle(player_ped); d.push_bool(g_cop_duty); (void)d.invoke(nat::SET_DISABLE_PLAYER_WANTED_LEVEL); }
        { NativeCall i; i.push_handle(player_ped); i.push_bool(g_cop_duty); (void)i.invoke(nat::SET_POLICE_IGNORE_PLAYER); }
        log_fmt(VISE_LOG_INFO, "[HOOK PASS] [F9] Volunteer Cop Duty %s", g_cop_duty ? "ON" : "OFF");
        show_hud_hint_fmt("COP DUTY (F9)", 3.5f, "Volunteer Cop Duty: %s", g_cop_duty ? "ON" : "OFF");
        sync_menu_ui_values();
    }

    // 1. Reap dead/distant infected (keep forward-staged cruising pockets alive up to 195m ahead!)
    const bool cruising_fast = (player_speed >= 8.0f && (move_dx * move_dx + move_dy * move_dy) > 0.25f);
    int nearby_alive = 0;
    for (auto it = g_zombies.begin(); it != g_zombies.end();) {
        if (!does_entity_exist(it->handle)) {
            it = g_zombies.erase(it);
            continue;
        }
        const int32_t hp = get_entity_health(it->handle);
        const bool bleedout_down = (hp > 0 && hp <= 15 && it->downed_stall_timer >= 3.0f);
        const bool wounded_down  = (hp > 15 && hp <= 70 && it->downed_stall_timer >= 9.0f);

        if (is_ped_dead(it->handle) || hp == 0 || bleedout_down || wounded_down) {
            mark_ever_zombie(it->handle, it->ecs_handle);
            if (it->is_direct_spawned) {
                set_blocking_non_temp_events(it->handle, false);
                g_dead_direct_peds.push_back(PersistentCorpse{it->handle, it->has_gore_applied});
            } else {
                release_converted_ped(it->handle);
            }
            it = g_zombies.erase(it);
            continue;
        }
        const Vec3 zp = get_entity_coords(it->handle);
        const float d2 = dist_sq(zp, ppos);
        const float proj = cruising_fast ? ((zp.x - ppos.x) * move_dx + (zp.y - ppos.y) * move_dy) : 0.0f;
        const bool behind_reap = cruising_fast &&
                                 (d2 > (kZombieBehindCruisingReap * kZombieBehindCruisingReap)) &&
                                 (proj < -40.0f);
        const float max_keep_d = (cruising_fast && proj > -20.0f) ? kZombieCruiseAheadMaxDist : kZombieDespawnDist;
        if (d2 > (max_keep_d * max_keep_d) || behind_reap) {
            if (it->is_direct_spawned) (void)destroy_direct_ped(player_ped, it->handle);
            else                       release_converted_ped(it->handle);
            it = g_zombies.erase(it);
            continue;
        }
        const float count_r = cruising_fast ? 195.0f : 125.0f;
        if (d2 <= (count_r * count_r)) ++nearby_alive;
        ++it;
    }

    // 2. Reap dead, distant, or stood-down responders (en-route units keep 215m approaching leash)
    for (auto it = g_dispatched_cops.begin(); it != g_dispatched_cops.end();) {
        if (!does_entity_exist(it->handle)) {
            it = g_dispatched_cops.erase(it);
            continue;
        }
        if (is_ped_dead(it->handle)) {
            if (!it->is_diverted) g_dead_direct_peds.push_back(PersistentCorpse{it->handle, false});
            it = g_dispatched_cops.erase(it);
            continue;
        }
        const float d2 = dist_sq(get_entity_coords(it->handle), ppos);
        const float max_d = it->en_route ? kCopEnRouteMaxDist : kCopDespawnDist;
        const bool idle_reap = it->area_clear &&
                               it->idle_clear_timer >= kCopIdleReapSec &&
                               d2 > (kCopIdleReapDist * kCopIdleReapDist);
        if (d2 > (max_d * max_d) || idle_reap) {
            if (it->is_diverted) release_converted_ped(it->handle);
            else                 (void)destroy_direct_ped(player_ped, it->handle);
            it = g_dispatched_cops.erase(it);
            continue;
        }
        ++it;
    }

    // 3. Persistent Corpses
    for (auto it = g_dead_direct_peds.begin(); it != g_dead_direct_peds.end();) {
        if (!does_entity_exist(it->handle)) {
            it = g_dead_direct_peds.erase(it);
            continue;
        }
        if (dist_sq(get_entity_coords(it->handle), ppos) > (kCorpseFarReapDist * kCorpseFarReapDist)) {
            (void)destroy_direct_ped(player_ped, it->handle);
            it = g_dead_direct_peds.erase(it);
            continue;
        }
        ++it;
    }
    if (g_dead_direct_peds.size() > kMaxPersistentCorpses) {
        size_t furthest_idx = g_dead_direct_peds.size();
        float  furthest_d2  = 35.0f * 35.0f;
        for (size_t i = 0; i < g_dead_direct_peds.size(); ++i) {
            if (!does_entity_exist(g_dead_direct_peds[i].handle)) continue;
            const float d2 = dist_sq(get_entity_coords(g_dead_direct_peds[i].handle), ppos);
            if (d2 > furthest_d2) { furthest_d2 = d2; furthest_idx = i; }
        }
        if (furthest_idx < g_dead_direct_peds.size()) {
            (void)destroy_direct_ped(player_ped, g_dead_direct_peds[furthest_idx].handle);
            g_dead_direct_peds.erase(g_dead_direct_peds.begin() + static_cast<ptrdiff_t>(furthest_idx));
        }
    }

    // 4. Dispatched vehicles: NEVER despawn while crew is driving in OR actively fighting on foot!
    const ScrGuid player_veh = get_vehicle_ped_is_using(player_ped);
    for (auto it = g_dispatched_vans.begin(); it != g_dispatched_vans.end();) {
        if (!does_entity_exist(it->handle)) {
            it = g_dispatched_vans.erase(it);
            continue;
        }
        if (it->handle.equals(player_veh)) {
            it->idle_timer = 0.0f;
            ++it;
            continue;
        }
        bool still_driving   = false;
        bool has_active_crew = false;
        for (const auto& cop : g_dispatched_cops) {
            if (!cop.assigned_veh.equals(it->handle)) continue;
            if (cop.en_route) still_driving = true;
            if (!cop.area_clear) has_active_crew = true;
        }
        if (still_driving || has_active_crew) it->idle_timer = 0.0f;
        else                                  it->idle_timer += dt;
        const float d2 = dist_sq(get_entity_coords(it->handle), ppos);
        const float max_d = still_driving ? kVanEnRouteMaxDist : kVanDespawnDist;
        const bool idle_reap = (!has_active_crew && it->idle_timer >= kVanIdleReapSec && d2 > (kVanIdleReapDist * kVanIdleReapDist));
        if (d2 > (max_d * max_d) || idle_reap) {
            if (!it->is_diverted) (void)delete_vehicle_safe(it->handle);
            it = g_dispatched_vans.erase(it);
            continue;
        }
        ++it;
    }

    // 5. Unified Outbreak Director cadence (faster forward pacing while cruising!)
    const auto& preset = active_horde_preset();
    if (g_ambient_horde_on) {
        g_ambient_timer += dt;
        const float cadence = cruising_fast ? std::min(preset.director_sec, 1.8f) : preset.director_sec;
        if (g_ambient_timer >= cadence) {
            g_ambient_timer = 0.0f;
            if (nearby_alive < preset.ambient_target) {
                trigger_unified_outbreak_pocket(player_ped, ppos, move_dx, move_dy, player_speed);
            }
        }
    }

    if (g_outbreak_on && nearby_alive == 0) {
        g_wave_cooldown -= dt;
        if (g_wave_cooldown <= 0.0f) {
            g_wave_cooldown = 10.0f;
            (void)convert_street_peds_2x_radius(player_ped, ppos, 6);
        }
    } else if (nearby_alive > 0) {
        g_wave_cooldown = 10.0f;
    }

    if (g_response_level > 0 && nearby_alive >= 2 && g_smooth_speed <= 22.0f && g_law_dispatch_cooldown <= 0.0f) {
        dispatch_vcpd_for_response_level(player_ped, ppos, ppos, false);
    }

    tick_zombie_per_frame_locomotion();

    g_weapon_lock_timer += dt;
    if (g_weapon_lock_timer >= 0.30f) {
        g_weapon_lock_timer = 0.0f;
        tick_zombie_weapon_lock();
    }

    g_infection_timer += dt;
    if (g_infection_timer >= 0.50f) {
        const float step_dt = g_infection_timer;
        g_infection_timer = 0.0f;
        tick_contagious_infection(player_ped, ppos, step_dt);
    }

    g_gore_budget_timer += dt;
    if (g_gore_budget_timer >= 1.50f) {
        g_gore_budget_timer = 0.0f;
        tick_gore_decal_budget(ppos);
    }

    g_cop_tick_timer += dt;
    if (g_cop_tick_timer >= 0.50f) {
        const float step_dt = g_cop_tick_timer;
        g_cop_tick_timer = 0.0f;
        tick_dispatched_cops_arrival_and_weapons(ppos, step_dt);
    }

    g_brain_timer += dt;
    if (g_brain_timer >= 0.35f) {
        const float step_dt = g_brain_timer;
        g_brain_timer = 0.0f;
        tick_zombie_and_cop_brains(player_ped, ppos, step_dt);
    }

    g_menu_info_timer += dt;
    if (g_menu_info_timer >= 1.0f) {
        g_menu_info_timer = 0.0f;
        update_menu_status_row();
    }

    tick_infected_driver_chaos(player_ped, ppos, move_dx, move_dy, player_speed, dt);
    tick_unified_ped_spawner(player_ped, ppos, dt);
    tick_civilian_fear_scanner(player_ped, ppos);
    tick_veh_spawner(ppos, dt);
}

} // namespace

// ============================================================================
// 11. VISE 0.5.0 C ABI 1.5 Plugin Entry & Hot-Reload-Safe Shutdown
// ============================================================================

VISE_PLUGIN_ENTRY(const vise_host_api_v1* host, vise_plugin_info_v1* info) {
    if (!vise_host_compatible(host)) return VISE_ERR_ABI_MISMATCH;
    if (!info || !host->log || !host->query_capability ||
        !host->register_tick || !host->unregister_tick) {
        return VISE_ERR_INVALID_ARG;
    }

    int32_t has_tick = 0;
    if (host->query_capability(host->ctx, make_view("script_tick"), &has_tick) != VISE_OK || !has_tick) {
        return VISE_ERR_NOT_SUPPORTED;
    }

    int32_t has_natives = 0;
    if (host->query_capability(host->ctx, make_view("natives"), &has_natives) == VISE_OK && has_natives != 0) {
        g_has_natives = true;
    }

    g_host = host;

    if (host->resolve_native_name) {
        (void)host->resolve_native_name(host->ctx, make_view("VISE::_SHOW_HINT"), &g_hash_vise_show_hint);
        (void)host->resolve_native_name(host->ctx, make_view("VISE::_CREATE_VEHICLE"), &g_hash_vise_create_vehicle);
        (void)host->resolve_native_name(host->ctx, make_view("TASK::CLEAR_PED_TASKS"), &g_hash_clear_ped_tasks);
        (void)host->resolve_native_name(host->ctx, make_view("ENTITY::IS_ENTITY_A_MISSION_ENTITY"), &g_hash_is_mission_entity);
        (void)host->resolve_native_name(host->ctx, make_view("ENTITY::SET_ENTITY_INVINCIBLE"), &g_hash_set_invincible);
        (void)host->resolve_native_name(host->ctx, make_view("ENTITY::GET_ENTITY_HEALTH"), &g_hash_get_entity_health);
        (void)host->resolve_native_name(host->ctx, make_view("PED::IS_PED_HUMAN"), &g_hash_is_ped_human);
        (void)host->resolve_native_name(host->ctx, make_view("PED::IS_PED_RAGDOLL"), &g_hash_is_ped_ragdoll);
        (void)host->resolve_native_name(host->ctx, make_view("PED::SET_PED_CONFIG_FLAG"), &g_hash_set_ped_config_flag);
        (void)host->resolve_native_name(host->ctx, make_view("PED::SET_PED_CAN_SWITCH_WEAPON"), &g_hash_set_can_switch_weapon);
        (void)host->resolve_native_name(host->ctx, make_view("PED::SET_PED_DROPS_WEAPONS_WHEN_DEAD"), &g_hash_set_drops_weapons);
        (void)host->resolve_native_name(host->ctx, make_view("WEAPON::REMOVE_ALL_PED_WEAPONS"), &g_hash_remove_all_weapons);
        (void)host->resolve_native_name(host->ctx, make_view("WEAPON::HAS_PED_GOT_WEAPON"), &g_hash_has_ped_got_weapon);
        (void)host->resolve_native_name(host->ctx, make_view("PATH::GET_CLOSEST_VEHICLE_NODE_WITH_HEADING"), &g_hash_path_closest_veh_node);

        (void)host->resolve_native_name(host->ctx, make_view("LAW::_SET_WANTED_SUPPRESSED"), &g_hash_law_set_suppressed);
        (void)host->resolve_native_name(host->ctx, make_view("LAW::_SET_ALL_LAW_IGNORE_PED"), &g_hash_law_set_all_ignore);
        (void)host->resolve_native_name(host->ctx, make_view("LAW::_SET_ALL_POLICE_IGNORE_PED"), &g_hash_law_set_all_pol_ignore);
        (void)host->resolve_native_name(host->ctx, make_view("LAW::_SET_AMBIENT_LAW_IGNORE_PED"), &g_hash_law_set_amb_ignore);
        (void)host->resolve_native_name(host->ctx, make_view("LAW::_SET_LAW_IGNORE_PED"), &g_hash_law_set_ignore);
    }

    const vise_status_t st = host->register_tick(host->ctx, &on_tick, nullptr, &g_tick_handle);
    if (st != VISE_OK) {
        g_host = nullptr;
        return st;
    }

    *info = vise_plugin_info_v1{
        sizeof(vise_plugin_info_v1),
        VISE_ABI_MAJOR,
        VISE_ABI_MINOR,
        make_view("zombie-proto"),
        make_view("0.9.15"),
        make_view("ModAuthor"),
    };
    log_fmt(VISE_LOG_INFO, "zombie-proto 0.9.15-vise5 loaded (Crowd Pockets + Infected Drivers + Long-Range Police + vise-menu)");
    return VISE_OK;
}

VISE_PLUGIN_SHUTDOWN(const vise_host_api_v1* host) {
    if (!g_host || host != g_host) return;
    unmount_vise_menu();
    if (g_alpha_c4a.attached || g_alpha_c4a.want_active) {
        detach_alpha_c4a("Plugin shutdown/hot-reload", false, 0.0f);
    }
    (void)host->unregister_tick(host->ctx, g_tick_handle);
    g_tick_handle = vise_handle_t{0, 0};
    g_host = nullptr;
}