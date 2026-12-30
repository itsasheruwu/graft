import Foundation

nonisolated enum CodingAgent: String, CaseIterable, Codable {
    case codex = "Codex", claude = "Claude Code"

    var icon: String { self == .codex ? "codex-color" : "claudecode-color" }
    var imageURL: String {
        "https://cdn.jsdelivr.net/npm/@lobehub/icons-static-png@2.13.0/dark/\(icon).png"
    }
}

nonisolated struct PresenceOptions: Codable, Equatable {
    enum Priority: String, Codable, CaseIterable {
        case latest = "Most recent", codex = "Codex first", claude = "Claude Code first"
    }

    static let defaultID = "1586220786115678220"
    var enabled = false
    var showTask = true
    var showTimer = true
    var priority = Priority.latest
    var overrideID = ""

    static func valid(_ id: String) -> Bool {
        id.isEmpty || ((17...20).contains(id.utf8.count) && id.utf8.allSatisfy { (48...57).contains($0) }
            && (UInt64(id) ?? 0) > 0)
    }

    var applicationID: String { overrideID.isEmpty ? Self.defaultID : overrideID }

    func choose(_ activities: [AgentActivity]) -> AgentActivity? {
        let preferred = activities.filter {
            (priority == .codex && $0.agent == .codex) || (priority == .claude && $0.agent == .claude)
        }
        return (preferred.isEmpty ? activities : preferred).max { $0.updated < $1.updated }
    }
}

// Only these values can cross the boundary between session files and Discord.
nonisolated struct AgentActivity: Equatable {
    enum Phase: String, CaseIterable {
        case thinking = "Thinking", reading = "Reading files", editing = "Editing code"
        case tools = "Running tools", searching = "Searching"

        static func tool(_ name: String) -> Self {
            switch name.lowercased() {
            case "read", "read_file", "list_dir", "ls": .reading
            case "edit", "write", "multiedit", "notebookedit", "apply_patch", "write_file": .editing
            case "glob", "grep", "websearch", "web_search", "search", "grep_files": .searching
            default: .tools
            }
        }
    }
    let agent: CodingAgent
    var phase: Phase
    let started: Date
    var updated: Date

    func details(_ options: PresenceOptions) -> String {
        options.showTask ? phase.rawValue : "Working on a task"
    }
}

nonisolated struct AgentSessions {
    typealias Object = [String: Any]
    static let expiry: TimeInterval = 180
    private struct Cursor {
        var offset: UInt64 = 0
        var activity: AgentActivity?
        var inode: UInt64 = 0
    }
    private var cursors = [URL: Cursor]()
    private var historical = Set<URL>()
    private var nextDiscovery = Date.distantPast
    private let codex: URL
    private let claude: URL

    init(environment: [String: String] = ProcessInfo.processInfo.environment) {
        let home = FileManager.default.homeDirectoryForCurrentUser
        codex = URL(filePath: environment["CODEX_HOME"] ?? home.appending(path: ".codex").path).appending(path: "sessions")
        claude = URL(filePath: environment["CLAUDE_CONFIG_DIR"] ?? home.appending(path: ".claude").path).appending(path: "projects")
    }

    private func children(_ dir: URL) -> [URL] {
        guard (try? dir.resourceValues(forKeys: [.isSymbolicLinkKey]).isSymbolicLink) == false else { return [] }
        return (try? FileManager.default.contentsOfDirectory(at: dir, includingPropertiesForKeys:
            [.isRegularFileKey, .isSymbolicLinkKey, .contentModificationDateKey], options: .skipsHiddenFiles)) ?? []
    }

    mutating func scan(now: Date = Date()) -> [AgentActivity] {
        var calendar = Calendar(identifier: .gregorian)
        calendar.timeZone = .gmt
        var directories = Set<URL>()
        // Sessions can span midnight. Keep following previously open files too.
        for day in -1...1 {
            let parts = calendar.dateComponents([.year, .month, .day], from: now.addingTimeInterval(Double(day * 86400)))
            directories.insert(codex.appending(path: String(format: "%04d/%02d/%02d", parts.year!, parts.month!, parts.day!)))
        }
        // Resuming a thread appends to its original rollout, even months later.
        // Discover older active files periodically, then tail them at normal speed.
        if now >= nextDiscovery {
            historical.removeAll()
            nextDiscovery = now.addingTimeInterval(30)
            for year in children(codex) where Int(year.lastPathComponent) != nil {
                for month in children(year) where Int(month.lastPathComponent) != nil {
                    for day in children(month) where Int(day.lastPathComponent) != nil && !directories.contains(day) {
                        for file in children(day) where file.pathExtension == "jsonl" {
                            if let modified = try? file.resourceValues(forKeys: [.contentModificationDateKey]).contentModificationDate,
                               now.timeIntervalSince(modified) < Self.expiry { historical.insert(file) }
                        }
                    }
                }
            }
        }
        var files = Dictionary(uniqueKeysWithValues: historical.map { ($0, CodingAgent.codex) })
        for dir in directories {
            for file in children(dir) where file.pathExtension == "jsonl" { files[file] = .codex }
        }
        for project in children(claude) {
            for file in children(project) where file.pathExtension == "jsonl" { files[file] = .claude }
        }
        var next = [URL: Cursor]()
        for (file, agent) in files {
            guard let info = try? file.resourceValues(forKeys: [.isRegularFileKey, .isSymbolicLinkKey, .contentModificationDateKey]),
                  info.isRegularFile == true, info.isSymbolicLink == false, let modified = info.contentModificationDate,
                  now.timeIntervalSince(modified) < Self.expiry,
                  let attrs = try? FileManager.default.attributesOfItem(atPath: file.path),
                  let size = attrs[.size] as? UInt64, let inode = attrs[.systemFileNumber] as? UInt64 else { continue }
            var cursor = cursors[file] ?? Cursor()
            if size < cursor.offset || cursor.inode != inode { cursor = Cursor(inode: inode) }
            if size > cursor.offset {
                guard let handle = try? FileHandle(forReadingFrom: file) else { continue }
                defer { try? handle.close() }
                do {
                    let start = max(cursor.offset, size > 1048576 ? size - 1048576 : 0)
                    try handle.seek(toOffset: start)
                    guard let data = try handle.read(upToCount: Int(size - start)),
                          let end = data.lastIndex(of: 10) else { continue }
                    if start != cursor.offset { cursor.activity = nil }
                    for line in data[..<end].split(separator: 10) {
                        Self.consume(line, agent: agent, now: now, activity: &cursor.activity)
                    }
                    cursor.offset = start + UInt64(end + 1)
                } catch { continue }
            }
            if let activity = cursor.activity, now.timeIntervalSince(activity.updated) >= Self.expiry { cursor.activity = nil }
            next[file] = cursor
        }
        cursors = next
        return next.values.compactMap(\.activity)
    }

    static func consume(_ line: Data, agent: CodingAgent, now: Date, activity: inout AgentActivity?) {
        guard let event = try? JSONSerialization.jsonObject(with: line) as? Object,
              let stamp = event["timestamp"] as? String,
              let date = (try? Date(stamp, strategy: .iso8601.time(includingFractionalSeconds: true)))
                ?? (try? Date(stamp, strategy: .iso8601)), date <= now.addingTimeInterval(10),
              let kind = event["type"] as? String else { return }
        var phase: AgentActivity.Phase = .thinking
        var starts = false
        switch agent {
        case .codex:
            guard ["event_msg", "response_item"].contains(kind), let payload = event["payload"] as? Object,
                  let type = payload["type"] as? String else { return }
            switch type {
            case "task_complete", "turn_complete", "turn_aborted", "task_aborted", "task_failed", "turn_failed", "error":
                activity = nil
                return
            case "task_started", "turn_started", "user_message": starts = true
            case "function_call", "custom_tool_call": phase = .tool(payload["name"] as? String ?? "")
            case "web_search_call", "web_search_begin": phase = .searching
            case "patch_apply_begin": phase = .editing
            case "exec_command_begin": phase = .tools
            case "message" where payload["phase"] as? String == "final_answer":
                activity = nil
                return
            case "reasoning", "agent_reasoning", "function_call_output", "custom_tool_call_output": break
            default: return
            }
        case .claude:
            let message = event["message"] as? Object
            let content = message?["content"] as? [Object] ?? []
            if kind == "error" || event["isApiErrorMessage"] as? Bool == true ||
                ["end_turn", "stop_sequence", "max_tokens", "refusal", "error"].contains(message?["stop_reason"] as? String ?? "") ||
                event["subtype"] as? String == "turn_duration" {
                activity = nil
                return
            }
            switch kind {
            case "user":
                if (message?["content"] as? String ?? content.first?["text"] as? String ?? "").hasPrefix("[Request interrupted") {
                    activity = nil
                    return
                }
                guard event["isMeta"] as? Bool != true else { return }
                starts = !content.contains { $0["type"] as? String == "tool_result" }
            case "assistant":
                if let tool = content.last(where: { $0["type"] as? String == "tool_use" }) {
                    phase = .tool(tool["name"] as? String ?? "")
                } else if content.contains(where: { $0["type"] as? String == "text" }) {
                    activity = nil
                    return
                }
            case "progress": phase = .tools
            default: return
            }
        }
        activity = AgentActivity(agent: agent, phase: phase, started: starts ? date : activity?.started ?? date, updated: date)
    }
}
