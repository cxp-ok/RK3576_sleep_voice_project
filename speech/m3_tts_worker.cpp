#include <sherpa-onnx/c-api/c-api.h>

#include <array>
#include <chrono>
#include <clocale>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <cwchar>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>

namespace {

using Clock = std::chrono::steady_clock;
namespace fs = std::filesystem;

using Tts = std::unique_ptr<const SherpaOnnxOfflineTts,
                            decltype(&SherpaOnnxDestroyOfflineTts)>;
using Audio = std::unique_ptr<const SherpaOnnxGeneratedAudio,
                              decltype(&SherpaOnnxDestroyOfflineTtsGeneratedAudio)>;

double seconds(Clock::duration duration) {
    return std::chrono::duration<double>(duration).count();
}

bool read_line(std::string& line, const std::string& field) {
    std::array<char, 4096> buffer;
    std::cin.getline(buffer.data(), buffer.size());
    const auto count = std::cin.gcount();
    if (std::cin.bad()) {
        throw std::runtime_error("failed to read " + field);
    }
    if (std::cin.eof()) {
        if (count == 0) {
            return false;
        }
        throw std::runtime_error("missing newline after " + field);
    }
    if (std::cin.fail()) {
        throw std::runtime_error(field + " exceeds the input line limit");
    }
    // getline counts the delimiter but does not store it.
    line.assign(buffer.data(), static_cast<std::size_t>(count - 1));
    if (line.empty() || line.find('\0') != std::string::npos) {
        throw std::runtime_error(field + " is empty or contains a NUL byte");
    }
    return true;
}

void validate_text(const std::string& text) {
    if (text.size() > 1024) {
        throw std::runtime_error("text exceeds 1024 UTF-8 bytes");
    }

    std::mbstate_t state{};
    for (std::size_t offset = 0; offset < text.size();) {
        const auto remaining = text.size() - offset;
        wchar_t character{};
        const auto length = std::mbrtowc(&character, text.data() + offset, remaining, &state);
        // glibc also decodes historical UTF-8 sequences beyond Unicode's range.
        if (length == 0 || length > 4 || static_cast<std::uint32_t>(character) > 0x10FFFFU) {
            throw std::runtime_error("text contains invalid UTF-8");
        }
        offset += length;
    }
}

void run(const fs::path& model_directory) {
    const std::string model = (model_directory / "model.onnx").string();
    const std::string lexicon = (model_directory / "lexicon.txt").string();
    const std::string tokens = (model_directory / "tokens.txt").string();
    const std::string phone_rules = (model_directory / "phone.fst").string();
    const std::string date_rules = (model_directory / "date.fst").string();
    const std::string number_rules = (model_directory / "number.fst").string();
    for (const auto* path : {&model, &lexicon, &tokens, &phone_rules, &date_rules, &number_rules}) {
        if (!fs::is_regular_file(*path)) {
            throw std::runtime_error("missing TTS asset " + *path);
        }
    }
    const std::string rules = phone_rules + ',' + date_rules + ',' + number_rules;

    // The zero-initialized fields use the v1.12.25 C API defaults matching the CLI.
    SherpaOnnxOfflineTtsConfig config{};
    config.model.vits.model = model.c_str();
    config.model.vits.lexicon = lexicon.c_str();
    config.model.vits.tokens = tokens.c_str();
    config.model.provider = "cpu";
    config.model.num_threads = 2;
    config.rule_fsts = rules.c_str();

    const auto init_start = Clock::now();
    const Tts tts(SherpaOnnxCreateOfflineTts(&config), SherpaOnnxDestroyOfflineTts);
    const auto init_end = Clock::now();
    if (!tts) {
        throw std::runtime_error("could not initialize MeloTTS from " + model_directory.string());
    }
    const auto sample_rate = SherpaOnnxOfflineTtsSampleRate(tts.get());
    if (sample_rate <= 0) {
        throw std::runtime_error("TTS model reports an invalid sample rate");
    }
    std::cout << std::fixed << std::setprecision(6)
              << "ready\t" << seconds(init_end - init_start) << std::endl;

    std::string output;
    std::string text;
    while (read_line(output, "output WAV path")) {
        if (!fs::path(output).is_absolute()) {
            throw std::runtime_error("output WAV path must be absolute");
        }
        if (!read_line(text, "text")) {
            throw std::runtime_error("missing text after output WAV path");
        }
        validate_text(text);

        const auto generate_start = Clock::now();
        const Audio audio(SherpaOnnxOfflineTtsGenerate(tts.get(), text.c_str(), 0, 1.0F),
                          SherpaOnnxDestroyOfflineTtsGeneratedAudio);
        const auto generate_end = Clock::now();
        if (!audio || !audio->samples || audio->n <= 0 || audio->sample_rate != sample_rate) {
            throw std::runtime_error("TTS generation did not return valid audio");
        }

        const auto write_start = Clock::now();
        if (!SherpaOnnxWriteWave(audio->samples, audio->n, sample_rate, output.c_str())) {
            throw std::runtime_error("failed to write WAV " + output);
        }
        const auto write_end = Clock::now();
        if (fs::file_size(output) != static_cast<std::uintmax_t>(SherpaOnnxWaveFileSize(audio->n))) {
            throw std::runtime_error("incomplete WAV " + output);
        }
        std::cout << "ok\t" << seconds(generate_end - generate_start) << '\t'
                  << seconds(write_end - write_start) << std::endl;
    }
}

}  // namespace

int main(int argc, char* argv[]) {
    if (argc != 2 || argv[1][0] == '\0') {
        std::cerr << "Usage: m3_tts_worker MODEL_DIRECTORY\n";
        return EXIT_FAILURE;
    }

    try {
        if (!std::setlocale(LC_CTYPE, "C.UTF-8")) {
            throw std::runtime_error("C.UTF-8 locale is required to validate text");
        }
        if (std::string(argv[1]).find(',') != std::string::npos) {
            throw std::runtime_error("model directory cannot contain a comma in the FST path list");
        }
#ifdef SIGPIPE
        std::signal(SIGPIPE, SIG_IGN);
#endif
        std::cin.tie(nullptr);
        std::cerr.tie(nullptr);
        std::cout.exceptions(std::ios::badbit | std::ios::failbit);
        run(argv[1]);
    } catch (const std::exception& error) {
        std::cerr << "m3_tts_worker: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
