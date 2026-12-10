module;
#include <windows.h>
#include <wil/resource.h>

module Osmium.Core.WindowsFileClipboardService;

import std;
import winrt_base;
import Osmium.Core.AuxTransferChannel;
import Osmium.Core.AuxTransferTypes;
import Osmium.Core.ClipboardService;

namespace Osmium::Core
{
    struct WindowsFileClipboardService::Impl final
    {
        enum class MessageKind : std::uint8_t
        {
            Offer = 1, Withdraw, Request, Unavailable
        };
        enum class WorkKind : std::uint8_t
        {
            PublishSelection, SendMessage, ServeFiles
        };

        struct Selection final
        {
            // Keep paths and their clipboard sequence together so a delayed request cannot send a newer clipboard selection.
            std::uint32_t Revision{};
            std::uint32_t Sequence{};
            std::vector<std::filesystem::path> Paths;
        };

        struct Paste final
        {
            // Capture the exact foreground window and focused child; replay Ctrl+V only if the user still targets them.
            std::uint32_t RequestId{};
            std::uint32_t Sequence{};
            HWND Window{};
            HWND Focus{};
            std::chrono::steady_clock::time_point StartedAt{};
        };

        struct Work final
        {
            WorkKind Kind{};
            std::uint32_t Revision{};
            std::uint32_t RequestId{};
        };

        struct HookHandle final
        {
            HHOOK Value{};
            ~HookHandle()
            {
                if (Value) UnhookWindowsHookEx(Value);
            }
        };

        // FileClipboard controls use a fixed wire frame: one kind byte, a 32-bit offer revision, and a 32-bit request id.
        // 文件内容仍由 AuxTransferChannel 的批次协议传输；这里仅交换 Offer/Request 等轻量控制消息。
        static constexpr std::size_t MessageSize = 9;
        static constexpr DWORD_PTR ReplayMarker = 0x4F534D50;
        static constexpr auto RequestStartTimeout = std::chrono::seconds(12);
        static thread_local Impl* CurrentHookInstance;

        Impl(std::weak_ptr<AuxTransferChannel> channel, bool isController, bool outgoingAllowed)
            : Channel(std::move(channel)), IsController(isController), OutgoingAllowed(outgoingAllowed),
            ClipboardSequenceOnDeactivation(ClipboardService::SequenceNumber())
        {
            RequestWorker = std::jthread([this](std::stop_token stop)
                                         {
                                             RunRequestWorker(stop);
                                         });
            KeyboardHookThread = std::jthread([this](std::stop_token stop)
                                              {
                                                  RunKeyboardHook(stop);
                                              });
        }

        std::weak_ptr<AuxTransferChannel> Channel;
        const bool IsController{};
        const bool OutgoingAllowed{};
        std::mutex Mutex;
        std::condition_variable_any WorkChanged;
        std::deque<Work> WorkQueue;
        std::shared_ptr<Selection const> CurrentSelection;
        std::uint32_t Revision{};
        std::uint32_t RemoteRevision{};
        std::optional<std::uint32_t> OfferSequence;
        std::optional<Paste> PendingPaste;
        std::uint32_t NextRequest{};
        std::uint32_t LastServedRequest{};
        std::optional<std::uint32_t> ClipboardSequenceOnDeactivation;
        std::optional<std::uint32_t> LastClipboardWriteSequence;
        std::uintptr_t SessionWindowHandle{};
        DWORD HookThreadId{};
        bool Sending{};
        bool PublishQueued{};
        bool Disposed{};
        bool SwallowV{}; // Read and written only by the low-level keyboard-hook thread.
        std::jthread RequestWorker;
        std::jthread KeyboardHookThread;

        static bool IsNewer(std::uint32_t candidate, std::uint32_t current) noexcept
        {
            return static_cast<std::int32_t>(candidate - current) > 0;
        }

        static std::uint32_t NextNonzero(std::uint32_t& value) noexcept
        {
            ++value;
            if (!value) ++value;
            return value;
        }

        static void WriteU32(std::span<std::byte> bytes, std::size_t offset, std::uint32_t value) noexcept
        {
            for (unsigned shift = 0; shift < 32; shift += 8)
                bytes[offset + shift / 8] = static_cast<std::byte>(value >> shift);
        }

        static std::uint32_t ReadU32(std::span<std::byte const> bytes, std::size_t offset) noexcept
        {
            return std::to_integer<std::uint8_t>(bytes[offset]) |
                (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(bytes[offset + 1])) << 8) |
                (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(bytes[offset + 2])) << 16) |
                (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(bytes[offset + 3])) << 24);
        }

        static bool KeyDown(int virtualKey) noexcept
        {
            return (GetAsyncKeyState(virtualKey) & 0x8000) != 0;
        }

        static bool HasOtherModifiers() noexcept
        {
            return KeyDown(VK_SHIFT) || KeyDown(VK_MENU) || KeyDown(VK_LWIN) || KeyDown(VK_RWIN);
        }

        static HWND GetFocusedWindow(HWND window) noexcept
        {
            GUITHREADINFO info{ sizeof(GUITHREADINFO) };
            const DWORD thread = GetWindowThreadProcessId(window, nullptr);
            return thread && GetGUIThreadInfo(thread, &info) ? info.hwndFocus : nullptr;
        }

        static bool ReplayPaste() noexcept
        {
            std::array<INPUT, 4> input{};
            const bool controlAlreadyDown = KeyDown(VK_CONTROL);
            const std::size_t first = controlAlreadyDown ? 0 : 1;
            if (!controlAlreadyDown)
            {
                input[0].type = INPUT_KEYBOARD;
                input[0].ki.wVk = VK_CONTROL;
                input[0].ki.dwExtraInfo = ReplayMarker;
            }
            input[first].type = INPUT_KEYBOARD;
            input[first].ki.wVk = 'V';
            input[first].ki.dwExtraInfo = ReplayMarker;
            input[first + 1].type = INPUT_KEYBOARD;
            input[first + 1].ki.wVk = 'V';
            input[first + 1].ki.dwFlags = KEYEVENTF_KEYUP;
            input[first + 1].ki.dwExtraInfo = ReplayMarker;
            std::size_t count = first + 2;
            if (!controlAlreadyDown)
            {
                input[count].type = INPUT_KEYBOARD;
                input[count].ki.wVk = VK_CONTROL;
                input[count].ki.dwFlags = KEYEVENTF_KEYUP;
                input[count].ki.dwExtraInfo = ReplayMarker;
                ++count;
            }
            return SendInput(static_cast<UINT>(count), input.data(), sizeof(INPUT)) == count;
        }

        std::int64_t OutgoingLimit(AuxTransferChannel const& channel) const
        {
            if (!OutgoingAllowed) return 0;
            const auto features = channel.ReadFeatures();
            if (!features.CanSendFiles()) return 0;
            int limitMb = std::clamp(features.Local.MaxFileTransferMb, 1, 4096);
            if (features.Remote) limitMb = std::min(limitMb, std::clamp(features.Remote->MaxFileTransferMb, 1, 4096));
            return static_cast<std::int64_t>(limitMb) * 1024 * 1024;
        }

        bool CanReceiveFiles() const
        {
            if (auto channel = Channel.lock()) return channel->ReadFeatures().CanReceiveFiles();
            return false;
        }

        bool Send(MessageKind kind, std::uint32_t revision, std::uint32_t request = 0) noexcept
        {
            auto channel = Channel.lock();
            if (!channel) return false;
            std::array<std::byte, MessageSize> message{};
            message[0] = static_cast<std::byte>(kind);
            WriteU32(message, 1, revision);
            WriteU32(message, 5, request);
            try
            {
                static_cast<void>(channel->SendFileClipboard(message)); return true;
            }
            catch (...)
            {
                return false;
            }
        }

        void WithdrawSelection()
        {
            std::uint32_t revision{};
            {
                std::scoped_lock lock(Mutex);
                if (Disposed || !CurrentSelection) return;
                CurrentSelection.reset();
                revision = NextNonzero(Revision);
            }
            static_cast<void>(Send(MessageKind::Withdraw, revision));
        }

        bool PublishSelection()
        {
            const bool hasFiles = ClipboardService::HasDropFiles();
            {
                std::scoped_lock lock(Mutex);
                if (Disposed || PublishQueued || WorkQueue.size() >= 32) return hasFiles;
                PublishQueued = true;
                WorkQueue.push_back({ WorkKind::PublishSelection, 0, 0 });
            }
            WorkChanged.notify_one();
            return hasFiles;
        }

        void UpdateOfferFromClipboard()
        {
            const bool hasFiles = ClipboardService::HasDropFiles();
            if (!hasFiles)
            {
                WithdrawSelection();
                return;
            }

            auto channel = Channel.lock();
            const auto limit = channel ? OutgoingLimit(*channel) : 0;
            if (!channel || limit <= 0)
            {
                WithdrawSelection();
                return;
            }

            std::uint32_t sequence{};
            auto paths = ClipboardService::ReadDropFiles(&sequence);
            // Reading CF_HDROP can invoke delayed clipboard rendering, so verify the sequence again before publishing it.
            if (!paths || sequence != ClipboardService::SequenceNumber()) return;
            if (std::ranges::any_of(*paths, [](auto const& path)
                                    {
                                        return ClipboardService::IsInsideStagingDirectory(path);
                                    }))
            {
                WithdrawSelection();
                return;
            }

            std::uint32_t revision{};
            {
                std::scoped_lock lock(Mutex);
                if (Disposed) return;
                if (CurrentSelection && CurrentSelection->Sequence == sequence) return;
                revision = NextNonzero(Revision);
                CurrentSelection = std::make_shared<Selection const>(Selection{ revision, sequence, std::move(*paths) });
            }
            static_cast<void>(Send(MessageKind::Offer, revision));
        }

        bool QueueWork(Work work)
        {
            {
                std::scoped_lock lock(Mutex);
                if (Disposed || WorkQueue.size() >= 32) return false;
                WorkQueue.push_back(work);
            }
            WorkChanged.notify_one();
            return true;
        }

        void ServeRequest(std::uint32_t revision, std::uint32_t request)
        {
            auto channel = Channel.lock();
            if (!channel) return;
            const auto limit = OutgoingLimit(*channel);
            std::shared_ptr<Selection const> selection;
            {
                std::scoped_lock lock(Mutex);
                if (Disposed || !IsNewer(request, LastServedRequest)) return;
                LastServedRequest = request;
                if (CurrentSelection && CurrentSelection->Revision == revision) selection = CurrentSelection;
            }

            if (!selection || limit <= 0 || selection->Sequence != ClipboardService::SequenceNumber() ||
                channel->HasActiveOutgoingFileTransfer())
            {
                static_cast<void>(Send(MessageKind::Unavailable, revision, request));
                return;
            }

            bool rejected{};
            {
                std::scoped_lock lock(Mutex);
                rejected = Disposed || Sending;
                if (!rejected) Sending = true;
            }
            if (rejected)
            {
                static_cast<void>(Send(MessageKind::Unavailable, revision, request));
                return;
            }

            // Keep the session's single FileBatch lane released on every exit path.
            // RAII（资源获取即初始化）确保文件批次发送槽在成功、失败和异常路径上均被释放。
            const auto resetSending = wil::scope_exit([this]
                                                      {
                                                          std::scoped_lock lock(Mutex);
                                                          Sending = false;
                                                      });
            try
            {
                static_cast<void>(channel->SendFileBatch(selection->Paths, limit, request, false));
            }
            catch (...)
            {
                static_cast<void>(Send(MessageKind::Unavailable, revision, request));
            }
        }

        bool HandleMessage(std::span<std::byte const> message, std::optional<std::uint32_t> expectedSequence)
        {
            if (message.size() != MessageSize) return false;
            const auto kind = static_cast<MessageKind>(std::to_integer<std::uint8_t>(message[0]));
            const auto revision = ReadU32(message, 1);
            const auto request = ReadU32(message, 5);

            if (kind == MessageKind::Request)
                return request && QueueWork({ WorkKind::ServeFiles, revision, request });

            std::optional<std::uint32_t> offerToClear;
            {
                std::scoped_lock lock(Mutex);
                if (Disposed) return false;
                if (kind == MessageKind::Unavailable)
                {
                    if (PendingPaste && PendingPaste->RequestId == request) PendingPaste.reset();
                    return true;
                }
                if ((kind != MessageKind::Offer && kind != MessageKind::Withdraw) || !IsNewer(revision, RemoteRevision))
                    return true;
                RemoteRevision = revision;
                PendingPaste.reset();
                offerToClear = OfferSequence;
                OfferSequence.reset();
            }

            if (kind == MessageKind::Withdraw)
            {
                ClearOffer(offerToClear);
                return true;
            }

            std::optional<std::uint32_t> nextOffer;
            // Preserve newer user clipboard data if it changed while the remote offer was in flight.
            if (expectedSequence && CanReceiveFiles()) nextOffer = ClipboardService::SetFileOffer(*expectedSequence);
            if (!nextOffer)
            {
                ClearOffer(offerToClear);
                return true;
            }

            bool current{};
            {
                std::scoped_lock lock(Mutex);
                current = !Disposed && RemoteRevision == revision;
                if (current)
                {
                    OfferSequence = nextOffer;
                    LastClipboardWriteSequence = nextOffer;
                }
            }
            if (!current) ClearOffer(nextOffer);
            return true;
        }

        void ClearOffer(std::optional<std::uint32_t> sequence)
        {
            if (!sequence) return;
            std::uint32_t written{};
            ClipboardService::ClearFileOffer(*sequence, &written);
            if (written) RememberClipboardWrite(written);
        }

        bool ReceiveFiles(std::span<std::filesystem::path const> roots, std::uint32_t request,
                          std::optional<std::uint32_t> expectedSequence, std::uint32_t* writtenSequence)
        {
            if (roots.empty() || !CanReceiveFiles()) return false;
            if (!request)
            {
                std::uint32_t written{};
                const bool copied = expectedSequence && ClipboardService::WriteDropFiles(roots, expectedSequence, &written);
                if (copied)
                {
                    RememberClipboardWrite(written);
                    if (writtenSequence) *writtenSequence = written;
                }
                std::scoped_lock lock(Mutex);
                PendingPaste.reset();
                OfferSequence.reset();
                return false;
            }

            std::optional<Paste> paste;
            {
                std::scoped_lock lock(Mutex);
                if (Disposed || !PendingPaste || PendingPaste->RequestId != request) return false;
                paste = PendingPaste;
                PendingPaste.reset();
            }
            if (!ClipboardService::IsCurrentFileOffer(paste->Sequence)) return false;

            std::uint32_t written{};
            if (!ClipboardService::WriteDropFiles(roots, paste->Sequence, &written)) return false;
            {
                std::scoped_lock lock(Mutex);
                OfferSequence.reset();
                LastClipboardWriteSequence = written;
            }
            if (writtenSequence) *writtenSequence = written;

            const HWND window = paste->Window;
            const bool sameTarget = GetForegroundWindow() == window && GetFocusedWindow(window) == paste->Focus &&
                ClipboardService::SequenceNumber() == written && !HasOtherModifiers();
            // A completed transfer may outlive the original focus; never inject input into a different application.
            return sameTarget && ReplayPaste();
        }

        bool TryBeginPaste()
        {
            const HWND window = GetForegroundWindow();
            if (!window) return false;
            std::unique_lock lock(Mutex, std::try_to_lock);
            if (!lock.owns_lock() || Disposed ||
                (IsController && SessionWindowHandle && reinterpret_cast<std::uintptr_t>(window) == SessionWindowHandle) ||
                !OfferSequence || !ClipboardService::IsCurrentFileOffer(*OfferSequence)) return false;
            lock.unlock();
            if (!CanReceiveFiles()) return false;
            lock.lock();
            if (Disposed || !OfferSequence || !ClipboardService::IsCurrentFileOffer(*OfferSequence)) return false;

            auto channel = Channel.lock();
            const auto now = std::chrono::steady_clock::now();
            if (PendingPaste && (now - PendingPaste->StartedAt < RequestStartTimeout ||
                                 (channel && channel->HasIncomingFileRequest(PendingPaste->RequestId)))) return true;

            const auto request = NextNonzero(NextRequest);
            PendingPaste = Paste{ request, *OfferSequence, window, GetFocusedWindow(window), now };
            const auto revision = RemoteRevision;
            if (WorkQueue.size() >= 32)
            {
                PendingPaste.reset();
                return false;
            }
            WorkQueue.push_back({ WorkKind::SendMessage, revision, request });
            lock.unlock();
            WorkChanged.notify_one();
            return true;
        }

        bool OnKeyboard(WPARAM message, LPARAM data)
        {
            const auto* key = reinterpret_cast<KBDLLHOOKSTRUCT const*>(data);
            if (!key || key->vkCode != 'V' || key->dwExtraInfo == ReplayMarker) return false;
            if (message == WM_KEYUP && SwallowV)
            {
                SwallowV = false;
                return true;
            }
            if (message == WM_KEYDOWN)
            {
                SwallowV = KeyDown(VK_CONTROL) && !HasOtherModifiers() && TryBeginPaste();
                return SwallowV;
            }
            return false;
        }

        static LRESULT CALLBACK LowLevelKeyboardProc(int code, WPARAM message, LPARAM data) noexcept
        {
            if (code == HC_ACTION && CurrentHookInstance && CurrentHookInstance->OnKeyboard(message, data)) return 1;
            return CallNextHookEx(nullptr, code, message, data);
        }

        void RunKeyboardHook(std::stop_token stop)
        {
            MSG message{};
            PeekMessageW(&message, nullptr, WM_USER, WM_USER, PM_NOREMOVE);
            {
                std::scoped_lock lock(Mutex);
                HookThreadId = GetCurrentThreadId();
                if (Disposed || stop.stop_requested()) return;
            }

            CurrentHookInstance = this;
            HookHandle hook{ SetWindowsHookExW(WH_KEYBOARD_LL, &LowLevelKeyboardProc, GetModuleHandleW(nullptr), 0) };
            if (!hook.Value)
            {
                OutputDebugStringW(L"Osmium could not install the file-paste keyboard hook.\r\n");
                                   CurrentHookInstance = nullptr;
                std::scoped_lock lock(Mutex);
                HookThreadId = 0;
                return;
            }

            while (!stop.stop_requested())
            {
                const BOOL result = GetMessageW(&message, nullptr, 0, 0);
                if (result <= 0) break;
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }

            CurrentHookInstance = nullptr;
            std::scoped_lock lock(Mutex);
            HookThreadId = 0;
        }

        void RunRequestWorker(std::stop_token stop)
        {
            try
            {
                winrt::init_apartment(winrt::apartment_type::multi_threaded);
            }
            catch (...)
            {
                OutputDebugStringW(L"Osmium could not initialize the file-transfer worker apartment.\r\n");
                                   return;
            }
            const auto uninitialize = wil::scope_exit([]
                                                      {
                                                          winrt::uninit_apartment();
                                                      });
            while (!stop.stop_requested())
            {
                Work work;
                {
                    std::unique_lock lock(Mutex);
                    if (!WorkChanged.wait(lock, stop, [this]
                                          {
                                              return Disposed || !WorkQueue.empty();
                                          })) return;
                    if (Disposed || WorkQueue.empty()) return;
                    work = WorkQueue.front();
                    WorkQueue.pop_front();
                }
                if (work.Kind == WorkKind::ServeFiles) ServeRequest(work.Revision, work.RequestId);
                else if (work.Kind == WorkKind::SendMessage) static_cast<void>(Send(MessageKind::Request, work.Revision, work.RequestId));
                else
                {
                    {
                        std::scoped_lock lock(Mutex);
                        PublishQueued = false;
                    }
                    UpdateOfferFromClipboard();
                }
            }
        }

        void Stop() noexcept
        {
            std::optional<std::uint32_t> offer;
            DWORD hookThread{};
            try
            {
                {
                    std::scoped_lock lock(Mutex);
                    if (Disposed) return;
                    Disposed = true;
                    offer = OfferSequence;
                    OfferSequence.reset();
                    PendingPaste.reset();
                    CurrentSelection.reset();
                    WorkQueue.clear();
                    hookThread = HookThreadId;
                }
                RequestWorker.request_stop();
                KeyboardHookThread.request_stop();
                WorkChanged.notify_all();
                if (hookThread) PostThreadMessageW(hookThread, WM_QUIT, 0, 0);
                // Join both workers before the owning session stops its Aux channel, preventing late protocol sends.
                // join（等待线程退出）同时保证回调和钩子不会在会话资源释放后继续访问对象。
                if (KeyboardHookThread.joinable()) KeyboardHookThread.join();
                if (RequestWorker.joinable()) RequestWorker.join();
                ClearOffer(offer);
            }
            catch (...)
            {
            }
        }

        void SetSessionWindowHandle(std::uintptr_t window)
        {
            std::scoped_lock lock(Mutex);
            SessionWindowHandle = window;
        }

        void RememberClipboardOnDeactivation()
        {
            const auto sequence = ClipboardService::SequenceNumber();
            std::scoped_lock lock(Mutex);
            ClipboardSequenceOnDeactivation = sequence;
        }

        void RememberClipboardWrite(std::uint32_t sequence)
        {
            std::scoped_lock lock(Mutex);
            LastClipboardWriteSequence = sequence;
        }

        std::optional<std::uint32_t> IncomingClipboardSequence()
        {
            const auto sequence = ClipboardService::SequenceNumber();
            if (!IsController) return sequence;

            std::uintptr_t window{};
            std::optional<std::uint32_t> deactivated, lastWritten;
            {
                std::scoped_lock lock(Mutex);
                window = SessionWindowHandle;
                deactivated = ClipboardSequenceOnDeactivation;
                lastWritten = LastClipboardWriteSequence;
            }
            if ((window && reinterpret_cast<std::uintptr_t>(GetForegroundWindow()) == window) ||
                (deactivated && deactivated == sequence) || (lastWritten && lastWritten == sequence)) return sequence;
            return std::nullopt;
        }

        bool IsExpectedRequest(std::uint32_t requestId)
        {
            if (!requestId) return false;
            std::scoped_lock lock(Mutex);
            return !Disposed && PendingPaste && PendingPaste->RequestId == requestId &&
                ClipboardService::IsCurrentFileOffer(PendingPaste->Sequence);
        }
    };

    thread_local WindowsFileClipboardService::Impl* WindowsFileClipboardService::Impl::CurrentHookInstance{};

    WindowsFileClipboardService::WindowsFileClipboardService(std::weak_ptr<AuxTransferChannel> channel,
                                                             bool isController, bool outgoingAllowed)
        : impl_(std::make_unique<Impl>(std::move(channel), isController, outgoingAllowed))
    {
    }

    WindowsFileClipboardService::~WindowsFileClipboardService()
    {
        Stop();
    }

    void WindowsFileClipboardService::SetSessionWindowHandle(std::uintptr_t window)
    {
        impl_->SetSessionWindowHandle(window);
    }

    void WindowsFileClipboardService::RememberClipboardOnDeactivation()
    {
        impl_->RememberClipboardOnDeactivation();
    }

    void WindowsFileClipboardService::RememberClipboardWrite(std::uint32_t sequence)
    {
        impl_->RememberClipboardWrite(sequence);
    }

    std::optional<std::uint32_t> WindowsFileClipboardService::IncomingClipboardSequence()
    {
        return impl_->IncomingClipboardSequence();
    }

    bool WindowsFileClipboardService::IsExpectedRequest(std::uint32_t requestId)
    {
        return impl_->IsExpectedRequest(requestId);
    }

    bool WindowsFileClipboardService::PublishSelection()
    {
        return impl_ && impl_->PublishSelection();
    }

    bool WindowsFileClipboardService::HandleMessage(std::span<std::byte const> message,
                                                    std::optional<std::uint32_t> expectedSequence)
    {
        return impl_ && impl_->HandleMessage(message, expectedSequence);
    }

    bool WindowsFileClipboardService::ReceiveFiles(std::span<std::filesystem::path const> roots,
                                                   std::uint32_t requestId, std::optional<std::uint32_t> expectedSequence, std::uint32_t* writtenSequence)
    {
        return impl_ && impl_->ReceiveFiles(roots, requestId, expectedSequence, writtenSequence);
    }

    void WindowsFileClipboardService::Stop() noexcept
    {
        if (impl_) impl_->Stop();
    }
}
