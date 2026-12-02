#include "pcm.hpp"
#include "stdin_control.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using audio::kRate;
constexpr unsigned kChannels = 1;
constexpr unsigned kBitsPerSample = 16;
constexpr unsigned kFrameBytes = kChannels * kBitsPerSample / 8;
constexpr unsigned kByteRate = kRate * kFrameBytes;
constexpr std::uint32_t kRiffOverhead = 36;
constexpr std::uint32_t kMaxSeconds =
    (std::numeric_limits<std::uint32_t>::max() - kRiffOverhead) / kByteRate;

std::uint32_t parse_seconds(std::string_view value) {
    std::uint32_t seconds = 0;
    const auto end = value.data() + value.size();
    const auto result = std::from_chars(value.data(), end, seconds);
    if (result.ec != std::errc{} || result.ptr != end || seconds == 0 || seconds > kMaxSeconds) {
        throw std::runtime_error("SECONDS must be a whole number from 1 to " +
                                 std::to_string(kMaxSeconds));
    }
    return seconds;
}

void put_le(std::uint8_t* dst, std::uint32_t value, unsigned bytes) {
    for (unsigned i = 0; i < bytes; ++i) {
        dst[i] = static_cast<std::uint8_t>(value & 0xffu);
        value >>= 8;
    }
}

std::array<std::uint8_t, 44> wav_header(std::uint32_t data_bytes) {
    std::array<std::uint8_t, 44> header{};
    std::memcpy(header.data(), "RIFF", 4);
    put_le(header.data() + 4, kRiffOverhead + data_bytes, 4);
    std::memcpy(header.data() + 8, "WAVEfmt ", 8);
    put_le(header.data() + 16, 16, 4);  // PCM format chunk size
    put_le(header.data() + 20, 1, 2);   // Linear PCM
    put_le(header.data() + 22, kChannels, 2);
    put_le(header.data() + 24, kRate, 4);
    put_le(header.data() + 28, kByteRate, 4);
    put_le(header.data() + 32, kFrameBytes, 2);
    put_le(header.data() + 34, kBitsPerSample, 2);
    std::memcpy(header.data() + 36, "data", 4);
    put_le(header.data() + 40, data_bytes, 4);
    return header;
}

void write_header(std::FILE* wav, std::uint32_t data_bytes) {
    const auto header = wav_header(data_bytes);
    if (std::fwrite(header.data(), 1, header.size(), wav) != header.size()) {
        throw std::runtime_error("write WAV header failed");
    }
}

void record(const char* device, std::uint32_t seconds, const char* path, bool stop_on_stdin) {
    std::cout << "Capture device=" << device << " duration=" << seconds << " s\n";
    audio::print_params("Requested", audio::kAccess, audio::kFormat, kRate, kChannels,
                        audio::kRequestedPeriod, audio::kRequestedBuffer);

    const auto pcm = audio::open_pcm(device, SND_PCM_STREAM_CAPTURE);
    const auto period = audio::configure_pcm(pcm.get(), kChannels);
    const auto target_frames = seconds * kRate;
    const auto chunk_frames = std::min<snd_pcm_uframes_t>(period, target_frames);
    std::vector<std::uint8_t> samples(chunk_frames * kFrameBytes);
    audio::XrunRecovery recovery("Capture");

    // Use exclusive creation to preserve an existing recording at the same path.
    std::unique_ptr<std::FILE, decltype(&std::fclose)> wav(nullptr, std::fclose);
    if (path != nullptr) {
        wav.reset(std::fopen(path, "wbx"));
        if (!wav) {
            const int error = errno;
            throw std::runtime_error(std::string("create WAV ") + path + ": " + std::strerror(error));
        }
    }

    std::uint32_t captured = 0;
    try {
        if (wav) {
            write_header(wav.get(), target_frames * kFrameBytes);
        }
        std::cout << "Recording " << target_frames << " frames\n" << std::flush;
        while (captured < target_frames && (!stop_on_stdin || !audio::stdin_requested_stop())) {
            const auto requested = std::min<snd_pcm_uframes_t>(chunk_frames, target_frames - captured);
            const auto frames = snd_pcm_readi(pcm.get(), samples.data(), requested);
            if (frames == -EPIPE) {
                recovery.recover(pcm.get(), captured);
                continue;
            }
            if (frames < 0) {
                audio::check_alsa(static_cast<int>(frames), "read capture frames");
            }
            if (frames == 0) {
                throw std::runtime_error("capture returned no frames");
            }
            recovery.on_frame_progress();
            const auto count = static_cast<std::size_t>(frames);
            if (wav && std::fwrite(samples.data(), kFrameBytes, count, wav.get()) != count) {
                throw std::runtime_error("write WAV samples failed");
            }
            captured += static_cast<std::uint32_t>(count);
        }
        if (captured == 0) {
            throw std::runtime_error("stopped before any PCM frames were captured");
        }
        if (wav && captured != target_frames) {
            if (std::fseek(wav.get(), 0, SEEK_SET) != 0) {
                throw std::runtime_error("seek WAV header failed");
            }
            write_header(wav.get(), captured * kFrameBytes);
        }
        if (wav && std::fclose(wav.release()) != 0) {
            throw std::runtime_error("close WAV failed");
        }
    } catch (...) {
        wav.reset();
        if (path != nullptr && std::remove(path) != 0) {
            std::cerr << "Could not remove incomplete WAV " << path << '\n';
        }
        throw;
    }
    const auto data_bytes = captured * kFrameBytes;
    if (path != nullptr) {
        std::cout << "Saved " << captured << " frames (" << data_bytes << " PCM bytes) to "
                  << path << '\n';
    } else {
        std::cout << "Discarded " << captured << " captured frames (" << data_bytes << " PCM bytes)\n";
    }
    if (recovery.xruns() != 0) {
        std::cout << "Capture discontinuities=" << recovery.xruns() << " lost_frames=unknown\n";
    }
    recovery.print_summary();
}

}  // namespace

int main(int argc, char* argv[]) {
    const bool help = argc == 2 && std::string_view(argv[1]) == "--help";
    const bool stop_on_stdin = argc == 5 && std::string_view(argv[4]) == "--stop-on-stdin";
    if (help || (argc != 4 && !stop_on_stdin)) {
        auto& out = help ? std::cout : std::cerr;
        out << "Usage: " << argv[0] << " DEVICE SECONDS {OUTPUT.wav|--discard}\n"
            << "       " << argv[0] << " DEVICE MAX_SECONDS OUTPUT.wav --stop-on-stdin\n"
            << "Example: " << argv[0] << " hw:CARD=Device,DEV=0 8 capture.wav\n";
        return help ? 0 : 2;
    }

    try {
        if (argv[1][0] == '\0' || argv[3][0] == '\0') {
            throw std::runtime_error("DEVICE and OUTPUT.wav must be nonempty");
        }
        const char* path = std::string_view(argv[3]) == "--discard" ? nullptr : argv[3];
        if (stop_on_stdin && path == nullptr) {
            throw std::runtime_error("--stop-on-stdin requires OUTPUT.wav");
        }
        record(argv[1], parse_seconds(argv[2]), path, stop_on_stdin);
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << '\n';
        return 1;
    }
}
