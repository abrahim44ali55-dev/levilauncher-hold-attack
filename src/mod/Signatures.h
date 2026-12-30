#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace hold_attack::offsets {

// Verified offsets for Minecraft Bedrock 26.71 (arm64-v8a)
namespace ClientInstance {
inline constexpr std::size_t UpdateSlot = 11;
}

namespace Actor {
inline constexpr std::size_t mLevel = 0x1F0;
}

namespace GameMode {
inline constexpr std::size_t mPlayer = 0x08;
}

namespace HitResult {
inline constexpr std::size_t mStartPos = 0;
inline constexpr std::size_t mType = 24;
inline constexpr std::size_t mPos = 44;

inline constexpr int kTypeTile = 0;
inline constexpr int kTypeEntity = 1;
inline constexpr int kTypeEntityOutOfRange = 2;
inline constexpr int kTypeNoHit = 3;
}

} // namespace hold_attack::offsets

namespace hold_attack::sig {

enum class Id : std::size_t {
    ClientInstanceVtableAddress = 0,
    ClientInstanceUpdate,
    ClientInstanceGetLocalPlayer,
    NormalTick,
    GameModeAttackInternal,
    GameModeStartDestroyBlock,
    SurvivalModeStartDestroyBlock,
    GameModeUseItem,
    SurvivalModeUseItem,
    GameModeUseItemOn,
    SurvivalModeUseItemOn,
    GameModeInteract,
    SurvivalModeInteract,
    LevelGetHitResult,
    HitResultGetEntity,
    LocalPlayerSwing,
    Count
};

void resolveAll();
std::uintptr_t get(Id id);
std::uintptr_t resolveArm64AdrpAdd(std::uintptr_t address);

} // namespace hold_attack::sig
