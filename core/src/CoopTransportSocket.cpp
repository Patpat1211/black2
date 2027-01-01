#include "CoopTransportSocket.h"

#include <algorithm>
#include <cstring>
#include <unordered_set>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace legend {

namespace {
#ifdef _WIN32
void EnsureWinsockInit() {
    static bool initialized = false;
    if (!initialized) {
        WSADATA wsa{};
        WSAStartup(MAKEWORD(2, 2), &wsa);
        initialized = true;
    }
}
#endif

bool IsPreferredLanInterface(const char* name) {
    if (!name) return false;
    return std::strncmp(name, "en", 2) == 0 ||
           std::strncmp(name, "bridge", 6) == 0 ||
           std::strncmp(name, "ap", 2) == 0 ||
           std::strncmp(name, "wlan", 4) == 0 ||
           std::strncmp(name, "eth", 3) == 0 ||
           std::strncmp(name, "swlan", 5) == 0;
}
} // namespace

CoopTransportSocket::CoopTransportSocket() = default;

CoopTransportSocket::~CoopTransportSocket() {
    Close();
}

bool CoopTransportSocket::Open(uint16_t bindPort, bool enableBroadcast) {
    Close();
#ifdef _WIN32
    EnsureWinsockInit();
    SOCKET fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (fd == INVALID_SOCKET) {
        return false;
    }
#else
    int fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (fd < 0) {
        return false;
    }
#endif

    int reuse = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));
#ifdef SO_REUSEPORT
    setsockopt(fd, SOL_SOCKET, SO_REUSEPORT, reinterpret_cast<const char*>(&reuse), sizeof(reuse));
#endif
    if (enableBroadcast) {
        int bcast = 1;
        setsockopt(fd, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char*>(&bcast), sizeof(bcast));
    }

#ifdef _WIN32
    u_long nonBlocking = 1;
    ioctlsocket(fd, FIONBIO, &nonBlocking);
#else
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags >= 0) {
        fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    }
#endif

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(bindPort);

    if (bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
#ifdef _WIN32
        closesocket(fd);
#else
        close(fd);
#endif
        return false;
    }

    sockaddr_in actual{};
#ifdef _WIN32
    int actualLen = sizeof(actual);
#else
    socklen_t actualLen = sizeof(actual);
#endif
    if (getsockname(fd, reinterpret_cast<sockaddr*>(&actual), &actualLen) == 0) {
        boundPort_ = ntohs(actual.sin_port);
    } else {
        boundPort_ = bindPort;
    }

    socketFd_ = static_cast<NativeSocket>(fd);
    return true;
}

void CoopTransportSocket::Close() {
    if (socketFd_ == kInvalidSocket) {
        return;
    }
#ifdef _WIN32
    closesocket(static_cast<SOCKET>(socketFd_));
#else
    close(static_cast<int>(socketFd_));
#endif
    socketFd_ = kInvalidSocket;
    boundPort_ = 0;
}

bool CoopTransportSocket::SendTo(const PeerEndpoint& dest, const uint8_t* data, size_t len) {
    if (socketFd_ == kInvalidSocket || !data || len == 0 || dest.ip.empty()) {
        return false;
    }
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(dest.port);
    if (inet_pton(AF_INET, dest.ip.c_str(), &addr.sin_addr) != 1) {
        return false;
    }
#ifdef _WIN32
    int sent = sendto(
        static_cast<SOCKET>(socketFd_),
        reinterpret_cast<const char*>(data),
        static_cast<int>(len),
        0,
        reinterpret_cast<const sockaddr*>(&addr),
        sizeof(addr)
    );
    return sent == static_cast<int>(len);
#else
    ssize_t sent = sendto(
        static_cast<int>(socketFd_),
        data,
        len,
        0,
        reinterpret_cast<const sockaddr*>(&addr),
        sizeof(addr)
    );
    return sent == static_cast<ssize_t>(len);
#endif
}

std::vector<std::string> CoopTransportSocket::GetLocalIPv4Addresses() {
    std::vector<std::string> result;
    std::unordered_set<std::string> seen;
#ifdef _WIN32
    EnsureWinsockInit();
    SOCKET tmp = socket(AF_INET, SOCK_DGRAM, 0);
    if (tmp != INVALID_SOCKET) {
        INTERFACE_INFO ifList[32];
        DWORD bytesReturned = 0;
        if (WSAIoctl(tmp, SIO_GET_INTERFACE_LIST, nullptr, 0, ifList, sizeof(ifList), &bytesReturned, nullptr, nullptr) == 0) {
            const size_t count = bytesReturned / sizeof(INTERFACE_INFO);
            for (size_t i = 0; i < count; ++i) {
                if ((ifList[i].iiFlags & IFF_UP) == 0 || (ifList[i].iiFlags & IFF_LOOPBACK) != 0) continue;
                const auto* sin = reinterpret_cast<const sockaddr_in*>(&ifList[i].iiAddress);
                if (sin->sin_family != AF_INET) continue;
                char buf[INET_ADDRSTRLEN] = {};
                if (inet_ntop(AF_INET, &sin->sin_addr, buf, sizeof(buf))) {
                    std::string ip(buf);
                    if (seen.insert(ip).second) result.push_back(ip);
                }
            }
        }
        closesocket(tmp);
    }
#else
    struct ifaddrs* interfaces = nullptr;
    if (getifaddrs(&interfaces) == 0 && interfaces != nullptr) {
        for (struct ifaddrs* ifa = interfaces; ifa != nullptr; ifa = ifa->ifa_next) {
            if (!ifa->ifa_addr || ifa->ifa_addr->sa_family != AF_INET) continue;
            if ((ifa->ifa_flags & IFF_UP) == 0 || (ifa->ifa_flags & IFF_LOOPBACK) != 0) continue;
            if (!IsPreferredLanInterface(ifa->ifa_name)) continue;
            const auto* sin = reinterpret_cast<const sockaddr_in*>(ifa->ifa_addr);
            char buf[INET_ADDRSTRLEN] = {};
            if (inet_ntop(AF_INET, &sin->sin_addr, buf, sizeof(buf))) {
                std::string ip(buf);
                if (seen.insert(ip).second) result.push_back(ip);
            }
        }
        freeifaddrs(interfaces);
    }
#endif
    return result;
}

std::vector<std::string> CoopTransportSocket::GetBroadcastAddresses() {
    std::vector<std::string> targets;
    std::unordered_set<std::string> seen;
    auto addTarget = [&](const std::string& ip) {
        if (!ip.empty() && seen.insert(ip).second) {
            targets.push_back(ip);
        }
    };

#ifdef _WIN32
    EnsureWinsockInit();
    SOCKET tmp = socket(AF_INET, SOCK_DGRAM, 0);
    if (tmp != INVALID_SOCKET) {
        INTERFACE_INFO ifList[32];
        DWORD bytesReturned = 0;
        if (WSAIoctl(tmp, SIO_GET_INTERFACE_LIST, nullptr, 0, ifList, sizeof(ifList), &bytesReturned, nullptr, nullptr) == 0) {
            const size_t count = bytesReturned / sizeof(INTERFACE_INFO);
            for (size_t i = 0; i < count; ++i) {
                if ((ifList[i].iiFlags & IFF_UP) == 0 || (ifList[i].iiFlags & IFF_LOOPBACK) != 0) continue;
                const auto* addrSin = reinterpret_cast<const sockaddr_in*>(&ifList[i].iiAddress);
                const auto* maskSin = reinterpret_cast<const sockaddr_in*>(&ifList[i].iiNetmask);
                if (addrSin->sin_family != AF_INET) continue;
                in_addr bcast{};
                bcast.s_addr = (addrSin->sin_addr.s_addr & maskSin->sin_addr.s_addr) | (~maskSin->sin_addr.s_addr);
                char buf[INET_ADDRSTRLEN] = {};
                if (inet_ntop(AF_INET, &bcast, buf, sizeof(buf))) {
                    addTarget(buf);
                }
            }
        }
        closesocket(tmp);
    }
#else
    struct ifaddrs* interfaces = nullptr;
    if (getifaddrs(&interfaces) == 0 && interfaces != nullptr) {
        for (struct ifaddrs* ifa = interfaces; ifa != nullptr; ifa = ifa->ifa_next) {
            if (!ifa->ifa_addr || ifa->ifa_addr->sa_family != AF_INET) continue;
            if ((ifa->ifa_flags & IFF_UP) == 0 || (ifa->ifa_flags & IFF_LOOPBACK) != 0) continue;

            // 1. OS-reported broadcast address (e.g. 172.20.10.15 on iPhone Personal Hotspot bridge100!)
            if ((ifa->ifa_flags & IFF_BROADCAST) != 0 && ifa->ifa_dstaddr && ifa->ifa_dstaddr->sa_family == AF_INET) {
                const auto* dstSin = reinterpret_cast<const sockaddr_in*>(ifa->ifa_dstaddr);
                if (dstSin->sin_addr.s_addr != 0) {
                    char buf[INET_ADDRSTRLEN] = {};
                    if (inet_ntop(AF_INET, &dstSin->sin_addr, buf, sizeof(buf))) {
                        addTarget(buf);
                    }
                }
            }

            // 2. Computed directed subnet broadcast: (ip & netmask) | ~netmask
            if (ifa->ifa_netmask && ifa->ifa_netmask->sa_family == AF_INET) {
                const auto* addrSin = reinterpret_cast<const sockaddr_in*>(ifa->ifa_addr);
                const auto* maskSin = reinterpret_cast<const sockaddr_in*>(ifa->ifa_netmask);
                if (maskSin->sin_addr.s_addr != 0) {
                    in_addr bcast{};
                    bcast.s_addr = (addrSin->sin_addr.s_addr & maskSin->sin_addr.s_addr) | (~maskSin->sin_addr.s_addr);
                    char buf[INET_ADDRSTRLEN] = {};
                    if (inet_ntop(AF_INET, &bcast, buf, sizeof(buf))) {
                        addTarget(buf);
                    }
                }
            }
        }
        freeifaddrs(interfaces);
    }
#endif

    // Always include limited broadcast & loopback fallback
    addTarget("255.255.255.255");
    addTarget("127.0.0.1");
    return targets;
}

bool CoopTransportSocket::Broadcast(uint16_t port, const uint8_t* data, size_t len) {
    bool anySent = false;
    for (const auto& ip : GetBroadcastAddresses()) {
        if (SendTo(PeerEndpoint{ip, port}, data, len)) {
            anySent = true;
        }
    }
    return anySent;
}

int CoopTransportSocket::RecvFrom(uint8_t* buffer, size_t maxLen, PeerEndpoint& outSender) {
    if (socketFd_ == kInvalidSocket || !buffer || maxLen == 0) {
        return -1;
    }
    sockaddr_in from{};
#ifdef _WIN32
    int fromLen = sizeof(from);
    int n = recvfrom(
        static_cast<SOCKET>(socketFd_),
        reinterpret_cast<char*>(buffer),
        static_cast<int>(maxLen),
        0,
        reinterpret_cast<sockaddr*>(&from),
        &fromLen
    );
#else
    socklen_t fromLen = sizeof(from);
    ssize_t n = recvfrom(
        static_cast<int>(socketFd_),
        buffer,
        maxLen,
        0,
        reinterpret_cast<sockaddr*>(&from),
        &fromLen
    );
#endif
    if (n <= 0) {
        return 0;
    }
    char ipBuf[INET_ADDRSTRLEN] = {};
    inet_ntop(AF_INET, &from.sin_addr, ipBuf, sizeof(ipBuf));
    outSender.ip = ipBuf;
    outSender.port = ntohs(from.sin_port);
    return static_cast<int>(n);
}

} // namespace legend
