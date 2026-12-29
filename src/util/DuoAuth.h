#pragma once

#include <string>

class DuoAuth
{
public:
    enum class Status
    {
        Allowed,
        Denied,
        Waiting,
        Error
    };

    DuoAuth(const char* host, const char* integrationKey, const char* secretKey);

    bool startPush(const char* user, const char* pushType, std::string& transactionId);
    Status pushStatus(const char* transactionId);
    const std::string& lastError() const;

    static std::string urlEncode(const char* text);
    static std::string canonicalRequest(const char* date, const char* method, const std::string& host, const char* path, const std::string& params);
    static bool sign(const std::string& secretKey, const std::string& message, std::string& signature);

private:
    static const size_t maxPushTypeLength = 20;

    bool request(bool post, const char* path, const std::string& params, std::string& body);

    std::string _host;
    std::string _integrationKey;
    std::string _secretKey;
    std::string _lastError;
};
