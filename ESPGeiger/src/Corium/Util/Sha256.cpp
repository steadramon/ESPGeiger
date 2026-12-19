#include <string.h>
#include <pgmspace.h>
#include "Sha256.h"

static const uint32_t sha256K[] PROGMEM = {
  0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
  0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
  0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
  0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
  0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
  0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
  0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
  0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2
};

#define BUFFER_SIZE 64

static const uint8_t sha256InitState[] PROGMEM = {
  0x67,0xe6,0x09,0x6a, // H0
  0x85,0xae,0x67,0xbb, // H1
  0x72,0xf3,0x6e,0x3c, // H2
  0x3a,0xf5,0x4f,0xa5, // H3
  0x7f,0x52,0x0e,0x51, // H4
  0x8c,0x68,0x05,0x9b, // H5
  0xab,0xd9,0x83,0x1f, // H6
  0x19,0xcd,0xe0,0x5b  // H7
};

void Sha256Class::init(void) {
  memcpy_P(state.b,sha256InitState,32);
  byteCount = 0;
  bufferOffset = 0;
}

void Sha256Class::iv(uint32_t* st) {
  memcpy_P(st,sha256InitState,32);   // little endian, as init
}

static inline uint32_t ror32(uint32_t number, uint8_t bits) {
  return ((number << (32-bits)) | (number >> bits));
}

// a..h swap by name, not by copying, the halves swap back every 4 rounds
#define SHA_RND(a, b, c, d, e, f, g, h, j) do { \
    uint32_t t = h + (ror32(e, 6) ^ ror32(e, 11) ^ ror32(e, 25)) + (g ^ (e & (f ^ g))) + k[j] + x[j]; \
    d += t; \
    h = t + (ror32(a, 2) ^ ror32(a, 13) ^ ror32(a, 22)) + ((a & b) | (c & (a | b))); \
  } while (0)

void Sha256Class::compress(uint32_t* st, uint32_t* w) {
  uint32_t W[64];   // the whole schedule first, the rounds read it at fixed offsets
  memcpy(W, w, 64);
  for (uint8_t i = 16; i < 64; i++) {
    uint32_t p = W[i - 2], q = W[i - 15];
    W[i] = (ror32(p, 17) ^ ror32(p, 19) ^ (p >> 10)) + W[i - 7] + (ror32(q, 7) ^ ror32(q, 18) ^ (q >> 3)) + W[i - 16];
  }
  uint32_t a = st[0], b = st[1], c = st[2], d = st[3], e = st[4], f = st[5], g = st[6], h = st[7];
  for (uint8_t i = 0; i < 64; i += 4) {
    const uint32_t* k = sha256K + i;   // aligned, a plain load reads flash
    const uint32_t* x = W + i;
    SHA_RND(a, b, c, d, e, f, g, h, 0);
    SHA_RND(h, a, b, c, d, e, f, g, 1);
    SHA_RND(g, h, a, b, c, d, e, f, 2);
    SHA_RND(f, g, h, a, b, c, d, e, 3);
    uint32_t t;
    t = a; a = e; e = t;
    t = b; b = f; f = t;
    t = c; c = g; g = t;
    t = d; d = h; h = t;
  }
  st[0] += a;
  st[1] += b;
  st[2] += c;
  st[3] += d;
  st[4] += e;
  st[5] += f;
  st[6] += g;
  st[7] += h;
  memset(W, 0, sizeof(W));   // the input can be worked back from it
  __asm__ __volatile__("" : : "r"(W) : "memory");   // else dropped as a dead store
}

void Sha256Class::hashBlock() {
  compress(state.w, buffer.w);
}

void Sha256Class::block(uint32_t* st, const uint8_t* p) {
  uint32_t w[16];
  for (uint8_t i=0; i<16; i++) {
    w[i] = ((uint32_t)p[4*i] << 24) | ((uint32_t)p[4*i+1] << 16) | ((uint32_t)p[4*i+2] << 8) | p[4*i+3];
  }
  compress(st, w);
}

void Sha256Class::addUncounted(uint8_t data) {
  buffer.b[bufferOffset ^ 3] = data;
  bufferOffset++;
  if (bufferOffset == BUFFER_SIZE) {
    hashBlock();
    bufferOffset = 0;
  }
}

WRITE_RET_TYPE Sha256Class::write(uint8_t data) {
  ++byteCount;
  addUncounted(data);
  return 1;
}

// Whole blocks straight from the input, the rest through the buffer
WRITE_RET_TYPE Sha256Class::write(const uint8_t* p, size_t n) {
  byteCount += n;
  size_t left = n;
  while (left && bufferOffset) { addUncounted(*p++); left--; }
  for (; left >= BLOCK_LENGTH; left -= BLOCK_LENGTH, p += BLOCK_LENGTH) block(state.w, p);
  while (left--) buffer.b[bufferOffset++ ^ 3] = *p++;   // under a block, can't fill it
  return n;
}

void Sha256Class::pad() {
  // fips180-2 5.1.1: 0x80, zeros to 56, the bit length in the last 8
  addUncounted(0x80);
  while (bufferOffset & 3) buffer.b[bufferOffset++ ^ 3] = 0;
  if (bufferOffset > 56) {
    memset(buffer.b + bufferOffset, 0, BLOCK_LENGTH - bufferOffset);
    hashBlock();
    bufferOffset = 0;
  }
  memset(buffer.b + bufferOffset, 0, 56 - bufferOffset);
  buffer.w[14] = byteCount >> 29;   // the words are held as numbers, no swap
  buffer.w[15] = byteCount << 3;
  hashBlock();
  bufferOffset = 0;
}


uint8_t* Sha256Class::result(void) {
  // Pad to complete the last block
  pad();

  // Swap byte order back
  for (int i=0; i<8; i++) {
    uint32_t a,b;
    a=state.w[i];
    b=a<<24;
    b|=(a<<8) & 0x00ff0000;
    b|=(a>>8) & 0x0000ff00;
    b|=a>>24;
    state.w[i]=b;
  }

  // Return pointer to hash (32 bytes)
  return state.b;
}

void Sha256Class::wipe() {
  memset(buffer.b, 0, sizeof(buffer));
}

#define HMAC_IPAD 0x36
#define HMAC_OPAD 0x5c

// keyBuffer and innerHash are members, no file-scope copies

void Sha256Class::initHmac(const uint8_t* key, int keyLength) {
  uint8_t i;
  memset(keyBuffer,0,BLOCK_LENGTH);
  if (keyLength > BLOCK_LENGTH) {
    // Hash long keys
    init();
    for (;keyLength--;) write(*key++);
    memcpy(keyBuffer,result(),HASH_LENGTH);
  } else {
    // Block length keys are used as is
    memcpy(keyBuffer,key,keyLength);
  }
  // Start inner hash
  init();
  for (i=0; i<BLOCK_LENGTH; i++) {
    write(keyBuffer[i] ^ HMAC_IPAD);
  }
}

uint8_t* Sha256Class::resultHmac(void) {
  uint8_t i;
  // Complete inner hash
  memcpy(innerHash,result(),HASH_LENGTH);
  // Calculate outer hash
  init();
  for (i=0; i<BLOCK_LENGTH; i++) write(keyBuffer[i] ^ HMAC_OPAD);
  for (i=0; i<HASH_LENGTH; i++) write(innerHash[i]);
  return result();
}