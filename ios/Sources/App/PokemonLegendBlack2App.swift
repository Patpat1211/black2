import Compression
import SwiftUI
import UIKit

@main
struct PokemonLegendBlack2App: App {
    @StateObject private var appState = LegendAppState()
    @StateObject private var layoutStore = EmulatorLayoutStore()
    @Environment(\.scenePhase) private var scenePhase

    var body: some Scene {
        WindowGroup {
            LauncherView()
                .environmentObject(appState)
                .environmentObject(layoutStore)
                .preferredColorScheme(.dark)
                .onOpenURL { url in
                    appState.handleIncomingFile(url: url)
                }
                .onChange(of: scenePhase) { newPhase in
                    if newPhase == .inactive || newPhase == .background {
                        _ = appState.bridge.flushBatterySave()
                    }
                }
        }
    }
}

final class LegendAppState: ObservableObject {
    let bridge = LegendCoreBridge()

    @Published var romURL: URL?
    @Published var romInfo: LegendRomInfoObjC?
    @Published var isPlaying: Bool = false
    @Published var isLoadingRom: Bool = false
    @Published var trainerName: String = UIDevice.current.name
    @Published var selectedCharacterGender: UInt8 = 0 // 0 = Nate (Nam), 1 = Rosa (Nữ) — auto-synced from MyStatus RAM
    @Published var applyInMemoryCoopHook: Bool = false // OFF by default for 100% pure unmodified ROM boot
    @Published var fastForwardMultiplier: Int = 1
    @Published var statusBanner: String = "Chưa chọn file ROM (.nds)"
    @Published var hudStatus: LegendCoopHudObjC = LegendCoopHudObjC()

    var documentsDirectory: URL {
        FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]
    }

    var romStorageURL: URL {
        documentsDirectory.appendingPathComponent("legend.nds")
    }

    var saveStorageURL: URL {
        documentsDirectory.appendingPathComponent("legend.sav")
    }

    init() {
        refreshStoredRom()
    }

    func handleIncomingFile(url: URL) {
        let ext = url.pathExtension.lowercased()
        do {
            if ext == "nds" {
                try importRom(from: url)
            } else if ext == "sav" {
                try importSave(from: url)
            }
        } catch {
            statusBanner = "Lỗi nhập file: \(error.localizedDescription)"
        }
    }

    func refreshStoredRom() {
        if FileManager.default.fileExists(atPath: romStorageURL.path) {
            romURL = romStorageURL
            let info = bridge.inspectRom(atPath: romStorageURL.path)
            romInfo = info
            if info.valid {
                statusBanner = info.isLegendBlack2
                    ? "Sẵn sàng: \(info.title) (\(info.gameCode)) · Lõi melonDS 1.0 No-JIT"
                    : "ROM hợp lệ: \(info.title) (\(info.gameCode))"
            } else {
                statusBanner = info.errorMessage
            }
        }
    }

    func importRom(from sourceURL: URL) throws {
        let accessed = sourceURL.startAccessingSecurityScopedResource()
        defer { if accessed { sourceURL.stopAccessingSecurityScopedResource() } }
        if FileManager.default.fileExists(atPath: romStorageURL.path) {
            try FileManager.default.removeItem(at: romStorageURL)
        }
        try FileManager.default.copyItem(at: sourceURL, to: romStorageURL)
        refreshStoredRom()
    }

    func importSave(from sourceURL: URL) throws {
        let accessed = sourceURL.startAccessingSecurityScopedResource()
        defer { if accessed { sourceURL.stopAccessingSecurityScopedResource() } }
        if FileManager.default.fileExists(atPath: saveStorageURL.path) {
            let backupDir = documentsDirectory.appendingPathComponent("backups", isDirectory: true)
            try FileManager.default.createDirectory(at: backupDir, withIntermediateDirectories: true)
            let stamp = Int(Date().timeIntervalSince1970)
            let backupURL = backupDir.appendingPathComponent("legend-\(stamp).sav.bak")
            try FileManager.default.copyItem(at: saveStorageURL, to: backupURL)
            try FileManager.default.removeItem(at: saveStorageURL)
        }
        try FileManager.default.copyItem(at: sourceURL, to: saveStorageURL)
        statusBanner = "Đã nhập file save mới (bản cũ đã được sao lưu)."
    }

    func installBundledGym1Save(isRosa: Bool) throws {
        let resourceName = isRosa ? "Save2_Gym1_Rosa" : "Save1_Gym1_Nate"
        guard let url = Bundle.main.url(forResource: resourceName, withExtension: "deflate") else {
            throw NSError(
                domain: "LegendBlack2",
                code: 404,
                userInfo: [NSLocalizedDescriptionKey: "Không tìm thấy gói save \(resourceName).deflate trong ứng dụng."]
            )
        }
        let compressed = try Data(contentsOf: url)
        let expectedSize = 524_288
        var decoded = Data(count: expectedSize)
        let decodedCount: Int = compressed.withUnsafeBytes { srcRaw in
            decoded.withUnsafeMutableBytes { dstRaw in
                guard let srcPtr = srcRaw.baseAddress?.assumingMemoryBound(to: UInt8.self),
                      let dstPtr = dstRaw.baseAddress?.assumingMemoryBound(to: UInt8.self) else {
                    return 0
                }
                return compression_decode_buffer(
                    dstPtr,
                    expectedSize,
                    srcPtr,
                    compressed.count,
                    nil,
                    COMPRESSION_ZLIB
                )
            }
        }
        guard decodedCount == expectedSize else {
            throw NSError(
                domain: "LegendBlack2",
                code: 500,
                userInfo: [NSLocalizedDescriptionKey: "Giải nén file save thất bại (\(decodedCount)/\(expectedSize) bytes)."]
            )
        }

        if FileManager.default.fileExists(atPath: saveStorageURL.path) {
            let backupDir = documentsDirectory.appendingPathComponent("backups", isDirectory: true)
            try FileManager.default.createDirectory(at: backupDir, withIntermediateDirectories: true)
            let stamp = Int(Date().timeIntervalSince1970)
            let backupURL = backupDir.appendingPathComponent("legend-\(stamp).sav.bak")
            try FileManager.default.copyItem(at: saveStorageURL, to: backupURL)
            try FileManager.default.removeItem(at: saveStorageURL)
        }

        try decoded.write(to: saveStorageURL, options: .atomic)
        trainerName = isRosa ? "Rosa" : "Nate"
        selectedCharacterGender = isRosa ? 1 : 0
        syncLocalCharacterToBridge()
        statusBanner = isRosa
            ? "Đã nạp Save 2 (Rosa · Tepig, Mareep, Magnemite) trước cửa Gym 1."
            : "Đã nạp Save 1 (Nate · Oshawott, Riolu, Growlithe) trước cửa Gym 1."
    }

    func syncLocalCharacterToBridge() {
        let graphicId: UInt16 = selectedCharacterGender == 1 ? 0x0001 : 0x0000
        let avatarClass: UInt8 = selectedCharacterGender == 1 ? 2 : 1
        bridge.setLocalCharacter(
            gender: selectedCharacterGender,
            avatarGraphicId: graphicId,
            trainerAvatarClass: avatarClass
        )
    }

    func launchGame() {
        guard let url = romURL, !isLoadingRom else { return }
        isLoadingRom = true
        statusBanner = "Đang nạp ROM vào melonDS (512 MB zero-copy)..."
        bridge.setLocalTrainerName(trainerName)
        syncLocalCharacterToBridge()
        bridge.setFastForwardMultiplier(fastForwardMultiplier)

        let romPath = url.path
        let savePath = saveStorageURL.path
        let hookEnabled = applyInMemoryCoopHook

        DispatchQueue.global(qos: .userInitiated).async { [weak self] in
            guard let self = self else { return }
            let ok = self.bridge.loadRom(
                atPath: romPath,
                savePath: savePath,
                applyInMemoryCoopHook: hookEnabled
            )
            DispatchQueue.main.async {
                self.isLoadingRom = false
                if ok {
                    self.statusBanner = "Đang chạy melonDS 1.0 No-JIT (60 FPS)"
                    self.isPlaying = true
                } else {
                    self.statusBanner = "Không thể khởi chạy ROM trên melonDS."
                }
            }
        }
    }

    func stopGame() {
        bridge.leaveRoom()
        bridge.unloadRom()
        isPlaying = false
        refreshStoredRom()
    }

    func refreshCoopHud() {
        hudStatus = bridge.coopHudStatus()
    }
}
