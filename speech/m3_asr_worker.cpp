#include <sherpa-onnx/c-api/c-api.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using Clock = std::chrono::steady_clock;
namespace fs = std::filesystem;

constexpr int kSampleRate = 16000;
constexpr int kSampleBytes = 2;
constexpr int kFullScale = 32768;
constexpr std::size_t kVadWindow = 512;
constexpr std::size_t kVadV5Context = 64;
// A quiet first syllable may start well before the first confident window.
constexpr std::size_t kVadLeadingPadding = kSampleRate * 3 / 4;
constexpr std::size_t kVadTrailingPadding = kSampleRate / 4;
constexpr float kVadQuietPeak = 0.001F;  // -60 dBFS
constexpr float kVadTargetPeak = 0.25F;  // About -12 dBFS
constexpr float kVadMaxGain = 16.0F;

using Recognizer = std::unique_ptr<const SherpaOnnxOfflineRecognizer,
                                   decltype(&SherpaOnnxDestroyOfflineRecognizer)>;
using Stream = std::unique_ptr<const SherpaOnnxOfflineStream,
                               decltype(&SherpaOnnxDestroyOfflineStream)>;
using Result = std::unique_ptr<const SherpaOnnxOfflineRecognizerResult,
                               decltype(&SherpaOnnxDestroyOfflineRecognizerResult)>;
using Vad = std::unique_ptr<const SherpaOnnxVoiceActivityDetector,
                            decltype(&SherpaOnnxDestroyVoiceActivityDetector)>;
using Segment = std::unique_ptr<const SherpaOnnxSpeechSegment,
                                decltype(&SherpaOnnxDestroySpeechSegment)>;

struct SampleRange {
    std::size_t start = 0;
    std::size_t end = 0;

    std::size_t size() const { return end - start; }
};

struct VadResult {
    SampleRange range;
    double elapsed_seconds;
    float gain;
    bool detected;
    bool fallback;
};

double seconds(Clock::duration duration) {
    return std::chrono::duration<double>(duration).count();
}

bool read_wav_path(std::string& path) {
    std::array<char, 4096> buffer;
    std::cin.getline(buffer.data(), buffer.size());
    const auto count = std::cin.gcount();
    if (std::cin.bad()) {
        throw std::runtime_error("failed to read input WAV path");
    }
    if (std::cin.eof()) {
        if (count == 0) {
            return false;
        }
        throw std::runtime_error("missing newline after input WAV path");
    }
    if (std::cin.fail()) {
        throw std::runtime_error("input WAV path exceeds the input line limit");
    }
    // getline counts the delimiter but does not store it.
    path.assign(buffer.data(), static_cast<std::size_t>(count - 1));
    if (path.find('\0') != std::string::npos || !fs::path(path).is_absolute()) {
        throw std::runtime_error("input WAV path must be absolute and contain no NUL bytes");
    }
    return true;
}

std::uint32_t read_le(const std::uint8_t* bytes, unsigned count) {
    std::uint32_t value = 0;
    for (unsigned i = 0; i < count; ++i) {
        value |= static_cast<std::uint32_t>(bytes[i]) << (8 * i);
    }
    return value;
}

void read_exact(std::ifstream& input, std::uint8_t* destination, std::size_t size) {
    if (!input.read(reinterpret_cast<char*>(destination), static_cast<std::streamsize>(size))) {
        throw std::runtime_error("truncated WAV or file read error");
    }
}

std::string_view chunk_id(const std::uint8_t* bytes) {
    return {reinterpret_cast<const char*>(bytes), 4};
}

std::vector<float> read_wav_samples(const std::string& path) {
    // The public SherpaOnnxReadWave API does not expose the source channel count
    // or PCM width, so validate and read the mono PCM in a single file open.
    if (!fs::is_regular_file(path)) {
        throw std::runtime_error("input WAV is not a regular file");
    }
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    const auto file_size = input.tellg();
    if (file_size < 12) {
        throw std::runtime_error("missing or incomplete RIFF/WAVE header");
    }
    input.seekg(0);

    std::array<std::uint8_t, 12> riff;
    read_exact(input, riff.data(), riff.size());
    const auto riff_end = std::uint64_t{8} + read_le(riff.data() + 4, 4);
    if (chunk_id(riff.data()) != "RIFF" || chunk_id(riff.data() + 8) != "WAVE" ||
        riff_end < riff.size() || riff_end > static_cast<std::uint64_t>(file_size)) {
        throw std::runtime_error("invalid RIFF/WAVE header or size");
    }

    bool format_seen = false;
    std::uint64_t data_offset = 0;
    std::uint32_t data_bytes = 0;
    for (auto offset = static_cast<std::uint64_t>(riff.size()); offset < riff_end;) {
        std::array<std::uint8_t, 8> chunk;
        if (riff_end - offset < chunk.size()) {
            throw std::runtime_error("incomplete WAV chunk header");
        }
        input.seekg(static_cast<std::streamoff>(offset));
        read_exact(input, chunk.data(), chunk.size());
        offset += chunk.size();
        const auto bytes = read_le(chunk.data() + 4, 4);
        const auto padded = static_cast<std::uint64_t>(bytes) + bytes % 2;
        if (padded > riff_end - offset) {
            throw std::runtime_error("WAV chunk exceeds RIFF size");
        }

        const auto id = chunk_id(chunk.data());
        if (id == "fmt ") {
            std::array<std::uint8_t, 16> format;
            if (format_seen || bytes < format.size()) {
                throw std::runtime_error("invalid or duplicate WAV format chunk");
            }
            read_exact(input, format.data(), format.size());
            if (read_le(format.data(), 2) != 1 || read_le(format.data() + 2, 2) != 1 ||
                read_le(format.data() + 4, 4) != kSampleRate ||
                read_le(format.data() + 8, 4) != kSampleRate * kSampleBytes ||
                read_le(format.data() + 12, 2) != kSampleBytes ||
                read_le(format.data() + 14, 2) != 16) {
                throw std::runtime_error("WAV must be 16000 Hz, S16_LE PCM, mono");
            }
            format_seen = true;
        } else if (id == "data") {
            if (data_offset != 0) {
                throw std::runtime_error("duplicate WAV data chunk");
            }
            data_offset = offset;
            data_bytes = bytes;
        }
        offset += padded;
    }
    if (!format_seen || data_bytes == 0 || data_bytes % kSampleBytes != 0) {
        throw std::runtime_error("WAV must contain a format chunk and nonempty, frame-aligned PCM");
    }

    input.seekg(static_cast<std::streamoff>(data_offset));
    std::vector<std::uint8_t> pcm(data_bytes);
    read_exact(input, pcm.data(), pcm.size());
    std::vector<float> samples;
    samples.reserve(data_bytes / kSampleBytes);
    for (std::size_t i = 0; i < pcm.size(); i += kSampleBytes) {
        const auto code = static_cast<int>(read_le(pcm.data() + i, kSampleBytes));
        const int value = code < kFullScale ? code : code - 2 * kFullScale;
        samples.push_back(static_cast<float>(value) / kFullScale);
    }
    return samples;
}

Vad create_vad(const char* model_path) {
    if (model_path == nullptr) {
        return Vad(nullptr, SherpaOnnxDestroyVoiceActivityDetector);
    }
    if (!fs::is_regular_file(model_path)) {
        throw std::runtime_error(std::string("missing Silero VAD model ") + model_path);
    }
    SherpaOnnxVadModelConfig config{};
    config.silero_vad.model = model_path;
    config.silero_vad.threshold = 0.5F;
    config.silero_vad.min_silence_duration = 0.25F;
    config.silero_vad.min_speech_duration = 0.20F;
    config.silero_vad.max_speech_duration = 30.0F;
    config.silero_vad.window_size = kVadWindow;
    config.sample_rate = kSampleRate;
    config.num_threads = 1;
    config.provider = "cpu";

    Vad vad(SherpaOnnxCreateVoiceActivityDetector(&config, 40.0F),
            SherpaOnnxDestroyVoiceActivityDetector);
    if (!vad) {
        throw std::runtime_error(std::string("could not initialize Silero VAD from ") + model_path);
    }
    return vad;
}

SampleRange speech_range(const SherpaOnnxVoiceActivityDetector* vad,
                         const std::vector<float>& samples, float gain) {
    SherpaOnnxVoiceActivityDetectorReset(vad);
    const auto input_frames = samples.size();
    auto first = input_frames;
    std::size_t last = 0;
    const auto collect_segments = [&] {
        while (!SherpaOnnxVoiceActivityDetectorEmpty(vad)) {
            const Segment segment(SherpaOnnxVoiceActivityDetectorFront(vad),
                                  SherpaOnnxDestroySpeechSegment);
            SherpaOnnxVoiceActivityDetectorPop(vad);
            if (!segment || segment->start < 0 || segment->n <= 0) {
                throw std::runtime_error("Silero VAD returned an invalid speech segment");
            }
            const auto start = static_cast<std::size_t>(segment->start);
            if (start < input_frames) {
                first = std::min(first, start);
                last = std::max(last, std::min(input_frames, start + segment->n));
            }
        }
    };

    // The pinned detector combines decisions made by one call. Feed one step
    // at a time so a silent window can close the preceding speech segment.
    std::array<float, kVadWindow> window;
    for (std::size_t offset = 0; offset < input_frames; offset += kVadWindow) {
        const auto count = std::min(kVadWindow, input_frames - offset);
        std::transform(samples.begin() + offset, samples.begin() + offset + count, window.begin(),
                       [gain](float sample) { return sample * gain; });
        std::fill(window.begin() + count, window.end(), 0.0F);
        SherpaOnnxVoiceActivityDetectorAcceptWaveform(vad, window.data(), window.size());
        collect_segments();
    }
    // Flush only finalizes active speech. v5 needs 64 more samples to score
    // the final step. The k2-fsa export buffers these without scoring them.
    const std::array<float, kVadV5Context> context{};
    SherpaOnnxVoiceActivityDetectorAcceptWaveform(vad, context.data(), context.size());
    SherpaOnnxVoiceActivityDetectorFlush(vad);
    collect_segments();

    if (first == input_frames) {
        return {};
    }
    // Read back the original contiguous span so internal pauses are preserved.
    return {first - std::min(first, kVadLeadingPadding),
            std::min(input_frames, last + kVadTrailingPadding)};
}

VadResult detect_speech(const SherpaOnnxVoiceActivityDetector* vad, const std::vector<float>& samples) {
    const auto started = Clock::now();
    float peak = 0.0F;
    for (const float sample : samples) {
        peak = std::max(peak, std::abs(sample));
    }
    const bool has_signal = peak >= kVadQuietPeak;
    const float gain = has_signal ? std::clamp(kVadTargetPeak / peak, 1.0F, kVadMaxGain) : 1.0F;
    auto range = speech_range(vad, samples, gain);
    const bool detected = range.size() != 0;
    const bool fallback = !detected && has_signal;
    if (fallback) {
        range = {0, samples.size()};
    }
    return {range, seconds(Clock::now() - started), gain, detected, fallback};
}

void write_result_json(std::string_view text, std::size_t input_frames,
                       const std::optional<VadResult>& vad) {
    constexpr char hex[] = "0123456789abcdef";
    std::cout << "{\"text\":\"";
    for (const unsigned char byte : text) {
        if (byte == '"' || byte == '\\') {
            std::cout.put('\\').put(static_cast<char>(byte));
        } else if (byte < 0x20) {
            std::cout << "\\u00" << hex[byte >> 4] << hex[byte & 0x0f];
        } else {
            std::cout.put(static_cast<char>(byte));
        }
    }
    std::cout << '"';
    if (vad) {
        std::cout << ",\"input_frames\":" << input_frames
                  << ",\"asr_frames\":" << vad->range.size()
                  << ",\"asr_start_sample\":" << vad->range.start
                  << ",\"asr_end_sample\":" << vad->range.end
                  << ",\"vad_s\":" << vad->elapsed_seconds
                  << ",\"vad_gain\":" << vad->gain
                  << ",\"vad_fallback\":" << (vad->fallback ? "true" : "false")
                  << ",\"speech_detected\":" << (vad->detected ? "true" : "false");
    }
    std::cout << '}';
}

void run(const fs::path& model_directory, const char* vad_model_path) {
    const std::string model = (model_directory / "model.int8.onnx").string();
    const std::string tokens = (model_directory / "tokens.txt").string();
    for (const auto* asset : {&model, &tokens}) {
        if (!fs::is_regular_file(*asset)) {
            throw std::runtime_error("missing ASR asset " + *asset);
        }
    }

    SherpaOnnxOfflineRecognizerConfig config{};
    config.feat_config.sample_rate = kSampleRate;
    config.feat_config.feature_dim = 80;
    config.model_config.sense_voice.model = model.c_str();
    config.model_config.sense_voice.language = "zh";
    config.model_config.sense_voice.use_itn = 1;
    config.model_config.tokens = tokens.c_str();
    config.model_config.num_threads = 2;
    config.model_config.provider = "cpu";
    config.decoding_method = "greedy_search";

    const auto vad = create_vad(vad_model_path);
    const auto init_start = Clock::now();
    const Recognizer recognizer(SherpaOnnxCreateOfflineRecognizer(&config),
                                SherpaOnnxDestroyOfflineRecognizer);
    const auto init_end = Clock::now();
    if (!recognizer) {
        throw std::runtime_error("could not initialize SenseVoice from " + model_directory.string());
    }
    std::cout << std::fixed << std::setprecision(6)
              << "ready\t" << seconds(init_end - init_start) << std::endl;

    std::string path;
    while (read_wav_path(path)) {
        try {
            const auto start = Clock::now();
            const auto samples = read_wav_samples(path);
            const auto read_end = Clock::now();
            auto asr_elapsed = read_end - start;
            SampleRange range{0, samples.size()};
            std::optional<VadResult> vad_result;
            if (vad) {
                vad_result = detect_speech(vad.get(), samples);
                range = vad_result->range;
            }
            Result result(nullptr, SherpaOnnxDestroyOfflineRecognizerResult);
            if (range.size() != 0) {
                const auto decode_start = Clock::now();
                const Stream stream(SherpaOnnxCreateOfflineStream(recognizer.get()),
                                    SherpaOnnxDestroyOfflineStream);
                if (!stream) {
                    throw std::runtime_error("could not create SenseVoice stream");
                }
                SherpaOnnxAcceptWaveformOffline(stream.get(), kSampleRate, samples.data() + range.start,
                                              static_cast<std::int32_t>(range.size()));
                const auto* stream_ptr = stream.get();
                SherpaOnnxDecodeMultipleOfflineStreams(recognizer.get(), &stream_ptr, 1);
                asr_elapsed += Clock::now() - decode_start;

                result.reset(SherpaOnnxGetOfflineStreamResult(stream.get()));
                if (!result || !result->text) {
                    throw std::runtime_error("SenseVoice did not return a transcript field");
                }
            }
            std::cout << "ok\t" << seconds(asr_elapsed) << '\t';
            write_result_json(result ? result->text : "", samples.size(), vad_result);
            std::cout << std::endl;
        } catch (const std::exception& error) {
            throw std::runtime_error(path + ": " + error.what());
        }
    }
}

}  // namespace

int main(int argc, char* argv[]) {
    if ((argc != 2 && argc != 3) || argv[1][0] == '\0' || (argc == 3 && argv[2][0] == '\0')) {
        std::cerr << "Usage: m3_asr_worker MODEL_DIRECTORY [SILERO_VAD_ONNX]\n";
        return EXIT_FAILURE;
    }
    try {
#ifdef SIGPIPE
        std::signal(SIGPIPE, SIG_IGN);
#endif
        std::cin.tie(nullptr);
        std::cerr.tie(nullptr);
        std::cout.exceptions(std::ios::badbit | std::ios::failbit);
        run(argv[1], argc == 3 ? argv[2] : nullptr);
    } catch (const std::exception& error) {
        std::cerr << "m3_asr_worker: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
