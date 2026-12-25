// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tests/check.hpp"
#include "tests/temp_dir.hpp"
#include "ui/preset_library.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace ampie;
using namespace test;

namespace {

namespace fs = std::filesystem;

Preset named(const std::string& name, float gain)
{
    Preset preset;
    preset.name = name;
    preset.settings[ParamId::gain] = gain;
    return preset;
}

std::vector<std::string> names(const PresetLibrary& library)
{
    std::vector<std::string> result;
    for (const auto& entry : library.entries())
        result.push_back(entry.name);
    return result;
}

using Names = std::vector<std::string>;

std::size_t fileCount(const fs::path& folder)
{
    return static_cast<std::size_t>(std::distance(fs::directory_iterator(folder), fs::directory_iterator()));
}

}  // namespace

/// Those built into the program are present and valid.
TEST_CASE(starter_presets)
{
    const auto starters = starterPresets();
    CHECK(starters.size() == 3);
    for (const Voicing voicing : {Voicing::clean, Voicing::crunch, Voicing::lead})
        CHECK(std::any_of(starters.begin(), starters.end(), [&](const Preset& preset) {
            return preset.settings.voicing == voicing && !preset.name.empty() && preset.irPath.empty();
        }));
}

TEST_CASE(preset_library)
{
    const TempDir dir;
    const fs::path folder = dir / "not/there/yet";
    PresetLibrary library(folder, {named("Lead", 6), named("Clean", 2)});
    CHECK(names(library) == (Names{"Clean", "Lead"}));
    CHECK(library.find("Clean")->isStarter() && library.load(*library.find("Clean")).settings[ParamId::gain] == 2.0f);
    CHECK_THROWS(library.remove(*library.find("Clean")), PresetError);
    CHECK(!fs::exists(folder));  // nothing is written until something is saved

    Preset mine = named("early Sunday", 4);
    mine.irPath = "/irs/cab.wav";
    library.save(mine);
    CHECK(names(library) == (Names{"Clean", "early Sunday", "Lead"}));
    CHECK(library.load(*library.find("early Sunday")) == mine);
    CHECK(fs::exists(folder / "early Sunday.json"));

    mine.settings[ParamId::gain] = 9.0f;
    library.save(mine);
    CHECK(library.entries().size() == 3 && fileCount(folder) == 1);
    CHECK(library.load(*library.find("early Sunday")) == mine);

    // A preset of one's own takes the place of a starter, until it is deleted.
    library.save(named("Clean", 3));
    CHECK(library.entries().size() == 3 && library.find("Clean")->hidesStarter);
    CHECK(library.load(*library.find("Clean")).settings[ParamId::gain] == 3.0f);
    library.remove(*library.find("Clean"));
    CHECK(library.find("Clean")->isStarter() && !library.find("Clean")->hidesStarter);
    CHECK(library.load(*library.find("Clean")).settings[ParamId::gain] == 2.0f);

    library.remove(*library.find("early Sunday"));
    CHECK(names(library) == (Names{"Clean", "Lead"}) && fileCount(folder) == 0);

    // Another program can put a preset there, with an IR next to it.
    Preset shared = named("Shared", 5);
    shared.irPath = "irs/cab.wav";
    savePreset(shared, folder / "download.json");
    CHECK(!library.find("Shared"));
    library.refresh();
    CHECK(library.load(*library.find("Shared")).irPath == folder / "irs/cab.wav");
    library.save(named("Shared", 6));  // in the same file
    CHECK(fileCount(folder) == 1 && loadPreset(folder / "download.json").settings[ParamId::gain] == 6.0f);
}

TEST_CASE(preset_library_names)
{
    CHECK(PresetLibrary::cleanName("  two\nlines\t") == "two lines");
    CHECK(PresetLibrary::cleanName(" \n ").empty() && PresetLibrary::cleanName("").empty());

    const TempDir dir;
    const fs::path folder = dir / "presets";
    PresetLibrary library(folder, {});
    std::string longName;
    for (int i = 0; i < 100; ++i)
        longName += "€";
    // Names that would be trouble as file names.
    const Names difficult{"../up",  "..",  ".",      ".hidden", "AC/DC", "AC-DC", "a \"quoted\" name", "Ünïcode ♫",
                          longName, "CON", "%s %n", "-rf",     "a.json", "a"};
    for (std::size_t i = 0; i < difficult.size(); ++i)
        library.save(named(difficult[i], static_cast<float>(i) * 0.5f));
    CHECK(library.entries().size() == difficult.size() && fileCount(folder) == difficult.size());
    CHECK(fileCount(dir / ".") == 1);
    for (std::size_t i = 0; i < difficult.size(); ++i) {
        const auto* entry = library.find(difficult[i]);
        CHECK_MSG(entry && library.load(*entry) == named(difficult[i], static_cast<float>(i) * 0.5f), difficult[i]);
    }
    CHECK_THROWS(library.save(named(" ", 1)), PresetError);
    CHECK_THROWS(library.save(named("\xff", 1)), PresetError);
    CHECK(fileCount(folder) == difficult.size());

    // The same name in several files, and none at all.
    const fs::path other = dir / "other";
    fs::create_directory(other);
    savePreset(named("Twin", 1), other / "a.json");
    savePreset(named("Twin", 2), other / "b.json");
    savePreset(named("", 3), other / "file name.json");
    std::ofstream(other / "notes.txt") << "not a preset";
    const PresetLibrary twins(other, {});
    CHECK(names(twins) == (Names{"file name", "Twin", "Twin (b)"}));
    CHECK(twins.load(*twins.find("Twin (b)")).settings[ParamId::gain] == 2.0f);
}

TEST_CASE(preset_library_problems)
{
    const TempDir dir;
    const fs::path folder = dir / "presets";
    fs::create_directory(folder);
    std::ofstream(folder / "damaged.json") << "{\"format\": \"ampie-pre";
    fs::create_directory(folder / "folder.json");
    fs::create_symlink("nowhere", folder / "link.json");
    savePreset(named("Good", 7), folder / "good.json");

    PresetLibrary library(folder, {named("Clean", 2)});
    CHECK(names(library) == (Names{"Clean", "damaged", "folder", "Good", "link"}));
    CHECK_THROWS(library.load(*library.find("damaged")), PresetError);
    CHECK_THROWS(library.load(*library.find("folder")), PresetError);
    CHECK_THROWS(library.load(*library.find("link")), PresetError);
    CHECK(library.load(*library.find("Good")).settings[ParamId::gain] == 7.0f);
    library.save(named("damaged", 1));  // a way to repair it
    CHECK(library.load(*library.find("damaged")).settings[ParamId::gain] == 1.0f);

    // Deleted by someone else in the meantime.
    fs::remove(folder / "good.json");
    CHECK_THROWS(library.load(*library.find("Good")), PresetError);
    library.remove(*library.find("Good"));
    CHECK(!library.find("Good"));

    // A file where the folder should be.
    std::ofstream(dir / "file") << "x";
    PresetLibrary blocked(dir / "file", {named("Clean", 2)});
    CHECK(names(blocked) == Names{"Clean"});
    CHECK_THROWS(blocked.save(named("New", 1)), PresetError);
    CHECK(names(blocked) == Names{"Clean"});
}
