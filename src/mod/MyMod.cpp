#include "mod/MyMod.h"

#include "mod/Signatures.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <sys/mman.h>
#include <unistd.h>

#include <pl/Mod.hpp>
#include <pl/ModMenu.hpp>
#include <pl/memory/Hook.hpp>

namespace hold_attack {
namespace {

constexpr const char *kModuleId = "hold_attack.module";
constexpr const char *kButtonId = "hold_attack.attack_button";
constexpr const char *kConfigCps = "cps";
constexpr const char *kConfigShowButton = "show_button";
constexpr const char *kConfigSwingOnMiss = "swing_on_miss";

// Clean crossed-sword SVG icon for the LeviLauncher on-screen button
constexpr const char *kAttackSvgIcon = R"svg(
<svg viewBox="0 0 64 64" xmlns="http://www.w3.org/2000/svg">
  <path fill="none" stroke="#FFFFFF" stroke-width="5" stroke-linecap="round" stroke-linejoin="round"
        d="M14 50 L46 18 M40 16 L48 16 L48 24 M18 36 L28 46 M10 54 L18 46"/>
  <path fill="none" stroke="#FFFFFF" stroke-width="4" stroke-linecap="round" stroke-linejoin="round"
        opacity="0.7" d="M50 50 L28 28"/>
</svg>
)svg";

using ClientInstanceUpdateFn = bool (*)(void *, bool, bool);
using ClientInstanceGetLocalPlayerFn = void *(*)(void *);
using NormalTickFn = void (*)(void *);
using AttackFn = bool (*)(void *, void *, bool, const void *);
using StartDestroyBlockFn = bool (*)(void *, const void *, std::uint8_t, bool *);
using UseItemFn = std::uint64_t (*)(void *, void *, std::uint32_t);
using UseItemOnFn = std::uint32_t (*)(void *, void *, const void *, std::uint8_t, const void *,
                                      std::uint32_t, const void *, bool);
using InteractFn = bool (*)(void *, void *, const void *, std::uint32_t);
using LevelGetHitResultFn = void *(*)(void *);
using HitResultGetEntityFn = void *(*)(void *);
using LocalPlayerSwingFn = bool (*)(void *, std::uint8_t);

ClientInstanceUpdateFn gClientUpdateOrig = nullptr;
ClientInstanceUpdateFn *gClientUpdateSlot = nullptr;
ClientInstanceGetLocalPlayerFn gGetLocalPlayerFn = nullptr;
NormalTickFn gNormalTickOrig = nullptr;
AttackFn gGameModeAttackOrig = nullptr;
StartDestroyBlockFn gGameModeStartDestroyOrig = nullptr;
StartDestroyBlockFn gSurvivalStartDestroyOrig = nullptr;
UseItemFn gGameModeUseItemOrig = nullptr;
UseItemFn gSurvivalUseItemOrig = nullptr;
UseItemOnFn gGameModeUseItemOnOrig = nullptr;
UseItemOnFn gSurvivalUseItemOnOrig = nullptr;
InteractFn gGameModeInteractOrig = nullptr;
InteractFn gSurvivalInteractOrig = nullptr;
LevelGetHitResultFn gLevelGetHitResultFn = nullptr;
HitResultGetEntityFn gHitResultGetEntityFn = nullptr;
LocalPlayerSwingFn gLocalPlayerSwingFn = nullptr;

std::array<pl::memory::HookHandle, 12> gHooks{};
std::size_t gHookCount = 0;

thread_local bool gInModAttack = false;

bool parseBool(std::string_view value, bool fallback) {
    if (value == "true" || value == "1")
        return true;
    if (value == "false" || value == "0")
        return false;
    return fallback;
}

int parseInt(std::string_view value, int fallback) {
    int parsed = fallback;
    const auto *begin = value.data();
    const auto *end = begin + value.size();
    const auto res = std::from_chars(begin, end, parsed);
    if (res.ec != std::errc{} || res.ptr != end)
        return fallback;
    return parsed;
}

bool replaceVtableSlot(ClientInstanceUpdateFn *slot, ClientInstanceUpdateFn expected,
                       ClientInstanceUpdateFn replacement) {
    if (!slot)
        return false;
    const long pageSizeValue = sysconf(_SC_PAGESIZE);
    if (pageSizeValue <= 0)
        return false;
    const auto pageSize = static_cast<std::uintptr_t>(pageSizeValue);
    const auto address = reinterpret_cast<std::uintptr_t>(slot);
    const auto page = address & ~(pageSize - 1);
    auto *mapping = reinterpret_cast<void *>(page);
    if (mprotect(mapping, pageSize, PROT_READ | PROT_WRITE) != 0)
        return false;
    const bool changed = __atomic_compare_exchange_n(slot, &expected, replacement, false,
                                                     __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
    if (mprotect(mapping, pageSize, PROT_READ) == 0)
        return changed;
    if (changed) {
        __atomic_compare_exchange_n(slot, &replacement, expected, false, __ATOMIC_ACQ_REL,
                                    __ATOMIC_ACQUIRE);
    }
    mprotect(mapping, pageSize, PROT_READ);
    return false;
}

template <class Fn> bool installHook(sig::Id id, void *detour, Fn *original) {
    const auto address = sig::get(id);
    if (!address || gHookCount >= gHooks.size())
        return false;
    pl::memory::HookHandle handle(reinterpret_cast<pl::memory::FuncPtr>(address),
                                  reinterpret_cast<pl::memory::FuncPtr>(detour),
                                  reinterpret_cast<pl::memory::FuncPtr *>(original));
    if (!handle.installed())
        return false;
    gHooks[gHookCount++] = std::move(handle);
    return true;
}

bool clientUpdateDetour(void *clientInstance, bool first, bool second) {
    HoldAttackMod::instance().onClientUpdate(clientInstance);
    return gClientUpdateOrig ? gClientUpdateOrig(clientInstance, first, second) : false;
}

void normalTickDetour(void *localPlayer) {
    if (gNormalTickOrig)
        gNormalTickOrig(localPlayer);
    HoldAttackMod::instance().onGameTick(localPlayer);
}

bool gameModeAttackDetour(void *gameMode, void *target, bool playPredictiveSound,
                          const void *hitPosition) {
    if (!gInModAttack) {
        HoldAttackMod::instance().captureGameMode(gameMode);
    }
    return gGameModeAttackOrig
               ? gGameModeAttackOrig(gameMode, target, playPredictiveSound, hitPosition)
               : false;
}

bool gameModeStartDestroyDetour(void *gameMode, const void *position, std::uint8_t face,
                                bool *destroyed) {
    HoldAttackMod::instance().captureGameMode(gameMode);
    return gGameModeStartDestroyOrig
               ? gGameModeStartDestroyOrig(gameMode, position, face, destroyed)
               : false;
}

bool survivalStartDestroyDetour(void *gameMode, const void *position, std::uint8_t face,
                                bool *destroyed) {
    HoldAttackMod::instance().captureGameMode(gameMode);
    return gSurvivalStartDestroyOrig
               ? gSurvivalStartDestroyOrig(gameMode, position, face, destroyed)
               : false;
}

std::uint64_t gameModeUseItemDetour(void *gameMode, void *item, std::uint32_t mode) {
    HoldAttackMod::instance().captureGameMode(gameMode);
    return gGameModeUseItemOrig ? gGameModeUseItemOrig(gameMode, item, mode) : 0;
}

std::uint64_t survivalUseItemDetour(void *gameMode, void *item, std::uint32_t mode) {
    HoldAttackMod::instance().captureGameMode(gameMode);
    return gSurvivalUseItemOrig ? gSurvivalUseItemOrig(gameMode, item, mode) : 0;
}

std::uint32_t gameModeUseItemOnDetour(void *gameMode, void *item, const void *pos,
                                      std::uint8_t face, const void *hit, std::uint32_t mode,
                                      const void *block, bool firstEvent) {
    HoldAttackMod::instance().captureGameMode(gameMode);
    return gGameModeUseItemOnOrig
               ? gGameModeUseItemOnOrig(gameMode, item, pos, face, hit, mode, block, firstEvent)
               : 0;
}

std::uint32_t survivalUseItemOnDetour(void *gameMode, void *item, const void *pos,
                                      std::uint8_t face, const void *hit, std::uint32_t mode,
                                      const void *block, bool firstEvent) {
    HoldAttackMod::instance().captureGameMode(gameMode);
    return gSurvivalUseItemOnOrig
               ? gSurvivalUseItemOnOrig(gameMode, item, pos, face, hit, mode, block, firstEvent)
               : 0;
}

bool gameModeInteractDetour(void *gameMode, void *target, const void *location,
                            std::uint32_t mode) {
    HoldAttackMod::instance().captureGameMode(gameMode);
    return gGameModeInteractOrig ? gGameModeInteractOrig(gameMode, target, location, mode) : false;
}

bool survivalInteractDetour(void *gameMode, void *target, const void *location,
                            std::uint32_t mode) {
    HoldAttackMod::instance().captureGameMode(gameMode);
    return gSurvivalInteractOrig ? gSurvivalInteractOrig(gameMode, target, location, mode) : false;
}

bool hookClientUpdateVtable() {
    if (gClientUpdateSlot)
        return true;
    const auto vtableAddr = sig::resolveArm64AdrpAdd(sig::get(sig::Id::ClientInstanceVtableAddress));
    const auto updateAddr = sig::get(sig::Id::ClientInstanceUpdate);
    if (!vtableAddr || !updateAddr)
        return false;

    auto *slot =
        reinterpret_cast<ClientInstanceUpdateFn *>(vtableAddr) + offsets::ClientInstance::UpdateSlot;
    auto expected = reinterpret_cast<ClientInstanceUpdateFn>(updateAddr);
    if (*slot != expected)
        return false;
    if (!replaceVtableSlot(slot, expected, &clientUpdateDetour))
        return false;

    gClientUpdateSlot = slot;
    gClientUpdateOrig = expected;
    return true;
}

void unhookClientUpdateVtable() {
    if (!gClientUpdateSlot || !gClientUpdateOrig)
        return;
    replaceVtableSlot(gClientUpdateSlot, &clientUpdateDetour, gClientUpdateOrig);
    gClientUpdateSlot = nullptr;
    gClientUpdateOrig = nullptr;
}

} // namespace

HoldAttackMod &HoldAttackMod::instance() {
    static HoldAttackMod instance;
    return instance;
}

HoldAttackMod::HoldAttackMod() : mSelf(*ll::mod::NativeMod::current()) {}

bool HoldAttackMod::load() {
    auto &self = getSelf();
    std::error_code ec;
    std::filesystem::create_directories(self.getDataDir(), ec);
    if (ec) {
        self.getLogger().error("Failed to create data dir {}: {}", self.getDataDir().string(),
                               ec.message());
        return false;
    }

    std::filesystem::create_directories(self.getConfigDir(), ec);
    if (ec) {
        self.getLogger().error("Failed to create config dir {}: {}", self.getConfigDir().string(),
                               ec.message());
        return false;
    }

    mConfigFile.emplace();
    if (!mConfigFile->load()) {
        self.getLogger().warn("Failed to load config, using defaults");
    } else {
        mConfig = mConfigFile->value();
    }

    mConfig.cps = std::clamp(mConfig.cps, kMinCps, kMaxCps);
    mEnabled.store(mConfig.enabled, std::memory_order_release);
    mCps.store(mConfig.cps, std::memory_order_release);
    mShowButton.store(mConfig.showButton, std::memory_order_release);
    mSwingOnMiss.store(mConfig.swingOnMiss, std::memory_order_release);

    self.getLogger().info("Loaded {} (default CPS: {})", self.getName(), mConfig.cps);
    return true;
}

bool HoldAttackMod::enable() {
    auto &self = getSelf();
    installHooks();
    registerModMenu();
    updateButtonRegistration();
    self.getLogger().info("Enabled {} (CPS: {}, range {}-{})", self.getName(),
                          mCps.load(std::memory_order_relaxed), kMinCps, kMaxCps);
    return true;
}

bool HoldAttackMod::disable() {
    mHolding.store(false, std::memory_order_release);
    mPendingTap.store(false, std::memory_order_release);
    mClientInstance.store(nullptr, std::memory_order_release);
    mLocalPlayer.store(nullptr, std::memory_order_release);
    mGameMode.store(nullptr, std::memory_order_release);
    unregisterModMenu();
    removeHooks();
    return true;
}

bool HoldAttackMod::unload() {
    unregisterModMenu();
    removeHooks();
    mConfigFile.reset();
    return true;
}

void HoldAttackMod::saveConfig() {
    if (!mConfigFile)
        return;
    mConfig.enabled = mEnabled.load(std::memory_order_relaxed);
    mConfig.cps = std::clamp(mCps.load(std::memory_order_relaxed), kMinCps, kMaxCps);
    mConfig.showButton = mShowButton.load(std::memory_order_relaxed);
    mConfig.swingOnMiss = mSwingOnMiss.load(std::memory_order_relaxed);
    mConfigFile->value() = mConfig;
    mConfigFile->save();
}

void HoldAttackMod::registerModMenu() {
    if (mModuleRegistered)
        return;

    const auto modId = getSelf().getId();
    const int initialCps = std::clamp(mCps.load(std::memory_order_relaxed), kMinCps, kMaxCps);

    mModuleRegistered =
        pl::modmenu::ModuleBuilder(kModuleId, "Hold Attack")
            .modId(modId)
            .description("Tap for a normal hit, hold to attack at 1-20 CPS without switching "
                         "control mode.")
            .defaultEnabled(mEnabled.load(std::memory_order_relaxed))
            .config(kConfigCps, "Hits Per Second (CPS)", pl::modmenu::ConfigType::SliderInt,
                    std::to_string(initialCps), std::to_string(kMinCps), std::to_string(kMaxCps))
            .config(kConfigShowButton, "Show Attack Button", pl::modmenu::ConfigType::Toggle,
                    mShowButton.load(std::memory_order_relaxed) ? "true" : "false")
            .config(kConfigSwingOnMiss, "Swing On Air", pl::modmenu::ConfigType::Toggle,
                    mSwingOnMiss.load(std::memory_order_relaxed) ? "true" : "false")
            .onToggle([this](std::string_view, bool enabled) {
                mEnabled.store(enabled, std::memory_order_release);
                if (!enabled) {
                    mHolding.store(false, std::memory_order_release);
                    mPendingTap.store(false, std::memory_order_release);
                }
                updateButtonRegistration();
                saveConfig();
            })
            .onConfigChanged([this](std::string_view, std::string_view key,
                                    std::string_view value) {
                if (key == kConfigCps) {
                    const int newCps = std::clamp(
                        parseInt(value, mCps.load(std::memory_order_relaxed)), kMinCps, kMaxCps);
                    mCps.store(newCps, std::memory_order_release);
                    saveConfig();
                } else if (key == kConfigShowButton) {
                    mShowButton.store(parseBool(value, true), std::memory_order_release);
                    updateButtonRegistration();
                    saveConfig();
                } else if (key == kConfigSwingOnMiss) {
                    mSwingOnMiss.store(parseBool(value, true), std::memory_order_release);
                    saveConfig();
                }
            })
            .registerModule();

    if (!mModuleRegistered) {
        getSelf().getLogger().warn("Failed to register Hold Attack module in LeviLauncher menu");
    }
}

void HoldAttackMod::unregisterModMenu() {
    if (mButtonRegistered) {
        pl::modmenu::unregisterButton(kButtonId);
        mButtonRegistered = false;
    }
    if (mModuleRegistered) {
        pl::modmenu::unregisterModule(kModuleId);
        mModuleRegistered = false;
    }
}

void HoldAttackMod::updateButtonRegistration() {
    const bool shouldShow = mEnabled.load(std::memory_order_acquire) &&
                            mShowButton.load(std::memory_order_acquire);

    if (!shouldShow) {
        if (mButtonRegistered) {
            pl::modmenu::unregisterButton(kButtonId);
            mButtonRegistered = false;
        }
        mHolding.store(false, std::memory_order_release);
        mPendingTap.store(false, std::memory_order_release);
        return;
    }

    if (mButtonRegistered)
        return;

    // IMPORTANT: We deliberately do NOT set androidKeyCode on this button.
    // Leaving androidKeyCode at 0 prevents Minecraft from thinking a keyboard/mouse
    // was pressed, so the player's current control scheme is never switched to PC.
    mButtonRegistered =
        pl::modmenu::ButtonBuilder(kButtonId, "Hold Attack")
            .moduleId(kModuleId)
            .modId(getSelf().getId())
            .label("ATK")
            .behavior(pl::modmenu::ButtonBehavior::Hold)
            .defaultVisible(true)
            .stylePreset(pl::modmenu::ButtonStylePreset::Accent)
            .svgIcon(kAttackSvgIcon, true)
            .onEvent([this](std::string_view, pl::modmenu::ButtonEvent event, float) {
                if (event == pl::modmenu::ButtonEvent::Down ||
                    event == pl::modmenu::ButtonEvent::Click) {
                    if (!mEnabled.load(std::memory_order_acquire))
                        return;
                    // Trigger one immediate normal hit on press/tap
                    mPendingTap.store(true, std::memory_order_release);
                    if (event == pl::modmenu::ButtonEvent::Down) {
                        mHolding.store(true, std::memory_order_release);
                    }
                } else if (event == pl::modmenu::ButtonEvent::Up) {
                    mHolding.store(false, std::memory_order_release);
                }
            })
            .registerButton();

    if (!mButtonRegistered) {
        getSelf().getLogger().warn("Failed to register Hold Attack on-screen button");
    }
}

void HoldAttackMod::installHooks() {
    if (mHooksInstalled)
        return;

    sig::resolveAll();
    auto &logger = getSelf().getLogger();

    gGetLocalPlayerFn =
        reinterpret_cast<ClientInstanceGetLocalPlayerFn>(sig::get(sig::Id::ClientInstanceGetLocalPlayer));
    gLevelGetHitResultFn = reinterpret_cast<LevelGetHitResultFn>(sig::get(sig::Id::LevelGetHitResult));
    gHitResultGetEntityFn =
        reinterpret_cast<HitResultGetEntityFn>(sig::get(sig::Id::HitResultGetEntity));
    gLocalPlayerSwingFn = reinterpret_cast<LocalPlayerSwingFn>(sig::get(sig::Id::LocalPlayerSwing));

    if (!gLevelGetHitResultFn)
        logger.warn("LevelGetHitResult signature not found (check game version 26.71)");
    if (!gHitResultGetEntityFn)
        logger.warn("HitResultGetEntity signature not found (check game version 26.71)");
    if (!gLocalPlayerSwingFn)
        logger.warn("LocalPlayerSwing signature not found (check game version 26.71)");

    if (!hookClientUpdateVtable()) {
        installHook(sig::Id::ClientInstanceUpdate, reinterpret_cast<void *>(&clientUpdateDetour),
                    &gClientUpdateOrig);
    }

    if (!installHook(sig::Id::NormalTick, reinterpret_cast<void *>(&normalTickDetour),
                     &gNormalTickOrig)) {
        logger.warn("NormalTick hook failed; falling back to ClientInstance::update only");
    }

    if (!installHook(sig::Id::GameModeAttackInternal,
                     reinterpret_cast<void *>(&gameModeAttackDetour), &gGameModeAttackOrig)) {
        logger.warn("GameModeAttackInternal signature not found (check game version 26.71)");
    }

    // Hook additional GameMode methods only to capture the live GameMode* pointer
    // on the player's first interaction without ever switching input mode.
    installHook(sig::Id::GameModeStartDestroyBlock,
                reinterpret_cast<void *>(&gameModeStartDestroyDetour), &gGameModeStartDestroyOrig);
    installHook(sig::Id::SurvivalModeStartDestroyBlock,
                reinterpret_cast<void *>(&survivalStartDestroyDetour), &gSurvivalStartDestroyOrig);
    installHook(sig::Id::GameModeUseItem, reinterpret_cast<void *>(&gameModeUseItemDetour),
                &gGameModeUseItemOrig);
    installHook(sig::Id::SurvivalModeUseItem, reinterpret_cast<void *>(&survivalUseItemDetour),
                &gSurvivalUseItemOrig);
    installHook(sig::Id::GameModeUseItemOn, reinterpret_cast<void *>(&gameModeUseItemOnDetour),
                &gGameModeUseItemOnOrig);
    installHook(sig::Id::SurvivalModeUseItemOn, reinterpret_cast<void *>(&survivalUseItemOnDetour),
                &gSurvivalUseItemOnOrig);
    installHook(sig::Id::GameModeInteract, reinterpret_cast<void *>(&gameModeInteractDetour),
                &gGameModeInteractOrig);
    installHook(sig::Id::SurvivalModeInteract, reinterpret_cast<void *>(&survivalInteractDetour),
                &gSurvivalInteractOrig);

    mHooksInstalled = true;
}

void HoldAttackMod::removeHooks() {
    unhookClientUpdateVtable();
    for (std::size_t i = 0; i < gHookCount; ++i) {
        gHooks[i].reset();
    }
    gHookCount = 0;
    mHooksInstalled = false;
}

void HoldAttackMod::captureGameMode(void *gameMode) {
    if (!gameMode)
        return;
    void *localPlayer = mLocalPlayer.load(std::memory_order_acquire);
    if (localPlayer) {
        void *owner = *reinterpret_cast<void *const *>(reinterpret_cast<std::uintptr_t>(gameMode) +
                                                       offsets::GameMode::mPlayer);
        if (owner && owner != localPlayer)
            return;
    }
    mGameMode.store(gameMode, std::memory_order_release);
}

void HoldAttackMod::onClientUpdate(void *clientInstance) {
    if (!clientInstance)
        return;
    mClientInstance.store(clientInstance, std::memory_order_release);

    if (gGetLocalPlayerFn) {
        void *lp = gGetLocalPlayerFn(clientInstance);
        void *prev = mLocalPlayer.load(std::memory_order_acquire);
        if (lp != prev) {
            mLocalPlayer.store(lp, std::memory_order_release);
            mGameMode.store(nullptr, std::memory_order_release);
        }
        // If NormalTick hook is unavailable, drive attacks from ClientInstance::update
        if (!gNormalTickOrig && lp) {
            onGameTick(lp);
        }
    }
}

void HoldAttackMod::onGameTick(void *localPlayer) {
    if (!localPlayer)
        return;

    void *prev = mLocalPlayer.load(std::memory_order_acquire);
    if (localPlayer != prev) {
        mLocalPlayer.store(localPlayer, std::memory_order_release);
        mGameMode.store(nullptr, std::memory_order_release);
    }

    if (!mEnabled.load(std::memory_order_acquire))
        return;

    const bool holding = mHolding.load(std::memory_order_acquire);
    const bool pendingTap = mPendingTap.exchange(false, std::memory_order_acq_rel);
    if (!holding && !pendingTap)
        return;

    const auto now = std::chrono::steady_clock::now();
    const int cps = std::clamp(mCps.load(std::memory_order_acquire), kMinCps, kMaxCps);
    const auto interval = std::chrono::nanoseconds(1'000'000'000LL / cps);

    if (pendingTap) {
        performNativeAttack(localPlayer);
        mNextAttackTime = now + interval;
        return;
    }

    if (holding && now >= mNextAttackTime) {
        performNativeAttack(localPlayer);
        // Advance evenly so attacks stay distributed across each second without burst catch-up.
        const auto next = mNextAttackTime + interval;
        mNextAttackTime = (next > now) ? next : (now + interval);
    }
}

void HoldAttackMod::performNativeAttack(void *localPlayer) {
    if (!localPlayer || gInModAttack)
        return;

    gInModAttack = true;
    struct Guard {
        ~Guard() { gInModAttack = false; }
    } guard;

    void *level = *reinterpret_cast<void *const *>(reinterpret_cast<std::uintptr_t>(localPlayer) +
                                                   offsets::Actor::mLevel);
    void *targetActor = nullptr;
    const void *hitPos = nullptr;

    if (level && gLevelGetHitResultFn) {
        void *hitResult = gLevelGetHitResultFn(level);
        if (hitResult) {
            const int hitType = *reinterpret_cast<const int *>(
                reinterpret_cast<std::uintptr_t>(hitResult) + offsets::HitResult::mType);
            if (hitType == offsets::HitResult::kTypeEntity) {
                hitPos = reinterpret_cast<const void *>(
                    reinterpret_cast<std::uintptr_t>(hitResult) + offsets::HitResult::mPos);
                if (gHitResultGetEntityFn) {
                    targetActor = gHitResultGetEntityFn(hitResult);
                }
            }
        }
    }

    if (targetActor) {
        if (gLocalPlayerSwingFn) {
            gLocalPlayerSwingFn(localPlayer, 0);
        }
        void *gameMode = mGameMode.load(std::memory_order_acquire);
        if (gameMode && gGameModeAttackOrig) {
            gGameModeAttackOrig(gameMode, targetActor, true, hitPos);
        }
    } else if (mSwingOnMiss.load(std::memory_order_acquire)) {
        if (gLocalPlayerSwingFn) {
            gLocalPlayerSwingFn(localPlayer, 0);
        }
    }
}

} // namespace hold_attack
