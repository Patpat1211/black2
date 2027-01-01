#pragma once

#include "CoopProtocol.h"

#include <cstdint>
#include <string>
#include <vector>

namespace legend {

struct PeerEndpoint {
    std::string ip;
    uint16_t port = RomConstants::kDefaultCoopUdpPort;
};

struct DiscoveredRoom {
    PeerEndpoint endpoint;
    PlatformKind platform = PlatformKind::Unknown;
    std::string trainerName;
    std::string roomCode;
    std::string romGameCode;
    uint8_t badgeCount = 0;
    uint8_t hostLevelCap = 13;
    bool levelSyncEnabled = true;
    CoopDifficultyTier difficultyTier = CoopDifficultyTier::BalancedCoop2P;
    bool hostInBattle = false;
    uint8_t hostTrainerGender = 0;
    uint16_t hostAvatarGraphicId = RomConstants::kDefaultMaleOverworldGraphicId;
    uint8_t playerCount = 1;
    uint8_t maxPlayers = 2;
    uint32_t rttMs = 0;
};

class CoopTransportSocket {
public:
    CoopTransportSocket();
    ~CoopTransportSocket();

    CoopTransportSocket(const CoopTransportSocket&) = delete;
    CoopTransportSocket& operator=(const CoopTransportSocket&) = delete;

    bool Open(uint16_t bindPort, bool enableBroadcast = true);
    void Close();
    bool IsOpen() const { return socketFd_ != kInvalidSocket; }
    uint16_t BoundPort() const { return boundPort_; }

    bool SendTo(const PeerEndpoint& dest, const uint8_t* data, size_t len);
    bool Broadcast(uint16_t port, const uint8_t* data, size_t len);
    int RecvFrom(uint8_t* buffer, size_t maxLen, PeerEndpoint& outSender);

    // Returns active non-loopback IPv4 addresses across Wi-Fi & Personal Hotspot interfaces (en*, bridge*, ap*, wlan*)
    static std::vector<std::string> GetLocalIPv4Addresses();
    // Returns all directed subnet broadcast addresses (e.g. 192.168.1.255, 172.20.10.15) plus 255.255.255.255
    static std::vector<std::string> GetBroadcastAddresses();

private:
#ifdef _WIN32
    using NativeSocket = uintptr_t;
    static constexpr NativeSocket kInvalidSocket = static_cast<NativeSocket>(~uintptr_t(0));
#else
    using NativeSocket = int;
    static constexpr NativeSocket kInvalidSocket = -1;
#endif
    NativeSocket socketFd_ = kInvalidSocket;
    uint16_t boundPort_ = 0;
};

} // namespace legend
