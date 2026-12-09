export module Osmium.Core.EmbeddedClientSession;

import std;
import winrt_base;
import Osmium.Core.Engine;
import Osmium.Core.NativeEngineApi;
import Osmium.Core.OsmiumSettings;
import Osmium.Core.AuxTransferChannel;
import Osmium.Core.AuxTransferTypes;

export namespace Osmium::Core
{
    // The transport belongs to RemoteSessionCoordinator until WaitUntilFinished returns.
    // WinUI owns Start and Finish; the networking worker only requests cancellation.
    // The native callbacks have no user-data argument, so only one embedded client can be registered.
    class EmbeddedClientSession final : public std::enable_shared_from_this<EmbeddedClientSession>
    {
    public:
        struct Snapshot
        {
            OsmiumClientStats stats{};
            std::string hostStatus;
            std::string systemDisplay;
            std::string endReason;
            std::optional<AuxTransferProgress> transferProgress;
            std::uint64_t transferRevision{};
            bool firstFrame{};
            int cursorShape{-1};
            int cursorImageShape{-1}, cursorImageWidth{}, cursorImageHeight{}, cursorImageHotX{}, cursorImageHotY{};
            bool cursorImageHasColor{};
            std::uint64_t cursorImageRevision{};
            std::shared_ptr<std::vector<std::uint8_t> const> cursorImage;
        };

        EmbeddedClientSession(Engine& engine, std::wstring id, std::wstring deviceId,
            Engine::Transport transport, Engine::ClientProfile profile, OsmiumSettings preferences, bool viewOnly,
            std::shared_ptr<std::atomic_bool> automaticFallback = {})
            : engine_(engine), id_(std::move(id)), deviceId_(std::move(deviceId)), transport_(std::move(transport)),
              profile_(std::move(profile)), preferences_(std::move(preferences)), viewOnly_(viewOnly),
              automaticFallback_(automaticFallback ? std::move(automaticFallback) :
                  std::make_shared<std::atomic_bool>(preferences_.AutomaticRelayFallback)) {}

        EmbeddedClientSession(EmbeddedClientSession const&) = delete;
        EmbeddedClientSession& operator=(EmbeddedClientSession const&) = delete;

        bool Register()
        {
            std::scoped_lock lock(registryMutex_);
            if (active_.lock()) return false;
            active_ = shared_from_this();
            return true;
        }

        static std::shared_ptr<EmbeddedClientSession> Find(std::wstring_view id)
        {
            auto active = Active();
            return active && active->id_ == id ? active : nullptr;
        }

        void Unregister() noexcept
        {
            std::scoped_lock lock(registryMutex_);
            if (active_.lock().get() == this) active_.reset();
        }

        std::wstring const& Id() const noexcept { return id_; }
        std::wstring const& DeviceId() const noexcept { return deviceId_; }
        Engine::ClientProfile const& Profile() const noexcept { return profile_; }
        OsmiumSettings const& Preferences() const noexcept { return preferences_; }
        bool ViewOnly() const noexcept { return viewOnly_; }
        bool StopRequested() const noexcept { return stopRequested_.load(std::memory_order_acquire); }

        bool DesktopPairDisplayed()
        {
            std::scoped_lock lock(handleMutex_);
            return handle_ && phase_ == Phase::Running && !StopRequested() &&
                engine_.CallEmbedded<decltype(&Osmium_ClientIsDesktopPairDisplayed)>(
                    "Osmium_ClientIsDesktopPairDisplayed", handle_) != 0;
        }

        void SetAutomaticRelayFallback(bool enabled)
        {
            automaticFallback_->store(enabled, std::memory_order_release);
            engine_.SetAutomaticRelayFallback(transport_, enabled);
        }

        void AttachAux(std::shared_ptr<AuxTransferChannel> const& channel)
        {
            {
                std::scoped_lock lock(auxMutex_);
                aux_ = channel;
            }
            channel->SetProgressHandler([weak = weak_from_this()](AuxTransferProgress const& progress)
            {
                if (progress.TransferType != AuxTransferType::FileBatch && progress.TransferType != AuxTransferType::FileWorkspaceData &&
                    progress.TransferType != AuxTransferType::ClipboardText && progress.TransferType != AuxTransferType::ClipboardImage) return;
                if (auto self = weak.lock())
                {
                    try
                    {
                        std::scoped_lock lock(self->snapshotMutex_);
                        self->snapshot_.transferProgress = progress;
                        ++self->snapshot_.transferRevision;
                    }
                    catch (...) {}
                }
            });
        }

        std::optional<AuxFeatureState> ReadAuxFeatures() const
        {
            std::shared_ptr<AuxTransferChannel> channel;
            { std::scoped_lock lock(auxMutex_); channel = aux_.lock(); }
            return channel ? std::optional{channel->ReadFeatures()} : std::nullopt;
        }

        void SetAuxFeatures(bool clipboard, bool files)
        {
            std::shared_ptr<AuxTransferChannel> channel;
            { std::scoped_lock lock(auxMutex_); channel = aux_.lock(); }
            if (!channel || StopRequested()) return;
            auto config = channel->ReadFeatures().Local;
            config.SharedClipboardEnabled = clipboard;
            config.FileTransferEnabled = files;
            channel->SendFeatureConfig(config);
        }

        Snapshot ReadSnapshot() const
        {
            std::scoped_lock lock(snapshotMutex_);
            return snapshot_;
        }

        bool Start(void* panel, int width, int height, float scale)
        {
            std::unique_lock lock(handleMutex_);
            if (phase_ != Phase::Pending || StopRequested()) return false;
            phase_ = Phase::Starting;
            try
            {
                OsmiumClientCallbacks callbacks{};
                callbacks.onStarted = &OnStarted;
                callbacks.onStatsUpdated = &OnStats;
                callbacks.onEnded = &OnEnded;
                callbacks.onStatusJson = &OnStatus;
                auto config = profile_;
                config.showPerformanceOverlay = false;
                handle_ = engine_.StartClientEmbedded(transport_, panel, width, height, scale, config, callbacks);
                if (handle_)
                {
                    phase_ = Phase::Running;
                    engine_.CallEmbedded<decltype(&Osmium_ClientSetCursorShapeCallback)>(
                        "Osmium_ClientSetCursorShapeCallback", handle_, &OnCursor);
                    engine_.CallEmbedded<decltype(&Osmium_ClientSetCursorImageCallback)>(
                        "Osmium_ClientSetCursorImageCallback", handle_, &OnCursorImage);
                    return true;
                }
            }
            catch (...)
            {
                if (handle_)
                {
                    phase_ = Phase::Running;
                    lock.unlock();
                    Finish();
                    return false;
                }
            }
            phase_ = Phase::Finished;
            stopRequested_.store(true, std::memory_order_release);
            lock.unlock();
            finished_.notify_all();
            return false;
        }

        // Never call StopClientEmbedded on a native callback thread: it joins those threads.
        void RequestStop() noexcept
        {
            stopRequested_.store(true, std::memory_order_release);
            std::scoped_lock lock(handleMutex_);
            if (phase_ == Phase::Pending)
            {
                phase_ = Phase::Finished;
                finished_.notify_all();
            }
        }

        // Must run on the window dispatcher because native shutdown detaches the SwapChainPanel.
        void Finish() noexcept
        {
            stopRequested_.store(true, std::memory_order_release);
            void* handle{};
            {
                std::scoped_lock lock(handleMutex_);
                if (phase_ == Phase::Finished || phase_ == Phase::Stopping) return;
                phase_ = Phase::Stopping;
                handle = std::exchange(handle_, nullptr);
            }
            if (handle)
            {
                try
                {
                    engine_.CallEmbedded<decltype(&Osmium_StopClientEmbedded)>("Osmium_StopClientEmbedded", handle);
                }
                catch (...) {}
            }
            {
                std::scoped_lock lock(handleMutex_);
                phase_ = Phase::Finished;
            }
            finished_.notify_all();
        }

        bool WaitUntilFinished(std::stop_token stop = {})
        {
            std::unique_lock lock(handleMutex_);
            return finished_.wait(lock, stop, [this] { return phase_ == Phase::Finished; });
        }

        template <typename Function, typename... Args>
        void Invoke(char const* name, Args&&... args)
        {
            std::scoped_lock lock(handleMutex_);
            if (handle_ && phase_ == Phase::Running && !StopRequested())
                engine_.CallEmbedded<Function>(name, handle_, std::forward<Args>(args)...);
        }

        bool SendAux(std::span<std::uint8_t const> data)
        {
            if (data.empty() || data.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) return false;
            std::scoped_lock lock(handleMutex_);
            return handle_ && phase_ == Phase::Running && !StopRequested() &&
                engine_.CallEmbedded<decltype(&Osmium_ClientSendAuxData)>("Osmium_ClientSendAuxData",
                    handle_, data.data(), static_cast<int>(data.size())) != 0;
        }

    private:
        enum class Phase { Pending, Starting, Running, Stopping, Finished };

        static std::shared_ptr<EmbeddedClientSession> Active()
        {
            std::scoped_lock lock(registryMutex_);
            return active_.lock();
        }

        static void OnStarted(std::int32_t width, std::int32_t height, char const*, char const*) noexcept
        {
            if (auto self = Active())
            {
                std::scoped_lock lock(self->snapshotMutex_);
                self->snapshot_.stats.videoWidth = width;
                self->snapshot_.stats.videoHeight = height;
                self->snapshot_.firstFrame = true;
            }
        }

        static void OnStats(OsmiumClientStats const* stats) noexcept
        {
            if (!stats) return;
            if (auto self = Active())
            {
                std::scoped_lock lock(self->snapshotMutex_);
                self->snapshot_.stats = *stats;
                if (stats->renderedFrames > 0) self->snapshot_.firstFrame = true;
            }
        }

        static void OnEnded(std::int32_t, char const* message) noexcept
        {
            if (auto self = Active())
            {
                try
                {
                    std::scoped_lock lock(self->snapshotMutex_);
                    self->snapshot_.endReason = message ? message : "Remote session ended";
                }
                catch (...) {}
                // Native shutdown can be waiting for this callback to return.
                self->stopRequested_.store(true, std::memory_order_release);
            }
        }

        static void OnStatus(char const* json) noexcept
        {
            if (!json) return;
            if (auto self = Active())
            {
                try
                {
                    std::scoped_lock lock(self->snapshotMutex_);
                    if (std::string_view(json).starts_with("{\"systemDisplay\":")) self->snapshot_.systemDisplay = json;
                    else self->snapshot_.hostStatus = json;
                }
                catch (...) {}
            }
        }

        static void OnCursor(std::int32_t shape) noexcept
        {
            if (auto self = Active())
            {
                std::scoped_lock lock(self->snapshotMutex_);
                self->snapshot_.cursorShape = shape;
            }
        }

        static void OnCursorImage(std::int32_t shape, std::int32_t width, std::int32_t height,
            std::int32_t hotX, std::int32_t hotY, std::int32_t hasColor,
            std::uint8_t const* pixels, std::int32_t length) noexcept
        {
            if (length < 0 || length > 2 * 1024 * 1024 ||
                (length > 0 && (!pixels || width <= 0 || width > 512 || height <= 0 || height > 512 ||
                    hotX < 0 || hotX >= width || hotY < 0 || hotY >= height))) return;
            if (auto self = Active())
            {
                try
                {
                    std::shared_ptr<std::vector<std::uint8_t> const> image;
                    if (length > 0)
                        image = std::make_shared<std::vector<std::uint8_t> const>(pixels, pixels + length);
                    std::scoped_lock lock(self->snapshotMutex_);
                    self->snapshot_.cursorImageShape = shape;
                    self->snapshot_.cursorImageWidth = width;
                    self->snapshot_.cursorImageHeight = height;
                    self->snapshot_.cursorImageHotX = hotX;
                    self->snapshot_.cursorImageHotY = hotY;
                    self->snapshot_.cursorImageHasColor = hasColor != 0;
                    self->snapshot_.cursorImage = std::move(image);
                    ++self->snapshot_.cursorImageRevision;
                }
                catch (...) {}
            }
        }

        Engine& engine_;
        std::wstring id_;
        std::wstring deviceId_;
        Engine::Transport transport_; // borrowed native handle
        Engine::ClientProfile profile_;
        OsmiumSettings preferences_;
        bool viewOnly_{};
        std::shared_ptr<std::atomic_bool> automaticFallback_;
        std::atomic_bool stopRequested_{};
        std::mutex handleMutex_;
        std::condition_variable_any finished_;
        Phase phase_{Phase::Pending};
        void* handle_{};
        mutable std::mutex auxMutex_;
        std::weak_ptr<AuxTransferChannel> aux_;
        mutable std::mutex snapshotMutex_;
        Snapshot snapshot_;
        inline static std::mutex registryMutex_;
        inline static std::weak_ptr<EmbeddedClientSession> active_;
    };
}
