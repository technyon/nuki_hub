#pragma once

#include <Arduino.h>
#include <string.h>
#include "../Logger.h"

// Copies a (preference-sourced) string into a fixed-size buffer, always
// null-terminated and truncated if needed. Configuration values are length
// limited only client-side in the web UI and not at all on config import, so an
// unbounded copy would corrupt memory on every boot.
inline void copyBounded(char* dest, const String& src, size_t destSize, const char* what)
{
    if (strlcpy(dest, src.c_str(), destSize) >= destSize)
    {
        Log->printf("Warning: %s too long (%u chars, max %u), truncated\n", what, (unsigned)src.length(), (unsigned)(destSize - 1));
    }
}

inline void replaceInvalidUtf8(char* text)
{
    unsigned char* p = (unsigned char*)text;
    while(*p)
    {
        size_t len = 0;
        if(*p >= 0x20 && *p < 0x7F)
        {
            len = 1;
        }
        else if(*p >= 0xC2 && *p <= 0xDF)
        {
            len = 2;
        }
        else if(*p >= 0xE0 && *p <= 0xEF)
        {
            len = 3;
        }
        else if(*p >= 0xF0 && *p <= 0xF4)
        {
            len = 4;
        }
        bool valid = len > 0;
        for(size_t i = 1; valid && i < len; i++)
        {
            valid = (p[i] & 0xC0) == 0x80;
        }
        if(valid && ((*p == 0xE0 && p[1] < 0xA0) || (*p == 0xED && p[1] > 0x9F) || (*p == 0xF0 && p[1] < 0x90) || (*p == 0xF4 && p[1] > 0x8F)))
        {
            valid = false;
        }
        if(valid)
        {
            p += len;
        }
        else
        {
            *p = '?';
            p++;
        }
    }
}
