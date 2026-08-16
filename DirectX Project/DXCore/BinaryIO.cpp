#include "BinaryIO.h"

#include <bit>
#include <system_error>

namespace dx
{
static_assert(std::endian::native == std::endian::little,
              "DX_MapTool binary formats require a little-endian host");

BinaryReader::BinaryReader(const std::filesystem::path& path, std::uint64_t maxFileSize)
{
    std::error_code error;
    const auto fileSize = std::filesystem::file_size(path, error);
    if (error)
    {
        Fail(BinaryError::OpenFailed, "unable to query file size: " + error.message());
        return;
    }
    if (fileSize > maxFileSize)
    {
        Fail(BinaryError::FileTooLarge, "file exceeds the configured size limit");
        return;
    }

    stream_.open(path, std::ios::binary);
    if (!stream_)
    {
        Fail(BinaryError::OpenFailed, "unable to open file for reading");
        return;
    }
    size_ = fileSize;
}

bool BinaryReader::IsOpen() const noexcept
{
    return stream_.is_open() && result_.Ok();
}

std::uint64_t BinaryReader::Remaining() const noexcept
{
    return offset_ <= size_ ? size_ - offset_ : 0;
}

bool BinaryReader::ReadBytes(void* destination, std::uint64_t byteCount)
{
    if (!result_)
        return false;
    if (byteCount > Remaining())
        return Fail(BinaryError::UnexpectedEof, "read extends past end of file");
    if (byteCount == 0)
        return true;
    if (byteCount > static_cast<std::uint64_t>((std::numeric_limits<std::streamsize>::max)()))
        return Fail(BinaryError::InvalidLength, "read is too large for the stream implementation");

    stream_.read(static_cast<char*>(destination), static_cast<std::streamsize>(byteCount));
    if (stream_.gcount() != static_cast<std::streamsize>(byteCount))
        return Fail(BinaryError::UnexpectedEof, "short read");
    offset_ += byteCount;
    return true;
}

bool BinaryReader::Skip(std::uint64_t byteCount)
{
    if (!result_)
        return false;
    if (byteCount > Remaining())
        return Fail(BinaryError::UnexpectedEof, "skip extends past end of file");
    stream_.seekg(static_cast<std::streamoff>(byteCount), std::ios::cur);
    if (!stream_)
        return Fail(BinaryError::IoError, "seek failed");
    offset_ += byteCount;
    return true;
}

bool BinaryReader::ReadString(std::string& value, std::uint32_t maxLength)
{
    std::uint32_t length = 0;
    if (!Read(length))
        return false;
    if (length > maxLength)
        return Fail(BinaryError::InvalidLength, "string length exceeds the configured limit");
    if (length > Remaining())
        return Fail(BinaryError::UnexpectedEof, "string data is truncated");

    value.resize(length);
    return length == 0 || ReadBytes(value.data(), length);
}

bool BinaryReader::Fail(BinaryError error, std::string message)
{
    if (result_.Ok())
    {
        result_.error = error;
        result_.message = std::move(message);
        result_.offset = offset_;
    }
    return false;
}

BinaryWriter::BinaryWriter(const std::filesystem::path& path)
{
    std::error_code error;
    if (const auto parent = path.parent_path(); !parent.empty())
        std::filesystem::create_directories(parent, error);
    if (error)
    {
        Fail(BinaryError::OpenFailed, "unable to create output directory: " + error.message());
        return;
    }

    stream_.open(path, std::ios::binary | std::ios::trunc);
    if (!stream_)
        Fail(BinaryError::OpenFailed, "unable to open file for writing");
}

bool BinaryWriter::IsOpen() const noexcept
{
    return stream_.is_open() && result_.Ok();
}

bool BinaryWriter::WriteBytes(const void* source, std::uint64_t byteCount)
{
    if (!result_)
        return false;
    if (byteCount == 0)
        return true;
    if (byteCount > static_cast<std::uint64_t>((std::numeric_limits<std::streamsize>::max)()))
        return Fail(BinaryError::InvalidLength, "write is too large for the stream implementation");

    stream_.write(static_cast<const char*>(source), static_cast<std::streamsize>(byteCount));
    if (!stream_)
        return Fail(BinaryError::IoError, "short write");
    offset_ += byteCount;
    return true;
}

bool BinaryWriter::WriteString(const std::string& value, std::uint32_t maxLength)
{
    if (value.size() > maxLength || value.size() > (std::numeric_limits<std::uint32_t>::max)())
        return Fail(BinaryError::InvalidLength, "string length exceeds the configured limit");
    const auto length = static_cast<std::uint32_t>(value.size());
    return Write(length) && (length == 0 || WriteBytes(value.data(), length));
}

bool BinaryWriter::Flush()
{
    if (!result_)
        return false;
    stream_.flush();
    if (!stream_)
        return Fail(BinaryError::IoError, "flush failed");
    return true;
}

bool BinaryWriter::Fail(BinaryError error, std::string message)
{
    if (result_.Ok())
    {
        result_.error = error;
        result_.message = std::move(message);
        result_.offset = offset_;
    }
    return false;
}
} // namespace dx
