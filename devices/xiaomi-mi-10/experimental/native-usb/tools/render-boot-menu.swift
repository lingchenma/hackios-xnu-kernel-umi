// Build two RGB565 run-length encoded screens for the Mi 10 boot framebuffer.
import AppKit
import Foundation

let width = 540, height = 1170
let menuTimeoutSeconds = 5
let output = URL(fileURLWithPath: CommandLine.arguments[1])

func color(_ hex: Int) -> NSColor {
    NSColor(srgbRed: CGFloat(hex >> 16) / 255, green: CGFloat(hex >> 8 & 255) / 255,
            blue: CGFloat(hex & 255) / 255, alpha: 1)
}

func box(_ x: Int, _ y: Int, _ w: Int, _ h: Int) -> NSRect {
    NSMakeRect(CGFloat(x), CGFloat(height - y - h), CGFloat(w), CGFloat(h))
}

func panel(_ frame: NSRect, radius: CGFloat, fill: Int, border: Int? = nil) {
    let shape = NSBezierPath(roundedRect: frame, xRadius: radius, yRadius: radius)
    color(fill).setFill()
    shape.fill()
    if let stroke = border {
        color(stroke).setStroke()
        shape.lineWidth = 2
        shape.stroke()
    }
}

func label(_ text: String, _ frame: NSRect, _ size: CGFloat, _ weight: NSFont.Weight,
           _ ink: Int, centered: Bool = false) {
    let style = NSMutableParagraphStyle()
    style.alignment = centered ? .center : .left
    (text as NSString).draw(in: frame, withAttributes: [
        .font: NSFont.systemFont(ofSize: size, weight: weight),
        .foregroundColor: color(ink), .paragraphStyle: style
    ])
}

func render(ios: Bool) -> [UInt32] {
    let bitmap = NSBitmapImageRep(bitmapDataPlanes: nil, pixelsWide: width, pixelsHigh: height,
                                 bitsPerSample: 8, samplesPerPixel: 4, hasAlpha: true, isPlanar: false,
                                 colorSpaceName: .deviceRGB, bytesPerRow: width * 4, bitsPerPixel: 32)!
    NSGraphicsContext.saveGraphicsState()
    NSGraphicsContext.current = NSGraphicsContext(bitmapImageRep: bitmap)!
    NSGradient(starting: color(0xf0edfb), ending: color(0xf9f9fd))!
        .draw(in: box(0, 0, width, height), angle: -90)
    label("选择启动系统", box(36, 206, 468, 66), 46, .semibold, 0x222034, centered: true)
    label("Choose an operating system", box(36, 279, 468, 36), 22, .regular, 0x626075, centered: true)

    for (row, name) in ["Android", "iOS"].enumerated() {
        let y = 415 + row * 130
        let selected = (row == 1) == ios
        panel(box(36, y, 468, 108), radius: 25, fill: selected ? 0xf6f6ff : 0xfefeff,
              border: selected ? 0x6157d9 : 0xdddae6)
        panel(box(58, y + 24, 60, 60), radius: 17, fill: row == 0 ? 0xdff6e8 : 0xe6e9fc)
        if row == 0 {
            let head = NSBezierPath()
            head.appendArc(withCenter: NSPoint(x: 88, y: height - y - 64), radius: 19,
                           startAngle: 0, endAngle: 180)
            head.close()
            color(0x258354).setFill()
            head.fill()
            let antenna = NSBezierPath()
            for side in [-1, 1] {
                antenna.move(to: NSPoint(x: 88 + side*10, y: height-y-50))
                antenna.line(to: NSPoint(x: 88 + side*15, y: height-y-41))
                color(0xdff6e8).setFill()
                NSBezierPath(ovalIn: box(86+side*9, y+54, 4, 4)).fill()
            }
            color(0x258354).setStroke()
            antenna.lineWidth = 2
            antenna.stroke()
        } else {
            label("iOS", box(58, y+37, 60, 38), 24, .semibold, 0x4b54a6, centered: true)
        }
        label(name, box(140, y+18, 235, 42), 32, .semibold, 0x282636)
        label(row == 0 ? "MIUI 14" : "iOS 16.5", box(141, y+61, 235, 35), 20, .regular, 0x666378)
        if selected {
            let tick = NSBezierPath()
            tick.move(to: NSPoint(x: 447, y: height-y-55))
            tick.line(to: NSPoint(x: 454, y: height-y-62))
            tick.line(to: NSPoint(x: 469, y: height-y-45))
            color(0x564bd5).setStroke()
            tick.lineWidth = 4
            tick.lineCapStyle = .round
            tick.lineJoinStyle = .round
            tick.stroke()
        }
    }
    panel(box(36, 876, 468, 72), radius: 22, fill: 0x5148cf)
    label(ios ? "启动 iOS" : "启动 Android", box(36, 893, 468, 44), 27, .semibold, 0xffffff, centered: true)
    label("音量＋／－切换  ·  电源键确认", box(30, 975, 480, 38), 21, .medium, 0x504d62, centered: true)
    label("停留 \(menuTimeoutSeconds) 秒后自动启动所选系统", box(30, 1016, 480, 33), 17, .regular, 0x6a667a, centered: true)
    NSGraphicsContext.restoreGraphicsState()

    let pixels = bitmap.bitmapData!
    var runs = [UInt32]()
    var length: UInt32 = 0, last: UInt32 = 0
    for i in 0..<(width*height) {
        let p = pixels + i*4
        let rgb = UInt32(p[0] >> 3) << 11 | UInt32(p[1] >> 2) << 5 | UInt32(p[2] >> 3)
        if length > 0 && (rgb != last || length == 65535) {
            runs.append(length << 16 | last)
            length = 0
        }
        last = rgb
        length += 1
    }
    runs.append(length << 16 | last)
    return runs
}

var header = "#define UMI_MENU_TIMEOUT_SECONDS \(menuTimeoutSeconds)\n"
for (name, ios) in [("android", false), ("ios", true)] {
    let values = render(ios: ios).map { String(format: "0x%08x", $0) }
    header += "static const uint32_t umi_menu_" + name + "_runs[] = {\n"
    for i in stride(from: 0, to: values.count, by: 8) {
        header += values[i..<min(i + 8, values.count)].joined(separator: ",") + ",\n"
    }
    header += "};\n"
}
try header.write(to: output, atomically: true, encoding: .utf8)
