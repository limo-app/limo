#include "backuptarget.h"

BackupTarget::BackupTarget(const std::filesystem::path& path,
                           const std::string& target_name,
                           const std::vector<std::string>& backup_names,
                           const std::vector<int>& active_members) :
  path(path), target_name(target_name), backup_names(backup_names), active_members(active_members)
{}
