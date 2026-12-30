#pragma once

#include <string>
#include <string_view>

#include <pl/Config.hpp>

namespace hold_attack {

inline constexpr int kMinCps = 1;
inline constexpr int kMaxCps = 20;
inline constexpr int kDefaultCps = 5;

struct ModConfig {
    int version = 1;
    bool enabled = true;
    int cps = kDefaultCps;
    bool showButton = true;
    bool swingOnMiss = true;
};

nlohmann::json makeDefaultConfigJson();
nlohmann::json makeConfigSchemaJson();

} // namespace hold_attack

template <> struct pl::config::Schema<hold_attack::ModConfig> {
    static constexpr std::string_view title = "Hold Attack Config";
    static constexpr std::string_view description =
        "Tap the button to hit once, or hold to attack continuously without switching control mode.";

    static constexpr FieldSchema field(std::string_view name) {
        if (name == "version")
            return {.title = "Version", .readOnly = true};
        if (name == "enabled")
            return {.title = "Enabled", .description = "Enable or disable Hold Attack."};
        if (name == "cps")
            return {
                .title = "Hits Per Second (CPS)",
                .description = "Attacks per second while holding the button (1 to 20).",
                .minimum = 1.0,
                .maximum = 20.0,
            };
        if (name == "showButton")
            return {
                .title = "Show Attack Button",
                .description = "Show the on-screen Hold Attack button.",
            };
        if (name == "swingOnMiss")
            return {
                .title = "Swing On Air",
                .description = "Swing normally even when not aiming directly at an entity.",
            };
        return {};
    }
};
