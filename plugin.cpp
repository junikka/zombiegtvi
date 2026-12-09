// SPDX-License-Identifier: MIT
// GTA VI (1.0.2.1) Zombie Apocalypse — Prototype v0.5.6 (VISE 0.3.2 / C ABI 1.1)
//
// Changes from v0.5.5:
//   - Permanent Blood & Dirt (GPU Damage Decal Pool Recycling):
//     * Caps active damage packs to the closest 18 live infected (<=48m) + 8 closest
//       corpses (<=24m) and recycles slots via PED::CLEAR_PED_BLOOD_DAMAGE
//       (0x5A5BA7E8701DD98A) on distant infected (>58m) & corpses >24m.
//     * Two-stage post-stream gore/dirt refresh (1.2s + 2.6s) so heavy-horde metaped
//       outfit streaming never leaves fresh '=' zombies clean.
//   - Simultaneous Swarm Mauling (Melee Queue-Breaker):
//     * Uses verified PED::IS_PED_PERFORMING_MELEE_ACTION (0x0667F0282335E6E2) to spot
//       zombies waiting in RAGE's turn-based punch ring (1.8..11.0m, spd < 1.15 m/s,
//       not swinging >= 0.70s), then bull-rushes on staggered flank offsets or resets
//       combat backoff inside 2.4m so multiple zombies swarm & strike concurrently.
//   - Dead Corpse & Severely Wounded Civilian Reanimation (Zero Zombie Resurrection):
//     * Permanently records every zombie's 128-bit ScrGuid (+ ECS ID) so killed zombies
//       never resurrect.
//     * Dead or severely wounded (hp <= 75 / ragdolled) civilians/cops with a live zombie
//       within 4.5m enter a 3.5..7.0s reanimation timer: tries native in-place revive
//       (REVIVE_INJURED_PED / _REVIVE_DYING_PED / RESURRECT_PED) and seamlessly swaps a
//       same-model risen infected at exact coords & heading if death was finalized.
//   - Fixed Traffic Panic Speedups & VCPD Riot Van Drive-Ins:
//     * Replaced broken GET_VEHICLE_PED_IS_IN lookup with binary-verified
//       PED::GET_VEHICLE_PED_IS_USING (0xE5D157829F6B52FE, (Ped, false) -> Vehicle).
//
// TKL Hotkeys (conflict-free with vise-menu F4/Insert/Backspace, vise-mnk F2):
//   -      = Toggle Organic Crowd-Anchored Human Outbreak Director
//   =      = Spawn up to 6 Sprinting Human Gore Infected right ahead (8.5..12.5m)
//   9      = Cycle Max Active Infected Cap: 10 [default] -> 18 -> 28 -> 40
//   0      = Cycle Police Response Level: 1 (TIER 1 [default]) -> 2 -> 3 -> 4 -> 5 -> 0 (OFF)
//   Delete = Destroy & clear all mod-spawned infected, corpses, cops, and dispatched vans
//   F1     = Toggle 90m Street Infection Sweep (converts killable on-foot peds in 15..90m)
//   F3     = Cycle Civilian Fear Mode:
//              1: PANIC 80 pct + 911 PHONE WITNESSES [default]
//              2: MASS PANIC 100 pct + 911 PHONE WITNESSES
//              0: NATURAL AI + 911 PHONE WITNESSES ONLY
//   F9     = Toggle Volunteer Cop Duty (wanted disabled + 6-zone armour + ammo refill)
//   F12    = Dump Diagnostics (Speed m/s, QueueBreaks, Reanims, GoreActive, DriverPanics)
//   [      = Spawn personal drivable Police Riot Van 8m ahead (sirens + infinite fuel)
//   ]      = Cycle World Mode: Normal -> Stormy Pandemic -> Ghost Town (0x Traffic)
//   \      = Re-apply stacked VFX gore damage packs to nearby active infected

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
#include <bit>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace {

// ============================================================================
// 1. Verified GTA VI 1.0.2.1 Engine RVAs, Constants & Native Hashes
// ============================================================================

constexpr uint32_t kTargetImageSize     = 0x0B06D000u;
constexpr uint32_t kTargetCoffTimestamp = 0x6AF783D4u;
constexpr float    kPi                  = 3.14159265358979323846f;

constexpr uintptr_t kRvaGetModelIdFromHash64     = 0x000BF810u; // Verified resolve_model_id_any
constexpr uintptr_t kRvaEntityToGuid             = 0x002A6520u;
constexpr uintptr_t kRvaGetPedInvAlt             = 0x004DD470u; // Verified CPedInventory lookup (primary)
constexpr uintptr_t kRvaPickRandomMetapedOutfit  = 0x0075F0E0u;
constexpr uintptr_t kRvaPedParamsCtor            = 0x009AC2E0u;
constexpr uintptr_t kRvaDestroyEntity            = 0x009EA7E0u; // Verified destroy_entity(CEntity*, u8)
constexpr uintptr_t kRvaAddPedToWorld            = 0x00CB5900u;
constexpr uintptr_t kRvaVfxPedDamageEvents       = 0x00FB16C0u;
constexpr uintptr_t kRvaGetPedMetapedData        = 0x00FE83B0u;
constexpr uintptr_t kRvaSetPedRandomVariation    = 0x0128AC60u;
constexpr uintptr_t kRvaGiveWeaponInner          = 0x019B0140u; // Fallback weapon grant
constexpr uintptr_t kRvaApplyMetapedOutfitDirect = 0x019E4E60u;
constexpr uintptr_t kRvaStreamApplyMetapedOutfit = 0x02797AE0u;
constexpr uintptr_t kRvaInvAddWeapon             = 0x02EE4C60u; // Verified CWeaponInventory::AddWeapon
constexpr uintptr_t kRvaCreatePedDirect          = 0x03B6A750u;
constexpr uintptr_t kRvaResetEntityAlpha         = 0x03C28C50u;
constexpr uintptr_t kRvaEquipPedWeapon           = 0x04AA2E50u; // Verified direct force-equip
constexpr uintptr_t kRvaVehicleCreateSubmit      = 0x04ABE250u;
constexpr uintptr_t kRvaApplyPedDamagePack       = 0x04BEF5A0u;
constexpr uintptr_t kRvaVfxPedLookup2            = 0x04F205D0u;
constexpr uintptr_t kRvaVfxPedLookup1            = 0x04F54FA0u;
constexpr uintptr_t kRvaGetPedInventory          = 0x050AB0D0u; // Verified CPedInventory lookup (secondary)
constexpr uintptr_t kRvaRelGroupArray            = 0x092DAFF0u;
constexpr uintptr_t kRvaRelGroupCount            = 0x092DAFF8u;
constexpr uintptr_t kRvaRawPedPool               = 0x0ABB6918u;
constexpr uintptr_t kRvaRawVehiclePool           = 0x0ABBE8C8u;

// Configurable Max Infected Horde Presets ('9' key): 10 [default] -> 18 -> 28 -> 40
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
    {10u,  8, 2, 3, 4.2f, 0.36f, "DEFAULT (10 max)"},
    {18u, 14, 3, 4, 3.5f, 0.34f, "MEDIUM (18 max)"},
    {28u, 22, 4, 5, 2.8f, 0.28f, "HEAVY HORDE (28 max)"},
    {40u, 32, 5, 6, 2.2f, 0.24f, "SWARM (40 max)"},
}};

constexpr size_t kInfectionOverflowBuffer        = 4u;
constexpr size_t kMaxDispatchedCops              = 6u;
constexpr size_t kMaxDispatchedVans              = 3u;
constexpr size_t kMaxPersistentCorpses           = 60u;
constexpr float  kZombieDespawnDist              = 140.0f;
constexpr float  kCopDespawnDist                 = 175.0f;
constexpr float  kVanDespawnDist                 = 175.0f;
constexpr float  kCorpseFarReapDist              = 150.0f;
constexpr float  kGlobal911CooldownSec           = 12.0f;
constexpr float  kGlobalGroanCooldownSec         = 2.0f;
constexpr float  kGroanAudibleRange              = 28.0f;

// GPU Ped Damage Decal Budget (prevents global texture-pool exhaustion)
constexpr size_t kMaxLiveGoreZombies             = 18u;
constexpr size_t kMaxGoreCorpses                 = 8u;
constexpr float  kGoreApplyRadius                = 48.0f;
constexpr float  kGoreClearRadius                = 58.0f;
constexpr float  kCorpseGoreRadius               = 24.0f;

// Native Navmesh Catch-Up & Simultaneous Swarm Queue-Breaker thresholds
constexpr float  kCatchupNavDist                 = 16.0f;
constexpr float  kReturnCombatDist               = 10.0f;
constexpr float  kSprintBoostCutoffDist          = 2.4f;
constexpr float  kQueueRingMinDist               = 1.8f;
constexpr float  kQueueRingMaxDist               = 11.0f;
constexpr float  kQueueStallThresholdSec         = 0.70f;
constexpr float  kQueueBreakCooldownSec          = 1.65f;

// Corpse & Severely Wounded Reanimation thresholds
constexpr float  kReanimProximityDist            = 4.5f;
constexpr int32_t kReanimSevereHpCutoff          = 75;

constexpr std::array<int32_t, 4> kGroanPainIds = {{1, 2, 6, 7}};

// Live-registry-verified GTA VI 1.0.2.1 standing phone scenarios (VISE 0.3.2 scenario_catalog.hpp)
constexpr uint32_t kScenStandCellphone           = 0xA98783F1u; // stand_cellphone
constexpr uint32_t kScenStandCellphoneCamera     = 0xF7356024u; // stand_cellphone_camera

struct CopModelDef {
    uint64_t    hash;
    const char* name;
};

constexpr std::array<CopModelDef, 3> kVcpdOfficerModels = {{
    {0x8DD19707AD86545DULL, "vcpd_officer_m"},
    {0xBD638A89425A3A0EULL, "vcpd_officer_f"},
    {0x3544D53F5E91B166ULL, "vcpd_patrol_m"},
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

constexpr uint32_t kWeaponAddReason           = 0xE5191663u;
constexpr uint32_t kDefaultSlotHash           = 0xA1212100u;
constexpr uint64_t kModelRiotVan              = 0x0BB9FDEFC4BDE3DBULL;
constexpr uint32_t kRelZombieBuiltin          = 0x00F2BFE2u;
constexpr uint32_t kRelPlayer                 = 0x6F0783F5u;
constexpr uint32_t kRelCop                    = 0xA49E591Cu;
constexpr uint32_t kRelLaw                    = 0x11CA4541u;
constexpr uint32_t kRelMilitary               = 0xAD7B8C13u;
constexpr uint32_t kRelPrisoner               = 0x7EA26372u;
constexpr uint32_t kRelMission2               = 0x80401068u;
constexpr uint32_t kRelNoneSentinel           = 0x252FF97Du;
constexpr uint32_t kWeaponUnarmed             = 0xA2719263u;
constexpr uint32_t kWeatherThunder            = 0xB677829Fu;
constexpr uint32_t kWeatherFog                = 0xD61BDE01u;

// Binary-verified GTA VI 1.0.2.1 ePedConfigFlags, eAcquaintanceType, eCombatAttributes & eCombatFloats
constexpr int32_t kPcfDisableMelee              = 25;  // 0x19 PCF_DisableMelee
constexpr int32_t kPcfCanAttackFriendly         = 33;  // 0x21 PCF_CanAttackFriendly (false = never attack teammates)
constexpr int32_t kPcfPreventAllMeleeTaunts     = 42;  // 0x2A PCF_PreventAllMeleeTaunts
constexpr int32_t kPcfShouldChargeNow           = 86;  // 0x56 PCF_ShouldChargeNow
constexpr int32_t kPcfForceMeleeDamage          = 145; // 0x91 PCF_ForceMeleeDamage
constexpr int32_t kPcfInfiniteStamina           = 540; // 0x21C PCF_InfiniteStamina
constexpr int32_t kPcfDisableTalk               = 634; // 0x27A PCF_DisableTalk

constexpr uint8_t kAcqRespect                   = 1u;  // 1 = Respect (0 is Invalid in RAGE!)
constexpr uint8_t kAcqHate                      = 5u;

constexpr int32_t kCombatAttrAlwaysFight        = 7;   // 0x07 AlwaysFight
constexpr int32_t kCombatAttrAlwaysFlee         = 8;   // 0x08 AlwaysFlee
constexpr int32_t kCombatAttrCanCharge          = 16;  // 0x10 CanCharge
constexpr int32_t kCombatAttrDisableFlee        = 43;  // 0x2B DisableFleeFromCombat
constexpr int32_t kCombatAttrLeaveVehicles      = 75;  // 0x4B LeaveVehicles
constexpr int32_t kCombatAttrPermitChargeArea   = 80;  // 0x50 PermitChargeBeyondDefensiveArea
constexpr int32_t kCombatAttrPreferMelee        = 85;  // 0x55 PreferMelee
constexpr int32_t kCombatAttrUseInfiniteClips   = 107; // 0x6B UseInfiniteClips
constexpr int32_t kCombatAttrUseVehicle         = 115; // 0x73 UseVehicle

constexpr int32_t kCombatFloatFightProficiency  = 20;
constexpr int32_t kCombatFloatMinDistToTarget   = 44;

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
constexpr uint64_t CLEAR_PLAYER_WANTED_LEVEL             = 0x6D738559B1B46693ULL;
constexpr uint64_t SET_DISABLE_PLAYER_WANTED_LEVEL       = 0xC6E004E4798B2EC7ULL;
constexpr uint64_t SET_POLICE_IGNORE_PLAYER              = 0x3CDC5451252F7504ULL;

constexpr uint64_t DOES_ENTITY_EXIST                     = 0xD1F0E9882BD42914ULL;
constexpr uint64_t GET_ENTITY_COORDS                     = 0x6C660BB25792A0F9ULL;
constexpr uint64_t GET_ENTITY_FORWARD_VECTOR             = 0xA44F6468DBED263FULL;
constexpr uint64_t GET_ENTITY_HEADING                    = 0x91D0AAF83DCF226AULL;
constexpr uint64_t GET_ENTITY_SPEED                      = 0x5ACC207E04945AEFULL;
constexpr uint64_t SET_ENTITY_HEALTH                     = 0x742054EA53D89812ULL;
constexpr uint64_t RESET_ENTITY_ALPHA                    = 0xB88626548BB4610BULL;
constexpr uint64_t SET_ENTITY_AS_MISSION_ENTITY          = 0xF7D1A79123E63D77ULL;
constexpr uint64_t DELETE_ENTITY                         = 0x42E65B68B32C7387ULL;

constexpr uint64_t REQUEST_MODEL                         = 0x9DB903CF05D701C5ULL;
constexpr uint64_t HAS_MODEL_LOADED                      = 0x622A2E49ED7C4747ULL;
constexpr uint64_t SET_MODEL_AS_NO_LONGER_NEEDED         = 0xD742B065B5269106ULL;

constexpr uint64_t SET_CREATE_RANDOM_COPS                = 0xFDB2AC92EFD1974DULL;
constexpr uint64_t IS_PED_DEAD_OR_DYING                  = 0x7736AFC7CCE82124ULL;
constexpr uint64_t GET_VEHICLE_PED_IS_USING              = 0xE5D157829F6B52FEULL; // Verified (Ped, bool) -> Vehicle
constexpr uint64_t SET_PED_INTO_VEHICLE                  = 0x61E3F9C208A4F29DULL;
constexpr uint64_t IS_PED_IN_COMBAT                      = 0x9959D871B7A60E03ULL;
constexpr uint64_t IS_PED_FLEEING                        = 0xC7E07B7D44331FF4ULL;
constexpr uint64_t IS_PED_USING_ACTION_MODE              = 0x2F7A08BAFF18CB97ULL;
constexpr uint64_t IS_PED_PERFORMING_MELEE_ACTION        = 0x0667F0282335E6E2ULL; // (Ped) -> bool
constexpr uint64_t GET_MELEE_TARGET_FOR_PED              = 0xED6802C6E75C1611ULL; // (Ped) -> Ped
constexpr uint64_t CLEAR_PED_BLOOD_DAMAGE                = 0x5A5BA7E8701DD98AULL; // (Ped) -> void (decal pool recycle)
constexpr uint64_t IS_PED_BLOODY                         = 0xE63EAC6E775AA9B4ULL; // (Ped) -> bool
constexpr uint64_t RESURRECT_PED                         = 0x74639FCA8E43717CULL; // (Ped) -> void
constexpr uint64_t REVIVE_INJURED_PED                    = 0x773266317275327CULL; // (Ped) -> void
constexpr uint64_t REVIVE_DYING_PED                      = 0x645D354421E46E97ULL; // (Ped) -> void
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

// Binary-verified 1.0.2.1 TASK natives
constexpr uint64_t TASK_COMBAT_PED                       = 0xF8453B7B0E991B7BULL;
constexpr uint64_t TASK_FLEE_PED                         = 0x9202831602BAE8A5ULL;
constexpr uint64_t TASK_VEHICLE_DRIVE_TO_COORD           = 0x9A6288581D5D55D0ULL;
constexpr uint64_t TASK_FOLLOW_TO_OFFSET_OF_ENTITY       = 0xCA847381CFB51BD1ULL;
constexpr uint64_t TASK_SET_PED_DESIRED_MOVE_BLEND_RATIO = 0x8E96ED3AE167D537ULL;
constexpr uint64_t TASK_IS_PED_SPRINTING                 = 0xD3F03E97A81BA832ULL;
constexpr uint64_t TASK_START_SCENARIO_IN_PLACE_HASH     = 0xEDD6EAB0ADB4ABC9ULL;

constexpr uint64_t IS_PED_ARMED                          = 0xF5C1568E3496F097ULL;
constexpr uint64_t REMOVE_ALL_PED_WEAPONS_OF_CATEGORY    = 0xB6BD7F776A5B4AECULL;
constexpr uint64_t SET_CURRENT_PED_WEAPON                = 0xAB6883F352096D4DULL;
constexpr uint64_t REFILL_AMMO_CURRENT_WEAPON            = 0x543FAA0BF5D54848ULL;

constexpr uint64_t SET_VEHICLE_SIREN                     = 0xBF8DB1700AE93DC1ULL;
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
constexpr uint64_t AUDIO_SET_POLICE_REPORTING_ENABLED    = 0x363CA2A4A1B8B6E3ULL;
constexpr uint64_t AUDIO_SET_AMBIENT_REPORTS_DISABLED    = 0x1AED1E50F066E3A8ULL;
constexpr uint64_t AUDIO_QUEUE_LAW_REPORT_WITNESS        = 0xF625BBF071B1E61DULL;
constexpr uint64_t AUDIO_SET_SPEECH_DISABLED_FOR_PED     = 0xEF70C8D858ADD389ULL;
constexpr uint64_t AUDIO_STOP_PED_SPEAKING               = 0xAADF1C2C629B28BFULL;
constexpr uint64_t AUDIO_PLAY_PAIN                       = 0xFC75A31343651E99ULL;
constexpr uint64_t EVENT_ADD_SHOCKING_EVENT_AT_POS       = 0xF64ADA162607BAABULL;
} // namespace nat

// Dynamically resolved verified 1.0.2.1 & VISE 0.3.2 built-in natives
uint64_t g_hash_vise_show_hint          = 0;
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

// Session-wide cache of the richest human VfxPedDamageEvents pack hashes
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
// 2. Host Logging, VISE 0.3.2 Native HUD Hints & C ABI 1.1 NativeCall Wrapper
// ============================================================================

const vise_host_api_v1* g_host = nullptr;
vise_handle_t           g_tick_handle{0, 0};
bool                    g_has_natives = false;
uintptr_t               g_game_base   = 0;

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

    [[nodiscard]] uint64_t ret_u64() const noexcept { return ctx.returns[0]; }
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
// 3. POD-Only SEH Helpers (Model ID, CWeaponInventory Arm, Factory, Gore, Pools)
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
        if ((model_id & 0x3FFFFFu) == 0x3FFFFFu) {
            get_id(hash64, &model_id, 1u);
        }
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

                struct Attempt {
                    uint32_t mode;
                    size_t   hash_off;
                    uint32_t target_inv_id;
                    uint8_t  bypass;
                };
                const Attempt attempts[5] = {
                    {1u, 0x64u, inv_id, 0u},
                    {2u, 0x64u, 0u,     0u},
                    {3u, 0x64u, inv_id, 1u},
                    {4u, 0x64u, 0u,     1u},
                    {5u, 0x60u, inv_id, 0u},
                };

                InvZeroCallback zero_cb{};
                const uint32_t one = 1u;
                const uint32_t two = 2u;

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
            uint64_t cb1[8]{};
            uint64_t cb2[8]{};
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
                                if (!dup_local && local_count < 8) {
                                    local_hashes[local_count++] = h;
                                }
                                bool dup_cache = false;
                                for (int j = 0; j < g_cached_gore_count; ++j) {
                                    if (g_cached_gore_packs[j] == h) { dup_cache = true; break; }
                                }
                                if (!dup_cache && g_cached_gore_count < 8) {
                                    g_cached_gore_packs[g_cached_gore_count++] = h;
                                }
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
            if (idx < 300u) {
                z_grp = ptr; z_hash = h; z_idx = idx;
                break;
            }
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

                if (h == kRelMission2 || h == kRelPrisoner) {
                    z_grp = ptr; z_hash = h; z_idx = idx;
                    break;
                }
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
enum class PedSpawnRole { CloseWave = 0, CrowdOutbreak = 1, CopResponder = 2 };
enum class ZombieOrigin { Crowd = 0, Wave = 1, Conv = 2, Infected = 3, Reanim = 4 };
enum class VehStage { Idle, Streaming, WaitingPool };
enum class WorldMode { Normal = 0, StormyPandemic = 1, GhostTown = 2 };
enum class FearMode {
    Natural911Only = 0,
    FleeAnd911     = 1,
    MassPanic100   = 2,
};

const char* fear_mode_name(FearMode m) noexcept {
    switch (m) {
        case FearMode::Natural911Only: return "0: NATURAL AI + 911 PHONE WITNESSES ONLY";
        case FearMode::FleeAnd911:     return "1: PANIC 80 pct + 911 PHONE WITNESSES";
        case FearMode::MassPanic100:   return "2: MASS PANIC 100 pct + 911 PHONE WITNESSES";
    }
    return "Unknown";
}

const char* response_level_name(int lvl) noexcept {
    switch (lvl) {
        case 0: return "0: OFF (Ambient Cops Only)";
        case 1: return "1: TIER 1 (1 VCPD Unit)";
        case 2: return "2: TIER 2 (2 VCPD Units)";
        case 3: return "3: TIER 3 (SWAT / 2 Units Fast)";
        case 4: return "4: TIER 4 (Heavy / 3 Units)";
        case 5: return "5: TIER 5 (Lockdown / 3 Units Rapid)";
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
    bool         has_gore_applied     = false; // Managed by GPU decal pool budget
    int          gore_refresh_stage   = 0;     // 2 -> 1.2s pass, 1 -> 2.6s pass, 0 -> done
    float        gore_reapply_timer   = 0.0f;
    float        sprint_rate          = 1.28f;
    float        task_refresh_timer   = 0.0f;
    float        queue_stall_timer    = 0.0f;  // Detects turn-based melee waiting ring
    float        queue_break_cooldown = 0.0f;
    float        flank_rush_timer     = 0.0f;  // Active flank bull-rush window
    float        downed_stall_timer   = 0.0f;
    float        next_groan_timer     = 3.0f;
};

struct PendingInfection {
    ScrGuid  handle{};
    uint32_t ecs_handle      = 0;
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
};

struct TrackedCop {
    ScrGuid     handle{};
    ScrGuid     assigned_veh{};
    ScrGuid     current_target{};
    Vec3        drive_dest{};
    uint32_t    weapon_hash   = 0u;
    const char* weapon_name   = "";
    uint32_t    grant_mode    = 0u;
    int         equip_retries = 8;
    float       drive_timer   = 0.0f;
    bool        is_driver     = false;
    bool        en_route      = false;
    bool        armed         = false;
    bool        equipped_live = false;
};

struct PersistentCorpse {
    ScrGuid handle{};
    bool    has_gore = true;
};

struct QueuedPedItem {
    PedSpawnRole role       = PedSpawnRole::CloseWave;
    uint64_t     model_hash = 0;
    uint32_t     model_id   = 0;
    const char*  name       = "";
    Vec3         pos{};
    Vec3         look_at{};
    ScrGuid      target_veh{};
    int32_t      seat_index = -1;
    Vec3         drive_dest{};
    bool         requested  = false;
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
    std::vector<uint32_t> snap;
};

struct LivingHuman {
    ScrGuid  guid;
    uint32_t ecs;
    Vec3     pos;
};

bool                         g_world_ready            = false;
float                        g_ready_timer            = 0.0f;
float                        g_session_time           = 0.0f;
float                        g_pe_retry_timer         = 0.0f;
int                          g_pe_retry_count         = 0;
bool                         g_has_prev_player_pos    = false;
Vec3                         g_prev_player_pos{};

bool                         g_ambient_horde_on       = false;                  // '-'
bool                         g_outbreak_on            = false;                  // F1
FearMode                     g_fear_mode              = FearMode::FleeAnd911;   // F3
bool                         g_cop_duty               = false;                  // F9
WorldMode                    g_world_mode             = WorldMode::Normal;      // ]
size_t                       g_horde_preset_idx       = 0u;                     // '9' key: 0=10 [default]
int                          g_response_level         = 1;                      // '0' key: 1=Tier 1 [default]..5 -> 0=OFF
bool                         g_factions_ready         = false;
bool                         g_law_dispatch_armed     = false;
uint32_t                     g_zombie_rel_group       = 0;
uint32_t                     g_rel_pairs_armed        = 0;
uint32_t                     g_rng_state              = 0x6D2B79F5u;
float                        g_ambient_timer          = 0.0f;
float                        g_wave_cooldown          = 10.0f;
float                        g_brain_timer            = 0.0f;
int                          g_brain_tick_counter     = 0;
float                        g_weapon_lock_timer      = 0.0f;
float                        g_infection_timer        = 0.0f;
float                        g_gore_budget_timer      = 0.0f;
float                        g_cop_tick_timer         = 0.0f;
float                        g_law_dispatch_cooldown  = 0.0f;
float                        g_911_global_cooldown    = 0.0f;
float                        g_groan_global_cooldown  = 0.0f;
uint32_t                     g_flee_scan_cursor       = 0;
int                          g_total_converted        = 0;
int                          g_total_wave_spawn       = 0;
int                          g_total_ambient_spawn    = 0;
int                          g_total_bite_turns       = 0;
int                          g_total_reanims          = 0;
int                          g_total_queue_breaks     = 0;
int                          g_total_gore_recycled    = 0;
int                          g_last_gore_live_count   = 0;
int                          g_last_gore_corpse_count = 0;
int                          g_total_rel_fixes        = 0;
int                          g_total_groans           = 0;
int                          g_total_peds_destroyed   = 0;
int                          g_total_vans_deleted     = 0;
int                          g_total_weapons_stripped = 0;
int                          g_total_911_calls        = 0;
int                          g_total_drivein_units    = 0;
int                          g_total_cops_spawned     = 0;
int                          g_skipped_mission        = 0;
int                          g_total_retargets        = 0;
int                          g_total_flee_orders      = 0;
int                          g_total_driver_panics    = 0;
int                          g_total_brave_kept       = 0;
int                          g_total_riots            = 0;
bool                         g_offline_logged         = false;

std::vector<TrackedZombie>                    g_zombies;
std::vector<PendingInfection>                 g_incubating;
std::vector<PendingReanimation>               g_reanimating;
std::vector<TrackedCop>                       g_dispatched_cops;
std::vector<ScrGuid>                          g_dispatched_vans;
std::vector<PersistentCorpse>                 g_dead_direct_peds;
std::vector<LivingHuman>                      g_cached_humans;
std::unordered_set<GuidKey, GuidKeyHash>      g_ever_zombie_keys; // Permanently blocks zombie resurrection
std::unordered_set<uint32_t>                  g_ever_zombie_ecs;
std::unordered_map<uint32_t, float>           g_flee_next_check;
std::unordered_map<uint32_t, int32_t>         g_civ_baseline_hp;
UnifiedPedSpawner                             g_ped_spawner{};
PendingVehSpawn                               g_veh_spawn{};

bool g_prev_minus = false, g_prev_eq = false, g_prev_nine = false, g_prev_zero = false, g_prev_del = false;
bool g_prev_f1 = false, g_prev_f3 = false, g_prev_f9 = false, g_prev_f12 = false;
bool g_prev_lbr = false, g_prev_rbr = false, g_prev_bsl = false;

const HordeCapPreset& active_horde_preset() noexcept {
    return kHordePresets[g_horde_preset_idx % kHordePresets.size()];
}

bool key_just_pressed(int vk, bool& prev) noexcept {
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
    if (h.valid() && g_ever_zombie_keys.find(GuidKey{h.lo, h.hi}) != g_ever_zombie_keys.end()) {
        return true;
    }
    if (ecs != 0u && g_ever_zombie_ecs.find(ecs) != g_ever_zombie_ecs.end()) {
        return true;
    }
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
    return (used * 100u) < (cap * 90u);
}

// ============================================================================
// 5. Gameplay, Decal-Recycling, Resurrection, PATH & Cleanup Helpers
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

bool is_ped_using_action_mode(ScrGuid h) noexcept {
    if (!h.valid()) return false;
    NativeCall c;
    c.push_handle(h);
    return c.invoke(nat::IS_PED_USING_ACTION_MODE) && c.ret_bool();
}

bool is_ped_sprinting(ScrGuid h) noexcept {
    if (!h.valid()) return false;
    NativeCall c;
    c.push_handle(h);
    return c.invoke(nat::TASK_IS_PED_SPRINTING) && c.ret_bool();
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
    if (!h.valid()) return;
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

// Binary-verified GTA VI 1.0.2.1 vehicle lookup (from vise-menu 0.3.2 trainer.cpp:1108)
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

bool is_ped_armed_any(ScrGuid h) noexcept {
    NativeCall c;
    c.push_handle(h);
    c.push_i32(7);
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
        eq.push_handle(ped);
        eq.push_u32(wep_hash);
        eq.push_bool(true);
        eq.push_i32(0);
        eq.push_bool(false);
        eq.push_bool(false);
        eq.push_i32(4);
        (void)eq.invoke(nat::SET_CURRENT_PED_WEAPON);
    }
    {
        NativeCall rf;
        rf.push_handle(ped);
        (void)rf.invoke(nat::REFILL_AMMO_CURRENT_WEAPON);
    }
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

void lock_zombie_faction(ScrGuid ped) noexcept {
    if (!ped.valid() || g_zombie_rel_group == 0u) return;
    {
        NativeCall def;
        def.push_handle(ped);
        def.push_u32(g_zombie_rel_group);
        (void)def.invoke(nat::SET_PED_RELATIONSHIP_GROUP_DEFAULT);
    }
    {
        NativeCall cur;
        cur.push_handle(ped);
        cur.push_u32(g_zombie_rel_group);
        (void)cur.invoke(nat::SET_PED_RELATIONSHIP_GROUP_HASH);
    }
}

void mute_zombie_human_speech(ScrGuid ped) noexcept {
    if (!ped.valid()) return;
    set_ped_config_flag_safe(ped, kPcfPreventAllMeleeTaunts, true);
    set_ped_config_flag_safe(ped, kPcfDisableTalk,           true);
    {
        NativeCall sp;
        sp.push_handle(ped);
        sp.push_bool(true);
        (void)sp.invoke(nat::AUDIO_SET_SPEECH_DISABLED_FOR_PED);
    }
    {
        NativeCall st;
        st.push_handle(ped);
        st.push_bool(true);
        (void)st.invoke(nat::AUDIO_STOP_PED_SPEAKING);
    }
}

void play_zombie_groan(ScrGuid ped) noexcept {
    if (!ped.valid()) return;
    const int32_t pain_id = kGroanPainIds[static_cast<size_t>(next_rng()) % kGroanPainIds.size()];
    NativeCall c;
    c.push_handle(ped);
    c.push_i32(pain_id);
    c.push_f32(0.0f);
    c.push_bool(true);
    if (c.invoke(nat::AUDIO_PLAY_PAIN)) {
        ++g_total_groans;
    }
}

// Attempts native 1.0.2.1 in-place revival for injured/dying/dead civilian peds
bool try_revive_ped_in_place(ScrGuid ped) noexcept {
    if (!ped.valid() || !does_entity_exist(ped)) return false;
    { NativeCall r; r.push_handle(ped); (void)r.invoke(nat::REVIVE_INJURED_PED); }
    { NativeCall r; r.push_handle(ped); (void)r.invoke(nat::REVIVE_DYING_PED); }
    if (is_ped_dead(ped)) {
        NativeCall r; r.push_handle(ped);
        (void)r.invoke(nat::RESURRECT_PED);
    }
    set_entity_health_safe(ped, 200);
    return !is_ped_dead(ped) && get_entity_health(ped) > 50;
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
        claim.push_handle(aligned);
        claim.push_bool(true);
        claim.push_bool(true);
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
    g_ever_zombie_keys.clear();
    g_ever_zombie_ecs.clear();

    for (const auto& cop : g_dispatched_cops) {
        if (destroy_direct_ped(player_ped, cop.handle)) ++c_cleared;
    }
    g_dispatched_cops.clear();

    for (const auto& dead : g_dead_direct_peds) {
        if (destroy_direct_ped(player_ped, dead.handle)) ++d_cleared;
    }
    g_dead_direct_peds.clear();

    for (const auto& van : g_dispatched_vans) {
        if (!van.equals(player_veh) && delete_vehicle_safe(van)) ++v_cleared;
    }
    g_dispatched_vans.clear();

    g_ped_spawner.queue.clear();
    g_ped_spawner.index = 0;
    g_ped_spawner.stage = PedSpawnStage::Idle;
    g_flee_next_check.clear();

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
    if (probe_ground_z(pos, &gz)) {
        pos.z = gz + 0.3f;
    } else {
        pos.z = fallback_z + 0.35f;
    }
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

bool is_dispatched_cop(ScrGuid ped) noexcept {
    for (const auto& c : g_dispatched_cops) {
        if (c.handle.equals(ped)) return true;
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
        if (d2 < best_d2) {
            best_d2 = d2;
            best = h;
        }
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
        if (d2 < best_d2) {
            best_d2 = d2;
            best = z.handle;
        }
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
        NativeCall inv;
        inv.push_handle(ped);
        inv.push_bool(false);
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

    { NativeCall c; c.push_handle(ped); c.push_i32(0); (void)c.invoke(nat::SET_PED_COMBAT_ABILITY); }
    { NativeCall c; c.push_handle(ped); c.push_bool(true); (void)c.invoke(nat::SET_PED_KEEP_TASK); }
    { NativeCall c; c.push_handle(ped); c.push_f32(1.0f); (void)c.invoke(nat::SET_OUTFIT_DIRT_LEVEL); }

    if (apply_gore_now) {
        (void)stamp_zombie_gore_and_dirt(ped, 0u, nullptr);
    }

    if (!is_direct_spawned) {
        clear_ped_tasks_soft(ped);
    }

    bool closing_far = true;
    if (initial_victim.valid() && does_entity_exist(initial_victim)) {
        const float d2 = dist_sq(get_entity_coords(ped), get_entity_coords(initial_victim));
        closing_far = (d2 > (kSprintBoostCutoffDist * kSprintBoostCutoffDist));
        order_ped_combat(ped, initial_victim);
    }
    apply_zombie_locomotion_frame(ped, sprint_rate, closing_far);
}

// ============================================================================
// 6. Unified Paced Direct Engine Spawner (100% Human Infected + VCPD Patrols)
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
}

uint32_t find_loaded_cop_model_id() noexcept {
    if (g_game_base == 0) return 0u;
    std::array<uintptr_t, 512> cpeds{};
    std::array<uint32_t, 512>  ecs_ids{};
    const uint32_t live_n = seh_collect_live_peds(g_game_base, cpeds.data(), ecs_ids.data(), 512u);
    for (uint32_t i = 0; i < live_n; ++i) {
        ScrGuid h{};
        if (!seh_entity_to_guid(g_game_base, cpeds[i], &h)) continue;
        if (!does_entity_exist(h) || is_ped_dead(h)) continue;
        const uint32_t rel = get_ped_rel_group(h);
        if (rel == kRelCop || rel == kRelLaw) {
            const uint32_t mid = seh_read_cped_model_id(cpeds[i]);
            if (mid != 0u) return mid;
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
        if (rel == kRelCop || rel == kRelLaw || rel == kRelMilitary || rel == g_zombie_rel_group) continue;

        const uint32_t mid = seh_read_cped_model_id(cpeds[i]);
        if (mid == 0u) continue;
        if (std::find(out.begin(), out.end(), mid) != out.end()) continue;
        out.push_back(mid);
    }
    return out;
}

void enqueue_ped_spawn(QueuedPedItem item) {
    if (g_ped_spawner.queue.size() >= 20u) return;
    if (item.model_hash != 0u) {
        NativeCall loaded; loaded.push_u64(item.model_hash);
        if (!(loaded.invoke(nat::HAS_MODEL_LOADED) && loaded.ret_bool())) {
            NativeCall req; req.push_u64(item.model_hash);
            (void)req.invoke(nat::REQUEST_MODEL);
            item.requested = true;
        }
    }
    const bool was_idle = (g_ped_spawner.stage == PedSpawnStage::Idle);
    g_ped_spawner.queue.push_back(item);
    if (was_idle) {
        g_ped_spawner.index = 0;
        g_ped_spawner.timer = 0.0f;
        g_ped_spawner.stage = PedSpawnStage::Streaming;
    }
}

bool find_civilian_outbreak_pocket(ScrGuid player_ped, Vec3 ppos,
                                   float move_dx, float move_dy, float player_speed,
                                   Vec3* out_center) noexcept {
    if (g_game_base == 0) return false;

    std::array<uintptr_t, 512> cpeds{};
    std::array<uint32_t, 512>  ecs_ids{};
    const uint32_t live_n = seh_collect_live_peds(g_game_base, cpeds.data(), ecs_ids.data(), 512u);

    struct CivPoint {
        Vec3  pos;
        float dist;
    };
    std::vector<CivPoint> civs;
    civs.reserve(96);

    for (uint32_t i = 0; i < live_n; ++i) {
        ScrGuid h{};
        if (!seh_entity_to_guid(g_game_base, cpeds[i], &h)) continue;
        if (h.equals(player_ped) || is_already_zombie(h) || is_dispatched_cop(h)) continue;
        if (!does_entity_exist(h) || is_ped_dead(h) || is_ped_in_any_vehicle(h)) continue;
        if (!is_ped_human(h)) continue;

        const Vec3 cp = get_entity_coords(h);
        const float d2 = dist_sq(cp, ppos);
        if (d2 < (34.0f * 34.0f) || d2 > (110.0f * 110.0f)) continue;
        if (std::fabs(cp.z - ppos.z) > 8.0f) continue;

        bool near_existing_z = false;
        for (const auto& z : g_zombies) {
            if (does_entity_exist(z.handle) && dist_sq(get_entity_coords(z.handle), cp) < (16.0f * 16.0f)) {
                near_existing_z = true;
                break;
            }
        }
        if (near_existing_z) continue;

        civs.push_back(CivPoint{cp, std::sqrt(d2)});
    }

    if (civs.empty()) return false;

    const bool moving = (player_speed >= 4.0f && (move_dx * move_dx + move_dy * move_dy) > 0.25f);
    const Vec3 fwd = get_entity_forward(player_ped);
    const float flen = std::max(std::sqrt(fwd.x * fwd.x + fwd.y * fwd.y), 0.001f);
    const float dir_x = moving ? move_dx : (fwd.x / flen);
    const float dir_y = moving ? move_dy : (fwd.y / flen);

    int best_score = -999;
    size_t best_idx = civs.size();

    for (size_t i = 0; i < civs.size(); ++i) {
        int neigh = 0;
        for (size_t j = 0; j < civs.size(); ++j) {
            if (i != j && dist_sq(civs[i].pos, civs[j].pos) <= (20.0f * 20.0f)) {
                ++neigh;
            }
        }
        int score = std::min(neigh, 5) * 8 + static_cast<int>(next_rng() % 7u);

        if (civs[i].dist <= 75.0f)      score += 35;
        else if (civs[i].dist <= 92.0f) score += 12;
        else                            score -= 15;

        const float dx = civs[i].pos.x - ppos.x;
        const float dy = civs[i].pos.y - ppos.y;
        const float dot = dx * dir_x + dy * dir_y;
        if (dot > 0.0f) score += 20;
        else            score -= 8;

        if (score > best_score) {
            best_score = score;
            best_idx = i;
        }
    }

    if (best_idx < civs.size()) {
        *out_center = civs[best_idx].pos;
        return true;
    }
    return false;
}

void queue_crowd_outbreak_pocket(ScrGuid player_ped, Vec3 ppos,
                                 float move_dx, float move_dy, float player_speed) {
    const auto& preset = active_horde_preset();
    if (g_ped_spawner.stage != PedSpawnStage::Idle) return;
    if (g_zombies.size() >= preset.max_active || !has_ped_pool_headroom()) return;

    Vec3 crowd_center{};
    if (!find_civilian_outbreak_pocket(player_ped, ppos, move_dx, move_dy, player_speed, &crowd_center)) {
        return;
    }

    const std::vector<uint32_t> human_mids = collect_loaded_civilian_model_ids(player_ped, 8u);
    if (human_mids.empty()) return;

    ensure_factions(player_ped);

    const int span = std::max(1, preset.pocket_max - preset.pocket_min + 1);
    const int want = preset.pocket_min + static_cast<int>(next_rng() % static_cast<uint32_t>(span));
    const int count = static_cast<int>(std::min<size_t>(
        static_cast<size_t>(want), preset.max_active - g_zombies.size()));

    for (int i = 0; i < count; ++i) {
        const uint32_t mid = human_mids[static_cast<size_t>(i) % human_mids.size()];

        const float angle = next_rng_01() * 6.2831853f;
        const float radius = 5.0f + next_rng_01() * 6.5f;
        Vec3 target{};
        target.x = crowd_center.x + std::cos(angle) * radius;
        target.y = crowd_center.y + std::sin(angle) * radius;
        target.z = crowd_center.z;

        float gz = crowd_center.z;
        if (probe_ground_z(target, &gz)) {
            if (std::fabs(gz - crowd_center.z) > 4.0f) continue;
            target.z = gz + 0.3f;
        } else {
            target.z = crowd_center.z + 0.35f;
        }

        if (dist_sq(target, ppos) < (30.0f * 30.0f)) continue;

        enqueue_ped_spawn(QueuedPedItem{
            PedSpawnRole::CrowdOutbreak, 0ULL, mid, "infected_local",
            target, crowd_center, ScrGuid{}, -1, Vec3{}, false});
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
        log_fmt(VISE_LOG_WARN, "[=] Active infected cap reached (%zu/%zu); press 9 to raise cap or Delete to clear",
                g_zombies.size(), preset.max_active);
        show_hud_hint_fmt("INFECTED WAVE", 3.0f, "Cap reached (%zu/%zu). Press 9 to raise cap or Delete to clear.",
                          g_zombies.size(), preset.max_active);
        return;
    }

    if (!has_ped_pool_headroom()) {
        log_fmt(VISE_LOG_WARN, "[=] Ped pool above 82 pct headroom; skipping spawn");
        return;
    }

    const std::vector<uint32_t> human_mids = collect_loaded_civilian_model_ids(player_ped, 8u);
    if (human_mids.empty()) {
        log_fmt(VISE_LOG_WARN, "[=] No loaded civilian archetypes nearby; move onto a populated street");
        show_hud_hint_fmt("INFECTED WAVE", 3.0f, "No local civilian models loaded yet — move to a populated street.");
        return;
    }

    ensure_factions(player_ped);

    const Vec3 fwd = get_entity_forward(player_ped);
    const float flen = std::max(std::sqrt(fwd.x * fwd.x + fwd.y * fwd.y), 0.001f);
    const float fx = fwd.x / flen;
    const float fy = fwd.y / flen;
    const float rx = fy;
    const float ry = -fx;

    const int count = static_cast<int>(std::min<size_t>(6u, preset.max_active - g_zombies.size()));
    for (int i = 0; i < count; ++i) {
        const float denom = static_cast<float>(std::max(count - 1, 1));
        const float angle = (count == 1) ? 0.0f : (-0.85f + static_cast<float>(i) * (1.7f / denom));
        const float dist  = 8.5f + static_cast<float>(i % 3) * 2.0f;
        const float ca = std::cos(angle);
        const float sa = std::sin(angle);

        Vec3 target{};
        target.x = ppos.x + (fx * ca + rx * sa) * dist;
        target.y = ppos.y + (fy * ca + ry * sa) * dist;
        target.z = ppos.z;
        target = snap_to_ground(target, ppos.z);

        const uint32_t mid = human_mids[static_cast<size_t>(i) % human_mids.size()];
        enqueue_ped_spawn(QueuedPedItem{
            PedSpawnRole::CloseWave, 0ULL, mid, "infected_human",
            target, ppos, ScrGuid{}, -1, Vec3{}, false});
    }

    log_fmt(VISE_LOG_INFO, "[=] Spawning %d Sprinting Human Infected (8.5..12.5m ahead)...", count);
    show_hud_hint_fmt("INFECTED WAVE", 3.5f, "Spawning %d sprinting infected locals ahead.", count);
}

Mat44 make_facing_matrix(Vec3 pos, Vec3 look_at) noexcept {
    float dx = look_at.x - pos.x;
    float dy = look_at.y - pos.y;
    const float len = std::sqrt(dx * dx + dy * dy);
    if (len > 0.001f) {
        dx /= len;
        dy /= len;
    } else {
        dx = 0.0f;
        dy = 1.0f;
    }
    const float rx = dy;
    const float ry = -dx;
    return Mat44{{
        rx,    ry,    0.0f,  0.0f,
        dx,    dy,    0.0f,  0.0f,
        0.0f,  0.0f,  1.0f,  0.0f,
        pos.x, pos.y, pos.z, 0.0f,
    }};
}

Mat44 make_heading_matrix(Vec3 pos, float heading_rad) noexcept {
    const float fx = -std::sin(heading_rad);
    const float fy =  std::cos(heading_rad);
    const float rx =  fy;
    const float ry = -fx;
    return Mat44{{
        rx,    ry,    0.0f,  0.0f,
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
    g_ped_spawner.timer += dt;

    const auto& preset = active_horde_preset();
    if (g_ped_spawner.stage == PedSpawnStage::Pacing) {
        if (g_ped_spawner.timer < preset.spawn_pace_sec) return;
        g_ped_spawner.timer = 0.0f;
        g_ped_spawner.stage = PedSpawnStage::Streaming;
    }

    auto& item = g_ped_spawner.queue[g_ped_spawner.index];
    uint64_t use_hash = item.model_hash;
    uint32_t use_mid  = item.model_id;
    const char* use_name = item.name;
    bool model_ready = (use_hash == 0u && use_mid != 0u);

    if (!model_ready && use_hash != 0u) {
        NativeCall loaded; loaded.push_u64(use_hash);
        if (loaded.invoke(nat::HAS_MODEL_LOADED) && loaded.ret_bool()) {
            model_ready = true;
        } else if (g_ped_spawner.timer > 0.75f && item.role == PedSpawnRole::CopResponder) {
            for (const auto& alt : kVcpdOfficerModels) {
                NativeCall alt_l; alt_l.push_u64(alt.hash);
                if (alt_l.invoke(nat::HAS_MODEL_LOADED) && alt_l.ret_bool()) {
                    use_hash = alt.hash;
                    use_name = alt.name;
                    model_ready = true;
                    break;
                }
            }
            if (!model_ready && g_ped_spawner.timer > 1.50f) {
                const uint32_t ambient_cop_mid = find_loaded_cop_model_id();
                if (ambient_cop_mid != 0u) {
                    use_hash = 0ULL;
                    use_mid  = ambient_cop_mid;
                    use_name = "vcpd_ambient";
                    model_ready = true;
                }
            }
        }
    }

    if (model_ready) {
        if (use_mid == 0u && use_hash != 0ULL) {
            use_mid = seh_resolve_model_id_any(g_game_base, use_hash);
        }

        const bool skip_pool_full = !has_ped_pool_headroom() ||
                                    use_mid == 0u ||
                                    (item.role == PedSpawnRole::CopResponder && g_dispatched_cops.size() >= kMaxDispatchedCops) ||
                                    (item.role != PedSpawnRole::CopResponder && g_zombies.size() >= preset.max_active);

        if (!skip_pool_full) {
            const Mat44 mat = make_facing_matrix(item.pos, item.look_at);
            DirectPedResult res{};
            if (seh_create_ped_direct(g_game_base, use_mid, &mat, &res) && does_entity_exist(res.guid)) {
                const Vec3 actual = get_entity_coords(res.guid);
                if (item.role == PedSpawnRole::CopResponder) {
                    { NativeCall r; r.push_handle(res.guid); r.push_u32(kRelCop); (void)r.invoke(nat::SET_PED_RELATIONSHIP_GROUP_DEFAULT); }
                    { NativeCall r; r.push_handle(res.guid); r.push_u32(kRelCop); (void)r.invoke(nat::SET_PED_RELATIONSHIP_GROUP_HASH); }
                    set_entity_health_safe(res.guid, 200);
                    { NativeCall c; c.push_handle(res.guid); c.push_i32(kCombatAttrAlwaysFight);      c.push_bool(true); (void)c.invoke(nat::SET_PED_COMBAT_ATTRIBUTES); }
                    { NativeCall c; c.push_handle(res.guid); c.push_i32(kCombatAttrDisableFlee);      c.push_bool(true); (void)c.invoke(nat::SET_PED_COMBAT_ATTRIBUTES); }
                    { NativeCall c; c.push_handle(res.guid); c.push_i32(kCombatAttrLeaveVehicles);    c.push_bool(true); (void)c.invoke(nat::SET_PED_COMBAT_ATTRIBUTES); }
                    { NativeCall c; c.push_handle(res.guid); c.push_i32(kCombatAttrUseInfiniteClips); c.push_bool(true); (void)c.invoke(nat::SET_PED_COMBAT_ATTRIBUTES); }
                    { NativeCall c; c.push_handle(res.guid); c.push_i32(kCombatAttrUseVehicle);       c.push_bool(true); (void)c.invoke(nat::SET_PED_COMBAT_ATTRIBUTES); }
                    { NativeCall c; c.push_handle(res.guid); c.push_i32(2); (void)c.invoke(nat::SET_PED_COMBAT_ABILITY); }
                    { NativeCall c; c.push_handle(res.guid); c.push_bool(true); (void)c.invoke(nat::SET_PED_KEEP_TASK); }
                    if (g_hash_set_drops_weapons != 0) {
                        NativeCall dr; dr.push_handle(res.guid); dr.push_bool(false);
                        (void)dr.invoke(g_hash_set_drops_weapons);
                    }

                    const auto& wep = kVcpdWeapons[static_cast<size_t>(g_total_cops_spawned) % kVcpdWeapons.size()];
                    uint32_t grant_mode = 0u;
                    const bool armed = seh_arm_ped_with_weapon(g_game_base, res.cped, wep.hash, &grant_mode);
                    equip_and_refill_firearm(res.guid, wep.hash);
                    const bool live_firearm = is_ped_armed_firearm(res.guid);
                    ++g_total_cops_spawned;

                    bool seated = false;
                    const bool is_driver = (item.seat_index == -1);
                    if (item.target_veh.valid() && does_entity_exist(item.target_veh)) {
                        NativeCall seat;
                        seat.push_handle(res.guid);
                        seat.push_handle(item.target_veh);
                        seat.push_i32(item.seat_index);
                        if (seat.invoke(nat::SET_PED_INTO_VEHICLE)) {
                            seated = is_ped_in_any_vehicle(res.guid);
                        }
                        if (seated && is_driver) {
                            NativeCall drv;
                            drv.push_handle(res.guid);
                            drv.push_handle(item.target_veh);
                            drv.push_vec3(item.drive_dest);
                            drv.push_f32(24.0f);
                            drv.push_i32(0);
                            drv.push_u64(0ULL);
                            drv.push_i32(786492);
                            drv.push_f32(18.0f);
                            drv.push_f32(10.0f);
                            (void)drv.invoke(nat::TASK_VEHICLE_DRIVE_TO_COORD);
                        }
                    }

                    ScrGuid nearest_z{};
                    if (!seated) {
                        nearest_z = find_nearest_zombie_for_cop(actual, 120.0f);
                        if (nearest_z.valid()) order_ped_combat(res.guid, nearest_z);
                    }

                    g_dispatched_cops.push_back(TrackedCop{
                        res.guid, item.target_veh, nearest_z, item.drive_dest,
                        wep.hash, wep.name, grant_mode, live_firearm ? 0 : 8,
                        0.0f, is_driver, seated, armed, live_firearm});
                    if (res.ecs_id != 0u) g_flee_next_check[res.ecs_id] = g_session_time + 9999.0f;

                    log_fmt(VISE_LOG_INFO,
                            "[VCPD-PATROL] '%s' %s (dist=%.1fm, wep=%s mode=%u armed=%s, cops=%zu/%zu)",
                            use_name, seated ? (is_driver ? "DRIVING IN" : "PASSENGER") : "ON FOOT",
                            std::sqrt(dist_sq(actual, ppos)), wep.name, grant_mode,
                            armed ? "Y" : "N", g_dispatched_cops.size(), kMaxDispatchedCops);
                } else {
                    const bool is_ambient = (item.role == PedSpawnRole::CrowdOutbreak);
                    const float d_player = std::sqrt(dist_sq(actual, ppos));
                    const bool apply_gore_now = (!is_ambient || d_player <= kGoreApplyRadius);
                    const float sprint_rate = 1.24f + next_rng_01() * 0.10f;
                    const ScrGuid victim = find_nearest_civilian_victim(
                        player_ped, res.guid, actual, 55.0f, !is_ambient);
                    configure_zombie(res.guid, victim, true, sprint_rate, false);

                    int gore_packs = 0;
                    bool gore_ok = false;
                    if (apply_gore_now) {
                        gore_ok = stamp_zombie_gore_and_dirt(res.guid, res.cped, &gore_packs);
                    }

                    mark_ever_zombie(res.guid, res.ecs_id);

                    const float init_groan = 1.5f + next_rng_01() * 4.0f;
                    g_zombies.push_back(TrackedZombie{
                        res.guid, res.ecs_id, victim,
                        is_ambient ? ZombieOrigin::Crowd : ZombieOrigin::Wave,
                        true, is_ambient, false, true,
                        gore_ok, apply_gore_now ? 2 : 0, apply_gore_now ? 1.2f : 0.0f,
                        sprint_rate, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, init_groan});
                    if (res.ecs_id != 0u) g_flee_next_check[res.ecs_id] = g_session_time + 9999.0f;

                    if (is_ambient) {
                        ++g_total_ambient_spawn;
                        log_fmt(VISE_LOG_INFO,
                                "[HOOK PASS] [-] [CROWD] Human Infected #%d (mid=0x%X dist=%.1fm gore=%d active=%zu/%zu) target=%s",
                                g_total_ambient_spawn, use_mid, d_player,
                                gore_packs, g_zombies.size(), preset.max_active,
                                victim.valid() ? "CIV_CROWD" : "WANDER");
                    } else {
                        ++g_total_wave_spawn;
                        log_fmt(VISE_LOG_INFO,
                                "[HOOK PASS] [=] [WAVE] Human Infected #%d (mid=0x%X dist=%.1fm gore=%d active=%zu/%zu)",
                                g_total_wave_spawn, use_mid, d_player,
                                gore_packs, g_zombies.size(), preset.max_active);
                    }
                }
            } else {
                log_fmt(VISE_LOG_WARN, "[SPAWN] seh_create_ped_direct failed for '%s' (mid=0x%X)",
                        use_name, use_mid);
            }
        }

        ++g_ped_spawner.index;
        g_ped_spawner.timer = 0.0f;
        if (g_ped_spawner.index < g_ped_spawner.queue.size()) {
            g_ped_spawner.stage = PedSpawnStage::Pacing;
        } else {
            g_ped_spawner.queue.clear();
            g_ped_spawner.index = 0;
            g_ped_spawner.stage = PedSpawnStage::Idle;
        }
    } else {
        if (!item.requested && use_hash != 0u) {
            NativeCall req; req.push_u64(use_hash);
            (void)req.invoke(nat::REQUEST_MODEL);
            item.requested = true;
        }
        if (g_ped_spawner.timer > 5.0f) {
            log_fmt(VISE_LOG_WARN, "[SPAWN] Model '%s' timed out loading", use_name);
            ++g_ped_spawner.index;
            g_ped_spawner.timer = 0.0f;
            if (g_ped_spawner.index >= g_ped_spawner.queue.size()) {
                g_ped_spawner.queue.clear();
                g_ped_spawner.index = 0;
                g_ped_spawner.stage = PedSpawnStage::Idle;
            }
        }
    }
}

// ============================================================================
// 7. GPU Decal Pool Budget, Reanimation, Queue-Breaker & Native-Path Brain
// ============================================================================

void tick_gore_decal_budget(Vec3 ppos) noexcept {
    if (g_game_base == 0u) return;

    struct DistEntry {
        size_t idx;
        float  d2;
    };

    // 1. Live infected decal budget: keep closest <=18 within 48m bloody; clear >58m or over-budget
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

    // 2. Persistent corpse decal budget: keep closest <=8 within 24m bloody; recycle distant corpse decals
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

    // First recycle distant/corpse decals to guarantee free GPU decal slots
    for (auto& c : g_dead_direct_peds) {
        if (c.has_gore && does_entity_exist(c.handle)) {
            clear_ped_blood_damage(c.handle);
            c.has_gore = false;
            ++g_total_gore_recycled;
        }
    }

    struct DistEntry {
        size_t idx;
        float  d2;
    };
    std::vector<DistEntry> order;
    order.reserve(g_zombies.size());
    for (size_t i = 0; i < g_zombies.size(); ++i) {
        if (!does_entity_exist(g_zombies[i].handle) || is_ped_dead(g_zombies[i].handle)) continue;
        order.push_back(DistEntry{i, dist_sq(get_entity_coords(g_zombies[i].handle), ppos)});
    }
    std::sort(order.begin(), order.end(),
              [](const DistEntry& a, const DistEntry& b) { return a.d2 < b.d2; });

    int zombies_hit = 0;
    int total_packs = 0;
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
    for (auto& z : g_zombies) {
        if (!does_entity_exist(z.handle) || is_ped_dead(z.handle)) continue;
        if (is_ped_armed_any(z.handle)) {
            enforce_zombie_unarmed(z.handle);
            ++g_total_weapons_stripped;
            if (z.current_target.valid() && does_entity_exist(z.current_target) &&
                !is_ped_dead(z.current_target) && !is_already_zombie(z.current_target)) {
                order_ped_combat(z.handle, z.current_target);
            }
            log_fmt(VISE_LOG_INFO, "[WEAPON-LOCK] Stripped ground-grabbed weapon from infected #%d",
                    g_total_weapons_stripped);
        }
    }
}

// Contagious Bite Spread + Dead/Severely-Wounded Civilian Reanimation (Strictly Zero Zombie Resurrection)
void tick_contagious_infection(ScrGuid player_ped, Vec3 ppos, float step_dt) {
    const auto& preset = active_horde_preset();
    const size_t hard_cap = preset.max_active + kInfectionOverflowBuffer;

    // 1. Advance living bite-incubation timers
    for (auto it = g_incubating.begin(); it != g_incubating.end();) {
        if (!does_entity_exist(it->handle) || is_ped_dead(it->handle) ||
            is_already_zombie(it->handle) || is_ped_in_any_vehicle(it->handle) ||
            was_ever_zombie(it->handle, it->ecs_handle)) {
            it = g_incubating.erase(it);
            continue;
        }
        const int32_t hp = get_entity_health(it->handle);
        if (hp <= 15) {
            it = g_incubating.erase(it);
            continue;
        }

        it->incubation_left -= step_dt;
        if (it->incubation_left <= 0.0f) {
            if (g_zombies.size() < hard_cap) {
                const Vec3 pos = get_entity_coords(it->handle);
                const float d_player = std::sqrt(dist_sq(pos, ppos));
                const bool apply_gore = (d_player <= kGoreApplyRadius);
                const float sprint_rate = 1.24f + next_rng_01() * 0.10f;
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
                    sprint_rate, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 4.0f + next_rng_01() * 4.0f});
                if (it->ecs_handle != 0u) g_flee_next_check[it->ecs_handle] = g_session_time + 9999.0f;
                ++g_total_bite_turns;

                log_fmt(VISE_LOG_INFO,
                        "[INFECTED] Bitten %s #%d TURNED! (dist=%.1fm, active=%zu/%zu, rel=0x%08X)",
                        it->was_cop ? "COP" : "civilian", g_total_bite_turns,
                        d_player, g_zombies.size(), preset.max_active,
                        get_ped_rel_group(it->handle));
            }
            it = g_incubating.erase(it);
            continue;
        }
        ++it;
    }

    // 2. Advance dead/severely-wounded civilian reanimation timers
    for (auto it = g_reanimating.begin(); it != g_reanimating.end();) {
        if (!does_entity_exist(it->handle) || is_already_zombie(it->handle) ||
            was_ever_zombie(it->handle, it->ecs_handle) || is_ped_in_any_vehicle(it->handle)) {
            it = g_reanimating.erase(it);
            continue;
        }

        it->reanim_left -= step_dt;
        if (it->reanim_left <= 0.0f) {
            if (g_zombies.size() < hard_cap) {
                const Vec3 pos = get_entity_coords(it->handle);
                const float hdg = get_entity_heading_rad(it->handle);
                const float d_player = std::sqrt(dist_sq(pos, ppos));
                const bool apply_gore = (d_player <= kGoreApplyRadius);
                const float sprint_rate = 1.24f + next_rng_01() * 0.10f;

                // Always lock the original corpse/ped so it can NEVER be reanimated twice
                mark_ever_zombie(it->handle, it->ecs_handle);

                const bool revived_in_place = try_revive_ped_in_place(it->handle);
                if (revived_in_place) {
                    const ScrGuid victim = find_nearest_civilian_victim(player_ped, it->handle, pos, 55.0f, true);
                    configure_zombie(it->handle, victim, false, sprint_rate, apply_gore);
                    if (d_player <= kGroanAudibleRange && g_groan_global_cooldown <= 0.0f) {
                        play_zombie_groan(it->handle);
                        g_groan_global_cooldown = kGlobalGroanCooldownSec;
                    }
                    g_zombies.push_back(TrackedZombie{
                        it->handle, it->ecs_handle, victim,
                        ZombieOrigin::Reanim, false, true, false, true,
                        apply_gore, apply_gore ? 2 : 0, apply_gore ? 1.2f : 0.0f,
                        sprint_rate, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 3.0f + next_rng_01() * 4.0f});
                    if (it->ecs_handle != 0u) g_flee_next_check[it->ecs_handle] = g_session_time + 9999.0f;
                    ++g_total_reanims;

                    log_fmt(VISE_LOG_INFO,
                            "[REANIM] %s %s rose IN-PLACE #%d (dist=%.1fm, active=%zu/%zu)",
                            it->was_dead ? "Dead" : "Downed", it->was_cop ? "COP" : "civilian",
                            g_total_reanims, d_player, g_zombies.size(), preset.max_active);
                } else if (it->model_id != 0u && has_ped_pool_headroom()) {
                    // Fallback when engine finalized death on corpse: seamless same-model risen swap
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
                            sprint_rate, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 3.0f + next_rng_01() * 4.0f});
                        if (res.ecs_id != 0u) g_flee_next_check[res.ecs_id] = g_session_time + 9999.0f;
                        ++g_total_reanims;

                        log_fmt(VISE_LOG_INFO,
                                "[REANIM] Dead %s corpse rose via SWAP #%d (mid=0x%X dist=%.1fm gore=%d active=%zu/%zu)",
                                it->was_cop ? "COP" : "civilian", g_total_reanims, it->model_id,
                                d_player, gp, g_zombies.size(), preset.max_active);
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

    // 3. Scan living nearby humans for fresh zombie bites
    if (!g_cached_humans.empty() && g_incubating.size() < 8u) {
        for (const auto& h : g_cached_humans) {
            if (h.ecs == 0u || is_already_zombie(h.guid) || is_already_incubating(h.guid) ||
                is_already_reanimating(h.guid) || is_dispatched_cop(h.guid) ||
                was_ever_zombie(h.guid, h.ecs)) {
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
                if (dist_sq(cpos, z_pos[zi]) <= (4.0f * 4.0f)) {
                    bitten = true;
                    break;
                }
            }
            if (bitten) {
                const uint32_t rel = get_ped_rel_group(h.guid);
                const bool is_cop = (rel == kRelCop || rel == kRelLaw || rel == kRelMilitary);
                const float delay = 4.0f + next_rng_01() * 4.5f;
                g_incubating.push_back(PendingInfection{h.guid, h.ecs, delay, is_cop});
                base_it->second = hp;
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
                was_ever_zombie(h, ecs_ids[i])) {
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
                if (dist_sq(cpos, z_pos[zi]) <= prox_r2) {
                    zombie_near = true;
                    break;
                }
            }
            if (!zombie_near) continue;

            const uint32_t rel = get_ped_rel_group(h);
            const bool is_cop = (rel == kRelCop || rel == kRelLaw || rel == kRelMilitary);
            const uint32_t mid = seh_read_cped_model_id(cpeds[i]);
            const float delay = 3.5f + next_rng_01() * 3.5f;
            g_reanimating.push_back(PendingReanimation{h, ecs_ids[i], mid, delay, dead_now, is_cop});
        }
    }

    if (g_civ_baseline_hp.size() > 1024u) g_civ_baseline_hp.clear();
}

void tick_dispatched_cops_arrival_and_weapons(float step_dt) noexcept {
    if (g_dispatched_cops.empty() || g_game_base == 0u) return;

    for (auto& cop : g_dispatched_cops) {
        if (!does_entity_exist(cop.handle) || is_ped_dead(cop.handle)) continue;

        if (cop.en_route) {
            cop.drive_timer += step_dt;
            const Vec3 cpos = get_entity_coords(cop.handle);
            const ScrGuid nz = find_nearest_zombie_for_cop(cpos, 90.0f);
            const bool near_zombie = nz.valid() && (dist_sq(cpos, get_entity_coords(nz)) <= (28.0f * 28.0f));
            const bool near_dest   = dist_sq(cpos, cop.drive_dest) <= (24.0f * 24.0f);
            const bool left_van    = !is_ped_in_any_vehicle(cop.handle);

            if (near_zombie || near_dest || left_van || cop.drive_timer >= 14.0f) {
                cop.en_route = false;
                { NativeCall c; c.push_handle(cop.handle); c.push_i32(kCombatAttrUseVehicle); c.push_bool(false); (void)c.invoke(nat::SET_PED_COMBAT_ATTRIBUTES); }
                const uintptr_t cped = seh_find_cped_by_guid(g_game_base, cop.handle, nullptr);
                if (cped != 0u) seh_equip_ped_weapon_direct(g_game_base, cped, cop.weapon_hash);
                equip_and_refill_firearm(cop.handle, cop.weapon_hash);
                if (nz.valid()) {
                    cop.current_target = nz;
                    order_ped_combat(cop.handle, nz);
                }
                if (cop.is_driver) {
                    log_fmt(VISE_LOG_INFO, "[VCPD-PATROL] Riot unit arrived on scene & bailing out to engage!");
                }
            }
        }

        if (!cop.en_route && !cop.equipped_live && cop.equip_retries > 0) {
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
                        log_fmt(VISE_LOG_INFO, "[VCPD-PATROL] Officer weapon '%s' live & loaded!", cop.weapon_name);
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

        // Staggered flank offsets so multiple infected converge from all sides simultaneously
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

            // Two-stage post-stream gore/dirt refresh (1.2s and 2.6s) so heavy metaped streaming never wipes blood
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
            if (z.queue_break_cooldown > 0.0f) {
                z.queue_break_cooldown = std::max(0.0f, z.queue_break_cooldown - step_dt);
            }
            if (z.flank_rush_timer > 0.0f) {
                z.flank_rush_timer = std::max(0.0f, z.flank_rush_timer - step_dt);
            }

            const ScrGuid live_melee_target = get_melee_target_for_ped(z.handle);
            const bool hitting_teammate = live_melee_target.valid() && is_already_zombie(live_melee_target);
            const bool target_turned    = z.current_target.valid() && is_already_zombie(z.current_target);
            bool target_invalid = !z.current_target.valid() ||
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
                    if (d2 < best_civ_d2) {
                        best_civ_d2 = d2;
                        closest_civ = h.guid;
                    }
                }

                ScrGuid chosen = closest_civ;
                if (!z.is_ambient_outbreak) {
                    if (player_alive_on_foot && player_d2 < best_civ_d2 && player_d2 <= (45.0f * 45.0f)) {
                        chosen = player_ped;
                    }
                } else {
                    if (player_alive_on_foot && player_d2 <= (14.0f * 14.0f) && player_d2 < best_civ_d2) {
                        chosen = player_ped;
                    }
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
                            if (chosen_d2 < (7.0f * 7.0f) && (chosen_d2 + 25.0f) < cur_d2) {
                                switch_target = true;
                            }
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

            // Simultaneous Swarm Melee Queue-Breaker:
            // Detect zombies parked in RAGE's turn-based punch ring (1.8..11m, slow, not swinging)
            const bool swinging = is_ped_performing_melee_action(z.handle);
            const bool in_queue_ring = (cur_d2 >= (kQueueRingMinDist * kQueueRingMinDist) &&
                                        cur_d2 <= (kQueueRingMaxDist * kQueueRingMaxDist));
            if (in_queue_ring && !swinging && cur_spd < 1.15f && z.flank_rush_timer <= 0.0f) {
                z.queue_stall_timer += step_dt;
            } else {
                z.queue_stall_timer = 0.0f;
            }

            if (z.flank_rush_timer > 0.0f) {
                // Finished flank bull-rush or reached contact -> dive straight into strike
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
                    // Already at contact range: reset combat backoff so zombie strikes immediately
                    clear_ped_tasks_soft(z.handle);
                    set_ped_config_flag_safe(z.handle, kPcfShouldChargeNow, true);
                    order_ped_combat(z.handle, z.current_target);
                } else {
                    // Parked in outer ring: bull-rush onto a staggered flank offset around target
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

    if (full_retarget_tick && !g_dispatched_cops.empty() && !g_zombies.empty()) {
        for (auto& cop : g_dispatched_cops) {
            if (cop.en_route) continue;
            if (!does_entity_exist(cop.handle) || is_ped_dead(cop.handle)) continue;
            const Vec3 cpos = get_entity_coords(cop.handle);
            const ScrGuid nearest_z = find_nearest_zombie_for_cop(cpos, 95.0f);
            if (!nearest_z.valid()) continue;

            const bool target_gone = !cop.current_target.valid() ||
                                     !does_entity_exist(cop.current_target) ||
                                     is_ped_dead(cop.current_target);
            if (target_gone || !is_ped_in_combat(cop.handle, cop.current_target)) {
                cop.current_target = nearest_z;
                order_ped_combat(cop.handle, nearest_z);
            }
        }
    }
}

// ============================================================================
// 8. Manual/Auto VCPD Dispatch ('0' = 1..5, 0=OFF), 911 Phone & Traffic Panic (F3)
// ============================================================================

bool pick_road_node_for_dispatch(Vec3 ppos, Vec3 target_pos, Vec3* out_pos, float* out_heading_rad) noexcept {
    for (int attempt = 0; attempt < 8; ++attempt) {
        const float ang = next_rng_01() * 2.0f * kPi;
        const float r   = 65.0f + next_rng_01() * 38.0f;
        Vec3 probe{};
        probe.x = target_pos.x + std::cos(ang) * r;
        probe.y = target_pos.y + std::sin(ang) * r;
        probe.z = target_pos.z;

        Vec3 node_pos{};
        float node_hdg = 0.0f;
        if (path_closest_vehicle_node_rad(probe, &node_pos, &node_hdg)) {
            const float dz = std::fabs(node_pos.z - target_pos.z);
            const float dp2 = dist_sq(node_pos, ppos);
            const float dt2 = dist_sq(node_pos, target_pos);
            if (dz <= 12.0f && dp2 >= (42.0f * 42.0f) && dp2 <= (135.0f * 135.0f) &&
                dt2 >= (45.0f * 45.0f) && dt2 <= (125.0f * 125.0f)) {
                const float fx = -std::sin(node_hdg);
                const float fy =  std::cos(node_hdg);
                const float to_x = target_pos.x - node_pos.x;
                const float to_y = target_pos.y - node_pos.y;
                if ((fx * to_x + fy * to_y) < 0.0f) {
                    node_hdg += kPi;
                    if (node_hdg > 2.0f * kPi) node_hdg -= 2.0f * kPi;
                }
                *out_pos = node_pos;
                *out_heading_rad = node_hdg;
                return true;
            }
        }
    }

    for (int attempt = 0; attempt < 6; ++attempt) {
        const float ang = next_rng_01() * 2.0f * kPi;
        const float r   = 55.0f + next_rng_01() * 30.0f;
        Vec3 cand{};
        cand.x = target_pos.x + std::cos(ang) * r;
        cand.y = target_pos.y + std::sin(ang) * r;
        cand.z = target_pos.z;
        const float dp2 = dist_sq(cand, ppos);
        if (dp2 < (38.0f * 38.0f) || dp2 > (120.0f * 120.0f)) continue;
        float gz = target_pos.z;
        if (probe_ground_z(cand, &gz) && std::fabs(gz - target_pos.z) <= 8.0f) {
            cand.z = gz + 0.35f;
            *out_pos = cand;
            *out_heading_rad = std::atan2(-(target_pos.x - cand.x), target_pos.y - cand.y);
            return true;
        }
    }
    return false;
}

void dispatch_vcpd_for_response_level(Vec3 ppos, Vec3 anchor_pos, bool forced) noexcept {
    if (g_response_level <= 0 || g_game_base == 0 || g_zombies.empty()) return;
    if (!forced && g_law_dispatch_cooldown > 0.0f) return;
    if (!has_ped_pool_headroom()) return;

    ScrGuid lead_zombie{};
    Vec3    lead_pos{};
    float   best_d2 = 120.0f * 120.0f;
    for (const auto& z : g_zombies) {
        if (!does_entity_exist(z.handle) || is_ped_dead(z.handle)) continue;
        const Vec3 zp = get_entity_coords(z.handle);
        const float d2 = dist_sq(zp, anchor_pos);
        if (d2 < best_d2) {
            best_d2 = d2;
            lead_zombie = z.handle;
            lead_pos = zp;
        }
    }
    if (!lead_zombie.valid()) return;

    const int lvl = std::clamp(g_response_level, 1, 5);
    const size_t tier_van_cap = (lvl == 1) ? 1u : ((lvl <= 3) ? 2u : kMaxDispatchedVans);
    const size_t tier_cop_cap = (lvl == 1) ? 2u : ((lvl <= 3) ? 4u : kMaxDispatchedCops);
    const float  tier_cd      = (lvl <= 2) ? 26.0f : ((lvl == 3) ? 20.0f : ((lvl == 4) ? 16.0f : 12.0f));

    if (!forced && g_dispatched_cops.size() >= tier_cop_cap) return;

    Vec3 road_pos{};
    float road_hdg = 0.0f;
    if (!pick_road_node_for_dispatch(ppos, lead_pos, &road_pos, &road_hdg)) return;

    g_law_dispatch_cooldown = tier_cd;

    const int want_cops = static_cast<int>(std::min<size_t>(2u, kMaxDispatchedCops - g_dispatched_cops.size()));
    if (want_cops <= 0) return;

    if (g_veh_spawn.stage == VehStage::Idle &&
        g_dispatched_vans.size() < tier_van_cap &&
        has_veh_pool_headroom()) {
        g_veh_spawn.model       = kModelRiotVan;
        g_veh_spawn.pos         = road_pos;
        g_veh_spawn.heading     = road_hdg;
        g_veh_spawn.timer       = 0.0f;
        g_veh_spawn.is_dispatch = true;
        g_veh_spawn.drive_dest  = lead_pos;
        g_veh_spawn.want_cops   = want_cops;
        g_veh_spawn.stage       = VehStage::Streaming;

        NativeCall req; req.push_u64(kModelRiotVan);
        (void)req.invoke(nat::REQUEST_MODEL);
        ++g_total_drivein_units;

        log_fmt(VISE_LOG_INFO,
                "[VCPD-PATROL] Tier %d Road-Driving Unit #%d rolling in from %.1fm (%d armed officers)!",
                lvl, g_total_drivein_units, std::sqrt(dist_sq(road_pos, ppos)), want_cops);
        return;
    }

    for (int i = 0; i < want_cops; ++i) {
        const auto& cop_def = kVcpdOfficerModels[(static_cast<size_t>(g_total_drivein_units + i)) % kVcpdOfficerModels.size()];
        Vec3 off_pos = road_pos;
        off_pos.x += (i == 0) ? 2.2f : -2.2f;
        off_pos = snap_to_ground(off_pos, road_pos.z);
        enqueue_ped_spawn(QueuedPedItem{
            PedSpawnRole::CopResponder, cop_def.hash, 0u, cop_def.name,
            off_pos, lead_pos, ScrGuid{}, -1, lead_pos, false});
    }
}

void trigger_witness_911_call(Vec3 ppos, ScrGuid witness, Vec3 fallback_zpos) noexcept {
    if (g_911_global_cooldown > 0.0f) return;
    g_911_global_cooldown = kGlobal911CooldownSec;

    Vec3 report_pos = fallback_zpos;
    float best_player_d2 = 55.0f * 55.0f;
    for (const auto& z : g_zombies) {
        if (!does_entity_exist(z.handle) || is_ped_dead(z.handle)) continue;
        const Vec3 zp = get_entity_coords(z.handle);
        const float d2 = dist_sq(zp, ppos);
        if (d2 < best_player_d2) {
            best_player_d2 = d2;
            report_pos = zp;
        }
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
        dispatch_vcpd_for_response_level(ppos, report_pos, false);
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
        if (civ.equals(player_ped) || is_already_zombie(civ) || is_dispatched_cop(civ)) {
            g_flee_next_check[ecs] = g_session_time + 30.0f;
            continue;
        }
        if (!does_entity_exist(civ) || is_ped_dead(civ)) continue;

        if (is_mission_entity(civ) || !is_ped_human(civ)) {
            g_flee_next_check[ecs] = g_session_time + 30.0f;
            continue;
        }

        const uint32_t rel_grp = get_ped_rel_group(civ);
        if (rel_grp == g_zombie_rel_group || rel_grp == kRelCop ||
            rel_grp == kRelLaw || rel_grp == kRelMilitary) {
            g_flee_next_check[ecs] = g_session_time + 30.0f;
            continue;
        }

        const Vec3 cpos = get_entity_coords(civ);
        size_t nearest_z = z_n;
        float best_d2 = fear_r2;
        for (size_t zi = 0; zi < z_n; ++zi) {
            const float d2 = dist_sq(cpos, z_pos[zi]);
            if (d2 < best_d2) {
                best_d2 = d2;
                nearest_z = zi;
            }
        }
        if (nearest_z == z_n) continue;

        // 1. Peds inside vehicles (verified GET_VEHICLE_PED_IS_USING): keep inside & floor it away!
        const ScrGuid veh = get_vehicle_ped_is_using(civ);
        if (veh.valid()) {
            g_flee_next_check[ecs] = g_session_time + 22.0f;
            if (!natural_only && !veh.equals(player_veh) && !is_mission_entity(veh) &&
                best_d2 <= (38.0f * 38.0f)) {
                const Vec3 fwd = get_entity_forward(veh);
                Vec3 escape_pos{};
                escape_pos.x = cpos.x + fwd.x * 180.0f;
                escape_pos.y = cpos.y + fwd.y * 180.0f;
                escape_pos.z = cpos.z;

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
                if (drv.invoke(nat::TASK_VEHICLE_DRIVE_TO_COORD)) {
                    ++g_total_driver_panics;
                }
            }
            continue;
        }

        if (is_ped_ragdoll(civ)) {
            g_flee_next_check[ecs] = g_session_time + 2.0f;
            continue;
        }

        // 2. Armed on-foot civilians fight; unarmed civilians always flee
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
            trigger_witness_911_call(ppos, civ, z_pos[nearest_z]);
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
        if (fl.invoke(nat::TASK_FLEE_PED)) {
            ++g_total_flee_orders;
        }
    }

    if (g_flee_next_check.size() > 1024u) g_flee_next_check.clear();
}

// ============================================================================
// 9. 90m Street Converter (F1), Riot Van Spawner ([ & Patrols), World Modes & Diag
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

    std::vector<PedCandidate> all_on_foot;
    std::vector<PedCandidate> outer_ring;
    std::vector<PedCandidate> inner_ring;
    all_on_foot.reserve(64);
    outer_ring.reserve(48);
    inner_ring.reserve(16);

    for (uint32_t i = 0; i < live_n; ++i) {
        ScrGuid ped{};
        if (!seh_entity_to_guid(g_game_base, cpeds[i], &ped)) continue;
        if (ped.equals(player_ped) || is_already_zombie(ped) || is_dispatched_cop(ped)) continue;
        if (!does_entity_exist(ped) || is_ped_dead(ped)) continue;
        if (is_ped_in_any_vehicle(ped) || !is_ped_human(ped) || is_ped_ragdoll(ped)) continue;

        if (is_mission_entity(ped)) {
            ++g_skipped_mission;
            continue;
        }

        const Vec3 pos = get_entity_coords(ped);
        const float d2 = dist_sq(pos, ppos);
        if (d2 < (3.0f * 3.0f) || d2 > (90.0f * 90.0f)) continue;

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
            if (vd2 < best_v2) {
                best_v2 = vd2;
                victim = other.guid;
            }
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
            sprint_rate, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 2.0f + next_rng_01() * 4.0f});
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
        log_fmt(VISE_LOG_WARN, "[F1] 0 killable on-foot civilians within 90m (livePool=%u, skippedMission=%d)",
                live_n, g_skipped_mission);
    }
    return converted;
}

void request_riot_van(ScrGuid player_ped, Vec3 ppos) {
    if (g_veh_spawn.stage != VehStage::Idle || g_game_base == 0) return;
    if (!has_veh_pool_headroom()) {
        log_fmt(VISE_LOG_WARN, "[[] VehPool above 90 pct headroom; skipping Riot Van spawn");
        show_hud_hint_fmt("RIOT VAN", 3.0f, "Vehicle pool above 90 pct; try again on a quieter street.");
        return;
    }
    const Vec3 fwd = get_entity_forward(player_ped);
    Vec3 target{};
    target.x = ppos.x + fwd.x * 8.0f;
    target.y = ppos.y + fwd.y * 8.0f;
    target.z = ppos.z;
    target = snap_to_ground(target, ppos.z);

    g_veh_spawn.model       = kModelRiotVan;
    g_veh_spawn.pos         = target;
    g_veh_spawn.heading     = get_entity_heading_rad(player_ped);
    g_veh_spawn.timer       = 0.0f;
    g_veh_spawn.is_dispatch = false;
    g_veh_spawn.want_cops   = 0;
    g_veh_spawn.stage       = VehStage::Streaming;

    NativeCall req; req.push_u64(kModelRiotVan);
    (void)req.invoke(nat::REQUEST_MODEL);
    log_fmt(VISE_LOG_INFO, "[[] Streaming personal Police Riot Van 8m ahead...");
    show_hud_hint_fmt("RIOT VAN", 3.0f, "Spawning Police Riot Van ahead...");
}

void tick_veh_spawner(float dt) {
    if (g_veh_spawn.stage == VehStage::Idle) return;
    g_veh_spawn.timer += dt;

    if (g_veh_spawn.stage == VehStage::Streaming) {
        NativeCall loaded; loaded.push_u64(g_veh_spawn.model);
        if (loaded.invoke(nat::HAS_MODEL_LOADED) && loaded.ret_bool()) {
            if (!snapshot_pool_vec(kRvaRawVehiclePool, g_veh_spawn.snap)) {
                g_veh_spawn.stage = VehStage::Idle;
                return;
            }
            VehicleCreateRequest req{};
            req.model            = g_veh_spawn.model;
            req.position         = g_veh_spawn.pos;
            req.heading          = g_veh_spawn.heading;
            req.flags[0x02]      = 1;
            req.flags[0x0D]      = 1;
            req.placement_radius = 3.0f;
            req.mod_capacity     = 9;
            req.mods             = req.inline_mods;

            if (seh_submit_vehicle_create(g_game_base, &req)) {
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
                        g_dispatched_vans.push_back(veh);
                        const Vec3 vpos = get_entity_coords(veh);
                        for (int i = 0; i < g_veh_spawn.want_cops && i < 2; ++i) {
                            const auto& cop_def = kVcpdOfficerModels[(static_cast<size_t>(g_total_drivein_units + i)) % kVcpdOfficerModels.size()];
                            Vec3 off_pos = vpos;
                            off_pos.x += (i == 0) ? 2.5f : -2.5f;
                            off_pos.z += 0.3f;
                            enqueue_ped_spawn(QueuedPedItem{
                                PedSpawnRole::CopResponder, cop_def.hash, 0u, cop_def.name,
                                off_pos, g_veh_spawn.drive_dest, veh, (i == 0) ? -1 : 0,
                                g_veh_spawn.drive_dest, false});
                        }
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
}

void dump_diagnostics(ScrGuid player_ped) noexcept {
    const auto& preset = active_horde_preset();
    const Vec3 pos = get_entity_coords(player_ped);
    uint32_t ped_cap = 0, ped_used = 0, veh_cap = 0, veh_used = 0;
    (void)seh_read_pool_stats(g_game_base, kRvaRawPedPool, &ped_cap, &ped_used);
    (void)seh_read_pool_stats(g_game_base, kRvaRawVehiclePool, &veh_cap, &veh_used);

    log_fmt(VISE_LOG_INFO, "=== ZOMBIE PROTO DIAGNOSTICS v0.5.6 (F12) ===");
    log_fmt(VISE_LOG_INFO, "PedPool=%u/%u VehPool=%u/%u | PlayerSpd=%.2fm/s | HordeCap(9)=%s | Response(0)=%s",
            ped_used, ped_cap, veh_used, veh_cap, get_entity_speed(player_ped),
            preset.label, response_level_name(g_response_level));
    log_fmt(VISE_LOG_INFO, "Active=%zu/%zu Incub=%zu ReanimQ=%zu BiteTurns=%d Reanims=%d QueueBreaks=%d | GoreActive=%d+%d Recyc=%d",
            g_zombies.size(), preset.max_active, g_incubating.size(), g_reanimating.size(),
            g_total_bite_turns, g_total_reanims, g_total_queue_breaks,
            g_last_gore_live_count, g_last_gore_corpse_count, g_total_gore_recycled);
    log_fmt(VISE_LOG_INFO, "DriverPanics=%d FleeOrders=%d Groans=%d Corpses=%zu/%zu EverZ=%zu | 911=%d",
            g_total_driver_panics, g_total_flee_orders, g_total_groans,
            g_dead_direct_peds.size(), kMaxPersistentCorpses, g_ever_zombie_keys.size(), g_total_911_calls);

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
        log_fmt(VISE_LOG_INFO, "  VCPD[%zu] dist=%.1fm state=%s wep=%s mode=%u armed=%s live=%s",
                i, std::sqrt(dist_sq(cp, pos)), c.en_route ? "DRIVING" : "COMBAT",
                c.weapon_name, c.grant_mode, c.armed ? "Y" : "N",
                is_ped_armed_firearm(c.handle) ? "Y" : "N");
    }

    show_hud_hint_fmt("DIAGNOSTICS (F12)", 3.5f,
                      "Active %zu/%zu | Reanims %d | QBreaks %d | Drivers %d | Gore %d+%d",
                      g_zombies.size(), preset.max_active, g_total_reanims, g_total_queue_breaks,
                      g_total_driver_panics, g_last_gore_live_count, g_last_gore_corpse_count);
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
        if (ft.invoke(nat::GET_FRAME_TIME) && ft.ret_f32() > 0.0f && ft.ret_f32() < 0.5f) {
            dt = ft.ret_f32();
        }
    }
    dt = std::clamp(dt, 0.001f, 0.25f);
    g_session_time += dt;
    if (g_law_dispatch_cooldown > 0.0f) {
        g_law_dispatch_cooldown = std::max(0.0f, g_law_dispatch_cooldown - dt);
    }
    if (g_911_global_cooldown > 0.0f) {
        g_911_global_cooldown = std::max(0.0f, g_911_global_cooldown - dt);
    }
    if (g_groan_global_cooldown > 0.0f) {
        g_groan_global_cooldown = std::max(0.0f, g_groan_global_cooldown - dt);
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
        log_fmt(VISE_LOG_INFO, "[READY] v0.5.6! Decal Recycling + Swarm Queue-Breaker + Corpse Reanim + Fixed Traffic/VCPD | [-]=Outbreaks [=]=Wave");
        show_hud_hint_fmt("ZOMBIE PROTO v0.5.6", 6.0f,
                          "Decal Recycling + Swarm Mauling + Corpse Reanim | [-] Outbreaks | [=] Wave | [9] Cap | [0] Police");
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
    float move_dx = 0.0f, move_dy = 0.0f, player_speed = 0.0f;
    if (g_has_prev_player_pos && dt > 0.0001f) {
        const float vx = (ppos.x - g_prev_player_pos.x) / dt;
        const float vy = (ppos.y - g_prev_player_pos.y) / dt;
        player_speed = std::sqrt(vx * vx + vy * vy);
        if (player_speed > 0.5f && player_speed < 120.0f) {
            move_dx = vx / player_speed;
            move_dy = vy / player_speed;
        }
    }
    g_prev_player_pos = ppos;
    g_has_prev_player_pos = true;

    if (g_world_mode == WorldMode::GhostTown) {
        NativeCall d1; d1.push_f32(0.0f); (void)d1.invoke(nat::SET_VEH_DENSITY_THIS_FRAME);
        NativeCall d2; d2.push_f32(0.0f); (void)d2.invoke(nat::SET_VEH_DENSITY_ON_ROADS_THIS_FRAME);
    }

    if (key_just_pressed(VK_F12, g_prev_f12)) {
        dump_diagnostics(player_ped);
    }
    if (key_just_pressed(VK_DELETE, g_prev_del)) {
        clear_all_mod_entities(player_ped);
    }
    if (key_just_pressed('9', g_prev_nine)) {
        g_horde_preset_idx = (g_horde_preset_idx + 1u) % kHordePresets.size();
        const auto& preset = active_horde_preset();
        log_fmt(VISE_LOG_INFO, "[9] Max Infected Cap -> %s (target=%d, pocket=%d..%d)",
                preset.label, preset.ambient_target, preset.pocket_min, preset.pocket_max);
        show_hud_hint_fmt("HORDE CAP (9)", 3.0f, "Max Infected: %s (target %d)",
                          preset.label, preset.ambient_target);
    }
    if (key_just_pressed('0', g_prev_zero)) {
        g_response_level = (g_response_level + 1) % 6;
        g_law_dispatch_cooldown = 0.0f;
        log_fmt(VISE_LOG_INFO, "[0] Police Response Level -> %s", response_level_name(g_response_level));
        show_hud_hint_fmt("POLICE RESPONSE (0)", 3.5f, "%s", response_level_name(g_response_level));
        if (g_response_level > 0) {
            ensure_cop_models_requested();
            if (!g_zombies.empty()) {
                dispatch_vcpd_for_response_level(ppos, ppos, true);
            }
        }
    }
    if (key_just_pressed(VK_OEM_MINUS, g_prev_minus)) {
        ensure_factions(player_ped);
        ensure_cop_models_requested();
        g_ambient_horde_on = !g_ambient_horde_on;
        g_ambient_timer = 0.0f;
        log_fmt(VISE_LOG_INFO, "[-] Organic Human Outbreak Director -> %s",
                g_ambient_horde_on ? "ON" : "OFF");
        show_hud_hint_fmt("OUTBREAK DIRECTOR", 3.5f, "Human Crowd Outbreaks: %s (%s)",
                          g_ambient_horde_on ? "ON" : "OFF", active_horde_preset().label);
        if (g_ambient_horde_on) {
            queue_crowd_outbreak_pocket(player_ped, ppos, move_dx, move_dy, player_speed);
        }
    }
    if (key_just_pressed(VK_OEM_PLUS, g_prev_eq)) {
        start_human_infected_wave(player_ped, ppos);
    }
    if (key_just_pressed(VK_F1, g_prev_f1)) {
        ensure_factions(player_ped);
        g_outbreak_on = !g_outbreak_on;
        log_fmt(VISE_LOG_INFO, "[F1] 90m Street Infection Sweep -> %s", g_outbreak_on ? "ON" : "OFF");
        show_hud_hint_fmt("STREET INFECTION (F1)", 3.5f, "90m Civilian Infection: %s",
                          g_outbreak_on ? "ON" : "OFF");
        if (g_outbreak_on) {
            g_wave_cooldown = 10.0f;
            (void)convert_street_peds_2x_radius(player_ped, ppos, 6);
        }
    }
    if (key_just_pressed(VK_F3, g_prev_f3)) {
        const int next = (static_cast<int>(g_fear_mode) + 1) % 3;
        g_fear_mode = static_cast<FearMode>(next);
        g_flee_next_check.clear();
        log_fmt(VISE_LOG_INFO, "[F3] Civilian Fear Mode -> %s", fear_mode_name(g_fear_mode));
        show_hud_hint_fmt("CIVILIAN FEAR (F3)", 3.5f, "%s", fear_mode_name(g_fear_mode));
    }
    if (key_just_pressed(VK_OEM_4, g_prev_lbr)) {
        request_riot_van(player_ped, ppos);
    }
    if (key_just_pressed(VK_OEM_6, g_prev_rbr)) {
        const int next = (static_cast<int>(g_world_mode) + 1) % 3;
        apply_world_mode(static_cast<WorldMode>(next));
    }
    if (key_just_pressed(VK_OEM_5, g_prev_bsl)) {
        apply_gore_damage_packs_to_zombies(ppos);
    }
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
    }

    // 1. Move dead OR incapacitated/writhing infected to persistent corpse list (never resurrected)
    int nearby_alive = 0;
    for (auto it = g_zombies.begin(); it != g_zombies.end();) {
        const bool exists = does_entity_exist(it->handle);
        if (!exists) {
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
        const float d2 = dist_sq(get_entity_coords(it->handle), ppos);
        if (d2 > (kZombieDespawnDist * kZombieDespawnDist)) {
            if (it->is_direct_spawned) {
                (void)destroy_direct_ped(player_ped, it->handle);
            } else {
                release_converted_ped(it->handle);
            }
            it = g_zombies.erase(it);
            continue;
        }
        if (d2 <= (120.0f * 120.0f)) {
            ++nearby_alive;
        }
        ++it;
    }

    // 2. Move dead cops to persistent corpse list; reap distant (>175m) live cops
    for (auto it = g_dispatched_cops.begin(); it != g_dispatched_cops.end();) {
        if (!does_entity_exist(it->handle)) {
            it = g_dispatched_cops.erase(it);
            continue;
        }
        if (is_ped_dead(it->handle)) {
            g_dead_direct_peds.push_back(PersistentCorpse{it->handle, false});
            it = g_dispatched_cops.erase(it);
            continue;
        }
        if (dist_sq(get_entity_coords(it->handle), ppos) > (kCopDespawnDist * kCopDespawnDist)) {
            (void)destroy_direct_ped(player_ped, it->handle);
            it = g_dispatched_cops.erase(it);
            continue;
        }
        ++it;
    }

    // 3. Persistent Corpses: stay in your area; only reap if >150m away or >60 piled up
    for (auto it = g_dead_direct_peds.begin(); it != g_dead_direct_peds.end();) {
        if (!does_entity_exist(it->handle)) {
            it = g_dead_direct_peds.erase(it);
            continue;
        }
        const float d2 = dist_sq(get_entity_coords(it->handle), ppos);
        if (d2 > (kCorpseFarReapDist * kCorpseFarReapDist)) {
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
            if (d2 > furthest_d2) {
                furthest_d2  = d2;
                furthest_idx = i;
            }
        }
        if (furthest_idx < g_dead_direct_peds.size()) {
            (void)destroy_direct_ped(player_ped, g_dead_direct_peds[furthest_idx].handle);
            g_dead_direct_peds.erase(g_dead_direct_peds.begin() + static_cast<ptrdiff_t>(furthest_idx));
        }
    }

    // 4. Delete distant empty dispatched Riot Vans (>175m away)
    const ScrGuid player_veh = get_vehicle_ped_is_using(player_ped);
    for (auto it = g_dispatched_vans.begin(); it != g_dispatched_vans.end();) {
        if (!does_entity_exist(*it)) {
            it = g_dispatched_vans.erase(it);
            continue;
        }
        if (it->equals(player_veh)) {
            ++it;
            continue;
        }
        if (dist_sq(get_entity_coords(*it), ppos) > (kVanDespawnDist * kVanDespawnDist)) {
            (void)delete_vehicle_safe(*it);
            it = g_dispatched_vans.erase(it);
            continue;
        }
        ++it;
    }

    const auto& preset = active_horde_preset();
    if (g_ambient_horde_on) {
        g_ambient_timer += dt;
        if (g_ambient_timer >= preset.director_sec) {
            g_ambient_timer = 0.0f;
            if (g_ped_spawner.stage == PedSpawnStage::Idle && nearby_alive < preset.ambient_target) {
                queue_crowd_outbreak_pocket(player_ped, ppos, move_dx, move_dy, player_speed);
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

    if (g_response_level > 0 && nearby_alive >= 2 && g_law_dispatch_cooldown <= 0.0f) {
        dispatch_vcpd_for_response_level(ppos, ppos, false);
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
        tick_dispatched_cops_arrival_and_weapons(step_dt);
    }

    g_brain_timer += dt;
    if (g_brain_timer >= 0.35f) {
        const float step_dt = g_brain_timer;
        g_brain_timer = 0.0f;
        tick_zombie_and_cop_brains(player_ped, ppos, step_dt);
    }

    tick_unified_ped_spawner(player_ped, ppos, dt);
    tick_civilian_fear_scanner(player_ped, ppos);
    tick_veh_spawner(dt);
}

} // namespace

// ============================================================================
// 11. VISE C ABI 1.1 Plugin Entry & Shutdown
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
        make_view("0.5.6"),
        make_view("ModAuthor"),
    };
    log_fmt(VISE_LOG_INFO, "zombie-proto 0.5.6 loaded (Decal Recycling + Swarm Queue-Breaker + Corpse Reanim + Fixed Traffic/VCPD)");
    return VISE_OK;
}

VISE_PLUGIN_SHUTDOWN(const vise_host_api_v1* host) {
    if (!g_host || host != g_host) return;
    (void)host->unregister_tick(host->ctx, g_tick_handle);
    g_tick_handle = vise_handle_t{0, 0};
    g_host = nullptr;
}