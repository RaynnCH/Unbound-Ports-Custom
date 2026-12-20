"""Exercise the production display-list case fallback without third-party artwork."""
import argparse
from pathlib import Path
import subprocess

parser = argparse.ArgumentParser()
parser.add_argument('--scratch', type=Path, required=True)
args = parser.parse_args()
args.scratch.mkdir(parents=True, exist_ok=True)
root = Path(__file__).resolve().parents[2]
source = (root / 'libultraship/src/fast/interpreter.cpp').read_text()
start = source.index('static F3DGfx* ResolveAlternateDisplayListCase(')
end = source.index('\nbool gfx_dl_otr_filepath_handler_custom', start)
helper = source[start:end]
harness = r'''
#include <cassert>
#include <cctype>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>
#define SPDLOG_INFO(...) ((void)0)
struct F3DGfx {};
struct StringHelper {
    static bool IEquals(const std::string& a, const std::string& b) {
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); ++i)
            if (std::tolower((unsigned char)a[i]) != std::tolower((unsigned char)b[i])) return false;
        return true;
    }
};
namespace Ship {
struct Archive {};
struct Resource { virtual ~Resource() = default; };
struct ArchiveManager {
    std::vector<std::shared_ptr<Archive>> archives;
    std::vector<std::string> files;
    unsigned searches = 0;
    auto GetArchives() { return std::make_shared<decltype(archives)>(archives); }
    auto ListFiles() { ++searches; return std::make_shared<decltype(files)>(files); }
};
struct ResourceManager {
    bool alt = true;
    std::shared_ptr<ArchiveManager> manager = std::make_shared<ArchiveManager>();
    std::unordered_map<std::string, std::shared_ptr<Resource>> resources;
    auto GetArchiveManager() { return manager; }
    bool IsAltAssetsEnabled() { return alt; }
    std::shared_ptr<Resource> LoadResource(const std::string& path, bool exact) {
        assert(exact);
        auto i = resources.find(path);
        return i == resources.end() ? nullptr : i->second;
    }
};
}
namespace Fast {
struct DisplayList : Ship::Resource {
    F3DGfx data;
    void* GetRawPointer() { return &data; }
};
}
@HELPER@
int main() {
    auto manager = std::make_shared<Ship::ResourceManager>();
    auto archive = std::make_shared<Ship::Archive>();
    manager->manager->archives = {archive};
    auto displayList = std::make_shared<Fast::DisplayList>();
    const std::string actual = "alt/objects/model/RightForearm";
    manager->manager->files = {actual};
    manager->resources[actual] = displayList;
    assert(ResolveAlternateDisplayListCase(manager, "__OTR__objects/model/RightForeArm") == &displayList->data);
    assert(ResolveAlternateDisplayListCase(manager, "objects/model/RightForeArm") == &displayList->data);
    assert(manager->manager->searches == 1);
    manager->alt = false;
    assert(ResolveAlternateDisplayListCase(manager, "objects/model/RightForeArm") == nullptr);
    manager->alt = true;
    assert(ResolveAlternateDisplayListCase(manager, "objects/model/Missing") == nullptr);
    assert(ResolveAlternateDisplayListCase(manager, "objects/model/Missing") == nullptr);
    assert(manager->manager->searches == 2);
    manager->manager->archives.push_back(std::make_shared<Ship::Archive>());
    const std::string other = "alt/objects/model/RIGHTFOREARM";
    manager->manager->files.push_back(other);
    manager->resources[other] = displayList;
    assert(ResolveAlternateDisplayListCase(manager, "objects/model/RightForeArm") == nullptr);
    manager->manager->archives.pop_back();
    manager->manager->files = {actual};
    assert(ResolveAlternateDisplayListCase(manager, "objects/model/RightForeArm") == &displayList->data);
}
'''.replace('@HELPER@', helper)
cpp = args.scratch / 'model_references.cpp'
exe = args.scratch / 'model_references'
cpp.write_text(harness)
subprocess.run(['c++', '-std=c++20', str(cpp), '-o', str(exe)], check=True)
subprocess.run([str(exe)], check=True)
print('PASS: case correction, missing and ambiguous paths, alternate toggle and archive changes')
