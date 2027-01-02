// Offline fixtures exercise the same policy on all three mobile platforms.
#include "soh/soh/MobileRelease.h"
#include <cassert>
#include <fstream>
#include <iostream>

using namespace MobileRelease;
using Json = nlohmann::json;

static Json installer(std::string tag, std::string name) {
    return { { "name", name }, { "state", "uploaded" }, { "size", 105000000 },
             { "browser_download_url", std::string(Releases) + "/download/" + tag + "/" + name },
             { "digest", "sha256:" + std::string(64, 'a') } };
}

static Json release(std::string tag, std::string suffix) {
    return { { "draft", false }, { "prerelease", true }, { "tag_name", tag },
             { "assets", Json::array({ installer(tag, "Unbound-Android-" + suffix + ".apk"),
                                      installer(tag, "Unbound-iOS-" + suffix + ".ipa"),
                                      installer(tag, "Unbound-tvOS-" + suffix + ".ipa") }) } };
}

int main(int argc, char** argv) {
    const auto android = Platform::Android;
    auto seven = release("v0.13.14-beta.7", "beta7");
    // Real beta.7 layout: only the Android installer advanced.
    seven["assets"][1] = installer("v0.13.14-beta.7", "Unbound-iOS-beta6.ipa");
    seven["assets"][2] = installer("v0.13.14-beta.7", "Unbound-tvOS-beta6.ipa");
    auto six = release("v0.13.12-beta.6", "beta6");
    auto feed = Json::array({ seven, six }).dump();
    assert(!Find(feed, "0.13.14-beta.7", android));
    assert(Find(feed, "0.13.12-beta.6", android)->tag == "v0.13.14-beta.7");
    for (auto platform : { Platform::IOS, Platform::TVOS }) {
        assert(!Find(feed, "0.13.12-beta.6", platform));
        assert(Find(feed, "0.13.12-beta.5", platform)->tag == "v0.13.12-beta.6");
        assert(!Find(Json::array({ seven }).dump(), "0.13.12-beta.5", platform));
    }

    auto ten = release("v0.13.14-beta.10", "beta10");
    auto ordered = Json::array({ seven, ten, six }).dump();
    for (auto platform : { android, Platform::IOS, Platform::TVOS }) {
        auto next = Find(ordered, "0.13.14-beta.9", platform);
        assert(next && next->tag == "v0.13.14-beta.10");
        assert(!Find(ordered, "0.13.14", platform));
        assert(!Find(ordered, "0.13.14-rc.1", platform));
        assert(!Find(ordered, "0.14.0-beta.1", platform));
        assert(Find(Json::array({ release("v1.0.0", "1.0.0") }).dump(), "1.0.0-rc.2", platform));
    }
    assert(!Find("garbage", "0.1.0", android));
    assert(!Find(std::string(MaxMetadata + 1, ' '), "0.1.0", android));
    assert(!Find(ordered, "unknown", android));
    for (auto tag : { "v0.14.0-beta.01", "v0.13.14-beta.7/../../x", "v9.3.14-unknown.9",
                      "v3.1", "v0.15.0-beta.9999999999999999", "mods" }) {
        auto fake = seven;
        fake["tag_name"] = tag;
        assert(!Find(Json::array({ fake }).dump(), "0.1.0", android));
    }
    auto draft = ten;
    draft["draft"] = true;
    assert(!Find(Json::array({ draft }).dump(), "0.1.0", android));
    for (auto bad : { Json{{"digest", nullptr}}, Json{{"digest", "sha256:123"}}, Json{{"size", MaxApk + 1}},
                      Json{{"size", -1}}, Json{{"size", 0}}, Json{{"state", "new"}},
                      Json{{"browser_download_url", "https://example.org/Unbound-Android-beta10.apk"}},
                      Json{{"name", "Unbound-beta10-Android-ModSdk.zip"}} }) {
        auto fake = ten;
        fake["assets"][0].update(bad);
        assert(!Find(Json::array({ fake }).dump(), "0.1.0", android));
    }
    if (argc == 2) {
        std::ifstream input(argv[1]);
        const std::string data((std::istreambuf_iterator<char>(input)), {});
        assert(Find(data, "0.13.12-beta.6", android)->tag == "v0.13.14-beta.7");
        assert(!Find(data, "0.13.12-beta.6", Platform::IOS));
        assert(!Find(data, "0.13.12-beta.6", Platform::TVOS));
        assert(!Find(data, "0.13.14-beta.7", android));
    }
    std::cout << "Mobile release checks passed\n";
}
