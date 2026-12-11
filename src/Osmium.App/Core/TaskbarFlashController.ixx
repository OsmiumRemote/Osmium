export module Osmium.Core.TaskbarFlashController;

import std;

export namespace Osmium::Core
{
    class TaskbarFlashController final
    {
    public:
        explicit TaskbarFlashController(std::uintptr_t windowHandle);
        ~TaskbarFlashController();
        TaskbarFlashController(TaskbarFlashController const&) = delete;
        TaskbarFlashController& operator=(TaskbarFlashController const&) = delete;
        bool IsRedActive() const noexcept;
        void SetSolidRed(std::uintptr_t windowHandle) noexcept;
        void NotifyWindowActivated(std::uintptr_t windowHandle, bool pointerActivated) noexcept;
        void Clear(std::uintptr_t windowHandle = 0) noexcept;

    private:
        struct Impl;
        std::unique_ptr<Impl> impl_;
    };
}
