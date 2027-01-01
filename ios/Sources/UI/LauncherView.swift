import SwiftUI
import UniformTypeIdentifiers

struct LauncherView: View {
    @EnvironmentObject var appState: LegendAppState
    @State private var showRomPicker = false
    @State private var showSavePicker = false
    @State private var showCoopLobby = false
    @State private var errorAlert: String?

    var body: some View {
        ScrollView {
            VStack(spacing: 18) {
                headerCard
                romCard
                coopSummaryCard
                settingsCard
            }
            .padding()
        }
        .background(
            LinearGradient(
                colors: [Color(red: 0.05, green: 0.08, blue: 0.14), Color(red: 0.09, green: 0.11, blue: 0.20)],
                startPoint: .top,
                endPoint: .bottom
            )
            .ignoresSafeArea()
        )
        .navigationTitle("Legend Black 2 iOS")
        .fullScreenCover(isPresented: $appState.isPlaying) {
            EmulatorContainerView()
                .environmentObject(appState)
        }
        .sheet(isPresented: $showCoopLobby) {
            CoopLobbyView()
                .environmentObject(appState)
        }
        .fileImporter(
            isPresented: $showRomPicker,
            allowedContentTypes: [UTType.data],
            allowsMultipleSelection: false
        ) { result in
            switch result {
            case .success(let urls):
                if let url = urls.first {
                    do {
                        try appState.importRom(from: url)
                    } catch {
                        errorAlert = "Lỗi nhập ROM: \(error.localizedDescription)"
                    }
                }
            case .failure(let err):
                errorAlert = err.localizedDescription
            }
        }
        .fileImporter(
            isPresented: $showSavePicker,
            allowedContentTypes: [UTType.data],
            allowsMultipleSelection: false
        ) { result in
            switch result {
            case .success(let urls):
                if let url = urls.first {
                    do {
                        try appState.importSave(from: url)
                    } catch {
                        errorAlert = "Lỗi nhập Save: \(error.localizedDescription)"
                    }
                }
            case .failure(let err):
                errorAlert = err.localizedDescription
            }
        }
        .alert("Thông báo", isPresented: Binding(get: { errorAlert != nil }, set: { if !$0 { errorAlert = nil } })) {
            Button("Đóng", role: .cancel) {}
        } message: {
            Text(errorAlert ?? "")
        }
    }

    private var headerCard: some View {
        VStack(alignment: .leading, spacing: 8) {
            Text("POKÉMON LEGEND BLACK 2")
                .font(.title2.bold())
                .foregroundStyle(.cyan)
            Text("Giả lập iOS Native (melonDS 1.0 No-JIT 60 FPS) · Co-op Realtime iOS ↔ Android")
                .font(.subheadline)
                .foregroundStyle(.white.opacity(0.85))
            Text(appState.statusBanner)
                .font(.caption)
                .foregroundStyle(.mint)
        }
        .frame(maxWidth: .infinity, alignment: .leading)
        .padding()
        .background(.ultraThinMaterial, in: RoundedRectangle(cornerRadius: 16))
    }

    private var romCard: some View {
        VStack(spacing: 12) {
            HStack {
                VStack(alignment: .leading, spacing: 4) {
                    Text(appState.romInfo?.title ?? "Chưa có ROM (.nds)")
                        .font(.headline)
                    Text(appState.romURL != nil ? "Mã ROM: \(appState.romInfo?.gameCode ?? "?") · Boot sạch (Zero-Copy 512 MB)" : "Hãy chọn file Pokemon.Legend.Black.2.Beta.4.0.2.nds")
                        .font(.caption)
                        .foregroundStyle(.secondary)
                }
                Spacer()
                Button("Chọn ROM") {
                    showRomPicker = true
                }
                .buttonStyle(.bordered)
                .disabled(appState.isLoadingRom)
            }

            Button {
                appState.launchGame()
            } label: {
                HStack(spacing: 10) {
                    if appState.isLoadingRom {
                        ProgressView()
                            .tint(.white)
                        Text("ĐANG NẠP ROM...")
                            .font(.headline)
                    } else {
                        Label("VÀO GAME", systemImage: "play.fill")
                            .font(.headline)
                    }
                }
                .frame(maxWidth: .infinity)
                .padding(.vertical, 12)
            }
            .buttonStyle(.borderedProminent)
            .tint(.cyan)
            .disabled(appState.romInfo?.valid != true || appState.isLoadingRom)
        }
        .padding()
        .background(Color.white.opacity(0.06), in: RoundedRectangle(cornerRadius: 16))
    }

    private var coopSummaryCard: some View {
        VStack(alignment: .leading, spacing: 10) {
            HStack {
                Label("Co-op Realtime (iOS ↔ Android)", systemImage: "person.2.wave.2.fill")
                    .font(.headline)
                    .foregroundStyle(.mint)
                Spacer()
                Button("Mở Phòng") {
                    showCoopLobby = true
                }
                .buttonStyle(.borderedProminent)
                .tint(.indigo)
            }
            Text("• Đồng bộ đúng nhân vật gốc từ RAM (Nate / Rosa & trang phục MMdl trong ROM, không vẽ đè sprite giả).\n• Luật đánh Gym/Boss 2 người: mỗi người mang tối đa 3 Pokémon (3+3 = 6), tự tăng độ khó 2v2 AI & tự chuyển AI Partner nếu rớt mạng giữa trận.")
                .font(.caption)
                .foregroundStyle(.white.opacity(0.75))
        }
        .padding()
        .background(Color.white.opacity(0.06), in: RoundedRectangle(cornerRadius: 16))
    }

    private var settingsCard: some View {
        VStack(alignment: .leading, spacing: 12) {
            Text("Cài đặt & Save")
                .font(.headline)

            TextField("Tên Trainer Co-op", text: $appState.trainerName)
                .textFieldStyle(.roundedBorder)

            Picker("Nhân vật (tự khớp RAM khi vào game)", selection: $appState.selectedCharacterGender) {
                Text("Nam (Nate)").tag(UInt8(0))
                Text("Nữ (Rosa)").tag(UInt8(1))
            }
            .pickerStyle(.segmented)

            Toggle("Vá ArenaHi RAM Co-op nâng cao (tắt mặc định để boot sạch)", isOn: $appState.applyInMemoryCoopHook)

            Picker("Tốc độ Fast Forward", selection: $appState.fastForwardMultiplier) {
                Text("1x").tag(1)
                Text("2x").tag(2)
                Text("3x").tag(3)
            }
            .pickerStyle(.segmented)

            HStack {
                Button {
                    showSavePicker = true
                } label: {
                    Label("Nhập Save (.sav)", systemImage: "square.and.arrow.down")
                        .frame(maxWidth: .infinity)
                }
                .buttonStyle(.bordered)

                if FileManager.default.fileExists(atPath: appState.saveStorageURL.path) {
                    ShareLink(item: appState.saveStorageURL) {
                        Label("Xuất Save", systemImage: "square.and.arrow.up")
                            .frame(maxWidth: .infinity)
                    }
                    .buttonStyle(.bordered)
                }
            }
        }
        .padding()
        .background(Color.white.opacity(0.06), in: RoundedRectangle(cornerRadius: 16))
    }
}
