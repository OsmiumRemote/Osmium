import AVFoundation
import CoreVideo
import Flutter
import UIKit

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
    case "readLocalClipboardText":
      let board = UIPasteboard.general
      let revision = board.changeCount
      guard !board.contains(pasteboardTypes: [remoteClipboardMarker]) else {
        result(nil)
        return
      }
      let text = board.string
      if board.changeCount == revision {
        result(text)
      } else {
        result(FlutterError(code: "clipboard_changed", message: nil, details: nil))
      }
    case "writeRemoteClipboardText":
      guard let text = args?["text"] as? String else { result(false); return }
      UIPasteboard.general.items = [["public.utf8-plain-text": text, remoteClipboardMarker: Data([1])]]
      result(true)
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
