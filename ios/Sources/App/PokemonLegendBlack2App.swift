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
    let bonjourManager = BonjourCoopManager()

    @Published var romURL: URL?
    @Published var romInfo: LegendRomInfoObjC?
    @Published var isPlaying: Bool = false
    @Published var isLoadingRom: Bool = false
    @Published var isImportingRom: Bool = false
    @Published var trainerName: String = UIDevice.current.name
    @Published var selectedCharacterGender: UInt8 = 0 // 0 = Nate (Nam), 1 = Rosa (Nữ) — auto-synced from MyStatus RAM
    @Published var applyInMemoryCoopHook: Bool = true // ON by default: enables native ARM9 MMdl partner actor & live RAM Trade/Battle!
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
        if ext == "sav" || ext == "dsv" {
            do {
                try importSave(from: url)
            } catch {
                statusBanner = "Lỗi nhập Save: \(error.localizedDescription)"
            }
        } else {
            importPickedRom(from: url, isTemporaryCopy: false) { _ in }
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
        let stagingURL = documentsDirectory.appendingPathComponent("legend_staging.nds")
        if FileManager.default.fileExists(atPath: stagingURL.path) {
            try FileManager.default.removeItem(at: stagingURL)
        }
        try FileManager.default.copyItem(at: sourceURL, to: stagingURL)
        let info = bridge.inspectRom(atPath: stagingURL.path)
        guard info.valid else {
            try? FileManager.default.removeItem(at: stagingURL)
            throw NSError(
                domain: "LegendBlack2",
                code: 400,
                userInfo: [NSLocalizedDescriptionKey: info.errorMessage.isEmpty ? "File không phải ROM Nintendo DS (.nds) hợp lệ." : info.errorMessage]
            )
        }
        if FileManager.default.fileExists(atPath: romStorageURL.path) {
            try FileManager.default.removeItem(at: romStorageURL)
        }
        try FileManager.default.moveItem(at: stagingURL, to: romStorageURL)
        refreshStoredRom()
    }

    func importPickedRom(from sourceURL: URL, isTemporaryCopy: Bool, completion: @escaping (Result<Void, Error>) -> Void) {
        let ext = sourceURL.pathExtension.lowercased()
        if ["zip", "rar", "7z"].contains(ext) {
            if isTemporaryCopy { try? FileManager.default.removeItem(at: sourceURL) }
            let err = NSError(
                domain: "LegendBlack2",
                code: 400,
                userInfo: [NSLocalizedDescriptionKey: "File đang ở dạng nén (.\(ext)). Hãy mở ứng dụng Tệp (Files), chạm để giải nén ra file .nds rồi chọn lại."]
            )
            statusBanner = err.localizedDescription
            completion(.failure(err))
            return
        }
        if ext == "sav" || ext == "dsv" {
            if isTemporaryCopy { try? FileManager.default.removeItem(at: sourceURL) }
            let err = NSError(
                domain: "LegendBlack2",
                code: 400,
                userInfo: [NSLocalizedDescriptionKey: "Bạn vừa chọn file Save (.\(ext)). Hãy dùng nút \"Nhập Save\" trong mục Hồ Sơ & Save, còn ở đây hãy chọn file ROM (.nds)."]
            )
            statusBanner = err.localizedDescription
            completion(.failure(err))
            return
        }

        isImportingRom = true
        statusBanner = "Đang nhập file ROM (.nds)..."
        let destURL = romStorageURL
        let stagingURL = documentsDirectory.appendingPathComponent("legend_staging.nds")

        DispatchQueue.global(qos: .userInitiated).async { [weak self] in
            guard let self = self else { return }
            let accessed = sourceURL.startAccessingSecurityScopedResource()
            defer {
                if accessed { sourceURL.stopAccessingSecurityScopedResource() }
                if isTemporaryCopy { try? FileManager.default.removeItem(at: sourceURL) }
            }

            do {
                let fm = FileManager.default
                if fm.fileExists(atPath: stagingURL.path) {
                    try fm.removeItem(at: stagingURL)
                }

                if isTemporaryCopy {
                    do {
                        // O(1) instant APFS rename for 469 MB ROM inside app sandbox!
                        try fm.moveItem(at: sourceURL, to: stagingURL)
                    } catch {
                        try fm.copyItem(at: sourceURL, to: stagingURL)
                    }
                } else {
                    try fm.copyItem(at: sourceURL, to: stagingURL)
                }

                let info = self.bridge.inspectRom(atPath: stagingURL.path)
                guard info.valid else {
                    try? fm.removeItem(at: stagingURL)
                    let msg = info.errorMessage.isEmpty ? "File không phải ROM Nintendo DS (.nds) hợp lệ." : info.errorMessage
                    throw NSError(domain: "LegendBlack2", code: 400, userInfo: [NSLocalizedDescriptionKey: msg])
                }

                if fm.fileExists(atPath: destURL.path) {
                    try fm.removeItem(at: destURL)
                }
                try fm.moveItem(at: stagingURL, to: destURL)

                DispatchQueue.main.async {
                    self.isImportingRom = false
                    self.refreshStoredRom()
                    completion(.success(()))
                }
            } catch {
                try? FileManager.default.removeItem(at: stagingURL)
                DispatchQueue.main.async {
                    self.isImportingRom = false
                    self.statusBanner = "Lỗi nhập ROM: \(error.localizedDescription)"
                    completion(.failure(error))
                }
            }
        }
    }

    func importSave(from sourceURL: URL, isTemporaryCopy: Bool = false) throws {
        let accessed = sourceURL.startAccessingSecurityScopedResource()
        defer {
            if accessed { sourceURL.stopAccessingSecurityScopedResource() }
            if isTemporaryCopy { try? FileManager.default.removeItem(at: sourceURL) }
        }
        var data = try Data(contentsOf: sourceURL)
        // Auto-trim DeSmuME .dsv 122-byte footer (524,410 -> 524,288 bytes)
        if data.count == 524_410 {
            data = data.prefix(524_288)
        }
        guard data.count >= 65_536 && data.count <= 1_048_576 else {
            throw NSError(
                domain: "LegendBlack2",
                code: 400,
                userInfo: [NSLocalizedDescriptionKey: "File Save không đúng dung lượng NDS (.sav 512 KB, file hiện tại \(data.count) bytes)."]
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
        try data.write(to: saveStorageURL, options: .atomic)
        statusBanner = "Đã nhập file Save thành công (\(data.count / 1024) KB)."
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
        let graphicId: UInt16 = selectedCharacterGender == 1 ? 0x00F0 : 0x00E7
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
        bonjourManager.stopAdvertising()
        bridge.leaveRoom()
        bridge.unloadRom()
        isPlaying = false
        refreshStoredRom()
    }

    func refreshCoopHud() {
        hudStatus = bridge.coopHudStatus()
    }
}
