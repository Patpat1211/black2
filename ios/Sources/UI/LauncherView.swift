import SwiftUI
import UniformTypeIdentifiers

struct LauncherView: View {
    @EnvironmentObject var appState: LegendAppState
    @EnvironmentObject var layoutStore: EmulatorLayoutStore

    @State private var showRomPicker = false
    @State private var showSavePicker = false
    @State private var showCoopLobby = false
    @State private var showLayoutEditor = false
    @State private var showAdvancedDrawer = false
    @State private var errorAlert: String?

    private var hasRom: Bool {
        appState.romInfo?.valid == true && appState.romURL != nil
    }

    private var hasSave: Bool {
        FileManager.default.fileExists(atPath: appState.saveStorageURL.path)
    }

    var body: some View {
        GeometryReader { proxy in
            let isLandscape = proxy.size.width > proxy.size.height
            let symHPad = max(proxy.safeAreaInsets.leading, proxy.safeAreaInsets.trailing, isLandscape ? 18 : 16)

            ZStack {
                LegendBackdropView(skin: layoutStore.skin)

                ScrollView(showsIndicators: false) {
                    VStack(spacing: 16) {
                        topBrandHeader(isLandscape: isLandscape)

                        if isLandscape {
                            // Evenly balanced 50% / 50% Landscape Console Dashboard across all iPhone widths!
                            HStack(alignment: .top, spacing: 16) {
                                VStack(spacing: 14) {
                                    heroCartridgeCard(isLandscape: true)
                                    saveVaultCard
                                }
                                .frame(maxWidth: .infinity)

                                VStack(spacing: 14) {
                                    bentoQuickGrid(isLandscape: true)
                                    trainerProfileCard
                                    advancedFooterCard
                                }
                                .frame(maxWidth: .infinity)
                            }
                        } else {
                            // Sleek Portrait Handheld Home Layout
                            heroCartridgeCard(isLandscape: false)
                            bentoQuickGrid(isLandscape: false)
                            trainerProfileCard
                            saveVaultCard
                            advancedFooterCard
                        }
                    }
                    .padding(.horizontal, symHPad)
                    .padding(.top, isLandscape ? 10 : 12)
                    .padding(.bottom, 28)
                }
            }
            .fullScreenCover(isPresented: $appState.isPlaying) {
                EmulatorContainerView()
                    .environmentObject(appState)
                    .environmentObject(layoutStore)
            }
            .sheet(isPresented: $showCoopLobby) {
                CoopLobbyView()
                    .environmentObject(appState)
                    .environmentObject(layoutStore)
            }
            .sheet(isPresented: $showLayoutEditor) {
                LayoutEditorSheetView(
                    layoutStore: layoutStore,
                    initialIsLandscape: isLandscape
                )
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
    }

    // MARK: - Top Brand Header

    private func topBrandHeader(isLandscape: Bool) -> some View {
        HStack(spacing: 12) {
            VStack(alignment: .leading, spacing: 3) {
                HStack(spacing: 6) {
                    Text("LEGEND BLACK 2")
                        .font(.system(size: isLandscape ? 20 : 23, weight: .black, design: .rounded))
                        .foregroundStyle(
                            LinearGradient(
                                colors: [.white, layoutStore.skin.accent],
                                startPoint: .leading,
                                endPoint: .trailing
                            )
                        )
                    Text("CO-OP")
                        .font(.system(size: 10, weight: .black, design: .monospaced))
                        .foregroundStyle(.black)
                        .padding(.horizontal, 6)
                        .padding(.vertical, 3)
                        .background(layoutStore.skin.accent, in: Capsule())
                }
                Text("Giả lập iOS Native · 60 FPS No-JIT · iOS ↔ Android")
                    .font(.caption)
                    .foregroundStyle(.white.opacity(0.65))
            }

            Spacer()

            // Quick Skin Cycle Pill
            Button {
                let all = ConsoleSkinTheme.allCases
                let nextIdx = ((all.firstIndex(of: layoutStore.skin) ?? 0) + 1) % all.count
                withAnimation(.easeInOut(duration: 0.2)) {
                    layoutStore.skin = all[nextIdx]
                }
            } label: {
                HStack(spacing: 6) {
                    Circle()
                        .fill(LinearGradient(colors: [layoutStore.skin.accent, layoutStore.skin.secondaryAccent], startPoint: .topLeading, endPoint: .bottomTrailing))
                        .frame(width: 12, height: 12)
                    Text(layoutStore.skin.shortName)
                        .font(.caption2.bold())
                        .foregroundStyle(.white.opacity(0.9))
                }
                .padding(.horizontal, 11)
                .padding(.vertical, 7)
                .background(Color.white.opacity(0.08), in: Capsule())
                .overlay(Capsule().strokeBorder(layoutStore.skin.accent.opacity(0.35), lineWidth: 1))
            }
        }
    }

    // MARK: - Hero DS Cartridge Showcase Card

    private func heroCartridgeCard(isLandscape: Bool) -> some View {
        LegendGlassCard(skin: layoutStore.skin, cornerRadius: 26, padding: 18) {
            VStack(spacing: 16) {
                HStack(alignment: .center, spacing: 14) {
                    LegendCartridgeBadgeView(
                        skin: layoutStore.skin,
                        title: appState.romInfo?.title ?? "LEGEND B2",
                        gameCode: appState.romInfo?.gameCode ?? "IREO",
                        hasRom: hasRom
                    )

                    VStack(alignment: .leading, spacing: 6) {
                        HStack(spacing: 6) {
                            Circle()
                                .fill(hasRom ? Color.green : Color.orange)
                                .frame(width: 7, height: 7)
                            Text(hasRom ? "SẴN SÀNG CHƠI" : "CHƯA NẠP FILE .NDS")
                                .font(.system(size: 10, weight: .black, design: .monospaced))
                                .foregroundStyle(hasRom ? Color.green : Color.orange)
                        }

                        Text(hasRom ? (appState.romInfo?.title ?? "Pokémon Legend Black 2") : "Pokémon Legend Black 2")
                            .font(.title3.bold())
                            .foregroundStyle(.white)
                            .lineLimit(1)

                        HStack(spacing: 6) {
                            miniTag(text: hasRom ? "Mã \(appState.romInfo?.gameCode ?? "IREO")" : "Cần file .nds", color: layoutStore.skin.accent)
                            miniTag(text: hasSave ? "Save: Có sẵn" : "Save: Mới", color: hasSave ? .mint : .white.opacity(0.55))
                        }

                        Text(appState.statusBanner)
                            .font(.caption2)
                            .foregroundStyle(.white.opacity(0.62))
                            .lineLimit(2)
                    }
                    Spacer(minLength: 0)
                }

                // Main Primary CTA Button
                Button {
                    if hasRom {
                        appState.launchGame()
                    } else {
                        showRomPicker = true
                    }
                } label: {
                    HStack(spacing: 10) {
                        if appState.isLoadingRom {
                            ProgressView()
                                .tint(.black)
                            Text("ĐANG KHỞI ĐỘNG MELONDS...")
                                .font(.headline.bold())
                        } else if hasRom {
                            Image(systemName: "play.fill")
                                .font(.headline)
                            Text("VÀO GAME NGAY")
                                .font(.headline.weight(.black))
                        } else {
                            Image(systemName: "folder.badge.plus")
                                .font(.headline)
                            Text("CHỌN FILE ROM (.NDS)")
                                .font(.headline.weight(.black))
                        }
                    }
                    .foregroundStyle(.black)
                    .frame(maxWidth: .infinity)
                    .padding(.vertical, 15)
                    .background(
                        LinearGradient(
                            colors: [layoutStore.skin.accent, layoutStore.skin.accent.opacity(0.75)],
                            startPoint: .topLeading,
                            endPoint: .bottomTrailing
                        ),
                        in: RoundedRectangle(cornerRadius: 16, style: .continuous)
                    )
                    .shadow(color: layoutStore.skin.accent.opacity(0.35), radius: 14, y: 6)
                }
                .disabled(appState.isLoadingRom)

                // Secondary Quick Action Strip
                HStack(spacing: 10) {
                    quickChip(icon: "arrow.triangle.2.circlepath", title: hasRom ? "Đổi ROM" : "Nhập ROM") {
                        showRomPicker = true
                    }
                    quickChip(icon: "slider.horizontal.3", title: "Màn & Nút") {
                        showLayoutEditor = true
                    }
                    quickChip(icon: "person.2.wave.2.fill", title: "Phòng Co-op") {
                        showCoopLobby = true
                    }
                }
            }
        }
    }

    // MARK: - 2-Column Bento Feature Grid

    private func bentoQuickGrid(isLandscape: Bool) -> some View {
        let activeCfg = layoutStore.config(isLandscape: isLandscape)
        return LazyVGrid(columns: [GridItem(.flexible(), spacing: 12), GridItem(.flexible(), spacing: 12)], spacing: 12) {
            // Card 1: Co-op 2 Players
            Button {
                showCoopLobby = true
            } label: {
                LegendGlassCard(skin: layoutStore.skin, cornerRadius: 20, padding: 14) {
                    VStack(alignment: .leading, spacing: 10) {
                        HStack {
                            Image(systemName: "person.2.wave.2.fill")
                                .font(.system(size: 18, weight: .bold))
                                .foregroundStyle(.mint)
                                .frame(width: 36, height: 36)
                                .background(Color.mint.opacity(0.16), in: RoundedRectangle(cornerRadius: 11, style: .continuous))
                            Spacer()
                            Image(systemName: "chevron.right")
                                .font(.caption.bold())
                                .foregroundStyle(.white.opacity(0.4))
                        }
                        VStack(alignment: .leading, spacing: 3) {
                            Text("Co-op 2 Máy")
                                .font(.subheadline.bold())
                                .foregroundStyle(.white)
                            Text("Gym 3+3 · Đồng bộ Nate/Rosa · AI chống rớt mạng")
                                .font(.caption2)
                                .foregroundStyle(.white.opacity(0.65))
                                .lineLimit(2)
                                .multilineTextAlignment(.leading)
                        }
                    }
                }
            }
            .buttonStyle(.plain)

            // Card 2: Screen & Controls Studio
            Button {
                showLayoutEditor = true
            } label: {
                LegendGlassCard(skin: layoutStore.skin, cornerRadius: 20, padding: 14) {
                    VStack(alignment: .leading, spacing: 10) {
                        HStack {
                            Image(systemName: "gamecontroller.fill")
                                .font(.system(size: 18, weight: .bold))
                                .foregroundStyle(layoutStore.skin.accent)
                                .frame(width: 36, height: 36)
                                .background(layoutStore.skin.accent.opacity(0.16), in: RoundedRectangle(cornerRadius: 11, style: .continuous))
                            Spacer()
                            Image(systemName: "chevron.right")
                                .font(.caption.bold())
                                .foregroundStyle(.white.opacity(0.4))
                        }
                        VStack(alignment: .leading, spacing: 3) {
                            Text("Màn & Nút Bấm")
                                .font(.subheadline.bold())
                                .foregroundStyle(.white)
                            Text("\(activeCfg.preset.title) · Nút \(Int(activeCfg.buttonScale * 100))% · Kéo thả")
                                .font(.caption2)
                                .foregroundStyle(.white.opacity(0.65))
                                .lineLimit(2)
                                .multilineTextAlignment(.leading)
                        }
                    }
                }
            }
            .buttonStyle(.plain)
        }
    }

    // MARK: - Trainer Character & Speed Card

    private var trainerProfileCard: some View {
        LegendGlassCard(skin: layoutStore.skin, cornerRadius: 22, padding: 16) {
            VStack(alignment: .leading, spacing: 12) {
                HStack {
                    Label("Hồ sơ Trainer & Tốc độ", systemImage: "person.crop.circle.badge.checkmark")
                        .font(.subheadline.bold())
                        .foregroundStyle(.white)
                    Spacer()
                    Text("Tự khớp RAM")
                        .font(.caption2.bold())
                        .foregroundStyle(layoutStore.skin.accent)
                }

                // Custom styled dark input field (no ugly white iOS roundedBorder!)
                HStack(spacing: 10) {
                    Image(systemName: "tag.fill")
                        .font(.caption)
                        .foregroundStyle(layoutStore.skin.accent)
                    TextField("Nhập tên Trainer của bạn", text: $appState.trainerName)
                        .font(.subheadline.bold())
                        .foregroundStyle(.white)
                        .tint(layoutStore.skin.accent)
                }
                .padding(.horizontal, 12)
                .padding(.vertical, 10)
                .background(Color.black.opacity(0.32), in: RoundedRectangle(cornerRadius: 12, style: .continuous))
                .overlay(RoundedRectangle(cornerRadius: 12, style: .continuous).strokeBorder(Color.white.opacity(0.12), lineWidth: 1))

                // Visual Nate (Nam) vs Rosa (Nữ) Character Selector
                HStack(spacing: 10) {
                    characterCard(title: "Nate (Nam)", subtitle: "Nhân vật Nam gốc", icon: "figure.walk", gender: 0, tint: .cyan)
                    characterCard(title: "Rosa (Nữ)", subtitle: "Nhân vật Nữ gốc", icon: "figure.stand.dress", gender: 1, tint: .pink)
                }

                HStack {
                    Text("Tốc độ Fast-Forward")
                        .font(.caption.bold())
                        .foregroundStyle(.white.opacity(0.78))
                    Spacer()
                    HStack(spacing: 6) {
                        ForEach([1, 2, 3], id: \.self) { mult in
                            let selected = appState.fastForwardMultiplier == mult
                            Button("\(mult)x") {
                                appState.fastForwardMultiplier = mult
                            }
                            .font(.caption.monospaced().bold())
                            .foregroundStyle(selected ? .black : .white.opacity(0.8))
                            .padding(.horizontal, 12)
                            .padding(.vertical, 6)
                            .background(selected ? layoutStore.skin.accent : Color.white.opacity(0.08), in: Capsule())
                        }
                    }
                }
            }
        }
    }

    private func characterCard(title: String, subtitle: String, icon: String, gender: UInt8, tint: Color) -> some View {
        let selected = appState.selectedCharacterGender == gender
        return Button {
            appState.selectedCharacterGender = gender
            appState.syncLocalCharacterToBridge()
        } label: {
            HStack(spacing: 10) {
                Image(systemName: icon)
                    .font(.system(size: 18, weight: .bold))
                    .foregroundStyle(selected ? .white : tint)
                    .frame(width: 34, height: 34)
                    .background(selected ? tint : tint.opacity(0.18), in: Circle())
                VStack(alignment: .leading, spacing: 2) {
                    Text(title)
                        .font(.caption.bold())
                        .foregroundStyle(.white)
                    Text(subtitle)
                        .font(.system(size: 10))
                        .foregroundStyle(.white.opacity(0.62))
                        .lineLimit(1)
                }
                Spacer(minLength: 0)
            }
            .padding(10)
            .background(
                RoundedRectangle(cornerRadius: 14, style: .continuous)
                    .fill(selected ? tint.opacity(0.20) : Color.white.opacity(0.04))
                    .overlay(
                        RoundedRectangle(cornerRadius: 14, style: .continuous)
                            .strokeBorder(selected ? tint : Color.white.opacity(0.10), lineWidth: 1.2)
                    )
            )
        }
        .buttonStyle(.plain)
    }

    // MARK: - Save Vault Card

    private var saveVaultCard: some View {
        LegendGlassCard(skin: layoutStore.skin, cornerRadius: 20, padding: 14) {
            VStack(alignment: .leading, spacing: 10) {
                HStack {
                    Label("Kho dữ liệu Save (.sav)", systemImage: "externaldrive.fill")
                        .font(.subheadline.bold())
                        .foregroundStyle(.white)
                    Spacer()
                    Text(hasSave ? "512 KB · An toàn" : "Tự tạo khi lưu")
                        .font(.caption2.monospaced())
                        .foregroundStyle(.white.opacity(0.6))
                }

                HStack(spacing: 10) {
                    Button {
                        showSavePicker = true
                    } label: {
                        Label("Nhập Save", systemImage: "square.and.arrow.down")
                            .font(.caption.bold())
                            .frame(maxWidth: .infinity)
                            .padding(.vertical, 10)
                            .background(Color.white.opacity(0.08), in: RoundedRectangle(cornerRadius: 12, style: .continuous))
                            .foregroundStyle(.white)
                    }

                    if hasSave {
                        ShareLink(item: appState.saveStorageURL) {
                            Label("Xuất / Sao lưu", systemImage: "square.and.arrow.up")
                                .font(.caption.bold())
                                .frame(maxWidth: .infinity)
                                .padding(.vertical, 10)
                                .background(layoutStore.skin.accent.opacity(0.18), in: RoundedRectangle(cornerRadius: 12, style: .continuous))
                                .foregroundStyle(layoutStore.skin.accent)
                        }
                    }
                }
            }
        }
    }

    // MARK: - Collapsible Advanced Drawer

    private var advancedFooterCard: some View {
        DisclosureGroup(isExpanded: $showAdvancedDrawer) {
            VStack(alignment: .leading, spacing: 10) {
                Toggle("Vá ArenaHi RAM Co-op thử nghiệm (tắt mặc định để boot sạch)", isOn: $appState.applyInMemoryCoopHook)
                    .font(.caption)
                    .tint(layoutStore.skin.accent)
                Text("Hỗ trợ tay cầm Bluetooth (Xbox / PS5 / Backbone MFi) tự động khi kết nối.")
                    .font(.caption2)
                    .foregroundStyle(.white.opacity(0.55))
            }
            .padding(.top, 8)
        } label: {
            Label("Tuỳ chọn kỹ thuật nâng cao", systemImage: "wrench.and.screwdriver")
                .font(.caption.bold())
                .foregroundStyle(.white.opacity(0.70))
        }
        .padding(.horizontal, 14)
        .padding(.vertical, 11)
        .background(Color.white.opacity(0.04), in: RoundedRectangle(cornerRadius: 16, style: .continuous))
        .overlay(RoundedRectangle(cornerRadius: 16, style: .continuous).strokeBorder(Color.white.opacity(0.08), lineWidth: 1))
    }

    // MARK: - Helpers

    private func miniTag(text: String, color: Color) -> some View {
        Text(text)
            .font(.system(size: 10, weight: .bold, design: .monospaced))
            .foregroundStyle(color)
            .padding(.horizontal, 7)
            .padding(.vertical, 3)
            .background(color.opacity(0.14), in: Capsule())
    }

    private func quickChip(icon: String, title: String, action: @escaping () -> Void) -> some View {
        Button(action: action) {
            HStack(spacing: 5) {
                Image(systemName: icon)
                    .font(.caption2.bold())
                Text(title)
                    .font(.caption2.bold())
                    .lineLimit(1)
            }
            .foregroundStyle(.white.opacity(0.9))
            .frame(maxWidth: .infinity)
            .padding(.vertical, 9)
            .background(Color.white.opacity(0.08), in: RoundedRectangle(cornerRadius: 12, style: .continuous))
            .overlay(RoundedRectangle(cornerRadius: 12, style: .continuous).strokeBorder(Color.white.opacity(0.12), lineWidth: 1))
        }
        .disabled(appState.isLoadingRom)
    }
}
