// Shows the scene: the picture or the lyrics, then the orchestra, the cantor and
// the tandas under it or above it, with the proportions of ../web/index.html. Everything is a
// Core Animation layer, so the fade and the scrolling cost nothing here.

import AppKit

/// Where to break lyrics into two columns, as in ../core/lyrics.cpp.
func columnBreak(_ lines: [String]) -> Int {
    let half = (lines.count + 1) / 2
    for away in 0...(lines.count / 8 + 1) {
        if half + away < lines.count && lines[half + away].isEmpty { return half + away }
        if half > away && half - away < lines.count && lines[half - away].isEmpty { return half - away }
    }
    return half
}

private func color(_ rgb: Int) -> NSColor {
    NSColor(srgbRed: CGFloat(rgb >> 16) / 255, green: CGFloat(rgb >> 8 & 255) / 255, blue: CGFloat(rgb & 255) / 255, alpha: 1)
}
private let bright = color(0xffffff), soft = color(0xd8d0c0), dim = color(0x8a8478), accent = color(0xffc850)

final class Stage: NSView {
    private var state: State?
    private var picture: CGImage?
    private var message = ""
    private var scene = CALayer()
    private var scroller: CALayer?        // clips the lyrics that scroll
    private var scrollBy: CGFloat = 0
    private var laidOut = NSSize.zero

    override init(frame: NSRect) {
        super.init(frame: frame)
        layer = CALayer()
        layer!.backgroundColor = .black
        wantsLayer = true
    }
    required init?(coder: NSCoder) { fatalError() }

    /// Takes the keys and clicks here, as the window would keep some for itself.
    weak var controller: NSResponder?
    override var acceptsFirstResponder: Bool { true }
    override func keyDown(with event: NSEvent) { controller?.keyDown(with: event) }
    override func mouseDown(with event: NSEvent) {}
    override func mouseUp(with event: NSEvent) { controller?.mouseUp(with: event) }

    // --- what to show

    func show(_ s: State, picture data: Data?) {
        let same = message.isEmpty && state?.sameScene(as: s) == true
        state = s
        if same { return scroll() }       // paused, resumed or sought
        message = ""
        picture = s.lyrics.isEmpty ? data.flatMap(decode) : nil
        rebuild(fade: true)
    }

    /// Instead of a scene, while there is none.
    func show(message text: String) {
        guard text != message else { return }
        message = text
        rebuild(fade: true)
    }

    private func decode(_ data: Data) -> CGImage? {
        // No larger than any screen, and any texture, can take.
        let options = [kCGImageSourceCreateThumbnailFromImageAlways: true, kCGImageSourceCreateThumbnailWithTransform: true,
                       kCGImageSourceThumbnailMaxPixelSize: 4096] as CFDictionary
        return CGImageSourceCreateWithData(data as CFData, nil).flatMap { CGImageSourceCreateThumbnailAtIndex($0, 0, options) }
    }

    override func layout() {
        super.layout()
        if bounds.size != laidOut { rebuild(fade: false) }
    }

    override func viewDidChangeBackingProperties() {
        super.viewDidChangeBackingProperties()
        rebuild(fade: false)
    }

    // --- drawing; y grows upwards

    private func rebuild(fade: Bool) {
        CATransaction.begin()
        CATransaction.setDisableActions(true)
        let old = layer!.sublayers ?? []
        laidOut = bounds.size
        scroller = nil
        scene = CALayer()
        scene.frame = bounds
        scene.backgroundColor = .black
        if bounds.width > 1 && bounds.height > 1 { build() }
        layer!.addSublayer(scene)
        if fade {
            CATransaction.setCompletionBlock { old.forEach { $0.removeFromSuperlayer() } }
            let a = CABasicAnimation(keyPath: "opacity")
            a.fromValue = 0
            a.duration = 0.7
            a.timingFunction = CAMediaTimingFunction(name: .easeInEaseOut)
            scene.add(a, forKey: nil)
        } else {
            old.forEach { $0.removeFromSuperlayer() }
        }
        CATransaction.commit()
        scroll()
    }

    private func build() {
        let unit = min(bounds.width, bounds.height) / 100
        if !message.isEmpty {
            _ = line(message, 4 * unit, dim, bottom: bounds.midY - 3 * unit)
            return
        }
        guard let s = state else { return }
        var y = 2 * unit
        if !s.lyrics.isEmpty {
            // One line for the names, to leave the room to the lyrics.
            y = tandas(s.tandas, 4 * unit, bottom: y)
            y = line(s.cantor.isEmpty ? s.orchestra : s.orchestra + " \u{b7} " + s.cantor, 5 * unit, bright, bottom: y)
        } else {
            y = tandas(s.tandas, 5 * unit, bottom: y)
            y = line(s.cantor, 5.5 * unit, soft, bottom: y)
            y = line(s.orchestra, 8 * unit, bright, bottom: y)
        }
        // From here on y is the height the text takes, with its margin.
        if s.textOnTop {
            let up = (bounds.height - 2 * unit - y).rounded()
            for l in scene.sublayers ?? [] { l.frame.origin.y += up }
        }
        y += (s.lyrics.isEmpty ? 1.5 : 2) * unit
        let room = NSRect(x: 3 * unit, y: s.textOnTop ? 3 * unit : y, width: bounds.width - 6 * unit, height: bounds.height - 3 * unit - y)
        guard room.width > 1, room.height > 1 else { return }
        if !s.lyrics.isEmpty {
            lyrics(s.lyrics.components(separatedBy: "\n"), in: room, unit: unit)
        } else if let picture = picture {
            let l = CALayer()
            l.frame = room
            l.contents = picture
            l.contentsGravity = .resizeAspect
            l.minificationFilter = .trilinear
            scene.addSublayer(l)
        }
    }

    private func georgia(_ size: CGFloat) -> NSFont { NSFont(name: "Georgia", size: size) ?? .systemFont(ofSize: size) }

    private func add(_ text: NSAttributedString, _ frame: NSRect, to parent: CALayer, centred: Bool = false) {
        let l = CATextLayer()
        l.contentsScale = window?.backingScaleFactor ?? 1
        l.string = text
        l.isWrapped = true
        l.alignmentMode = centred ? .center : .left   // it ignores the paragraph's
        l.frame = frame
        parent.addSublayer(l)
    }

    /// Centred, and smaller if it is too wide. Returns its top.
    private func line(_ text: NSAttributedString, bottom: CGFloat) -> CGFloat {
        let size = text.size(), width = ceil(size.width) + 2
        add(text, NSRect(x: ((bounds.width - width) / 2).rounded(), y: bottom.rounded(), width: width, height: ceil(size.height)), to: scene)
        return bottom + size.height
    }

    private func fitted(_ size: CGFloat, _ make: (CGFloat) -> NSAttributedString) -> NSAttributedString {
        let text = make(size), room = bounds.width * 0.94, width = text.size().width
        return width <= room ? text : make(size * room / width)
    }

    private func line(_ text: String, _ size: CGFloat, _ color: NSColor, bottom: CGFloat) -> CGFloat {
        if text.isEmpty { return bottom }
        return line(fitted(size) { NSAttributedString(string: text, attributes: [.font: georgia($0), .foregroundColor: color]) }, bottom: bottom)
    }

    private func tandas(_ letters: String, _ size: CGFloat, bottom: CGFloat) -> CGFloat {
        guard let last = letters.last else { return bottom }
        return line(fitted(size) {
            let t = NSMutableAttributedString(string: letters.dropLast().map { "\($0)\u{2002}" }.joined(),
                                              attributes: [.font: NSFont.systemFont(ofSize: $0), .foregroundColor: dim])
            t.append(NSAttributedString(string: String(last), attributes: [.font: NSFont.boldSystemFont(ofSize: $0), .foregroundColor: accent]))
            return t
        }, bottom: bottom)
    }

    // --- lyrics

    private func block(_ lines: [String], _ font: CGFloat) -> NSAttributedString {
        let p = NSMutableParagraphStyle()
        p.minimumLineHeight = font * 1.25
        p.maximumLineHeight = font * 1.25
        return NSAttributedString(string: lines.joined(separator: "\n"),
                                  attributes: [.font: georgia(font), .foregroundColor: soft, .paragraphStyle: p])
    }

    /// The largest text that fits, in one column or two; if that is too small to
    /// read across a hall, large text that scrolls.
    private func lyrics(_ lines: [String], in room: NSRect, unit: CGFloat) {
        let end = columnBreak(lines), gap = 8 * unit, reference: CGFloat = 20
        let halves = [Array(lines[..<end]), Array(lines[end...].drop { $0.isEmpty })]
        func largest(_ columns: [[String]], _ width: CGFloat) -> CGFloat {
            columns.reduce(5.5 * unit) {
                let s = block($1, reference).size()
                return min($0, reference * 0.99 * min(room.height / s.height, width / max(s.width, 1)))
            }
        }
        let one = largest([lines], room.width)
        let two = halves.contains { $0.isEmpty } ? 0 : largest(halves, (room.width - gap) / 2)
        let font = max(one, two)

        if font >= 3 * unit {
            let columns = (two > one ? halves : [lines]).map { block($0, font) }
            let sizes = columns.map { $0.size() }
            var x = room.midX - (sizes.map(\.width).reduce(0, +) + gap * CGFloat(columns.count - 1)) / 2
            let top = room.midY + sizes.map(\.height).max()! / 2
            for (c, s) in zip(columns, sizes) {
                add(c, NSRect(x: x, y: top - s.height, width: ceil(s.width) + 2, height: ceil(s.height)), to: scene)
                x += s.width + gap
            }
            return
        }

        let clip = CALayer()
        clip.frame = room
        clip.masksToBounds = true
        // A layer a line, as one for all could be taller than a texture.
        var y = room.height
        for l in lines {
            let text = block([l.isEmpty ? " " : l], 5 * unit)
            let h = text.boundingRect(with: NSSize(width: room.width, height: .greatestFiniteMagnitude), options: .usesLineFragmentOrigin).height
            y -= h
            if !l.isEmpty { add(text, NSRect(x: 0, y: y, width: room.width, height: ceil(h)), to: clip, centred: true) }
        }
        scrollBy = max(0, -y)
        scroller = clip
        scene.addSublayer(clip)
    }

    /// Puts the lyrics where the track is, and moves them on with it. The
    /// orchestra has the first bars and the last to itself.
    private func scroll() {
        guard let clip = scroller, let s = state else { return }
        let key = "sublayerTransform.translation.y"
        let start = s.length * 0.08, end = s.length * 0.95
        let position = s.position + (s.playing ? Date().timeIntervalSince(s.received) : 0)
        let done = s.length > 0 ? min(1, max(0, (position - start) / (end - start))) : 0
        CATransaction.begin()
        CATransaction.setDisableActions(true)
        clip.removeAnimation(forKey: key)
        clip.sublayerTransform = CATransform3DMakeTranslation(0, scrollBy * done, 0)
        if s.playing && s.length > 0 && done < 1 {
            let a = CABasicAnimation(keyPath: key)
            a.fromValue = scrollBy * done
            a.toValue = scrollBy
            a.beginTime = clip.convertTime(CACurrentMediaTime(), from: nil) + max(0, start - position)
            a.duration = end - max(start, position)
            a.fillMode = .both
            a.isRemovedOnCompletion = false
            clip.add(a, forKey: key)
        }
        CATransaction.commit()
    }
}
