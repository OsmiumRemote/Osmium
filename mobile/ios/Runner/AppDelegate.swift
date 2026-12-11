import Flutter
import UIKit
import UserNotifications

@main
@objc class AppDelegate: FlutterAppDelegate, FlutterImplicitEngineDelegate {
  private var osmiumBridge: OsmiumNativeBridge?
  private let messageNotificationPresentation = MessageNotificationPresentation()

  func didInitializeImplicitFlutterEngine(_ engineBridge: FlutterImplicitEngineBridge) {
    UNUserNotificationCenter.current().delegate = messageNotificationPresentation
    GeneratedPluginRegistrant.register(with: engineBridge.pluginRegistry)
    if let registrar = engineBridge.pluginRegistry.registrar(forPlugin: "OsmiumNativeBridge") {
      osmiumBridge = OsmiumNativeBridge(registrar: registrar)
    }
  }
}

private final class MessageNotificationPresentation: NSObject, UNUserNotificationCenterDelegate {
  func userNotificationCenter(_ center: UNUserNotificationCenter, willPresent notification: UNNotification,
      withCompletionHandler complete: @escaping (UNNotificationPresentationOptions) -> Void) {
    guard notification.request.identifier.hasPrefix("osmium.message.") else {
      complete([])
      return
    }
    complete([.banner, .list])
  }
}
