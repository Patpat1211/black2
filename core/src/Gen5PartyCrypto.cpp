#include "Gen5PartyCrypto.h"

#include <algorithm>
#include <array>
#include <cstring>

namespace legend {

namespace {

// Gen 5 24-entry Block Shuffle order: SHUFFLE_ORDERS[sv][plainBlockIdx] = shuffledSlotIdx
constexpr uint8_t kShuffleOrders[24][4] = {
    {0,1,2,3}, {0,1,3,2}, {0,2,1,3}, {0,3,1,2}, {0,2,3,1}, {0,3,2,1},
    {1,0,2,3}, {1,0,3,2}, {2,0,1,3}, {3,0,1,2}, {2,0,3,1}, {3,0,2,1},
    {1,2,0,3}, {1,3,0,2}, {2,1,0,3}, {3,1,0,2}, {2,3,0,1}, {3,2,0,1},
    {1,2,3,0}, {1,3,2,0}, {2,1,3,0}, {3,1,2,0}, {2,3,1,0}, {3,2,1,0},
};

void Gen5CryptInPlace(uint8_t* data, size_t len, uint32_t seed) {
    uint32_t s = seed;
    for (size_t i = 0; i + 1 < len; i += 2) {
        s = s * 0x41C64E6Du + 0x6073u;
        const uint16_t key = static_cast<uint16_t>((s >> 16) & 0xFFFFu);
        uint16_t w = 0;
        std::memcpy(&w, data + i, 2);
        w ^= key;
        std::memcpy(data + i, &w, 2);
    }
}

uint16_t ReadU16(const uint8_t* p, size_t off) {
    uint16_t v = 0;
    std::memcpy(&v, p + off, 2);
    return v;
}

uint32_t ReadU32(const uint8_t* p, size_t off) {
    uint32_t v = 0;
    std::memcpy(&v, p + off, 4);
    return v;
}

} // namespace

void DecodeGen5String(const uint8_t* src, size_t maxUnits, char* dst, size_t dstSize) {
    if (!dst || dstSize == 0) return;
    size_t out = 0;
    for (size_t i = 0; i < maxUnits && out + 1 < dstSize; ++i) {
        const uint16_t ch = ReadU16(src, i * 2);
        if (ch == 0xFFFFu || ch == 0x0000u) {
            break;
        }
        if (ch >= 0x20u && ch <= 0x7Eu) {
            dst[out++] = static_cast<char>(ch);
        } else if (ch == 0x00E9u) {
            // 'é' in Pokémon
            if (out + 2 < dstSize) {
                dst[out++] = static_cast<char>(0xC3);
                dst[out++] = static_cast<char>(0xA9);
            }
        } else if (ch == 0x246Du) {
            dst[out++] = 'M';
        } else if (ch == 0x246Eu) {
            dst[out++] = 'F';
        } else {
            dst[out++] = '?';
        }
    }
    dst[out] = '\0';
}

bool DecryptGen5PartyPokemon(const uint8_t raw220[220], DecryptedGen5Mon& outMon) {
    outMon = DecryptedGen5Mon{};
    if (!raw220) return false;

    const uint32_t pid = ReadU32(raw220, 0x00);
    const uint16_t sanity = ReadU16(raw220, 0x04);
    const uint16_t storedChecksum = ReadU16(raw220, 0x06);
    if ((pid == 0 && storedChecksum == 0) || (sanity & 0x0003u) != 0) {
        return false;
    }

    uint8_t body[128];
    std::memcpy(body, raw220 + 0x08, 128);
    Gen5CryptInPlace(body, 128, storedChecksum);

    uint16_t calcChecksum = 0;
    for (size_t i = 0; i < 128; i += 2) {
        calcChecksum = static_cast<uint16_t>(calcChecksum + ReadU16(body, i));
    }
    if (calcChecksum != storedChecksum) {
        return false;
    }

    const uint32_t sv = ((pid >> 13) & 0x1Fu) % 24u;
    const uint8_t* blkA = body + static_cast<size_t>(kShuffleOrders[sv][0]) * 32u;
    const uint8_t* blkB = body + static_cast<size_t>(kShuffleOrders[sv][1]) * 32u;
    const uint8_t* blkC = body + static_cast<size_t>(kShuffleOrders[sv][2]) * 32u;
    const uint8_t* blkD = body + static_cast<size_t>(kShuffleOrders[sv][3]) * 32u;

    const uint16_t species = ReadU16(blkA, 0x00);
    if (species == 0 || species > 1024) {
        return false;
    }

    uint8_t battle[84];
    std::memcpy(battle, raw220 + 0x88, 84);
    Gen5CryptInPlace(battle, 84, pid);

    outMon.valid = true;
    outMon.pid = pid;
    outMon.species = species;
    outMon.heldItem = ReadU16(blkA, 0x02);
    outMon.tid = ReadU16(blkA, 0x04);
    outMon.sid = ReadU16(blkA, 0x06);
    outMon.exp = ReadU32(blkA, 0x08);
    outMon.friendship = blkA[0x0C];
    outMon.ability = blkA[0x0D];

    for (int i = 0; i < 4; ++i) {
        outMon.moves[i] = ReadU16(blkB, static_cast<size_t>(i * 2));
        outMon.pp[i] = blkB[0x08 + i];
    }
    const uint32_t ivWord = ReadU32(blkB, 0x10);
    outMon.isEgg = ((ivWord >> 30) & 1u) != 0;

    const uint8_t gflags = blkB[0x18];
    if ((gflags & 0x04u) != 0) {
        outMon.gender = 2; // genderless
    } else if ((gflags & 0x02u) != 0) {
        outMon.gender = 1; // female
    } else {
        outMon.gender = 0; // male
    }
    outMon.form = static_cast<uint8_t>((gflags >> 3) & 0x1Fu);
    outMon.nature = blkB[0x19];

    DecodeGen5String(blkC, 11, outMon.nickname, sizeof(outMon.nickname));
    DecodeGen5String(blkD, 8, outMon.otName, sizeof(outMon.otName));

    outMon.level = battle[0x04];
    outMon.currentHp = ReadU16(battle, 0x06);
    outMon.maxHp = ReadU16(battle, 0x08);
    outMon.atk = ReadU16(battle, 0x0A);
    outMon.def = ReadU16(battle, 0x0C);
    outMon.spe = ReadU16(battle, 0x0E);
    outMon.spa = ReadU16(battle, 0x10);
    outMon.spd = ReadU16(battle, 0x12);
    return true;
}

void RegisterSpeciesInZukan(uint8_t* zukanBlock, size_t zukanSize, uint16_t species, uint8_t gender) {
    if (!zukanBlock || zukanSize < 0x260 || species == 0 || species > 649) {
        return;
    }
    const uint32_t bitIdx = static_cast<uint32_t>(species - 1);
    const size_t byteIdx = bitIdx >> 3;
    const uint8_t mask = static_cast<uint8_t>(1u << (bitIdx & 7u));
    if (0x200 + byteIdx >= zukanSize) {
        return;
    }
    zukanBlock[0x08 + byteIdx] |= mask; // Owned
    if (gender == 1) {
        zukanBlock[0xB0 + byteIdx] |= mask;  // Seen Female
        zukanBlock[0x200 + byteIdx] |= mask; // Display Female
    } else {
        zukanBlock[0x5C + byteIdx] |= mask;  // Seen Male
        zukanBlock[0x1AC + byteIdx] |= mask; // Display Male
    }
}

} // namespace legend
