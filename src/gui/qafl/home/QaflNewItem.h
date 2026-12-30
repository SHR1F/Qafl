/*
 * Copyright (C) 2026 Qafl contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef QAFL_NEW_ITEM_H
#define QAFL_NEW_ITEM_H

#include <QString>
#include <QStringView>

#include <array>

class Database;
class Entry;
class Group;
class QAction;
class QToolButton;
class QWidget;

namespace Qafl::NewItem
{
    inline constexpr int TypeCount = 10;
    inline const auto TypeAttribute = QStringLiteral("Qafl type");

    struct TypeInfo
    {
        const char* id;
        const char* name;
        const char* icon;
        int hue;
        bool additional;
    };

    using TypeCounts = std::array<int, TypeCount>;

    void install(QToolButton* anchor, QAction* newEntry, QAction* import);
    // The top bar's New button with its picker. Quiet: the screen below it has the one filled button.
    QToolButton* createButton(QWidget* parent, QAction* newEntry, QAction* import);
    void applyPending(Entry* entry);
    void createLoginForWebsite(QAction* newEntry, const QString& title, const QString& url);
    // A new login that already carries the name the person searched for.
    void createNamedLogin(QAction* newEntry, const QString& title);

    const std::array<TypeInfo, TypeCount>& itemTypes();
    QString typeName(const TypeInfo& type);
    int typeIndex(QStringView id);
    const TypeInfo* findType(QStringView id);
    int detectTypeIndex(const Entry* entry);
    const TypeInfo& detectType(const Entry* entry);
    TypeCounts countGroupByType(const Group* group, const Group* recycleBin = nullptr);
} // namespace Qafl::NewItem

#endif // QAFL_NEW_ITEM_H
