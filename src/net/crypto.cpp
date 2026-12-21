#include "falcon/net/crypto.hpp"

#include <algorithm>
#include <climits>
#include <cstdio>
#include <mutex>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <wincrypt.h>

#include <cstring>

#ifndef CALG_SHA_256
#define CALG_SHA_256 0x0000800c  // (the headers name it only for Windows versions after XP, where Service Pack 3 brought it)
#endif
#else
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <openssl/rsa.h>
#include <openssl/x509.h>

#include <memory>
#endif

namespace falcon::net {

namespace {

#ifdef _WIN32

std::string statusText(long status) {
    char text[32];
    std::snprintf(text, sizeof text, "0x%08lX", static_cast<unsigned long>(status));
    return text;
}

// ---- DER ----------------------------------------------------------------------------------------------------------------------------------------------------

struct Tlv {
    int tag = 0;
    const std::uint8_t* data = nullptr;
    std::size_t len = 0;
};

// The next element (tag, length, contents) between `p` and `end`; `p` moves past it.
bool nextTlv(const std::uint8_t*& p, const std::uint8_t* end, Tlv& out) {
    if (end - p < 2) return false;
    out.tag = *p++;
    std::size_t len = *p++;
    if ((len & 0x80) != 0) {
        const std::size_t count = len & 0x7F;
        if (count == 0 || count > 4 || static_cast<std::size_t>(end - p) < count) return false;
        len = 0;
        for (std::size_t i = 0; i < count; ++i) len = (len << 8) | *p++;
    }
    if (static_cast<std::size_t>(end - p) < len) return false;
    out.data = p;
    out.len = len;
    p += len;
    return true;
}

// An INTEGER's bytes without the zero that keeps it positive.
Bytes integerBytes(const Tlv& t) {
    const std::uint8_t* p = t.data;
    std::size_t n = t.len;
    while (n > 1 && *p == 0) {
        ++p;
        --n;
    }
    return Bytes(p, p + n);
}

Bytes leftPad(Bytes b, std::size_t size) {
    if (b.size() >= size) return b;
    b.insert(b.begin(), size - b.size(), 0);
    return b;
}

// RSAPublicKey { n, e } out of an X.509 SubjectPublicKeyInfo.
bool parsePublicKey(const Bytes& der, Bytes& n, Bytes& e) {
    const std::uint8_t* p = der.data();
    const std::uint8_t* end = p + der.size();
    Tlv spki, algorithm, bits;
    if (!nextTlv(p, end, spki) || spki.tag != 0x30) return false;
    const std::uint8_t* q = spki.data;
    const std::uint8_t* qEnd = q + spki.len;
    if (!nextTlv(q, qEnd, algorithm) || algorithm.tag != 0x30) return false;
    if (!nextTlv(q, qEnd, bits) || bits.tag != 0x03 || bits.len < 2) return false;
    const std::uint8_t* k = bits.data + 1;  // (the first byte counts the unused bits)
    const std::uint8_t* kEnd = bits.data + bits.len;
    Tlv key, modulus, exponent;
    if (!nextTlv(k, kEnd, key) || key.tag != 0x30) return false;
    const std::uint8_t* m = key.data;
    const std::uint8_t* mEnd = m + key.len;
    if (!nextTlv(m, mEnd, modulus) || modulus.tag != 0x02 || !nextTlv(m, mEnd, exponent) || exponent.tag != 0x02) return false;
    n = integerBytes(modulus);
    e = integerBytes(exponent);
    return !n.empty() && !e.empty();
}

// The numbers of an RSA private key (PKCS#8, or PKCS#1 itself), each as big-endian bytes.
struct RsaPrivateKey {
    Bytes n, e, d, p, q, dp, dq, qInv;
};

bool parsePrivateKey(const Bytes& der, RsaPrivateKey& out) {
    const std::uint8_t* cursor = der.data();
    const std::uint8_t* end = cursor + der.size();
    Tlv outer;
    if (!nextTlv(cursor, end, outer) || outer.tag != 0x30) return false;
    const std::uint8_t* c = outer.data;
    const std::uint8_t* cEnd = c + outer.len;
    Tlv version, next;
    if (!nextTlv(c, cEnd, version) || version.tag != 0x02) return false;
    const std::uint8_t* save = c;
    if (!nextTlv(c, cEnd, next)) return false;
    if (next.tag == 0x30) {  // PKCS#8: the algorithm, then an octet string that holds the PKCS#1 key
        Tlv octets;
        if (!nextTlv(c, cEnd, octets) || octets.tag != 0x04) return false;
        const std::uint8_t* k = octets.data;
        const std::uint8_t* kEnd = k + octets.len;
        Tlv key;
        if (!nextTlv(k, kEnd, key) || key.tag != 0x30) return false;
        c = key.data;
        cEnd = c + key.len;
        if (!nextTlv(c, cEnd, version) || version.tag != 0x02) return false;
    } else {
        c = save;  // PKCS#1: the modulus is next
    }
    Tlv fields[8];  // n, e, d, p, q, dp, dq, qInv
    for (Tlv& f : fields) {
        if (!nextTlv(c, cEnd, f) || f.tag != 0x02) return false;
    }
    Bytes* const numbers[8] = {&out.n, &out.e, &out.d, &out.p, &out.q, &out.dp, &out.dq, &out.qInv};
    for (int i = 0; i < 8; ++i) {
        *numbers[i] = integerBytes(fields[i]);
        if (numbers[i]->empty()) return false;
    }
    return true;
}

// ---- CryptoAPI ----------------------------------------------------------------------------------------------------------------------------------------------
//
// The system's older cryptography library (advapi32), not CNG (bcrypt.dll): CNG came with Windows Vista, and a program that imports from a DLL the system does
// not have is not started at all. This one is in every Windows from XP on. SHA-256 and AES need the "RSA and AES" provider, which Windows XP has from Service
// Pack 3 on; on an older XP the functions here fail and say so, as they do when the library fails for any other reason.

std::string lastErrorText() { return statusText(static_cast<long>(GetLastError())); }

// The provider every function here uses: opened once, with no key container (nothing is stored, the keys live as long as their handles).
HCRYPTPROV provider() {
    static const HCRYPTPROV handle = [] {
        HCRYPTPROV h = 0;
        if (CryptAcquireContextW(&h, nullptr, nullptr, PROV_RSA_AES, CRYPT_VERIFYCONTEXT) == FALSE) h = 0;
        return h;
    }();
    return handle;
}

Bytes hashWith(ALG_ID algorithm, const Bytes& data) {
    Bytes digest;
    HCRYPTHASH hash = 0;
    if (provider() == 0 || CryptCreateHash(provider(), algorithm, 0, 0, &hash) == FALSE) return digest;
    DWORD size = 0, sizeBytes = sizeof size;
    if (CryptHashData(hash, data.data(), static_cast<DWORD>(data.size()), 0) != FALSE &&
        CryptGetHashParam(hash, HP_HASHSIZE, reinterpret_cast<BYTE*>(&size), &sizeBytes, 0) != FALSE && size != 0) {
        digest.resize(size);
        if (CryptGetHashParam(hash, HP_HASHVAL, digest.data(), &size, 0) == FALSE) digest.clear();
    }
    CryptDestroyHash(hash);
    return digest;
}

// This library keeps every number with its lowest byte first: `b` (big-endian) the other way round, filled up to `size` bytes.
void appendLittleEndian(Bytes& blob, const Bytes& b, std::size_t size) {
    const Bytes padded = leftPad(b, size);
    blob.insert(blob.end(), padded.rbegin(), padded.rend());
}

// A key blob of the system's own kind: the two headers, then the numbers. False when the key is not one it can hold (its public exponent is one 32-bit number).
bool rsaBlob(bool isPrivate, ALG_ID use, const RsaPrivateKey& k, Bytes& blob) {
    if (k.e.size() > 4 || k.n.empty()) return false;
    const std::size_t size = k.n.size(), half = (size + 1) / 2;
    if (isPrivate && (k.p.size() > half || k.q.size() > half || k.dp.size() > half || k.dq.size() > half || k.qInv.size() > half || k.d.size() > size)) return false;
    BLOBHEADER header{};
    header.bType = isPrivate ? PRIVATEKEYBLOB : PUBLICKEYBLOB;
    header.bVersion = CUR_BLOB_VERSION;
    header.aiKeyAlg = use;
    RSAPUBKEY rsa{};
    rsa.magic = isPrivate ? 0x32415352 /* "RSA2" */ : 0x31415352 /* "RSA1" */;
    rsa.bitlen = static_cast<DWORD>(size * 8);
    for (const std::uint8_t b : k.e) rsa.pubexp = (rsa.pubexp << 8) | b;
    blob.assign(reinterpret_cast<const std::uint8_t*>(&header), reinterpret_cast<const std::uint8_t*>(&header) + sizeof header);
    blob.insert(blob.end(), reinterpret_cast<const std::uint8_t*>(&rsa), reinterpret_cast<const std::uint8_t*>(&rsa) + sizeof rsa);
    appendLittleEndian(blob, k.n, size);
    if (isPrivate) {
        appendLittleEndian(blob, k.p, half);
        appendLittleEndian(blob, k.q, half);
        appendLittleEndian(blob, k.dp, half);
        appendLittleEndian(blob, k.dq, half);
        appendLittleEndian(blob, k.qInv, half);
        appendLittleEndian(blob, k.d, size);
    }
    return true;
}

#else

// ---- OpenSSL ------------------------------------------------------------------------------------------------------------------------------------------------

// OpenSSL reads the DER keys itself and does the arithmetic of RSA; only what it answers with has to be turned into text.
std::string sslError() {
    const unsigned long code = ERR_get_error();
    if (code == 0) return "no details";
    char text[256];
    ERR_error_string_n(code, text, sizeof text);
    return text;
}

struct KeyFree {
    void operator()(EVP_PKEY* key) const { EVP_PKEY_free(key); }
};
struct ContextFree {
    void operator()(EVP_PKEY_CTX* context) const { EVP_PKEY_CTX_free(context); }
};
struct DigestFree {
    void operator()(EVP_MD_CTX* context) const { EVP_MD_CTX_free(context); }
};

Bytes hashWith(const EVP_MD* algorithm, const Bytes& data) {
    Bytes digest(EVP_MAX_MD_SIZE);
    unsigned int size = 0;
    if (EVP_Digest(data.data(), data.size(), digest.data(), &size, algorithm, nullptr) != 1) return {};
    digest.resize(size);
    return digest;
}

#endif

}  // namespace

// ---- the public functions -----------------------------------------------------------------------------------------------------------------------------------

bool randomBytes(std::uint8_t* out, std::size_t n) {
#ifdef _WIN32
    return provider() != 0 && n <= 0xFFFFFFFFu && CryptGenRandom(provider(), static_cast<DWORD>(n), out) != FALSE;
#else
    return n <= static_cast<std::size_t>(INT_MAX) && RAND_bytes(out, static_cast<int>(n)) == 1;
#endif
}

Bytes sha1(const Bytes& data) {
#ifdef _WIN32
    return hashWith(CALG_SHA1, data);
#else
    return hashWith(EVP_sha1(), data);
#endif
}

Bytes sha256(const Bytes& data) {
#ifdef _WIN32
    return hashWith(CALG_SHA_256, data);
#else
    return hashWith(EVP_sha256(), data);
#endif
}

std::string minecraftDigestHex(const Bytes& sha1Digest) {
    Bytes d = sha1Digest;
    if (d.empty()) return {};
    const bool negative = (d[0] & 0x80) != 0;
    if (negative) {  // two's complement: invert and add one
        for (std::uint8_t& b : d) b = static_cast<std::uint8_t>(~b);
        for (std::size_t i = d.size(); i-- > 0;) {
            if (++d[i] != 0) break;
        }
    }
    static const char* const kHex = "0123456789abcdef";
    std::string hex;
    for (const std::uint8_t b : d) {
        hex += kHex[b >> 4];
        hex += kHex[b & 15];
    }
    const std::size_t first = hex.find_first_not_of('0');
    hex = first == std::string::npos ? "0" : hex.substr(first);
    return negative ? "-" + hex : hex;
}

std::string sessionHash(const std::string& serverId, const Bytes& sharedSecret, const Bytes& serverPublicKey) {
    Bytes input(serverId.begin(), serverId.end());
    input.insert(input.end(), sharedSecret.begin(), sharedSecret.end());
    input.insert(input.end(), serverPublicKey.begin(), serverPublicKey.end());
    return minecraftDigestHex(sha1(input));
}

bool rsaEncrypt(const Bytes& publicKey, const Bytes& plain, Bytes& out, std::string& error) {
#ifdef _WIN32
    RsaPrivateKey k;
    Bytes blob;
    if (!parsePublicKey(publicKey, k.n, k.e) || !rsaBlob(false, CALG_RSA_KEYX, k, blob)) {
        error = "the server's public key cannot be read";
        return false;
    }
    if (provider() == 0) {
        error = "the system's RSA is not available";
        return false;
    }
    HCRYPTKEY key = 0;
    bool ok = false;
    if (CryptImportKey(provider(), blob.data(), static_cast<DWORD>(blob.size()), 0, 0, &key) != FALSE) {
        // (in place: the buffer is as long as the modulus, which is what comes out; PKCS#1 v1.5 padding is this library's default)
        out.assign(k.n.size(), 0);
        DWORD length = static_cast<DWORD>(plain.size());
        if (plain.size() <= out.size()) {
            std::copy(plain.begin(), plain.end(), out.begin());
            if (CryptEncrypt(key, 0, TRUE, 0, out.data(), &length, static_cast<DWORD>(out.size())) != FALSE) {
                out.resize(length);
                std::reverse(out.begin(), out.end());  // (lowest byte first, as it keeps its numbers: the server reads it the other way round)
                ok = true;
            }
        } else {
            SetLastError(static_cast<DWORD>(NTE_BAD_LEN));
        }
    }
    if (!ok) error = "the key exchange failed (" + lastErrorText() + ")";
    if (key != 0) CryptDestroyKey(key);
    return ok;
#else
    const unsigned char* cursor = publicKey.data();
    const std::unique_ptr<EVP_PKEY, KeyFree> key(d2i_PUBKEY(nullptr, &cursor, static_cast<long>(publicKey.size())));
    if (!key) {
        error = "the server's public key cannot be read";
        return false;
    }
    const std::unique_ptr<EVP_PKEY_CTX, ContextFree> context(EVP_PKEY_CTX_new(key.get(), nullptr));
    if (!context || EVP_PKEY_encrypt_init(context.get()) != 1 || EVP_PKEY_CTX_set_rsa_padding(context.get(), RSA_PKCS1_PADDING) <= 0) {
        error = "the key exchange failed (" + sslError() + ")";
        return false;
    }
    std::size_t size = 0;
    if (EVP_PKEY_encrypt(context.get(), nullptr, &size, plain.data(), plain.size()) != 1) {
        error = "the key exchange failed (" + sslError() + ")";
        return false;
    }
    out.assign(size, 0);
    if (EVP_PKEY_encrypt(context.get(), out.data(), &size, plain.data(), plain.size()) != 1) {
        error = "the key exchange failed (" + sslError() + ")";
        return false;
    }
    out.resize(size);
    return true;
#endif
}

bool rsaSign(const Bytes& privateKey, const Bytes& message, Bytes& signature, std::string& error) {
#ifdef _WIN32
    RsaPrivateKey k;
    Bytes blob;
    if (!parsePrivateKey(privateKey, k) || !rsaBlob(true, CALG_RSA_SIGN, k, blob)) {
        error = "the private key cannot be read";
        return false;
    }
    if (provider() == 0) {
        error = "the system's RSA is not available";
        return false;
    }
    HCRYPTKEY key = 0;
    HCRYPTHASH hash = 0;
    bool ok = false;
    // (the key is imported as the provider's signature key, which is the one CryptSignHash signs with: under a lock, since two threads share the provider)
    static std::mutex signing;
    const std::lock_guard<std::mutex> lock(signing);
    if (CryptImportKey(provider(), blob.data(), static_cast<DWORD>(blob.size()), 0, 0, &key) != FALSE &&
        CryptCreateHash(provider(), CALG_SHA_256, 0, 0, &hash) != FALSE &&
        CryptHashData(hash, message.data(), static_cast<DWORD>(message.size()), 0) != FALSE) {
        DWORD length = 0;
        if (CryptSignHash(hash, AT_SIGNATURE, nullptr, 0, nullptr, &length) != FALSE) {
            signature.assign(length, 0);
            if (CryptSignHash(hash, AT_SIGNATURE, nullptr, 0, signature.data(), &length) != FALSE) {
                signature.resize(length);
                std::reverse(signature.begin(), signature.end());  // (lowest byte first, as it keeps its numbers)
                ok = true;
            }
        }
    }
    if (!ok) error = "signing failed (" + lastErrorText() + ")";
    if (hash != 0) CryptDestroyHash(hash);
    if (key != 0) CryptDestroyKey(key);
    return ok;
#else
    const unsigned char* cursor = privateKey.data();
    const std::unique_ptr<EVP_PKEY, KeyFree> key(d2i_AutoPrivateKey(nullptr, &cursor, static_cast<long>(privateKey.size())));  // (PKCS#8 or PKCS#1)
    if (!key) {
        error = "the private key cannot be read";
        return false;
    }
    const std::unique_ptr<EVP_MD_CTX, DigestFree> context(EVP_MD_CTX_new());
    std::size_t size = 0;
    if (!context || EVP_DigestSignInit(context.get(), nullptr, EVP_sha256(), nullptr, key.get()) != 1 ||
        EVP_DigestSign(context.get(), nullptr, &size, message.data(), message.size()) != 1) {
        error = "signing failed (" + sslError() + ")";
        return false;
    }
    signature.assign(size, 0);
    if (EVP_DigestSign(context.get(), signature.data(), &size, message.data(), message.size()) != 1) {
        error = "signing failed (" + sslError() + ")";
        return false;
    }
    signature.resize(size);  // (PKCS#1 v1.5 padding, the default for an RSA key)
    return true;
#endif
}

// ---- Cfb8 ---------------------------------------------------------------------------------------------------------------------------------------------------

Cfb8::~Cfb8() {
#ifdef _WIN32
    if (key_ != nullptr) CryptDestroyKey(reinterpret_cast<HCRYPTKEY>(key_));
#else
    // (alg_ is the context that encrypts and key_ the one that decrypts: a stream in CFB mode goes one way, and each of the two directions has its own Cfb8)
    if (alg_ != nullptr) EVP_CIPHER_CTX_free(static_cast<EVP_CIPHER_CTX*>(alg_));
    if (key_ != nullptr) EVP_CIPHER_CTX_free(static_cast<EVP_CIPHER_CTX*>(key_));
#endif
}

bool Cfb8::init(const std::uint8_t* key, const std::uint8_t* iv) {
#ifdef _WIN32
    // The key as plain AES that encrypts one block at a time (ECB): the CFB-8 chaining is done in process(), see there.
    struct {
        BLOBHEADER header;
        DWORD size;
        BYTE key[16];
    } blob{};
    blob.header.bType = PLAINTEXTKEYBLOB;
    blob.header.bVersion = CUR_BLOB_VERSION;
    blob.header.aiKeyAlg = CALG_AES_128;
    blob.size = 16;
    std::copy(key, key + 16, blob.key);
    HCRYPTKEY handle = 0;
    DWORD mode = CRYPT_MODE_ECB;
    const bool ok = provider() != 0 && CryptImportKey(provider(), reinterpret_cast<const BYTE*>(&blob), sizeof blob, 0, 0, &handle) != FALSE &&
                    CryptSetKeyParam(handle, KP_MODE, reinterpret_cast<const BYTE*>(&mode), 0) != FALSE;
    SecureZeroMemory(&blob, sizeof blob);
    if (!ok) {
        if (handle != 0) CryptDestroyKey(handle);
        return false;
    }
    key_ = reinterpret_cast<void*>(handle);
    std::copy(iv, iv + 16, iv_);  // (the shift register: the last 16 bytes of ciphertext, the IV to begin with)
    return true;
#else
    EVP_CIPHER_CTX* encrypting = EVP_CIPHER_CTX_new();
    EVP_CIPHER_CTX* decrypting = EVP_CIPHER_CTX_new();
    const bool ok = encrypting != nullptr && decrypting != nullptr &&
                    EVP_EncryptInit_ex(encrypting, EVP_aes_128_cfb8(), nullptr, key, iv) == 1 &&
                    EVP_DecryptInit_ex(decrypting, EVP_aes_128_cfb8(), nullptr, key, iv) == 1;
    if (!ok) {
        EVP_CIPHER_CTX_free(encrypting);
        EVP_CIPHER_CTX_free(decrypting);
        return false;
    }
    alg_ = encrypting;
    key_ = decrypting;
    return true;
#endif
}

void Cfb8::process(std::uint8_t* data, std::size_t n, bool encrypt) {
#ifdef _WIN32
    // CFB-8: each byte is XORed with the first byte of AES(the last 16 bytes of ciphertext). The library's own CFB mode only takes whole blocks until the stream
    // ends, and a connection's stream does not come in whole blocks, so the chaining is done here and the library only encrypts blocks.
    if (key_ == nullptr || n == 0) return;
    const auto handle = reinterpret_cast<HCRYPTKEY>(key_);
    if (encrypt) {
        // Each byte's block needs the byte before it encrypted: one block at a time. (What a client sends is small.)
        for (std::size_t i = 0; i < n; ++i) {
            std::uint8_t block[16];
            std::memcpy(block, iv_, 16);
            DWORD length = 16;
            if (CryptEncrypt(handle, 0, FALSE, 0, block, &length, sizeof block) == FALSE) return;
            data[i] ^= block[0];
            std::memmove(iv_, iv_ + 1, 15);
            iv_[15] = data[i];
        }
        return;
    }
    // Decrypting, all the ciphertext is already there, and so is every byte's block: they are encrypted in one call per slice. (What a server sends is not small.)
    constexpr std::size_t kSlice = 4096;
    static thread_local std::vector<std::uint8_t> blocks;
    blocks.resize(kSlice * 16);
    for (std::size_t done = 0; done < n;) {
        const std::size_t count = std::min(kSlice, n - done);
        std::uint8_t window[16];
        std::memcpy(window, iv_, 16);
        for (std::size_t i = 0; i < count; ++i) {
            std::memcpy(&blocks[i * 16], window, 16);
            std::memmove(window, window + 1, 15);
            window[15] = data[done + i];
        }
        DWORD length = static_cast<DWORD>(count * 16);
        if (CryptEncrypt(handle, 0, FALSE, 0, blocks.data(), &length, static_cast<DWORD>(blocks.size())) == FALSE) return;
        for (std::size_t i = 0; i < count; ++i) data[done + i] ^= blocks[i * 16];
        std::memcpy(iv_, window, 16);
        done += count;
    }
#else
    if (key_ == nullptr || n == 0) return;
    EVP_CIPHER_CTX* context = static_cast<EVP_CIPHER_CTX*>(encrypt ? alg_ : key_);
    int written = 0;
    // (in place is allowed for a stream mode; a chunk is far below the 2 GB an int holds)
    if (encrypt) EVP_EncryptUpdate(context, data, &written, data, static_cast<int>(n));
    else EVP_DecryptUpdate(context, data, &written, data, static_cast<int>(n));
#endif
}

}  // namespace falcon::net
