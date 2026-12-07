export module Osmium.Update.Transaction;

import std;
import Osmium.Update.Models;

export namespace Osmium::Update
{
    bool RequiresUpdateRecovery(std::filesystem::path const& installRoot) noexcept;
    void RecoverUpdate(std::filesystem::path const& installRoot);
    void ApplyVerifiedUpdate(std::filesystem::path const& installRoot, std::filesystem::path const& workspace,
        WindowsRelease const& release, UpdateIndex const& index, UpdateProgressHandler const& progress = {});
}
