#include <stdint.h>

// Select the Android ARM64 range checks after loading the host system headers.
// This translation unit only classifies values and never dereferences them.
#ifndef __ANDROID__
#define __ANDROID__ 1
#endif
#ifndef __aarch64__
#define __aarch64__ 1
#endif
#include <fast/AddressChecks.h>

using Fast::CanCheckOtrSignature;
using Fast::IsSegmentedAddress;

static_assert(sizeof(uintptr_t) == 8);
static_assert(IsSegmentedAddress(0x00000001));
static_assert(IsSegmentedAddress(0x0FFFFFFF));
static_assert(!IsSegmentedAddress(0x10000001));
static_assert(!CanCheckOtrSignature(0));
static_assert(!CanCheckOtrSignature(0x06000001));
static_assert(!CanCheckOtrSignature(0xFFFFFFFF));
static_assert(CanCheckOtrSignature(0x100000000ULL));

// Low bits that resemble segment 6 must not cause a host pointer to be decoded.
constexpr uintptr_t host = 0x0000007106000001ULL;
constexpr uintptr_t tagged = 0xB400000000000000ULL | host;
static_assert(!IsSegmentedAddress(host) && !IsSegmentedAddress(tagged));
static_assert(CanCheckOtrSignature(host) && CanCheckOtrSignature(host + 1));
static_assert(CanCheckOtrSignature(tagged) && CanCheckOtrSignature(tagged + 1));
static_assert(!CanCheckOtrSignature(0xB4000000FFFFFFFFULL));
static_assert(!CanCheckOtrSignature(0x0001000000000001ULL));
