#include "CoopProtocol.h"

#include <cstring>

namespace legend {

uint32_t ComputeCrc32(const uint8_t* data, size_t len) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) {
        crc ^= static_cast<uint32_t>(data[i]);
        for (int b = 0; b < 8; ++b) {
            const uint32_t mask = static_cast<uint32_t>(-static_cast<int32_t>(crc & 1u));
            crc = (crc >> 1) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

uint64_t StepGen5Lcg(uint64_t& seed) {
    seed = seed * RomConstants::kGen5LcgMult + RomConstants::kGen5LcgAdd;
    return seed;
}

std::vector<uint8_t> EncodePacket(
    CoopPacketType type,
    uint32_t sessionId,
    uint32_t seq,
    uint32_t ack,
    uint16_t flags,
    const void* payload,
    size_t payloadLen
) {
    std::vector<uint8_t> out(sizeof(PacketHeader) + payloadLen, 0);
    PacketHeader hdr{};
    hdr.magic = RomConstants::kCoopMagic;
    hdr.version = 1;
    hdr.type = static_cast<uint8_t>(type);
    hdr.flags = flags;
    hdr.sessionId = sessionId;
    hdr.seq = seq;
    hdr.ack = ack;
    hdr.payloadLen = static_cast<uint16_t>(payloadLen);
    hdr.reserved = 0;
    hdr.crc32 = 0;

    std::memcpy(out.data(), &hdr, sizeof(PacketHeader));
    if (payload && payloadLen > 0) {
        std::memcpy(out.data() + sizeof(PacketHeader), payload, payloadLen);
    }

    const uint32_t crc = ComputeCrc32(out.data(), out.size());
    std::memcpy(out.data() + offsetof(PacketHeader, crc32), &crc, sizeof(uint32_t));
    return out;
}

bool DecodePacket(
    const uint8_t* rawBytes,
    size_t rawLen,
    PacketHeader& outHeader,
    std::vector<uint8_t>& outPayload
) {
    if (!rawBytes || rawLen < sizeof(PacketHeader)) {
        return false;
    }

    std::memcpy(&outHeader, rawBytes, sizeof(PacketHeader));
    if (outHeader.magic != RomConstants::kCoopMagic || outHeader.version != 1) {
        return false;
    }
    if (sizeof(PacketHeader) + outHeader.payloadLen != rawLen) {
        return false;
    }

    std::vector<uint8_t> checkBuf(rawBytes, rawBytes + rawLen);
    const uint32_t zero = 0;
    std::memcpy(checkBuf.data() + offsetof(PacketHeader, crc32), &zero, sizeof(uint32_t));
    const uint32_t computed = ComputeCrc32(checkBuf.data(), checkBuf.size());
    if (computed != outHeader.crc32) {
        return false;
    }

    outPayload.assign(rawBytes + sizeof(PacketHeader), rawBytes + rawLen);
    return true;
}

} // namespace legend
