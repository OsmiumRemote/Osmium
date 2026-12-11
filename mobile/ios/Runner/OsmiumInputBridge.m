#import "OsmiumInputBridge.h"

#import <CoreHaptics/CoreHaptics.h>
#import <GameController/GameController.h>
#import <QuartzCore/CADisplayLink.h>
#include <math.h>

@interface OsmiumViewController ()
@property (nonatomic) BOOL requestsPointerLock;
@end

@implementation OsmiumViewController
- (BOOL)prefersPointerLocked {
    return self.requestsPointerLock;
}

- (void)setRequestsPointerLock:(BOOL)enabled {
    _requestsPointerLock = enabled;
    [self setNeedsUpdateOfPrefersPointerLocked];
}
@end

@implementation OsmiumInputBridge {
    GCMouse *_mouse;
    GCKeyboard *_keyboard;
    GCController *_controller;
    CADisplayLink *_mouseFrame;
    double _mouseX;
    double _mouseY;
    NSUInteger _heldButtons;
    BOOL _foreground;
    BOOL _pointerLocked;
    BOOL _keyboardCaptureRequested;
    NSMutableDictionary<GCHapticsLocality, CHHapticEngine *> *_engines;
    NSMutableDictionary<GCHapticsLocality, id<CHHapticPatternPlayer>> *_players;
}

- (instancetype)init {
    self = [super init];
    if (self) {
        _engines = [NSMutableDictionary dictionary];
        _players = [NSMutableDictionary dictionary];
        NSNotificationCenter *center = NSNotificationCenter.defaultCenter;
        for (NSNotificationName name in @[GCMouseDidConnectNotification, GCMouseDidDisconnectNotification,
                GCKeyboardDidConnectNotification, GCKeyboardDidDisconnectNotification,
                GCControllerDidConnectNotification, GCControllerDidDisconnectNotification]) {
            [center addObserver:self selector:@selector(devicesChanged:) name:name object:nil];
        }
        [center addObserver:self selector:@selector(pointerLockChanged:)
                      name:UIPointerLockStateDidChangeNotification object:nil];
    }
    return self;
}

- (void)dealloc {
    [NSNotificationCenter.defaultCenter removeObserver:self];
}

- (void)setEventSink:(void (^)(NSDictionary<NSString *, id> *))eventSink {
    _eventSink = [eventSink copy];
    [self refreshDevices];
}

- (void)setForeground:(BOOL)foreground {
    _foreground = foreground;
    if (!foreground) [self setPointerCapture:NO];
    [self refreshDevices];
}

- (void)setKeyboardCapture:(BOOL)enabled {
    if (_keyboardCaptureRequested == enabled) return;
    _keyboardCaptureRequested = enabled;
    [self refreshKeyboard];
}

- (void)refreshKeyboard {
    GCKeyboard *keyboard = _eventSink && _foreground && _keyboardCaptureRequested
        ? GCKeyboard.coalescedKeyboard : nil;
    if (_keyboard == keyboard) return;
    _keyboard.keyboardInput.keyChangedHandler = nil;
    _keyboard = keyboard;

    GCKeyboardInput *input = keyboard.keyboardInput;
    if (_eventSink) {
        _eventSink(@{@"kind": @"keyboard_capture", @"active": @(input != nil)});
    }
    if (!input) return;
    keyboard.handlerQueue = dispatch_get_main_queue();
    __weak OsmiumInputBridge *weakSelf = self;
    input.keyChangedHandler = ^(GCKeyboardInput *source, GCControllerButtonInput *button,
                                GCKeyCode keyCode, BOOL pressed) {
        OsmiumInputBridge *bridge = weakSelf;
        if (!bridge || bridge->_keyboard.keyboardInput != source || !bridge->_eventSink) return;
        bridge->_eventSink(@{@"kind": @"physical_hid_key", @"usage": @(keyCode), @"isDown": @(pressed)});
    };
}

- (void)devicesChanged:(NSNotification *)notification {
    if (NSThread.isMainThread) {
        [self refreshDevices];
    } else {
        dispatch_async(dispatch_get_main_queue(), ^{ [self refreshDevices]; });
    }
}

- (OsmiumViewController *)viewController {
    for (UIWindow *window in self.scene.windows) {
        if (window.isKeyWindow && [window.rootViewController isKindOfClass:OsmiumViewController.class]) {
            return (OsmiumViewController *)window.rootViewController;
        }
    }
    return nil;
}

- (BOOL)setPointerCapture:(BOOL)enabled {
    OsmiumViewController *controller = [self viewController];
    BOOL supported = controller != nil && _foreground && _mouse != nil && self.scene.pointerLockState != nil;
    controller.requestsPointerLock = enabled && supported;
    [self updatePointerLock];
    return !enabled || supported;
}

- (void)pointerLockChanged:(NSNotification *)notification {
    if (notification.userInfo[UIPointerLockStateSceneUserInfoKey] != self.scene) return;
    if (_pointerLocked && !self.scene.pointerLockState.isLocked) {
        [self viewController].requestsPointerLock = NO;
    }
    [self updatePointerLock];
}

- (void)updatePointerLock {
    BOOL locked = _foreground && _mouse != nil && [self viewController].requestsPointerLock
        && self.scene.pointerLockState.isLocked;
    if (locked == _pointerLocked) return;
    _pointerLocked = locked;
    if (locked) {
        _mouseFrame = [CADisplayLink displayLinkWithTarget:self selector:@selector(flushMouseMovement:)];
        _mouseFrame.preferredFramesPerSecond = self.scene.screen.maximumFramesPerSecond;
        [_mouseFrame addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
    } else {
        [_mouseFrame invalidate];
        _mouseFrame = nil;
        _mouseX = 0;
        _mouseY = 0;
        [self releaseMouseButtons];
    }
    if (_eventSink) _eventSink(@{@"kind": @"pointer_capture", @"active": @(locked)});
}

- (void)flushMouseMovement:(CADisplayLink *)frame {
    if (_eventSink && _pointerLocked && (_mouseX != 0 || _mouseY != 0)) {
        _eventSink(@{@"kind": @"pointer_delta", @"dx": @(_mouseX), @"dy": @(_mouseY)});
    }
    _mouseX = 0;
    _mouseY = 0;
}

static NSDictionary<NSNumber *, GCDeviceButtonInput *> *MouseButtons(GCMouseInput *input) {
    if (!input) return @{};
    NSMutableDictionary *buttons = [@{@1: input.leftButton} mutableCopy];
    buttons[@2] = input.middleButton;
    buttons[@3] = input.rightButton;
    for (NSUInteger i = 0; i < MIN(input.auxiliaryButtons.count, 2); i++) {
        buttons[@(i + 4)] = input.auxiliaryButtons[i];
    }
    return buttons;
}

- (void)sendMouseButton:(NSUInteger)button pressed:(BOOL)pressed {
    NSUInteger bit = 1u << button;
    if (((_heldButtons & bit) != 0) == pressed) return;
    _heldButtons = pressed ? (_heldButtons | bit) : (_heldButtons & ~bit);
    if (_eventSink) {
        _eventSink(@{@"kind": @"pointer_button", @"button": @(button), @"isDown": @(pressed)});
    }
}

- (void)releaseMouseButtons {
    for (NSUInteger button = 1; button <= 5; button++) [self sendMouseButton:button pressed:NO];
}

- (void)attachMouse:(GCMouse *)mouse {
    if (_mouse == mouse) return;
    [self releaseMouseButtons];
    _mouseX = 0;
    _mouseY = 0;
    GCMouseInput *old = _mouse.mouseInput;
    old.mouseMovedHandler = nil;
    old.scroll.valueChangedHandler = nil;
    for (GCDeviceButtonInput *button in MouseButtons(old).allValues) button.pressedChangedHandler = nil;
    _mouse = mouse;
    if (!mouse) {
        [self setPointerCapture:NO];
        return;
    }

    mouse.handlerQueue = dispatch_get_main_queue();
    GCMouseInput *input = mouse.mouseInput;
    __weak typeof(self) weakSelf = self;
    input.mouseMovedHandler = ^(GCMouseInput *source, float x, float y) {
        typeof(self) strongSelf = weakSelf;
        if (!strongSelf || !strongSelf->_pointerLocked || source != strongSelf->_mouse.mouseInput) return;
        strongSelf->_mouseX += x;
        strongSelf->_mouseY -= y;
    };
    input.scroll.valueChangedHandler = ^(GCControllerDirectionPad *scroll, float x, float y) {
        typeof(self) strongSelf = weakSelf;
        if (!strongSelf || !strongSelf->_pointerLocked || scroll != strongSelf->_mouse.mouseInput.scroll) return;
        [strongSelf flushMouseMovement:nil];
        if (strongSelf->_eventSink && (x != 0 || y != 0)) {
            strongSelf->_eventSink(@{@"kind": @"pointer_wheel", @"dx": @(lroundf(x * 120)),
                                      @"dy": @(lroundf(y * 120))});
        }
    };
    NSDictionary<NSNumber *, GCDeviceButtonInput *> *buttons = MouseButtons(input);
    __weak GCMouse *weakMouse = mouse;
    for (NSNumber *number in buttons) {
        buttons[number].pressedChangedHandler = ^(GCDeviceButtonInput *button, float value, BOOL pressed) {
            typeof(self) strongSelf = weakSelf;
            if (!strongSelf || !strongSelf->_pointerLocked || weakMouse != strongSelf->_mouse) return;
            [strongSelf flushMouseMovement:nil];
            [strongSelf sendMouseButton:number.unsignedIntegerValue pressed:pressed];
        };
    }
}

static int StickValue(float value) {
    return fabsf(value) < 0.08f ? 0 : (int)lroundf(fminf(1, fmaxf(-1, value)) * 32767);
}

- (void)sendGamepad:(GCExtendedGamepad *)pad {
    if (!_eventSink) return;
    int buttons = (pad.dpad.up.isPressed ? 0x0001 : 0)
        | (pad.dpad.down.isPressed ? 0x0002 : 0) | (pad.dpad.left.isPressed ? 0x0004 : 0)
        | (pad.dpad.right.isPressed ? 0x0008 : 0) | (pad.buttonMenu.isPressed ? 0x0010 : 0)
        | (pad.buttonOptions.isPressed ? 0x0020 : 0) | (pad.leftThumbstickButton.isPressed ? 0x0040 : 0)
        | (pad.rightThumbstickButton.isPressed ? 0x0080 : 0) | (pad.leftShoulder.isPressed ? 0x0100 : 0)
        | (pad.rightShoulder.isPressed ? 0x0200 : 0) | (pad.buttonA.isPressed ? 0x1000 : 0)
        | (pad.buttonB.isPressed ? 0x2000 : 0) | (pad.buttonX.isPressed ? 0x4000 : 0)
        | (pad.buttonY.isPressed ? 0x8000 : 0);
    _eventSink(@{@"kind": @"gamepad", @"controllerIndex": @0, @"connected": @(pad != nil ? 1 : 0),
                   @"buttonsMask": @(buttons), @"leftTrigger": @(lroundf(pad.leftTrigger.value * 255)),
                   @"rightTrigger": @(lroundf(pad.rightTrigger.value * 255)),
                   @"leftThumbX": @(StickValue(pad.leftThumbstick.xAxis.value)),
                   @"leftThumbY": @(StickValue(-pad.leftThumbstick.yAxis.value)),
                   @"rightThumbX": @(StickValue(pad.rightThumbstick.xAxis.value)),
                   @"rightThumbY": @(StickValue(-pad.rightThumbstick.yAxis.value))});
}

- (void)attachController:(GCController *)controller {
    if (_controller == controller) return;
    if (_controller) {
        _controller.extendedGamepad.valueChangedHandler = nil;
        [self sendGamepad:nil];
        [self setRumbleLeft:0 right:0];
        [_engines removeAllObjects];
    }
    _controller = controller;
    if (!controller) return;
    controller.handlerQueue = dispatch_get_main_queue();
    __weak typeof(self) weakSelf = self;
    controller.extendedGamepad.valueChangedHandler = ^(GCExtendedGamepad *pad, GCControllerElement *element) {
        typeof(self) strongSelf = weakSelf;
        if (strongSelf && pad == strongSelf->_controller.extendedGamepad) [strongSelf sendGamepad:pad];
    };
    [self sendGamepad:controller.extendedGamepad];
}

- (void)refreshDevices {
    BOOL listening = _eventSink != nil && _foreground;
    [self refreshKeyboard];
    NSArray<GCMouse *> *mice = listening ? GCMouse.mice : @[];
    [self attachMouse:(_mouse && [mice containsObject:_mouse] ? _mouse : mice.firstObject)];
    NSArray<GCController *> *controllers = listening ? GCController.controllers : @[];
    for (GCController *controller in controllers) {
        if (controller.extendedGamepad) {
            [self attachController:controller];
            return;
        }
    }
    [self attachController:nil];
}

- (void)playRumble:(NSInteger)strength locality:(GCHapticsLocality)locality {
    [_players[locality] stopAtTime:CHHapticTimeImmediate error:nil];
    [_players removeObjectForKey:locality];
    if (strength <= 0) return;
    CHHapticEngine *engine = _engines[locality] ?: [_controller.haptics createEngineWithLocality:locality];
    if (![engine startAndReturnError:nil]) {
        [_engines removeObjectForKey:locality];
        return;
    }
    _engines[locality] = engine;
    CHHapticEventParameter *intensity = [[CHHapticEventParameter alloc]
        initWithParameterID:CHHapticEventParameterIDHapticIntensity value:MIN(strength, 255) / 255.0f];
    // Match Android's timeout in case the stop packet is lost.
    CHHapticEvent *event = [[CHHapticEvent alloc] initWithEventType:CHHapticEventTypeHapticContinuous
        parameters:@[intensity] relativeTime:0 duration:0.6];
    CHHapticPattern *pattern = [[CHHapticPattern alloc] initWithEvents:@[event] parameters:@[] error:nil];
    if (!pattern) return;
    id<CHHapticPatternPlayer> player = [engine createPlayerWithPattern:pattern error:nil];
    if ([player startAtTime:CHHapticTimeImmediate error:nil]) _players[locality] = player;
}

- (void)setRumbleLeft:(NSInteger)left right:(NSInteger)right {
    if (!_controller.haptics) return;
    if (!_foreground || MAX(left, right) <= 0) {
        for (id<CHHapticPatternPlayer> player in _players.allValues) {
            [player stopAtTime:CHHapticTimeImmediate error:nil];
        }
        [_players removeAllObjects];
        return;
    }
    NSSet *supported = _controller.haptics.supportedLocalities;
    if ([supported containsObject:GCHapticsLocalityLeftHandle] &&
        [supported containsObject:GCHapticsLocalityRightHandle]) {
        [self playRumble:left locality:GCHapticsLocalityLeftHandle];
        [self playRumble:right locality:GCHapticsLocalityRightHandle];
    } else {
        [self playRumble:MAX(left, right) locality:GCHapticsLocalityDefault];
    }
}
@end
