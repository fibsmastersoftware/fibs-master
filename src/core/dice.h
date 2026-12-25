#pragma once
// FAIR DICE — the project's top-priority module.
//
// Design rules:
//  * Randomness comes only from the Windows CNG system CSPRNG (BCryptGenRandom).
//    We never seed anything; there is no rand(), mt19937, or time seed anywhere.
//  * Bytes are mapped to faces by rejection sampling: bytes 0..251 -> face 1+(b%6),
//    bytes 252..255 are discarded. 252 = 6*42, so every face is exactly equally likely.
//  * Nothing is pre-generated or buffered: each die is drawn at the moment it is rolled.
//  * This module knows nothing about the game: no board, no player, no turn.
//  * Fail closed: if the RNG fails, DiceFailure is thrown and no roll happens.
#include <cstddef>
#include <cstdint>
#include <memory>
#include <stdexcept>

namespace bg {

struct DiceFailure : std::runtime_error {
    using std::runtime_error::runtime_error;
};

// Source of random bytes. Production uses SystemByteSource; tests inject fakes.
class ByteSource {
public:
    virtual ~ByteSource() = default;
    // Fill out[0..n). Must throw DiceFailure on any failure.
    virtual void fill(uint8_t* out, size_t n) = 0;
};

class SystemByteSource final : public ByteSource {
public:
    void fill(uint8_t* out, size_t n) override;
};

// Maps one random byte to a die face 1..6, or 0 meaning "reject, draw again".
constexpr int byteToFace(uint8_t b) { return b < 252 ? 1 + b % 6 : 0; }

struct Roll {
    int d1 = 0, d2 = 0;
    bool isDouble() const { return d1 == d2; }
    bool valid() const { return d1 >= 1 && d1 <= 6 && d2 >= 1 && d2 <= 6; }
};

class Dice {
public:
    Dice();  // Windows system RNG
    explicit Dice(std::unique_ptr<ByteSource> src);
    int rollDie();
    Roll roll();

private:
    std::unique_ptr<ByteSource> src_;
};

}  // namespace bg
