#include <alsa/asoundlib.h>
#include <dlfcn.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string_view>

namespace {

constexpr snd_pcm_uframes_t kShortTransfer = 257;
unsigned transfer_calls = 0;
std::uint64_t captured_frames = 0;
bool synthetic_xrun = false;

std::string_view fault_mode() {
    const char* value = std::getenv("RK3576_TEST_XRUN");
    return value ? value : "none";
}

bool inject_xrun() {
    const auto mode = fault_mode();
    ++transfer_calls;
    synthetic_xrun = (transfer_calls == 2 && (mode == "once" || mode == "fail")) ||
                     (transfer_calls >= 2 && mode == "repeat") ||
                     (transfer_calls <= 8 && transfer_calls % 2 == 0 && mode == "spaced");
    return synthetic_xrun;
}

bool send_stop_input(const char* fd) {
    // Queue both lines during a PCM operation to avoid timing races on the null PCM.
    constexpr char input[] = "before stop\nnext input\n";
    constexpr auto input_bytes = static_cast<ssize_t>(sizeof(input) - 1);
    return fd && write(std::atoi(fd), input, input_bytes) == input_bytes;
}

}  // namespace

extern "C" snd_pcm_sframes_t snd_pcm_readi(snd_pcm_t* pcm, void* buffer, snd_pcm_uframes_t frames) {
    static const auto readi = reinterpret_cast<decltype(&snd_pcm_readi)>(dlsym(RTLD_NEXT, "snd_pcm_readi"));
    if (!readi) {
        return -ENOSYS;
    }
    if (inject_xrun()) {
        return -EPIPE;
    }
    const auto read = readi(pcm, buffer, std::min(frames, kShortTransfer));
    auto* bytes = static_cast<std::uint8_t*>(buffer);
    // The test capture PCM is null. Supply a reproducible 16-bit mono sample per accepted frame.
    for (snd_pcm_sframes_t i = 0; i < read; ++i) {
        const auto sample = static_cast<std::uint16_t>(captured_frames * 67 + 13);
        bytes[2 * i] = static_cast<std::uint8_t>(sample);
        bytes[2 * i + 1] = static_cast<std::uint8_t>(sample >> 8);
        ++captured_frames;
    }
    if (const char* stop_fd = std::getenv("RK3576_TEST_STOP_FD");
        stop_fd && read > 0 && transfer_calls == 1 && !send_stop_input(stop_fd)) {
        return -EIO;
    }
    return read;
}

extern "C" snd_pcm_sframes_t snd_pcm_writei(snd_pcm_t* pcm, const void* buffer, snd_pcm_uframes_t frames) {
    static const auto writei = reinterpret_cast<decltype(&snd_pcm_writei)>(dlsym(RTLD_NEXT, "snd_pcm_writei"));
    if (!writei) {
        return -ENOSYS;
    }
    // ALSA's file PCM can itself call snd_pcm_writei for its slave. Apply faults only at the outer call.
    static bool forwarding = false;
    if (forwarding) {
        return writei(pcm, buffer, frames);
    }
    if (inject_xrun()) {
        return -EPIPE;
    }
    if (transfer_calls == 2 && fault_mode() == "cancel-write") {
        std::fputs("Test fixture: write would block\n", stderr);
        return send_stop_input(std::getenv("RK3576_TEST_STOP_FD")) ? -EAGAIN : -EIO;
    }
    forwarding = true;
    const auto written = writei(pcm, buffer, std::min(frames, kShortTransfer));
    forwarding = false;
    return written;
}

extern "C" int snd_pcm_drain(snd_pcm_t* pcm) {
    static const auto drain = reinterpret_cast<decltype(&snd_pcm_drain)>(dlsym(RTLD_NEXT, "snd_pcm_drain"));
    static bool reported_pending = false;
    static bool forwarding = false;
    if (!drain) {
        return -ENOSYS;
    }
    if (forwarding) {
        return drain(pcm);
    }
    const auto mode = fault_mode();
    if (!reported_pending && (mode == "cancel-drain" || mode == "drain-eagain")) {
        reported_pending = true;
        std::fputs("Test fixture: drain still pending\n", stderr);
        if (mode == "cancel-drain" && !send_stop_input(std::getenv("RK3576_TEST_STOP_FD"))) {
            return -EIO;
        }
        return -EAGAIN;
    }
    forwarding = true;
    const auto result = drain(pcm);
    forwarding = false;
    // Emulate the hardware ioctl still returning EAGAIN once state is SETUP.
    return mode == "drain-eagain" && result >= 0 ? -EAGAIN : result;
}

extern "C" int snd_pcm_drop(snd_pcm_t* pcm) {
    static const auto drop = reinterpret_cast<decltype(&snd_pcm_drop)>(dlsym(RTLD_NEXT, "snd_pcm_drop"));
    const auto mode = fault_mode();
    if (mode == "cancel-write" || mode == "cancel-drain") {
        std::fputs("Test fixture: drop PCM\n", stderr);
    }
    return drop ? drop(pcm) : -ENOSYS;
}

extern "C" int snd_pcm_recover(snd_pcm_t* pcm, int error, int silent) {
    if (error == -EPIPE && synthetic_xrun) {
        synthetic_xrun = false;
        std::fputs("Test fixture: recover -EPIPE\n", stderr);
        return fault_mode() == "fail" ? -EIO : 0;
    }
    static const auto recover = reinterpret_cast<decltype(&snd_pcm_recover)>(dlsym(RTLD_NEXT, "snd_pcm_recover"));
    return recover ? recover(pcm, error, silent) : -ENOSYS;
}
