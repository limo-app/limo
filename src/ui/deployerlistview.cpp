#include "deployerlistview.h"
#include "deployerlistmodel.h"
#include "deployerlistproxymodel.h"
#include "modlistmodel.h"
#include "hotspot.h"
#include "qmodelindexutils.h"
#include <QApplication>

DeployerListView::DeployerListView(QWidget* parent) : ModListView(parent)
{
  setTreePosition(0);
  QFile styleFile(":/styles/tablecellstyle.qss");
  if(styleFile.open(QFile::ReadOnly | QFile::Text))
    setStyleSheet(styleFile.readAll());
  connect(this, &DeployerListView::expanded,
          this, &DeployerListView::onExpanded);
  connect(this, &DeployerListView::collapsed,
          this, &DeployerListView::onCollapsed);
}

void DeployerListView::setModel(QAbstractItemModel* model)
{
  // Expansion state is stored in the source model and serialized in the config, so we need to restore it on each layout change
  connect(model, &QAbstractItemModel::layoutChanged,
          this, [this]() {
            this->expandSeparators(this->rootIndex());
          });
  QTreeView::setModel(model);
  connect(model, &QAbstractItemModel::modelReset, this, [this]() { expandSeparators(); });
}

void DeployerListView::mousePressEvent(QMouseEvent* event)
{
  drag_start_ = event->pos();
  QTreeView::mousePressEvent(event);
  const auto index = indexAt(event->pos());
  const int event_row = index.row();
  const auto prev_index = selectionModel()->currentIndex();
  selectionModel()->clearSelection();
  auto leftIndex = model()->index(event_row, 0, index.parent());
  auto rightIndex = model()->index(event_row, model()->columnCount() - 1, index.parent());
  const auto selection = QItemSelection(leftIndex, rightIndex);
  selectionModel()->select(selection, QItemSelectionModel::Select);
  selectionModel()->setCurrentIndex(model()->index(event_row, 0, index.parent()),
                                    QItemSelectionModel::NoUpdate);
  updateMouseDownRow(index);
  updateRow(prev_index);
}

void DeployerListView::mouseMoveEvent(QMouseEvent* event)
{
  const auto index = indexAt(event->pos());
  if(event->buttons().testFlag(Qt::LeftButton) && enable_drag_reorder_ &&
     mouse_down_.isValid() && (event->pos() - drag_start_).manhattanLength() >= QApplication::startDragDistance())
  {
    setCursor(Qt::ClosedHandCursor);
    is_in_drag_drop_ = true;
  }
  int mouse_row_region_curr = ROW_REGION.NONE;
  auto rect = visualRect(indexAt(event->pos()));

  auto rowHeight = rect.bottom() - rect.top();
  if(inHotspot(rect, event->pos()))
    mouse_row_region_curr = ROW_REGION.HOTSPOT;
  else if(event->pos().y() < rect.top() + rowHeight / 2)
    mouse_row_region_curr = ROW_REGION.UPPER;
  else if(event->pos().y() > rect.top() + rowHeight / 2)
    mouse_row_region_curr = ROW_REGION.LOWER;

  if(mouse_row_region_curr != mouse_row_region)
  {
    mouse_row_region = mouse_row_region_curr;
    if(is_in_drag_drop_)
    {
      for (const auto i : {
        indexAbove(indexAbove(index)),
        indexAbove(index),
        index,
        indexBelow(index),
        indexBelow(indexBelow(index)) }) {
        updateRow(i);
      }
    }
  }
  updateMouseHoverRow(index);
}

void DeployerListView::mouseReleaseEvent(QMouseEvent* event)
{
  const auto index = indexAt(event->pos());
  const bool dragging = is_in_drag_drop_;
  is_in_drag_drop_ = false;
  setCursor(Qt::ArrowCursor);
  if(!dragging)
  {
    QTreeView::mouseReleaseEvent(event);
    return;
  }

  if(!enable_drag_reorder_ || !index.isValid() || !mouse_down_.isValid())
    return;
  auto* proxy = static_cast<DeployerListProxyModel*>(model());
  auto* source = static_cast<DeployerListModel*>(proxy->sourceModel());
  const auto target = proxy->mapToSource(index).siblingAtColumn(0);
  const QPersistentModelIndex moved = proxy->mapToSource(mouse_down_).siblingAtColumn(0);
  if(!target.isValid() || !moved.isValid() || moved == target)
    return;

  const auto rect = visualRect(index);
  const bool below = event->pos().y() > rect.center().y();
  auto parent = target.parent();
  int position = target.row() + (below ? 1 : 0);
  if(source->isSeparator(target))
  {
    if(inHotspot(rect, event->pos()))
    {
      parent = target;
      position = source->rowCount(parent);
    }
    else if(below && isExpanded(index.siblingAtColumn(0)))
    {
      parent = target;
      position = 0;
    }
  }
  if(source->moveRow(moved.parent(), moved.row(), parent, position))
    setCurrentIndex(proxy->mapFromSource(moved));
}

bool DeployerListView::enableDragReorder() const
{
  return enable_drag_reorder_;
}

void DeployerListView::setEnableDragReorder(bool enabled)
{
  enable_drag_reorder_ = enabled;
}

void DeployerListView::mouseDoubleClickEvent(QMouseEvent* event)
{
  const auto index = indexAt(event->pos());
  auto index_proxy = static_cast<DeployerListProxyModel*>(model())->mapToSource(index);
  auto entry = qModelIndexToShared<TreeItem<DeployerEntry>>(index_proxy);
  const int event_col = index.column();
  if(event->button() == Qt::LeftButton
    && event_col == DeployerListModel::name_col
    && entry && entry->getData()->isSeparator)
    edit(index);
}

void DeployerListView::onExpanded(const QModelIndex &index) {
  auto index_proxy = static_cast<DeployerListProxyModel*>(model())->mapToSource(index);
  auto entry = qModelIndexToShared<TreeItem<DeployerEntry>>(index_proxy);
  if(entry)
    entry->getData()->isExpanded = true;
}

void DeployerListView::onCollapsed(const QModelIndex &index) {
  auto index_proxy = static_cast<DeployerListProxyModel*>(model())->mapToSource(index);
  auto entry = qModelIndexToShared<TreeItem<DeployerEntry>>(index_proxy);
  if(entry)
    entry->getData()->isExpanded = false;
}

void DeployerListView::expandSeparators(const QModelIndex &index)
{
  bool shouldExpand = this->model()->data(
    index, ModListModel::expansion_role).toBool();
  if (shouldExpand) {
    expand(index);
  }

  const int rowCount = model()->rowCount(index);
  for (int row = 0; row < rowCount; ++row) {
    const QModelIndex child = model()->index(row, 0, index);
    if (!child.isValid())
      break;
    if (this->isExpanded(child))
      continue;
    expandSeparators(child);
  }
}
