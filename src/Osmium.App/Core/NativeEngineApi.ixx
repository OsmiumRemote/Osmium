export module Osmium.Core.NativeEngineApi;

import std;

export
{
    struct OsmiumCapabilities
    {
        std::int32_t hasHardwareDecoder;
        std::int32_t hasHardwareEncoder;
        std::int32_t decoderSupportsH264;
        std::int32_t decoderSupportsHevc;
        std::int32_t decoderSupportsAv1;
        std::int32_t encoderSupportsH264;
        std::int32_t encoderSupportsHevc;
        std::int32_t encoderSupportsAv1;
        std::int32_t supportsHdr;
        std::int32_t maxWidth;
        std::int32_t maxHeight;
        char preferredDecoderName[64];
        char preferredEncoderName[64];

    };

    struct OsmiumDisplayInfo
    {
        std::int32_t index;
        std::int32_t width;
        std::int32_t height;
        std::int32_t refreshRate;
        std::int32_t left;
        std::int32_t top;
        std::int32_t isPrimary;
        char name[128];
        char deviceName[128];

    };

    struct OsmiumDesktopPairView
    {
        float sourceX, sourceY, sourceWidth, sourceHeight;
        float destinationX, destinationY, destinationWidth, destinationHeight;
        bool operator==(OsmiumDesktopPairView const&) const = default;
    };

    struct OsmiumVirtualDisplayInfo
    {
        std::uint32_t slotId;
        std::int32_t displayIndex;
        std::int32_t width;
        std::int32_t height;
        std::int32_t refreshRate;
        std::int32_t left;
        std::int32_t top;
        char deviceName[128];

    };

    struct OsmiumVirtualDisplayPlacement
    {
        std::int32_t left;
        std::int32_t top;
        std::int32_t width;
        std::int32_t height;
    };

    struct OsmiumAudioDeviceInfo
    {
        std::int32_t index;
        std::int32_t isDefault;
        char id[256];
        char name[256];

    };

    struct OsmiumGpuInfo
    {
        std::int32_t adapterIndex;
        std::uint32_t vendorId;
        std::uint32_t deviceId;
        std::uint32_t subSysId;
        std::uint32_t revision;
        std::uint32_t luidLow;
        std::int32_t luidHigh;
        std::uint32_t dedicatedVideoMemoryMb;
        std::int32_t supportsHardwareDecode;
        std::int32_t supportsHardwareEncode;
        std::int32_t isDefault;
        char id[96];
        char name[128];

    };

    struct OsmiumGamepadInfo
    {
        std::int32_t joystickIndex;
        std::int32_t instanceId;
        std::int32_t isGameController;
        std::int32_t buttonCount;
        std::int32_t axisCount;
        std::int32_t hatCount;
        char name[128];
        char guid[64];

    };

    struct OsmiumGamepadLiveState
    {
        std::int32_t connected;
        std::int32_t buttonsMask;
        std::int16_t axes[8];
        std::uint8_t hats[4];
        std::int32_t lastPressedButton;
        std::int32_t lastMovedAxis;
        std::int32_t lastMovedAxisDirection;

    };

    struct OsmiumClientStats
    {
        std::uint32_t receivedFrames;
        std::uint32_t decodedFrames;
        std::uint32_t renderedFrames;
        std::uint32_t droppedFrames;
        double fps;
        double bitrateMbps;
        double decodeLatencyMs;
        std::uint32_t rttMs;
        std::int32_t videoWidth;
        std::int32_t videoHeight;
        std::int32_t nativeWidth;
        std::int32_t nativeHeight;
        std::int32_t transportRoute;
        std::int32_t localPort;
        double packetLossPercent;
        std::uint64_t receivedPackets;
        std::uint64_t lostPackets;
        std::int32_t activeDisplayIndex;
        std::int32_t mouseMode;
        std::int32_t virtualMouseEngaged;
        std::int32_t enableHdr;
        std::int32_t enableYuv444;
        char codecName[32];
        char decoderName[64];
        char peerEndpoint[64];
        char localEndpoint[64];
        std::int32_t linkSilentMs;

    };

    struct OsmiumHostStats
    {
        std::uint32_t encodedFrames;
        std::uint32_t droppedFrames;
        double fps;
        double bitrateMbps;
        double encodeLatencyMs;
        std::uint32_t rttMs;
        std::int32_t captureWidth;
        std::int32_t captureHeight;
        std::int32_t transportRoute;
        char codecName[32];
        char encoderName[64];
        char peerEndpoint[64];

    };

    enum OsmiumHostAudioMode : std::int32_t
    {
        OSMIUM_HOST_AUDIO_DISABLED = 0,
        OSMIUM_HOST_AUDIO_MIXED = 1,
        OSMIUM_HOST_AUDIO_MUSIC = 2
    };

    struct OsmiumHostConfig
    {
        std::int32_t displayIndex;
        std::int32_t maxWidth;
        std::int32_t maxHeight;
        std::int32_t maxFps;
        std::int32_t maxBitrateKbps;
        std::int32_t codecPreference;
        std::int32_t encoderPreference;
        std::int32_t captureAudio;
        std::int32_t allowInputControl;
        std::int32_t captureCursor;
        std::int32_t allowRemoteDriverMgmt;
        std::int32_t requireLocalDriverConfirm;
        const char* preferredEncoderGpuId;
        const char* targetDisplayDeviceName;
        std::int32_t isExtendedDisplay;
        std::int32_t relayMaxBitrateKbps;
        std::int32_t wakeDisplayOnConnect;

    };

    struct OsmiumClientConfig
    {
        const char* windowTitle;
        std::int32_t targetWidth;
        std::int32_t targetHeight;
        std::int32_t fps;
        std::int32_t bitrateKbps;
        std::int32_t windowMode;
        std::int32_t codecPreference;
        std::int32_t decoderPreference;
        std::int32_t captureSysKeysMode;
        std::int32_t enableVsync;
        std::int32_t enableHdr;
        std::int32_t enableYuv444;
        std::int32_t showPerformanceOverlay;
        std::int32_t absoluteMouseMode;
        std::int32_t mouseMode;
        std::int32_t absoluteTouchMode;
        std::int32_t swapMouseButtons;
        std::int32_t reverseScrollDirection;
        std::int32_t multiController;
        std::int32_t swapFaceButtons;
        std::int32_t gamepadMouse;
        std::int32_t backgroundGamepad;
        std::int32_t muteOnFocusLoss;
        std::int32_t keepAwake;
        std::int32_t enableVirtualSpeaker;
        std::int32_t enableVirtualMic;
        const char* localMicDeviceId;
        const char* preferredDecoderGpuId;

    };

    using OsmiumLogCallback = void (*)(const char* message);
    using OsmiumLogContextCallback = void (*)(void* context, char const* message);
    using OsmiumClientStartedCallback = void (*)(std::int32_t width, std::int32_t height, const char* codecName,
                                                 const char* decoderName);
    using OsmiumClientStatsCallback = void (*)(const OsmiumClientStats* stats);
    using OsmiumClientEndedCallback = void (*)(std::int32_t reasonCode, const char* reasonMessage);
    using OsmiumClientStatusJsonCallback = void (*)(const char* statusJson);
    using OsmiumClientCursorShapeCallback = void (*)(std::int32_t shapeId);
    using OsmiumClientCursorImageCallback = void (*)(std::int32_t shapeId, std::int32_t width, std::int32_t height,
                                                     std::int32_t hotX, std::int32_t hotY, std::int32_t hasColor, std::uint8_t const* pixels, std::int32_t length);
    using OsmiumClientStartedContextCallback = void (*)(void* context, std::int32_t width, std::int32_t height,
                                                        char const* codecName, char const* decoderName);
    using OsmiumClientStatsContextCallback = void (*)(void* context, OsmiumClientStats const* stats);
    using OsmiumClientEndedContextCallback = void (*)(void* context, std::int32_t reasonCode, char const* reasonMessage);
    using OsmiumClientStatusJsonContextCallback = void (*)(void* context, char const* statusJson);
    using OsmiumClientCursorShapeContextCallback = void (*)(void* context, std::int32_t shapeId);
    using OsmiumClientCursorImageContextCallback = void (*)(void* context, std::int32_t shapeId, std::int32_t width,
                                                            std::int32_t height, std::int32_t hotX, std::int32_t hotY, std::int32_t hasColor,
                                                            std::uint8_t const* pixels, std::int32_t length);
    using OsmiumAuxDataContextCallback = void (*)(void* context, std::uint8_t const* data, std::int32_t length);
    using OsmiumHostStatsCallback = void (*)(const OsmiumHostStats* stats);
    using OsmiumHostEndedCallback = void (*)(std::int32_t reasonCode, const char* reasonMessage);
    using OsmiumHostEndedContextCallback = void (*)(void* context, std::int32_t reasonCode, const char* reasonMessage);
    using OsmiumHostDriverConfirmCallback = std::int32_t(*)(std::int32_t actionType);
    using OsmiumHostDriverConfirmContextCallback = std::int32_t(*)(void* context, std::int32_t actionType);
    using OsmiumAuxDataCallback = void (*)(const std::uint8_t* data, std::int32_t length);
    using OsmiumRelaySendContextCallback = std::int32_t(*)(void* context, const std::uint8_t* data, std::int32_t length, std::int32_t dropGroupId);

    struct OsmiumClientCallbacks
    {
        OsmiumClientStartedCallback onStarted;
        OsmiumClientStatsCallback onStatsUpdated;
        OsmiumClientEndedCallback onEnded;
        OsmiumLogCallback onLog;
        OsmiumClientStatusJsonCallback onStatusJson;
        OsmiumAuxDataCallback onAuxData;

    };

    struct OsmiumClientContextCallbacks
    {
        void* context;
        OsmiumClientStartedContextCallback onStarted;
        OsmiumClientStatsContextCallback onStatsUpdated;
        OsmiumClientEndedContextCallback onEnded;
        OsmiumLogContextCallback onLog;
        OsmiumClientStatusJsonContextCallback onStatusJson;
        OsmiumAuxDataContextCallback onAuxData;
        OsmiumClientCursorShapeContextCallback onCursorShape;
        OsmiumClientCursorImageContextCallback onCursorImage;
    };

    struct OsmiumHostCallbacks
    {
        OsmiumHostStatsCallback onStatsUpdated;
        OsmiumHostEndedCallback onEnded;
        OsmiumLogCallback onLog;
        OsmiumHostDriverConfirmCallback onConfirmDriverAction;
        OsmiumAuxDataCallback onAuxData;

    };

    struct OsmiumAdvancedTuning
    {
        std::int32_t kcpIntervalMs;
        std::int32_t kcpMinRtoMs;
        std::int32_t kcpWndSize;
        std::int32_t swapChainBufferCount;
        std::int32_t presentSyncMode;
        std::int32_t swDecodeThreads;
        std::int32_t hostGpuZeroCopyEncode;
        std::int32_t hostFecMode;
        std::int32_t hostCaptureMode;

    };


    extern "C"
    {
        __declspec(dllimport) std::int32_t Osmium_Init(const char* gameControllerDbPath, OsmiumLogCallback logCallback);
        __declspec(dllimport) void Osmium_Shutdown(void);

        __declspec(dllimport) std::int32_t Osmium_ProbeCapabilities(OsmiumCapabilities* outCaps);
        __declspec(dllimport) std::int32_t Osmium_EnumDisplays(OsmiumDisplayInfo* outDisplays, std::int32_t maxCount);
        __declspec(dllimport) std::int32_t Osmium_EnumMicDevices(OsmiumAudioDeviceInfo* outDevices, std::int32_t maxCount);
        __declspec(dllimport) std::int32_t Osmium_EnumGpus(OsmiumGpuInfo* outGpus, std::int32_t maxCount);
        __declspec(dllimport) std::int32_t Osmium_GetDriverStatus(std::int32_t* outHasUsbIp, std::int32_t* outIsElevated, std::int32_t* outIsSystem);
        __declspec(dllimport) std::int32_t Osmium_InstallVirtualDrivers(void);
        __declspec(dllimport) std::int32_t Osmium_UninstallVirtualDrivers(void);
        __declspec(dllimport) std::int32_t Osmium_GetVirtualDisplayDriverStatus(std::int32_t* outInstalled, std::int32_t* outReady, std::int32_t* outActiveCount);
        __declspec(dllimport) std::int32_t Osmium_InstallVirtualDisplayDriver(void);
        __declspec(dllimport) std::int32_t Osmium_UninstallVirtualDisplayDriver(void);
        __declspec(dllimport) std::int32_t Osmium_PlugVirtualDisplay(
            std::int32_t width,
            std::int32_t height,
            std::int32_t refreshHz,
            std::int32_t physicalWidthMm,
            std::int32_t physicalHeightMm,
            OsmiumVirtualDisplayInfo* outInfo);
        __declspec(dllimport) std::int32_t Osmium_UnplugVirtualDisplay(std::uint32_t slotId);
        __declspec(dllimport) void Osmium_UnplugAllVirtualDisplays(void);
        __declspec(dllimport) std::int32_t Osmium_RunSystemService(void);
        __declspec(dllimport) std::int32_t Osmium_RunOneShotSasService(void);
        __declspec(dllimport) std::int32_t Osmium_RunInputAgent(void);
        __declspec(dllimport) std::int32_t Osmium_InstallSystemService(void);
        __declspec(dllimport) std::int32_t Osmium_UninstallSystemService(void);
        __declspec(dllimport) std::int32_t Osmium_IsSystemServiceRunning(void);

        __declspec(dllimport) std::int32_t Osmium_GetConnectedGamepads(OsmiumGamepadInfo* outGamepads, std::int32_t maxCount);
        __declspec(dllimport) std::int32_t Osmium_PollGamepadState(std::int32_t joystickIndex, OsmiumGamepadLiveState* outState);
        __declspec(dllimport) std::int32_t Osmium_AddGamepadMapping(const char* mappingString);


        __declspec(dllimport) std::int32_t Osmium_CreateTransport(
            const char* stunHost,
            std::uint16_t stunPort,
            void** outTransport,
            char* outLocalCandidatesJson,
            std::int32_t jsonBufLen);


        __declspec(dllimport) std::int32_t Osmium_CreateLocalTransport(
            void** outTransport, char* outLocalCandidatesJson, std::int32_t jsonBufLen);


        __declspec(dllimport) void Osmium_SetNatPunchConservative(std::int32_t enabled);
        __declspec(dllimport) void Osmium_SetAdvancedTuning(const OsmiumAdvancedTuning* tuning);


        __declspec(dllimport) void Osmium_ConfigureTransportP2pUpgrade(
            void* transport, std::int32_t enabled, const char* stunHost, std::uint16_t stunPort,
            std::int32_t initialDelayMs, std::int32_t intervalMs);


        __declspec(dllimport) std::int32_t Osmium_GetTransportRoute(void* transport);
        __declspec(dllimport) std::int32_t Osmium_GetTransportLossSample(void* transport);
        __declspec(dllimport) void Osmium_SetAutomaticRelayFallback(void* transport, std::int32_t enabled);
        __declspec(dllimport) std::int32_t Osmium_GetDirectRecoveryState(void* transport);


        __declspec(dllimport) void Osmium_SetTransportPunchHint(
            void* transport, std::int32_t punchDelayMs, std::int32_t samePublicNetwork);

        __declspec(dllimport) void Osmium_CloseTransport(void* transport);
        __declspec(dllimport) void Osmium_DestroyTransport(void* transport);

        __declspec(dllimport) std::int32_t Osmium_ConnectPeerP2P(
            void* transport,
            const std::uint8_t* sessionToken16,
            std::int32_t localRole,
            const char* peerCandidatesJson,
            std::int32_t punchTimeoutMs,
            std::int32_t* outTransportRoute,
            char* outActiveEndpoint,
            std::int32_t endpointBufLen);

        __declspec(dllimport) std::int32_t Osmium_EnableTransportRelayWithContext(
            void* transport,
            const std::uint8_t* sessionToken16,
            std::int32_t localRole,
            OsmiumRelaySendContextCallback onSendRelay,
            void* context,
            const char* relayEndpointLabel);

        __declspec(dllimport) void Osmium_ClearTransportRelaySendContext(void* transport, void* context);

        __declspec(dllimport) std::int32_t Osmium_PushTransportRelayPacket(
            void* transport,
            const std::uint8_t* data,
            std::int32_t length);

        __declspec(dllimport) std::int32_t Osmium_PushTransportRelayBatch(
            void* transport,
            const std::uint8_t* batchData,
            std::int32_t batchLength);

        __declspec(dllimport) std::int32_t Osmium_SetTransportKey(void* transport, const std::uint8_t* aesKey32);
        __declspec(dllimport) std::int32_t Osmium_SetTransportEncryption(void* transport, std::int32_t enableEncryption);
        __declspec(dllimport) std::int32_t Osmium_SetTransportKcpEnabled(void* transport, std::int32_t enableKcp);
        __declspec(dllimport) std::int32_t Osmium_TransportGetKcpWaitSnd(void* transport);
        __declspec(dllimport) std::int32_t Osmium_TransportSendPacket(
            void* transport,
            std::uint8_t packetType,
            const std::uint8_t* payload,
            std::int32_t payloadLen);
        __declspec(dllimport) std::int32_t Osmium_TransportReceivePacket(
            void* transport,
            std::uint8_t* outPacketType,
            std::uint8_t* outPayload,
            std::int32_t maxPayloadLen,
            std::int32_t timeoutMs,
            std::int32_t* outPayloadLen);

        __declspec(dllimport) std::int32_t Osmium_AuthenticateClient(
            void* transport,
            const std::uint8_t* authTag32,
            const OsmiumClientConfig* requestedProfile,
            std::int32_t timeoutMs);

        __declspec(dllimport) std::int32_t Osmium_WaitClientAuthHost(
            void* transport,
            const std::uint8_t* expectedTempTag32,
            const std::uint8_t* expectedFixedTag32,
            std::int32_t hasFixedCode,
            std::int32_t timeoutMs,
            OsmiumClientConfig* outNegotiatedProfile);

        __declspec(dllimport) std::int32_t Osmium_StartHostSession(
            void* transport,
            const OsmiumHostConfig* config,
            const OsmiumClientConfig* negotiatedClientProfile,
            const OsmiumHostCallbacks* callbacks,
            void** outHostHandle);

        __declspec(dllimport) std::int32_t Osmium_StartHostSessionWithContext(
            void* transport,
            const OsmiumHostConfig* config,
            const OsmiumClientConfig* negotiatedClientProfile,
            const OsmiumHostCallbacks* callbacks,
            OsmiumHostEndedContextCallback onEnded,
            void* context,
            void** outHostHandle);

        __declspec(dllimport) std::int32_t Osmium_StartHostSessionWithDriverConfirmContext(
            void* transport,
            const OsmiumHostConfig* config,
            const OsmiumClientConfig* negotiatedClientProfile,
            const OsmiumHostCallbacks* callbacks,
            OsmiumHostDriverConfirmContextCallback onConfirmDriverAction,
            void* context,
            void** outHostHandle);

        __declspec(dllimport) void Osmium_StopHostSession(void* hostHandle);
        __declspec(dllimport) std::int32_t Osmium_AttachHostAudioTransport(void* hostHandle, void* audioTransport);
        __declspec(dllimport) void Osmium_HostAllowPrivacyScreen(void* hostHandle, const wchar_t* wallpaperPath);
        __declspec(dllimport) void Osmium_HostSetVirtualKeyboardPermission(void* hostHandle, std::int32_t allowed);
        __declspec(dllimport) std::int32_t Osmium_HostSendAuxData(void* hostHandle, const std::uint8_t* data, std::int32_t length);

        __declspec(dllimport) std::int32_t Osmium_StartClientEmbedded(
            void* transport,
            void* swapChainPanelIUnknown,
            std::int32_t initialWidth,
            std::int32_t initialHeight,
            float dpiScale,
            const OsmiumClientConfig* config,
            const OsmiumClientCallbacks* callbacks,
            void** outClientHandle);

        __declspec(dllimport) std::int32_t Osmium_StartClientEmbeddedWithContext(
            void* transport,
            void* swapChainPanelIUnknown,
            std::int32_t initialWidth,
            std::int32_t initialHeight,
            float dpiScale,
            OsmiumClientConfig const* config,
            OsmiumClientContextCallbacks const* callbacks,
            void** outClientHandle);

        __declspec(dllimport) void Osmium_StopClientEmbedded(void* clientHandle);
        __declspec(dllimport) std::int32_t Osmium_AttachClientAudioTransport(void* clientHandle, void* audioTransport);
        __declspec(dllimport) void Osmium_ClientResize(void* clientHandle, std::int32_t width, std::int32_t height, float dpiScale);

        /// Picture placement inside the client surface (#9).
        /// mode: 0 = fit (letterbox), 1 = stretch (fill), 2 = original (1:1 pixels).
        __declspec(dllimport) void Osmium_ClientSetDisplayMode(void* clientHandle, std::int32_t mode);

        /// Pan for the original-resolution mode; values are clamped to [-1, 1] and
        /// describe how far the hidden overflow is scrolled (0 = centred).
        __declspec(dllimport) void Osmium_ClientSetViewPan(void* clientHandle, float panX, float panY);
        __declspec(dllimport) void Osmium_ClientSetViewRotation(void* clientHandle, std::int32_t quarterTurns);
        __declspec(dllimport) void Osmium_ClientSwitchDisplay(void* clientHandle, std::int32_t displayIndex);
        __declspec(dllimport) void Osmium_ClientRequestDesktopPair(void* clientHandle, std::uint32_t requestId, std::int32_t enabled);
        __declspec(dllimport) void Osmium_ClientSetDesktopPairViews(void* clientHandle, std::int32_t enabled,
                                                                    OsmiumDesktopPairView const* first, OsmiumDesktopPairView const* second);
        __declspec(dllimport) std::int32_t Osmium_ClientIsDesktopPairDisplayed(void* clientHandle);
        __declspec(dllimport) void Osmium_ClientSetHostDisplaySetting(void* clientHandle, std::uint32_t displayToken,
                                                                      std::int32_t displayIndex, std::int32_t setting, std::int32_t value);
        __declspec(dllimport) void Osmium_ClientUpdateVideoParams(
            void* clientHandle,
            std::int32_t targetWidth,
            std::int32_t targetHeight,
            std::int32_t fps,
            std::int32_t bitrateKbps,
            std::int32_t enableHdr,
            std::int32_t enableYuv444);
        __declspec(dllimport) void Osmium_ClientSetMouseMode(void* clientHandle, std::int32_t mouseMode, std::int32_t hideHostCursor);
        __declspec(dllimport) void Osmium_ClientSetCursorShapeCallback(void* clientHandle, OsmiumClientCursorShapeCallback cb);
        __declspec(dllimport) void Osmium_ClientSetCursorImageCallback(void* clientHandle, OsmiumClientCursorImageCallback cb);
        __declspec(dllimport) void Osmium_ClientSetVirtualAudio(
            void* clientHandle,
            std::int32_t virtualSpeaker,
            std::int32_t virtualMic,
            const char* localMicDeviceId);
        __declspec(dllimport) void Osmium_ClientSendSystemAction(void* clientHandle, std::int32_t action);
        __declspec(dllimport) void Osmium_ClientSendKey(void* clientHandle, std::uint16_t vkCode, std::uint16_t scanCode, std::int32_t isDown,
                                                        std::int32_t isExtended);
        __declspec(dllimport) void Osmium_ClientSendKeyboardKey(void* clientHandle, std::uint16_t scanCode, std::uint16_t vkCode, std::int32_t edge, std::int32_t mapping);
        __declspec(dllimport) void Osmium_ClientResetKeyboard(void* clientHandle);
        __declspec(dllimport) void Osmium_ClientPreferVirtualKeyboard(void* clientHandle, std::int32_t preferred);
        __declspec(dllimport) void Osmium_ClientSendUnicodeText(void* clientHandle, const std::uint8_t* text, std::int32_t length);
        __declspec(dllimport) void Osmium_ClientSendMouseMove(void* clientHandle, std::int32_t isAbsolute, float xOrDeltaX, float yOrDeltaY);
        __declspec(dllimport) void Osmium_ClientSetMouseMotionMode(void* clientHandle, std::int32_t isAbsolute);
        __declspec(dllimport) void Osmium_ClientSendMouseButton(void* clientHandle, std::uint8_t button, std::int32_t isDown);

        __declspec(dllimport) void Osmium_ClientReleaseHeldInput(void* clientHandle, std::int32_t includeKeys);
        __declspec(dllimport) void Osmium_ClientSendMouseWheel(void* clientHandle, std::int16_t deltaX, std::int16_t deltaY);
        __declspec(dllimport) void Osmium_ClientPollInput(void* clientHandle, std::int32_t windowFocused);
        __declspec(dllimport) void Osmium_ClientSetOverlayVisible(void* clientHandle, std::int32_t visible);
        __declspec(dllimport) void Osmium_ClientSetVsync(void* clientHandle, std::int32_t enableVsync);
        /// Local playback volume in [0, 1]. It never reaches the host: the host keeps
        /// capturing and sending audio exactly as before.
        __declspec(dllimport) void Osmium_ClientSetOutputVolume(void* clientHandle, float volume);

        __declspec(dllimport) void Osmium_ClientSetMute(void* clientHandle, std::int32_t muted);
        __declspec(dllimport) std::int32_t Osmium_ClientSendAuxData(void* clientHandle, const std::uint8_t* data, std::int32_t length);

        __declspec(dllimport) std::int32_t Osmium_RunClientSession(
            void* transport,
            const OsmiumClientConfig* config,
            const OsmiumClientCallbacks* callbacks);

        __declspec(dllimport) std::int32_t Osmium_ClientSendSessionAuxData(const std::uint8_t* data, std::int32_t length);

        __declspec(dllimport) std::int32_t Osmium_GetVirtualDisplayPlacement(std::uint32_t slotId, OsmiumVirtualDisplayPlacement* placement);
        __declspec(dllimport) std::int32_t Osmium_RestoreVirtualDisplayPlacement(std::uint32_t slotId, const OsmiumVirtualDisplayPlacement* placement);
        __declspec(dllimport) std::int32_t Osmium_BeginHostDisplayBehavior(
            std::int32_t behavior, std::int32_t width, std::int32_t height, std::int32_t refreshHz, OsmiumVirtualDisplayInfo* outInfo);
        __declspec(dllimport) std::int32_t Osmium_EndHostDisplayBehavior(std::uint32_t slotId);
        __declspec(dllimport) std::int32_t Osmium_CreateLanTransport(std::uint32_t localAddress, void** outTransport, std::uint16_t* outPort);
        __declspec(dllimport) std::int32_t Osmium_ConnectLanTransport(
            void* transport, std::uint32_t peerAddress, std::uint16_t peerPort, std::int32_t localRole, const std::uint8_t* key32);
        __declspec(dllimport) std::int32_t Osmium_ResolveRelayProbeIpv4Route(
            std::uint32_t destination, std::uint32_t* outInterfaceIndex, std::uint32_t* outSource);
        __declspec(dllimport) void Osmium_EnableVideoRecovery(void* transport);
        __declspec(dllimport) std::int32_t Osmium_SetTransportRelayPreference(void* transport, std::int32_t enabled);
        __declspec(dllimport) void Osmium_HostSetFixedFrameRate(void* hostHandle, std::int32_t enabled);
        __declspec(dllimport) void Osmium_ClientSetSessionVirtualDisplay(
            void* clientHandle, std::uint32_t requestId, std::int32_t width, std::int32_t height, std::int32_t refreshRate);
        __declspec(dllimport) void Osmium_HostSetSessionVirtualDisplayPermission(void* hostHandle, std::int32_t allowed);
        __declspec(dllimport) void Osmium_StopClientSession(void);
        __declspec(dllimport) void Osmium_ToggleClientOverlay(void);

    }
}
