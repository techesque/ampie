// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// ampie: the guitar amplifier with its graphical interface.
#include "audio/audio_engine.hpp"
#include "ui/main_window.hpp"
#include "ui/theme.hpp"

#include <gtkmm.h>

#include <filesystem>
#include <memory>

int main(int argc, char** argv)
{
    const auto app = Gtk::Application::create("org.ampie.Ampie");

    // Created on activation, because a second launch only activates the first
    // one and must not open an audio connection of its own.
    std::unique_ptr<ampie::AudioEngine> engine;
    std::unique_ptr<ampie::MainWindow> window;

    app->signal_activate().connect([&] {
        if (!window) {
            ampie::loadTheme();
            Gtk::Window::set_default_icon_name("org.ampie.Ampie");
            app->set_accel_for_action("win.toggle-mute", "<Control>m");
            engine = std::make_unique<ampie::AudioEngine>();
            const std::filesystem::path configFolder = Glib::get_user_config_dir();
            window = std::make_unique<ampie::MainWindow>(*engine, configFolder / "ampie");
            engine->start();
            app->add_window(*window);
        }
        window->present();
    });
    const int result = app->run(argc, argv);
    window.reset();  // before the engine it uses
    return result;
}
