import Foundation
import FileProvider

@available(macOS 13.0, *)
enum ClipboardProvider {
  static let service = NSFileProviderServiceName("com.osmium.clipboard.files")
  static let domain = NSFileProviderDomainIdentifier("RemoteClipboard")
  static let chunkLimit = 256 * 1024

  struct Entry: Codable {
    let relativePath: String
    let size: Int64
    let isDirectory: Bool
  }

  static func valid(_ entries: [Entry]) -> Bool {
    guard (1...10_000).contains(entries.count) else { return false }
    var filenames = Set<String>()
    var directories = Set<String>()
    for entry in entries {
      let path = entry.relativePath
      let parts = path.split(separator: "/", omittingEmptySubsequences: false)
      guard entry.size >= 0, !entry.isDirectory || entry.size == 0,
            !path.contains("\\"), !path.utf8.contains(0), parts.count <= 64,
            parts.allSatisfy({ !$0.isEmpty && $0 != "." && $0 != ".." && $0.utf8.count <= 255 }),
            filenames.insert(path.lowercased()).inserted
      else { return false }
      if entry.isDirectory { directories.insert(path) }
    }
    return entries.allSatisfy { entry in
      guard let slash = entry.relativePath.lastIndex(of: "/") else { return true }
      return directories.contains(String(entry.relativePath[..<slash]))
    }
  }
}

@objc protocol ClipboardProviderService {
  func publish(_ manifest: Data, token: String, reply: @escaping (NSArray?) -> Void)
  func withdraw(_ token: String)
  func append(_ request: String, bytes: Data, reply: @escaping (Bool) -> Void)
  func finish(_ request: String, success: Bool, reply: @escaping (Bool) -> Void)
}

@objc protocol ClipboardProviderClient {
  func fetch(_ token: String, index: Int, request: String)
  func cancel(_ request: String)
}
