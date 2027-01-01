#pragma once

#include <cstdint>
#include <string>

namespace legend {

struct DecryptedGen5Mon {
    bool valid = false;
    bool isEgg = false;
    uint32_t pid = 0;
    uint16_t species = 0;
    uint16_t heldItem = 0;
    uint16_t tid = 0;
    uint16_t sid = 0;
    uint32_t exp = 0;
    uint8_t friendship = 0;
    uint8_t ability = 0;
    uint8_t nature = 0;
    uint8_t gender = 0; // 0=Male, 1=Female, 2=Genderless
    uint8_t form = 0;
    uint8_t level = 1;
    uint16_t moves[4] = {};
    uint8_t pp[4] = {};
    uint16_t currentHp = 0;
    uint16_t maxHp = 0;
    uint16_t atk = 0;
    uint16_t def = 0;
    uint16_t spe = 0;
    uint16_t spa = 0;
    uint16_t spd = 0;
    char nickname[24] = {};
    char otName[20] = {};
};

// Decrypts a 220-byte Gen 5 (Black 2 / White 2) PartyPokemon from live MainRAM or SaveData.
bool DecryptGen5PartyPokemon(const uint8_t raw220[220], DecryptedGen5Mon& outMon);

// Updates Gen 5 Zukan (Block 54) Owned + Seen + Display bitfields for a newly traded species.
void RegisterSpeciesInZukan(uint8_t* zukanBlock, size_t zukanSize, uint16_t species, uint8_t gender);

// Decodes Gen 5 0xFFFF-terminated UTF-16LE string into ASCII/UTF-8 buffer.
void DecodeGen5String(const uint8_t* src, size_t maxUnits, char* dst, size_t dstSize);

} // namespace legend
