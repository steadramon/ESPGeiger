#ifndef Sha256_h
#define Sha256_h

#include "Print.h"

#define HASH_LENGTH 32
#define BLOCK_LENGTH 64

#define WRITE_RET_TYPE size_t

union _buffer {
  uint8_t b[BLOCK_LENGTH];
  uint32_t w[BLOCK_LENGTH/4];
};
union _state {
  uint8_t b[HASH_LENGTH];
  uint32_t w[HASH_LENGTH/4];
};

class Sha256Class : public Print
{
  public:
    void init(void);
    void initHmac(const uint8_t* secret, int secretLength);
    uint8_t* result(void);
    void wipe();   // the last block's words, they run back to the input
    uint8_t* resultHmac(void);
    virtual WRITE_RET_TYPE write(uint8_t);
    using Print::write;
    // One compress of a 64 byte block (big endian bytes), st = the 8 hash words
    static void block(uint32_t* st, const uint8_t* p);
    static void iv(uint32_t* st);   // the start state, as words
  private:
    void pad();
    void addUncounted(uint8_t data);
    void hashBlock();
    static uint32_t ror32(uint32_t number, uint8_t bits);
    static void compress(uint32_t* st, uint32_t* w);
    _buffer buffer;
    uint8_t bufferOffset;
    _state state;
    uint32_t byteCount;
    uint8_t keyBuffer[BLOCK_LENGTH];
    uint8_t innerHash[HASH_LENGTH];
};

#endif