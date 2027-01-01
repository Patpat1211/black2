import Foundation
import Network

struct BonjourDiscoveredHost: Identifiable, Hashable {
    var id: String { "\(ip):\(port)" }
    let serviceName: String
    let ip: String
    let port: UInt16
    let roomCode: String
    let trainerName: String
    let gender: UInt8
    let badgeCount: UInt8
    let levelCap: UInt8
    let platformName: String
}

/// Zero-config Apple Bonjour (`_legendb2coop._udp.`) publisher & browser so two iPhones
/// on Wi-Fi or iPhone Personal Hotspot discover each other automatically in <0.3s
/// without typing IP addresses or fighting iOS UDP broadcast drops.
final class BonjourCoopManager: NSObject, ObservableObject {
    static let serviceType = "_legendb2coop._udp."
    static let serviceDomain = "local."

    @Published var discoveredHosts: [BonjourDiscoveredHost] = []
    @Published var isPublishing: Bool = false
    @Published var isBrowsing: Bool = false

    private var publishedService: NetService?
    private var browser: NetServiceBrowser?
    private var resolvingServices: [NetService] = []

    func startAdvertising(
        roomCode: String,
        trainerName: String,
        gender: UInt8,
        udpPort: UInt16,
        badgeCount: UInt8,
        levelCap: UInt8,
        localIps: [String]
    ) {
        stopAdvertising()
        let cleanName = "LB2-\(roomCode)"
        let service = NetService(
            domain: Self.serviceDomain,
            type: Self.serviceType,
            name: cleanName,
            port: Int32(udpPort)
        )
        service.delegate = self

        var txt: [String: Data] = [
            "code": Data(roomCode.utf8),
            "name": Data(String(trainerName.prefix(18)).utf8),
            "g": Data("\(gender)".utf8),
            "b": Data("\(badgeCount)".utf8),
            "c": Data("\(levelCap)".utf8),
            "p": Data("\(udpPort)".utf8),
            "os": Data("iOS".utf8),
        ]
        if let firstIp = localIps.first {
            txt["ip"] = Data(firstIp.utf8)
        }
        service.setTXTRecord(NetService.data(fromTXTRecord: txt))
        service.publish()
        publishedService = service
        isPublishing = true
    }

    func stopAdvertising() {
        publishedService?.stop()
        publishedService?.delegate = nil
        publishedService = nil
        isPublishing = false
    }

    func startBrowsing() {
        stopBrowsing()
        let b = NetServiceBrowser()
        b.delegate = self
        b.searchForServices(ofType: Self.serviceType, inDomain: Self.serviceDomain)
        browser = b
        isBrowsing = true
    }

    func stopBrowsing() {
        browser?.stop()
        browser?.delegate = nil
        browser = nil
        for s in resolvingServices {
            s.stop()
            s.delegate = nil
        }
        resolvingServices.removeAll()
        isBrowsing = false
    }

    deinit {
        stopAdvertising()
        stopBrowsing()
    }

    private func extractIPv4(from addresses: [Data]?) -> String? {
        guard let addresses = addresses else { return nil }
        for addrData in addresses {
            let ip: String? = addrData.withUnsafeBytes { raw in
                guard let sa = raw.baseAddress?.assumingMemoryBound(to: sockaddr.self) else { return nil }
                if sa.pointee.sa_family == UInt8(AF_INET) {
                    var sin = raw.baseAddress!.assumingMemoryBound(to: sockaddr_in.self).pointee
                    var buf = [CChar](repeating: 0, count: Int(INET_ADDRSTRLEN))
                    if inet_ntop(AF_INET, &sin.sin_addr, &buf, socklen_t(INET_ADDRSTRLEN)) != nil {
                        return String(cString: buf)
                    }
                }
                return nil
            }
            if let found = ip, !found.hasPrefix("127.") {
                return found
            }
        }
        return nil
    }
}

extension BonjourCoopManager: NetServiceBrowserDelegate {
    func netServiceBrowser(_ browser: NetServiceBrowser, didFind service: NetService, moreComing: Bool) {
        if let mine = publishedService, service.name == mine.name {
            return
        }
        service.delegate = self
        resolvingServices.append(service)
        service.resolve(withTimeout: 3.0)
    }

    func netServiceBrowser(_ browser: NetServiceBrowser, didRemove service: NetService, moreComing: Bool) {
        DispatchQueue.main.async {
            self.discoveredHosts.removeAll { $0.serviceName == service.name }
        }
    }
}

extension BonjourCoopManager: NetServiceDelegate {
    func netServiceDidResolveAddress(_ sender: NetService) {
        let txtDict: [String: String]
        if let data = sender.txtRecordData() {
            let raw = NetService.dictionary(fromTXTRecord: data)
            var parsed: [String: String] = [:]
            for (k, v) in raw {
                parsed[k] = String(data: v, encoding: .utf8) ?? ""
            }
            txtDict = parsed
        } else {
            txtDict = [:]
        }

        let resolvedIp = extractIPv4(from: sender.addresses) ?? txtDict["ip"] ?? ""
        guard !resolvedIp.isEmpty else { return }

        let port = UInt16(txtDict["p"] ?? "") ?? UInt16(max(0, sender.port))
        guard port > 0 else { return }

        let host = BonjourDiscoveredHost(
            serviceName: sender.name,
            ip: resolvedIp,
            port: port,
            roomCode: txtDict["code"] ?? sender.name.replacingOccurrences(of: "LB2-", with: ""),
            trainerName: txtDict["name"] ?? "Host",
            gender: UInt8(txtDict["g"] ?? "0") ?? 0,
            badgeCount: UInt8(txtDict["b"] ?? "0") ?? 0,
            levelCap: UInt8(txtDict["c"] ?? "13") ?? 13,
            platformName: txtDict["os"] ?? "iOS"
        )

        DispatchQueue.main.async {
            if let idx = self.discoveredHosts.firstIndex(where: { $0.id == host.id || $0.serviceName == host.serviceName }) {
                self.discoveredHosts[idx] = host
            } else {
                self.discoveredHosts.append(host)
            }
        }
    }
}
