#include "Totp.h"
#include <string.h>
#include <psa/crypto.h>

namespace Totp
{
static const uint32_t stepSeconds = 30;
static const uint32_t codeModulo = 1000000;
static const size_t maxKeyLength = 128;

static int base32Value(char c)
{
    if(c >= 'A' && c <= 'Z')
    {
        return c - 'A';
    }
    if(c >= 'a' && c <= 'z')
    {
        return c - 'a';
    }
    if(c >= '2' && c <= '7')
    {
        return c - '2' + 26;
    }
    return -1;
}

size_t base32Decode(const char* encoded, uint8_t* decoded, size_t decodedSize)
{
    static const uint8_t tailBytes[8] = {0, 1, 1, 1, 2, 3, 3, 4};
    uint8_t block[8];
    size_t blockLength = 0;
    size_t length = 0;

    auto emit = [&](size_t bytes)
    {
        const uint8_t out[5] =
        {
            (uint8_t)((block[0] << 3) | (block[1] >> 2)),
            (uint8_t)((block[1] << 6) | (block[2] << 1) | (block[3] >> 4)),
            (uint8_t)((block[3] << 4) | (block[4] >> 1)),
            (uint8_t)((block[4] << 7) | (block[5] << 2) | (block[6] >> 3)),
            (uint8_t)((block[6] << 5) | block[7])
        };
        if(length + bytes > decodedSize)
        {
            return false;
        }
        memcpy(decoded + length, out, bytes);
        length += bytes;
        return true;
    };

    for(const char* p = encoded; *p != '\0' && *p != '='; p++)
    {
        int value = base32Value(*p);
        if(value < 0)
        {
            continue;
        }
        block[blockLength++] = (uint8_t)value;
        if(blockLength == 8)
        {
            if(!emit(5))
            {
                return 0;
            }
            blockLength = 0;
        }
    }

    if(blockLength > 0)
    {
        size_t bytes = tailBytes[blockLength];
        memset(block + blockLength, 0, sizeof(block) - blockLength);
        if(!emit(bytes))
        {
            return 0;
        }
    }
    return length;
}

bool hotp(const uint8_t* key, size_t keyLength, uint64_t counter, uint32_t* code)
{
    uint8_t message[8];
    for(int i = 7; i >= 0; i--)
    {
        message[i] = (uint8_t)(counter & 0xff);
        counter >>= 8;
    }

    uint8_t digest[20];
    size_t digestLength = 0;
    psa_key_attributes_t attributes = PSA_KEY_ATTRIBUTES_INIT;
    psa_key_id_t keyId = 0;
    psa_set_key_type(&attributes, PSA_KEY_TYPE_HMAC);
    psa_set_key_algorithm(&attributes, PSA_ALG_HMAC(PSA_ALG_SHA_1));
    psa_set_key_usage_flags(&attributes, PSA_KEY_USAGE_SIGN_MESSAGE);
    if(psa_crypto_init() != PSA_SUCCESS || psa_import_key(&attributes, key, keyLength, &keyId) != PSA_SUCCESS)
    {
        return false;
    }
    psa_status_t status = psa_mac_compute(keyId, PSA_ALG_HMAC(PSA_ALG_SHA_1), message, sizeof(message), digest, sizeof(digest), &digestLength);
    psa_destroy_key(keyId);
    if(status != PSA_SUCCESS || digestLength != sizeof(digest))
    {
        return false;
    }

    size_t offset = digest[19] & 0x0f;
    uint32_t binary = ((uint32_t)(digest[offset] & 0x7f) << 24)
                      | ((uint32_t)digest[offset + 1] << 16)
                      | ((uint32_t)digest[offset + 2] << 8)
                      | (uint32_t)digest[offset + 3];
    *code = binary % codeModulo;
    return true;
}

bool parseCode(const char* input, uint32_t* code)
{
    uint32_t value = 0;
    int digits = 0;
    for(const char* p = input; *p != '\0'; p++)
    {
        if(*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
        {
            continue;
        }
        if(*p < '0' || *p > '9' || digits == 6)
        {
            return false;
        }
        value = value * 10 + (uint32_t)(*p - '0');
        digits++;
    }
    if(digits == 0)
    {
        return false;
    }
    *code = value;
    return true;
}

bool verify(const char* secret, const char* input, time_t now, int stepsEachSide)
{
    uint32_t given = 0;
    if(!parseCode(input, &given))
    {
        return false;
    }

    uint8_t key[maxKeyLength];
    size_t keyLength = base32Decode(secret, key, sizeof(key));
    if(keyLength == 0)
    {
        return false;
    }

    int64_t step = (int64_t)now / stepSeconds;
    bool match = false;
    for(int i = -stepsEachSide; i <= stepsEachSide; i++)
    {
        uint32_t expected = 0;
        if(step + i < 0 || !hotp(key, keyLength, (uint64_t)(step + i), &expected))
        {
            continue;
        }
        match |= (expected == given);
    }
    return match;
}
}
