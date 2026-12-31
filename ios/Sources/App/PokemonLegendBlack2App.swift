import SwiftUI
import UIKit

@main
struct PokemonLegendBlack2App: App {
    @StateObject private var appState = LegendAppState()

    var body: some Scene {
        WindowGroup {
            NavigationStack {
                LauncherView()
                    .environmentObject(appState)
            }
            .preferredColorScheme(.dark)
            .onOpenURL { url in
                appState.handleIncomingFile(url: url)
            }
        }
    }
}

final class LegendAppState: ObservableObject {
    let bridge = LegendCoreBridge()

    @Published var romURL: URL?
    @Published var romInfo: LegendRomInfoObjC?
    @Published var isPlaying: Bool = false
    @Published var trainerName: String = UIDevice.current.name
    @Published var applyInMemoryCoopHook: Bool = true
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
                    ? "Sẵn sàng: \(info.title) (\(info.gameCode)) · Lõi melonDS No-JIT"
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

    func launchGame() -> Bool {
        guard let url = romURL else { return false }
        bridge.setLocalTrainerName(trainerName)
        bridge.setFastForwardMultiplier(fastForwardMultiplier)
        let ok = bridge.loadRom(
            atPath: url.path,
            savePath: saveStorageURL.path,
            applyInMemoryCoopHook: applyInMemoryCoopHook
        )
        if ok {
            isPlaying = true
        } else {
            statusBanner = "Không thể khởi chạy ROM trên melonDS."
        }
        return ok
    }

    func stopGame() {
        bridge.leaveRoom()
        bridge.unloadRom()
        isPlaying = false
    }

    func refreshCoopHud() {
        hudStatus = bridge.coopHudStatus()
    }
}
