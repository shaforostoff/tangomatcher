// Tango Projector: shows what foobar2000 plays, full screen on the projector.

import AppKit

final class Window: NSWindow {
    override var canBecomeKey: Bool { true }     // also without a title bar
    override var canBecomeMain: Bool { true }
}

extension NSScreen {
    /// Stays the same when the displays are plugged in again.
    var id: String {
        let number = deviceDescription[NSDeviceDescriptionKey("NSScreenNumber")] as? CGDirectDisplayID ?? 0
        guard let uuid = CGDisplayCreateUUIDFromDisplayID(number)?.takeRetainedValue() else { return "" }
        return CFUUIDCreateString(nil, uuid) as String
    }
}

final class App: NSResponder, NSApplicationDelegate, NSMenuDelegate {
    let window = Window(contentRect: NSRect(x: 0, y: 0, width: 960, height: 600), styleMask: .titled, backing: .buffered, defer: false)
    let stage = Stage(frame: NSRect(x: 0, y: 0, width: 960, height: 600))
    let client = Client()
    let settings = UserDefaults.standard
    var fullScreen = false, hasScene = false, screenCount = 0
    var awake: NSObjectProtocol?
    var pointerTimer: Timer?

    var address: String {
        get { settings.string(forKey: "Address") ?? "" }
        set { settings.set(newValue, forKey: "Address"); connect() }
    }

    func applicationDidFinishLaunching(_: Notification) {
        window.title = "Tango Projector"
        window.isReleasedWhenClosed = false
        window.backgroundColor = .black
        window.contentView = stage
        stage.controller = self
        stage.menu = NSMenu()
        stage.menu!.delegate = self
        stage.addTrackingArea(NSTrackingArea(rect: .zero, options: [.mouseMoved, .activeAlways, .inVisibleRect], owner: self))
        NotificationCenter.default.addObserver(self, selector: #selector(screensChanged),
                                               name: NSApplication.didChangeScreenParametersNotification, object: nil)

        // When the connection is lost the last scene stays: the dancers need
        // not know.
        client.onState = { [self] in hasScene = true; stage.show($0, picture: $1) }
        client.onSearching = { [self] several in
            if !hasScene { stage.show(message: several ? "Several computers play music here: right click to choose one" : "Looking for foobar2000\u{2026}") }
        }
        setFullScreen(NSScreen.screens.count > 1)
        connect()
        NSApp.activate(ignoringOtherApps: true)
    }

    func applicationShouldTerminateAfterLastWindowClosed(_: NSApplication) -> Bool { true }
    func applicationSupportsSecureRestorableState(_: NSApplication) -> Bool { true }   // else a warning

    func connect() {
        if !hasScene { stage.show(message: "Looking for foobar2000\u{2026}") }
        client.start(address)
    }

    // --- displays

    /// The display chosen in the menu, else one that is not the main one, which
    /// is the first.
    var projector: NSScreen? {
        let all = NSScreen.screens, chosen = settings.string(forKey: "Display")
        return all.first { $0.id == chosen } ?? all.dropFirst().first ?? all.first
    }

    func setFullScreen(_ on: Bool) {
        screenCount = NSScreen.screens.count
        guard let main = NSScreen.screens.first, let screen = projector else { return }
        fullScreen = on
        let second = on && screen != main
        window.styleMask = on ? .borderless : [.titled, .closable, .miniaturizable, .resizable]
        // On top only on a second display, or the DJ could not reach foobar2000.
        window.level = second ? .mainMenu + 1 : .normal
        window.collectionBehavior = second ? [.canJoinAllSpaces, .stationary, .fullScreenAuxiliary] : []
        NSApp.presentationOptions = on && !second ? [.autoHideMenuBar, .autoHideDock] : []
        window.setFrame(on ? screen.frame : main.frame.insetBy(dx: main.frame.width / 4, dy: main.frame.height / 4), display: true)
        window.makeKeyAndOrderFront(nil)
        window.makeFirstResponder(stage)
        if let a = awake { ProcessInfo.processInfo.endActivity(a) }
        awake = on ? ProcessInfo.processInfo.beginActivity(options: [.userInitiated, .idleDisplaySleepDisabled], reason: "On the projector") : nil
    }

    /// The projector was plugged in or out, or changed its resolution.
    @objc func screensChanged() {
        let count = NSScreen.screens.count
        if count != screenCount { setFullScreen(count > 1) }
        else if fullScreen, let p = projector, window.frame != p.frame { setFullScreen(true) }
    }

    // --- mouse and keyboard

    @objc func toggleFullScreen() { setFullScreen(!fullScreen) }

    override func mouseUp(with event: NSEvent) { if event.clickCount == 2 { toggleFullScreen() } }

    override func keyDown(with event: NSEvent) {
        if event.charactersIgnoringModifiers?.lowercased() == "f" { toggleFullScreen() }
        else if event.keyCode == 53 { if fullScreen { setFullScreen(false) } }   // Esc
        else { super.keyDown(with: event) }
    }

    override func mouseMoved(with event: NSEvent) {
        pointerTimer?.invalidate()
        pointerTimer = Timer.scheduledTimer(withTimeInterval: 2, repeats: false) { [self] _ in
            if fullScreen && NSWindow.windowNumber(at: NSEvent.mouseLocation, belowWindowWithWindowNumber: 0) == window.windowNumber {
                NSCursor.setHiddenUntilMouseMoves(true)
            }
        }
    }

    // --- the right click menu

    func menuNeedsUpdate(_ menu: NSMenu) {
        menu.removeAllItems()
        func add(_ to: NSMenu, _ title: String, _ action: Selector?, on: Bool = false, value: String = "") {
            let i = to.addItem(withTitle: title, action: action, keyEquivalent: "")
            i.target = self
            i.state = on ? .on : .off
            i.representedObject = value
        }
        let displays = NSMenu(), from = NSMenu()
        for s in NSScreen.screens {
            let main = s == NSScreen.screens.first ? ", main" : ""
            add(displays, "\(s.localizedName) (\(Int(s.frame.width)) x \(Int(s.frame.height))\(main))", #selector(chooseDisplay), on: s == projector, value: s.id)
        }
        let found = discover(seconds: 0.4), current = address
        add(from, "Automatic", #selector(chooseAddress), on: current.isEmpty)
        for e in found { add(from, "\(e.name) (\(e.address))", #selector(chooseAddress), on: e.address == current, value: e.address) }
        from.addItem(.separator())
        let listed = current.isEmpty || found.contains { $0.address == current }
        add(from, listed ? "Address\u{2026}" : "Address: \(current)\u{2026}", #selector(askAddress), on: !listed)

        add(menu, "Full Screen (F)", #selector(toggleFullScreen), on: fullScreen)
        menu.addItem(withTitle: "Projector", action: nil, keyEquivalent: "").submenu = displays
        menu.addItem(withTitle: "Connect to", action: nil, keyEquivalent: "").submenu = from
        menu.addItem(.separator())
        menu.addItem(withTitle: "Quit", action: #selector(NSApplication.terminate), keyEquivalent: "")
    }

    @objc func chooseDisplay(_ item: NSMenuItem) {
        settings.set(item.representedObject, forKey: "Display")
        setFullScreen(true)
    }

    @objc func chooseAddress(_ item: NSMenuItem) { address = item.representedObject as? String ?? "" }

    @objc func askAddress() {
        let alert = NSAlert(), field = NSTextField(frame: NSRect(x: 0, y: 0, width: 240, height: 24))
        alert.messageText = "Address of the computer with foobar2000"
        alert.informativeText = "As Connection info in foobar2000 shows it. Empty to find it automatically."
        alert.addButton(withTitle: "OK")
        alert.addButton(withTitle: "Cancel")
        field.stringValue = address
        alert.accessoryView = field
        alert.window.initialFirstResponder = field
        NSApp.activate(ignoringOtherApps: true)
        alert.beginSheetModal(for: window) { [self] in
            if $0 == .alertFirstButtonReturn { address = field.stringValue.trimmingCharacters(in: .whitespaces) }
        }
    }
}

let app = App()
let bar = NSMenu()
let appMenu = NSMenu(), edit = NSMenu(title: "Edit")
appMenu.addItem(withTitle: "Full Screen", action: #selector(App.toggleFullScreen), keyEquivalent: "f").keyEquivalentModifierMask = [.command, .control]
appMenu.items[0].target = app
appMenu.addItem(.separator())
appMenu.addItem(withTitle: "Quit Tango Projector", action: #selector(NSApplication.terminate), keyEquivalent: "q")
// For the address: without this menu there is no Cmd+V.
edit.addItem(withTitle: "Cut", action: #selector(NSText.cut), keyEquivalent: "x")
edit.addItem(withTitle: "Copy", action: #selector(NSText.copy(_:)), keyEquivalent: "c")
edit.addItem(withTitle: "Paste", action: #selector(NSText.paste), keyEquivalent: "v")
edit.addItem(withTitle: "Select All", action: #selector(NSText.selectAll), keyEquivalent: "a")
for m in [appMenu, edit] { bar.addItem(withTitle: m.title, action: nil, keyEquivalent: "").submenu = m }

NSApplication.shared.setActivationPolicy(.regular)
NSApp.mainMenu = bar
NSApp.delegate = app
NSApp.run()
