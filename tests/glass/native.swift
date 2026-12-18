import AppKit
import ScreenCaptureKit

struct Sample: Codable, Equatable {
    let id: String
    let x, y, width, height, radius: Int
    var label = ""
    var clear = false

    var rect: NSRect {
        NSRect(x: x, y: sceneHeight - y - height, width: width, height: height)
    }
}

let sceneWidth = 920
let sceneHeight = 540
let size = NSSize(width: sceneWidth, height: sceneHeight)
let themes = ["light", "dark"]
let backdrops = ["photo", "stripes", "charcoal", "paper"]
let zoomIcons = ["minus.magnifyingglass", "magnifyingglass", "plus.magnifyingglass"]
let panels = [
    Sample(id: "zoom", x: 256, y: 84, width: 108, height: 32, radius: 16),
    Sample(id: "search", x: 400, y: 82, width: 36, height: 36, radius: 18),
    Sample(id: "capsule", x: 488, y: 80, width: 160, height: 40, radius: 20, label: "Original", clear: true),
    Sample(id: "sidebar", x: 36, y: 156, width: 184, height: 348, radius: 22, label: "Library"),
    Sample(id: "popover", x: 256, y: 156, width: 260, height: 154, radius: 18, label: "Inspector"),
    Sample(id: "clear", x: 256, y: 350, width: 260, height: 154, radius: 18, label: "Inspector", clear: true),
    Sample(id: "sheet", x: 552, y: 156, width: 332, height: 348, radius: 26, label: "Details"),
]

@MainActor
func symbol(_ name: String) -> NSImage {
    NSImage(systemSymbolName: name, accessibilityDescription: name)!
}

@MainActor
final class Toolbar: NSObject, NSToolbarDelegate {
    let identifier = NSToolbarItem.Identifier("Zoom")

    func toolbarDefaultItemIdentifiers(_ toolbar: NSToolbar) -> [NSToolbarItem.Identifier] {
        [.flexibleSpace, identifier]
    }

    func toolbarAllowedItemIdentifiers(_ toolbar: NSToolbar) -> [NSToolbarItem.Identifier] {
        toolbarDefaultItemIdentifiers(toolbar)
    }

    func toolbar(
        _ toolbar: NSToolbar, itemForItemIdentifier id: NSToolbarItem.Identifier,
        willBeInsertedIntoToolbar flag: Bool
    ) -> NSToolbarItem? {
        guard id == identifier else { return nil }
        let item = NSToolbarItem(itemIdentifier: id)
        item.label = "Zoom"
        item.autovalidates = false
        item.view = NSSegmentedControl(
            images: zoomIcons.map(symbol), trackingMode: .momentary, target: nil, action: nil)
        return item
    }
}

@MainActor
func panel(_ sample: Sample) -> NSView {
    let glass = NSGlassEffectView(frame: sample.rect)
    glass.cornerRadius = CGFloat(sample.radius)
    glass.style = sample.clear ? .clear : .regular
    let content = NSView(frame: glass.bounds)
    glass.contentView = content
    if sample.label.isEmpty {
        let icons = sample.id == "search" ? ["magnifyingglass"] : zoomIcons
        let w = glass.bounds.width / CGFloat(icons.count)
        for (i, name) in icons.enumerated() {
            let button = NSButton(image: symbol(name), target: nil, action: nil)
            button.isBordered = false
            button.frame = NSRect(x: CGFloat(i) * w, y: 0, width: w, height: glass.bounds.height)
            content.addSubview(button)
        }
    } else {
        let title = NSTextField(labelWithString: sample.label)
        title.font = .systemFont(ofSize: 14, weight: .semibold)
        title.alignment = .center
        title.frame = glass.bounds.insetBy(dx: 0, dy: glass.bounds.midY - 9)
        content.addSubview(title)
    }
    return glass
}

@MainActor
func background(_ name: String, photo: NSImage) -> NSImage {
    NSImage(size: size, flipped: false) { bounds in
        if name == "photo" {
            let scale = max(bounds.width / photo.size.width, bounds.height / photo.size.height)
            let rect = NSRect(x: 0, y: 0, width: photo.size.width * scale, height: photo.size.height * scale)
            photo.draw(in: rect.offsetBy(dx: bounds.midX - rect.midX, dy: bounds.midY - rect.midY))
        } else if name == "stripes" {
            let colors: [NSColor] = [.black, .white, .systemRed, .systemGreen, .systemBlue, .gray]
            for x in stride(from: 0, to: sceneWidth, by: 32) {
                colors[(x / 32) % colors.count].setFill()
                NSRect(x: x, y: 0, width: 32, height: sceneHeight).fill()
            }
            NSColor.white.setFill()
            for y in stride(from: 0, to: sceneHeight, by: 16) {
                NSRect(x: 0, y: y, width: sceneWidth, height: 2).fill()
            }
        } else {
            let level: CGFloat = name == "charcoal" ? 0.125 : 0.875
            NSColor(srgbRed: level, green: level, blue: level, alpha: 1).setFill()
            bounds.fill()
        }
        return true
    }
}

@MainActor
func capture(_ window: NSWindow, to path: URL) async throws {
    window.displayIfNeeded()
    try await Task.sleep(for: .milliseconds(450))
    guard window.isKeyWindow else { throw Failure("Keep the Glass Study window active during capture: \(path.path)") }
    let content = try await SCShareableContent.currentProcess
    guard let own = content.windows.first(where: { $0.windowID == window.windowNumber }) else {
        throw Failure("Reference window is not visible")
    }
    let config = SCStreamConfiguration()
    config.width = sceneWidth * 2
    config.height = sceneHeight * 2
    config.showsCursor = false
    config.ignoreShadowsSingleWindow = true
    config.colorSpaceName = CGColorSpace.sRGB
    let filter = SCContentFilter(desktopIndependentWindow: own)
    var previous = try pixels(await SCScreenshotManager.captureImage(contentFilter: filter, configuration: config))
    for _ in 0..<6 {
        try await Task.sleep(for: .milliseconds(250))
        guard window.isKeyWindow else { throw Failure("Reference window lost focus during capture") }
        let image = try await SCScreenshotManager.captureImage(contentFilter: filter, configuration: config)
        let current = try pixels(image)
        let stable = stride(from: 0, to: current.count, by: 32).allSatisfy { i in
            (i..<(i + 3)).allSatisfy { abs(Int(current[$0]) - Int(previous[$0])) <= 3 }
        }
        if stable {
            try writePNG(image, to: path)
            return
        }
        previous = current
    }
    throw Failure("Reference did not settle: \(path.path)")
}

@MainActor
func reference(root: URL, photo: NSImage) async throws {
    let window = NSWindow(
        contentRect: .init(origin: .zero, size: size),
        styleMask: [.titled, .closable, .miniaturizable, .resizable, .fullSizeContentView],
        backing: .buffered, defer: false)
    window.title = "Glass Study"
    window.isReleasedWhenClosed = false
    window.toolbarStyle = .unified
    window.titlebarAppearsTransparent = true
    let delegate = Toolbar()
    let toolbar = NSToolbar(identifier: "Glass")
    toolbar.delegate = delegate
    toolbar.displayMode = .iconOnly
    window.toolbar = toolbar
    window.setFrame(.init(origin: .zero, size: size), display: true)
    window.center()
    let view = NSImageView(frame: window.contentView!.bounds)
    view.imageScaling = .scaleAxesIndependently
    window.contentView = view
    guard let item = toolbar.items.first(where: { $0.itemIdentifier == delegate.identifier }), let zoom = item.view
    else {
        throw Failure("Missing native toolbar item")
    }
    window.makeKeyAndOrderFront(nil)
    NSApp.activate()
    defer { window.orderOut(nil) }
    for _ in 0..<50 {
        if window.isKeyWindow { break }
        try await Task.sleep(for: .milliseconds(100))
    }
    guard window.isKeyWindow else { throw Failure("Glass Study could not become the active window") }
    guard window.backingScaleFactor == 2, view.bounds.size == size else {
        throw Failure("Use a 2x display with room for a \(sceneWidth)x\(sceneHeight) point window")
    }
    let encoder = JSONEncoder()
    encoder.outputFormatting = [.prettyPrinted, .sortedKeys]
    for theme in themes {
        window.appearance = NSAppearance(named: theme == "dark" ? .darkAqua : .aqua)
        for backdrop in backdrops {
            let dir = root.appendingPathComponent("\(theme)-\(backdrop)")
            try FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true)
            view.image = background(backdrop, photo: photo)
            item.isHidden = true
            try await capture(window, to: dir.appendingPathComponent("background.png"))

            let button = NSButton(title: "Done", target: nil, action: nil)
            button.bezelStyle = .glass
            button.controlSize = .large
            button.sizeToFit()
            button.setFrameOrigin(NSPoint(x: 80, y: size.height - 100 - button.frame.midY))
            let surfaces = panels.map(panel) + [button]
            for surface in surfaces { view.addSubview(surface) }
            item.isHidden = false
            try await capture(window, to: dir.appendingPathComponent("native.png"))
            guard item.isVisible else { throw Failure("Native toolbar item is hidden") }

            func measured(_ control: NSView, id: String, label: String = "") throws -> Sample {
                guard control.window === window else { throw Failure("\(id) is not in the reference window") }
                let r = control.convert(control.bounds, to: nil)
                return Sample(
                    id: id, x: Int(r.minX.rounded()), y: Int((size.height - r.maxY).rounded()),
                    width: Int(r.width.rounded()), height: Int(r.height.rounded()), radius: Int(r.height / 2),
                    label: label)
            }
            let samples =
                try [measured(zoom, id: "toolbar"), measured(button, id: "button", label: "Done")] + panels
            try encoder.encode(samples).write(to: dir.appendingPathComponent("scene.json"))
            for surface in surfaces { surface.removeFromSuperview() }
        }
    }
}
