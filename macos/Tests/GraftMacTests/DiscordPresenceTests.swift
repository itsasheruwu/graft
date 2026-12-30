import Foundation
import Testing
@testable import GraftMac

struct DiscordPresenceTests {
    let now = Date(timeIntervalSince1970: 1_800_000_000)

    @Test func preferencesAndIDs() {
        let options = PresenceOptions()
        #expect(!options.enabled && options.showTimer && options.showTask && options.priority == .latest)
        #expect(options.applicationID == "1586220786115678220")
        for value in ["", "12345678901234567", "18446744073709551615"] { #expect(PresenceOptions.valid(value)) }
        for value in ["1234567890123456", "18446744073709551616", "+12345678901234567", "00000000000000000", "not-a-token"] {
            #expect(!PresenceOptions.valid(value))
        }
    }

    @MainActor @Test func persistence() throws {
        let domain = UUID().uuidString
        let defaults = try #require(UserDefaults(suiteName: domain))
        defer { defaults.removePersistentDomain(forName: domain) }
        let service = DiscordPresence(defaults: defaults)
        service.options.showTask = false
        service.options.showTimer = false
        service.options.priority = .claude
        service.options.overrideID = "123456789012345678"
        let restored = DiscordPresence(defaults: defaults)
        #expect(restored.options == service.options)
        #expect(restored.status == .off)
    }

    @Test func detectionAndPrivacy() throws {
        for (agent, object, expected) in [
            (CodingAgent.codex, #"{"type":"response_item","payload":{"type":"custom_tool_call","name":"apply_patch","input":"SECRET"}}"#, AgentActivity.Phase.editing),
            (.codex, #"{"type":"event_msg","payload":{"type":"task_started"}}"#, .thinking),
            (.claude, #"{"type":"assistant","message":{"content":[{"type":"tool_use","name":"Read","input":"SECRET"}]}}"#, .reading),
            (.claude, #"{"type":"assistant","message":{"content":[{"type":"tool_use","name":"Grep"}]}}"#, .searching),
            (.claude, #"{"type":"assistant","message":{"content":[{"type":"tool_use","name":"SECRET"}]}}"#, .tools)
        ] {
            var active: AgentActivity?
            let line = #"{"timestamp":"\#(now.ISO8601Format())","project":"SECRET","prompt":"SECRET",\#(object.dropFirst())"#
            AgentSessions.consume(Data(line.utf8), agent: agent, now: now, activity: &active)
            let activity = try #require(active)
            #expect(activity.phase == expected)
            var options = PresenceOptions()
            let payload = DiscordIPC.payload(activity, options)
            #expect(payload["details"] as? String == agent.rawValue)
            #expect(payload["state"] as? String == expected.rawValue)
            #expect(payload["status_display_type"] as? Int == 2)
            #expect(payload["timestamps"] != nil)
            #expect((payload["assets"] as? [String: String])?["large_image"] == agent.imageURL)
            let data = try JSONSerialization.data(withJSONObject: payload)
            #expect(!String(decoding: data, as: UTF8.self).contains("SECRET"))
            options.showTimer = false
            options.showTask = false
            let hidden = DiscordIPC.payload(activity, options)
            #expect(hidden["state"] as? String == "Working on a task")
            #expect(hidden["timestamps"] == nil)
            let stops = agent == .codex
                ? ["task_complete", "turn_aborted", "turn_failed", "error"].map { #"{"type":"event_msg","payload":{"type":"\#($0)"}}"# }
                : [#"{"type":"assistant","message":{"stop_reason":"end_turn"}}"#, #"{"type":"user","message":{"content":"[Request interrupted by user]"}}"#, #"{"type":"assistant","isApiErrorMessage":true}"#]
            for stop in stops {
                active = activity
                let end = #"{"timestamp":"\#(now.ISO8601Format())",\#(stop.dropFirst())"#
                AgentSessions.consume(Data(end.utf8), agent: agent, now: now, activity: &active)
                #expect(active == nil)
            }
        }
    }

    @Test func sessionsAndPriority() throws {
        let root = FileManager.default.temporaryDirectory.appending(path: UUID().uuidString)
        defer { try? FileManager.default.removeItem(at: root) }
        var reader = AgentSessions(environment: ["CODEX_HOME": root.path, "CLAUDE_CONFIG_DIR": root.path])
        let time = Date.now
        let path = "2024/01/01" // A resumed session in an old rollout directory.
        let file = root.appending(path: "sessions/\(path)/test.jsonl")
        let other = root.appending(path: "projects/project/test.jsonl")
        for url in [file, other] { try FileManager.default.createDirectory(at: url.deletingLastPathComponent(), withIntermediateDirectories: true) }
        let codex = #"{"timestamp":"\#(time.addingTimeInterval(-2).ISO8601Format())","type":"event_msg","payload":{"type":"task_started"}}"#
        let claude = #"{"timestamp":"\#(time.ISO8601Format())","type":"user","message":{"content":"SECRET"}}"#
        try Data((codex + "\n").utf8).write(to: file)
        try Data(claude.utf8).write(to: other)
        #expect(reader.scan().count == 1)
        let handle = try FileHandle(forWritingTo: other)
        defer { try? handle.close() }
        try handle.seekToEnd()
        try handle.write(contentsOf: Data([10]))
        let activities = reader.scan()
        #expect(activities.count == 2)
        var options = PresenceOptions()
        #expect(options.choose(activities)?.agent == .claude)
        options.priority = .codex
        #expect(options.choose(activities)?.agent == .codex)
        options.priority = .claude
        #expect(options.choose(activities)?.agent == .claude)
        #expect(reader.scan(now: time.addingTimeInterval(181)).isEmpty)
    }
}

// A private Unix socket exercises the real framing and acknowledgements without
// ever contacting a user's Discord client.
extension DiscordPresenceTests {
    @Test func desktopLifecycle() async throws {
        let path = "/tmp/graft-\(UUID().uuidString)"
        let listener = socket(AF_UNIX, SOCK_STREAM, 0)
        defer { close(listener); unlink(path) }
        var address = sockaddr_un()
        address.sun_family = sa_family_t(AF_UNIX)
        address.sun_len = UInt8(MemoryLayout<sockaddr_un>.size)
        withUnsafeMutableBytes(of: &address.sun_path) { $0.copyBytes(from: Array(path.utf8) + [UInt8(0)]) }
        let bound = withUnsafePointer(to: &address) {
            $0.withMemoryRebound(to: sockaddr.self, capacity: 1) {
                Darwin.bind(listener, $0, socklen_t(MemoryLayout<sockaddr_un>.size))
            }
        }
        try #require(bound == 0 && listen(listener, 4) == 0)
        let peer = Task.detached {
            for sequence in [["Codex", "Claude Code", "clear", "Codex", "clear"], ["Claude Code", "clear"], ["reject"], ["Codex", "clear"]] {
                try Self.serve(listener, sequence)
            }
        }
        var enabled = PresenceOptions(enabled: true)
        let ipc = DiscordIPC(paths: [path])
        let codex = AgentActivity(agent: .codex, phase: .editing, started: now, updated: now)
        let claude = AgentActivity(agent: .claude, phase: .thinking, started: now, updated: now)
        #expect(ipc.update(codex, options: PresenceOptions()) == .off)
        #expect(ipc.update(codex, options: enabled) == .sharing)
        #expect(ipc.update(codex, options: enabled) == .sharing)
        #expect(ipc.update(claude, options: enabled) == .sharing)
        #expect(ipc.update(nil, options: enabled) == .idle)
        #expect(ipc.update(codex, options: enabled) == .sharing)
        #expect(ipc.update(nil, options: PresenceOptions()) == .off)
        #expect(ipc.update(claude, options: enabled) == .sharing)
        ipc.stop()
        enabled.overrideID = "12345678901234567"
        #expect(ipc.update(claude, options: enabled) == .error)
        #expect(ipc.update(codex, options: enabled) == .sharing)
        ipc.stop()
        try await peer.value
        #expect(DiscordIPC(paths: [path + "-missing"]).update(codex, options: enabled) == .waiting)
    }

    private static func serve(_ listener: Int32, _ sequence: [String]) throws {
        var descriptor = pollfd(fd: listener, events: Int16(POLLIN), revents: 0)
        try #require(poll(&descriptor, 1, 4000) > 0)
        let client = accept(listener, nil, nil)
        try #require(client >= 0)
        let handle = FileHandle(fileDescriptor: client, closeOnDealloc: true)
        var timeout = timeval(tv_sec: 3, tv_usec: 0)
        setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, &timeout, socklen_t(MemoryLayout.size(ofValue: timeout)))
        func frame(_ opcode: UInt32) throws -> [String: Any] {
            let header = handle.readData(ofLength: 8)
            try #require(header.count == 8)
            #expect(header.withUnsafeBytes { $0.loadUnaligned(as: UInt32.self) } == opcode)
            let length = header.withUnsafeBytes { $0.loadUnaligned(fromByteOffset: 4, as: UInt32.self) }
            let json = try JSONSerialization.jsonObject(with: handle.readData(ofLength: Int(length)))
            return try #require(json as? [String: Any])
        }
        func reply(_ body: [String: Any], opcode: UInt32 = 1) throws {
            let data = try JSONSerialization.data(withJSONObject: body)
            try handle.write(contentsOf: [opcode, UInt32(data.count)].withUnsafeBytes { Data($0) })
            try handle.write(contentsOf: data)
        }
        let hello = try frame(0)
        #expect(hello["v"] as? Int == 1)
        #expect(hello["client_id"] as? String == (sequence.count == 5 || sequence.first == "Claude Code" ? PresenceOptions.defaultID : "12345678901234567"))
        try reply(["ping": 1], opcode: 3)
        _ = try frame(4)
        try reply(["evt": "READY"])
        for (index, expected) in sequence.enumerated() {
            let request = try frame(1)
            #expect(request["cmd"] as? String == "SET_ACTIVITY")
            let args = try #require(request["args"] as? [String: Any])
            if expected == "clear" {
                #expect(args["activity"] is NSNull)
            } else if expected != "reject" {
                #expect((args["activity"] as? [String: Any])?["details"] as? String == expected)
            }
            if expected == "reject" { try reply(["evt": "ERROR"]); return }
            if index < sequence.count - 1 {
                try reply(["nonce": try #require(request["nonce"] as? String)])
            }
        }
    }
}
