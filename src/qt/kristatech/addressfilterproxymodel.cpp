// Copyright (c) 2019 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "qt/kristatech/addressfilterproxymodel.h"
#include <QRegularExpression>
#include <iostream>

bool AddressFilterProxyModel::filterAcceptsRow(int row, const QModelIndex& parent) const
{
    auto model = sourceModel();
    auto label = model->index(row, AddressTableModel::Label, parent);

    auto type = model->data(label, AddressTableModel::TypeRole).toString();
    if (!m_types.contains(type))
        return false;

    auto address = model->index(row, AddressTableModel::Address, parent);
    const QRegularExpression re = filterRegularExpression();

    if (!re.match(model->data(address).toString()).hasMatch() &&
        !re.match(model->data(label).toString()).hasMatch()) {
        return false;
    }

    return true;
}

void AddressFilterProxyModel::setType(const QString& type)
{
    setType(QStringList(type));
}

void AddressFilterProxyModel::setType(const QStringList& types)
{
    this->m_types = types;
    invalidateFilter();
}

int AddressFilterProxyModel::rowCount(const QModelIndex& parent) const
{
    return QSortFilterProxyModel::rowCount(parent);
}
