#include <gtest/gtest.h>
#include "user/Totp.h"
TEST(Totp, Rfc6238Vector) {
    const std::string secret="GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQ";
    EXPECT_EQ(cramberry::totpCode(secret,1),"287082");
    EXPECT_EQ(cramberry::verifyTotp(secret,"287082",59),1);
    EXPECT_EQ(cramberry::verifyTotp(secret,"bad",59),-1);
    EXPECT_EQ(cramberry::verifyTotp(secret,"287082",180),-1);
}
TEST(Totp, RandomSecretsAreDistinct) {
    auto a=cramberry::newTotpSecret(),b=cramberry::newTotpSecret();
    EXPECT_EQ(a.size(),32);EXPECT_NE(a,b);
}
