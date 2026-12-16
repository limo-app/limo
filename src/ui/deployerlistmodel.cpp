#include "deployerlistmodel.h"
#include "colors.h"
#include "core/deployerentry.hpp"
#include "core/treeitem.h"
#include "modlistmodel.h"
#include "qmodelindexutils.h"

// Qt6 requires this type to be a registered metatype for the QVariant::setValue below; it was
// previously only declared in mainwindow.cpp's translation unit.
Q_DECLARE_METATYPE(std::vector<int>)

#include <QApplication>
#include <QBrush>

DeployerListModel::DeployerListModel(QObject* parent) : QAbstractItemModel(parent) {
}

QVariant DeployerListModel::headerData(int section, Qt::Orientation orientation, int role) const
{
  if(role == Qt::TextAlignmentRole && section == 2)
    return Qt::AlignLeft;
  if(role == Qt::DisplayRole)
  {
    if(orientation == Qt::Orientation::Vertical)
      return QString::number(section + 1);
    if(section == name_col)
      return QString("Name");
    if(section == id_col)
    {
      if(!deployer_info_.ids_are_source_references)
        return QString("ID");
      else
        return QString("Source Mod");
    }
    if(section == tags_col)
      return QString("Tags");
  }
  return QVariant();
}

int DeployerListModel::rowCount(const QModelIndex& parent) const
{
  if(!deployer_info_.root || parent.column() > 0)
    return 0;

  const auto parentItem = parent.isValid()
    ? qModelIndexToShared<TreeItem<DeployerEntry>>(parent)
    : deployer_info_.root;

  return parentItem->childCount();
}

int DeployerListModel::columnCount(const QModelIndex& parent) const
{
  return 3;
}

QVariant DeployerListModel::data(const QModelIndex& index, int role) const
{
  if (!index.isValid())
    return QVariant();
  const int row = index.row();
  const int col = index.column();
  auto entry = qModelIndexToShared<TreeItem<DeployerEntry>>(index);
  if(!entry)
    return QVariant();
  auto data = entry->getData();
  if(!data)
    return QVariant();
  // Separator and root nodes are plain DeployerEntry objects; only non-separator
  // nodes are actually DeployerModInfo. Forming the DeployerModInfo alias and reading
  // its derived members (id/enabled/sourceName/tags) for a separator/root node would
  // read past the underlying object, so only build it when it is safe to do so.
  std::shared_ptr<DeployerModInfo> modinfo =
    data->isSeparator
      ? nullptr
      : std::static_pointer_cast<DeployerModInfo>(data);
  if (role == Qt::CheckStateRole)
  {
    if (index.column() == name_col && !data->isSeparator)
      return modinfo->enabled ? Qt::Checked : Qt::Unchecked;
    else
      return QVariant();
  }
  if(role == Qt::ForegroundRole)
  {
    if(!modinfo || !text_colors_.contains(modinfo->id))
      return QApplication::palette().text();
    return text_colors_.at(modinfo->id);
  }
  if(role == Qt::DisplayRole)
  {
    if(col == name_col)
    {
      return data->name.c_str();
    }
    if(col == id_col)
    {
      if (!data->isSeparator) {
        const int id = modinfo->id;
        if(!deployer_info_.ids_are_source_references)
          return id;
        if(id == -1)
          return modinfo->sourceName.c_str();
        if(row < 0 || static_cast<size_t>(row) >= deployer_info_.source_mod_names_.size())
          return QString::number(id);
        return std::format("{} [{}]", deployer_info_.source_mod_names_[row], id).c_str();
      }
      return QString("");
    }
    if(col == tags_col)
    {
      auto tags = collectTags(entry);
      return tags.join(", ");
    }
  }
  if(role == mod_status_role)
  {
    if (!data->isSeparator) {
      return modinfo->enabled;
    } else {
      return false;
    }
  }
  if(role == ModListModel::mod_id_role)
  {
    if(!deployer_info_.ids_are_source_references && !data->isSeparator)
      return modinfo->id;
    return row;
  }
  if(role == ModListModel::mod_name_role || role == Qt::EditRole)
    return data->name.c_str();
  if(role == mod_tags_role)
  {
    QStringList tags = collectTags(entry);
    return tags;
  }
  if(role == ids_are_source_references_role)
    return deployer_info_.ids_are_source_references;
  if(role == source_mod_name_role)
  {
    if(deployer_info_.ids_are_source_references && !data->isSeparator)
      return modinfo->sourceName.c_str();
    else
      return data->name.c_str();
  }
  if(role == valid_mod_actions_role)
  {
    QVariant var;
    if(row >= 0 && static_cast<size_t>(row) < deployer_info_.valid_mod_actions.size())
      var.setValue(deployer_info_.valid_mod_actions[row]);
    else
      var.setValue(std::vector<int>());
    return var;
  }
  if (role == ModListModel::expansion_role) {
    if (deployer_info_.supports_expandable) {
      if (data->isSeparator) {
      return data->isExpanded;
      } else {
      return false; // Non-separator items are not expandable
      }
    }
    return false;
  }
  return QVariant();
}

void DeployerListModel::setDeployerInfo(const DeployerInfo& info)
{
  beginResetModel();
  deployer_info_ = info;
  text_colors_.clear();
  for(int group = 0; group < info.conflict_groups.size(); group++)
  {
    for(int mod_id : info.conflict_groups[group])
    {
      QBrush color(group % 2 == 0 ? colors::LIGHT_BLUE : colors::ORANGE);
      if(group == info.conflict_groups.size() - 1)
        color = QApplication::palette().text();
      text_colors_[mod_id] = color;
    }
  }
  endResetModel();
}

bool DeployerListModel::hasSeparateDirs() const
{
  return deployer_info_.separate_profile_dirs;
}

bool DeployerListModel::hasIgnoredFiles() const
{
  return deployer_info_.has_ignored_files;
}

bool DeployerListModel::usesUnsafeSorting() const
{
  return deployer_info_.uses_unsafe_sorting;
}

QModelIndex DeployerListModel::index(int row, int column, const QModelIndex &parent) const
{
  if (!hasIndex(row, column, parent))
    return {};

  auto parentItem = parent.isValid()
    ? qModelIndexToShared<TreeItem<DeployerEntry>>(parent)
    : deployer_info_.root;

  if (auto childItem = parentItem->child(row).get())
    return createIndex(row, column, childItem);
  return {};
}

QModelIndex DeployerListModel::parent(const QModelIndex &index) const
{
  if (!index.isValid())
    return {};

  auto childItem = qModelIndexToShared<TreeItem<DeployerEntry>>(index);
  auto parentItem = childItem->parent();

  return (parentItem != deployer_info_.root) && (parentItem != nullptr)
  ? createIndex(parentItem->row(), 0, parentItem.get()) : QModelIndex{};
}

bool DeployerListModel::hasChildren(const QModelIndex& parent) const
{
  return rowCount(parent) > 0;
}

bool DeployerListModel::setData(const QModelIndex& index, const QVariant& value, int role)
{
  if(index.model() != this || index.column() != name_col)
    return false;
  const auto item = qModelIndexToShared<TreeItem<DeployerEntry>>(index)->getData();
  if(role == Qt::CheckStateRole && !item->isSeparator)
  {
    const auto mod = std::static_pointer_cast<DeployerModInfo>(item);
    const bool enabled = value.toInt() == Qt::Checked;
    if(enabled == mod->enabled)
      return false;
    mod->enabled = enabled;
    emit dataChanged(index, index, { Qt::CheckStateRole, mod_status_role });
    emit modStatusChanged(deployer_info_.is_autonomous ? index.row() : mod->id, enabled);
    return true;
  }
  if(role != Qt::EditRole || !item->isSeparator)
    return false;
  item->name = value.toString().toStdString();
  emit dataChanged(index, index, { Qt::DisplayRole, Qt::EditRole });
  emit orderChanged();
  return true;
}

bool DeployerListModel::moveRows(const QModelIndex& source_parent, int row, int count,
                                 const QModelIndex& destination_parent, int position)
{
  const auto valid_parent = [this](const QModelIndex& index) {
    return !index.isValid() ||
           (index.model() == this && index.column() == 0 && isSeparator(index));
  };
  if(!deployer_info_.supports_reordering || count != 1 || !valid_parent(source_parent) ||
     !valid_parent(destination_parent) || row < 0 || row >= rowCount(source_parent) ||
     position < 0 || position > rowCount(destination_parent) ||
     (source_parent == destination_parent && (position == row || position == row + 1)))
    return false;

  const auto source = source_parent.isValid()
    ? qModelIndexToShared<TreeItem<DeployerEntry>>(source_parent) : deployer_info_.root;
  const auto destination = destination_parent.isValid()
    ? qModelIndexToShared<TreeItem<DeployerEntry>>(destination_parent) : deployer_info_.root;
  for(auto parent = destination; parent; parent = parent->parent())
    if(parent == source->child(row))
      return false;
  if(!beginMoveRows(source_parent, row, row, destination_parent, position))
    return false;
  source->moveChild(row, destination, position);
  endMoveRows();
  if(deployer_info_.is_autonomous)
    emit pluginMoved(row, position > row ? position - 1 : position);
  else
    emit orderChanged();
  return true;
}

void DeployerListModel::addSeparator()
{
  if(!deployer_info_.supports_expandable || !deployer_info_.root)
    return;
  const int row = rowCount();
  beginInsertRows({}, row, row);
  deployer_info_.root->emplace_back(std::make_shared<DeployerEntry>(true, "Separator"));
  endInsertRows();
}

// fork #10: returns whether the given index points at a separator entry.
bool DeployerListModel::isSeparator(const QModelIndex& index) const
{
  if (!index.isValid())
    return false;
  auto item = qModelIndexToShared<TreeItem<DeployerEntry>>(index);
  return item != nullptr && item->getData()->isSeparator;
}

// fork #10: delete a separator and promote its children to the separator's parent level,
// inserted at the separator's former position (preserving order). The child mods are NOT
// deleted, only re-parented up one level. The now-childless separator is then removed.
void DeployerListModel::removeSeparator(const QModelIndex& index)
{
  if (!isSeparator(index))
    return;

  auto separator = qModelIndexToShared<TreeItem<DeployerEntry>>(index);
  auto parent = separator->parent();
  if (parent == nullptr)
    return;

  beginResetModel();
  parent->remove(separator);
  endResetModel();
}

Qt::ItemFlags DeployerListModel::flags(const QModelIndex &index) const
{
  if (!index.isValid())
    return Qt::NoItemFlags;

  auto flags = QAbstractItemModel::flags(index);
  auto item = qModelIndexToShared<TreeItem<DeployerEntry>>(index);
  if (item->getData()->isSeparator && (index.column() == name_col))
    flags |= Qt::ItemIsEditable;
  else if (index.column() == name_col)
    flags |= Qt::ItemIsUserCheckable;
  return flags;
}

QStringList DeployerListModel::collectTags(std::shared_ptr<TreeItem<DeployerEntry>> item) const {
  QStringList tags;
  auto info = item->getData();
  if (!info->isSeparator) {
    auto modinfo = std::static_pointer_cast<DeployerModInfo>(info);
    for(const auto& tag : modinfo->auto_tags)
      tags.push_back(tag.c_str());
    for(const auto& tag : modinfo->manual_tags)
      tags.push_back(tag.c_str());
  }
  else {
    for (int i = 0; i < item->childCount(); ++i) {
      tags += collectTags(item->child(i));
    }
  }
  tags.sort(Qt::CaseInsensitive);
  tags.removeDuplicates();
  return tags;
};
