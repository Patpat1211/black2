import SwiftUI
import UniformTypeIdentifiers

struct LauncherView: View {
    @EnvironmentObject var appState: LegendAppState
    @EnvironmentObject var layoutStore: EmulatorLayoutStore

    @State private var showRomPicker = false
    @State private var showSavePicker = false
    @State private var showCoopLobby = false
    @State private var showLayoutEditor = false
    @State private var showFilesAndProfile = false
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
            let hPad = max(proxy.safeAreaInsets.leading, proxy.safeAreaInsets.trailing, isLandscape ? 20 : 16)

            ZStack {
                // Full-bleed darkened artwork backdrop matching selected theme
                Image(layoutStore.skin.heroImageName)
                    .resizable()
                    .scaledToFill()
                    .frame(width: proxy.size.width, height: proxy.size.height)
                    .clipped()
                    .blur(radius: 32)
                    .overlay(
                        LinearGradient(
                            colors: [
                                layoutStore.skin.bgTop.opacity(0.84),
                                layoutStore.skin.bgBottom.opacity(0.94),
                                Color.black.opacity(0.96),
                            ],
                            startPoint: .top,
                            endPoint: .bottom
                        )
                    )
                    .ignoresSafeArea()

                if isLandscape {
                    // Balanced 50/50 Landscape Console Game Hub (Switch / PS5 style!)
                    HStack(spacing: 18) {
                        heroPosterCard(height: max(220, proxy.size.height - 28), isLandscape: true)
                            .frame(maxWidth: .infinity)

                        ScrollView(showsIndicators: false) {
                            VStack(spacing: 14) {
                                playPrimaryButton
                                consoleActionDock
                                quickStyleStrip
                            }
                            .padding(.vertical, 8)
                        }
                        .frame(maxWidth: .infinity)
                    }
                    .padding(.horizontal, hPad)
                    .padding(.vertical, 10)
                } else {
                    // Ultra-clean Portrait Game Hub (Zero form clutter!)
                    ScrollView(showsIndicators: false) {
                        VStack(spacing: 18) {
                            heroPosterCard(height: min(max(proxy.size.height * 0.43, 300), 390), isLandscape: false)
                            playPrimaryButton
                            consoleActionDock
                            quickStyleStrip
                        }
                        .padding(.horizontal, hPad)
                        .padding(.top, 10)
                        .padding(.bottom, 28)
                    }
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
            .sheet(isPresented: $showFilesAndProfile) {
                romAndProfileSheet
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

    // MARK: - Cinematic Official Artwork Hero Card

    private func heroPosterCard(height: CGFloat, isLandscape: Bool) -> some View {
        ZStack(alignment: .bottomLeading) {
            Image(layoutStore.skin.heroImageName)
                .resizable()
                .scaledToFill()
                .frame(maxWidth: .infinity)
                .frame(height: height)
                .clipped()

            LinearGradient(
                colors: [
                    Color.black.opacity(0.08),
                    Color.black.opacity(0.32),
                    Color.black.opacity(0.92),
                ],
                startPoint: .top,
                endPoint: .bottom
            )

            // Top floating status chips
            VStack {
                HStack {
                    HStack(spacing: 6) {
                        Circle()
                            .fill(hasRom ? Color.green : Color.orange)
                            .frame(width: 7, height: 7)
                        Text(hasRom ? "SẴN SÀNG · 60 FPS" : "CHƯA CÓ ROM")
                            .font(.system(size: 10, weight: .black, design: .monospaced))
                            .foregroundStyle(.white)
                    }
                    .padding(.horizontal, 10)
                    .padding(.vertical, 6)
                    .background(.ultraThinMaterial, in: Capsule())

                    Spacer()

                    Button {
                        showRomPicker = true
                    } label: {
                        HStack(spacing: 5) {
                            Image(systemName: hasRom ? "arrow.triangle.2.circlepath" : "plus.circle.fill")
                                .font(.caption2.bold())
                            Text(hasRom ? "Đổi ROM" : "Chọn ROM")
                                .font(.caption2.bold())
                        }
                        .foregroundStyle(.white)
                        .padding(.horizontal, 11)
                        .padding(.vertical, 6)
                        .background(.ultraThinMaterial, in: Capsule())
                        .overlay(Capsule().strokeBorder(Color.white.opacity(0.22), lineWidth: 1))
                    }
                }
                .padding(14)
                Spacer()
            }

            // Bottom official game cover badge & clean metadata
            HStack(alignment: .bottom, spacing: 14) {
                Image("LegendLogo")
                    .resizable()
                    .scaledToFill()
                    .frame(width: isLandscape ? 60 : 72, height: isLandscape ? 60 : 72)
                    .clipShape(RoundedRectangle(cornerRadius: 16, style: .continuous))
                    .overlay(
                        RoundedRectangle(cornerRadius: 16, style: .continuous)
                            .strokeBorder(layoutStore.skin.accent.opacity(0.75), lineWidth: 1.5)
                    )
                    .shadow(color: .black.opacity(0.6), radius: 10, y: 4)

                VStack(alignment: .leading, spacing: 5) {
                    Text("POKÉMON LEGEND BLACK 2")
                        .font(.system(size: isLandscape ? 17 : 20, weight: .black, design: .rounded))
                        .foregroundStyle(.white)
                        .lineLimit(2)

                    HStack(spacing: 6) {
                        metaBadge(hasRom ? (appState.romInfo?.gameCode ?? "IREO") : "NDS", tint: layoutStore.skin.accent)
                        metaBadge(hasSave ? "SAVE 512KB" : "NEW SAVE", tint: hasSave ? .mint : .white.opacity(0.65))
                        metaBadge(appState.selectedCharacterGender == 1 ? "ROSA" : "NATE", tint: appState.selectedCharacterGender == 1 ? .pink : .cyan)
                    }
                }
                Spacer(minLength: 0)
            }
            .padding(16)
        }
        .frame(height: height)
        .clipShape(RoundedRectangle(cornerRadius: 28, style: .continuous))
        .overlay(
            RoundedRectangle(cornerRadius: 28, style: .continuous)
                .strokeBorder(
                    LinearGradient(
                        colors: [Color.white.opacity(0.28), layoutStore.skin.accent.opacity(0.38), Color.white.opacity(0.06)],
                        startPoint: .topLeading,
                        endPoint: .bottomTrailing
                    ),
                    lineWidth: 1.2
                )
        )
        .shadow(color: .black.opacity(0.55), radius: 22, y: 12)
    }

    // MARK: - Bold Primary Play Button

    private var playPrimaryButton: some View {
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
                    Text("ĐANG NẠP GAME...")
                        .font(.headline.weight(.black))
                } else if hasRom {
                    Image(systemName: "play.fill")
                        .font(.title3)
                    Text("CHƠI NGAY")
                        .font(.title3.weight(.black))
                } else {
                    Image(systemName: "folder.badge.plus")
                        .font(.title3)
                    Text("CHỌN FILE ROM (.NDS)")
                        .font(.headline.weight(.black))
                }
            }
            .foregroundStyle(.black)
            .frame(maxWidth: .infinity)
            .padding(.vertical, 16)
            .background(
                LinearGradient(
                    colors: [layoutStore.skin.accent, layoutStore.skin.accent.opacity(0.78)],
                    startPoint: .topLeading,
                    endPoint: .bottomTrailing
                ),
                in: RoundedRectangle(cornerRadius: 18, style: .continuous)
            )
            .shadow(color: layoutStore.skin.accent.opacity(0.38), radius: 16, y: 8)
        }
        .disabled(appState.isLoadingRom)
    }

    // MARK: - 3 Clean Equal Action Tiles (Zero Clutter!)

    private var consoleActionDock: some View {
        HStack(spacing: 10) {
            dockTile(icon: "person.2.wave.2.fill", title: "Co-op 2 Máy", subtitle: "iOS ↔ Android", tint: .mint) {
                showCoopLobby = true
            }
            dockTile(icon: "paintbrush.fill", title: "Style & Màn", subtitle: layoutStore.buttonStyle.shortName, tint: layoutStore.skin.accent) {
                showLayoutEditor = true
            }
            dockTile(icon: "person.crop.circle.fill", title: "Hồ Sơ & Save", subtitle: appState.trainerName.prefix(10).description, tint: .orange) {
                showFilesAndProfile = true
            }
        }
    }

    private func dockTile(icon: String, title: String, subtitle: String, tint: Color, action: @escaping () -> Void) -> some View {
        Button(action: action) {
            VStack(spacing: 8) {
                Image(systemName: icon)
                    .font(.system(size: 20, weight: .bold))
                    .foregroundStyle(tint)
                    .frame(width: 42, height: 42)
                    .background(tint.opacity(0.16), in: RoundedRectangle(cornerRadius: 13, style: .continuous))
                VStack(spacing: 2) {
                    Text(title)
                        .font(.caption.bold())
                        .foregroundStyle(.white)
                        .lineLimit(1)
                    Text(subtitle)
                        .font(.system(size: 10, weight: .medium))
                        .foregroundStyle(.white.opacity(0.58))
                        .lineLimit(1)
                }
            }
            .frame(maxWidth: .infinity)
            .padding(.vertical, 13)
            .padding(.horizontal, 6)
            .background(Color.white.opacity(0.07), in: RoundedRectangle(cornerRadius: 18, style: .continuous))
            .overlay(RoundedRectangle(cornerRadius: 18, style: .continuous).strokeBorder(Color.white.opacity(0.11), lineWidth: 1))
        }
        .buttonStyle(.plain)
    }

    // MARK: - 1-Tap Visual Skin & Button Style Bar Right on Home!

    private var quickStyleStrip: some View {
        LegendGlassCard(skin: layoutStore.skin, cornerRadius: 20, padding: 14) {
            VStack(alignment: .leading, spacing: 12) {
                HStack {
                    Text("Giao diện Vỏ Máy")
                        .font(.caption.bold())
                        .foregroundStyle(.white.opacity(0.82))
                    Spacer()
                    Text(layoutStore.skin.displayName)
                        .font(.caption2.bold())
                        .foregroundStyle(layoutStore.skin.accent)
                }

                ScrollView(.horizontal, showsIndicators: false) {
                    HStack(spacing: 8) {
                        ForEach(ConsoleSkinTheme.allCases) { theme in
                            let selected = layoutStore.skin == theme
                            Button {
                                withAnimation(.easeInOut(duration: 0.18)) {
                                    layoutStore.skin = theme
                                }
                            } label: {
                                HStack(spacing: 6) {
                                    Circle()
                                        .fill(LinearGradient(colors: [Color(theme.shellTopUIColor), theme.accent], startPoint: .topLeading, endPoint: .bottomTrailing))
                                        .frame(width: 16, height: 16)
                                        .overlay(Circle().strokeBorder(.white.opacity(0.6), lineWidth: 1))
                                    Text(theme.shortName)
                                        .font(.caption2.bold())
                                        .foregroundStyle(selected ? .white : .white.opacity(0.75))
                                }
                                .padding(.horizontal, 11)
                                .padding(.vertical, 7)
                                .background(selected ? theme.accent.opacity(0.28) : Color.white.opacity(0.06), in: Capsule())
                                .overlay(Capsule().strokeBorder(selected ? theme.accent : Color.white.opacity(0.10), lineWidth: 1.2))
                            }
                            .buttonStyle(.plain)
                        }
                    }
                }

                HStack {
                    Text("Style Nút Bấm")
                        .font(.caption.bold())
                        .foregroundStyle(.white.opacity(0.82))
                    Spacer()
                    Text(layoutStore.buttonStyle.displayName)
                        .font(.caption2.bold())
                        .foregroundStyle(layoutStore.skin.accent)
                }

                ScrollView(.horizontal, showsIndicators: false) {
                    HStack(spacing: 8) {
                        ForEach(ControllerButtonStyle.allCases) { style in
                            let selected = layoutStore.buttonStyle == style
                            Button {
                                withAnimation(.easeInOut(duration: 0.18)) {
                                    layoutStore.buttonStyle = style
                                }
                            } label: {
                                HStack(spacing: 5) {
                                    Image(systemName: style.iconName)
                                        .font(.caption2.bold())
                                    Text(style.shortName)
                                        .font(.caption2.bold())
                                }
                                .foregroundStyle(selected ? .black : .white.opacity(0.82))
                                .padding(.horizontal, 11)
                                .padding(.vertical, 7)
                                .background(selected ? layoutStore.skin.accent : Color.white.opacity(0.06), in: Capsule())
                                .overlay(Capsule().strokeBorder(selected ? layoutStore.skin.accent : Color.white.opacity(0.10), lineWidth: 1))
                            }
                            .buttonStyle(.plain)
                        }
                    }
                }
            }
        }
    }

    // MARK: - Dedicated Clean Sheet for ROM, Save (.sav), Trainer Profile & Turbo

    private var romAndProfileSheet: some View {
        NavigationStack {
            ZStack {
                LegendBackdropView(skin: layoutStore.skin)

                ScrollView {
                    VStack(spacing: 14) {
                        LegendGlassCard(skin: layoutStore.skin) {
                            VStack(alignment: .leading, spacing: 12) {
                                Text("Hồ sơ Trainer Co-op")
                                    .font(.subheadline.bold())

                                HStack(spacing: 10) {
                                    Image(systemName: "tag.fill")
                                        .font(.caption)
                                        .foregroundStyle(layoutStore.skin.accent)
                                    TextField("Nhập tên Trainer", text: $appState.trainerName)
                                        .font(.subheadline.bold())
                                        .foregroundStyle(.white)
                                        .tint(layoutStore.skin.accent)
                                }
                                .padding(.horizontal, 12)
                                .padding(.vertical, 10)
                                .background(Color.black.opacity(0.32), in: RoundedRectangle(cornerRadius: 12, style: .continuous))
                                .overlay(RoundedRectangle(cornerRadius: 12, style: .continuous).strokeBorder(Color.white.opacity(0.12), lineWidth: 1))

                                HStack(spacing: 10) {
                                    characterButton(title: "Nam (Nate)", gender: 0, tint: .cyan)
                                    characterButton(title: "Nữ (Rosa)", gender: 1, tint: .pink)
                                }

                                HStack {
                                    Text("Tốc độ Fast-Forward")
                                        .font(.caption.bold())
                                        .foregroundStyle(.white.opacity(0.8))
                                    Spacer()
                                    HStack(spacing: 6) {
                                        ForEach([1, 2, 3], id: \.self) { mult in
                                            let sel = appState.fastForwardMultiplier == mult
                                            Button("\(mult)x") { appState.fastForwardMultiplier = mult }
                                                .font(.caption.monospaced().bold())
                                                .foregroundStyle(sel ? .black : .white)
                                                .padding(.horizontal, 12)
                                                .padding(.vertical, 6)
                                                .background(sel ? layoutStore.skin.accent : Color.white.opacity(0.10), in: Capsule())
                                        }
                                    }
                                }
                            }
                        }

                        LegendGlassCard(skin: layoutStore.skin) {
                            VStack(alignment: .leading, spacing: 12) {
                                Text("Quản lý Tệp ROM (.nds) & Save (.sav)")
                                    .font(.subheadline.bold())

                                Button {
                                    showFilesAndProfile = false
                                    DispatchQueue.main.asyncAfter(deadline: .now() + 0.15) { showRomPicker = true }
                                } label: {
                                    Label(hasRom ? "Đổi file ROM (.nds) khác" : "Chọn file ROM (.nds)", systemImage: "opticaldisc.fill")
                                        .font(.subheadline.bold())
                                        .foregroundStyle(.black)
                                        .frame(maxWidth: .infinity)
                                        .padding(.vertical, 12)
                                        .background(layoutStore.skin.accent, in: RoundedRectangle(cornerRadius: 12, style: .continuous))
                                }

                                HStack(spacing: 10) {
                                    Button {
                                        showFilesAndProfile = false
                                        DispatchQueue.main.asyncAfter(deadline: .now() + 0.15) { showSavePicker = true }
                                    } label: {
                                        Label("Nhập Save", systemImage: "square.and.arrow.down")
                                            .font(.caption.bold())
                                            .foregroundStyle(.white)
                                            .frame(maxWidth: .infinity)
                                            .padding(.vertical, 11)
                                            .background(Color.white.opacity(0.10), in: RoundedRectangle(cornerRadius: 12, style: .continuous))
                                    }

                                    if hasSave {
                                        ShareLink(item: appState.saveStorageURL) {
                                            Label("Xuất Save", systemImage: "square.and.arrow.up")
                                                .font(.caption.bold())
                                                .foregroundStyle(layoutStore.skin.accent)
                                                .frame(maxWidth: .infinity)
                                                .padding(.vertical, 11)
                                                .background(layoutStore.skin.accent.opacity(0.18), in: RoundedRectangle(cornerRadius: 12, style: .continuous))
                                        }
                                    }
                                }
                            }
                        }

                        LegendGlassCard(skin: layoutStore.skin) {
                            Toggle("Vá ArenaHi RAM Co-op nâng cao (tắt mặc định để boot sạch)", isOn: $appState.applyInMemoryCoopHook)
                                .font(.caption)
                                .tint(layoutStore.skin.accent)
                        }
                    }
                    .padding()
                }
            }
            .navigationTitle("Hồ Sơ & Tệp Game")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .navigationBarTrailing) {
                    Button("Xong") { showFilesAndProfile = false }
                        .font(.headline)
                        .foregroundStyle(layoutStore.skin.accent)
                }
            }
        }
    }

    private func characterButton(title: String, gender: UInt8, tint: Color) -> some View {
        let selected = appState.selectedCharacterGender == gender
        return Button {
            appState.selectedCharacterGender = gender
            appState.syncLocalCharacterToBridge()
        } label: {
            Text(title)
                .font(.caption.bold())
                .foregroundStyle(selected ? .black : .white)
                .frame(maxWidth: .infinity)
                .padding(.vertical, 10)
                .background(selected ? tint : Color.white.opacity(0.08), in: RoundedRectangle(cornerRadius: 12, style: .continuous))
        }
        .buttonStyle(.plain)
    }

    private func metaBadge(_ text: String, tint: Color) -> some View {
        Text(text)
            .font(.system(size: 10, weight: .bold, design: .monospaced))
            .foregroundStyle(tint)
            .padding(.horizontal, 7)
            .padding(.vertical, 3)
            .background(tint.opacity(0.18), in: Capsule())
    }
}
