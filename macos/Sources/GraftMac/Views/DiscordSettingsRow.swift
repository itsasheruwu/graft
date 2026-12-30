import SwiftUI

struct DiscordSettingsRow: View {
    @Bindable var service: DiscordPresence
    @State private var expanded = false
    @State private var advanced = false
    @State private var draft = ""
    @State private var mode: CodingAgent? = .codex
    @State private var sample = 0
    @State private var sampleStart = Date.now.addingTimeInterval(-83)

    var body: some View {
        VStack(spacing: 0) {
            GraftRow {
                Button {
                    withAnimation(.snappy(duration: 0.2)) { expanded.toggle() }
                } label: {
                    HStack {
                        GraftRowLabel(title: "Discord Rich Presence", detail: "Codex and Claude Code",
                                      symbol: "bubble.left.and.bubble.right.fill", tint: .indigo)
                        Circle().fill(statusColor).frame(width: 6, height: 6)
                        Text(service.status.rawValue).font(.caption).foregroundStyle(.secondary)
                        GraftDisclosureChevron(isExpanded: expanded)
                    }.contentShape(Rectangle())
                }.buttonStyle(.plain)
                Toggle("Share activity on Discord", isOn: $service.options.enabled)
                    .labelsHidden().toggleStyle(.switch).controlSize(.small)
            }
            if expanded {
                settings
                    .onAppear { draft = service.options.overrideID }
                    .onDisappear { service.previewing = false }
                    .onChange(of: mode, initial: true) { service.previewing = mode == nil }
            }
        }
    }

    private var statusColor: Color {
        switch service.status {
        case .sharing, .idle: .green
        case .waiting, .error: .orange
        default: .secondary.opacity(0.4)
        }
    }

    private var settings: some View {
        VStack(spacing: 14) {
            GraftSettingsSubGroup("Activity preview", footer: "Samples stay on this Mac. Live reads recent local sessions. Sharing sends only the app, optional phase and elapsed time to Discord.") {
                GraftRow {
                    Picker("Preview", selection: $mode) {
                        ForEach(CodingAgent.allCases, id: \.self) { Text($0.rawValue).tag(Optional($0)) }
                        Text("Live").tag(nil as CodingAgent?)
                    }.labelsHidden().pickerStyle(.segmented)
                }
                GraftRow {
                    if let activity = preview {
                        previewImage(activity.agent)
                        VStack(alignment: .leading, spacing: 3) {
                            Text("Playing \(activity.agent.rawValue)").fontWeight(.semibold)
                            Text(activity.details(service.options)).foregroundStyle(.secondary)
                            if service.options.showTimer {
                                Label {
                                    Text(activity.started, style: .timer).monospacedDigit()
                                } icon: { Image(systemName: "clock") }
                                .font(.caption).foregroundStyle(.secondary)
                            }
                        }
                        Spacer(minLength: 0)
                        if mode != nil {
                            Button("Next activity") { sample = (sample + 1) % AgentActivity.Phase.allCases.count }
                                .controlSize(.small).disabled(!service.options.showTask)
                        }
                    } else {
                        GraftRowLabel(title: "No recent activity", detail: "Start a task in Codex or Claude Code.", symbol: "moon.zzz", tint: .secondary)
                    }
                }.frame(minHeight: 78)
            }
            GraftSettingsSubGroup("Shared activity", footer: help) {
                GraftToggleRow(title: "Show task", detail: "Generic phases only", isOn: $service.options.showTask)
                GraftToggleRow(title: "Show elapsed time", isOn: $service.options.showTimer)
                GraftPickerRow(title: "When both are active", selection: $service.options.priority) {
                    ForEach(PresenceOptions.Priority.allCases, id: \.self) { Text($0.rawValue).tag($0) }
                }
                GraftRow {
                    Button {
                        withAnimation(.snappy(duration: 0.2)) { advanced.toggle() }
                    } label: {
                        HStack {
                            Text("Advanced")
                            Spacer()
                            Text(service.options.overrideID.isEmpty ? "Default app" : "Custom app").foregroundStyle(.secondary)
                            GraftDisclosureChevron(isExpanded: advanced)
                        }.contentShape(Rectangle())
                    }.buttonStyle(.plain)
                }
                if advanced {
                    GraftRow {
                        VStack(alignment: .leading, spacing: 6) {
                            Text("Public Application ID")
                            HStack {
                                TextField(PresenceOptions.defaultID, text: $draft).textFieldStyle(.roundedBorder)
                                Button("Clear") { draft = ""; service.options.overrideID = "" }
                                    .disabled(draft.isEmpty && service.options.overrideID.isEmpty)
                                Button("Apply") { service.options.overrideID = draft }
                                    .disabled(!PresenceOptions.valid(draft) || draft == service.options.overrideID)
                            }
                            Text(PresenceOptions.valid(draft) ? "Clear to use Graft’s default app. Never enter a token." : "Enter a 17–20 digit unsigned 64-bit ID.")
                                .font(.caption).foregroundStyle(PresenceOptions.valid(draft) ? Color.secondary : .orange)
                        }
                    }
                }
            }
        }
        .padding(.leading, GraftMetrics.labelInset)
        .padding(.trailing, GraftMetrics.rowHorizontalPadding)
        .padding(.bottom, 14)
    }

    private var help: String {
        switch service.status {
        case .error: "Discord couldn’t confirm activity. Check the Application ID. Graft will retry automatically."
        case .waiting: "Open the Discord desktop app. Graft will reconnect automatically."
        default: "Prompts, commands, file names and project names stay private."
        }
    }

    private var preview: AgentActivity? {
        guard let mode else { return service.activity }
        return AgentActivity(agent: mode, phase: AgentActivity.Phase.allCases[sample], started: sampleStart, updated: .now)
    }

    private func previewImage(_ agent: CodingAgent) -> some View {
        Group {
            if let url = Bundle.main.url(forResource: agent.icon, withExtension: "png"), let image = NSImage(contentsOf: url) {
                Image(nsImage: image).resizable().scaledToFit()
            } else {
                Image(systemName: "terminal").resizable().scaledToFit()
            }
        }
        .frame(width: 38, height: 38).padding(8)
        .background(Color(white: 0.14), in: RoundedRectangle(cornerRadius: 13))
        .accessibilityHidden(true)
    }
}
