#pragma once

#include <atomic>
#include <chrono>
#include <optional>
#include <string_view>

#include "mod/Config.h"

#include <pl/Mod.hpp>

namespace hold_attack {

class HoldAttackMod {
  public:
    static HoldAttackMod &instance();

    HoldAttackMod();

    [[nodiscard]] ll::mod::NativeMod &getSelf() const { return mSelf; }

    bool load();
    bool enable();
    bool disable();
    bool unload();

    void onGameTick(void *localPlayer);
    void onClientUpdate(void *clientInstance);
    void captureGameMode(void *gameMode);

    [[nodiscard]] bool isEnabled() const noexcept {
        return mEnabled.load(std::memory_order_acquire);
    }

  private:
    void registerModMenu();
    void unregisterModMenu();
    void updateButtonRegistration();
    void installHooks();
    void removeHooks();
    void performNativeAttack(void *localPlayer);
    void saveConfig();

    ll::mod::NativeMod &mSelf;
    ModConfig mConfig;
    std::optional<pl::config::ConfigFile<ModConfig>> mConfigFile;

    std::atomic<bool> mEnabled{true};
    std::atomic<int> mCps{kDefaultCps};
    std::atomic<bool> mShowButton{true};
    std::atomic<bool> mSwingOnMiss{true};

    std::atomic<bool> mHolding{false};
    std::atomic<bool> mPendingTap{false};

    std::atomic<void *> mClientInstance{nullptr};
    std::atomic<void *> mLocalPlayer{nullptr};
    std::atomic<void *> mGameMode{nullptr};

    bool mHooksInstalled{false};
    bool mButtonRegistered{false};
    bool mModuleRegistered{false};

    std::chrono::steady_clock::time_point mNextAttackTime{};
};

} // namespace hold_attack
