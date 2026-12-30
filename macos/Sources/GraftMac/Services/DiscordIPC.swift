import Foundation
import Darwin

// Accessed only on the presence worker's serial queue. Keep a single desktop
// connection open and wait for Discord to acknowledge each activity change.
nonisolated final class DiscordIPC {
    enum Status: String {
        case off = "Sharing off", waiting = "Open Discord", idle = "Connected · No activity"
        case sharing = "Sharing", error = "Discord error", connecting = "Connecting…"
    }
    private enum Failure: Error { case protocolError }
    private var fd: Int32 = -1
    private var client = ""
    private var published: Data?
    private let paths: [String]
    private var deadline = ContinuousClock.now

    init(paths: [String]? = nil) {
        let env = ProcessInfo.processInfo.environment
        let roots = ["XDG_RUNTIME_DIR", "TMPDIR", "TMP", "TEMP"].compactMap { env[$0] } + ["/tmp"]
        self.paths = paths ?? roots.flatMap { root in
            (0...9).map { URL(filePath: root).appending(path: "discord-ipc-\($0)").path }
        }
    }

    static func payload(_ activity: AgentActivity, _ options: PresenceOptions) -> [String: Any] {
        var value: [String: Any] = [
            "type": 0, "status_display_type": 2, "details": activity.agent.rawValue,
            "state": activity.details(options),
            "assets": ["large_image": activity.agent.imageURL, "large_text": activity.agent.rawValue]
        ]
        if options.showTimer { value["timestamps"] = ["start": Int(activity.started.timeIntervalSince1970)] }
        return value
    }

    func update(_ activity: AgentActivity?, options: PresenceOptions) -> Status {
        if !options.enabled { stop(); return .off }
        if client != options.applicationID { stop() }
        guard PresenceOptions.valid(options.overrideID) else { return .error }
        deadline = .now + .seconds(2)
        do {
            if fd < 0 {
                guard connectSocket() else { return .waiting }
                client = options.applicationID
                try send(0, ["v": 1, "client_id": client])
                try receive(nonce: nil)
            } else {
                var descriptor = pollfd(fd: fd, events: Int16(POLLIN), revents: 0)
                if poll(&descriptor, 1, 0) > 0 { try receive(nonce: nil, unsolicited: true) }
            }
            let value = activity.map { Self.payload($0, options) }
            let key = try value.map { try JSONSerialization.data(withJSONObject: $0, options: .sortedKeys) }
            if key != published {
                let nonce = try set(value)
                try receive(nonce: nonce)
                published = key
            }
            return activity == nil ? .idle : .sharing
        } catch {
            disconnect()
            return .error
        }
    }

    func stop() {
        if fd >= 0, published != nil { _ = try? set(nil) }
        disconnect()
    }

    private func disconnect() {
        if fd >= 0 { close(fd) }
        fd = -1
        client = ""
        published = nil
    }

    private func connectSocket() -> Bool {
        for path in paths {
            var info = stat()
            guard lstat(path, &info) == 0, info.st_uid == getuid(), info.st_mode & S_IFMT == S_IFSOCK else { continue }
            var addr = sockaddr_un()
            let bytes = Array(path.utf8) + [UInt8(0)]
            guard bytes.count <= MemoryLayout.size(ofValue: addr.sun_path) else { continue }
            addr.sun_family = sa_family_t(AF_UNIX)
            addr.sun_len = UInt8(MemoryLayout<sockaddr_un>.size)
            withUnsafeMutableBytes(of: &addr.sun_path) { $0.copyBytes(from: bytes) }
            fd = socket(AF_UNIX, SOCK_STREAM, 0)
            guard fd >= 0 else { continue }
            var one: Int32 = 1
            var timeout = timeval(tv_sec: 1, tv_usec: 0)
            setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, socklen_t(MemoryLayout.size(ofValue: one)))
            setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, socklen_t(MemoryLayout.size(ofValue: timeout)))
            let connected = withUnsafePointer(to: &addr) {
                $0.withMemoryRebound(to: sockaddr.self, capacity: 1) {
                    Darwin.connect(fd, $0, socklen_t(MemoryLayout<sockaddr_un>.size))
                }
            }
            if connected == 0 { return true }
            disconnect()
        }
        return false
    }

    private func set(_ value: [String: Any]?) throws -> String {
        let nonce = UUID().uuidString
        let args: [String: Any] = ["pid": getpid(), "activity": (value as Any?) ?? NSNull()]
        try send(1, ["cmd": "SET_ACTIVITY", "args": args, "nonce": nonce])
        return nonce
    }

    private func send(_ opcode: UInt32, _ object: [String: Any]) throws {
        let body = try JSONSerialization.data(withJSONObject: object)
        var packet = [opcode.littleEndian, UInt32(body.count).littleEndian].withUnsafeBytes { Data($0) }
        packet.append(body)
        try packet.withUnsafeBytes { buffer in
            var offset = 0
            while offset < buffer.count {
                let count = Darwin.write(fd, buffer.baseAddress!.advanced(by: offset), buffer.count - offset)
                guard count > 0 else { throw Failure.protocolError }
                offset += count
            }
        }
    }

    private func read(_ length: Int) throws -> Data {
        var data = Data(count: length)
        try data.withUnsafeMutableBytes { buffer in
            var offset = 0
            while offset < length {
                var descriptor = pollfd(fd: fd, events: Int16(POLLIN), revents: 0)
                guard ContinuousClock.now < deadline, poll(&descriptor, 1, 1000) > 0 else { throw Failure.protocolError }
                let count = Darwin.read(fd, buffer.baseAddress!.advanced(by: offset), length - offset)
                guard count > 0 else { throw Failure.protocolError }
                offset += count
            }
        }
        return data
    }

    private func receive(nonce: String?, unsolicited: Bool = false) throws {
        while true {
            let header = try read(8)
            let opcode = header.withUnsafeBytes { $0.loadUnaligned(as: UInt32.self) }
            let length = header.withUnsafeBytes { $0.loadUnaligned(fromByteOffset: 4, as: UInt32.self) }
            guard length <= 65536, opcode != 2,
                  let body = try JSONSerialization.jsonObject(with: read(Int(length))) as? [String: Any],
                  body["evt"] as? String != "ERROR" else { throw Failure.protocolError }
            if opcode == 3 { try send(4, body) }
            if unsolicited { return }
            if opcode == 1 {
                if let nonce {
                    if body["nonce"] as? String == nonce { return }
                } else if body["evt"] as? String == "READY" { return }
            }
        }
    }
}
