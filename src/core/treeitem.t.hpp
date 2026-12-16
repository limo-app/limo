// Copyright (C) 2016 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR BSD-3-Clause

/*
    treeitem.cpp

    A container for items of data supplied by the simple tree model.
*/

#ifndef TREEITEM_T_H
#define TREEITEM_T_H

#include "deployerentry.hpp"
#include "treeitem.h"
#include <utility>

template <typename T>
TreeItem<T>::TreeItem(std::shared_ptr<T> data, std::shared_ptr<TreeItem<T>> parent)
    : itemData(std::move(data)), m_parentItem(parent)
{
  m_childItems = std::vector<std::shared_ptr<TreeItem>>();
}

template <typename T>
std::shared_ptr<TreeItem<T>> TreeItem<T>::child(int row)
{
  return this->operator[](row);
}

template <typename T>
int TreeItem<T>::childCount() const
{
  return int(m_childItems.size());
}

template <typename T>
int TreeItem<T>::row() const
{
  const auto parent = m_parentItem.lock();
  if(!parent)
    return 0;
  const auto& children = parent->m_childItems;
  const auto it = std::find_if(children.begin(), children.end(),
                               [this](const auto& child) { return child.get() == this; });
  if(it != children.end())
    return std::distance(children.begin(), it);
  return -1;
}

template <typename T>
std::shared_ptr<TreeItem<T>> TreeItem<T>::parent()
{
  return m_parentItem.lock();
}

template <typename T>
bool TreeItem<T>::setData(std::shared_ptr<T> value)
{
  itemData = std::move(value);
  markDirty();
  return true;
}

template <typename T>
std::vector<std::weak_ptr<TreeItem<T>>> TreeItem<T>::preOrderTraversal()
{
  if (!dirty) {
    return traversal_cache;
  }

  traversal_cache.clear();
  traversalItems_cache.clear();

  std::vector<std::weak_ptr<TreeItem<T>>> result = std::vector<std::weak_ptr<TreeItem<T>>>();
  if (itemData)
    result.emplace_back(this->weak_from_this());
  for (const auto &child : m_childItems)
  {
    auto child_result = child->preOrderTraversal();
    result.insert(result.end(), child_result.begin(), child_result.end());
  }

  traversal_cache = result;
  for (auto item : traversal_cache)
    if (auto lockedItem = item.lock())
      traversalItems_cache.push_back(lockedItem->getData());

  dirty = false;
  return result;
}

template <typename T>
void TreeItem<T>::emplace_back(std::shared_ptr<TreeItem<T>> data)
{
  m_childItems.emplace_back(std::move(data));
  markDirty();
}

template <typename T>
void TreeItem<T>::emplace_back(std::shared_ptr<T> data)
{
  m_childItems.emplace_back(make_shared<TreeItem<T>>(std::move(data), this->shared_from_this()));
  markDirty();
}

template <typename T>
Json::Value TreeItem<T>::toJson() const {
  Json::Value json;
  if (itemData) {
    json = itemData->toJson();
  }
  for (const auto &child : m_childItems) {
    json["children"].append(child->toJson());
  }
  return json;
}

template <typename T>
void TreeItem<T>::swapChild(int from, int to) {
  if (from < 0 || to < 0 || from >= m_childItems.size() || to >= m_childItems.size() || from == to) {
    throw std::out_of_range("Invalid indices for swapChild");
  }
  iter_swap(m_childItems.begin() + from, m_childItems.begin() + to);
  markDirty();
}

template <typename T>
void TreeItem<T>::swapNodes(std::shared_ptr<TreeItem<T>> nodeA, std::shared_ptr<TreeItem<T>> nodeB) {
  if (nodeA->isAncestor(nodeB) || nodeB->isAncestor(nodeA))
    throw std::logic_error("Cannot swap nodes that are ancestors of each other");
  const auto parent_a = nodeA->parent();
  const auto parent_b = nodeB->parent();
  if(!parent_a || !parent_b)
    throw std::logic_error("Cannot swap a root node");
  std::swap(parent_a->m_childItems.at(nodeA->row()), parent_b->m_childItems.at(nodeB->row()));
  nodeA->setParent(parent_b);
  nodeB->setParent(parent_a);
}

template <typename T>
bool TreeItem<T>::isAncestor(std::shared_ptr<TreeItem<T>> potentialAncestor) {
  if (this->shared_from_this() == potentialAncestor) return true;
  else if (this->parent() != nullptr)
    return this->parent()->isAncestor(potentialAncestor);
  return false;
}

template <typename T>
void TreeItem<T>::insert(int position, std::shared_ptr<TreeItem> item) {
  m_childItems.insert(m_childItems.begin() + position, std::move(item));
  markDirty();
}

template <typename T>
void TreeItem<T>::remove(std::weak_ptr<TreeItem<T>> child) {
  const auto item = child.lock();
  auto it = std::find(m_childItems.begin(), m_childItems.end(), item);
  if(it == m_childItems.end())
    return;

  auto children = std::move(item->m_childItems);
  for(auto& adopted : children)
    adopted->m_parentItem = this->shared_from_this();
  it = m_childItems.erase(it);
  m_childItems.insert(it, children.begin(), children.end());
  item->m_parentItem.reset();
  item->markDirty();
  markDirty();
}

template <typename T>
void TreeItem<T>::moveChild(int row, std::shared_ptr<TreeItem<T>> destination, int position)
{
  auto item = m_childItems.at(row);
  if(!destination || position < 0 || position > destination->childCount() ||
     destination->isAncestor(item))
    throw std::logic_error("Invalid load order move");

  // Qt specifies the destination row before the source row is removed.
  destination->insert(position, item);
  if(destination.get() == this && position <= row)
    row++;
  m_childItems.erase(m_childItems.begin() + row);
  item->setParent(destination);
  markDirty();
}

template <typename T>
void TreeItem<T>::setParent(std::shared_ptr<TreeItem<T>> parent) {
  m_parentItem = parent;
  markDirty();
}

template <typename T>
void TreeItem<T>::erase(std::weak_ptr<T> item) {
  if (dirty) refresh();
  auto found = std::ranges::find_if(
    traversal_cache.begin(),
    traversal_cache.end(),
    [item](const std::weak_ptr<TreeItem<T>> e) {
      auto locked = e.lock();
      return locked && locked->getData() == item.lock();
    });
  if (found == traversal_cache.end())
    return;
  auto foundItem = found->lock();
  if (!foundItem)
    return;
  auto foundParent = foundItem->parent();
  if (!foundParent)
    return;
  foundParent->remove(*found);
}

template <typename T>
void TreeItem<T>::refresh() {
  preOrderTraversal();
}

template <typename T>
void TreeItem<T>::markDirty() {
  dirty = true;
  if(auto parent = m_parentItem.lock())
    parent->markDirty();
}

template class TreeItem<DeployerEntry>;

#endif
