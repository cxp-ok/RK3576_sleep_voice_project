#pragma once

#include <alsa/asoundlib.h>

#include <cerrno>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>

namespace audio {

inline constexpr auto kAccess = SND_PCM_ACCESS_RW_INTERLEAVED;
inline constexpr auto kFormat = SND_PCM_FORMAT_S16_LE;
inline constexpr unsigned kRate = 48000;
inline constexpr snd_pcm_uframes_t kRequestedPeriod = 6000;
inline constexpr snd_pcm_uframes_t kRequestedBuffer = 24000;

inline void check_alsa(int result, const char* operation) {
    if (result < 0) {
        throw std::runtime_error(std::string(operation) + ": " + snd_strerror(result));
    }
}

using PcmHandle = std::unique_ptr<snd_pcm_t, decltype(&snd_pcm_close)>;

inline PcmHandle open_pcm(const char* device, snd_pcm_stream_t stream, int mode = 0) {
    snd_pcm_t* pcm = nullptr;
    check_alsa(snd_pcm_open(&pcm, device, stream, mode),
               stream == SND_PCM_STREAM_CAPTURE ? "open capture PCM" : "open playback PCM");
    return PcmHandle(pcm, snd_pcm_close);
}

class XrunRecovery {
public:
    explicit XrunRecovery(const char* stream) : stream_(stream) {}

    void recover(snd_pcm_t* pcm, std::uint64_t frame_offset) {
        const auto detected = Clock::now();
        if (consecutive_ == 0) {
            first_detected_ = detected;
        }
        ++xruns_;
        std::cerr << stream_ << " xrun event=" << xruns_ << " at_frame=" << frame_offset << '\n';
        if (consecutive_ == kMaxRecoveriesWithoutProgress) {
            throw std::runtime_error(std::string(stream_) +
                                     " xrun recovery budget exhausted without frame progress");
        }

        ++consecutive_;
        const int result = snd_pcm_recover(pcm, -EPIPE, 1);
        if (result < 0) {
            throw std::runtime_error(std::string(stream_) + " xrun recovery failed: " + snd_strerror(result));
        }
        ++recovered_;
        std::cerr << stream_ << " xrun recovered event=" << xruns_
                  << " recovery_us=" << elapsed_us(detected) << '\n';
    }

    void on_frame_progress() {
        if (consecutive_ != 0) {
            std::cerr << stream_ << " frames resumed after_us=" << elapsed_us(first_detected_) << '\n';
            consecutive_ = 0;
        }
    }

    void print_summary() const {
        std::cout << stream_ << " xruns=" << xruns_ << " recovered=" << recovered_ << '\n';
    }

    std::uint64_t xruns() const { return xruns_; }

private:
    using Clock = std::chrono::steady_clock;
    static constexpr unsigned kMaxRecoveriesWithoutProgress = 3;

    static auto elapsed_us(Clock::time_point start) -> std::chrono::microseconds::rep {
        return std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - start).count();
    }

    const char* stream_;
    std::uint64_t xruns_ = 0;
    std::uint64_t recovered_ = 0;
    unsigned consecutive_ = 0;
    Clock::time_point first_detected_{};
};

inline void print_params(const char* label, snd_pcm_access_t access, snd_pcm_format_t format,
                         unsigned rate, unsigned channels, snd_pcm_uframes_t period,
                         snd_pcm_uframes_t buffer) {
    std::cout << label << " access=" << snd_pcm_access_name(access)
              << " format=" << snd_pcm_format_name(format)
              << " rate=" << rate << " Hz channels=" << channels
              << " period=" << period << " frames buffer=" << buffer << " frames\n";
}

inline snd_pcm_uframes_t configure_pcm(snd_pcm_t* pcm, unsigned requested_channels) {
    snd_pcm_hw_params_t* params;
    snd_pcm_hw_params_alloca(&params);
    check_alsa(snd_pcm_hw_params_any(pcm, params), "initialize hardware parameters");
    check_alsa(snd_pcm_hw_params_set_access(pcm, params, kAccess), "set interleaved access");
    check_alsa(snd_pcm_hw_params_set_format(pcm, params, kFormat), "set S16_LE format");
    check_alsa(snd_pcm_hw_params_set_channels(pcm, params, requested_channels), "set channels");
    check_alsa(snd_pcm_hw_params_set_rate(pcm, params, kRate, 0), "set exact 48000 Hz rate");

    auto period = kRequestedPeriod;
    auto buffer = kRequestedBuffer;
    check_alsa(snd_pcm_hw_params_set_period_size_near(pcm, params, &period, nullptr),
               "request period size");
    check_alsa(snd_pcm_hw_params_set_buffer_size_near(pcm, params, &buffer),
               "request buffer size");
    check_alsa(snd_pcm_hw_params(pcm, params), "apply hardware parameters");
    check_alsa(snd_pcm_hw_params_current(pcm, params), "read applied hardware parameters");

    snd_pcm_access_t access;
    snd_pcm_format_t format;
    unsigned channels;
    unsigned rate;
    check_alsa(snd_pcm_hw_params_get_access(params, &access), "get access");
    check_alsa(snd_pcm_hw_params_get_format(params, &format), "get format");
    check_alsa(snd_pcm_hw_params_get_channels(params, &channels), "get channels");
    check_alsa(snd_pcm_hw_params_get_rate(params, &rate, nullptr), "get rate");
    check_alsa(snd_pcm_hw_params_get_period_size(params, &period, nullptr), "get period size");
    check_alsa(snd_pcm_hw_params_get_buffer_size(params, &buffer), "get buffer size");
    print_params("Negotiated", access, format, rate, channels, period, buffer);
    if (access != kAccess || format != kFormat || channels != requested_channels ||
        rate != kRate || period == 0 || buffer < period) {
        throw std::runtime_error("negotiated PCM parameters do not match the requested format");
    }
    return period;
}

}  // namespace audio
