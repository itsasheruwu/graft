import Foundation
import Observation
import Synchronization

private actor ActivityReader {
    var sessions = AgentSessions()
    func current(_ options: PresenceOptions) -> AgentActivity? { options.choose(sessions.scan()) }
}

@Observable
final class DiscordPresence {
    private static let key = "graft.discord.presence"
    private let defaults: UserDefaults
    private let reader = ActivityReader()
    private let connection = Mutex(DiscordIPC())
    @ObservationIgnored private var task: Task<Void, Never>?
    var options: PresenceOptions {
        didSet {
            defaults.set(try? JSONEncoder().encode(options), forKey: Self.key)
            refresh()
        }
    }
    var previewing = false { didSet { refresh() } }
    private(set) var activity: AgentActivity?
    private(set) var status = DiscordIPC.Status.off

    init(defaults: UserDefaults = .standard) {
        self.defaults = defaults
        options = defaults.data(forKey: Self.key).flatMap { try? JSONDecoder().decode(PresenceOptions.self, from: $0) } ?? PresenceOptions()
        refresh()
    }

    func stop() {
        task?.cancel()
        connection.withLock { $0.stop() }
    }

    private func refresh() {
        task?.cancel()
        if !options.enabled {
            stop()
            status = .off
            if !previewing { activity = nil; return }
        } else {
            status = .connecting
        }
        task = Task { [weak self, reader, options] in
            while !Task.isCancelled {
                let next = await reader.current(options)
                guard !Task.isCancelled else { return }
                self?.activity = next
                if options.enabled {
                    let result = await self?.publish(next, options)
                    guard !Task.isCancelled, let result else { return }
                    self?.status = result
                }
                try? await Task.sleep(for: .seconds(4))
            }
        }
    }

    @concurrent private func publish(_ activity: AgentActivity?, _ options: PresenceOptions) async -> DiscordIPC.Status {
        connection.withLock { ipc in
            guard !Task.isCancelled else { return .off }
            return ipc.update(activity, options: options)
        }
    }
}
