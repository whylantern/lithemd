#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace lithemd::platform {

// Writes bytes through a same-directory temporary file and replaces the
// target atomically. The original file is left untouched on failure.
bool SaveFileAtomic(const std::wstring& path, const std::vector<uint8_t>& bytes,
                    std::wstring* error);
bool IsFileWritable(const std::wstring& path);
uint64_t FileWriteTimeUtc(const std::wstring& path);

}  // namespace lithemd::platform
