#include "pcm.hpp"
#include "stdin_control.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <limits>
#include <string_view>
#include <vector>

namespace {

constexpr unsigned kOutputChannels = 2;
constexpr unsigned kSampleBytes = 2;
constexpr unsigned kOutputFrameBytes = kOutputChannels * kSampleBytes;
constexpr int kSampleMin = -32768;
constexpr int kSampleMax = 32767;
constexpr int kFullScale = 32768;
constexpr int kGainPeakLimit = 8230;  // floor(32768 * 10^(-12/20))
constexpr int kRetryWaitMs = 10;
constexpr int kCancelledExitCode = 3;

struct Wav {
    std::uint64_t data_offset = 0;
    std::uint32_t data_bytes = 0;
    unsigned channels = 0;
};

std::uint32_t read_le(const std::uint8_t* bytes, unsigned count) {
    std::uint32_t value = 0;
    for (unsigned i = 0; i < count; ++i) {
        value |= static_cast<std::uint32_t>(bytes[i]) << (8 * i);
    }
    return value;
}

void seek_to(std::ifstream& input, std::uint64_t offset) {
    if (!input.seekg(static_cast<std::streamoff>(offset))) {
        throw std::runtime_error("seek WAV failed");
    }
}

void read_exact(std::ifstream& input, std::uint8_t* bytes, std::size_t count) {
    if (!input.read(reinterpret_cast<char*>(bytes), static_cast<std::streamsize>(count))) {
        throw std::runtime_error("incomplete WAV or file read error");
    }
}

Wav read_wav_header(std::ifstream& input) {
    input.seekg(0, std::ios::end);
    const auto file_size = input.tellg();
    if (file_size < 12) {
        throw std::runtime_error("incomplete RIFF/WAVE header");
    }
    seek_to(input, 0);

    std::array<std::uint8_t, 12> riff;
    read_exact(input, riff.data(), riff.size());
    if (std::memcmp(riff.data(), "RIFF", 4) != 0 || std::memcmp(riff.data() + 8, "WAVE", 4) != 0) {
        throw std::runtime_error("input is not little-endian RIFF/WAVE");
    }
    const auto riff_end = std::uint64_t{8} + read_le(riff.data() + 4, 4);
    if (riff_end < riff.size() || riff_end > static_cast<std::uint64_t>(file_size)) {
        throw std::runtime_error("invalid RIFF size or truncated WAV");
    }

    Wav wav;
    for (auto offset = static_cast<std::uint64_t>(riff.size()); offset < riff_end;) {
        std::array<std::uint8_t, 8> chunk;
        if (riff_end - offset < chunk.size()) {
            throw std::runtime_error("incomplete WAV chunk header");
        }
        seek_to(input, offset);
        read_exact(input, chunk.data(), chunk.size());
        offset += chunk.size();
        const auto bytes = read_le(chunk.data() + 4, 4);
        const auto padded = static_cast<std::uint64_t>(bytes) + (bytes % 2);
        if (padded > riff_end - offset) {
            throw std::runtime_error("WAV chunk exceeds RIFF size");
        }

        if (std::memcmp(chunk.data(), "fmt ", 4) == 0) {
            std::array<std::uint8_t, 16> format;
            if (wav.channels != 0 || bytes < format.size()) {
                throw std::runtime_error("invalid or duplicate WAV format chunk");
            }
            read_exact(input, format.data(), format.size());
            wav.channels = read_le(format.data() + 2, 2);
            if (read_le(format.data(), 2) != 1 || (wav.channels != 1 && wav.channels != 2) ||
                read_le(format.data() + 4, 4) != audio::kRate || read_le(format.data() + 14, 2) != 16) {
                throw std::runtime_error("WAV must be 48000 Hz, S16_LE linear PCM, mono or stereo");
            }
            const auto frame_bytes = wav.channels * kSampleBytes;
            if (read_le(format.data() + 8, 4) != audio::kRate * frame_bytes ||
                read_le(format.data() + 12, 2) != frame_bytes) {
                throw std::runtime_error("inconsistent WAV frame size or byte rate");
            }
        } else if (std::memcmp(chunk.data(), "data", 4) == 0) {
            if (wav.data_offset != 0) {
                throw std::runtime_error("duplicate WAV data chunk");
            }
            wav.data_offset = offset;
            wav.data_bytes = bytes;
        }
        offset += padded;
    }
    if (wav.channels == 0 || wav.data_bytes == 0 || wav.data_bytes % (wav.channels * kSampleBytes) != 0) {
        throw std::runtime_error("WAV needs a format chunk and nonempty, frame-aligned PCM data");
    }
    return wav;
}

int decode_sample(const std::uint8_t* bytes) {
    const auto code = static_cast<int>(read_le(bytes, kSampleBytes));
    return code < kFullScale ? code : code - 2 * kFullScale;
}

int scan_peak(std::ifstream& input, const Wav& wav) {
    seek_to(input, wav.data_offset);
    std::array<std::uint8_t, 8192> block;
    int peak = 0;
    for (std::size_t remaining = wav.data_bytes; remaining != 0;) {
        const auto bytes = std::min(remaining, block.size());
        read_exact(input, block.data(), bytes);
        for (std::size_t i = 0; i < bytes; i += kSampleBytes) {
            peak = std::max(peak, std::abs(decode_sample(&block[i])));
        }
        remaining -= bytes;
    }
    return peak;
}

double parse_gain(std::string_view value) {
    constexpr auto error = "GAIN_DB must be a finite number from -96 to +96";
    if (!value.empty() && value.front() == '+') {
        value.remove_prefix(1);
        if (!value.empty() && value.front() == '-') {
            throw std::runtime_error(error);
        }
    }
    double gain = 0;
    const auto end = value.data() + value.size();
    const auto result = std::from_chars(value.data(), end, gain);
    if (result.ec != std::errc{} || result.ptr != end || !std::isfinite(gain) || gain < -96 || gain > 96) {
        throw std::runtime_error(error);
    }
    return gain;
}

double peak_dbfs(int peak) {
    return peak == 0 ? -std::numeric_limits<double>::infinity()
                     : 20 * std::log10(static_cast<double>(peak) / kFullScale);
}

bool write_frames(snd_pcm_t* pcm, const std::uint8_t* samples, snd_pcm_uframes_t count,
                  std::uint64_t frame_offset, audio::XrunRecovery& recovery, bool cancel_on_stdin) {
    int input_wait_ms = 0;
    while (count != 0) {
        if (cancel_on_stdin && audio::stdin_requested_stop(input_wait_ms)) {
            return false;
        }
        input_wait_ms = 0;
        const auto written = snd_pcm_writei(pcm, samples, count);
        if (cancel_on_stdin && (written == -EAGAIN || written == -EINTR)) {
            input_wait_ms = written == -EAGAIN ? kRetryWaitMs : 0;
            continue;
        }
        if (written == -EPIPE) {
            recovery.recover(pcm, frame_offset);
            continue;
        }
        if (written < 0) {
            audio::check_alsa(static_cast<int>(written), "write playback frames");
        }
        if (written == 0) {
            throw std::runtime_error("playback accepted no frames");
        }
        recovery.on_frame_progress();
        samples += written * kOutputFrameBytes;
        frame_offset += static_cast<std::uint64_t>(written);
        count -= static_cast<snd_pcm_uframes_t>(written);
    }
    return true;
}

bool drain_frames(snd_pcm_t* pcm, bool cancel_on_stdin) {
    int input_wait_ms = 0;
    for (;;) {
        if (cancel_on_stdin && audio::stdin_requested_stop(input_wait_ms)) {
            return false;
        }
        const auto result = snd_pcm_drain(pcm);
        if (cancel_on_stdin && result == -EAGAIN && snd_pcm_state(pcm) == SND_PCM_STATE_SETUP) {
            // The Linux drain ioctl can return EAGAIN in nonblocking mode
            // even after the device has finished playing the queued frames.
            return true;
        }
        if (cancel_on_stdin && (result == -EAGAIN || result == -EINTR)) {
            // A nonblocking drain can still have queued samples. Wait on stdin
            // between attempts so playback can finish without a busy loop.
            input_wait_ms = result == -EAGAIN ? kRetryWaitMs : 0;
            continue;
        }
        audio::check_alsa(result, "drain playback PCM");
        return true;
    }
}

bool cancel_playback(snd_pcm_t* pcm, const audio::XrunRecovery& recovery) {
    audio::check_alsa(snd_pcm_drop(pcm), "cancel playback PCM");
    recovery.print_summary();
    std::cout << "Playback cancelled\n" << std::flush;
    return false;
}

bool play(const char* device, const char* path, double requested_db, bool cancel_on_stdin) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        throw std::runtime_error(std::string("open WAV ") + path + " failed");
    }
    const auto wav = read_wav_header(input);
    const auto input_peak = scan_peak(input, wav);
    const auto requested_gain = std::pow(10.0, requested_db / 20);
    auto gain = requested_gain;
    if (requested_gain > 1 && input_peak != 0) {
        const auto gain_with_headroom = static_cast<double>(kGainPeakLimit) / input_peak;
        gain = std::min(requested_gain, std::max(1.0, gain_with_headroom));
    }

    const auto input_frame_bytes = wav.channels * kSampleBytes;
    const auto total_frames = wav.data_bytes / input_frame_bytes;
    std::cout << "Playback device=" << device << " input_channels=" << wav.channels
              << " frames=" << total_frames << '\n';
    std::cout << std::fixed << std::setprecision(2)
              << "Gain requested=" << requested_db << " dB applied=" << 20 * std::log10(gain)
              << " dB input_peak=" << peak_dbfs(input_peak) << " dBFS limited="
              << (gain < requested_gain ? "yes" : "no") << '\n';
    audio::print_params("Requested", audio::kAccess, audio::kFormat, audio::kRate, kOutputChannels,
                        audio::kRequestedPeriod, audio::kRequestedBuffer);

    seek_to(input, wav.data_offset);
    // Open in the desired mode before ALSA prepares the kernel substream.
    const auto pcm = audio::open_pcm(device, SND_PCM_STREAM_PLAYBACK, cancel_on_stdin ? SND_PCM_NONBLOCK : 0);
    const auto period = audio::configure_pcm(pcm.get(), kOutputChannels);
    const auto block_frames = std::min<snd_pcm_uframes_t>(period, total_frames);
    std::vector<std::uint8_t> source(block_frames * input_frame_bytes);
    std::vector<std::uint8_t> stereo(block_frames * kOutputFrameBytes);
    int output_peak = 0;
    std::uint64_t clipped_samples = 0;
    audio::XrunRecovery recovery("Playback");

    std::cout << "Playing " << total_frames << " frames\n" << std::flush;
    for (snd_pcm_uframes_t remaining = total_frames; remaining != 0;) {
        const auto count = std::min(remaining, block_frames);
        read_exact(input, source.data(), count * input_frame_bytes);
        for (snd_pcm_uframes_t frame = 0; frame < count; ++frame) {
            for (unsigned channel = 0; channel < kOutputChannels; ++channel) {
                const auto from = frame * input_frame_bytes + std::min(channel, wav.channels - 1) * kSampleBytes;
                const auto sample = std::lround(decode_sample(&source[from]) * gain);
                const auto limited = std::clamp(sample, static_cast<long>(kSampleMin),
                                                static_cast<long>(kSampleMax));
                clipped_samples += (sample != limited);
                output_peak = std::max(output_peak, std::abs(static_cast<int>(limited)));
                const auto code = static_cast<std::uint16_t>(limited);
                const auto to = frame * kOutputFrameBytes + channel * kSampleBytes;
                stereo[to] = static_cast<std::uint8_t>(code);
                stereo[to + 1] = static_cast<std::uint8_t>(code >> 8);
            }
        }
        if (!write_frames(pcm.get(), stereo.data(), count, total_frames - remaining, recovery, cancel_on_stdin)) {
            return cancel_playback(pcm.get(), recovery);
        }
        remaining -= count;
    }
    if (!drain_frames(pcm.get(), cancel_on_stdin)) {
        return cancel_playback(pcm.get(), recovery);
    }
    std::cout << "Played " << total_frames << " frames output_peak=" << peak_dbfs(output_peak)
              << " dBFS clipped_samples=" << clipped_samples << '\n';
    recovery.print_summary();
    return true;
}

}  // namespace

int main(int argc, char* argv[]) {
    const bool help = argc == 2 && std::string_view(argv[1]) == "--help";
    const bool cancel_on_stdin = argc >= 4 && std::string_view(argv[argc - 1]) == "--cancel-on-stdin";
    const int positional_argc = argc - static_cast<int>(cancel_on_stdin);
    if (help || positional_argc < 3 || positional_argc > 4) {
        auto& out = help ? std::cout : std::cerr;
        out << "Usage: " << argv[0] << " DEVICE INPUT.wav [GAIN_DB] [--cancel-on-stdin]\n"
            << "Example: " << argv[0] << " plughw:CARD=rockchipes8388,DEV=0 capture.wav\n";
        return help ? 0 : 2;
    }

    try {
        if (argv[1][0] == '\0' || argv[2][0] == '\0') {
            throw std::runtime_error("DEVICE and INPUT.wav must be nonempty");
        }
        const auto gain = positional_argc == 4 ? parse_gain(argv[3]) : 0.0;
        return play(argv[1], argv[2], gain, cancel_on_stdin) ? 0 : kCancelledExitCode;
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << '\n';
        return 1;
    }
}
