#pragma once

#include <stddef.h>
#include <stdint.h>
#include <time.h>

namespace Totp
{
size_t base32Decode(const char* encoded, uint8_t* decoded, size_t decodedSize);
bool hotp(const uint8_t* key, size_t keyLength, uint64_t counter, uint32_t* code);
bool parseCode(const char* input, uint32_t* code);
bool verify(const char* secret, const char* input, time_t now, int stepsEachSide = 2);
}
