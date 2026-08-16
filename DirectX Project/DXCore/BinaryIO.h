#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <type_traits>
#include <vector>

namespace dx
{
enum class BinaryError
{
    None,
    OpenFailed,
    IoError,
    UnexpectedEof,
    FileTooLarge,
    InvalidLength,
    InvalidFormat,
    VerificationFailed,
    ReplaceFailed,
};

struct BinaryStatus
{
    BinaryError error = BinaryError::None;
    std::string message;
    std::uint64_t offset = 0;

    [[nodiscard]] bool Ok() const noexcept { return error == BinaryError::None; }
    explicit operator bool() const noexcept { return Ok(); }
};

using BinaryReadResult = BinaryStatus;
using BinaryWriteResult = BinaryStatus;

class BinaryReader
{
public:
    static constexpr std::uint64_t DefaultMaxFileSize = 1024ull * 1024ull * 1024ull;
    static constexpr std::uint32_t DefaultMaxStringLength = 1024u * 1024u;

    explicit BinaryReader(const std::filesystem::path& path,
                          std::uint64_t maxFileSize = DefaultMaxFileSize);

    [[nodiscard]] bool IsOpen() const noexcept;
    [[nodiscard]] std::uint64_t Size() const noexcept { return size_; }
    [[nodiscard]] std::uint64_t Offset() const noexcept { return offset_; }
    [[nodiscard]] std::uint64_t Remaining() const noexcept;
    [[nodiscard]] const BinaryReadResult& Result() const noexcept { return result_; }

    bool ReadBytes(void* destination, std::uint64_t byteCount);
    bool Skip(std::uint64_t byteCount);
    bool ReadString(std::string& value,
                    std::uint32_t maxLength = DefaultMaxStringLength);

    template <typename T>
    bool Read(T& value)
    {
        static_assert(std::is_trivially_copyable_v<T>, "BinaryReader::Read requires POD data");
        return ReadBytes(&value, sizeof(T));
    }

    template <typename T>
    bool ReadVector(std::vector<T>& values, std::uint64_t count,
                    std::uint64_t maxCount = 64ull * 1024ull * 1024ull)
    {
        static_assert(std::is_trivially_copyable_v<T>, "BinaryReader::ReadVector requires POD data");
        if (count > maxCount || count > (std::numeric_limits<std::uint64_t>::max)() / sizeof(T))
            return Fail(BinaryError::InvalidLength, "array length exceeds the configured limit");

        values.resize(static_cast<std::size_t>(count));
        if (values.empty())
            return true;
        return ReadBytes(values.data(), count * sizeof(T));
    }

private:
    bool Fail(BinaryError error, std::string message);

    std::ifstream stream_;
    std::uint64_t size_ = 0;
    std::uint64_t offset_ = 0;
    BinaryReadResult result_;
};

class BinaryWriter
{
public:
    explicit BinaryWriter(const std::filesystem::path& path);

    [[nodiscard]] bool IsOpen() const noexcept;
    [[nodiscard]] std::uint64_t Offset() const noexcept { return offset_; }
    [[nodiscard]] const BinaryWriteResult& Result() const noexcept { return result_; }

    bool WriteBytes(const void* source, std::uint64_t byteCount);
    bool WriteString(const std::string& value,
                     std::uint32_t maxLength = BinaryReader::DefaultMaxStringLength);
    bool Flush();

    template <typename T>
    bool Write(const T& value)
    {
        static_assert(std::is_trivially_copyable_v<T>, "BinaryWriter::Write requires POD data");
        return WriteBytes(&value, sizeof(T));
    }

    template <typename T>
    bool WriteVector(const std::vector<T>& values)
    {
        static_assert(std::is_trivially_copyable_v<T>, "BinaryWriter::WriteVector requires POD data");
        if (values.empty())
            return true;
        return WriteBytes(values.data(), values.size() * sizeof(T));
    }

private:
    bool Fail(BinaryError error, std::string message);

    std::ofstream stream_;
    std::uint64_t offset_ = 0;
    BinaryWriteResult result_;
};
} // namespace dx
