import CoreFoundation
import Foundation

struct TransparencyIndicatorSettings {
    private let indicatorDomain: String
    private let authorization: Preference
    private let menuVisibility: Preference

    init(
        liveActivitiesDomain: String = "com.apple.liveactivitiesd",
        indicatorDomain: String = "com.apple.accessibility.AXVisualSupportAgent"
    ) {
        self.indicatorDomain = indicatorDomain
        authorization = Preference(domain: liveActivitiesDomain, key: "AppAuthorizationRecords", host: kCFPreferencesAnyHost)
        // AppKit clears the visibility override in the any-host domain.
        menuVisibility = Preference(domain: indicatorDomain, key: "NSStatusItem VisibleCC Item-0", host: kCFPreferencesCurrentHost)
    }

    func isHidden() throws -> Bool {
        let records = try authorizationRecords(from: authorization.read())
        let isMenuItemVisible = try menuVisibility.read() as? Bool
        return (records[indicatorDomain] as? NSNumber)?.intValue == 0 && isMenuItemVisible == false
    }

    func setHidden(_ hidden: Bool) throws {
        let previousAuthorization = try authorization.read()
        let previousVisibility = try menuVisibility.read()
        var records = try authorizationRecords(from: previousAuthorization)
        records[indicatorDomain] = hidden ? 0 : nil

        do {
            try authorization.write(records.isEmpty ? nil : records as CFDictionary)
            try menuVisibility.write(hidden ? kCFBooleanFalse : nil)
        } catch {
            try? authorization.write(previousAuthorization)
            try? menuVisibility.write(previousVisibility)
            throw error
        }
    }

    private func authorizationRecords(from value: CFPropertyList?) throws -> [String: Any] {
        guard let value else { return [:] }
        guard let records = value as? [String: Any] else { throw PreferenceError.unexpectedAuthorizationRecords }
        return records
    }

    private struct Preference {
        let domain: String
        let key: String
        let host: CFString

        func read() throws -> CFPropertyList? {
            try synchronize()
            return CFPreferencesCopyValue(key as CFString, domain as CFString, kCFPreferencesCurrentUser, host)
        }

        func write(_ value: CFPropertyList?) throws {
            CFPreferencesSetValue(key as CFString, value, domain as CFString, kCFPreferencesCurrentUser, host)
            try synchronize()
        }

        private func synchronize() throws {
            guard CFPreferencesSynchronize(domain as CFString, kCFPreferencesCurrentUser, host) else {
                throw PreferenceError.synchronizationFailed
            }
        }
    }

    private enum PreferenceError: LocalizedError {
        case unexpectedAuthorizationRecords
        case synchronizationFailed

        var errorDescription: String? {
            switch self {
            case .unexpectedAuthorizationRecords: "The macOS Live Activities settings have an unexpected format."
            case .synchronizationFailed: "Graft couldn’t access the macOS indicator settings."
            }
        }
    }
}
