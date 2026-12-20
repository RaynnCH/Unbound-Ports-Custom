#pragma once
#ifdef __ANDROID__
#include <chrono>

void AndroidSetExtractionActive(bool active);
void AndroidRecordSetupDuration(const char* stage, std::chrono::steady_clock::time_point start);
#endif
