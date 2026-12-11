#import "GeneratedPluginRegistrant.h"
#import "OsmiumInputBridge.h"
#import <CoreVideo/CoreVideo.h>

int64_t OsmiumMac_CreateFrameSink(void *_Nullable context, void (*_Nonnull frameReady)(void *_Nullable));
void OsmiumMac_DestroyFrameSink(int64_t id);
CVPixelBufferRef _Nullable OsmiumMac_CopyPixelBuffer(int64_t id) CF_RETURNS_RETAINED;
const char *_Nonnull OsmiumMobile_GetBuildCommit(void);
