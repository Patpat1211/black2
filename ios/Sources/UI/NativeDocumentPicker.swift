import UIKit
import UniformTypeIdentifiers

/// Native UIKit document picker presenter that avoids SwiftUI's duplicate `.fileImporter` bug
/// and modal sheet dismissal races. Always presents over the topmost active UIViewController
/// and uses `[UTType.item]` with `asCopy: true` so `.nds` / `.sav` files are never greyed out
/// regardless of third-party UTIs or iCloud Drive state.
final class NativeDocumentPicker: NSObject, UIDocumentPickerDelegate, UIAdaptivePresentationControllerDelegate {
    private static var activeInstance: NativeDocumentPicker?

    private let onPick: (URL) -> Void
    private let onCancel: () -> Void
    private let onError: (String) -> Void

    private init(
        onPick: @escaping (URL) -> Void,
        onCancel: @escaping () -> Void,
        onError: @escaping (String) -> Void
    ) {
        self.onPick = onPick
        self.onCancel = onCancel
        self.onError = onError
    }

    static func present(
        onPick: @escaping (URL) -> Void,
        onCancel: @escaping () -> Void = {},
        onError: @escaping (String) -> Void = { _ in }
    ) {
        DispatchQueue.main.async {
            guard let presenter = Self.topmostViewController() else {
                onError("Không tìm thấy cửa sổ hiển thị để mở ứng dụng Tệp (Files).")
                return
            }

            // Dismiss any stray already-presented document picker cleanly before presenting a new one.
            if presenter is UIDocumentPickerViewController {
                presenter.dismiss(animated: false) {
                    Self.present(onPick: onPick, onCancel: onCancel, onError: onError)
                }
                return
            }

            let coordinator = NativeDocumentPicker(onPick: onPick, onCancel: onCancel, onError: onError)
            Self.activeInstance = coordinator

            let picker = UIDocumentPickerViewController(forOpeningContentTypes: [UTType.item], asCopy: true)
            picker.delegate = coordinator
            picker.allowsMultipleSelection = false
            picker.shouldShowFileExtensions = true
            picker.modalPresentationStyle = .formSheet
            picker.presentationController?.delegate = coordinator

            presenter.present(picker, animated: true)
        }
    }

    func documentPicker(_ controller: UIDocumentPickerViewController, didPickDocumentsAt urls: [URL]) {
        let picked = urls.first
        let cbPick = onPick
        let cbCancel = onCancel
        Self.activeInstance = nil
        if let url = picked {
            cbPick(url)
        } else {
            cbCancel()
        }
    }

    func documentPickerWasCancelled(_ controller: UIDocumentPickerViewController) {
        let cbCancel = onCancel
        Self.activeInstance = nil
        cbCancel()
    }

    func presentationControllerDidDismiss(_ presentationController: UIPresentationController) {
        let cbCancel = onCancel
        Self.activeInstance = nil
        cbCancel()
    }

    private static func topmostViewController() -> UIViewController? {
        let scenes = UIApplication.shared.connectedScenes.compactMap { $0 as? UIWindowScene }
        let activeScene = scenes.first { $0.activationState == .foregroundActive }
            ?? scenes.first { $0.activationState == .foregroundInactive }
            ?? scenes.first

        guard let root = activeScene?.windows.first(where: { $0.isKeyWindow })?.rootViewController
            ?? activeScene?.windows.first?.rootViewController else {
            return nil
        }

        var top = root
        while let presented = top.presentedViewController, !presented.isBeingDismissed {
            top = presented
        }
        return top
    }
}
