#include "CoopTransportSocket.h"

#include <cstring>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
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

bool CoopTransportSocket::Broadcast(uint16_t port, const uint8_t* data, size_t len) {
    PeerEndpoint bcast{"255.255.255.255", port};
    return SendTo(bcast, data, len);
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
