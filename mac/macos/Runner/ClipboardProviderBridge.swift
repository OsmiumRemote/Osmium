import AppKit
import FileProvider

@available(macOS 13.0, *)
@MainActor
final class ClipboardProviderBridge: NSObject, ClipboardProviderClient {
  struct Owner {
    let id: UUID
    let revision: Int
    let fetch: (Int, String) -> Bool
    let cancel: (String) -> Void
    let isActive: () -> Bool
  }

  static let shared = ClipboardProviderBridge()
  private static let stampType = NSPasteboard.PasteboardType("com.osmium.clipboard.remote")
  private let board: NSPasteboard
  private var connection: NSXPCConnection?
  private var connecting: Task<NSFileProviderManager, Error>?
  private var manager: NSFileProviderManager?
  private var offers = [String: Owner]()
  private var published: (token: String, changeCount: Int)?
  private var requests = [String: Owner]()

  init(board: NSPasteboard = .general) { self.board = board }

  static var isEmbedded: Bool {
    Bundle.main.builtInPlugInsURL.map {
      FileManager.default.fileExists(atPath: $0.appendingPathComponent("ClipboardFileProvider.appex").path)
    } ?? false
  }

  func publish(owner: Owner, entries: [ClipboardProvider.Entry], expected: Int, stamp: Data) async -> Int {
    guard board.changeCount == expected else { return 2 }
    guard owner.isActive(), ClipboardProvider.valid(entries), stamp.count == 32 else { return 0 }
    let token = UUID().uuidString
    do {
      let manager = try await connect()
      guard let manifest = try? JSONEncoder().encode(entries) else { return 0 }
      let ids: [String]? = await reply(nil) { service, done in
        service.publish(manifest, token: token) { done($0 as? [String]) }
      }
      guard let ids, ids.count == entries.filter({ !$0.relativePath.contains("/") }).count else { return 0 }
      offers[token] = owner
      var retained = false
      defer { if !retained { withdraw(token) } }
      var items: [NSPasteboardItem] = []
      for id in ids {
        let url = try await manager.getUserVisibleURL(for: NSFileProviderItemIdentifier(id))
        let item = NSPasteboardItem()
        guard item.setString(url.absoluteString, forType: .fileURL),
              item.setData(stamp, forType: Self.stampType) else { return 0 }
        items.append(item)
      }
      guard owner.isActive() else { return 0 }
      guard board.changeCount == expected else { return 2 }
      board.clearContents()
      guard board.writeObjects(items) else { return 0 }
      if let old = published { withdraw(old.token) }
      published = (token, board.changeCount)
      retained = true
      return 1
    } catch {
      return 0
    }
  }

  func withdraw(ownerID: UUID, revision: Int? = nil) {
    for (token, owner) in offers.filter({ $0.value.id == ownerID }) where revision == nil || owner.revision == revision {
      withdraw(token)
    }
    if revision == nil {
      for (request, owner) in requests.filter({ $0.value.id == ownerID }) {
        owner.cancel(request)
        Task { _ = await finish(request, success: false) }
      }
    }
  }

  func owns(_ request: String, ownerID: UUID) -> Bool {
    requests[request]?.id == ownerID
  }

  private func withdraw(_ token: String) {
    offers.removeValue(forKey: token)
    if published?.token == token {
      if published?.changeCount == board.changeCount { board.clearContents() }
      published = nil
    }
    (connection?.remoteObjectProxy as? ClipboardProviderService)?.withdraw(token)
  }

  static func domainIsEnabled() async -> Bool {
    guard isEmbedded else { return false }
    return (try? await enabledManager()) != nil
  }

  private static func enabledManager(register: Bool = true) async throws -> NSFileProviderManager {
    let domains = try await NSFileProviderManager.domains()
    let domain = domains.first { $0.identifier == ClipboardProvider.domain }
    guard let domain else {
      guard register else { throw NSFileProviderError(.providerNotFound) }
      try await NSFileProviderManager.add(NSFileProviderDomain(identifier: ClipboardProvider.domain,
        displayName: "Osmium Clipboard"))
      return try await enabledManager(register: false)
    }
    guard domain.userEnabled else { throw NSFileProviderError(.domainDisabled) }
    guard let manager = NSFileProviderManager(for: domain) else { throw NSFileProviderError(.providerNotFound) }
    return manager
  }

  private func connect() async throws -> NSFileProviderManager {
    if let manager, connection != nil { return manager }
    if let connecting { return try await connecting.value }
    let startup = Task { try await openConnection() }
    connecting = startup
    defer { connecting = nil }
    return try await startup.value
  }

  private func openConnection() async throws -> NSFileProviderManager {
    let manager = try await Self.enabledManager()
    guard let service = try await manager.service(named: ClipboardProvider.service, for: .rootContainer)
    else { throw NSFileProviderError(.providerNotFound) }
    let xpc = try await service.fileProviderConnection()
    xpc.remoteObjectInterface = NSXPCInterface(with: ClipboardProviderService.self)
    xpc.exportedInterface = NSXPCInterface(with: ClipboardProviderClient.self)
    xpc.exportedObject = self
    let connectionID = ObjectIdentifier(xpc)
    let disconnected: @Sendable () -> Void = { [weak self] in
      DispatchQueue.main.async { [weak self] in
        guard let self, let xpc = self.connection, ObjectIdentifier(xpc) == connectionID else { return }
        self.connection = nil
        self.manager = nil
        xpc.invalidate()
        for token in Array(self.offers.keys) { self.withdraw(token) }
        for (request, owner) in self.requests { owner.cancel(request) }
        self.requests.removeAll()
      }
    }
    xpc.invalidationHandler = disconnected
    xpc.interruptionHandler = disconnected
    xpc.resume()
    self.connection = xpc
    self.manager = manager
    return manager
  }

  private func reply<T>(_ failure: T,
      send: @escaping (ClipboardProviderService, @escaping (T) -> Void) -> Void) async -> T {
    await withCheckedContinuation { continuation in
      let remote = connection?.remoteObjectProxyWithErrorHandler { _ in
        continuation.resume(returning: failure)
      } as? ClipboardProviderService
      guard let remote else { continuation.resume(returning: failure); return }
      send(remote) { continuation.resume(returning: $0) }
    }
  }

  nonisolated func fetch(_ token: String, index: Int, request: String) {
    DispatchQueue.main.async {
      guard let owner = self.offers[token], self.requests[request] == nil else {
        Task { _ = await self.finish(request, success: false) }
        return
      }
      self.requests[request] = owner
      if !owner.fetch(index, request) {
        Task { _ = await self.finish(request, success: false) }
      }
    }
  }

  nonisolated func cancel(_ request: String) {
    DispatchQueue.main.async {
      self.requests.removeValue(forKey: request)?.cancel(request)
    }
  }

  func append(_ request: String, bytes: Data) async -> Bool {
    guard requests[request] != nil else { return false }
    return await reply(false) { $0.append(request, bytes: bytes, reply: $1) }
  }

  func finish(_ request: String, success: Bool) async -> Bool {
    let owned = requests.removeValue(forKey: request) != nil
    return await reply(false) { $0.finish(request, success: success && owned, reply: $1) }
  }
}
