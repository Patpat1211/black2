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
                    VStack(spacing: 16) {
                        // Orientation switcher (Portrait vs Landscape saved independently!)
                        Picker("Chiều màn hình", selection: $editingLandscape) {
                            Label("Dọc (Portrait)", systemImage: "iphone").tag(false)
                            Label("Ngang (Landscape)", systemImage: "iphone.landscape").tag(true)
                        }
                        .pickerStyle(.segmented)

                        // Interactive Live Mini-Preview showing exact even-split layout!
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
                                .background(
                                    LinearGradient(
                                        colors: [layoutStore.skin.accent, layoutStore.skin.secondaryAccent],
                                        startPoint: .leading,
                                        endPoint: .trailing
                                    ),
                                    in: RoundedRectangle(cornerRadius: 14, style: .continuous)
                                )
                                .foregroundStyle(.white)
                            }
                        }

                        Picker("Mục chỉnh", selection: $selectedTab) {
                            Text("Màn hình chơi").tag(0)
                            Text("Nút bấm & Rung").tag(1)
                            Text("Giao diện Skin").tag(2)
                        }
                        .pickerStyle(.segmented)

                        if selectedTab == 0 {
                            screenSettingsSection
                        } else if selectedTab == 1 {
                            buttonSettingsSection
                        } else {
                            skinSettingsSection
                        }

                        Button(role: .destructive) {
                            layoutStore.resetOrientation(isLandscape: editingLandscape)
                        } label: {
                            Label("Đặt lại bố cục \(editingLandscape ? "Ngang" : "Dọc") chia đều mặc định", systemImage: "arrow.counterclockwise")
                                .font(.subheadline.bold())
                                .frame(maxWidth: .infinity)
                                .padding(.vertical, 11)
                                .background(Color.red.opacity(0.16), in: RoundedRectangle(cornerRadius: 14, style: .continuous))
                                .foregroundStyle(.red)
                        }
                    }
                    .padding()
                }
            }
            .navigationTitle("Chỉnh Màn Hình & Nút")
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

    private var layoutPreviewCard: some View {
        let previewSize = editingLandscape ? CGSize(width: 310, height: 146) : CGSize(width: 158, height: 274)
        let previewSafe = editingLandscape
            ? UIEdgeInsets(top: 4, left: 16, bottom: 6, right: 16)
            : UIEdgeInsets(top: 10, left: 0, bottom: 10, right: 0)
        let geo = layoutStore.computeGeometry(containerSize: previewSize, safeArea: previewSafe, topBarHeight: 16)

        return LegendGlassCard(skin: layoutStore.skin, cornerRadius: 20, padding: 12) {
            VStack(spacing: 8) {
                HStack {
                    Text(editingLandscape ? "Xem trước xoay Ngang (Chia đều)" : "Xem trước màn hình Dọc")
                        .font(.caption.bold())
                        .foregroundStyle(.white.opacity(0.85))
                    Spacer()
                    Text(cfg.preset.title)
                        .font(.caption2.bold())
                        .foregroundStyle(layoutStore.skin.accent)
                        .padding(.horizontal, 8)
                        .padding(.vertical, 3)
                        .background(layoutStore.skin.accent.opacity(0.16), in: Capsule())
                }

                ZStack(alignment: .topLeading) {
                    RoundedRectangle(cornerRadius: 16, style: .continuous)
                        .fill(Color.black.opacity(0.88))
                        .overlay(
                            RoundedRectangle(cornerRadius: 16, style: .continuous)
                                .strokeBorder(Color.white.opacity(0.22), lineWidth: 1.5)
                        )

                    // Top DS Screen
                    RoundedRectangle(cornerRadius: 4)
                        .fill(layoutStore.skin.accent.opacity(0.28))
                        .overlay(
                            Text("TRÊN")
                                .font(.system(size: 8, weight: .black))
                                .foregroundStyle(.white)
                        )
                        .overlay(RoundedRectangle(cornerRadius: 4).strokeBorder(layoutStore.skin.accent, lineWidth: 1))
                        .frame(width: max(8, geo.topScreenFrame.width), height: max(8, geo.topScreenFrame.height))
                        .offset(x: geo.topScreenFrame.minX, y: geo.topScreenFrame.minY)

                    // Bottom DS Screen
                    RoundedRectangle(cornerRadius: 4)
                        .fill(layoutStore.skin.secondaryAccent.opacity(0.28))
                        .overlay(
                            Text("DƯỚI")
                                .font(.system(size: 8, weight: .black))
                                .foregroundStyle(.white)
                        )
                        .overlay(RoundedRectangle(cornerRadius: 4).strokeBorder(layoutStore.skin.secondaryAccent, lineWidth: 1))
                        .frame(width: max(8, geo.bottomScreenFrame.width), height: max(8, geo.bottomScreenFrame.height))
                        .offset(x: geo.bottomScreenFrame.minX, y: geo.bottomScreenFrame.minY)

                    // D-Pad preview dot
                    Circle()
                        .fill(Color.white.opacity(cfg.buttonOpacity * 0.45))
                        .frame(width: geo.dpadRadius * 1.4, height: geo.dpadRadius * 1.4)
                        .overlay(Text("✚").font(.system(size: 10, weight: .bold)).foregroundStyle(.white))
                        .position(geo.dpadCenter)

                    // ABXY preview dot
                    Circle()
                        .fill(Color.white.opacity(cfg.buttonOpacity * 0.45))
                        .frame(width: geo.abxyRadius * 1.4, height: geo.abxyRadius * 1.4)
                        .overlay(Text("AB").font(.system(size: 8, weight: .bold)).foregroundStyle(.white))
                        .position(geo.abxyCenter)
                }
                .frame(width: previewSize.width, height: previewSize.height)
                .clipped()
            }
            .frame(maxWidth: .infinity)
        }
    }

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
                                Image(systemName: preset.iconName)
                                    .font(.caption.bold())
                                Text(preset.title)
                                    .font(.caption.bold())
                                    .lineLimit(1)
                            }
                            .frame(maxWidth: .infinity)
                            .padding(.vertical, 10)
                            .padding(.horizontal, 8)
                            .background(
                                RoundedRectangle(cornerRadius: 12, style: .continuous)
                                    .fill(selected ? layoutStore.skin.accent.opacity(0.28) : Color.white.opacity(0.06))
                                    .overlay(
                                        RoundedRectangle(cornerRadius: 12, style: .continuous)
                                            .strokeBorder(selected ? layoutStore.skin.accent : Color.white.opacity(0.10), lineWidth: 1.2)
                                    )
                            )
                            .foregroundStyle(selected ? .white : .white.opacity(0.75))
                        }
                    }
                }

                Divider().overlay(Color.white.opacity(0.12))

                sliderRow(
                    title: "Kích thước màn hình",
                    valueText: "\(Int(cfg.screenScale * 100))%",
                    value: Binding(
                        get: { cfg.screenScale },
                        set: { v in layoutStore.updateConfig(isLandscape: editingLandscape) { $0.screenScale = v } }
                    ),
                    range: 0.70...1.18
                )

                sliderRow(
                    title: "Tỷ lệ Màn Trên / Dưới (1.0 = chia đều)",
                    valueText: String(format: "%.2fx", cfg.topToBottomRatio),
                    value: Binding(
                        get: { cfg.topToBottomRatio },
                        set: { v in layoutStore.updateConfig(isLandscape: editingLandscape) { $0.topToBottomRatio = v } }
                    ),
                    range: 0.65...1.65
                )

                sliderRow(
                    title: "Khoảng cách giữa 2 màn hình",
                    valueText: "\(Int(cfg.screenGap)) pt",
                    value: Binding(
                        get: { cfg.screenGap },
                        set: { v in layoutStore.updateConfig(isLandscape: editingLandscape) { $0.screenGap = v } }
                    ),
                    range: 0...28
                )

                sliderRow(
                    title: "Dịch vị trí màn hình lên / xuống",
                    valueText: "\(Int(cfg.screensVerticalOffset)) pt",
                    value: Binding(
                        get: { cfg.screensVerticalOffset },
                        set: { v in layoutStore.updateConfig(isLandscape: editingLandscape) { $0.screensVerticalOffset = v } }
                    ),
                    range: -70...70
                )

                Toggle("Đảo vị trí Màn Trên ↔ Màn Dưới", isOn: Binding(
                    get: { cfg.swapScreens },
                    set: { v in layoutStore.updateConfig(isLandscape: editingLandscape) { $0.swapScreens = v } }
                ))
                .tint(layoutStore.skin.accent)

                Toggle("Lọc hình Pixel sắc nét (tắt để làm mượt)", isOn: Binding(
                    get: { cfg.pixelFilterNearest },
                    set: { v in layoutStore.updateConfig(isLandscape: editingLandscape) { $0.pixelFilterNearest = v } }
                ))
                .tint(layoutStore.skin.accent)
            }
        }
    }

    private var buttonSettingsSection: some View {
        LegendGlassCard(skin: layoutStore.skin) {
            VStack(alignment: .leading, spacing: 14) {
                sliderRow(
                    title: "Kích thước nút bấm (D-Pad & ABXY)",
                    valueText: "\(Int(cfg.buttonScale * 100))%",
                    value: Binding(
                        get: { cfg.buttonScale },
                        set: { v in layoutStore.updateConfig(isLandscape: editingLandscape) { $0.buttonScale = v } }
                    ),
                    range: 0.75...1.45
                )

                sliderRow(
                    title: "Độ rõ / trong suốt nút",
                    valueText: "\(Int(cfg.buttonOpacity * 100))%",
                    value: Binding(
                        get: { cfg.buttonOpacity },
                        set: { v in layoutStore.updateConfig(isLandscape: editingLandscape) { $0.buttonOpacity = v } }
                    ),
                    range: 0.25...1.0
                )

                sliderRow(
                    title: "Khoảng cách vào lề trái / phải",
                    valueText: "\(Int(cfg.horizontalEdgeInset)) pt",
                    value: Binding(
                        get: { cfg.horizontalEdgeInset },
                        set: { v in layoutStore.updateConfig(isLandscape: editingLandscape) { $0.horizontalEdgeInset = v } }
                    ),
                    range: 4...42
                )

                sliderRow(
                    title: "Độ cao cụm tay cầm",
                    valueText: "\(Int(cfg.controlsVerticalOffset)) pt",
                    value: Binding(
                        get: { cfg.controlsVerticalOffset },
                        set: { v in layoutStore.updateConfig(isLandscape: editingLandscape) { $0.controlsVerticalOffset = v } }
                    ),
                    range: -80...55
                )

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

    private var skinSettingsSection: some View {
        LegendGlassCard(skin: layoutStore.skin) {
            VStack(alignment: .leading, spacing: 12) {
                Text("Chọn phong cách máy chơi game")
                    .font(.subheadline.bold())

                ForEach(ConsoleSkinTheme.allCases) { theme in
                    let selected = layoutStore.skin == theme
                    Button {
                        layoutStore.skin = theme
                    } label: {
                        HStack(spacing: 12) {
                            Circle()
                                .fill(LinearGradient(colors: [theme.accent, theme.secondaryAccent], startPoint: .topLeading, endPoint: .bottomTrailing))
                                .frame(width: 28, height: 28)
                                .overlay(Circle().strokeBorder(.white.opacity(0.5), lineWidth: 1))
                            VStack(alignment: .leading, spacing: 2) {
                                Text(theme.displayName)
                                    .font(.subheadline.bold())
                                    .foregroundStyle(.white)
                                Text(selected ? "Đang sử dụng" : "Nhấn để áp dụng ngay")
                                    .font(.caption2)
                                    .foregroundStyle(.white.opacity(0.65))
                            }
                            Spacer()
                            if selected {
                                Image(systemName: "checkmark.circle.fill")
                                    .foregroundStyle(theme.accent)
                            }
                        }
                        .padding(10)
                        .background(
                            RoundedRectangle(cornerRadius: 14, style: .continuous)
                                .fill(selected ? theme.accent.opacity(0.18) : Color.white.opacity(0.05))
                                .overlay(
                                    RoundedRectangle(cornerRadius: 14, style: .continuous)
                                        .strokeBorder(selected ? theme.accent : Color.white.opacity(0.08), lineWidth: 1.2)
                                )
                        )
                    }
                }
            }
        }
    }

    private func sliderRow(title: String, valueText: String, value: Binding<Double>, range: ClosedRange<Double>) -> some View {
        VStack(alignment: .leading, spacing: 4) {
            HStack {
                Text(title)
                    .font(.caption.bold())
                    .foregroundStyle(.white.opacity(0.88))
                Spacer()
                Text(valueText)
                    .font(.caption.monospaced().bold())
                    .foregroundStyle(layoutStore.skin.accent)
            }
            Slider(value: value, in: range)
                .tint(layoutStore.skin.accent)
        }
    }
}
