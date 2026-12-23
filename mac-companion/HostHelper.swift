import Foundation
#if canImport(Virtualization)
import Virtualization
#endif

/// Reference Mac-side companion helper contract for Conjunction OS (M02-M05 / S9).
/// Compiles and runs ONLY on an eligible Apple Silicon / Intel Mac with macOS.
struct CompanionRequest: Codable {
    let op: String
    let pairingId: String
    let nonce: String
    let sessionId: String?
    let sha256: String?
    let bundleId: String?
}

struct HostCapabilities: Codable {
    let arch: String
    let osVersion: String
    let supportsVirtualizationFramework: Bool
    let directHostAllowed: Bool
}

enum MacCompanionPolicy {
    static func capabilities() -> HostCapabilities {
        #if arch(arm64)
        let arch = "arm64"
        #else
        let arch = "x86_64"
        #endif
        var vzSupported = false
        #if canImport(Virtualization)
        vzSupported = VZVirtualMachine.isSupported
        #endif
        return HostCapabilities(
            arch: arch,
            osVersion: ProcessInfo.processInfo.operatingSystemVersionString,
            supportsVirtualizationFramework: vzSupported,
            directHostAllowed: true
        )
    }

    static func validateMountReadOnly(path: String) -> Bool {
        return path.lowercased().hasSuffix(".dmg") && !path.contains("..")
    }
}
