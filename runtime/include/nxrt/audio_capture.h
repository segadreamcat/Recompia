// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
namespace nxrt::audio_capture {
struct Device {
    uint32_t id;
    std::string name;
};
std::vector<Device> devices();
// One local mono stream, 16 kHz float samples. No recording or network destination.
bool open(uint32_t device);
size_t read(float *samples, size_t count);
void clear();
void close();
} // namespace nxrt::audio_capture
