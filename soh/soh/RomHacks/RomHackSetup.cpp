#if defined(__ANDROID__) || defined(__IOS__) || defined(__TVOS__)
#include "RomHackSetup.h"
#include "DawnDusk.h"
#include "soh/ModApi/ModApi.h"
#include "soh/ModApi/ModStore/StoreHttp.h"
#include <ship/Context.h>
#include <imgui.h>
#include <SDL.h>
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <future>
#include <memory>
#include <stdexcept>
#include <utility>
#ifdef __ANDROID__
#include "soh/ModApi/AndroidFilePicker.h"
#else
StoreHttpResult RomHackAppleDownload(const std::string&, size_t);
#endif
extern "C" {
#include "builtin/missinglink/ml_porter_rom.h"
#include "builtin/missinglink/ml_porter_zip.h"
}

namespace {
namespace fs = std::filesystem;
struct Game {
    const char* title;
    const char* archive;
    const char* patch;
    size_t size;
    uint32_t checksum;
};
constexpr Game dawn = {"Dawn & Dusk", "DawnDusk.o2r",
    "https://github.com/LuigiBlood/zelda_dawn_dusk/releases/download/v2.0/Zelda64DawnDusk_v2_ROM_Patches.zip",
    6953959, 0x45418d34};
constexpr Game missing = {"The Missing Link", "MissingLink_Unbound.o2r",
    "https://hylianmodding.com/mods/the_missing_link/downloads/tml_2_0.zip", 15929982, 0x222a5843};

std::vector<uint8_t> ReadRom(const fs::path& file) {
    constexpr size_t size = 32 * 1024 * 1024;
    std::error_code ec;
    if (fs::file_size(file, ec) != size) return {};
    std::ifstream in(file, std::ios::binary);
    std::vector<uint8_t> data(size);
    if (!in.read(reinterpret_cast<char*>(data.data()), size)) return {};
    auto order = MlRom_Order(data.data(), size);
    if (order == ML_ROM_ORDER_NONE) return {};
    MlRom_ToZ64(data.data(), size, order);
    if (MlZip_Crc32(0, data.data(), size) != ML_OOT10_CRC) return {};
    return data;
}

std::vector<uint8_t> LocateRom(const fs::path& root) {
    for (const auto& entry : fs::directory_iterator(root)) {
        std::string ext = entry.path().extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return std::tolower(c); });
        if (ext != ".z64" && ext != ".n64" && ext != ".v64") continue;
        auto rom = ReadRom(entry.path());
        if (!rom.empty()) return rom;
    }
#ifdef __ANDROID__
    const auto path = Android_PickModFile("Choose your Ocarina of Time USA 1.0 ROM");
    if (path.empty()) throw std::runtime_error("ROM selection cancelled.");
    auto rom = ReadRom(path);
    std::error_code ec;
    fs::remove(path, ec); // Android picker returns a private staging copy.
    if (!rom.empty()) return rom;
    throw std::runtime_error("This patch needs the original Ocarina of Time USA 1.0 ROM (.z64, .v64 or .n64).");
#else
    throw std::runtime_error("Add your Ocarina of Time USA 1.0 ROM to the Unbound data folder and try again.");
#endif
}

std::vector<uint8_t> ReadRecipe() {
#ifdef __ANDROID__
    const std::string path = "dawndusk.recipe";
#else
    const std::string path = (fs::path(Ship::Context::GetAppBundlePath()) / "dawndusk.recipe").string();
#endif
    std::unique_ptr<SDL_RWops, int(*)(SDL_RWops*)> input(SDL_RWFromFile(path.c_str(), "rb"), SDL_RWclose);
    if (!input) throw std::runtime_error("Dawn & Dusk conversion data is missing from this build.");
    auto length = SDL_RWsize(input.get());
    if (length < 1 || length > 2 * 1024 * 1024) throw std::runtime_error("Invalid Dawn & Dusk conversion data.");
    std::vector<uint8_t> bytes(length);
    if (SDL_RWread(input.get(), bytes.data(), 1, bytes.size()) != bytes.size())
        throw std::runtime_error("Could not read the Dawn & Dusk conversion data.");
    return bytes;
}

void InstallArchive(const fs::path& target, const uint8_t* data, size_t size) {
    if (fs::exists(target)) throw std::runtime_error("This quest is already installed.");
    fs::create_directories(target.parent_path());
    const auto stage = target.string() + ".building";
    try {
        std::ofstream out(stage, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char*>(data), size);
        out.close();
        if (!out) throw std::runtime_error("Could not write the quest archive. Check available storage.");
        fs::rename(stage, target);
    } catch (...) {
        std::error_code ec;
        fs::remove(stage, ec);
        throw;
    }
}

struct Prepared {
    std::vector<uint8_t> rom;
    std::vector<char> patch;
};
Prepared Prepare(const Game& game, const fs::path& root, const fs::path& target) {
    auto rom = LocateRom(root);
#ifdef __ANDROID__
    auto response = ModStore_HttpsGet(game.patch, game.size);
#else
    auto response = RomHackAppleDownload(game.patch, game.size);
#endif
    if (!response.error.empty()) throw std::runtime_error(response.error);
    if (response.body.size() != game.size ||
        MlZip_Crc32(0, reinterpret_cast<const uint8_t*>(response.body.data()), response.body.size()) != game.checksum)
        throw std::runtime_error("The download does not match the supported patch version.");
    if (&game == &dawn) {
        auto archive = BuildDawnDusk(rom, response.body, ReadRecipe());
        InstallArchive(target, archive.data(), archive.size());
        return {};
    }
    return {std::move(rom), std::move(response.body)};
}

using BuildLayer = uint8_t* (*)(const uint8_t* const*, const uint64_t*, int32_t, uint64_t*, char*, uint32_t);
using FreeLayer = void (*)(uint8_t*);
void MakeMissingLink(const Prepared& inputs, const fs::path& target) {
    auto api = ModApi_Get();
    auto build = reinterpret_cast<BuildLayer>(api->FindService("missinglink.porter.build"));
    auto release = reinterpret_cast<FreeLayer>(api->FindService("missinglink.porter.free"));
    if (!build || !release) throw std::runtime_error("The Missing Link builder is unavailable. Enable its game support and restart.");
    const uint8_t* files[] = {inputs.rom.data(), reinterpret_cast<const uint8_t*>(inputs.patch.data())};
    const uint64_t sizes[] = {inputs.rom.size(), inputs.patch.size()};
    uint64_t size = 0;
    char error[512]{};
    std::unique_ptr<uint8_t, FreeLayer> layer(build(files, sizes, 2, &size, error, sizeof(error)), release);
    if (!layer || !size) throw std::runtime_error(error[0] ? error : "The Missing Link build failed.");
    InstallArchive(target, layer.get(), size);
}
} // namespace

void RomHackSetup_Draw() {
    static std::future<Prepared> work;
    static const Game* selected = nullptr;
    static fs::path target;
    static std::string status;
    if (work.valid() && work.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        try {
            auto result = work.get();
            // The ML porter reads mounted game resources on the game thread.
            if (selected == &missing) MakeMissingLink(result, target);
            status = std::string(selected->title) + " is ready. Reopen Unbound and select it when creating a file.";
        } catch (const std::exception& e) {
            status = e.what();
        }
    }
    ImGui::TextWrapped("Set up a game from your Ocarina of Time USA 1.0 ROM. Unbound downloads the creator's patch and builds the game on this device.");
    ImGui::TextWrapped("New Master Quest is included with Unbound.");
    const auto mods = ModLoader_GetModsDirectory();
    for (const Game* game : {&dawn, &missing}) {
        const auto destination = mods / game->archive;
        std::error_code ec;
        if (fs::is_regular_file(destination, ec)) {
            ImGui::Text("%s (installed)", game->title);
            continue;
        }
        ImGui::BeginDisabled(work.valid());
        if (ImGui::Button(game->title)) {
            selected = game;
            target = destination;
            status = std::string("Preparing ") + game->title + "...";
            auto root = fs::path(Ship::Context::GetAppDirectoryPath());
            work = std::async(std::launch::async, [game, root, destination] { return Prepare(*game, root, destination); });
        }
        ImGui::EndDisabled();
    }
    if (!status.empty()) ImGui::TextWrapped("%s", status.c_str());
}
#endif
