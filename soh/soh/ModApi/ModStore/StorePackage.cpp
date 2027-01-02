#include "StorePackage.h"
#include <nlohmann/json.hpp>
#include <zip.h>
#include <array>
#include <memory>

std::string ModStore_AndroidPackageError(const std::filesystem::path& package) {
    std::unique_ptr<zip_t, decltype(&zip_discard)> zip(zip_open(package.string().c_str(), ZIP_RDONLY, nullptr), zip_discard);
    if (!zip) return "The downloaded package is not a valid archive";
    zip_stat_t stat{};
    if (zip_stat(zip.get(), "manifest.json", 0, &stat) != 0) return {}; // Asset-only pack.
    if (!(stat.valid & ZIP_STAT_SIZE) || stat.size > 4 * 1024 * 1024) return "Invalid package manifest";
    std::string text(stat.size, '\0');
    std::unique_ptr<zip_file_t, decltype(&zip_fclose)> entry(zip_fopen(zip.get(), "manifest.json", 0), zip_fclose);
    if (!entry || zip_fread(entry.get(), text.data(), text.size()) != static_cast<zip_int64_t>(text.size())) {
        return "Could not read the package manifest";
    }
    const auto manifest = nlohmann::json::parse(text, nullptr, false);
    if (!manifest.is_object()) return "Invalid package manifest";
    if (!manifest.contains("binaries")) return {}; // Data-only manifest.
    const auto& binaries = manifest["binaries"];
    if (!binaries.is_object() || !binaries.contains("android_arm64") || !binaries["android_arm64"].is_string()) {
        return "This code mod has no Android build. An Android build is not available in the catalog yet";
    }
    const auto path = binaries["android_arm64"].get<std::string>();
    if (path.empty() || path.front() == '/' || path.find("..") != std::string::npos || path.find('\\') != std::string::npos) {
        return "Invalid Android binary path";
    }
    std::unique_ptr<zip_file_t, decltype(&zip_fclose)> binary(zip_fopen(zip.get(), path.c_str(), 0), zip_fclose);
    std::array<unsigned char, 20> header{};
    if (!binary || zip_fread(binary.get(), header.data(), header.size()) != header.size() ||
        header[0] != 0x7f || header[1] != 'E' || header[2] != 'L' || header[3] != 'F' ||
        header[4] != 2 || header[5] != 1 || header[18] != 183 || header[19] != 0) {
        return "The package does not contain a valid ARM64 Android binary";
    }
    return {};
}
