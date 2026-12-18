import AppKit

struct Failure: Error, CustomStringConvertible {
    let description: String
    init(_ message: String) { description = message }
}

@main
struct GlassStudy {
    @MainActor static func main() {
        let app = NSApplication.shared
        app.setActivationPolicy(CommandLine.arguments.last == "--reuse" ? .accessory : .regular)
        Task { @MainActor in
            do {
                let args = CommandLine.arguments
                guard args.count == 4 else { throw Failure("Expected output directory, CLI and photograph or --reuse") }
                let root = URL(fileURLWithPath: args[1], isDirectory: true)
                let stamp = root.appendingPathComponent("reference.txt")
                if args[3] != "--reuse" {
                    guard !NSWorkspace.shared.accessibilityDisplayShouldReduceTransparency else {
                        throw Failure("Reduce Transparency is enabled; cannot capture regular glass")
                    }
                    guard let photo = NSImage(contentsOfFile: args[3]) else { throw Failure("Cannot load \(args[3])") }
                    if FileManager.default.fileExists(atPath: stamp.path) {
                        try FileManager.default.removeItem(at: stamp)
                    }
                    try await reference(root: root, photo: photo)
                    let metadata =
                        "macOS \(ProcessInfo.processInfo.operatingSystemVersionString) · 2× sRGB · \(Date().ISO8601Format())"
                    try metadata.write(to: stamp, atomically: true, encoding: .utf8)
                } else if !FileManager.default.fileExists(atPath: stamp.path) {
                    throw Failure("No complete native reference set; run without --reuse first")
                }
                try compare(root: root, cli: URL(fileURLWithPath: args[2]))
                app.terminate(nil)
            } catch {
                FileHandle.standardError.write(Data("Glass comparison: \(error)\n".utf8))
                exit(1)
            }
        }
        app.run()
    }
}
