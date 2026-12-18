#pragma once
#include <cstddef>
#include <cstdint>
#include <span>
namespace util::cobs {
enum class Status : std::uint8_t { Ok, OutputTooSmall, MalformedInput };
[[nodiscard]] inline Status encode(std::span<const std::uint8_t> input,
    std::span<std::uint8_t> output, std::size_t& written) noexcept {
    written = 0;
    if (output.empty()) return Status::OutputTooSmall;
    std::size_t readIndex = 0, writeIndex = 1, codeIndex = 0;
    std::uint8_t code = 1;
    while (readIndex < input.size()) {
        if (input[readIndex] == 0) {
            output[codeIndex] = code;
            if (writeIndex >= output.size()) return Status::OutputTooSmall;
            codeIndex = writeIndex++;
            code = 1;
            ++readIndex;
        } else {
            if (writeIndex >= output.size()) return Status::OutputTooSmall;
            output[writeIndex++] = input[readIndex++];
            ++code;
            if (code == 0xFFu) {
                output[codeIndex] = code;
                if (writeIndex >= output.size()) return Status::OutputTooSmall;
                codeIndex = writeIndex++;
                code = 1;
            }
        }
    }
    output[codeIndex] = code;
    written = writeIndex;
    return Status::Ok;
}
[[nodiscard]] inline Status decodeInPlace(std::span<std::uint8_t> buffer,
    std::size_t& written) noexcept {
    written = 0;
    if (buffer.empty()) return Status::MalformedInput;
    std::size_t readIndex = 0, writeIndex = 0;
    while (readIndex < buffer.size()) {
        const std::uint8_t code = buffer[readIndex++];
        if (code == 0) return Status::MalformedInput;
        const std::size_t copyCount = static_cast<std::size_t>(code - 1u);
        if (copyCount > buffer.size() - readIndex) return Status::MalformedInput;
        for (std::size_t i = 0; i < copyCount; ++i) {
            const auto byte = buffer[readIndex++];
            if (byte == 0) return Status::MalformedInput;
            buffer[writeIndex++] = byte;
        }
        if (code != 0xFFu && readIndex < buffer.size())
            buffer[writeIndex++] = 0;
    }
    written = writeIndex;
    return Status::Ok;
}
} // namespace util::cobs
