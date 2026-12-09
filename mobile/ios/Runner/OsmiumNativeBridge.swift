import AVFoundation
import CoreVideo
import Flutter
import UIKit
import UniformTypeIdentifiers


final class OsmiumNativeBridge: NSObject, FlutterStreamHandler, FlutterSceneLifeCycleDelegate {
  private let registry: FlutterTextureRegistry
  private let inputEvents = OsmiumInputEvents()
  private var video: OsmiumVideoTexture?
  private var linkSink: FlutterEventSink?
  private var pendingLink: String?
  private let remoteClipboardMarker = "org.osmium.clipboard.remote"

  init(registrar: FlutterPluginRegistrar) {
    registry = registrar.textures()
    super.init()

    let messenger = registrar.messenger()
    FlutterMethodChannel(name: "com.osmium.mobile/native", binaryMessenger: messenger)
      .setMethodCallHandler { [weak self] call, result in
        guard let self else { result(FlutterMethodNotImplemented); return }
        self.handle(call, result: result)
      }
    FlutterEventChannel(name: "com.osmium.mobile/deep_links", binaryMessenger: messenger)
      .setStreamHandler(self)
    FlutterEventChannel(name: "com.osmium.mobile/input_events", binaryMessenger: messenger)
      .setStreamHandler(inputEvents)
    registrar.addSceneDelegate(self)
  }

  func scene(
    _ scene: UIScene, willConnectTo session: UISceneSession,
    options connectionOptions: UIScene.ConnectionOptions?
  ) -> Bool {
    inputEvents.bridge.scene = scene as? UIWindowScene
    return self.scene(scene, openURLContexts: connectionOptions?.urlContexts ?? [])
  }

  func sceneDidBecomeActive(_ scene: UIScene) {
    inputEvents.bridge.scene = scene as? UIWindowScene
    inputEvents.bridge.setForeground(true)
  }

  func sceneWillResignActive(_ scene: UIScene) {
    inputEvents.bridge.setForeground(false)
  }

  func scene(_ scene: UIScene, openURLContexts contexts: Set<UIOpenURLContext>) -> Bool {
    let links = contexts.map(\.url).filter { $0.scheme?.lowercased() == "osmium" }
    for url in links { receiveLink(url) }
    return !links.isEmpty
  }

  private func receiveLink(_ url: URL) {
    if let linkSink {
      linkSink(url.absoluteString)
    } else {
      pendingLink = url.absoluteString
    }
  }

  func onListen(withArguments arguments: Any?, eventSink events: @escaping FlutterEventSink) -> FlutterError? {
    linkSink = events
    if let pendingLink {
      self.pendingLink = nil
      events(pendingLink)
    }
    return nil
  }

  func onCancel(withArguments arguments: Any?) -> FlutterError? {
    linkSink = nil
    return nil
  }

  private func handle(_ call: FlutterMethodCall, result: @escaping FlutterResult) {
    let args = call.arguments as? [String: Any]
    switch call.method {
    case "clipboardRevision":
      result(canAccessClipboard ? UIPasteboard.general.changeCount : nil)
    case "supportedClipboardFormats":
      result(NativeClipboardFormat.supported(args?["formats"]))
    case "readLocalClipboardContent":
      readClipboardContent(args, result: result)
    case "writeRemoteClipboardContent":
      result(writeClipboardContent(args))
    case "cancelPendingClipboardWrite":
      // Clipboard writes finish synchronously in the platform channel handler.
      result(nil)
    case "createSurface":
      video?.close()
      video = nil
      let texture = OsmiumVideoTexture(registry: registry)
      guard let textureId = texture.textureId, textureId >= 0 else {
        texture.close()
        result(FlutterError(code: "texture", message: "无法创建视频纹理", details: nil))
        return
      }
      video = texture
      try? configureAudio(microphone: false)
      result(["textureId": textureId, "surfaceHandleId": texture.surfaceId])
    case "rebindSurface":
      result(video?.surfaceId ?? 0)
    case "destroySurface":
      _ = inputEvents.bridge.setPointerCapture(false)
      video?.close()
      video = nil
      try? AVAudioSession.sharedInstance().setActive(false, options: .notifyOthersOnDeactivation)
      result(nil)
    case "setPointerCapture":
      result(inputEvents.bridge.setPointerCapture(args?["enabled"] as? Bool == true))
    case "setGamepadRumble":
      inputEvents.bridge.setRumble(left: args?["left"] as? Int ?? 0, right: args?["right"] as? Int ?? 0)
      result(nil)
    case "setMicrophoneAudioSession":
      let enabled = args?["enabled"] as? Bool == true
      guard video != nil else { result(false); return }
      do {
        try configureAudio(microphone: enabled)
        result(true)
      } catch {
        result(false)
      }
    case "getDeviceBrandModel":
      result(UIDevice.current.model)
    case "shareSessionDebugLog":
      result((args?["name"] as? String).map(shareSessionDebugLog) ?? false)
    case "getAppVersionCode":
      let build = Bundle.main.object(forInfoDictionaryKey: "CFBundleVersion") as? String
      result(build.flatMap { Int($0) })
    case "compressAvatar":
      let bytes = args?["bytes"] as? FlutterStandardTypedData
      result(bytes.flatMap { compressAvatar($0.data) })
    case "getInitialDeepLink":
      let link = pendingLink
      pendingLink = nil
      result(link)
    case "openExternalUrl":
      guard let raw = args?["url"] as? String, let url = URL(string: raw),
            let scheme = url.scheme?.lowercased(), ["https", "http"].contains(scheme) else {
        result(false)
        return
      }
      UIApplication.shared.open(url, options: [:]) { opened in result(opened) }
    default:
      result(FlutterMethodNotImplemented)
    }
  }

  private var canAccessClipboard: Bool {
    if let scene = inputEvents.bridge.scene {
      return scene.activationState == .foregroundActive
    }
    return UIApplication.shared.applicationState == .active
  }

  private func clipboardLimit(_ args: [String: Any]?) -> Int {
    min(NativeClipboardFormat.maxBytes, max(1, args?["maxBytes"] as? Int ?? NativeClipboardFormat.maxBytes))
  }

  private enum ClipboardRead {
    case bytes(Data)
    case size(Int)
    case unavailable
    case tooLarge
  }

  private func readClipboardContent(_ args: [String: Any]?, result: @escaping FlutterResult) {
    guard canAccessClipboard else { result(nil); return }
    let board = UIPasteboard.general
    let revision = board.changeCount
    if let expected = args?["expectedRevision"] as? Int, expected != revision {
      result(nil)
      return
    }
    guard board.numberOfItems == 1 else { result(nil); return }
    let types = board.types
    guard !types.contains(remoteClipboardMarker), !types.contains(where: NativeClipboardFormat.isFile),
          board.changeCount == revision, let provider = board.itemProviders.first else {
      result(nil)
      return
    }
    let limit = clipboardLimit(args)
    if args?["rawFormats"] as? Bool == true {
      let registered = provider.registeredTypeIdentifiers
      guard !registered.contains(remoteClipboardMarker),
            !registered.contains(where: NativeClipboardFormat.isFile) else { result(nil); return }
      let requested: Set<String>?
      if let raw = args?["requestedFormats"], !(raw is NSNull) {
        guard let names = raw as? [String], !names.isEmpty, names.count <= NativeClipboardFormat.maxCount,
              Set(names).count == names.count else { result(nil); return }
        requested = Set(names)
      } else {
        requested = nil
      }
      let declared = Set(types)
      let formats = registered.compactMap { type -> (format: String, identifier: String)? in
        guard declared.contains(type), let format = NativeClipboardFormat.name(for: type),
              requested?.contains(format) ?? true else { return nil }
        return (format: format, identifier: type)
      }
      guard !formats.isEmpty, formats.count <= NativeClipboardFormat.maxCount,
            requested.map({ formats.count == $0.count }) ?? true else { result(nil); return }
      readRawClipboardFormats(
        provider, formats: formats[...], board: board, revision: revision,
        describe: args?["describeFormats"] as? Bool == true, requireAll: requested != nil,
        remaining: limit, values: [:], order: [], result: result
      )
      return
    }

    let plainType = types.first { $0 == UTType.utf8PlainText.identifier }
      ?? types.first { UTType($0)?.conforms(to: .plainText) == true }
    let htmlType = types.first { UTType($0)?.conforms(to: .html) == true }
    guard let plainType else { result(nil); return }
    let finish: ([String: Any]?) -> Void = { [weak self] content in
      DispatchQueue.main.async {
        guard let self, self.canAccessClipboard, board.changeCount == revision,
              var content else { result(nil); return }
        content["revision"] = revision
        result(content)
      }
    }

    loadClipboardData(provider, type: plainType, limit: limit) { [weak self] read in
      guard let self, case let .bytes(data) = read, let text = self.clipboardText(data, type: plainType),
            text.utf8.count <= limit else { finish(nil); return }
      guard let htmlType else {
        finish(text.isEmpty ? nil : ["text": text])
        return
      }
      self.loadClipboardData(provider, type: htmlType, limit: limit - text.utf8.count) { read in
        guard case let .bytes(data) = read, let html = String(data: data, encoding: .utf8),
              !html.isEmpty else { finish(nil); return }
        finish(["text": text, "html": html])
      }
    }
  }

  private func readRawClipboardFormats(
    _ provider: NSItemProvider, formats: ArraySlice<(format: String, identifier: String)>,
    board: UIPasteboard, revision: Int, describe: Bool, requireAll: Bool, remaining: Int,
    values: [String: Any], order: [String], result: @escaping FlutterResult
  ) {
    guard canAccessClipboard, board.changeCount == revision else { result(nil); return }
    guard let first = formats.first else {
      let snapshot: [String: Any] = [
        "revision": revision, describe ? "formatSizes" : "formats": values, "formatOrder": order,
      ]
      result(values.isEmpty ? nil : snapshot)
      return
    }
    loadClipboardData(provider, type: first.identifier, limit: remaining, describe: describe) { [weak self] read in
      DispatchQueue.main.async {
        guard let self else { result(nil); return }
        var next = values
        var nextOrder = order
        var left = remaining
        switch read {
        case let .size(size):
          next[first.format] = size
          nextOrder.append(first.format)
        case .tooLarge:
          result(nil)
          return
        case let .bytes(data) where NativeClipboardFormat.canPublish(data, as: first.identifier):
          next[first.format] = FlutterStandardTypedData(bytes: data)
          nextOrder.append(first.format)
          left -= data.count
        default:
          if requireAll { result(nil); return }
        }
        self.readRawClipboardFormats(
          provider, formats: formats.dropFirst(), board: board, revision: revision,
          describe: describe, requireAll: requireAll, remaining: left,
          values: next, order: nextOrder, result: result
        )
      }
    }
  }

  private func loadClipboardData(
    _ provider: NSItemProvider, type: String, limit: Int, describe: Bool = false,
    completion: @escaping (ClipboardRead) -> Void
  ) {
    guard limit >= 0, provider.hasItemConformingToTypeIdentifier(type) else {
      completion(.unavailable)
      return
    }
    // The system removes the temporary representation when the callback returns.
    provider.loadFileRepresentation(forTypeIdentifier: type) { url, _ in
      guard let url,
            let values = try? url.resourceValues(forKeys: [.isRegularFileKey, .fileSizeKey]),
            values.isRegularFile == true, let size = values.fileSize, size >= 0
      else { completion(.unavailable); return }
      if describe && UTType(type)?.conforms(to: .url) != true {
        completion(.size(size))
        return
      }
      guard size <= limit else { completion(describe ? .unavailable : .tooLarge); return }
      guard let file = try? FileHandle(forReadingFrom: url) else { completion(.unavailable); return }
      defer { try? file.close() }
      do {
        let data = try file.read(upToCount: size + 1) ?? Data()
        guard data.count == size else { completion(.unavailable); return }
        if describe {
          completion(NativeClipboardFormat.canPublish(data, as: type) ? .size(size) : .unavailable)
        } else {
          completion(.bytes(data))
        }
      } catch {
        completion(.unavailable)
      }
    }
  }

  private func clipboardText(_ data: Data, type: String) -> String? {
    switch type {
    case UTType.utf16PlainText.identifier, UTType.utf16ExternalPlainText.identifier:
      return String(data: data, encoding: .utf16)
    default:
      return String(data: data, encoding: .utf8)
    }
  }

  private func writeClipboardContent(_ args: [String: Any]?) -> Bool {
    guard let expected = args?["expectedRevision"] as? Int,
          canAccessClipboard, UIPasteboard.general.changeCount == expected else { return false }
    let limit = clipboardLimit(args)
    var item: [String: Any] = [remoteClipboardMarker: Data([1])]
    if let formats = args?["formats"] {
      guard let validated = NativeClipboardFormat.validate(formats, limit: limit) else { return false }
      for (identifier, data) in validated { item[identifier] = data }
    } else {
      guard let type = args?["type"] as? String, type == "text" || type == "html" else { return false }
      guard let text = args?["text"] as? String, text.utf8.count <= limit else { return false }
      item[UTType.utf8PlainText.identifier] = text
      if type == "html" {
        guard let html = args?["html"] as? String, !html.isEmpty,
              html.utf8.count <= limit - text.utf8.count else { return false }
        item[UTType.html.identifier] = Data(html.utf8)
      } else if text.isEmpty {
        return false
      }
    }
    let board = UIPasteboard.general
    guard canAccessClipboard, board.changeCount == expected else { return false }
    board.setItems([item], options: [.localOnly: true])
    return true
  }

  private func shareSessionDebugLog(_ name: String) -> Bool {
    guard name.range(of: #"^osmium-session-[0-9]{1,18}\.log$"#, options: .regularExpression) != nil,
          let documents = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask).first,
          let root = inputEvents.bridge.scene?.windows.first(where: \.isKeyWindow)?.rootViewController
    else { return false }

    let directory = documents.appendingPathComponent("session-logs", isDirectory: true)
      .resolvingSymlinksInPath()
    let file = directory.appendingPathComponent(name).resolvingSymlinksInPath()
    var isDirectory: ObjCBool = false
    guard file.deletingLastPathComponent().path == directory.path,
          FileManager.default.fileExists(atPath: file.path, isDirectory: &isDirectory),
          !isDirectory.boolValue
    else { return false }

    var presenter = root
    while let presented = presenter.presentedViewController {
      presenter = presented
    }
    let activity = UIActivityViewController(activityItems: [file], applicationActivities: nil)
    if let popover = activity.popoverPresentationController {
      let bounds = presenter.view.bounds
      popover.sourceView = presenter.view
      popover.sourceRect = CGRect(x: bounds.midX, y: bounds.midY, width: 1, height: 1)
      popover.permittedArrowDirections = []
    }
    presenter.present(activity, animated: true)
    return true
  }

  private func compressAvatar(_ data: Data) -> String? {
    let side: CGFloat = 128
    guard let source = UIImage(data: data), source.size.width > 0, source.size.height > 0 else {
      return nil
    }
    let scale = side / min(source.size.width, source.size.height)
    let width = source.size.width * scale
    let height = source.size.height * scale
    let format = UIGraphicsImageRendererFormat()
    format.scale = 1
    let image = UIGraphicsImageRenderer(size: CGSize(width: side, height: side), format: format)
      .image { _ in
        source.draw(in: CGRect(x: (side - width) / 2, y: (side - height) / 2, width: width, height: height))
      }
    let qualities: [CGFloat] = [0.85, 0.65, 0.45]
    for quality in qualities {
      if let jpeg = image.jpegData(compressionQuality: quality), jpeg.count <= 48 * 1024 {
        return "data:image/jpeg;base64," + jpeg.base64EncodedString()
      }
    }
    return nil
  }

  private func configureAudio(microphone: Bool) throws {
    let audio = AVAudioSession.sharedInstance()
    let category: AVAudioSession.Category = microphone ? .playAndRecord : .playback
    if audio.category != category {
      try audio.setCategory(category, options: microphone ? [.defaultToSpeaker, .allowBluetooth] : [])
    }
    try audio.setActive(true)
  }
}

private final class OsmiumInputEvents: NSObject, FlutterStreamHandler {
  let bridge = OsmiumInputBridge()

  func onListen(withArguments arguments: Any?, eventSink events: @escaping FlutterEventSink) -> FlutterError? {
    bridge.eventSink = { event in events(event) }
    return nil
  }

  func onCancel(withArguments arguments: Any?) -> FlutterError? {
    bridge.eventSink = nil
    return nil
  }
}

private final class OsmiumVideoTexture: NSObject, FlutterTexture {
  private let registry: FlutterTextureRegistry
  private let frameLock = NSLock()
  private var framePending = false
  private(set) var textureId: Int64?
  private(set) var surfaceId: Int64 = 0

  init(registry: FlutterTextureRegistry) {
    self.registry = registry
    super.init()
    surfaceId = OsmiumMac_CreateFrameSink(Unmanaged.passUnretained(self).toOpaque()) { context in
      guard let context else { return }
      Unmanaged<OsmiumVideoTexture>.fromOpaque(context).takeUnretainedValue().frameReady()
    }
    textureId = registry.register(self)
  }

  private func frameReady() {
    frameLock.lock()
    if framePending {
      frameLock.unlock()
      return
    }
    framePending = true
    frameLock.unlock()
    DispatchQueue.main.async { [weak self] in
      guard let self else { return }
      self.frameLock.lock()
      self.framePending = false
      self.frameLock.unlock()
      if let id = self.textureId { self.registry.textureFrameAvailable(id) }
    }
  }

  func copyPixelBuffer() -> Unmanaged<CVPixelBuffer>? {
    OsmiumMac_CopyPixelBuffer(surfaceId).map { Unmanaged.passRetained($0) }
  }

  func close() {
    OsmiumMac_DestroyFrameSink(surfaceId)
    if let id = textureId, id >= 0 { registry.unregisterTexture(id) }
    textureId = nil
  }
}
