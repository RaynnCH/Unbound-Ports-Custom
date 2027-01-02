#pragma once

#include <array>
#include <charconv>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <nlohmann/json.hpp>

namespace MobileRelease {
constexpr auto Feed = "https://api.github.com/repos/linkzenic/Unbound-Ports/releases?per_page=10";
constexpr auto Releases = "https://github.com/linkzenic/Unbound-Ports/releases";
constexpr size_t MaxMetadata = 1024 * 1024;
constexpr uint64_t MaxApk = 512 * 1024 * 1024;

enum class Platform { Android, IOS, TVOS };
struct Offer {
    std::string tag;
    std::string download;
    std::string sha256;
    uint64_t bytes;
};

// The publisher names beta.10 installers "beta10", but stable installers use the full version.
struct Version {
    std::array<unsigned, 5> order{}; // major, minor, patch, channel, iteration
    std::string suffix;
};

inline std::optional<Version> Parse(std::string_view value) {
    Version version;
    auto number = [&](unsigned& part) {
        if (value.empty() || (value.size() > 1 && value[0] == '0' && value[1] >= '0' && value[1] <= '9')) return false;
        auto result = std::from_chars(value.data(), value.data() + value.size(), part);
        if (result.ec != std::errc{}) return false;
        value.remove_prefix(result.ptr - value.data());
        return true;
    };
    version.suffix = std::string(value);
    for (int i = 0; i < 3; ++i) {
        if (i != 0) {
            if (value.empty() || value.front() != '.') return std::nullopt;
            value.remove_prefix(1);
        }
        if (!number(version.order[i])) return std::nullopt;
    }
    if (value.empty()) {
        version.order[3] = 3;
        return version;
    }
    constexpr std::array<std::string_view, 3> channels = { "-alpha.", "-beta.", "-rc." };
    for (unsigned i = 0; i < channels.size(); ++i) {
        if (value.substr(0, channels[i].size()) != channels[i]) continue;
        value.remove_prefix(channels[i].size());
        version.suffix = std::string(channels[i].substr(1, channels[i].size() - 2)) + std::string(value);
        if (!number(version.order[4]) || !value.empty()) return std::nullopt;
        version.order[3] = i;
        return version;
    }
    return std::nullopt;
}

inline std::optional<Offer> Find(std::string_view feed, std::string_view installed, Platform platform) {
    auto current = Parse(installed);
    if (!current || feed.empty() || feed.size() > MaxMetadata) return std::nullopt;
    auto releases = nlohmann::json::parse(feed.begin(), feed.end(), nullptr, false);
    if (!releases.is_array()) return std::nullopt;

    const bool android = platform == Platform::Android;
    const char* prefix = android ? "Unbound-Android-" : platform == Platform::TVOS ? "Unbound-tvOS-" : "Unbound-iOS-";
    auto best = current->order;
    std::optional<Offer> result;
    for (const auto& release : releases) {
        if (!release.is_object() || !release.contains("assets") || !release["assets"].is_array() ||
            !release.contains("draft") || release["draft"] != false || !release.contains("tag_name") ||
            !release["tag_name"].is_string()) continue;
        const auto& tag = release["tag_name"].get_ref<const std::string&>();
        if (tag.size() < 2 || tag.front() != 'v') continue;
        auto next = Parse(std::string_view(tag).substr(1));
        if (!next || next->order <= best) continue;

        // Android hotfixes can carry forward an older iOS or tvOS IPA unchanged.
        const std::string name = prefix + next->suffix + (android ? ".apk" : ".ipa");
        const std::string url = std::string(Releases) + "/download/" + tag + "/" + name;
        for (const auto& asset : release["assets"]) {
            if (!asset.is_object() || !asset.contains("name") || asset["name"] != name ||
                !asset.contains("state") || asset["state"] != "uploaded" ||
                !asset.contains("browser_download_url") || asset["browser_download_url"] != url ||
                !asset.contains("size") || !asset["size"].is_number_unsigned()) continue;
            auto size = asset["size"].get<uint64_t>();
            if (!size || (android && size > MaxApk)) continue;
            std::string hash;
            if (android) {
                if (!asset.contains("digest") || !asset["digest"].is_string()) continue;
                const auto& digest = asset["digest"].get_ref<const std::string&>();
                if (digest.size() != 71 || digest.compare(0, 7, "sha256:") != 0 ||
                    digest.find_first_not_of("0123456789abcdef", 7) != std::string::npos) continue;
                hash = digest.substr(7);
            }
            best = next->order;
            result = Offer{ tag, url, hash, size };
            break;
        }
    }
    return result;
}
} // namespace MobileRelease
