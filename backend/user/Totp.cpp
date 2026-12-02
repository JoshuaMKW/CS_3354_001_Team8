#include "user/Totp.h"
#include <openssl/hmac.h>
#include <openssl/rand.h>
#include <openssl/crypto.h>
#include <vector>
#include <cstdio>
#include <stdexcept>
namespace cramberry {
std::string newTotpSecret() {
    unsigned char bytes[20];
    if (RAND_bytes(bytes,20)!=1) throw std::runtime_error("Random source unavailable");
    const char* alphabet="ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";
    std::string result; unsigned int value=0; int bits=0;
    for(auto b:bytes) { value=(value<<8)|b; bits+=8; while(bits>=5) { bits-=5; result+=alphabet[(value>>bits)&31]; } }
    return result;
}
std::string totpCode(const std::string& secret, std::int64_t counter) {
    const std::string alphabet="ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";
    std::vector<unsigned char> key; unsigned int value=0; int bits=0;
    for(char c:secret) { auto pos=alphabet.find(c); if(pos==std::string::npos) return ""; value=(value<<5)|static_cast<unsigned int>(pos); bits+=5; if(bits>=8){bits-=8;key.push_back((value>>bits)&255);} }
    unsigned char msg[8], hash[EVP_MAX_MD_SIZE]; unsigned int size=0;
    for(int i=7;i>=0;--i){msg[i]=counter&255;counter>>=8;}
    if(!HMAC(EVP_sha1(),key.data(),static_cast<int>(key.size()),msg,8,hash,&size)) return "";
    int p=hash[size-1]&15;
    unsigned int n=((hash[p]&127)<<24)|(hash[p+1]<<16)|(hash[p+2]<<8)|hash[p+3];
    char out[7]; std::snprintf(out,sizeof(out),"%06u",n%1000000);return out;
}
std::int64_t verifyTotp(const std::string& secret,const std::string& code,std::int64_t seconds) {
    if(code.size()!=6) return -1;
    for(int d=-1;d<=1;d++){auto step=seconds/30+d; auto expected=totpCode(secret,step);if(expected.size()==6 && CRYPTO_memcmp(expected.data(),code.data(),6)==0)return step;}
    return -1;
}
}
