module;
#include <windows.h>
#include <shobjidl_core.h>
module Osmium.Core.TaskbarFlashController;

import std;

namespace Osmium::Core
{
    struct TaskbarFlashController::Impl final
    {
        explicit Impl(std::uintptr_t hwnd) : activeWindow(reinterpret_cast<HWND>(hwnd)) { }
        ~Impl() { Clear(activeWindow); if (taskbar) taskbar->Release(); }

        void EnsureTaskbar() noexcept
        {
            if (taskbar || taskbarTried) return;
            taskbarTried = true;
            ITaskbarList3* value{};
            if (SUCCEEDED(CoCreateInstance(CLSID_TaskbarList, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&value))) &&
                SUCCEEDED(value->HrInit())) taskbar = value;
            else if (value) value->Release();
        }

        void SetRed(HWND hwnd) noexcept
        {
            if (!hwnd || disposed) return;
            activeWindow = hwnd;
            redActive = true;
            ignoreCodeUntil = GetTickCount64() + 600;
            EnsureTaskbar();
            if (taskbar)
            {
                taskbar->SetProgressState(hwnd, TBPF_ERROR);
                taskbar->SetProgressValue(hwnd, 100, 100);
            }
        }

        void Clear(HWND hwnd) noexcept
        {
            HWND target = hwnd ? hwnd : activeWindow;
            if (!redActive && !target) return;
            redActive = false;
            ignoreCodeUntil = 0;
            if (target && taskbar) taskbar->SetProgressState(target, TBPF_NOPROGRESS);
            activeWindow = nullptr;
        }

        ITaskbarList3* taskbar{};
        HWND activeWindow{};
        ULONGLONG ignoreCodeUntil{};
        bool taskbarTried{};
        bool redActive{};
        bool disposed{};
    };

    TaskbarFlashController::TaskbarFlashController(std::uintptr_t windowHandle)
        : impl_(std::make_unique<Impl>(windowHandle)) { }
    TaskbarFlashController::~TaskbarFlashController() = default;
    bool TaskbarFlashController::IsRedActive() const noexcept { return impl_ && impl_->redActive; }
    void TaskbarFlashController::SetSolidRed(std::uintptr_t windowHandle) noexcept
    {
        if (impl_) impl_->SetRed(reinterpret_cast<HWND>(windowHandle));
    }
    void TaskbarFlashController::NotifyWindowActivated(std::uintptr_t windowHandle, bool pointerActivated) noexcept
    {
        if (!impl_ || !impl_->redActive) return;
        if (!pointerActivated && GetTickCount64() < impl_->ignoreCodeUntil) return;
        impl_->Clear(reinterpret_cast<HWND>(windowHandle));
    }
    void TaskbarFlashController::Clear(std::uintptr_t windowHandle) noexcept
    {
        if (impl_) impl_->Clear(reinterpret_cast<HWND>(windowHandle));
    }
}
