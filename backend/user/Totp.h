#pragma once
#include <string>
#include <cstdint>
namespace cramberry {
std::string newTotpSecret();
std::string totpCode(const std::string& secret, std::int64_t counter);
std::int64_t verifyTotp(const std::string& secret, const std::string& code, std::int64_t seconds);
}
