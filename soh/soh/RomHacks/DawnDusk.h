#pragma once
#include <cstdint>
#include <vector>
#include <string>

std::vector<uint8_t> BuildDawnDusk(const std::vector<uint8_t>& rom, const std::vector<char>& patchZip,
                                   const std::vector<uint8_t>& recipe);
