#include "noqeri/mail_delivery.h"
#include <cerrno>
#include <climits>
#include <memory>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/rsa.h>

namespace {
using Bio = std::unique_ptr<BIO, decltype(&BIO_free)>;
using Key = std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)>;
using Context = std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)>;
int no_password(char*, int, int, void*) { return 0; }
Key load(const uint8_t* bytes, size_t size, bool private_key) {
    Key result(nullptr, EVP_PKEY_free);
    if (!bytes || !size || size > 65536 || size > INT_MAX) return result;
    Bio bio(BIO_new_mem_buf(bytes, static_cast<int>(size)), BIO_free);
    if (!bio) return result;
    result.reset(private_key ? PEM_read_bio_PrivateKey(bio.get(), nullptr, no_password, nullptr)
                             : PEM_read_bio_PUBKEY(bio.get(), nullptr, no_password, nullptr));
    if (result && (EVP_PKEY_base_id(result.get()) != EVP_PKEY_RSA ||
        EVP_PKEY_bits(result.get()) < 2048 || EVP_PKEY_bits(result.get()) > 16384))
        result.reset();
    return result;
}
}
extern "C" int64_t nq_mail_rsa_sha256_sign(const uint8_t* key, size_t key_size,
    const uint8_t* data, size_t data_size, uint8_t* sig, size_t capacity) {
    if ((!data && data_size) || !sig) return -EINVAL;
    auto p = load(key, key_size, true);
    if (!p) return -EINVAL;
    Context ctx(EVP_MD_CTX_new(), EVP_MD_CTX_free);
    EVP_PKEY_CTX* pk = nullptr;
    if (!ctx || EVP_DigestSignInit(ctx.get(), &pk, EVP_sha256(), nullptr, p.get()) != 1 ||
        EVP_PKEY_CTX_set_rsa_padding(pk, RSA_PKCS1_PADDING) <= 0 ||
        (data_size && EVP_DigestSignUpdate(ctx.get(), data, data_size) != 1)) return -EIO;
    size_t required = 0;
    if (EVP_DigestSignFinal(ctx.get(), nullptr, &required) != 1) return -EIO;
    if (required > capacity) return -ENOSPC;
    if (EVP_DigestSignFinal(ctx.get(), sig, &required) != 1) return -EIO;
    return static_cast<int64_t>(required);
}
extern "C" int nq_mail_rsa_sha256_verify(const uint8_t* key, size_t key_size,
    const uint8_t* data, size_t data_size, const uint8_t* sig, size_t size) {
    if ((!data && data_size) || !sig || !size) return -EINVAL;
    auto p = load(key, key_size, false);
    if (!p) return -EINVAL;
    if (size != static_cast<size_t>(EVP_PKEY_size(p.get()))) return 0;
    Context ctx(EVP_MD_CTX_new(), EVP_MD_CTX_free);
    EVP_PKEY_CTX* pk = nullptr;
    if (!ctx || EVP_DigestVerifyInit(ctx.get(), &pk, EVP_sha256(), nullptr, p.get()) != 1 ||
        EVP_PKEY_CTX_set_rsa_padding(pk, RSA_PKCS1_PADDING) <= 0 ||
        (data_size && EVP_DigestVerifyUpdate(ctx.get(), data, data_size) != 1)) return -EIO;
    int r = EVP_DigestVerifyFinal(ctx.get(), sig, size);
    return r == 1 ? 1 : r == 0 ? 0 : -EIO;
}
extern "C" uint64_t nq_mail_retry_delay(uint64_t base, uint64_t maximum, uint32_t attempt) {
    if (!base || maximum < base) return 0;
    while (attempt && base < maximum) {
        if (base > maximum / 2) return maximum;
        base *= 2;
        --attempt;
    }
    return base;
}
