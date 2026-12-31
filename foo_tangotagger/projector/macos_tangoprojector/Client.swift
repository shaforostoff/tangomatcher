// The connection to Tango Tagger; see ../core/protocol.h.

import Foundation

struct State {
    var orchestra = "", cantor = "", tandas = "", picture = "", lyrics = ""
    var position = 0.0, length = 0.0, playing = false, textOnTop = false
    var received = Date()   // when `position` was right

    init?(json: String) {
        guard let o = try? JSONSerialization.jsonObject(with: Data(json.utf8)) as? [String: Any] else { return nil }
        orchestra = o["orchestra"] as? String ?? ""
        cantor = o["cantor"] as? String ?? ""
        tandas = o["tandas"] as? String ?? ""
        picture = o["picture"] as? String ?? ""
        lyrics = o["lyrics"] as? String ?? ""
        position = o["position"] as? Double ?? 0
        length = o["length"] as? Double ?? 0
        playing = o["playing"] as? Bool ?? false
        textOnTop = o["text_on_top"] as? Bool ?? false
    }

    /// Looks the same, apart from where the track is.
    func sameScene(as o: State) -> Bool {
        orchestra == o.orchestra && cantor == o.cantor && tandas == o.tandas && picture == o.picture && lyrics == o.lyrics
            && textOnTop == o.textOnTop
    }
}

struct Endpoint {
    var host: String, port = 1945, name = ""
    var address: String { "\(host):\(port)" }

    init(host: String, port: Int, name: String) { self.host = host; self.port = port; self.name = name }

    /// "host", "host:port", or a link copied from the browser.
    init?(_ text: String) {
        let s = text.contains("://") ? text : "http://" + text
        guard let u = URLComponents(string: s), let h = u.host, !h.isEmpty else { return nil }
        host = h
        port = u.port ?? 1945
    }

    func url(_ path: String) -> URL? { URL(string: "http://\(address)\(path)") }
}

/// Who answers within `seconds`; only this computer if it does.
func discover(seconds: Double) -> [Endpoint] {
    let s = socket(AF_INET, SOCK_DGRAM, 0)
    guard s >= 0 else { return [] }
    defer { close(s) }
    var on: Int32 = 1
    setsockopt(s, SOL_SOCKET, SO_BROADCAST, &on, socklen_t(MemoryLayout.size(ofValue: on)))

    func ask(_ ip: in_addr) {
        var to = sockaddr_in()
        to.sin_len = UInt8(MemoryLayout<sockaddr_in>.size)
        to.sin_family = sa_family_t(AF_INET)
        to.sin_port = in_port_t(1945).bigEndian
        to.sin_addr = ip
        let query = Array("TANGOPROJECTOR?1".utf8)
        withUnsafePointer(to: &to) {
            $0.withMemoryRebound(to: sockaddr.self, capacity: 1) {
                _ = sendto(s, query, query.count, 0, $0, socklen_t(MemoryLayout<sockaddr_in>.size))
            }
        }
    }
    ask(in_addr(s_addr: UInt32(INADDR_LOOPBACK).bigEndian))
    // Each network's own broadcast address, as 255.255.255.255 leaves through
    // one network only.
    var list: UnsafeMutablePointer<ifaddrs>?
    if getifaddrs(&list) == 0 {
        for i in sequence(first: list, next: { $0?.pointee.ifa_next }) {
            guard let a = i?.pointee, a.ifa_flags & UInt32(IFF_UP) != 0, a.ifa_flags & UInt32(IFF_BROADCAST) != 0,
                  a.ifa_addr?.pointee.sa_family == sa_family_t(AF_INET), let b = a.ifa_dstaddr else { continue }
            ask(b.withMemoryRebound(to: sockaddr_in.self, capacity: 1) { $0.pointee.sin_addr })
        }
        freeifaddrs(list)
    }

    var found: [Endpoint] = []
    let end = Date(timeIntervalSinceNow: seconds)
    while true {
        let left = end.timeIntervalSinceNow
        var p = pollfd(fd: s, events: Int16(POLLIN), revents: 0)
        guard left > 0, poll(&p, 1, Int32(left * 1000) + 1) > 0 else { return found }
        var buffer = [UInt8](repeating: 0, count: 512)
        var from = sockaddr_in()
        var size = socklen_t(MemoryLayout<sockaddr_in>.size)
        let n = withUnsafeMutablePointer(to: &from) {
            $0.withMemoryRebound(to: sockaddr.self, capacity: 1) { recvfrom(s, &buffer, buffer.count, 0, $0, &size) }
        }
        guard n > 0 else { continue }
        // "TANGOPROJECTOR!1 <port> <name>"
        let parts = String(decoding: buffer[..<n], as: UTF8.self).split(separator: " ", maxSplits: 2)
        guard parts.count >= 2, parts[0] == "TANGOPROJECTOR!1", let port = UInt16(parts[1]), port > 0 else { continue }
        let e = Endpoint(host: String(cString: inet_ntoa(from.sin_addr)), port: Int(port), name: parts.count > 2 ? String(parts[2]) : "")
        if e.host == "127.0.0.1" { return [e] }
        // A computer on both cable and wifi answers twice.
        if !found.contains(where: { $0.host == e.host || ($0.name == e.name && $0.port == e.port) }) { found.append(e) }
    }
}

/// Stays connected and reports, all on the main thread.
final class Client: NSObject, URLSessionDataDelegate {
    var onState: (State, Data?) -> Void = { _, _ in }
    var onSearching: (_ several: Bool) -> Void = { _ in }

    private var session: URLSession!
    private var address = ""
    private var attempt = 0                 // anything of an older one is ignored
    private var events: URLSessionDataTask?
    private var endpoint: Endpoint?
    private var buffer = Data()
    private var latest: State?
    private var picturePath = "", picture: Data?
    private var fetching: URLSessionDataTask?

    override init() {
        super.init()
        let c = URLSessionConfiguration.ephemeral
        c.timeoutIntervalForRequest = 40    // of silence; there is a ping every 15 seconds
        c.connectionProxyDictionary = [:]
        c.urlCache = nil
        session = URLSession(configuration: c, delegate: self, delegateQueue: .main)
    }

    /// To `address`, or to whom it finds if that is empty.
    func start(_ address: String) {
        self.address = address
        connect()
    }

    private func connect() {
        attempt += 1
        let mine = attempt
        events?.cancel()
        fetching?.cancel()
        (events, fetching, latest, picturePath, picture) = (nil, nil, nil, "", nil)
        buffer.removeAll()
        if !address.isEmpty {
            if let e = Endpoint(address) { listen(to: e) } else { failed() }
            return
        }
        DispatchQueue.global().async {
            let found = discover(seconds: 1.5)
            DispatchQueue.main.async {
                guard mine == self.attempt else { return }
                if found.count == 1 { self.listen(to: found[0]) } else { self.failed(several: found.count > 1) }
            }
        }
    }

    private func failed(several: Bool = false) {
        onSearching(several)
        retry()
    }

    private func retry() {
        let mine = attempt
        DispatchQueue.main.asyncAfter(deadline: .now() + 1) { if mine == self.attempt { self.connect() } }
    }

    private func listen(to e: Endpoint) {
        guard let url = e.url("/events") else { return failed() }
        endpoint = e
        let task = session.dataTask(with: url)
        events = task
        task.resume()
        // 40 seconds would be long for a computer that is not there.
        DispatchQueue.main.asyncAfter(deadline: .now() + 5) { if task.response == nil { task.cancel() } }
    }

    func urlSession(_ session: URLSession, dataTask: URLSessionDataTask, didReceive response: URLResponse,
                    completionHandler: @escaping (URLSession.ResponseDisposition) -> Void) {
        completionHandler((response as? HTTPURLResponse)?.statusCode == 200 ? .allow : .cancel)
    }

    func urlSession(_ session: URLSession, task: URLSessionTask, didCompleteWithError error: Error?) {
        guard task === events else { return }
        failed()
    }

    func urlSession(_ session: URLSession, dataTask: URLSessionDataTask, didReceive data: Data) {
        guard dataTask === events else { return }
        buffer.append(data)
        // Several may have come at once; the last says it all.
        var news: State?
        while let end = buffer.range(of: Data("\n\n".utf8)) {
            let lines = String(decoding: buffer[..<end.lowerBound], as: UTF8.self).components(separatedBy: "\n")
            buffer.removeSubrange(..<end.upperBound)
            if lines.contains(where: { $0.hasPrefix("event: ") }) { continue }
            if let l = lines.first(where: { $0.hasPrefix("data: ") }), let s = State(json: String(l.dropFirst(6))) { news = s }
        }
        if buffer.count > 1 << 20 { dataTask.cancel() }
        if let s = news { received(s) }
    }

    private func received(_ s: State) {
        latest = s
        if s.picture == picturePath {
            if fetching == nil { onState(s, picture) }   // else when the picture is there
            return
        }
        fetching?.cancel()
        (fetching, picturePath, picture) = (nil, s.picture, nil)
        guard !s.picture.isEmpty, let url = endpoint?.url(s.picture) else { return onState(s, nil) }
        var request = URLRequest(url: url)
        request.timeoutInterval = 10
        let mine = attempt
        fetching = session.dataTask(with: request) { data, response, _ in
            guard mine == self.attempt, self.picturePath == s.picture, var now = self.latest else { return }
            self.fetching = nil
            if (response as? HTTPURLResponse)?.statusCode == 200 { self.picture = data }
            else {
                // To try again with the next message, which must not look the same.
                self.picturePath = ""
                now.picture = ""
            }
            self.onState(now, self.picture)
        }
        fetching?.resume()
    }
}
