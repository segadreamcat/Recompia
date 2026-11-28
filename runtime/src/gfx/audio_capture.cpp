// SPDX-License-Identifier: GPL-3.0-or-later
#include "nxrt/audio_capture.h"
#include <SDL3/SDL.h>
#include <algorithm>
namespace nxrt::audio_capture {
namespace {
SDL_AudioStream *stream = nullptr;
bool initialized = false;
bool init() {
    if (!initialized)
        initialized = SDL_InitSubSystem(SDL_INIT_AUDIO);
    return initialized;
}
} // namespace
std::vector<Device> devices() {
    std::vector<Device> result;
    if (!init())
        return result;
    int count = 0;
    auto *ids = SDL_GetAudioRecordingDevices(&count);
    if (ids)
        for (int i = 0; i < count; ++i)
            if (const char *name = SDL_GetAudioDeviceName(ids[i]))
                result.push_back({ids[i], name});
    SDL_free(ids);
    return result;
}
bool open(uint32_t device) {
    close();
    if (!init() || !device)
        return false;
    SDL_AudioSpec spec{SDL_AUDIO_F32, 1, 16000};
    stream = SDL_OpenAudioDeviceStream(device, &spec, nullptr, nullptr);
    if (!stream)
        return false;
    if (!SDL_ResumeAudioStreamDevice(stream)) {
        close();
        return false;
    }
    return true;
}
size_t read(float *samples, size_t count) {
    if (!stream)
        return 0;
    const int available = SDL_GetAudioStreamAvailable(stream);
    if (available <= 0)
        return 0;
    if (available > 32000) {
        SDL_ClearAudioStream(stream);
        return 0;
    }
    const int bytes = std::min(available, static_cast<int>(std::min(count, size_t{16000}) * sizeof(float)));
    const int got = SDL_GetAudioStreamData(stream, samples, bytes);
    return got > 0 ? static_cast<size_t>(got) / sizeof(float) : 0;
}
void clear() {
    if (stream)
        SDL_ClearAudioStream(stream);
}
void close() {
    if (stream)
        SDL_DestroyAudioStream(stream);
    stream = nullptr;
}
} // namespace nxrt::audio_capture
