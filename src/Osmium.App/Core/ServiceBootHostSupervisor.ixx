export module Osmium.Core.ServiceBootHostSupervisor;

import std;
import Osmium.Core.ServiceAutoStart;

export namespace Osmium::Core
{
    class ServiceBootHostSupervisor final
    {
    public:
        ServiceBootHostSupervisor() = default;
        ~ServiceBootHostSupervisor();
        ServiceBootHostSupervisor(ServiceBootHostSupervisor const&) = delete;
        ServiceBootHostSupervisor& operator=(ServiceBootHostSupervisor const&) = delete;
        void Start();
        void Stop() noexcept;

    private:
        void Monitor(std::stop_token stopToken);
        bool IsChildAlive();
        void ReapIfExited();
        void StopChild(void* stopEvent);
        void LaunchChildInSession(std::uint32_t sessionId);
        static void EnablePrivilege(std::wstring_view name) noexcept;

        std::jthread worker_;
        void* hostProcess_{};
        std::uint32_t hostSessionId_{ 0xFFFFFFFF };
    };
}
