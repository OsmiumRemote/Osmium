#import <Flutter/FlutterViewController.h>

NS_ASSUME_NONNULL_BEGIN

@interface OsmiumViewController : FlutterViewController
@end

@interface OsmiumInputBridge : NSObject
@property (nonatomic, weak, nullable) UIWindowScene *scene;
@property (nonatomic, copy, nullable) void (^eventSink)(NSDictionary<NSString *, id> *);
- (void)setForeground:(BOOL)foreground NS_SWIFT_NAME(setForeground(_:));
- (BOOL)setPointerCapture:(BOOL)enabled NS_SWIFT_NAME(setPointerCapture(_:));
- (void)setKeyboardCapture:(BOOL)enabled NS_SWIFT_NAME(setKeyboardCapture(_:));
- (void)setRumbleLeft:(NSInteger)left right:(NSInteger)right NS_SWIFT_NAME(setRumble(left:right:));
@end

NS_ASSUME_NONNULL_END
