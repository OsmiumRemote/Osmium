import FileProvider
import Foundation
import UniformTypeIdentifiers

final class ClipboardFileProvider: NSObject, NSFileProviderReplicatedExtension, NSXPCListenerDelegate,
  NSFileProviderServicing, ClipboardProviderService {
  private final class Item: NSObject, NSFileProviderItem {
    let itemIdentifier: NSFileProviderItemIdentifier
    let parentItemIdentifier: NSFileProviderItemIdentifier
    let filename: String
    let contentType: UTType
    let documentSize: NSNumber?
    let token: String
    let index: Int
    var capabilities: NSFileProviderItemCapabilities { [.allowsReading] }
    var itemVersion: NSFileProviderItemVersion {
      NSFileProviderItemVersion(contentVersion: Data([1]), metadataVersion: Data([1]))
    }
    var contentPolicy: NSFileProviderContentPolicy { .downloadLazily }

    init(_ entry: ClipboardProvider.Entry, token: String, index: Int, parent: Int? = nil) {
      self.token = token
      self.index = index
      itemIdentifier = token.isEmpty ? .rootContainer : Self.identifier(token, index)
      parentItemIdentifier = parent.map { Self.identifier(token, $0) } ?? .rootContainer
      filename = String(entry.relativePath.split(separator: "/").last ?? "")
      contentType = entry.isDirectory ? .folder : UTType(filenameExtension:
        (filename as NSString).pathExtension) ?? .data
      documentSize = entry.isDirectory ? nil : NSNumber(value: entry.size)
    }

    private static func identifier(_ token: String, _ index: Int) -> NSFileProviderItemIdentifier {
      .init("\(token)-\(index)")
    }
  }

  private final class Download {
    let progress: Progress
    let item: Item
    let url: URL
    let file: FileHandle
    let completion: (URL?, NSFileProviderItem?, Error?) -> Void
    let start = DispatchTime.now()
    var bytes: Int64 = 0

    init(_ progress: Progress, _ item: Item, _ url: URL, _ file: FileHandle,
         _ completion: @escaping (URL?, NSFileProviderItem?, Error?) -> Void) {
      self.progress = progress
      self.item = item
      self.url = url
      self.file = file
      self.completion = completion
    }
  }

  private final class ServiceSource: NSObject, NSFileProviderServiceSource {
    let serviceName = ClipboardProvider.service
    let isRestricted = true
    let listener: NSXPCListener
    init(_ listener: NSXPCListener) { self.listener = listener }
    func makeListenerEndpoint() throws -> NSXPCListenerEndpoint { listener.endpoint }
  }

  private final class Enumerator: NSObject, NSFileProviderEnumerator {
    typealias Snapshot = (items: [Item], removed: [NSFileProviderItemIdentifier], anchor: NSFileProviderSyncAnchor)
    let read: (NSFileProviderSyncAnchor?) -> Snapshot?
    init(_ read: @escaping (NSFileProviderSyncAnchor?) -> Snapshot?) { self.read = read }
    func invalidate() {}
    func enumerateItems(for observer: NSFileProviderEnumerationObserver, startingAt page: NSFileProviderPage) {
      observer.didEnumerate(read(nil)?.items ?? [])
      observer.finishEnumerating(upTo: nil)
    }
    func enumerateChanges(for observer: NSFileProviderChangeObserver, from anchor: NSFileProviderSyncAnchor) {
      guard let current = read(anchor) else {
        observer.finishEnumeratingWithError(NSFileProviderError(.syncAnchorExpired))
        return
      }
      if anchor != current.anchor {
        observer.didDeleteItems(withIdentifiers: current.removed)
        observer.didUpdate(current.items)
      }
      observer.finishEnumeratingChanges(upTo: current.anchor, moreComing: false)
    }
    func currentSyncAnchor(completionHandler: @escaping (NSFileProviderSyncAnchor?) -> Void) {
      completionHandler(read(nil)?.anchor)
    }
  }

  private let manager: NSFileProviderManager?
  private let queue = DispatchQueue(label: "com.osmium.clipboard.provider")
  private let listener = NSXPCListener.anonymous()
  private var connection: NSXPCConnection?
  private var items = [NSFileProviderItemIdentifier: Item]()
  private var changes: [(sequence: Int, removed: [NSFileProviderItemIdentifier])] = []
  private var sequence = 0
  private let generation = UUID().uuidString
  private var withdrawn = Set<String>()
  private var downloads = [String: Download]()
  private let root = Item(.init(relativePath: "Osmium", size: 0, isDirectory: true), token: "", index: -1)

  required init(domain: NSFileProviderDomain) {
    manager = NSFileProviderManager(for: domain)
    super.init()
    listener.delegate = self
    listener.resume()
  }

  func invalidate() {
    listener.invalidate()
    queue.async {
      self.disconnect()
      self.connection?.invalidate()
      self.connection = nil
    }
  }

  func supportedServiceSources(for itemIdentifier: NSFileProviderItemIdentifier,
      completionHandler: @escaping ([NSFileProviderServiceSource]?, Error?) -> Void) -> Progress {
    completionHandler(itemIdentifier == .rootContainer ? [ServiceSource(listener)] : [], nil)
    return Progress(totalUnitCount: 0)
  }

  func listener(_ listener: NSXPCListener, shouldAcceptNewConnection candidate: NSXPCConnection) -> Bool {
    // The system vends the restricted endpoint only to an app that can manage this domain.
    guard candidate.effectiveUserIdentifier == getuid() else { return false }
    candidate.exportedInterface = NSXPCInterface(with: ClipboardProviderService.self)
    candidate.exportedObject = self
    candidate.remoteObjectInterface = NSXPCInterface(with: ClipboardProviderClient.self)
    candidate.invalidationHandler = { [weak self, weak candidate] in
      self?.queue.async { [weak self, weak candidate] in
        guard let self, let candidate, self.connection === candidate else { return }
        self.disconnect()
        self.connection = nil
      }
    }
    // There can only be one owner of the system clipboard in the containing app.
    return queue.sync {
      guard connection == nil else { return false }
      connection = candidate
      candidate.resume()
      return true
    }
  }

  private func disconnect() {
    for id in Array(downloads.keys) { end(id, success: false) }
    withdrawn.removeAll()
    removeItems(Array(items.keys))
  }

  func publish(_ manifest: Data, token: String, reply: @escaping (NSArray?) -> Void) {
    queue.async {
      guard self.connection != nil, UUID(uuidString: token) != nil,
            let entries = try? JSONDecoder().decode([ClipboardProvider.Entry].self, from: manifest),
            ClipboardProvider.valid(entries), self.items.count + entries.count + 1 <= 20_002
      else { reply(nil); return }
      // Previous copies of the same name can still be in use. Give each offer a distinct parent.
      let folder = Item(.init(relativePath: token, size: 0, isDirectory: true), token: token, index: -1)
      self.items[folder.itemIdentifier] = folder
      let indices = Dictionary(uniqueKeysWithValues: entries.enumerated().map { ($1.relativePath, $0) })
      var roots = [String]()
      for (index, entry) in entries.enumerated() {
        let parent = entry.relativePath.lastIndex(of: "/").flatMap {
          indices[String(entry.relativePath[..<$0])]
        }
        let item = Item(entry, token: token, index: index, parent: parent ?? -1)
        self.items[item.itemIdentifier] = item
        if parent == nil { roots.append(item.itemIdentifier.rawValue) }
      }
      self.changed()
      reply(roots as NSArray)
    }
  }

  func withdraw(_ token: String) {
    queue.async {
      self.withdrawn.insert(token)
      self.retire(token)
    }
  }

  private func retire(_ token: String) {
    guard withdrawn.contains(token), !downloads.values.contains(where: { $0.item.token == token }) else { return }
    // Let File Provider accept the last completed output before the item is deleted.
    queue.asyncAfter(deadline: .now() + 5) {
      guard self.withdrawn.remove(token) != nil else { return }
      self.removeItems(self.items.values.filter { $0.token == token }.map(\.itemIdentifier))
    }
  }

  private func removeItems(_ ids: [NSFileProviderItemIdentifier]) {
    guard !ids.isEmpty else { return }
    for id in ids { items.removeValue(forKey: id) }
    changed(removed: ids)
  }

  private func changed(removed: [NSFileProviderItemIdentifier] = []) {
    sequence += 1
    changes.append((sequence, removed))
    if changes.count > 16 { changes.removeFirst() }
    manager?.signalEnumerator(for: .workingSet) { _ in }
  }

  func enumerator(for containerItemIdentifier: NSFileProviderItemIdentifier,
                  request: NSFileProviderRequest) throws -> NSFileProviderEnumerator {
    Enumerator { [weak self] previous in
      guard let self else { return nil }
      return self.queue.sync {
        let anchor = NSFileProviderSyncAnchor(Data("\(self.generation):\(self.sequence)".utf8))
        let items = self.items.values.filter {
          containerItemIdentifier == .workingSet || $0.parentItemIdentifier == containerItemIdentifier
        }
        guard let previous else { return (items, [], anchor) }
        let value = String(decoding: previous.rawValue, as: UTF8.self)
        guard value.hasPrefix(self.generation + ":"),
              let since = Int(value.dropFirst(self.generation.count + 1)),
              since >= (self.changes.first?.sequence ?? 1) - 1, since <= self.sequence
        else { return nil }
        let removed = self.changes.filter { $0.sequence > since }.flatMap(\.removed)
        return (items, removed, anchor)
      }
    }
  }

  func item(for identifier: NSFileProviderItemIdentifier, request: NSFileProviderRequest,
      completionHandler: @escaping (NSFileProviderItem?, Error?) -> Void) -> Progress {
    queue.async {
      let item = identifier == .rootContainer ? self.root : self.items[identifier]
      completionHandler(item, item == nil ? NSFileProviderError(.noSuchItem) : nil)
    }
    return Progress(totalUnitCount: 0)
  }

  func fetchContents(for itemIdentifier: NSFileProviderItemIdentifier, version requestedVersion: NSFileProviderItemVersion?,
      request: NSFileProviderRequest,
      completionHandler: @escaping (URL?, NSFileProviderItem?, Error?) -> Void) -> Progress {
    let progress = Progress(totalUnitCount: 1)
    progress.isCancellable = true
    progress.kind = .file
    progress.fileOperationKind = .downloading
    let id = UUID().uuidString
    progress.cancellationHandler = { [weak self] in
      self?.queue.async { [weak self] in
        guard let self, self.downloads[id] != nil else { return }
        self.client?.cancel(id)
        self.end(id, success: false, error: CocoaError(.userCancelled))
      }
    }
    queue.async {
      guard request.isFileViewerRequest, !request.isSystemRequest, !progress.isCancelled,
            let item = self.items[itemIdentifier], !self.withdrawn.contains(item.token), let size = item.documentSize?.int64Value,
            let client = self.client, let directory = try? self.manager?.temporaryDirectoryURL(),
            self.downloads.count < 4
      else { completionHandler(nil, nil, NSFileProviderError(.serverUnreachable)); return }
      let url = directory.appendingPathComponent(id, isDirectory: false)
      do {
        try Data().write(to: url, options: .withoutOverwriting)
        let file = try FileHandle(forWritingTo: url)
        progress.totalUnitCount = max(1, size)
        self.downloads[id] = Download(progress, item, url, file, completionHandler)
        client.fetch(item.token, index: item.index, request: id)
      } catch {
        try? FileManager.default.removeItem(at: url)
        completionHandler(nil, nil, error)
      }
    }
    return progress
  }

  private var client: ClipboardProviderClient? {
    connection?.remoteObjectProxyWithErrorHandler { [weak self] _ in
      self?.queue.async { [weak self] in self?.disconnect() }
    } as? ClipboardProviderClient
  }

  func append(_ request: String, bytes: Data, reply: @escaping (Bool) -> Void) {
    queue.async {
      guard let download = self.downloads[request], !download.progress.isCancelled,
            !bytes.isEmpty, bytes.count <= ClipboardProvider.chunkLimit,
            Int64(bytes.count) <= (download.item.documentSize?.int64Value ?? 0) - download.bytes
      else { reply(false); return }
      do {
        try download.file.write(contentsOf: bytes)
        download.bytes += Int64(bytes.count)
        download.progress.completedUnitCount = download.bytes
        let seconds = Double(DispatchTime.now().uptimeNanoseconds - download.start.uptimeNanoseconds) / 1e9
        if seconds >= 1, let size = download.item.documentSize?.int64Value {
          let rate = Double(download.bytes) / seconds
          download.progress.throughput = max(1, Int(rate))
          download.progress.estimatedTimeRemaining = Double(size - download.bytes) / rate
        }
        reply(true)
      } catch {
        self.end(request, success: false, error: error)
        reply(false)
      }
    }
  }

  func finish(_ request: String, success: Bool, reply: @escaping (Bool) -> Void) {
    queue.async { reply(self.end(request, success: success)) }
  }

  @discardableResult
  private func end(_ id: String, success: Bool, error: Error? = nil) -> Bool {
    guard let download = downloads.removeValue(forKey: id) else { return false }
    download.progress.cancellationHandler = nil
    defer { retire(download.item.token) }
    do {
      try download.file.close()
      if success && !download.progress.isCancelled && download.item.documentSize?.int64Value == download.bytes {
        download.progress.completedUnitCount = download.progress.totalUnitCount
        download.completion(download.url, download.item, nil)
        return true
      }
    } catch {
      return fail(download, error)
    }
    return fail(download, error ?? NSFileProviderError(.serverUnreachable))
  }

  private func fail(_ download: Download, _ error: Error) -> Bool {
    try? FileManager.default.removeItem(at: download.url)
    download.completion(nil, nil, error)
    return false
  }

  func createItem(basedOn itemTemplate: NSFileProviderItem, fields: NSFileProviderItemFields,
      contents url: URL?, options: NSFileProviderCreateItemOptions, request: NSFileProviderRequest,
      completionHandler: @escaping (NSFileProviderItem?, NSFileProviderItemFields, Bool, Error?) -> Void) -> Progress {
    completionHandler(nil, [], false, CocoaError(.fileWriteNoPermission))
    return Progress(totalUnitCount: 0)
  }

  func modifyItem(_ item: NSFileProviderItem, baseVersion version: NSFileProviderItemVersion,
      changedFields: NSFileProviderItemFields, contents newContents: URL?, options: NSFileProviderModifyItemOptions,
      request: NSFileProviderRequest,
      completionHandler: @escaping (NSFileProviderItem?, NSFileProviderItemFields, Bool, Error?) -> Void) -> Progress {
    completionHandler(nil, [], false, CocoaError(.fileWriteNoPermission))
    return Progress(totalUnitCount: 0)
  }

  func deleteItem(identifier: NSFileProviderItemIdentifier, baseVersion version: NSFileProviderItemVersion,
      options: NSFileProviderDeleteItemOptions, request: NSFileProviderRequest,
      completionHandler: @escaping (Error?) -> Void) -> Progress {
    completionHandler(CocoaError(.fileWriteNoPermission))
    return Progress(totalUnitCount: 0)
  }
}
