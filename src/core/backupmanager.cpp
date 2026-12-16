#include "backupmanager.h"
#include "parseerror.h"
#include "pathutils.h"
#include <format>
#include <fstream>

namespace sfs = std::filesystem;
namespace pu = path_utils;


void BackupManager::addTarget(const sfs::path& path,
                              const std::string& name,
                              const std::vector<std::string>& backup_names)
{
  if(!sfs::exists(path))
    throw std::runtime_error(std::format("Path \"{}\" does not exist", path.string()));

  sfs::path trimmed_path = path;
  if(path.string().ends_with(sfs::path::preferred_separator))
    trimmed_path = path.string().erase(path.string().size() - 1, 1);
  for(const auto& target : targets_)
  {
    if(target.path == trimmed_path)
      throw std::runtime_error(std::format(
        "\"{}\" is already managed as \"{}\" by BackupManager", path.string(), target.target_name));
  }
  if(sfs::exists(getConfigPath(trimmed_path)))
    addTarget(trimmed_path);
  else
  {
    if(backup_names.empty())
      throw std::runtime_error("At least one backup name must be provided.");
    targets_.emplace_back(trimmed_path,
                          name,
                          std::vector<std::string>{ backup_names[0] },
                          std::vector<int>(num_profiles_, 0));
    for(int i = 1; i < backup_names.size(); i++)
      addBackup(targets_.size() - 1, backup_names[i]);
  }
  updateSettings();
}

void BackupManager::addTarget(const sfs::path& path)
{
  if(!sfs::exists(path))
    throw std::runtime_error(
      std::format("Backup target path \"{}\" does not exist.", path.string()));
  if(!sfs::exists(getConfigPath(path)))
    throw std::runtime_error(std::format("Could not find backup target settings file at \"{}\".",
                                         getConfigPath(path).string()));
  for(const auto& target : targets_)
  {
    if(target.path == path)
      throw std::runtime_error(std::format(
        "\"{}\" is already managed as \"{}\" by BackupManager", path.string(), target.target_name));
  }
  targets_.push_back({ path, "", {}, {} });
  updateState();
}

void BackupManager::addBackup(int target_id, const std::string& name, int source)
{
  if(target_id < 0 || target_id >= targets_.size())
    throw std::runtime_error(std::format("Invalid target id: {}", target_id));
  updateDirectories(target_id);
  auto& target = targets_[target_id];
  sfs::path source_path;
  if(source >= 0 && source < targets_[target_id].backup_names.size())
    source_path = getBackupPath(target_id, source);
  else
    source_path = getBackupPath(target_id, target.active_members[cur_profile_]);
  // Use reflink (CoW clone) where the filesystem supports it, falling back to a regular
  // recursive copy otherwise (limo-app/limo#232).
  pu::reflinkOrCopy(source_path, getBackupPath(target.path, target.backup_names.size()));
  target.backup_names.push_back(name);
  updateSettings();
}

void BackupManager::removeTarget(int target_id)
{
  if(target_id < 0 || target_id >= targets_.size())
    throw std::runtime_error(std::format("Invalid target id: {}", target_id));
  for(int backup = 0; backup < targets_[target_id].backup_names.size(); backup++)
  {
    if(backup == targets_[target_id].active_members[cur_profile_])
      continue;
    const auto path = getBackupPath(target_id, backup);
    sfs::remove_all(path);
  }
  const auto config_file = getConfigPath(targets_[target_id].path);
  sfs::remove(config_file);
  targets_.erase(targets_.begin() + target_id);
}

void BackupManager::removeBackup(int target_id, int backup_id, bool update_dirs)
{
  if(target_id < 0 || target_id >= targets_.size())
    throw std::runtime_error(std::format("Invalid target id: {}", target_id));
  if(update_dirs)
    updateDirectories(target_id);
  if(targets_[target_id].backup_names.size() == 1)
    throw std::runtime_error(
      std::format("No backups to remove for \"{}\"", targets_[target_id].target_name));
  auto& target = targets_[target_id];
  if(backup_id < 0 || backup_id >= target.backup_names.size())
    throw std::runtime_error(
      std::format("Invalid backup id: {} for target: {}", backup_id, target_id));

  if(target.active_members[cur_profile_] == backup_id)
    setActiveBackup(target_id, backup_id == 0 ? 1 : 0);
  sfs::path backup_path = getBackupPath(target.path, backup_id);
  sfs::remove_all(backup_path);
  for(int i = backup_id + 1; i < target.backup_names.size(); i++)
  {
    sfs::path cur_path = getBackupPath(target.path, i);
    if(sfs::exists(cur_path))
      sfs::rename(cur_path, getBackupPath(target.path, i - 1));
  }
  target.backup_names.erase(target.backup_names.begin() + backup_id);
  for(auto& member : target.active_members)
  {
    if(member == backup_id)
      member = 0;
    else if(member > backup_id)
      member--;
  }
  if(update_dirs)
    updateSettings();
}

void BackupManager::setActiveBackup(int target_id, int backup_id)
{
  if(target_id < 0 || target_id >= targets_.size())
    throw std::runtime_error(std::format("Invalid target id: {}", target_id));
  updateDirectories(target_id);
  auto& target = targets_[target_id];
  if(backup_id < 0 || backup_id >= target.backup_names.size())
    throw std::runtime_error(
      std::format("Invalid backup id: {} for target: \"{}\"", backup_id, target.target_name));
  swapActiveBackup(target, target.active_members[cur_profile_], backup_id);
  target.active_members[cur_profile_] = backup_id;
  updateSettings();
}

void BackupManager::swapActiveBackup(const BackupTarget& target, int active_id, int backup_id)
{
  if(active_id == backup_id)
    return;
  const sfs::path saved_active_path = getBackupPath(target.path, active_id);
  const sfs::path new_active_path = getBackupPath(target.path, backup_id);
  if(!sfs::exists(new_active_path))
    throw std::runtime_error(std::format(
      "Backup \"{}\" for target \"{}\" does not exist.", backup_id, target.target_name));
  if(pu::exists(saved_active_path))
    throw std::runtime_error("Backup already exists at " + saved_active_path.string());
  pu::exchangePaths(target.path, new_active_path);
  try
  {
    sfs::rename(new_active_path, saved_active_path);
  }
  catch(...)
  {
    pu::exchangePaths(target.path, new_active_path);
    throw;
  }
}

void BackupManager::setProfile(int profile)
{
  if(profile == cur_profile_)
    return;

  if(profile < 0 || profile >= num_profiles_)
    throw std::runtime_error(
      std::format("Invalid profile id {} while changing profile. There are {} profiles",
                  profile,
                  num_profiles_));

  size_t switched = 0;
  try
  {
    for(const auto& target : targets_)
    {
      swapActiveBackup(target, target.active_members[cur_profile_], target.active_members[profile]);
      switched++;
    }
  }
  catch(...)
  {
    while(switched > 0)
    {
      const auto& target = targets_[--switched];
      swapActiveBackup(target, target.active_members[profile], target.active_members[cur_profile_]);
    }
    throw;
  }
  cur_profile_ = profile;
}

void BackupManager::addProfile(int source)
{
  const bool copy_profile = source >= 0 && source < num_profiles_;
  num_profiles_++;
  if(cur_profile_ < 0 || cur_profile_ >= num_profiles_)
    cur_profile_ = 0;
  for(auto& target : targets_)
  {
    int active_id = copy_profile ? target.active_members[source] : 0;
    target.active_members.push_back(active_id);
  }
  updateSettings();
}

void BackupManager::removeProfile(int profile)
{
  if(profile < 0 || profile >= num_profiles_)
    throw std::runtime_error(
      std::format("Invalid profile id {} while removing profile. There are {} profiles",
                  profile,
                  num_profiles_));

  // If the currently active profile is being removed, switch away from it *before* erasing its
  // per-target entries. Erasing first would leave cur_profile_ pointing at a now-deleted slot,
  // and the subsequent setProfile() would read target.active_members[cur_profile_] out of bounds.
  if(profile == cur_profile_ && num_profiles_ > 1)
    setProfile(profile == 0 ? 1 : 0);

  num_profiles_--;
  for(auto& target : targets_)
    target.active_members.erase(target.active_members.begin() + profile);
  if(num_profiles_ <= 0)
    cur_profile_ = -1;
  else if(cur_profile_ > profile)
    cur_profile_--;
  updateSettings();
}

std::vector<BackupTarget> BackupManager::getTargets() const
{
  auto ret_targets = targets_;
  for(auto& target : ret_targets)
    target.cur_active_member = target.active_members[cur_profile_];
  return ret_targets;
}

void BackupManager::reset()
{
  targets_.clear();
  num_profiles_ = 0;
}

int BackupManager::getNumTargets()
{
  return targets_.size();
}

int BackupManager::getNumBackups(int target_id)
{
  return targets_.at(target_id).backup_names.size();
}

void BackupManager::setBackupName(int target_id, int backup_id, const std::string& name)
{
  targets_.at(target_id).backup_names.at(backup_id) = name;
  updateSettings();
}

void BackupManager::setBackupTargetName(int target_id, const std::string& name)
{
  targets_.at(target_id).target_name = name;
  updateSettings();
}

void BackupManager::overwriteBackup(int target_id, int source_backup, int dest_backup)
{
  const auto source_path = getBackupPath(target_id, source_backup);
  const auto dest_path = getBackupPath(target_id, dest_backup);
  if(source_backup == dest_backup)
    return;
  const pu::TemporaryDirectory temp(dest_path.parent_path());
  const auto replacement = temp.path / "backup";
  pu::reflinkOrCopy(source_path, replacement);
  if(pu::exists(dest_path))
    pu::exchangePaths(replacement, dest_path);
  else
    sfs::rename(replacement, dest_path);
}

void BackupManager::setLog(const std::function<void(Log::LogLevel, const std::string&)>& new_log)
{
  log_ = new_log;
}

void BackupManager::updateDirectories(int target_id)
{
  std::vector<int> missing_dirs;
  for(int backup_id = 0; backup_id < targets_[target_id].backup_names.size(); backup_id++)
  {
    if(!sfs::exists(getBackupPath(targets_[target_id].path, backup_id)) &&
       backup_id != targets_[target_id].active_members[cur_profile_])
      missing_dirs.push_back(backup_id);
  }

  for(int j = missing_dirs.size() - 1; j >= 0; j--)
  {
    log_(Log::LOG_WARNING,
         std::format("Could not find backup \"{}\" for target \"{}\".",
                     targets_[target_id].backup_names[missing_dirs[j]],
                     targets_[target_id].target_name));
    removeBackup(target_id, missing_dirs[j], false);
  }

  std::vector<sfs::path> extra_dirs;
  for(const auto& dir_entry : sfs::directory_iterator(targets_[target_id].path.parent_path()))
  {
    const auto file_name = dir_entry.path().filename();
    if(!file_name.has_extension() || file_name.extension().string() != BAK_EXTENSION)
      continue;
    if(!file_name.stem().has_extension())
      continue;
    std::string extension = file_name.stem().extension();
    if(sfs::path(file_name).stem().stem() != targets_[target_id].path.filename())
      continue;
    if(extension.starts_with("."))
      extension.replace(0, 1, "");
    if(extension.find_first_not_of("0123456789") != extension.npos)
      continue;
    int id;
    try
    {
      id = std::stoi(extension);
    }
    catch(const std::exception&)
    {
      // Un-parseable or overflowing ids are treated as unknown backups and moved aside.
      extra_dirs.push_back(dir_entry.path());
      continue;
    }
    if(id >= targets_[target_id].backup_names.size() ||
       id == targets_[target_id].active_members[cur_profile_])
      extra_dirs.push_back(dir_entry.path());
  }

  for(const auto& path : extra_dirs)
  {
    sfs::path new_path = path.string() + "OLD";
    int i = 0;
    while(sfs::exists(new_path))
      new_path = path.string() + "OLD" + std::to_string(i++);
    log_(Log::LOG_WARNING,
         std::format(
           "Unknown backup found at \"{}\". Moving to \"{}\".", path.string(), new_path.string()));
    sfs::rename(path, new_path);
  }
  updateSettings();
}

void BackupManager::updateDirectories()
{
  for(int target_id = 0; target_id < targets_.size(); target_id++)
    updateDirectories(target_id);
  updateSettings();
}

void BackupManager::updateState()
{
  for(auto& target : targets_)
  {
    const auto settings = readSettings(getConfigPath(target.path));
    const auto keys = { "path", "target_name", "backup_names", "active_members" };
    for(const auto& key : keys)
    {
      if(!settings.isMember(key))
        throw ParseError(std::format("\"{}\" is missing in \"{}\".", key, target.path.string()));
    }

    if(settings["path"].asString() != target.path.string())
      throw ParseError(std::format(
        "Invalid path \"{}\" in \"{}\"", settings["path"].asString(), target.path.string()));

    std::vector<std::string> new_names;
    auto names = settings["backup_names"];
    if(names.empty())
      throw ParseError(std::format("No backups found for \"{}\".", target.path.string()));
    for(int i = 0; i < names.size(); i++)
      new_names.push_back(names[i].asString());

    std::vector<int> new_active_members;
    auto active_members = settings["active_members"];
    for(int i = 0; i < active_members.size(); i++)
    {
      int member = active_members[i].asInt();
      if(member < 0 || member >= new_names.size())
        throw ParseError(
          std::format("Invalid active member\"{}\" in \"{}\".", member, target.path.string()));
      new_active_members.push_back(member);
    }
    if(new_active_members.size() != num_profiles_)
      throw ParseError(
        std::format("Failed to parse active_members in \"{}\".", target.path.string()));
    target.target_name = settings["target_name"].asString();
    target.backup_names = new_names;
    target.active_members = new_active_members;
  }
  updateDirectories();
}

void BackupManager::updateSettings()
{
  for(const auto& target : targets_)
  {
    Json::Value settings;
    settings["path"] = target.path.string();
    settings["target_name"] = target.target_name;
    for(int i = 0; i < target.backup_names.size(); i++)
      settings["backup_names"][i] = target.backup_names[i];
    for(int i = 0; i < target.active_members.size(); i++)
      settings["active_members"][i] = target.active_members[i];
    writeSettings(getConfigPath(target.path), settings);
  }
}

void BackupManager::writeSettings(const sfs::path& path, const Json::Value& settings) const
{
  const pu::TemporaryDirectory temp(path.parent_path());
  const auto pending = temp.path / "settings.json";
  std::ofstream file(pending, std::fstream::binary);
  file.exceptions(std::ios::failbit | std::ios::badbit);
  file << settings;
  file.close();
  sfs::rename(pending, path);
}

Json::Value BackupManager::readSettings(const sfs::path& path) const
{
  Json::Value settings;
  std::ifstream file(path, std::fstream::binary);
  if(!file.is_open())
    throw std::runtime_error("Error: Could not read from \"" + path.string() + "\".");
  file >> settings;
  file.close();
  return settings;
}

sfs::path BackupManager::getConfigPath(const sfs::path& path) const
{
  if(!path.has_parent_path())
    throw std::runtime_error("Creating backups of the filesystem root is not supported");

  sfs::path dest = path;
  if(path.string().ends_with("/"))
    dest = dest.parent_path();
  return dest.parent_path() /
         ("." + pu::getRelativePath(dest, dest.parent_path()) + JSON_EXTENSION);
}

sfs::path BackupManager::getBackupPath(const sfs::path& path, int backup) const
{
  return path.string() + "." + std::to_string(backup) + BAK_EXTENSION;
}

sfs::path BackupManager::getBackupPath(int target, int backup) const
{
  const auto& info = targets_.at(target);
  if(backup < 0 || backup >= info.backup_names.size())
    throw std::runtime_error(std::format("Invalid backup id: {} for target: {}", backup, target));
  const auto& file_path = info.path;
  if(info.active_members.at(cur_profile_) == backup)
    return file_path;
  return getBackupPath(file_path, backup);
}
