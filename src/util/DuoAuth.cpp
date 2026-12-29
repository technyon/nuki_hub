#include "DuoAuth.h"
#include <psa/crypto.h>
#include <string.h>

#ifdef ARDUINO
#include <Arduino.h>
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <NetworkClientSecure.h>

extern const uint8_t x509_crt_imported_bundle_bin_start[] asm("_binary_x509_crt_bundle_start");
extern const uint8_t x509_crt_imported_bundle_bin_end[]   asm("_binary_x509_crt_bundle_end");
#endif

DuoAuth::DuoAuth(const char* host, const char* integrationKey, const char* secretKey)
    : _host(host), _integrationKey(integrationKey), _secretKey(secretKey)
{
    for(char& c : _host)
    {
        if(c >= 'A' && c <= 'Z')
        {
            c = (char)(c - 'A' + 'a');
        }
    }
}

const std::string& DuoAuth::lastError() const
{
    return _lastError;
}

std::string DuoAuth::urlEncode(const char* text)
{
    static const char hex[] = "0123456789ABCDEF";
    std::string encoded;
    for(const unsigned char* p = (const unsigned char*)text; *p != '\0'; p++)
    {
        unsigned char c = *p;
        if((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '-' || c == '.' || c == '_' || c == '~')
        {
            encoded += (char)c;
        }
        else
        {
            encoded += '%';
            encoded += hex[c >> 4];
            encoded += hex[c & 0x0f];
        }
    }
    return encoded;
}

std::string DuoAuth::canonicalRequest(const char* date, const char* method, const std::string& host, const char* path, const std::string& params)
{
    std::string canonical = date;
    canonical += '\n';
    canonical += method;
    canonical += '\n';
    canonical += host;
    canonical += '\n';
    canonical += path;
    canonical += '\n';
    canonical += params;
    return canonical;
}

bool DuoAuth::sign(const std::string& secretKey, const std::string& message, std::string& signature)
{
    static const char hex[] = "0123456789abcdef";
    uint8_t digest[20];
    size_t digestLength = 0;
    psa_key_attributes_t attributes = PSA_KEY_ATTRIBUTES_INIT;
    psa_key_id_t keyId = 0;
    psa_set_key_type(&attributes, PSA_KEY_TYPE_HMAC);
    psa_set_key_algorithm(&attributes, PSA_ALG_HMAC(PSA_ALG_SHA_1));
    psa_set_key_usage_flags(&attributes, PSA_KEY_USAGE_SIGN_MESSAGE);
    if(psa_crypto_init() != PSA_SUCCESS || psa_import_key(&attributes, (const uint8_t*)secretKey.data(), secretKey.size(), &keyId) != PSA_SUCCESS)
    {
        return false;
    }
    psa_status_t status = psa_mac_compute(keyId, PSA_ALG_HMAC(PSA_ALG_SHA_1), (const uint8_t*)message.data(), message.size(), digest, sizeof(digest), &digestLength);
    psa_destroy_key(keyId);
    if(status != PSA_SUCCESS || digestLength != sizeof(digest))
    {
        return false;
    }

    signature.clear();
    for(uint8_t byte : digest)
    {
        signature += hex[byte >> 4];
        signature += hex[byte & 0x0f];
    }
    return true;
}

#ifdef ARDUINO
bool DuoAuth::request(bool post, const char* path, const std::string& params, std::string& body)
{
    struct tm timeinfo;
    if(!getLocalTime(&timeinfo))
    {
        _lastError = "time is not set";
        return false;
    }
    char date[40];
    strftime(date, sizeof(date), "%a, %d %b %Y %T %z", &timeinfo);

    std::string signature;
    if(!sign(_secretKey, canonicalRequest(date, post ? "POST" : "GET", _host, path, params), signature))
    {
        _lastError = "request could not be signed";
        return false;
    }

    String url = "https://";
    url += _host.c_str();
    url += path;
    if(!post && !params.empty())
    {
        url += '?';
        url += params.c_str();
    }

    NetworkClientSecure client;
    client.setCACertBundle(x509_crt_imported_bundle_bin_start, x509_crt_imported_bundle_bin_end - x509_crt_imported_bundle_bin_start);

    HTTPClient http;
    if(!http.begin(client, url))
    {
        _lastError = "invalid API hostname";
        return false;
    }
    http.setTimeout(30000);
    http.setUserAgent("NukiHub");
    http.addHeader("Date", date);
    http.setAuthorization(_integrationKey.c_str(), signature.c_str());

    int code;
    if(post)
    {
        http.addHeader("Content-Type", "application/x-www-form-urlencoded");
        code = http.POST(String(params.c_str()));
    }
    else
    {
        code = http.GET();
    }

    if(code != 200 && code != 400 && code != 401)
    {
        _lastError = "HTTP result ";
        _lastError += std::to_string(code);
        http.end();
        return false;
    }
    body = http.getString().c_str();
    http.end();
    return true;
}

bool DuoAuth::startPush(const char* user, const char* pushType, std::string& transactionId)
{
    _lastError.clear();
    std::string params = "async=1&device=auto&factor=push&ipaddr=0.0.0.0";
    if(pushType != nullptr && pushType[0] != '\0' && strlen(pushType) <= maxPushTypeLength)
    {
        params += "&type=";
        params += urlEncode(pushType);
    }
    params += "&username=";
    params += urlEncode(user);

    std::string body;
    if(!request(true, "/auth/v2/auth", params, body))
    {
        return false;
    }

    JsonDocument json;
    if(deserializeJson(json, body))
    {
        _lastError = "response is not valid JSON";
        return false;
    }
    if(strcmp(json["stat"] | "", "OK") != 0)
    {
        _lastError = "Duo error ";
        _lastError += std::to_string(json["code"] | 0);
        _lastError += ": ";
        _lastError += json["message"] | "";
        return false;
    }
    const char* id = json["response"]["txid"] | "";
    if(id[0] == '\0')
    {
        _lastError = "response holds no transaction id";
        return false;
    }
    transactionId = id;
    return true;
}

DuoAuth::Status DuoAuth::pushStatus(const char* transactionId)
{
    _lastError.clear();
    std::string params = "txid=";
    params += urlEncode(transactionId);

    std::string body;
    if(!request(false, "/auth/v2/auth_status", params, body))
    {
        return Status::Error;
    }

    JsonDocument json;
    if(deserializeJson(json, body))
    {
        _lastError = "response is not valid JSON";
        return Status::Error;
    }
    if(strcmp(json["stat"] | "", "OK") != 0)
    {
        _lastError = "Duo error ";
        _lastError += std::to_string(json["code"] | 0);
        _lastError += ": ";
        _lastError += json["message"] | "";
        return Status::Denied;
    }

    const char* result = json["response"]["result"] | "";
    if(strcmp(result, "allow") == 0)
    {
        return Status::Allowed;
    }
    if(strcmp(result, "waiting") == 0)
    {
        return Status::Waiting;
    }
    if(strcmp(result, "deny") == 0)
    {
        return Status::Denied;
    }
    _lastError = "response holds no result";
    return Status::Error;
}
#endif
