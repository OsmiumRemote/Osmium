import Foundation
import UniformTypeIdentifiers
#if os(macOS)
import FlutterMacOS
#else
import Flutter
#endif

enum NativeClipboardFormat {
  static let maxCount = 64
  static let maxBytes = 64 * 1024 * 1024
  // A native string has a defined encoding. The other reversible MIME mappings
  // come from the OS registry, including types installed by third-party apps.
  private static let utf8 = "text/plain;charset=utf-8"

  static func isFile(_ identifier: String) -> Bool {
    let lower = identifier.lowercased()
    if lower.hasPrefix("com.apple.documentmanager.") || lower.hasPrefix("com.apple.fileprovider.") ||
        lower == "com.apple.pasteboard.promised-file-url" || lower == "com.apple.nsurl.file-url" {
      return true
    }
    guard let type = UTType(identifier) else { return false }
    return type.conforms(to: .fileURL) || type.conforms(to: .directory) ||
      type.conforms(to: .resolvable) || type.conforms(to: .urlBookmarkData) ||
      type.conforms(to: .bookmark)
  }

  static func name(for identifier: String) -> String? {
    guard identifier.utf8.count <= 255, identifier.contains("."),
          !identifier.split(separator: ".", omittingEmptySubsequences: false).contains(where: \.isEmpty),
          identifier.utf8.allSatisfy({ byte in
            (48...57).contains(byte) || (65...90).contains(byte) || (97...122).contains(byte) ||
              byte == 45 || byte == 46 || byte >= 128
          }), !isFile(identifier) else { return nil }
    let lower = identifier.lowercased()
    guard !lower.hasPrefix("org.nspasteboard."), !lower.hasPrefix("com.apple.pasteboard."),
          !lower.hasPrefix("com.apple.appkit.pasteboard."), !lower.hasPrefix("com.apple.finder."),
          !lower.hasPrefix("com.osmium.clipboard."), !lower.hasPrefix("org.osmium.clipboard.")
    else { return nil }
    if identifier == UTType.utf8PlainText.identifier { return utf8 }
    if identifier == UTType.rtf.identifier { return "text/rtf" }
    if let type = UTType(identifier), let mime = type.preferredMIMEType, mime.utf8.count <= 255,
       !type.isDynamic, UTType(mimeType: mime)?.identifier == identifier {
      return mime
    }
    let wire = "apple:" + identifier
    return wire.utf8.count <= 255 ? wire : nil
  }

  private static func identifier(for name: String) -> String? {
    guard name.utf8.count <= 255 else { return nil }
    if name == utf8 { return UTType.utf8PlainText.identifier }
    if name == "text/rtf" || name == "application/rtf" { return UTType.rtf.identifier }
    if name.contains("/"), !name.contains(":"),
       let type = UTType(mimeType: name),
       !type.isDynamic, self.name(for: type.identifier) == name { return type.identifier }
    guard name.hasPrefix("apple:") else { return nil }
    let identifier = String(name.dropFirst("apple:".count))
    return self.name(for: identifier) != nil ? identifier : nil
  }

  static func supported(_ raw: Any?) -> [String] {
    guard let names = raw as? [String], names.count <= maxCount else { return [] }
    var seen = Set<String>()
    return names.filter { name in
      guard let id = identifier(for: name) else { return false }
      return seen.insert(id).inserted
    }
  }

  static func category(_ format: String) -> String {
    if format == "text/html" || format == "text/rtf" { return "html" }
    return format.hasPrefix("image/") ? "image" : "text"
  }

  static func canPublish(_ data: Data, as identifier: String) -> Bool {
    // Generic URL types can carry file URLs even when a file-specific type is absent.
    guard UTType(identifier)?.conforms(to: .url) == true else { return true }
    guard let raw = String(data: data, encoding: .utf8), let url = URL(string: raw),
          let scheme = url.scheme else { return false }
    return scheme.lowercased() != "file" && !url.isFileURL
  }

  static func validate(_ raw: Any?, limit: Int = NativeClipboardFormat.maxBytes) -> [String: Data]? {
    guard let formats = raw as? [String: FlutterStandardTypedData],
          !formats.isEmpty, formats.count <= maxCount else { return nil }
    var native: [String: Data] = [:]
    var remaining = limit
    for (format, value) in formats {
      guard let identifier = identifier(for: format), native[identifier] == nil,
            value.data.count <= remaining, canPublish(value.data, as: identifier) else { return nil }
      native[identifier] = value.data
      remaining -= value.data.count
    }
    return native
  }
}
