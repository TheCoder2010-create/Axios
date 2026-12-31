#pragma once

#include <ftxui/screen/color.hpp>

#include <array>
#include <cstddef>
#include <string>

namespace axios::terminal {

struct TuiTheme {
    std::string name;
    ftxui::Color banner_bg;
    ftxui::Color banner_fg;
    ftxui::Color border;
    ftxui::Color title;
    ftxui::Color accent;
    ftxui::Color cpu_gauge;
    ftxui::Color vram_gauge;
    ftxui::Color ram_gauge;
    ftxui::Color ok;
    ftxui::Color warn;
    ftxui::Color error;
    ftxui::Color highlight_bg;
    ftxui::Color highlight_fg;
};

[[nodiscard]] inline const std::array<TuiTheme, 5>& builtin_themes() {
    static const std::array<TuiTheme, 5> kThemes = {{
        {
            "Cyberpunk",
            ftxui::Color::Magenta,
            ftxui::Color::White,
            ftxui::Color::Cyan,
            ftxui::Color::CyanLight,
            ftxui::Color::YellowLight,
            ftxui::Color::Cyan,
            ftxui::Color::GreenLight,
            ftxui::Color::MagentaLight,
            ftxui::Color::GreenLight,
            ftxui::Color::YellowLight,
            ftxui::Color::RedLight,
            ftxui::Color::Cyan,
            ftxui::Color::Black,
        },
        {
            "Oceanic",
            ftxui::Color::Blue,
            ftxui::Color::White,
            ftxui::Color::BlueLight,
            ftxui::Color::CyanLight,
            ftxui::Color::Cyan,
            ftxui::Color::BlueLight,
            ftxui::Color::Cyan,
            ftxui::Color::Green,
            ftxui::Color::GreenLight,
            ftxui::Color::Yellow,
            ftxui::Color::RedLight,
            ftxui::Color::BlueLight,
            ftxui::Color::Black,
        },
        {
            "Sunset",
            ftxui::Color::Red,
            ftxui::Color::White,
            ftxui::Color::Yellow,
            ftxui::Color::YellowLight,
            ftxui::Color::MagentaLight,
            ftxui::Color::YellowLight,
            ftxui::Color::RedLight,
            ftxui::Color::MagentaLight,
            ftxui::Color::Green,
            ftxui::Color::YellowLight,
            ftxui::Color::Red,
            ftxui::Color::Yellow,
            ftxui::Color::Black,
        },
        {
            "Emerald",
            ftxui::Color::Green,
            ftxui::Color::Black,
            ftxui::Color::GreenLight,
            ftxui::Color::GreenLight,
            ftxui::Color::CyanLight,
            ftxui::Color::GreenLight,
            ftxui::Color::Cyan,
            ftxui::Color::Yellow,
            ftxui::Color::GreenLight,
            ftxui::Color::YellowLight,
            ftxui::Color::RedLight,
            ftxui::Color::GreenLight,
            ftxui::Color::Black,
        },
        {
            "Monochrome",
            ftxui::Color::White,
            ftxui::Color::Black,
            ftxui::Color::GrayLight,
            ftxui::Color::White,
            ftxui::Color::GrayLight,
            ftxui::Color::White,
            ftxui::Color::GrayLight,
            ftxui::Color::White,
            ftxui::Color::White,
            ftxui::Color::GrayLight,
            ftxui::Color::RedLight,
            ftxui::Color::White,
            ftxui::Color::Black,
        },
    }};
    return kThemes;
}

[[nodiscard]] inline const TuiTheme& get_theme(std::size_t index) {
    const auto& themes = builtin_themes();
    return themes[index % themes.size()];
}

}  // namespace axios::terminal
