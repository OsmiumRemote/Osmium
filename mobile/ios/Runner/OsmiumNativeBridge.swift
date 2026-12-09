import AVFoundation
import CoreVideo
import Flutter
import ImageIO
import UIKit
import UniformTypeIdentifiers

final class OsmiumNativeBridge: NSObject, FlutterStreamHandler, FlutterSceneLifeCycleDelegate {
  private let registry: FlutterTextureRegistry
  private let inputEvents = OsmiumInputEvents()
  private var video: OsmiumVideoTexture?
  private var linkSink: FlutterEventSink?
  private var pendingLink: String?
  private let remoteClipboardMarker = "org.osmium.clipboard.remote"
  private let clipboardByteLimit = 64 * 1024 * 1024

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
    min(clipboardByteLimit, max(1, args?["maxBytes"] as? Int ?? clipboardByteLimit))
  }

  private func isClipboardFileType(_ identifier: String) -> Bool {
    if identifier.hasPrefix("com.apple.DocumentManager.") ||
      identifier.hasPrefix("com.apple.fileprovider.") ||
      identifier == "com.apple.pasteboard.promised-file-url" ||
      identifier == "com.apple.NSURL.file-url" {
      return true
    }
    guard let type = UTType(identifier) else { return false }
    return type.conforms(to: .fileURL) || type.conforms(to: .directory) || type.conforms(to: .aliasFile)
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
    guard !types.contains(remoteClipboardMarker), !types.contains(where: isClipboardFileType) else {
      result(nil)
      return
    }
    let imageType = types.first { $0 == UTType.png.identifier }
      ?? types.first { UTType($0)?.conforms(to: .image) == true }
    let plainType = types.first { $0 == UTType.utf8PlainText.identifier }
      ?? types.first { UTType($0)?.conforms(to: .plainText) == true }
    let htmlType = types.first { UTType($0)?.conforms(to: .html) == true }
    guard imageType != nil || plainType != nil, board.changeCount == revision,
          let provider = board.itemProviders.first else { result(nil); return }
    let limit = clipboardLimit(args)
    let finish: ([String: Any]?) -> Void = { [weak self] content in
      DispatchQueue.main.async {
        guard let self, self.canAccessClipboard, board.changeCount == revision,
              var content else { result(nil); return }
        content["revision"] = revision
        result(content)
      }
    }

    if let imageType {
      loadClipboardData(provider, type: imageType, limit: limit) { [weak self] data in
        let png = data.flatMap { self?.normalizedClipboardImage($0, limit: limit) }
        finish(png.map { ["image": FlutterStandardTypedData(bytes: $0)] })
      }
    } else if let plainType {
      loadClipboardData(provider, type: plainType, limit: limit) { [weak self] data in
        guard let self, let data, let text = self.clipboardText(data, type: plainType),
              text.utf8.count <= limit else { finish(nil); return }
        guard let htmlType else {
          finish(text.isEmpty ? nil : ["text": text])
          return
        }
        self.loadClipboardData(provider, type: htmlType, limit: limit - text.utf8.count) { data in
          let html = data.flatMap { String(data: $0, encoding: .utf8) }
          guard let html, !html.isEmpty else { finish(nil); return }
          finish(["text": text, "html": html])
        }
      }
    }
  }

  private func loadClipboardData(
    _ provider: NSItemProvider, type: String, limit: Int, completion: @escaping (Data?) -> Void
  ) {
    guard limit > 0, provider.hasItemConformingToTypeIdentifier(type) else {
      completion(nil)
      return
    }
    // Read only the chosen representation, after checking its file size. The
    // system removes this temporary representation when the callback returns.
    provider.loadFileRepresentation(forTypeIdentifier: type) { url, _ in
      guard let url,
            let values = try? url.resourceValues(forKeys: [.isRegularFileKey, .fileSizeKey]),
            values.isRegularFile == true, let size = values.fileSize, (0...limit).contains(size),
            let file = try? FileHandle(forReadingFrom: url) else { completion(nil); return }
      defer { try? file.close() }
      do {
        let data = try file.read(upToCount: size + 1) ?? Data()
        completion(data.count == size ? data : nil)
      } catch {
        completion(nil)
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

  private func clipboardImageSource(_ data: Data) -> (CGImageSource, Int)? {
    guard let source = CGImageSourceCreateWithData(data as CFData, [kCGImageSourceShouldCache: false] as CFDictionary),
          let metadata = CGImageSourceCopyPropertiesAtIndex(source, 0, nil) as? [CFString: Any],
          let width = metadata[kCGImagePropertyPixelWidth] as? Int, width > 0,
          let height = metadata[kCGImagePropertyPixelHeight] as? Int, height > 0,
          width <= clipboardByteLimit / 4 / height else { return nil }
    return (source, max(width, height))
  }

  private func normalizedClipboardImage(_ data: Data, limit: Int) -> Data? {
    guard let (source, maxDimension) = clipboardImageSource(data) else { return nil }
    let options: [CFString: Any] = [
      kCGImageSourceThumbnailMaxPixelSize: maxDimension,
      kCGImageSourceCreateThumbnailFromImageAlways: true,
      kCGImageSourceCreateThumbnailWithTransform: true,
    ]
    let png = NSMutableData()
    guard let image = CGImageSourceCreateThumbnailAtIndex(source, 0, options as CFDictionary),
          let destination = CGImageDestinationCreateWithData(
            png as CFMutableData, UTType.png.identifier as CFString, 1, nil
          ) else {
      return nil
    }
    CGImageDestinationAddImage(destination, image, nil)
    return CGImageDestinationFinalize(destination) && png.length <= limit ? png as Data : nil
  }

  private func writeClipboardContent(_ args: [String: Any]?) -> Bool {
    guard let expected = args?["expectedRevision"] as? Int, let type = args?["type"] as? String,
          canAccessClipboard, UIPasteboard.general.changeCount == expected else { return false }
    let limit = clipboardLimit(args)
    var item: [String: Any] = [remoteClipboardMarker: Data([1])]
    switch type {
    case "text", "html":
      guard let text = args?["text"] as? String, text.utf8.count <= limit else { return false }
      item[UTType.utf8PlainText.identifier] = text
      if type == "html" {
        guard let html = args?["html"] as? String, !html.isEmpty,
              html.utf8.count <= limit - text.utf8.count else { return false }
        item[UTType.html.identifier] = Data(html.utf8)
      } else if text.isEmpty {
        return false
      }
    case "image":
      guard let image = args?["image"] as? FlutterStandardTypedData, image.data.count <= limit,
            let (source, _) = clipboardImageSource(image.data),
            CGImageSourceGetType(source) == UTType.png.identifier as CFString else { return false }
      item[UTType.png.identifier] = image.data
    default:
      return false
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
