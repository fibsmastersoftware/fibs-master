#include "core/dice.h"

#include <windows.h>
#include <bcrypt.h>

namespace bg {

void SystemByteSource::fill(uint8_t* out, size_t n) {
    NTSTATUS s = BCryptGenRandom(nullptr, out, static_cast<ULONG>(n),
                                 BCRYPT_USE_SYSTEM_PREFERRED_RNG);
    if (!BCRYPT_SUCCESS(s))
        throw DiceFailure("Windows system RNG (BCryptGenRandom) failed; refusing to roll.");
}

Dice::Dice() : src_(std::make_unique<SystemByteSource>()) {}

Dice::Dice(std::unique_ptr<ByteSource> src) : src_(std::move(src)) {
    if (!src_) throw DiceFailure("Dice created without a random source.");
}

int Dice::rollDie() {
    // A working RNG rejects a byte with probability 4/256, so 1000 rejections
    // in a row means the source is broken: fail closed rather than loop forever.
    for (int attempt = 0; attempt < 1000; ++attempt) {
        uint8_t b = 0;
        src_->fill(&b, 1);
        if (int face = byteToFace(b)) return face;
    }
    throw DiceFailure("Random source produced only rejected bytes; refusing to roll.");
}

Roll Dice::roll() {
    Roll r;
    r.d1 = rollDie();
    r.d2 = rollDie();
    return r;
}

}  // namespace bg
