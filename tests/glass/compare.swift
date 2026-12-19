import AppKit

private func render(cli: URL, dir: URL, theme: String, samples: [Sample]) throws {
    let session = "glass-\(ProcessInfo.processInfo.processIdentifier)"
    func run(_ args: [String]) throws {
        let process = Process()
        process.executableURL = cli
        process.arguments = ["--session", session] + args
        let output = Pipe()
        process.standardOutput = output
        try process.run()
        let log = output.fileHandleForReading.readDataToEndOfFile()
        process.waitUntilExit()
        guard process.terminationStatus == 0 else { throw Failure(String(decoding: log, as: UTF8.self)) }
    }

    var commands = [
        "wait --frames 2", "assert background.geometry.border.width == \(sceneWidth)",
        "assert background.geometry.border.height == \(sceneHeight)",
    ]
    for s in samples {
        commands.append("assert \(s.id).style.backdropShader == true")
        for (key, value) in [("x", s.x), ("y", s.y), ("width", s.width), ("height", s.height)] {
            commands.append("assert \(s.id).geometry.border.\(key) == \(value)")
        }
    }
    let script = dir.appendingPathComponent("geometry.txt")
    try commands.joined(separator: "\n").write(to: script, atomically: true, encoding: .utf8)
    try run([
        "start", "GlassComparisonApp", "--no-build", "--config", "Release", "--theme", theme,
        "--scale", "2", "--size", "\(sceneWidth)x\(sceneHeight)", "--data-dir", dir.path, "--reduced-motion",
    ])
    do {
        try run(["run", script.path])
        try run(["screenshot", "--out", dir.appendingPathComponent("loopui.png").path])
    } catch {
        try run(["stop"])
        throw error
    }
    try run(["stop"])
}

private let width = sceneWidth * 2
private let height = sceneHeight * 2
private let space = CGColorSpace(name: CGColorSpace.sRGB)!
private let format = CGImageAlphaInfo.premultipliedLast.rawValue | CGBitmapInfo.byteOrder32Big.rawValue

func writePNG(_ image: CGImage, to url: URL) throws {
    guard let data = NSBitmapImageRep(cgImage: image).representation(using: .png, properties: [:]) else {
        throw Failure("Cannot encode \(url.path)")
    }
    try data.write(to: url)
}

private func imageContext() throws -> CGContext {
    guard
        let ctx = CGContext(
            data: nil, width: width, height: height, bitsPerComponent: 8, bytesPerRow: width * 4,
            space: space, bitmapInfo: format)
    else { throw Failure("Cannot allocate \(width)x\(height) sRGB image") }
    return ctx
}

private func pixels(_ file: URL) throws -> [UInt8] {
    guard let source = CGImageSourceCreateWithURL(file as CFURL, nil),
        let image = CGImageSourceCreateImageAtIndex(source, 0, nil)
    else { throw Failure("Cannot decode \(file.path)") }
    return try pixels(image)
}

func pixels(_ image: CGImage) throws -> [UInt8] {
    guard image.width == width, image.height == height else {
        throw Failure("Expected a \(width)x\(height) sRGB image")
    }
    let ctx = try imageContext()
    guard let bytes = ctx.data else { throw Failure("Cannot read pixels") }
    ctx.draw(image, in: CGRect(x: 0, y: 0, width: width, height: height))
    return Array(UnsafeBufferPointer(start: bytes.assumingMemoryBound(to: UInt8.self), count: width * height * 4))
}

private struct Mean {
    var total = 0
    var count = 0
    mutating func add(_ rgb: Int) {
        total += rgb
        count += 3
    }
    var value: Double { Double(total) / Double(count) }
    var text: String { String(format: "%.2f", value) }
}

private func difference(_ a: [UInt8], _ b: [UInt8], _ i: Int) -> Int {
    abs(Int(a[i]) - Int(b[i])) + abs(Int(a[i + 1]) - Int(b[i + 1])) + abs(Int(a[i + 2]) - Int(b[i + 2]))
}

private func measure(_ sample: Sample, native: [UInt8], loop: [UInt8], background: [UInt8]) throws -> [Mean] {
    let w = sample.width
    let h = sample.height
    let r = Double(sample.radius)
    let x0 = sample.x * 2
    let y0 = sample.y * 2
    let margin = 12
    guard x0 >= margin, y0 >= margin, x0 + 2 * w + margin <= width, y0 + 2 * h + margin <= height else {
        throw Failure("Sample \(sample.id) falls outside the comparison image")
    }
    var body = Mean()
    var rim = Mean()
    var shadow = Mean()
    var bias = Mean()
    var referenceSignal = Mean()
    var loopSignal = Mean()
    for y in -margin..<2 * h + margin {
        for x in -margin..<2 * w + margin {
            let dx = abs(Double(x - w) + 0.5) / 2
            let dy = abs(Double(y - h) + 0.5) / 2
            let u = dx - Double(w) / 2 + r
            let v = dy - Double(h) / 2 + r
            let d = hypot(max(u, 0), max(v, 0)) + min(max(u, v), 0) - r
            if d > 6 { continue }
            if d <= -2 && dy < 11 && dx < min(Double(w) / 2 - 4, 52) { continue }
            let i = ((y0 + y) * width + x0 + x) * 4
            let error = difference(native, loop, i)
            if d > 0 {
                shadow.add(error)
                continue
            }
            referenceSignal.add(difference(native, background, i))
            loopSignal.add(difference(loop, background, i))
            if d > -2 {
                rim.add(error)
            } else {
                body.add(error)
                let red = Int(loop[i]) - Int(native[i])
                let green = Int(loop[i + 1]) - Int(native[i + 1])
                let blue = Int(loop[i + 2]) - Int(native[i + 2])
                bias.add(red + green + blue)
            }
        }
    }
    guard body.count > 0, rim.count > 0, shadow.count > 0, referenceSignal.value > 0.5, loopSignal.value > 0.5 else {
        throw Failure("Missing glass or empty mask for \(sample.id)")
    }
    return [body, rim, shadow, bias]
}

private func differenceImage(_ native: [UInt8], _ loop: [UInt8], to url: URL) throws {
    let ctx = try imageContext()
    guard let bytes = ctx.data else { throw Failure("Cannot write pixels") }
    let out = bytes.assumingMemoryBound(to: UInt8.self)
    for i in native.indices {
        out[i] = i % 4 == 3 ? 255 : UInt8(clamping: 3 * abs(Int(native[i]) - Int(loop[i])))
    }
    guard let image = ctx.makeImage() else { throw Failure("Cannot create diff") }
    try writePNG(image, to: url)
}

func compare(root: URL, cli: URL) throws {
    let metadata = try String(contentsOf: root.appendingPathComponent("reference.txt"), encoding: .utf8)
    var csv = "theme,backdrop,sample,body_mae,rim_mae,shadow_mae,body_bias\n"
    var html = """
        <!doctype html><meta charset="utf-8"><title>Glass comparison</title>
        <style>
        body {background:#17171a;color:#eee;font:15px system-ui;margin:2rem} a {color:#9cf}
        .row {display:grid;grid-template-columns:repeat(3,1fr);gap:1rem} img {width:100%}
        summary {cursor:pointer;color:#9cf} .crops {display:flex;gap:8px;overflow:auto}
        .crops div {flex:none} .crops img {width:auto;max-width:none}
        table {border-collapse:collapse;font-variant-numeric:tabular-nums} td,th {text-align:right;padding:4px 18px;border-bottom:1px solid #444}
        </style>
        <h1>Liquid Glass · macOS vs LoopUI</h1>
        <p>Reference: \(metadata). The toolbar group and Done button are native controls. Other samples use
        NSGlassEffectView (Clear for capsule and clear, Regular otherwise). <a href="scores.csv">CSV</a></p>
        <p>Mean absolute sRGB channel error (0–255). Lower is closer. Body excludes central labels and icons.
        Rim: inner 2 pt. Shadow: outer 6 pt. Bias is signed mean RGB difference (positive = LoopUI is brighter).
        Click an image for full resolution or expand a sample for 2× crops.</p>
        """
    for theme in themes {
        for backdrop in backdrops {
            let name = "\(theme)-\(backdrop)"
            let dir = root.appendingPathComponent(name)
            let samples = try JSONDecoder().decode(
                [Sample].self, from: Data(contentsOf: dir.appendingPathComponent("scene.json")))
            guard samples.prefix(2).map(\.id) == ["toolbar", "button"], samples.dropFirst(2).elementsEqual(panels) else {
                throw Failure("Sample list changed; regenerate native references")
            }
            try render(cli: cli, dir: dir, theme: theme, samples: samples)
            let native = try pixels(dir.appendingPathComponent("native.png"))
            let loop = try pixels(dir.appendingPathComponent("loopui.png"))
            let background = try pixels(dir.appendingPathComponent("background.png"))
            try differenceImage(native, loop, to: dir.appendingPathComponent("diff.png"))
            html += "<h2>\(theme.capitalized) · \(backdrop)</h2><div class='row'>"
            let columns = [("native", "AppKit"), ("loopui", "LoopUI"), ("diff", "Absolute difference ×3")]
            for (file, label) in columns {
                let path = "\(name)/\(file).png"
                html += "<div><h3>\(label)</h3><a href='\(path)'><img src='\(path)' alt='\(label)'></a></div>"
            }
            html += "</div><table><tr><th>Sample<th>Body<th>Rim<th>Shadow<th>Bias"
            for sample in samples {
                let values = try measure(sample, native: native, loop: loop, background: background).map(\.text)
                csv += ([theme, backdrop, sample.id] + values).joined(separator: ",") + "\n"
                html += "<tr><td>\(sample.id)<td>" + values.joined(separator: "<td>")
            }
            html += "</table>"
            for s in samples {
                html += "<details><summary>\(s.id) · \(s.width) × \(s.height) pt</summary><div class='crops'>"
                for (file, label) in columns {
                    html += """
                        <div><h4>\(label)</h4><div style="overflow:hidden;width:\(2*s.width+24)px;height:\(2*s.height+24)px">
                        <img src="\(name)/\(file).png" alt="\(s.id)" style="transform:translate(\(12-2*s.x)px,\(12-2*s.y)px)"></div></div>
                        """
                }
                html += "</div></details>"
            }
        }
    }
    try csv.write(to: root.appendingPathComponent("scores.csv"), atomically: true, encoding: .utf8)
    try html.write(to: root.appendingPathComponent("index.html"), atomically: true, encoding: .utf8)
    print(csv)
}
