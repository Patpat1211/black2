import SwiftUI

struct LayoutEditorSheetView: View {
    @ObservedObject var layoutStore: EmulatorLayoutStore
    @Environment(\.dismiss) private var dismiss

    @State private var editingLandscape: Bool
    @State private var selectedTab: Int = 0
    var onStartLiveDrag: (() -> Void)? = nil

    init(layoutStore: EmulatorLayoutStore, initialIsLandscape: Bool, onStartLiveDrag: (() -> Void)? = nil) {
        self.layoutStore = layoutStore
        self._editingLandscape = State(initialValue: initialIsLandscape)
        self.onStartLiveDrag = onStartLiveDrag
    }

    private var cfg: OrientationLayoutConfig {
        layoutStore.config(isLandscape: editingLandscape)
    }

    var body: some View {
        NavigationStack {
            ZStack {
                LegendBackdropView(skin: layoutStore.skin)

                ScrollView {
                    VStack(spacing: 14) {
                        Picker("Chiều màn hình", selection: $editingLandscape) {
                            Label("Dọc (Portrait)", systemImage: "iphone").tag(false)
                            Label("Ngang (Landscape)", systemImage: "iphone.landscape").tag(true)
                        }
                        .pickerStyle(.segmented)

                        layoutPreviewCard

                        if let onStartLiveDrag {
                            Button {
                                dismiss()
                                DispatchQueue.main.asyncAfter(deadline: .now() + 0.15) {
                                    onStartLiveDrag()
                                }
                            } label: {
                                HStack(spacing: 8) {
                                    Image(systemName: "hand.draw.fill")
                                    Text("Kéo-thả trực tiếp màn hình & nút trên game")
                                        .font(.subheadline.bold())
                                }
                                .frame(maxWidth: .infinity)
                                .padding(.vertical, 12)
                                .background(layoutStore.skin.accent, in: RoundedRectangle(cornerRadius: 14, style: .continuous))
                                .foregroundStyle(.black)
                            }
                        }

                        Picker("Mục chỉnh", selection: $selectedTab) {
                            Text("Style Nút & UI").tag(0)
                            Text("Màn hình").tag(1)
                            Text("Cỡ nút & Rung").tag(2)
                        }
                        .pickerStyle(.segmented)

                        if selectedTab == 0 {
                            styleAndSkinSection
                        } else if selectedTab == 1 {
                            screenSettingsSection
                        } else {
                            buttonSettingsSection
                        }

                        Button(role: .destructive) {
                            layoutStore.resetOrientation(isLandscape: editingLandscape)
                        } label: {
                            Label("Đặt lại bố cục \(editingLandscape ? "Ngang" : "Dọc") mặc định", systemImage: "arrow.counterclockwise")
                                .font(.caption.bold())
                                .frame(maxWidth: .infinity)
                                .padding(.vertical, 11)
                                .background(Color.red.opacity(0.16), in: RoundedRectangle(cornerRadius: 14, style: .continuous))
                                .foregroundStyle(.red)
                        }
                    }
                    .padding()
                }
            }
            .navigationTitle("Style Nút, UI & Màn Hình")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .navigationBarTrailing) {
                    Button("Xong") { dismiss() }
                        .font(.headline)
                        .foregroundStyle(layoutStore.skin.accent)
                }
            }
        }
    }

    // MARK: - Live Miniature Console Preview

    private var layoutPreviewCard: some View {
        let previewSize = editingLandscape ? CGSize(width: 312, height: 148) : CGSize(width: 148, height: 280)
        let previewSafe = editingLandscape
            ? UIEdgeInsets(top: 4, left: 14, bottom: 4, right: 14)
            : UIEdgeInsets(top: 12, left: 0, bottom: 8, right: 0)
        let geo = layoutStore.computeGeometry(containerSize: previewSize, safeArea: previewSafe)

        return LegendGlassCard(skin: layoutStore.skin, cornerRadius: 20, padding: 12) {
            VStack(spacing: 8) {
                HStack {
                    Text("\(layoutStore.buttonStyle.displayName) · \(layoutStore.skin.displayName)")
                        .font(.caption.bold())
                        .foregroundStyle(.white.opacity(0.9))
                    Spacer()
                    Text(cfg.preset.title)
                        .font(.caption2.bold())
                        .foregroundStyle(layoutStore.skin.accent)
                }

                ZStack(alignment: .topLeading) {
                    RoundedRectangle(cornerRadius: 16, style: .continuous)
                        .fill(Color.black)

                    // Shell faceplate preview
                    if !geo.isImmersive && layoutStore.buttonStyle.drawsConsoleShellFaceplate {
                        if !geo.deckFaceplateFrame.isEmpty {
                            Rectangle()
                                .fill(Color(layoutStore.skin.shellTopUIColor))
                                .frame(width: geo.deckFaceplateFrame.width, height: geo.deckFaceplateFrame.height)
                                .offset(x: geo.deckFaceplateFrame.minX, y: geo.deckFaceplateFrame.minY)
                        }
                        if !geo.leftWingFrame.isEmpty {
                            Rectangle()
                                .fill(Color(layoutStore.skin.shellTopUIColor))
                                .frame(width: geo.leftWingFrame.width, height: geo.leftWingFrame.height)
                                .offset(x: geo.leftWingFrame.minX, y: geo.leftWingFrame.minY)
                        }
                        if !geo.rightWingFrame.isEmpty {
                            Rectangle()
                                .fill(Color(layoutStore.skin.shellTopUIColor))
                                .frame(width: geo.rightWingFrame.width, height: geo.rightWingFrame.height)
                                .offset(x: geo.rightWingFrame.minX, y: geo.rightWingFrame.minY)
                        }
                    }

                    // Top DS Screen
                    Rectangle()
                        .fill(layoutStore.skin.accent.opacity(0.32))
                        .overlay(Text("MÀN TRÊN").font(.system(size: 7.5, weight: .black)).foregroundStyle(.white))
                        .overlay(Rectangle().strokeBorder(layoutStore.skin.accent, lineWidth: 0.8))
                        .frame(width: max(8, geo.topScreenFrame.width), height: max(8, geo.topScreenFrame.height))
                        .offset(x: geo.topScreenFrame.minX, y: geo.topScreenFrame.minY)

                    // Bottom DS Screen
                    Rectangle()
                        .fill(layoutStore.skin.secondaryAccent.opacity(0.32))
                        .overlay(Text("MÀN DƯỚI").font(.system(size: 7.5, weight: .black)).foregroundStyle(.white))
                        .overlay(Rectangle().strokeBorder(layoutStore.skin.secondaryAccent, lineWidth: 0.8))
                        .frame(width: max(8, geo.bottomScreenFrame.width), height: max(8, geo.bottomScreenFrame.height))
                        .offset(x: geo.bottomScreenFrame.minX, y: geo.bottomScreenFrame.minY)

                    // D-Pad & ABXY indicators
                    Image(systemName: "dpad.fill")
                        .font(.system(size: max(12, geo.dpadRadius * 1.1)))
                        .foregroundStyle(Color(layoutStore.skin.buttonLabelUIColor).opacity(cfg.buttonOpacity))
                        .position(geo.dpadCenter)

                    Image(systemName: "circle.grid.cross.fill")
                        .font(.system(size: max(12, geo.abxyRadius * 1.05)))
                        .foregroundStyle(layoutStore.buttonStyle == .snesColor3D ? Color.orange : Color(layoutStore.skin.buttonLabelUIColor).opacity(cfg.buttonOpacity))
                        .position(geo.abxyCenter)
                }
                .frame(width: previewSize.width, height: previewSize.height)
                .clipShape(RoundedRectangle(cornerRadius: 16, style: .continuous))
                .overlay(RoundedRectangle(cornerRadius: 16, style: .continuous).strokeBorder(Color.white.opacity(0.22), lineWidth: 1.4))
            }
            .frame(maxWidth: .infinity)
        }
    }

    // MARK: - Tab 0: 5 Button Styles & 6 Console UI Skins

    private var styleAndSkinSection: some View {
        VStack(spacing: 14) {
            LegendGlassCard(skin: layoutStore.skin) {
                VStack(alignment: .leading, spacing: 10) {
                    Text("Style Nút Bấm (5 mẫu)")
                        .font(.subheadline.bold())

                    LazyVGrid(columns: [GridItem(.flexible()), GridItem(.flexible())], spacing: 8) {
                        ForEach(ControllerButtonStyle.allCases) { style in
                            let selected = layoutStore.buttonStyle == style
                            Button {
                                layoutStore.buttonStyle = style
                            } label: {
                                HStack(spacing: 7) {
                                    Image(systemName: style.iconName)
                                        .font(.caption.bold())
                                    Text(style.displayName)
                                        .font(.caption.bold())
                                        .lineLimit(1)
                                }
                                .frame(maxWidth: .infinity)
                                .padding(.vertical, 10)
                                .padding(.horizontal, 8)
                                .background(
                                    RoundedRectangle(cornerRadius: 12, style: .continuous)
                                        .fill(selected ? layoutStore.skin.accent.opacity(0.26) : Color.white.opacity(0.06))
                                        .overlay(RoundedRectangle(cornerRadius: 12, style: .continuous).strokeBorder(selected ? layoutStore.skin.accent : Color.white.opacity(0.10), lineWidth: 1.2))
                                )
                                .foregroundStyle(selected ? .white : .white.opacity(0.76))
                            }
                        }
                    }
                }
            }

            LegendGlassCard(skin: layoutStore.skin) {
                VStack(alignment: .leading, spacing: 10) {
                    Text("Vỏ Máy & Giao Diện UI (6 màu)")
                        .font(.subheadline.bold())

                    LazyVGrid(columns: [GridItem(.flexible()), GridItem(.flexible())], spacing: 8) {
                        ForEach(ConsoleSkinTheme.allCases) { theme in
                            let selected = layoutStore.skin == theme
                            Button {
                                layoutStore.skin = theme
                            } label: {
                                HStack(spacing: 8) {
                                    Circle()
                                        .fill(LinearGradient(colors: [Color(theme.shellTopUIColor), theme.accent], startPoint: .topLeading, endPoint: .bottomTrailing))
                                        .frame(width: 22, height: 22)
                                        .overlay(Circle().strokeBorder(.white.opacity(0.55), lineWidth: 1))
                                    Text(theme.displayName)
                                        .font(.caption.bold())
                                        .foregroundStyle(.white)
                                        .lineLimit(1)
                                    Spacer(minLength: 0)
                                }
                                .padding(.horizontal, 10)
                                .padding(.vertical, 9)
                                .background(
                                    RoundedRectangle(cornerRadius: 12, style: .continuous)
                                        .fill(selected ? theme.accent.opacity(0.22) : Color.white.opacity(0.05))
                                        .overlay(RoundedRectangle(cornerRadius: 12, style: .continuous).strokeBorder(selected ? theme.accent : Color.white.opacity(0.08), lineWidth: 1.2))
                                )
                            }
                        }
                    }
                }
            }
        }
    }

    // MARK: - Tab 1: Screen Layout Settings

    private var screenSettingsSection: some View {
        LegendGlassCard(skin: layoutStore.skin) {
            VStack(alignment: .leading, spacing: 14) {
                Text("Kiểu chia màn hình nhanh")
                    .font(.subheadline.bold())

                LazyVGrid(columns: [GridItem(.flexible()), GridItem(.flexible())], spacing: 8) {
                    ForEach(ScreenArrangementPreset.allCases) { preset in
                        let selected = cfg.preset == preset
                        Button {
                            layoutStore.applyPreset(preset, isLandscape: editingLandscape)
                        } label: {
                            HStack(spacing: 6) {
                                Image(systemName: preset.iconName).font(.caption.bold())
                                Text(preset.title).font(.caption.bold()).lineLimit(1)
                            }
                            .frame(maxWidth: .infinity)
                            .padding(.vertical, 10)
                            .padding(.horizontal, 8)
                            .background(
                                RoundedRectangle(cornerRadius: 12, style: .continuous)
                                    .fill(selected ? layoutStore.skin.accent.opacity(0.26) : Color.white.opacity(0.06))
                                    .overlay(RoundedRectangle(cornerRadius: 12, style: .continuous).strokeBorder(selected ? layoutStore.skin.accent : Color.white.opacity(0.10), lineWidth: 1.2))
                            )
                            .foregroundStyle(selected ? .white : .white.opacity(0.76))
                        }
                    }
                }

                Divider().overlay(Color.white.opacity(0.12))

                sliderRow(title: "Phóng to / Thu nhỏ màn hình", valueText: "\(Int(cfg.screenScale * 100))%",
                          value: Binding(get: { cfg.screenScale }, set: { v in layoutStore.updateConfig(isLandscape: editingLandscape) { $0.screenScale = v } }),
                          range: 0.78...1.12)

                sliderRow(title: "Tỷ lệ Màn Trên / Dưới (1.0 = bằng nhau)", valueText: String(format: "%.2fx", cfg.topToBottomRatio),
                          value: Binding(get: { cfg.topToBottomRatio }, set: { v in layoutStore.updateConfig(isLandscape: editingLandscape) { $0.topToBottomRatio = v } }),
                          range: 0.75...1.35)

                sliderRow(title: "Khe bản lề giữa 2 màn", valueText: "\(Int(cfg.screenGap)) pt",
                          value: Binding(get: { cfg.screenGap }, set: { v in layoutStore.updateConfig(isLandscape: editingLandscape) { $0.screenGap = v } }),
                          range: 0...20)

                sliderRow(title: "Dịch màn hình lên / xuống", valueText: "\(Int(cfg.screensVerticalOffset)) pt",
                          value: Binding(get: { cfg.screensVerticalOffset }, set: { v in layoutStore.updateConfig(isLandscape: editingLandscape) { $0.screensVerticalOffset = v } }),
                          range: -60...60)

                Toggle("Đảo vị trí Màn Trên ↔ Màn Dưới", isOn: Binding(
                    get: { cfg.swapScreens },
                    set: { v in layoutStore.updateConfig(isLandscape: editingLandscape) { $0.swapScreens = v } }
                )).tint(layoutStore.skin.accent)

                Toggle("Lọc hình Pixel sắc nét (tắt để làm mượt)", isOn: Binding(
                    get: { cfg.pixelFilterNearest },
                    set: { v in layoutStore.updateConfig(isLandscape: editingLandscape) { $0.pixelFilterNearest = v } }
                )).tint(layoutStore.skin.accent)
            }
        }
    }

    // MARK: - Tab 2: Button Size, Opacity & Haptics

    private var buttonSettingsSection: some View {
        LegendGlassCard(skin: layoutStore.skin) {
            VStack(alignment: .leading, spacing: 14) {
                sliderRow(title: "Kích thước nút bấm (D-Pad & ABXY)", valueText: "\(Int(cfg.buttonScale * 100))%",
                          value: Binding(get: { cfg.buttonScale }, set: { v in layoutStore.updateConfig(isLandscape: editingLandscape) { $0.buttonScale = v } }),
                          range: 0.80...1.35)

                sliderRow(title: "Độ rõ / trong suốt nút", valueText: "\(Int(cfg.buttonOpacity * 100))%",
                          value: Binding(get: { cfg.buttonOpacity }, set: { v in layoutStore.updateConfig(isLandscape: editingLandscape) { $0.buttonOpacity = v } }),
                          range: 0.30...1.0)

                sliderRow(title: "Khoảng cách lề trái / phải", valueText: "\(Int(cfg.horizontalEdgeInset)) pt",
                          value: Binding(get: { cfg.horizontalEdgeInset }, set: { v in layoutStore.updateConfig(isLandscape: editingLandscape) { $0.horizontalEdgeInset = v } }),
                          range: 6...36)

                sliderRow(title: "Độ cao cụm tay cầm", valueText: "\(Int(cfg.controlsVerticalOffset)) pt",
                          value: Binding(get: { cfg.controlsVerticalOffset }, set: { v in layoutStore.updateConfig(isLandscape: editingLandscape) { $0.controlsVerticalOffset = v } }),
                          range: -60...40)

                Divider().overlay(Color.white.opacity(0.12))

                Toggle("Rung phản hồi khi nhấn nút (Haptics)", isOn: $layoutStore.hapticsEnabled)
                    .tint(layoutStore.skin.accent)

                if layoutStore.hapticsEnabled {
                    Picker("Độ rung", selection: $layoutStore.hapticStrength) {
                        Text("Nhẹ").tag(0)
                        Text("Vừa").tag(1)
                        Text("Mạnh").tag(2)
                    }
                    .pickerStyle(.segmented)
                }
            }
        }
    }

    private func sliderRow(title: String, valueText: String, value: Binding<Double>, range: ClosedRange<Double>) -> some View {
        VStack(alignment: .leading, spacing: 4) {
            HStack {
                Text(title).font(.caption.bold()).foregroundStyle(.white.opacity(0.88))
                Spacer()
                Text(valueText).font(.caption.monospaced().bold()).foregroundStyle(layoutStore.skin.accent)
            }
            Slider(value: value, in: range).tint(layoutStore.skin.accent)
        }
    }
}
