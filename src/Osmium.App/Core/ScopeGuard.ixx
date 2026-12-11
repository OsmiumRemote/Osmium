export module Osmium.Core.ScopeGuard;

import std;

export namespace Osmium::Core
{
    template<typename F>
        requires std::invocable<F&>
    class ScopeGuard final
    {
    public:
        explicit ScopeGuard(F&& function) noexcept(std::is_nothrow_move_constructible_v<F>)
            : function_(std::move(function))
        {
        }

        ScopeGuard(ScopeGuard const&) = delete;
        ScopeGuard& operator=(ScopeGuard const&) = delete;

        ScopeGuard(ScopeGuard&& other) noexcept(std::is_nothrow_move_constructible_v<F>)
            : function_(std::move(other.function_)), active_(std::exchange(other.active_, false))
        {
        }

        ScopeGuard& operator=(ScopeGuard&&) = delete;

        ~ScopeGuard() noexcept
        {
            if (active_) std::invoke(function_);
        }

        void release() noexcept
        {
            active_ = false;
        }

    private:
        F function_;
        bool active_{ true };
    };

    template<typename F>
    ScopeGuard(F&&) -> ScopeGuard<std::decay_t<F>>;
}
