// Blackwall - experimental Xbox Series X|S (Scarlett / Gen9) title runner.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "lilith_multiplayer.hpp"
#include "lilith_json.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winhttp.h>
#pragma comment(lib, "winhttp.lib")
#endif

namespace lilith {

namespace {

constexpr const char* kNameFile = "name.txt";
constexpr const char* kJoinFile = "launch-join.txt";
constexpr std::size_t kMaxManifestBytes = 4096;
constexpr std::size_t kMaxServerListBytes = 4u * 1024u * 1024u;
constexpr std::size_t kMaxDllBytes = 64u * 1024u * 1024u;

const std::array<std::uint8_t, 32> kReleaseKey = {
    0x4f, 0xf8, 0x60, 0xb1, 0xfa, 0xc6, 0x1c, 0xad,
    0x8b, 0xdd, 0xc5, 0xd7, 0x49, 0x29, 0xec, 0x74,
    0x0d, 0xf2, 0xa8, 0x15, 0x06, 0xe2, 0x0d, 0x71,
    0xad, 0x83, 0x09, 0xef, 0xe2, 0x6e, 0x03, 0x77,
};

std::string ToLowerAscii(std::string_view sv) {
    std::string out(sv);
    for (char& c : out) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

bool EqualsIgnoreCase(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

std::string TrimAscii(std::string_view sv) {
    while (!sv.empty() && static_cast<unsigned char>(sv.front()) <= 32) sv.remove_prefix(1);
    while (!sv.empty() && static_cast<unsigned char>(sv.back()) <= 32) sv.remove_suffix(1);
    return std::string(sv);
}

std::string BytesToHexLower(const std::uint8_t* data, std::size_t size) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.resize(size * 2);
    for (std::size_t i = 0; i < size; ++i) {
        out[i * 2] = kHex[(data[i] >> 4) & 0x0fu];
        out[i * 2 + 1] = kHex[data[i] & 0x0fu];
    }
    return out;
}

int HexDigitValue(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool DecodeHexFixed(std::string_view hex, std::uint8_t* out, std::size_t out_len) {
    if (hex.size() != out_len * 2) return false;
    for (std::size_t i = 0; i < out_len; ++i) {
        const int hi = HexDigitValue(hex[i * 2]);
        const int lo = HexDigitValue(hex[i * 2 + 1]);
        if (hi < 0 || lo < 0) return false;
        out[i] = static_cast<std::uint8_t>((hi << 4) | lo);
    }
    return true;
}

// Collapses whitespace/control bytes and truncates cleanly on UTF-8 codepoint count.
std::string TidyUntrustedText(std::string_view text, std::size_t max_chars) {
    std::string out;
    out.reserve((std::min)(text.size(), max_chars * 4));
    bool pending_space = false;
    std::size_t chars = 0;
    std::size_t i = 0;
    while (i < text.size() && chars < max_chars) {
        const unsigned char b = static_cast<unsigned char>(text[i]);
        if (b <= 32 || b == 127) {
            if (!out.empty()) pending_space = true;
            ++i;
            continue;
        }
        std::size_t seq = 1;
        if ((b & 0x80u) == 0) seq = 1;
        else if ((b & 0xE0u) == 0xC0u) seq = 2;
        else if ((b & 0xF0u) == 0xE0u) seq = 3;
        else if ((b & 0xF8u) == 0xF0u) seq = 4;
        if (i + seq > text.size()) break;
        if (pending_space) {
            if (chars + 1 >= max_chars) break;
            out.push_back(' ');
            ++chars;
            pending_space = false;
        }
        out.append(text.data() + i, seq);
        ++chars;
        i += seq;
    }
    return out;
}

// --- SHA-256 ---

struct Sha256Ctx {
    std::uint32_t state[8] = {
        0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
        0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u,
    };
    std::uint64_t total_len = 0;
    std::uint8_t buf[64] = {};
    std::size_t buf_len = 0;
};

inline std::uint32_t Rotr32(std::uint32_t x, int n) {
    return (x >> n) | (x << (32 - n));
}

void Sha256Compress(Sha256Ctx& ctx, const std::uint8_t block[64]) {
    static constexpr std::uint32_t kK[64] = {
        0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
        0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
        0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
        0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
        0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
        0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
        0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
        0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u,
    };
    std::uint32_t w[64];
    for (int i = 0; i < 16; ++i) {
        w[i] = (static_cast<std::uint32_t>(block[i * 4]) << 24) |
               (static_cast<std::uint32_t>(block[i * 4 + 1]) << 16) |
               (static_cast<std::uint32_t>(block[i * 4 + 2]) << 8) |
               static_cast<std::uint32_t>(block[i * 4 + 3]);
    }
    for (int i = 16; i < 64; ++i) {
        const std::uint32_t s0 = Rotr32(w[i - 15], 7) ^ Rotr32(w[i - 15], 18) ^ (w[i - 15] >> 3);
        const std::uint32_t s1 = Rotr32(w[i - 2], 17) ^ Rotr32(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    std::uint32_t a = ctx.state[0], b = ctx.state[1], c = ctx.state[2], d = ctx.state[3];
    std::uint32_t e = ctx.state[4], f = ctx.state[5], g = ctx.state[6], h = ctx.state[7];
    for (int i = 0; i < 64; ++i) {
        const std::uint32_t S1 = Rotr32(e, 6) ^ Rotr32(e, 11) ^ Rotr32(e, 25);
        const std::uint32_t ch = (e & f) ^ ((~e) & g);
        const std::uint32_t t1 = h + S1 + ch + kK[i] + w[i];
        const std::uint32_t S0 = Rotr32(a, 2) ^ Rotr32(a, 13) ^ Rotr32(a, 22);
        const std::uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        const std::uint32_t t2 = S0 + maj;
        h = g; g = f; f = e; e = d + t1;
        d = c; c = b; b = a; a = t1 + t2;
    }
    ctx.state[0] += a; ctx.state[1] += b; ctx.state[2] += c; ctx.state[3] += d;
    ctx.state[4] += e; ctx.state[5] += f; ctx.state[6] += g; ctx.state[7] += h;
}

void Sha256Update(Sha256Ctx& ctx, const std::uint8_t* data, std::size_t len) {
    ctx.total_len += len;
    while (len > 0) {
        const std::size_t take = (std::min)(len, 64 - ctx.buf_len);
        std::memcpy(ctx.buf + ctx.buf_len, data, take);
        ctx.buf_len += take;
        data += take;
        len -= take;
        if (ctx.buf_len == 64) {
            Sha256Compress(ctx, ctx.buf);
            ctx.buf_len = 0;
        }
    }
}

std::array<std::uint8_t, 32> Sha256Final(Sha256Ctx& ctx) {
    const std::uint64_t bit_len = ctx.total_len * 8u;
    const std::uint8_t pad = 0x80u;
    Sha256Update(ctx, &pad, 1);
    const std::uint8_t zero = 0u;
    while (ctx.buf_len != 56) Sha256Update(ctx, &zero, 1);
    std::uint8_t len_be[8];
    for (int i = 0; i < 8; ++i) len_be[7 - i] = static_cast<std::uint8_t>((bit_len >> (i * 8)) & 0xffu);
    Sha256Update(ctx, len_be, 8);
    std::array<std::uint8_t, 32> out{};
    for (int i = 0; i < 8; ++i) {
        out[i * 4] = static_cast<std::uint8_t>((ctx.state[i] >> 24) & 0xffu);
        out[i * 4 + 1] = static_cast<std::uint8_t>((ctx.state[i] >> 16) & 0xffu);
        out[i * 4 + 2] = static_cast<std::uint8_t>((ctx.state[i] >> 8) & 0xffu);
        out[i * 4 + 3] = static_cast<std::uint8_t>(ctx.state[i] & 0xffu);
    }
    return out;
}

// --- SHA-512 (for Ed25519 verification) ---

struct Sha512Ctx {
    std::uint64_t state[8] = {
        0x6a09e667f3bcc908ULL, 0xbb67ae8584caa73bULL, 0x3c6ef372fe94f82bULL, 0xa54ff53a5f1d36f1ULL,
        0x510e527fade682d1ULL, 0x9b05688c2b3e6c1fULL, 0x1f83d9abfb41bd6bULL, 0x5be0cd19137e2179ULL,
    };
    std::uint64_t total_lo = 0;
    std::uint64_t total_hi = 0;
    std::uint8_t buf[128] = {};
    std::size_t buf_len = 0;
};

inline std::uint64_t Rotr64(std::uint64_t x, int n) {
    return (x >> n) | (x << (64 - n));
}

void Sha512Compress(Sha512Ctx& ctx, const std::uint8_t block[128]) {
    static constexpr std::uint64_t kK[80] = {
        0x428a2f98d728ae22ULL, 0x7137449123ef65cdULL, 0xb5c0fbcfec4d3b2fULL, 0xe9b5dba58189dbbcULL,
        0x3956c25bf348b538ULL, 0x59f111f1b605d019ULL, 0x923f82a4af194f9bULL, 0xab1c5ed5da6d8118ULL,
        0xd807aa98a3030242ULL, 0x12835b0145706fbeULL, 0x243185be4ee4b28cULL, 0x550c7dc3d5ffb4e2ULL,
        0x72be5d74f27b896fULL, 0x80deb1fe3b1696b1ULL, 0x9bdc06a725c71235ULL, 0xc19bf174cf692694ULL,
        0xe49b69c19ef14ad2ULL, 0xefbe4786384f25e3ULL, 0x0fc19dc68b8cd5b5ULL, 0x240ca1cc77ac9c65ULL,
        0x2de92c6f592b0275ULL, 0x4a7484aa6ea6e483ULL, 0x5cb0a9dcbd41fbd4ULL, 0x76f988da831153b5ULL,
        0x983e5152ee66dfabULL, 0xa831c66d2db43210ULL, 0xb00327c898fb213fULL, 0xbf597fc7beef0ee4ULL,
        0xc6e00bf33da88fc2ULL, 0xd5a79147930aa725ULL, 0x06ca6351e003826fULL, 0x142929670a0e6e70ULL,
        0x27b70a8546d22ffcULL, 0x2e1b21385c26c926ULL, 0x4d2c6dfc5ac42aedULL, 0x53380d139d95b3dfULL,
        0x650a73548baf63deULL, 0x766a0abb3c77b2a8ULL, 0x81c2c92e47edaee6ULL, 0x92722c851482353bULL,
        0xa2bfe8a14cf10364ULL, 0xa81a664bbc423001ULL, 0xc24b8b70d0f89791ULL, 0xc76c51a30654be30ULL,
        0xd192e819d6ef5218ULL, 0xd69906245565a910ULL, 0xf40e35855771202aULL, 0x106aa07032bbd1b8ULL,
        0x19a4c116b8d2d0c8ULL, 0x1e376c085141ab53ULL, 0x2748774cdf8eeb99ULL, 0x34b0bcb5e19b48a8ULL,
        0x391c0cb3c5c95a63ULL, 0x4ed8aa4ae3418acbULL, 0x5b9cca4f7763e373ULL, 0x682e6ff3d6b2b8a3ULL,
        0x748f82ee5defb2fcULL, 0x78a5636f43172f60ULL, 0x84c87814a1f0ab72ULL, 0x8cc702081a6439ecULL,
        0x90befffa23631e28ULL, 0xa4506cebde82bde9ULL, 0xbef9a3f7b2c67915ULL, 0xc67178f2e372532bULL,
        0xca273eceea26619cULL, 0xd186b8c721c0c207ULL, 0xeada7dd6cde0eb1eULL, 0xf57d4f7fee6ed178ULL,
        0x06f067aa72176fbaULL, 0x0a637dc5a2c898a6ULL, 0x113f9804bef90daeULL, 0x1b710b35131c471bULL,
        0x28db77f523047d84ULL, 0x32caab7b40c72493ULL, 0x3c9ebe0a15c9bebcULL, 0x431d67c49c100d4cULL,
        0x4cc5d4becb3e42b6ULL, 0x597f299cfc657e2aULL, 0x5fcb6fab3ad6faecULL, 0x6c44198c4a475817ULL,
    };
    std::uint64_t w[80];
    for (int i = 0; i < 16; ++i) {
        std::uint64_t v = 0;
        for (int j = 0; j < 8; ++j) v = (v << 8) | block[i * 8 + j];
        w[i] = v;
    }
    for (int i = 16; i < 80; ++i) {
        const std::uint64_t s0 = Rotr64(w[i - 15], 1) ^ Rotr64(w[i - 15], 8) ^ (w[i - 15] >> 7);
        const std::uint64_t s1 = Rotr64(w[i - 2], 19) ^ Rotr64(w[i - 2], 61) ^ (w[i - 2] >> 6);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    std::uint64_t a = ctx.state[0], b = ctx.state[1], c = ctx.state[2], d = ctx.state[3];
    std::uint64_t e = ctx.state[4], f = ctx.state[5], g = ctx.state[6], h = ctx.state[7];
    for (int i = 0; i < 80; ++i) {
        const std::uint64_t S1 = Rotr64(e, 14) ^ Rotr64(e, 18) ^ Rotr64(e, 41);
        const std::uint64_t ch = (e & f) ^ ((~e) & g);
        const std::uint64_t t1 = h + S1 + ch + kK[i] + w[i];
        const std::uint64_t S0 = Rotr64(a, 28) ^ Rotr64(a, 34) ^ Rotr64(a, 39);
        const std::uint64_t maj = (a & b) ^ (a & c) ^ (b & c);
        const std::uint64_t t2 = S0 + maj;
        h = g; g = f; f = e; e = d + t1;
        d = c; c = b; b = a; a = t1 + t2;
    }
    ctx.state[0] += a; ctx.state[1] += b; ctx.state[2] += c; ctx.state[3] += d;
    ctx.state[4] += e; ctx.state[5] += f; ctx.state[6] += g; ctx.state[7] += h;
}

void Sha512Update(Sha512Ctx& ctx, const std::uint8_t* data, std::size_t len) {
    const std::uint64_t prev = ctx.total_lo;
    ctx.total_lo += len;
    if (ctx.total_lo < prev) ++ctx.total_hi;
    while (len > 0) {
        const std::size_t take = (std::min)(len, 128 - ctx.buf_len);
        std::memcpy(ctx.buf + ctx.buf_len, data, take);
        ctx.buf_len += take;
        data += take;
        len -= take;
        if (ctx.buf_len == 128) {
            Sha512Compress(ctx, ctx.buf);
            ctx.buf_len = 0;
        }
    }
}

std::array<std::uint8_t, 64> Sha512Final(Sha512Ctx& ctx) {
    const std::uint64_t bit_lo = ctx.total_lo << 3;
    const std::uint64_t bit_hi = (ctx.total_hi << 3) | (ctx.total_lo >> 61);
    const std::uint8_t pad = 0x80u;
    Sha512Update(ctx, &pad, 1);
    const std::uint8_t zero = 0u;
    while (ctx.buf_len != 112) Sha512Update(ctx, &zero, 1);
    std::uint8_t len_be[16];
    for (int i = 0; i < 8; ++i) len_be[7 - i] = static_cast<std::uint8_t>((bit_hi >> (i * 8)) & 0xffu);
    for (int i = 0; i < 8; ++i) len_be[15 - i] = static_cast<std::uint8_t>((bit_lo >> (i * 8)) & 0xffu);
    Sha512Update(ctx, len_be, 16);
    std::array<std::uint8_t, 64> out{};
    for (int i = 0; i < 8; ++i) {
        for (int j = 0; j < 8; ++j) {
            out[i * 8 + j] = static_cast<std::uint8_t>((ctx.state[i] >> ((7 - j) * 8)) & 0xffu);
        }
    }
    return out;
}

// --- Ed25519 signature verification (TweetNaCl-style gf[16] limbs, RFC 8032) ---

using Gf = std::array<std::int64_t, 16>;

Gf GfZero() { return {}; }
Gf GfOne() { Gf o{}; o[0] = 1; return o; }

void Car25519(Gf& o) {
    for (int i = 0; i < 16; ++i) {
        o[i] += (1LL << 16);
        const std::int64_t c = o[i] >> 16;
        o[(i + 1) * (i < 15)] += c - 1 + 37 * (c - 1) * (i == 15);
        o[i] -= c << 16;
    }
}

void Sel25519(Gf& p, Gf& q, std::int64_t b) {
    const std::int64_t c = ~(b - 1);
    for (int i = 0; i < 16; ++i) {
        const std::int64_t t = c & (p[i] ^ q[i]);
        p[i] ^= t;
        q[i] ^= t;
    }
}

void Pack25519(std::uint8_t o[32], const Gf& n) {
    Gf m{}, t = n;
    Car25519(t);
    Car25519(t);
    Car25519(t);
    for (int j = 0; j < 2; ++j) {
        m[0] = t[0] - 0xffed;
        for (int i = 1; i < 15; ++i) {
            m[i] = t[i] - 0xffff - ((m[i - 1] >> 16) & 1);
            m[i - 1] &= 0xffff;
        }
        m[15] = t[15] - 0x7fff - ((m[14] >> 16) & 1);
        const std::int64_t b = (m[15] >> 16) & 1;
        m[14] &= 0xffff;
        Sel25519(t, m, 1 - b);
    }
    for (int i = 0; i < 16; ++i) {
        o[2 * i] = static_cast<std::uint8_t>(t[i] & 0xff);
        o[2 * i + 1] = static_cast<std::uint8_t>(t[i] >> 8);
    }
}

std::int64_t Neq25519(const Gf& a, const Gf& b) {
    std::uint8_t c[32], d[32];
    Pack25519(c, a);
    Pack25519(d, b);
    std::uint8_t diff = 0;
    for (int i = 0; i < 32; ++i) diff |= static_cast<std::uint8_t>(c[i] ^ d[i]);
    return diff != 0 ? 1 : 0;
}

std::uint8_t Par25519(const Gf& a) {
    std::uint8_t d[32];
    Pack25519(d, a);
    return static_cast<std::uint8_t>(d[0] & 1);
}

void Unpack25519(Gf& o, const std::uint8_t n[32]) {
    for (int i = 0; i < 16; ++i) {
        o[i] = static_cast<std::int64_t>(n[2 * i]) + (static_cast<std::int64_t>(n[2 * i + 1]) << 8);
    }
    o[15] &= 0x7fff;
}

Gf GfAdd(const Gf& a, const Gf& b) {
    Gf o{};
    for (int i = 0; i < 16; ++i) o[i] = a[i] + b[i];
    return o;
}

Gf GfSub(const Gf& a, const Gf& b) {
    Gf o{};
    for (int i = 0; i < 16; ++i) o[i] = a[i] - b[i];
    return o;
}

Gf GfMul(const Gf& a, const Gf& b) {
    std::int64_t t[31] = {};
    for (int i = 0; i < 16; ++i) {
        for (int j = 0; j < 16; ++j) t[i + j] += a[i] * b[j];
    }
    for (int i = 0; i < 15; ++i) t[i] += 38 * t[i + 16];
    Gf o{};
    for (int i = 0; i < 16; ++i) o[i] = t[i];
    Car25519(o);
    Car25519(o);
    return o;
}

Gf GfSq(const Gf& a) { return GfMul(a, a); }

Gf GfInv(const Gf& i) {
    Gf c = i;
    for (int a = 253; a >= 0; --a) {
        c = GfSq(c);
        if (a != 2 && a != 4) c = GfMul(c, i);
    }
    return c;
}

Gf Pow2523(const Gf& i) {
    Gf c = i;
    for (int a = 250; a >= 0; --a) {
        c = GfSq(c);
        if (a != 1) c = GfMul(c, i);
    }
    return c;
}

const Gf kD2 = {0xf159, 0x26b2, 0x9b94, 0xebd6, 0xb156, 0x8283, 0x149a, 0x00e0,
                0xd130, 0xeef3, 0x80f2, 0x198e, 0xfce7, 0x56df, 0xd9dc, 0x2406};
const Gf kD = {0x78a3, 0x1359, 0x4dca, 0x75eb, 0xd8ab, 0x4141, 0x0a4d, 0x0070,
               0xe898, 0x7779, 0x4079, 0x8cc7, 0xfe73, 0x2b6f, 0x6cee, 0x5203};
const Gf kI = {0xa0b0, 0x4a0e, 0x1b27, 0xc4ee, 0xe478, 0xad2f, 0x1806, 0x2f43,
               0xd7a7, 0x3dfb, 0x0099, 0x2b4d, 0xdf0b, 0x4fc1, 0x2480, 0x2b83};
const Gf kX = {0xd51a, 0x8f25, 0x2d60, 0xc956, 0xa7b2, 0x9525, 0xc760, 0x692c,
               0xdc5c, 0xfdd6, 0xe231, 0xc0a4, 0x53fe, 0xcd6e, 0x36d3, 0x2169};
const Gf kY = {0x6658, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666,
               0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666};

struct Point {
    Gf x, y, z, t;
};

Point PointNeutral() { return {GfZero(), GfOne(), GfOne(), GfZero()}; }

void PointAdd(Point& p, const Point& q) {
    const Gf a = GfMul(GfSub(p.y, p.x), GfSub(q.y, q.x));
    const Gf b = GfMul(GfAdd(p.y, p.x), GfAdd(q.y, q.x));
    const Gf c = GfMul(GfMul(p.t, q.t), kD2);
    const Gf d = GfMul(p.z, GfAdd(q.z, q.z));
    const Gf e = GfSub(b, a);
    const Gf f = GfSub(d, c);
    const Gf g = GfAdd(d, c);
    const Gf h = GfAdd(b, a);
    p.x = GfMul(e, f);
    p.y = GfMul(h, g);
    p.t = GfMul(e, h);
    p.z = GfMul(f, g);
}

void CSwapPoint(Point& p, Point& q, std::int64_t b) {
    Sel25519(p.x, q.x, b);
    Sel25519(p.y, q.y, b);
    Sel25519(p.z, q.z, b);
    Sel25519(p.t, q.t, b);
}

void PackPoint(std::uint8_t r[32], const Point& p) {
    const Gf zi = GfInv(p.z);
    const Gf tx = GfMul(p.x, zi);
    const Gf ty = GfMul(p.y, zi);
    Pack25519(r, ty);
    r[31] ^= static_cast<std::uint8_t>(Par25519(tx) << 7);
}

bool UnpackNegPoint(Point& r, const std::uint8_t p[32]) {
    r.z = GfOne();
    Unpack25519(r.y, p);
    const Gf y2 = GfSq(r.y);
    const Gf num = GfSub(y2, r.z);
    const Gf den = GfAdd(GfMul(y2, kD), r.z);
    const Gf den2 = GfSq(den);
    const Gf den4 = GfSq(den2);
    const Gf den3 = GfMul(den2, den);
    const Gf den7 = GfMul(den4, den3);
    r.x = GfMul(GfMul(num, den3), Pow2523(GfMul(num, den7)));
    Gf chk = GfMul(GfSq(r.x), den);
    if (Neq25519(chk, num)) r.x = GfMul(r.x, kI);
    chk = GfMul(GfSq(r.x), den);
    if (Neq25519(chk, num)) return false;
    if (Par25519(r.x) == (p[31] >> 7)) r.x = GfSub(GfZero(), r.x);
    r.t = GfMul(r.x, r.y);
    return true;
}

void ScalarMult(Point& p, const Point& q, const std::uint8_t s[32]) {
    p = PointNeutral();
    Point qc = q;
    for (int i = 255; i >= 0; --i) {
        const std::int64_t b = (s[i / 8] >> (i & 7)) & 1;
        CSwapPoint(p, qc, b);
        PointAdd(qc, p);
        PointAdd(p, p);
        CSwapPoint(p, qc, b);
    }
}

void ScalarBase(Point& p, const std::uint8_t s[32]) {
    Point q{kX, kY, GfOne(), GfMul(kX, kY)};
    ScalarMult(p, q, s);
}

void ReduceModL(std::uint8_t r[32], const std::uint8_t x_in[64]) {
    static constexpr std::uint64_t kL[32] = {
        0xed, 0xd3, 0xf5, 0x5c, 0x1a, 0x63, 0x12, 0x58,
        0xd6, 0x9c, 0xf7, 0xa2, 0xde, 0xf9, 0xde, 0x14,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10,
    };
    std::int64_t x[64];
    for (int i = 0; i < 64; ++i) x[i] = x_in[i];
    for (int i = 63; i >= 32; --i) {
        std::int64_t carry = 0;
        for (int j = i - 32; j < i - 12; ++j) {
            x[j] += carry - 16 * x[i] * static_cast<std::int64_t>(kL[j - (i - 32)]);
            carry = (x[j] + 128) >> 8;
            x[j] -= carry * 256;
        }
        x[i - 12] += carry;
        x[i] = 0;
    }
    std::int64_t carry = 0;
    for (int j = 0; j < 32; ++j) {
        x[j] += carry - (x[31] >> 4) * static_cast<std::int64_t>(kL[j]);
        carry = x[j] >> 8;
        x[j] &= 255;
    }
    for (int j = 0; j < 32; ++j) x[j] -= carry * static_cast<std::int64_t>(kL[j]);
    for (int i = 0; i < 32; ++i) {
        x[i + 1] += x[i] >> 8;
        r[i] = static_cast<std::uint8_t>(x[i] & 255);
    }
}

// Rejects non-canonical scalars S >= L per RFC 8032.
bool ScalarLtL(const std::uint8_t s[32]) {
    static constexpr std::uint8_t kL[32] = {
        0xed, 0xd3, 0xf5, 0x5c, 0x1a, 0x63, 0x12, 0x58,
        0xd6, 0x9c, 0xf7, 0xa2, 0xde, 0xf9, 0xde, 0x14,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10,
    };
    for (int i = 31; i >= 0; --i) {
        if (s[i] < kL[i]) return true;
        if (s[i] > kL[i]) return false;
    }
    return false;
}

bool WriteFileAtomic(
    const std::filesystem::path& path,
    const std::uint8_t* data,
    std::size_t size,
    std::string& error_out) {
    std::error_code ec;
    if (!path.parent_path().empty()) {
        std::filesystem::create_directories(path.parent_path(), ec);
        if (ec) {
            error_out = "Could not create directory: " + ec.message();
            return false;
        }
    }
    std::filesystem::path tmp = path;
    tmp += ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) {
            error_out = "Could not open temporary file for writing.";
            return false;
        }
        if (size > 0) {
            out.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(size));
        }
        out.flush();
        if (!out.good()) {
            error_out = "Failed writing file.";
            out.close();
            std::filesystem::remove(tmp, ec);
            return false;
        }
    }
    std::filesystem::rename(tmp, path, ec);
    if (ec) {
        std::filesystem::remove(path, ec);
        ec.clear();
        std::filesystem::rename(tmp, path, ec);
        if (ec) {
            std::error_code rm_ec;
            std::filesystem::remove(tmp, rm_ec);
            error_out = "Could not finalize file: " + ec.message();
            return false;
        }
    }
    return true;
}

struct ModLookup {
    std::filesystem::path folder;
    std::filesystem::path path;
    bool enabled = false;
};

std::optional<ModLookup> FindModFile(
    const std::vector<std::filesystem::path>& dirs,
    std::string_view file_name) {
    std::error_code ec;
    for (const auto& dir : dirs) {
        if (dir.empty() || !std::filesystem::is_directory(dir, ec) || ec) {
            ec.clear();
            continue;
        }
        for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
            if (ec) break;
            if (!entry.is_regular_file(ec)) { ec.clear(); continue; }
            const std::string fname = entry.path().filename().string();
            if (EqualsIgnoreCase(fname, file_name)) {
                return ModLookup{dir, entry.path(), true};
            }
            const std::string disabled_name = std::string(file_name) + ".disabled";
            if (EqualsIgnoreCase(fname, disabled_name)) {
                return ModLookup{dir, entry.path(), false};
            }
        }
        const std::filesystem::path dis_dir = dir / ".disabled";
        if (std::filesystem::is_directory(dis_dir, ec) && !ec) {
            for (const auto& entry : std::filesystem::directory_iterator(dis_dir, ec)) {
                if (ec) break;
                if (!entry.is_regular_file(ec)) { ec.clear(); continue; }
                if (EqualsIgnoreCase(entry.path().filename().string(), file_name)) {
                    return ModLookup{dir, entry.path(), false};
                }
            }
        }
        ec.clear();
    }
    return std::nullopt;
}

#if defined(_WIN32)
bool WinHttpHttpsGet(
    const wchar_t* host,
    const wchar_t* path,
    std::size_t max_bytes,
    std::uint32_t timeout_ms,
    std::vector<std::uint8_t>& out_bytes,
    std::string& error_out) {
    out_bytes.clear();
    HINTERNET hSession = WinHttpOpen(
        L"Blackwall-Launcher/" L"" LILITH_VERSION_STRING,
        WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
        WINHTTP_NO_PROXY_NAME,
        WINHTTP_NO_PROXY_BYPASS,
        0);
    if (!hSession) {
        error_out = "Could not open HTTPS session.";
        return false;
    }
    WinHttpSetTimeouts(hSession, 10000, 10000, 15000, timeout_ms);
    DWORD redirect_policy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    WinHttpSetOption(hSession, WINHTTP_OPTION_REDIRECT_POLICY, &redirect_policy, sizeof(redirect_policy));

    HINTERNET hConnect = WinHttpConnect(hSession, host, INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!hConnect) {
        WinHttpCloseHandle(hSession);
        error_out = "Could not connect to server.";
        return false;
    }
    HINTERNET hReq = WinHttpOpenRequest(
        hConnect, L"GET", path, nullptr, WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (!hReq) {
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        error_out = "Could not create HTTPS request.";
        return false;
    }
    WinHttpSetOption(hReq, WINHTTP_OPTION_REDIRECT_POLICY, &redirect_policy, sizeof(redirect_policy));

    const BOOL sent = WinHttpSendRequest(hReq, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                                         WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
                      WinHttpReceiveResponse(hReq, nullptr);
    DWORD status = 0;
    bool ok = false;
    if (sent) {
        DWORD sz = sizeof(status);
        WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &status, &sz, WINHTTP_NO_HEADER_INDEX);
        if (status == 200) {
            ok = true;
            DWORD avail = 0;
            while (WinHttpQueryDataAvailable(hReq, &avail) && avail > 0) {
                if (out_bytes.size() + avail > max_bytes) {
                    ok = false;
                    error_out = "Download exceeded maximum allowed size.";
                    break;
                }
                const std::size_t off = out_bytes.size();
                out_bytes.resize(off + avail);
                DWORD read = 0;
                if (!WinHttpReadData(hReq, out_bytes.data() + off, avail, &read)) {
                    ok = false;
                    error_out = "Failed reading HTTPS response.";
                    break;
                }
                out_bytes.resize(off + read);
                if (read == 0) break;
            }
        } else if (status >= 300 && status < 400) {
            error_out = "Unexpected redirect refused.";
        } else {
            error_out = "HTTP " + std::to_string(status);
        }
    } else {
        error_out = "Network request failed.";
    }
    WinHttpCloseHandle(hReq);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);
    if (!ok) out_bytes.clear();
    return ok;
}
#endif

}  // namespace

const std::array<std::uint8_t, 32>& GetFasterMpReleaseKey() {
    return kReleaseKey;
}

std::string ComputeSha256Hex(const std::uint8_t* data, std::size_t size) {
    Sha256Ctx ctx;
    if (size > 0 && data != nullptr) {
        Sha256Update(ctx, data, size);
    }
    const auto digest = Sha256Final(ctx);
    return BytesToHexLower(digest.data(), digest.size());
}

std::string ComputeSha256Hex(const std::vector<std::uint8_t>& bytes) {
    return ComputeSha256Hex(bytes.data(), bytes.size());
}

bool VerifyEd25519Signature(
    const std::array<std::uint8_t, 32>& public_key,
    const std::uint8_t* message,
    std::size_t message_len,
    const std::array<std::uint8_t, 64>& signature) {
    if (!ScalarLtL(signature.data() + 32)) return false;
    Point a{};
    if (!UnpackNegPoint(a, public_key.data())) return false;

    Sha512Ctx hctx;
    Sha512Update(hctx, signature.data(), 32);
    Sha512Update(hctx, public_key.data(), 32);
    if (message_len > 0 && message != nullptr) {
        Sha512Update(hctx, message, message_len);
    }
    const auto h_full = Sha512Final(hctx);
    std::uint8_t h_red[32];
    ReduceModL(h_red, h_full.data());

    Point p{}, q{};
    ScalarMult(p, a, h_red);
    ScalarBase(q, signature.data() + 32);
    PointAdd(p, q);
    std::uint8_t check[32];
    PackPoint(check, p);
    std::uint8_t diff = 0;
    for (int i = 0; i < 32; ++i) diff |= static_cast<std::uint8_t>(check[i] ^ signature[i]);
    return diff == 0;
}

bool ValidateFasterMpPlayerName(std::string_view name) {
    if (name.size() < 3 || name.size() > 16) return false;
    auto is_alnum = [](unsigned char c) {
        return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
    };
    if (!is_alnum(static_cast<unsigned char>(name.front())) ||
        !is_alnum(static_cast<unsigned char>(name.back()))) {
        return false;
    }
    bool prev_space = false;
    for (char ch : name) {
        const unsigned char c = static_cast<unsigned char>(ch);
        if (!is_alnum(c) && c != ' ' && c != '_' && c != '-') return false;
        if (c == ' ' && prev_space) return false;
        prev_space = (c == ' ');
    }
    const std::string low = ToLowerAscii(name);
    return low != "player" && low != "unnamed";
}

bool ValidateFasterMpAddress(std::string_view join) {
    if (join.empty() || join.size() > 262) return false;
    const std::size_t colon = join.rfind(':');
    if (colon == std::string_view::npos || colon == 0 || colon + 1 >= join.size()) return false;
    std::uint32_t port = 0;
    for (std::size_t i = colon + 1; i < join.size(); ++i) {
        const char c = join[i];
        if (c < '0' || c > '9') return false;
        port = port * 10u + static_cast<std::uint32_t>(c - '0');
        if (port > 65535u) return false;
    }
    if (port == 0) return false;
    for (char ch : join) {
        const unsigned char c = static_cast<unsigned char>(ch);
        const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                        c == '.' || c == '-' || c == ':' || c == '[' || c == ']' || c == '_';
        if (!ok) return false;
    }
    return true;
}

bool ValidateFasterMpFingerprint(std::string_view hex) {
    if (hex.size() != 64) return false;
    for (char c : hex) {
        if (HexDigitValue(c) < 0) return false;
    }
    return true;
}

std::string FasterMpModeOfServerName(std::string_view name) {
    const std::size_t open = name.rfind(" (");
    if (open == std::string_view::npos) return "any";
    const std::string_view suffix = name.substr(open + 2);
    if (EqualsIgnoreCase(suffix, "story mode)")) return "story";
    if (EqualsIgnoreCase(suffix, "free roam)")) return "free";
    return "any";
}

bool ParseFasterMpServersJson(
    std::string_view json_body,
    std::vector<FasterMpServer>& out_servers,
    std::string& error_out) {
    out_servers.clear();
    json::Value root;
    if (!json::Parse(json_body, root, error_out) || !root.IsObject()) {
        if (error_out.empty()) error_out = "Malformed server list JSON.";
        return false;
    }
    const json::Value* arr = root.Find("servers");
    if (!arr || !arr->IsArray()) {
        error_out = "Server list JSON missing 'servers' array.";
        return false;
    }
    for (const auto& item : arr->array_val) {
        if (!item.IsObject()) continue;
        FasterMpServer srv;
        if (const json::Value* v = item.Find("join"); v && v->IsString()) srv.join = v->string_val;
        if (const json::Value* v = item.Find("fingerprint"); v && v->IsString()) srv.fingerprint = v->string_val;
        if (!ValidateFasterMpAddress(srv.join) || !ValidateFasterMpFingerprint(srv.fingerprint)) continue;

        std::string raw_name;
        if (const json::Value* v = item.Find("name"); v && v->IsString()) raw_name = v->string_val;
        srv.mode = FasterMpModeOfServerName(raw_name);
        srv.name = TidyUntrustedText(raw_name, 80);
        if (srv.name.empty()) continue;

        if (const json::Value* v = item.Find("description"); v && v->IsString()) {
            srv.description = TidyUntrustedText(v->string_val, 200);
        }
        if (const json::Value* tags = item.Find("tags"); tags && tags->IsArray()) {
            for (const auto& tval : tags->array_val) {
                if (!tval.IsString()) continue;
                std::string t = TidyUntrustedText(tval.string_val, 24);
                if (!t.empty() && t != "first-join-v1") {
                    srv.tags.push_back(std::move(t));
                    if (srv.tags.size() >= 6) break;
                }
            }
        }
        std::uint32_t max_p = 0;
        if (const json::Value* v = item.Find("max_players"); v && v->IsNumber()) {
            max_p = static_cast<std::uint32_t>(v->AsUintOr(0));
        }
        std::uint32_t count = 0;
        if (const json::Value* v = item.Find("player_count"); v && v->IsNumber()) {
            count = static_cast<std::uint32_t>(v->AsUintOr(0));
        }
        if (const json::Value* v = item.Find("players"); v && v->IsArray()) {
            count = (std::max)(count, static_cast<std::uint32_t>(v->array_val.size()));
        }
        srv.max_players = max_p;
        srv.players = (std::min)(count, max_p);
        out_servers.push_back(std::move(srv));
    }
    std::stable_sort(out_servers.begin(), out_servers.end(),
                     [](const FasterMpServer& a, const FasterMpServer& b) {
                         return a.players > b.players;
                     });
    return true;
}

bool VerifyFasterMpManifest(
    const std::array<std::uint8_t, 32>& public_key,
    std::string_view manifest_bytes,
    std::string_view signature_hex,
    std::uint32_t min_build,
    FasterMpManifest& out_manifest,
    std::string& error_out) {
    static constexpr const char* kUnsigned =
        "The FasterMP download is not signed by its authors. Nothing was changed.";
    const std::string trimmed = TrimAscii(signature_hex);
    std::array<std::uint8_t, 64> sig{};
    if (!DecodeHexFixed(trimmed, sig.data(), sig.size())) {
        error_out = kUnsigned;
        return false;
    }
    if (!VerifyEd25519Signature(
            public_key,
            reinterpret_cast<const std::uint8_t*>(manifest_bytes.data()),
            manifest_bytes.size(),
            sig)) {
        error_out = kUnsigned;
        return false;
    }
    json::Value root;
    std::string perr;
    if (!json::Parse(manifest_bytes, root, perr) || !root.IsObject()) {
        error_out = "Could not read FasterMP release manifest.";
        return false;
    }
    const json::Value* build_v = root.Find("build");
    const json::Value* sha_v = root.Find("sha256");
    const json::Value* host_sha_v = root.Find("host_sha256");
    if (!build_v || !build_v->IsNumber() ||
        !sha_v || !sha_v->IsString() || !host_sha_v || !host_sha_v->IsString()) {
        error_out = "FasterMP release manifest is missing required fields.";
        return false;
    }
    const auto build = static_cast<std::uint32_t>(build_v->AsUintOr(0));
    if (build < min_build) {
        error_out = kUnsigned;
        return false;
    }
    out_manifest.build = build;
    out_manifest.sha256 = sha_v->string_val;
    out_manifest.host_sha256 = host_sha_v->string_val;
    return true;
}

bool IsFasterMpFileName(std::string_view file_name) {
#if defined(_WIN32)
    return EqualsIgnoreCase(file_name, kFasterMpHostDll) ||
           EqualsIgnoreCase(file_name, kFasterMpClientDll);
#else
    (void)file_name;
    return false;
#endif
}

FasterMpStatus GetFasterMpStatus(const std::vector<std::filesystem::path>& mods_dirs) {
    FasterMpStatus st;
#if defined(_WIN32)
    st.supported_platform = true;
    const auto host = FindModFile(mods_dirs, kFasterMpHostDll);
    const auto client = FindModFile(mods_dirs, kFasterMpClientDll);
    st.installed = host.has_value() && client.has_value();
    st.enabled = host.has_value() && client.has_value() && host->enabled && client->enabled;
#else
    (void)mods_dirs;
    st.supported_platform = false;
#endif
    return st;
}

std::filesystem::path GetFasterMpDataDir() {
#if defined(_WIN32)
    DWORD len = GetEnvironmentVariableA("LOCALAPPDATA", nullptr, 0);
    if (len == 0) return {};
    std::string lad(static_cast<std::size_t>(len), '\0');
    DWORD written = GetEnvironmentVariableA("LOCALAPPDATA", lad.data(), len);
    if (written == 0 || written >= len) return {};
    lad.resize(written);
    std::filesystem::path p(lad);
    if (!p.is_absolute()) return {};
    // FasterMP's signed third-party binary reads name.txt and launch-join.txt
    // from this fixed LOCALAPPDATA subfolder across all compatible runners.
    return p / "larp" / "mods-data" / "sixm";
#else
    return {};
#endif
}

std::string LoadFasterMpPlayerName(const std::filesystem::path& data_dir) {
    const std::filesystem::path dir = data_dir.empty() ? GetFasterMpDataDir() : data_dir;
    if (dir.empty()) return {};
    std::ifstream in(dir / kNameFile, std::ios::binary);
    if (!in) return {};
    char buf[65] = {};
    in.read(buf, 64);
    const std::string trimmed = TrimAscii(std::string_view(buf, static_cast<std::size_t>(in.gcount())));
    return ValidateFasterMpPlayerName(trimmed) ? trimmed : std::string{};
}

bool SaveFasterMpPlayerName(
    std::string_view name,
    std::string& error_out,
    const std::filesystem::path& data_dir) {
    if (!ValidateFasterMpPlayerName(name)) {
        error_out = "Use 3 to 16 English letters or digits. Spaces, _ and - are allowed inside.";
        return false;
    }
    const std::filesystem::path dir = data_dir.empty() ? GetFasterMpDataDir() : data_dir;
    if (dir.empty()) {
        error_out = "LOCALAPPDATA is not set.";
        return false;
    }
    return WriteFileAtomic(
        dir / kNameFile,
        reinterpret_cast<const std::uint8_t*>(name.data()),
        name.size(),
        error_out);
}

bool SaveFasterMpJoinChoice(
    const std::optional<FasterMpJoinChoice>& choice,
    std::string& error_out,
    const std::filesystem::path& data_dir) {
    const std::filesystem::path dir = data_dir.empty() ? GetFasterMpDataDir() : data_dir;
    if (dir.empty()) {
        if (!choice.has_value()) return true;
        error_out = "LOCALAPPDATA is not set.";
        return false;
    }
    const std::filesystem::path file = dir / kJoinFile;
    if (!choice.has_value()) {
        std::error_code ec;
        std::filesystem::remove(file, ec);
        return true;
    }
    if (!ValidateFasterMpAddress(choice->join) || !ValidateFasterMpFingerprint(choice->fingerprint)) {
        error_out = "This server cannot be joined from here.";
        return false;
    }
    const std::string mode = (choice->mode == "free" || choice->mode == "story") ? choice->mode : "any";
    const std::string line = choice->join + " " + ToLowerAscii(choice->fingerprint) + " " + mode;
    return WriteFileAtomic(
        file,
        reinterpret_cast<const std::uint8_t*>(line.data()),
        line.size(),
        error_out);
}

bool HasFasterMpJoinFile(const std::filesystem::path& data_dir) {
    const std::filesystem::path dir = data_dir.empty() ? GetFasterMpDataDir() : data_dir;
    if (dir.empty()) return false;
    std::error_code ec;
    return std::filesystem::is_regular_file(dir / kJoinFile, ec) && !ec;
}

bool FetchFasterMpServers(
    std::vector<FasterMpServer>& out_servers,
    std::string& error_out) {
#if defined(_WIN32)
    std::vector<std::uint8_t> body;
    if (!WinHttpHttpsGet(L"fastermp.app", L"/api/servers", kMaxServerListBytes, 20000, body, error_out)) {
        return false;
    }
    return ParseFasterMpServersJson(
        std::string_view(reinterpret_cast<const char*>(body.data()), body.size()),
        out_servers,
        error_out);
#else
    out_servers.clear();
    error_out = "FasterMP is available on Windows only.";
    return false;
#endif
}

bool InstallOrEnableFasterMp(
    const std::vector<std::filesystem::path>& mods_dirs,
    const std::filesystem::path& default_mods_dir,
    std::string& error_out) {
#if defined(_WIN32)
    auto host = FindModFile(mods_dirs, kFasterMpHostDll);
    auto client = FindModFile(mods_dirs, kFasterMpClientDll);
    if (!host.has_value() || !client.has_value()) {
        std::vector<std::uint8_t> manifest_bytes;
        std::vector<std::uint8_t> sig_bytes;
        if (!WinHttpHttpsGet(L"fastermp.app", L"/downloads/update.json", kMaxManifestBytes, 20000, manifest_bytes, error_out)) {
            return false;
        }
        if (!WinHttpHttpsGet(L"fastermp.app", L"/downloads/update.sig", kMaxManifestBytes, 20000, sig_bytes, error_out)) {
            return false;
        }
        FasterMpManifest manifest;
        if (!VerifyFasterMpManifest(
                kReleaseKey,
                std::string_view(reinterpret_cast<const char*>(manifest_bytes.data()), manifest_bytes.size()),
                std::string_view(reinterpret_cast<const char*>(sig_bytes.data()), sig_bytes.size()),
                kFasterMpMinBuild,
                manifest,
                error_out)) {
            return false;
        }

        std::vector<std::uint8_t> host_bytes;
        std::vector<std::uint8_t> client_bytes;
        if (!WinHttpHttpsGet(L"fastermp.app", L"/downloads/sixm_host.dll", kMaxDllBytes, 300000, host_bytes, error_out)) {
            return false;
        }
        if (host_bytes.size() < 2 || host_bytes[0] != 'M' || host_bytes[1] != 'Z' ||
            !EqualsIgnoreCase(ComputeSha256Hex(host_bytes), manifest.host_sha256)) {
            error_out = "The FasterMP download is not the expected file. Nothing was changed.";
            return false;
        }
        if (!WinHttpHttpsGet(L"fastermp.app", L"/downloads/sixm.dll", kMaxDllBytes, 300000, client_bytes, error_out)) {
            return false;
        }
        if (client_bytes.size() < 2 || client_bytes[0] != 'M' || client_bytes[1] != 'Z' ||
            !EqualsIgnoreCase(ComputeSha256Hex(client_bytes), manifest.sha256)) {
            error_out = "The FasterMP download is not the expected file. Nothing was changed.";
            return false;
        }

        const std::filesystem::path target_dir = host.has_value() ? host->folder
                                               : (client.has_value() ? client->folder : default_mods_dir);
        if (!WriteFileAtomic(target_dir / kFasterMpHostDll, host_bytes.data(), host_bytes.size(), error_out)) {
            return false;
        }
        if (!WriteFileAtomic(target_dir / kFasterMpClientDll, client_bytes.data(), client_bytes.size(), error_out)) {
            return false;
        }
        host = FindModFile(mods_dirs, kFasterMpHostDll);
        client = FindModFile(mods_dirs, kFasterMpClientDll);
    }

    auto enable_if_parked = [&](const std::optional<ModLookup>& found, const char* leaf) -> bool {
        if (!found.has_value() || found->enabled) return true;
        std::error_code ec;
        const std::filesystem::path dst = found->folder / leaf;
        std::filesystem::rename(found->path, dst, ec);
        if (ec) {
            error_out = "Could not enable " + std::string(leaf) + ": " + ec.message();
            return false;
        }
        return true;
    };
    if (!enable_if_parked(host, kFasterMpHostDll)) return false;
    if (!enable_if_parked(client, kFasterMpClientDll)) return false;
    return true;
#else
    (void)mods_dirs;
    (void)default_mods_dir;
    error_out = "FasterMP is available on Windows only.";
    return false;
#endif
}

}  // namespace lilith
