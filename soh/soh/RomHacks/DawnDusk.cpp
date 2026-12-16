#if defined(__ANDROID__) || defined(__IOS__) || defined(__TVOS__) || defined(ROM_SETUP_TEST)
#include "DawnDusk.h"
#include <cstdlib>
#include <memory>
#include <stdexcept>
extern "C" {
#include "builtin/missinglink/ml_porter_rom.h"
#include "builtin/missinglink/ml_porter_zip.h"
}

namespace {
using Buffer = std::unique_ptr<uint8_t, decltype(&std::free)>;

Buffer ReadEntry(const void* bytes, size_t size, const char* name, uint32_t& length) {
    MlZip zip{};
    Buffer result(nullptr, std::free);
    if (MlZip_Open(&zip, static_cast<const uint8_t*>(bytes), size)) {
        result.reset(MlZip_ReadNamed(&zip, name, &length));
    }
    if (!result) throw std::runtime_error("The patch or conversion recipe is incomplete.");
    return result;
}
}

std::vector<uint8_t> BuildDawnDusk(const std::vector<uint8_t>& rom, const std::vector<char>& patchZip,
                                   const std::vector<uint8_t>& recipe) {
    uint32_t length = 0;
    auto patch = ReadEntry(patchZip.data(), patchZip.size(), "DawnDusk_v2_U_1.0.bps", length);
    size_t cartSize = 0;
    Buffer cart(MlBps_Apply(rom.data(), rom.size(), patch.get(), length, &cartSize), std::free);
    if (!cart || cartSize != 0x2000000 || MlZip_Crc32(0, cart.get(), cartSize) != 0x1116754c)
        throw std::runtime_error("Dawn & Dusk v2 could not be made from this ROM.");
    // Layout of the verified v2 USA cartridge's DMA table.
    std::vector<uint8_t> donor(52697456);
    if (!Rom_UnpackDma(cart.get(), cartSize, 0x7430, donor.data(), donor.size()))
        throw std::runtime_error("Could not extract Dawn & Dusk's cartridge files.");
    cart.reset();
    auto conversion = ReadEntry(recipe.data(), recipe.size(), "conversion.bps", length);
    size_t archiveSize = 0;
    Buffer archive(MlBps_Apply(donor.data(), donor.size(), conversion.get(), length, &archiveSize), std::free);
    if (!archive) throw std::runtime_error("Dawn & Dusk archive verification failed.");
    return {archive.get(), archive.get() + archiveSize};
}
#endif
