import AppKit
import IOKit

private struct SetupInfo: Decodable {
    let version: String
    let aaxAvailable: Bool
    let aaxSigned: Bool
    let defaultAUv2: Bool
    let vst3Bytes: Int64
    let auv2Bytes: Int64
    let auv3Bytes: Int64
    let aaxBytes: Int64
}

private struct ChoiceChange: Encodable {
    let choiceIdentifier: String
    let choiceAttribute = "selected"
    let attributeSetting: Int

    init(_ identifier: String, _ selected: Bool) {
        choiceIdentifier = identifier
        attributeSetting = selected ? 1 : 0
    }
}

private enum PackageInstaller {
    static func install(_ package: URL, choices: [ChoiceChange]) throws {
        let temporary = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        try FileManager.default.createDirectory(at: temporary, withIntermediateDirectories: false,
                                                attributes: [.posixPermissions: 0o700])
        defer { try? FileManager.default.removeItem(at: temporary) }
        let choicesFile = temporary.appendingPathComponent("Choices.plist")
        let encoder = PropertyListEncoder()
        encoder.outputFormat = .xml
        try encoder.encode(choices).write(to: choicesFile, options: .atomic)

        let script = """
        on run argv
            set packagePath to quoted form of item 1 of argv
            set choicesPath to quoted form of item 2 of argv
            do shell script "/usr/sbin/installer -pkg " & packagePath & " -target / -applyChoiceChangesXML " & choicesPath with administrator privileges
        end run
        """
        let process = Process()
        let output = Pipe()
        process.executableURL = URL(fileURLWithPath: "/usr/bin/osascript")
        process.arguments = ["-e", script, package.path, choicesFile.path]
        process.standardOutput = output
        process.standardError = output
        try process.run()
        let response = String(decoding: output.fileHandleForReading.readDataToEndOfFile(), as: UTF8.self)
        process.waitUntilExit()
        if process.terminationStatus != 0 {
            let detail = response.trimmingCharacters(in: .whitespacesAndNewlines)
            let message = detail.hasSuffix("(-128)") ? "Installation was cancelled." : detail
            throw NSError(domain: "LoudnessControlSetup", code: Int(process.terminationStatus),
                          userInfo: [NSLocalizedDescriptionKey: message.isEmpty ? "macOS Installer exited before completing." : message])
        }
    }
}

private struct SetupDiskImage {
    let volumeDevice: String
    let volumeUUID: String
    let backingDevice: String
    let file: URL

    static func containing(_ app: URL) -> SetupDiskImage? {
        guard let volume = try? app.resourceValues(forKeys: [.volumeURLKey]).volume else { return nil }

        let process = Process()
        let output = Pipe()
        process.executableURL = URL(fileURLWithPath: "/usr/sbin/diskutil")
        process.arguments = ["info", "-plist", volume.path]
        process.standardOutput = output
        process.standardError = FileHandle.nullDevice
        do { try process.run() } catch { return nil }
        let data = output.fileHandleForReading.readDataToEndOfFile()
        process.waitUntilExit()
        guard process.terminationStatus == 0,
              let info = (try? PropertyListSerialization.propertyList(from: data, format: nil)) as? [String: Any],
              info["BusProtocol"] as? String == "Disk Image",
              let volumeDevice = info["DeviceIdentifier"] as? String,
              let volumeUUID = info["VolumeUUID"] as? String else { return nil }

        // An APFS image's volume sits on a synthesized disk. Find the image through its physical store.
        let stores = info["APFSPhysicalStores"] as? [[String: String]]
        let backingDevice = stores?.first?["APFSPhysicalStore"] ?? volumeDevice
        let media = IOServiceGetMatchingService(kIOMainPortDefault, IOBSDNameMatching(kIOMainPortDefault, 0, backingDevice))
        guard media != IO_OBJECT_NULL else { return nil }
        defer { IOObjectRelease(media) }
        let search = IOOptionBits(kIORegistryIterateParents | kIORegistryIterateRecursively)
        let location = IORegistryEntrySearchCFProperty(media, kIOServicePlane, "DiskImageURL" as CFString,
                                                       kCFAllocatorDefault, search) as? String
        let legacyPath = IORegistryEntrySearchCFProperty(media, kIOServicePlane, "image-path" as CFString,
                                                         kCFAllocatorDefault, search)
        let legacyFile = (legacyPath as? String) ?? (legacyPath as? Data).map { String(decoding: $0.prefix { $0 != 0 }, as: UTF8.self) }
        let image = location.flatMap { URL(string: $0) } ?? legacyFile.map { URL(fileURLWithPath: $0) }
        guard let file = image, file.isFileURL, file.pathExtension.lowercased() == "dmg" else { return nil }
        return SetupDiskImage(volumeDevice: volumeDevice, volumeUUID: volumeUUID,
                              backingDevice: backingDevice, file: file)
    }

    func cleanUpAfterExit(eject: Bool, trash: Bool) throws -> Pipe {
        // Run outside the image and wait for Setup to release the volume before trying to eject it.
        let script = """
        ObjC.import('AppKit');
        function diskutil(args) {
            const task = $.NSTask.alloc.init;
            const output = $.NSPipe.pipe;
            task.executableURL = $.NSURL.fileURLWithPath('/usr/sbin/diskutil');
            task.arguments = args;
            task.standardOutput = output;
            task.standardError = $.NSFileHandle.fileHandleWithNullDevice;
            if (!task.launchAndReturnError(null)) return null;
            const data = output.fileHandleForReading.readDataToEndOfFile;
            task.waitUntilExit;
            return task.terminationStatus === 0 ? data : null;
        }
        function recycle(path) {
            // Finder performs the move and records Put Back. Never open or stat the DMG here.
            const file = $.NSURL.fileURLWithPath(path);
            let finished = false;
            let moved = false;
            const completion = ObjC.block(['void', ['id', 'id']], (urls, error) => {
                moved = error.isNil() && !urls.isNil() && !urls.objectForKey(file).isNil();
                finished = true;
            });
            $.NSWorkspace.sharedWorkspace.recycleURLsCompletionHandler($.NSArray.arrayWithObject(file), completion);
            const deadline = Date.now() + 30000;
            while (!finished && Date.now() < deadline) {
                $.NSRunLoop.currentRunLoop.runUntilDate($.NSDate.dateWithTimeIntervalSinceNow(0.25));
            }
            return moved;
        }
        function run(args) {
            $.NSFileHandle.fileHandleWithStandardInput.readDataToEndOfFile;
            const [volume, uuid, backingDevice, path, eject, trash] = args;
            const data = diskutil(['info', '-plist', volume]);
            const info = data ? ObjC.deepUnwrap(
                $.NSPropertyListSerialization.propertyListWithDataOptionsFormatError(data, 0, null, null)) : {};
            const store = info.APFSPhysicalStores?.[0]?.APFSPhysicalStore ?? info.DeviceIdentifier;
            let message;
            if (info.VolumeUUID !== uuid || info.BusProtocol !== 'Disk Image' || store !== backingDevice) {
                message = 'Setup could no longer identify the mounted disk image. You can clean it up in Finder.';
            } else if (eject === 'yes' && !diskutil(['eject', backingDevice])) {
                message = 'The disk image could not be ejected. You can eject it in Finder.';
            } else if (trash === 'yes' && !recycle(path)) {
                message = 'The installer disk image could not be moved to the Trash.';
            }
            if (message) {
                const app = $.NSApplication.sharedApplication;
                app.setActivationPolicy($.NSApplicationActivationPolicyAccessory);
                const alert = $.NSAlert.alloc.init;
                alert.messageText = 'Installation complete';
                alert.informativeText = message;
                app.activateIgnoringOtherApps(true);
                alert.runModal;
            }
        }
        """
        let input = Pipe()
        let process = Process()
        process.executableURL = URL(fileURLWithPath: "/usr/bin/osascript")
        process.currentDirectoryURL = URL(fileURLWithPath: "/")
        process.arguments = ["-l", "JavaScript", "-e", script, volumeDevice, volumeUUID, backingDevice,
                             file.path, eject ? "yes" : "no", trash ? "yes" : "no"]
        process.standardInput = input
        try process.run()
        return input
    }
}

@MainActor
private final class SetupWindow: NSObject, NSApplicationDelegate, NSWindowDelegate {
    private let info: SetupInfo
    private let notices: String
    private let package: URL
    private let window = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 710, height: 442),
                                  styleMask: [.titled, .closable], backing: .buffered, defer: false)
    private var installing = false
    private var diskImage: SetupDiskImage?
    private var cleanupInput: Pipe?
    private let ejectImage = NSButton(checkboxWithTitle: "Auto-eject the disk image", target: nil, action: nil)
    private let trashImage = NSButton(checkboxWithTitle: "Auto-trash the disk image", target: nil, action: nil)

    private let vst3 = NSButton(checkboxWithTitle: "VST3", target: nil, action: nil)
    private let audio = NSButton(checkboxWithTitle: "Standalone app + Audio Unit", target: nil, action: nil)
    private let aax = NSButton(checkboxWithTitle: "AAX", target: nil, action: nil)
    private let format = NSPopUpButton(frame: .zero, pullsDown: false)
    private let audioPath = NSTextField(wrappingLabelWithString: "")
    private let actions = (0..<3).map { _ in NSTextField(labelWithString: "") }
    private let sizes = (0..<3).map { _ in NSTextField(labelWithString: "") }
    private weak var installButton: NSButton?

    private let vst3Directory = "/Library/Audio/Plug-Ins/VST3"
    private let auv2Directory = "/Library/Audio/Plug-Ins/Components"
    private let aaxDirectory = "/Library/Application Support/Avid/Audio/Plug-Ins"
    private let appPath = "/Applications/Loudness Control.app"

    init(info: SetupInfo, notices: String, package: URL) {
        self.info = info
        self.notices = notices
        self.package = package
        super.init()
        for button in [vst3, audio, aax] {
            button.state = .on
            button.target = self
            button.action = #selector(updateChoices)
        }
        if !info.aaxAvailable {
            aax.state = .off
            aax.isEnabled = false
        } else if !info.aaxSigned {
            aax.title = "Unsigned AAX (requires developer build)"
        }
        format.addItems(withTitles: ["AUv3", "AUv2"])
        format.selectItem(at: info.defaultAUv2 ? 1 : 0)
        format.target = self
        format.action = #selector(updateChoices)
        #if compiler(>=6.2)
        if #available(macOS 26.0, *) {
            format.borderShape = .capsule
        }
        #endif
        stylePath(audioPath)
    }

    func applicationDidFinishLaunching(_ notification: Notification) {
        window.title = "Loudness Control Setup"
        window.delegate = self
        window.isReleasedWhenClosed = false
        window.center()
        showNotices()
        window.makeKeyAndOrderFront(nil)
        NSApp.activate(ignoringOtherApps: true)
    }

    func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool { true }
    func applicationShouldTerminate(_ sender: NSApplication) -> NSApplication.TerminateReply {
        installing ? .terminateCancel : .terminateNow
    }
    func windowShouldClose(_ sender: NSWindow) -> Bool { !installing }

    private func page(_ title: String, content: NSView, footer: [NSButton]) {
        let root = NSView()
        window.contentView = root
        let heading = NSTextField(labelWithString: title)
        heading.font = .systemFont(ofSize: 23, weight: .semibold)
        let icon = NSImageView(image: NSApp.applicationIconImage)
        icon.imageScaling = .scaleProportionallyUpOrDown
        let header = NSStackView(views: [icon, heading])
        header.alignment = .centerY
        header.spacing = 12
        let buttons = NSStackView(views: footer)
        buttons.spacing = 10
        for view in [header, content, buttons] {
            view.translatesAutoresizingMaskIntoConstraints = false
            root.addSubview(view)
        }
        NSLayoutConstraint.activate([
            icon.widthAnchor.constraint(equalToConstant: 42), icon.heightAnchor.constraint(equalToConstant: 42),
            header.topAnchor.constraint(equalTo: root.topAnchor, constant: 22),
            header.leadingAnchor.constraint(equalTo: root.leadingAnchor, constant: 26),
            content.topAnchor.constraint(equalTo: header.bottomAnchor, constant: 20),
            content.leadingAnchor.constraint(equalTo: header.leadingAnchor),
            content.trailingAnchor.constraint(equalTo: root.trailingAnchor, constant: -26),
            content.bottomAnchor.constraint(equalTo: buttons.topAnchor, constant: -20),
            buttons.trailingAnchor.constraint(equalTo: content.trailingAnchor),
            buttons.bottomAnchor.constraint(equalTo: root.bottomAnchor, constant: -19),
            buttons.heightAnchor.constraint(greaterThanOrEqualToConstant: 24)
        ])
        window.defaultButtonCell = footer.last?.cell as? NSButtonCell
    }

    private func button(_ title: String, _ action: Selector) -> NSButton {
        let button = NSButton(title: title, target: self, action: action)
        #if compiler(>=6.2)
        if #available(macOS 26.0, *) {
            button.bezelStyle = .glass
        }
        #endif
        return button
    }

    @objc private func close() { window.performClose(nil) }

    @objc private func showNotices() {
        let scroll = NSTextView.scrollableTextView()
        scroll.borderType = .bezelBorder
        if let text = scroll.documentView as? NSTextView {
            text.string = notices
            text.isEditable = false
            text.isSelectable = true
            text.textContainerInset = NSSize(width: 12, height: 10)
            text.font = .monospacedSystemFont(ofSize: 12, weight: .regular)
        }
        page("License and notices", content: scroll,
             footer: [button("Cancel", #selector(close)), button("Continue", #selector(showChoices))])
    }

    private func stylePath(_ label: NSTextField) {
        label.font = .systemFont(ofSize: 11)
        label.textColor = .secondaryLabelColor
        label.maximumNumberOfLines = 2
    }

    @objc private func showChoices() {
        let headers = ["Component", "Format", "Action", "Size"].map { name in
            let label = NSTextField(labelWithString: name)
            label.font = .systemFont(ofSize: 11, weight: .semibold)
            label.textColor = .secondaryLabelColor
            return label as NSView
        }
        let vst3Path = NSTextField(labelWithString: vst3Directory)
        let aaxPath = NSTextField(labelWithString: aaxDirectory)
        stylePath(vst3Path)
        stylePath(aaxPath)
        let empty = NSGridCell.emptyContentView
        let grid = NSGridView(views: [headers,
            [vst3, empty, actions[0], sizes[0]], [vst3Path, empty, empty, empty],
            [audio, format, actions[1], sizes[1]], [audioPath, empty, empty, empty],
            [aax, empty, actions[2], sizes[2]], [aaxPath, empty, empty, empty]])
        grid.xPlacement = .leading
        grid.yPlacement = .center
        grid.rowAlignment = .firstBaseline
        grid.columnSpacing = 15
        grid.rowSpacing = 4
        grid.row(at: 0).bottomPadding = 8
        grid.row(at: 2).bottomPadding = 20
        grid.row(at: 4).bottomPadding = 20
        grid.column(at: 1).width = 86
        grid.column(at: 2).width = 123
        grid.column(at: 3).width = 84
        grid.column(at: 3).xPlacement = .trailing

        let hint = NSTextField(wrappingLabelWithString: "Use AUv2 if AUv3 fails in your host or your host does not support it. Quit your DAW before installing.")
        stylePath(hint)
        let content = NSView()
        for view in [grid, hint] {
            view.translatesAutoresizingMaskIntoConstraints = false
            content.addSubview(view)
        }
        NSLayoutConstraint.activate([
            grid.topAnchor.constraint(equalTo: content.topAnchor), grid.leadingAnchor.constraint(equalTo: content.leadingAnchor),
            grid.trailingAnchor.constraint(equalTo: content.trailingAnchor),
            hint.topAnchor.constraint(equalTo: grid.bottomAnchor, constant: 20),
            hint.leadingAnchor.constraint(equalTo: content.leadingAnchor), hint.trailingAnchor.constraint(equalTo: content.trailingAnchor)
        ])
        let install = button("Install", #selector(startInstall))
        installButton = install
        updateChoices()
        page("Choose components", content: content,
             footer: [button("Back", #selector(showNotices)), install])
    }

    private var useAUv2: Bool { format.indexOfSelectedItem == 1 }

    private func action(for path: String) -> String {
        guard FileManager.default.fileExists(atPath: path) else { return "Install" }
        if let version = Bundle(path: path)?.object(forInfoDictionaryKey: "CFBundleShortVersionString") as? String,
           version.compare(info.version, options: .numeric) == .orderedAscending {
            return "Update"
        }
        return "Replace"
    }

    @objc private func updateChoices() {
        format.isEnabled = audio.state == .on
        audioPath.stringValue = useAUv2 ? "/Applications\n\(auv2Directory)" : "/Applications"

        let installedAUv3 = FileManager.default.fileExists(atPath: "\(appPath)/Contents/PlugIns/Loudness Control.appex")
        let installedAUv2 = FileManager.default.fileExists(atPath: "\(auv2Directory)/Loudness Control.component")
        let audioAction = useAUv2 && installedAUv3 ? "Switch to AUv2" :
                          !useAUv2 && installedAUv2 ? "Switch to AUv3" : action(for: appPath)
        let options = [(vst3, action(for: "\(vst3Directory)/Loudness Control.vst3"), info.vst3Bytes),
                       (audio, audioAction, useAUv2 ? info.auv2Bytes : info.auv3Bytes),
                       (aax, action(for: "\(aaxDirectory)/Loudness Control.aaxplugin"), info.aaxBytes)]
        for (index, option) in options.enumerated() {
            let (toggle, action, size) = option
            actions[index].stringValue = !toggle.isEnabled ? "Unavailable" : toggle.state == .on ? action : "Skip"
            sizes[index].stringValue = toggle.state == .on ? ByteCountFormatter.string(fromByteCount: size, countStyle: .file) : "—"
        }
        installButton?.isEnabled = options.contains { $0.0.state == .on }
    }

    @objc private func startInstall() {
        guard !installing, installButton?.isEnabled == true else { return }
        installing = true
        window.standardWindowButton(.closeButton)?.isEnabled = false
        let progress = NSProgressIndicator()
        progress.isIndeterminate = true
        progress.style = .bar
        let content = NSStackView(views: [NSTextField(labelWithString: "macOS may ask for administrator approval."), progress])
        content.orientation = .vertical
        content.alignment = .leading
        content.spacing = 14
        progress.widthAnchor.constraint(equalToConstant: 360).isActive = true
        page("Installing Loudness Control…", content: content, footer: [])
        progress.startAnimation(nil)

        var changes = [ChoiceChange("vst3", vst3.state == .on),
                       ChoiceChange("compat", audio.state == .on && useAUv2),
                       ChoiceChange("audio", audio.state == .on)]
        if info.aaxAvailable { changes.append(ChoiceChange("aax", aax.state == .on)) }
        let requestedChanges = changes
        let payload = package
        DispatchQueue.global(qos: .userInitiated).async {
            let result = Result { try PackageInstaller.install(payload, choices: requestedChanges) }
            DispatchQueue.main.async { self.installFinished(result) }
        }
    }

    private func installFinished(_ result: Result<Void, Error>) {
        installing = false
        window.standardWindowButton(.closeButton)?.isEnabled = true
        switch result {
        case .success:
            diskImage = SetupDiskImage.containing(Bundle.main.bundleURL)
            for option in [ejectImage, trashImage] {
                option.isEnabled = diskImage != nil
                option.state = diskImage != nil ? .on : .off
            }
            let content = NSView()
            let label = NSTextField(labelWithString: "Your selected components are ready to use.")
            let options = NSStackView(views: [label, ejectImage, trashImage])
            options.orientation = .vertical
            options.alignment = .leading
            options.spacing = 8
            options.setCustomSpacing(20, after: label)
            options.translatesAutoresizingMaskIntoConstraints = false
            content.addSubview(options)
            NSLayoutConstraint.activate([options.topAnchor.constraint(equalTo: content.topAnchor),
                                         options.leadingAnchor.constraint(equalTo: content.leadingAnchor)])
            page("Installation complete", content: content, footer: [button("Done", #selector(finish))])
        case .failure(let error):
            showChoices()
            let alert = NSAlert()
            alert.messageText = "Installation did not complete"
            alert.informativeText = error.localizedDescription
            alert.alertStyle = .warning
            alert.beginSheetModal(for: window)
        }
    }

    @objc private func finish() {
        let eject = ejectImage.state == .on
        let trash = trashImage.state == .on
        if let diskImage, eject || trash {
            do {
                cleanupInput = try diskImage.cleanUpAfterExit(eject: eject, trash: trash)
            } catch {
                let alert = NSAlert()
                alert.messageText = "Disk image cleanup could not start"
                alert.informativeText = "Clear the cleanup options to close Setup, then use Finder to clean up the disk image."
                alert.beginSheetModal(for: window)
                return
            }
        }
        close()
    }
}

@main
private enum Setup {
    @MainActor static func main() {
        let application = NSApplication.shared
        application.setActivationPolicy(.regular)
        do {
            guard let resources = Bundle.main.resourceURL else { throw CocoaError(.fileNoSuchFile) }
            let info = try PropertyListDecoder().decode(SetupInfo.self,
                from: Data(contentsOf: resources.appendingPathComponent("SetupInfo.plist")))
            let notices = try String(contentsOf: resources.appendingPathComponent("LoudnessControl-Notices.txt"), encoding: .utf8)
            let package = resources.appendingPathComponent("Payload.pkg")
            guard FileManager.default.isReadableFile(atPath: package.path) else { throw CocoaError(.fileNoSuchFile) }
            let delegate = SetupWindow(info: info, notices: notices, package: package)
            application.delegate = delegate
            withExtendedLifetime(delegate) { application.run() }
        } catch {
            let alert = NSAlert()
            alert.messageText = "Setup files could not be opened"
            alert.informativeText = "Open Loudness Control Setup from a complete installer download."
            alert.alertStyle = .warning
            alert.runModal()
        }
    }
}
