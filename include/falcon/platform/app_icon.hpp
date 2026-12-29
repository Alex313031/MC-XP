#pragma once

#include <cstddef>

namespace falcon {

// The Falcon icon (resources/falcon_icon.png, a square transparent master), packed into the program at build time by
// tools/make_blob.cpp on the systems where a window gets its icon from the program itself and not from a resource
// linked into the executable (everything but Windows). Decode it with falcon::decodePng.
extern const unsigned char kFalconIconPng[];
extern const std::size_t kFalconIconPngSize;

}  // namespace falcon
