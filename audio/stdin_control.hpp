#pragma once

#include <poll.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <stdexcept>
#include <string>

namespace audio {

inline bool stdin_requested_stop(int initial_wait_ms = 0) {
    // Read one byte at a time so input following the stop newline stays queued.
    // Bound the work per check if stdin keeps delivering data without a newline.
    constexpr unsigned kMaxInputBytesPerCheck = 256;
    pollfd input{STDIN_FILENO, POLLIN, 0};
    for (unsigned i = 0; i < kMaxInputBytesPerCheck; ++i) {
        int ready;
        do {
            ready = poll(&input, 1, initial_wait_ms);
        } while (ready < 0 && errno == EINTR);
        initial_wait_ms = 0;
        if (ready < 0) {
            throw std::runtime_error(std::string("poll stdin: ") + std::strerror(errno));
        }
        if (ready == 0) {
            return false;
        }
        if ((input.revents & (POLLIN | POLLHUP)) == 0) {
            throw std::runtime_error("stdin is not readable");
        }

        char byte;
        ssize_t count;
        do {
            count = read(STDIN_FILENO, &byte, 1);
        } while (count < 0 && errno == EINTR);
        if (count < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                return false;
            }
            throw std::runtime_error(std::string("read stdin: ") + std::strerror(errno));
        }
        if (count == 0 || byte == '\n') {
            return true;
        }
    }
    return false;
}

}  // namespace audio
