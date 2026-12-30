/*
 * Copyright (C) 2026 Qafl contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gui/qafl/home/QaflNewItem_p.h"

#include "core/Database.h"
#include "core/Entry.h"
#include "core/EntryAttributes.h"
#include "core/Group.h"
#include "core/Totp.h"
#include "gui/Icons.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflType.h"

#include <QAction>
#include <QCoreApplication>
#include <QKeyEvent>
#include <QPainter>
#include <QPointer>
#include <QScopedValueRollback>
#include <QToolButton>

#include <algorithm>
#include <initializer_list>
#include <iterator>
#include <optional>
#include <utility>

namespace Qafl::NewItem
{
    namespace
    {
        struct Field
        {
            const char* name;
            bool protect = false;
        };

        struct ItemType
        {
            TypeInfo info;
            std::initializer_list<Field> fields;
        };

        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::NewItem)
        };

        const ItemType types[] = {
            {{"login", QT_TRANSLATE_NOOP("Qafl::NewItem", "Login"), "lock", 0, false}, {}},
            {{"secure-note", QT_TRANSLATE_NOOP("Qafl::NewItem", "Secure note"), "clipboard-text", 3, false}, {}},
            {{"card", QT_TRANSLATE_NOOP("Qafl::NewItem", "Card"), "credit-card", 1, false},
             {{"Cardholder name"}, {"Card number", true}, {"Expiry date"}, {"Security code", true}, {"PIN", true}}},
            {{"identity", QT_TRANSLATE_NOOP("Qafl::NewItem", "Identity"), "username-copy", 6, false},
             {{"First name"}, {"Last name"}, {"Email"}, {"Phone"}, {"Address"}, {"Date of birth"}}},
            {{"api-key", QT_TRANSLATE_NOOP("Qafl::NewItem", "API key"), "database-change-key", 4, false}, {{"Key ID"}}},
            {{"wifi", QT_TRANSLATE_NOOP("Qafl::NewItem", "Wi-Fi"), "wifi", 7, false},
             {{"Network name"}, {"Security type"}}},
            {{"bank-account", QT_TRANSLATE_NOOP("Qafl::NewItem", "Bank account"), "csv", 1, true},
             {{"Account holder"}, {"Account number", true}, {"IBAN"}, {"SWIFT/BIC"}, {"PIN", true}}},
            {{"passport", QT_TRANSLATE_NOOP("Qafl::NewItem", "Passport"), "user-guide", 6, true},
             {{"Full name"}, {"Passport number", true}, {"Country"}, {"Issue date"}, {"Expiry date"}}},
            {{"server", QT_TRANSLATE_NOOP("Qafl::NewItem", "Server"), "utilities-terminal", 3, true},
             {{"Hostname"}, {"Port"}}},
            {{"software-licence", QT_TRANSLATE_NOOP("Qafl::NewItem", "Software licence"), "passkey", 7, true},
             {{"Licensed to"}, {"Licence key", true}, {"Version"}}},
        };
        static_assert(std::size(types) == TypeCount);

        void accumulateGroup(const Group* group, const Group* recycleBin, TypeCounts& counts)
        {
            if (!group || group == recycleBin) {
                return;
            }
            for (const auto* entry : group->entries()) {
                if (entry) {
                    ++counts[detectTypeIndex(entry)];
                }
            }
            for (const auto* child : group->children()) {
                accumulateGroup(child, recycleBin, counts);
            }
        }

        // The create action dispatches synchronously. The scope also clears the draft if
        // createEntry exits before reaching its hook (for example, if the group is unavailable).
        std::optional<Draft> pending;
    } // namespace

    void install(QToolButton* anchor, QAction* newEntry, QAction* import)
    {
        if (isActive() && newEntry && import) {
            installPicker(anchor, newEntry, import);
        }
    }

    namespace
    {
        class NewButton final : public QToolButton
        {
        public:
            explicit NewButton(QWidget* parent)
                : QToolButton(parent)
            {
                setObjectName(QStringLiteral("qaflListNewItem"));
                setFocusPolicy(Qt::StrongFocus);
                setAttribute(Qt::WA_Hover);
                refreshMetrics();
                connect(&Settings::changes(), &Settings::Changes::uiZoomChanged, this, &NewButton::refreshMetrics);
                connect(&Settings::changes(), &Settings::Changes::densityChanged, this, &NewButton::refreshMetrics);
                installThemeRefresh(this, [this] { update(); });
            }

            // Follows what paintEvent draws, so the word is whole in every language.
            QSize sizeHint() const override
            {
                return {2 * Metrics::s(Metrics::Space3) + Metrics::s(16) + Metrics::s(6)
                            + QFontMetrics(Type::controlLabel()).horizontalAdvance(text()) + Metrics::s(4),
                        Metrics::buttonHeight()};
            }

            QSize minimumSizeHint() const override
            {
                return sizeHint();
            }

        protected:
            void keyPressEvent(QKeyEvent* event) override
            {
                if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && !event->isAutoRepeat()) {
                    click();
                    event->accept();
                    return;
                }
                QToolButton::keyPressEvent(event);
            }

            void paintEvent(QPaintEvent*) override
            {
                const auto colors = current();
                const bool rtl = isRightToLeft();
                const QColor ink(isEnabled() ? colors.textPrimary : colors.textDisabled);
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                QRectF body(rect());
                if (Painter::shouldDrawFocusRing(this)) {
                    const qreal ring = focusRingWidth();
                    painter.strokePath(Painter::boltPath(body.adjusted(ring / 2, ring / 2, -ring / 2, -ring / 2), rtl),
                                       QPen(QColor(colors.accent), ring));
                    const qreal inset = ring + Metrics::FocusRingOffset;
                    body.adjust(inset, inset, -inset, -inset);
                }
                const bool lit = isEnabled() && (underMouse() || isDown());
                painter.fillPath(Painter::boltPath(body, rtl), QColor(lit ? colors.bgControlHover : colors.bgControl));
                if (isHighContrast()) {
                    painter.strokePath(Painter::boltPath(body.adjusted(0.75, 0.75, -0.75, -0.75), rtl),
                                       QPen(QColor(colors.borderStrong), 1.5));
                }
                const int padding = Metrics::s(Metrics::Space3);
                const int side = Metrics::s(16);
                const auto visual = [this](const QRect& logical) {
                    return QStyle::visualRect(layoutDirection(), rect(), logical);
                };
                icons()
                    ->icon(QStringLiteral("entry-new"), true, ink)
                    .paint(&painter, visual({padding, (height() - side) / 2, side, side}));
                const int start = padding + side + Metrics::s(6);
                painter.setFont(Type::controlLabel());
                painter.setPen(ink);
                painter.drawText(visual({start, 0, width() - start - padding / 2, height()}),
                                 QStyle::visualAlignment(layoutDirection(), Qt::AlignLeading | Qt::AlignVCenter)
                                     | Qt::TextSingleLine,
                                 text());
            }

        private:
            void refreshMetrics()
            {
                setFixedHeight(Metrics::buttonHeight());
                updateGeometry();
            }
        };
    } // namespace

    QToolButton* createButton(QWidget* parent, QAction* newEntry, QAction* import)
    {
        auto* button = new NewButton(parent);
        const auto sync = [button, action = QPointer<QAction>(newEntry)] {
            const QString label = Text::tr("New item");
            button->setText(Text::tr("New"));
            button->setAccessibleName(label);
            button->setEnabled(action && action->isEnabled());
            const QString shortcut = action ? action->shortcut().toString(QKeySequence::NativeText) : QString();
            button->setToolTip(shortcut.isEmpty() ? label : QStringLiteral("%1 (%2)").arg(label, shortcut));
            button->updateGeometry();
        };
        sync();
        if (newEntry) {
            QObject::connect(newEntry, &QAction::changed, button, sync);
            if (import) {
                install(button, newEntry, import);
            } else {
                QObject::connect(button, &QToolButton::clicked, newEntry, &QAction::trigger);
            }
        }
        installThemeRefresh(button, sync); // also after a change of language
        return button;
    }

    void start(QAction* newEntry, const Draft& draft)
    {
        if (isActive() && newEntry && newEntry->isEnabled()) {
            const QScopedValueRollback scoped(pending, std::optional(draft));
            newEntry->trigger();
        }
    }

    void createLoginForWebsite(QAction* newEntry, const QString& title, const QString& url)
    {
        Draft draft;
        draft.title = title;
        draft.url = url;
        start(newEntry, draft);
    }

    void createNamedLogin(QAction* newEntry, const QString& title)
    {
        createLoginForWebsite(newEntry, title, {});
    }

    Draft draftOf(const Paste::Sorted& found)
    {
        Draft draft;
        draft.title = found.title;
        draft.password = found.password;
        draft.notes = found.rest;
        switch (found.kind) {
        case Paste::Kind::Nothing:
        case Paste::Kind::Login:
            draft.url = found.url;
            draft.username = found.username;
            draft.code = found.code;
            break;
        case Paste::Kind::Note:
            draft.type = typeIndex(u"secure-note");
            break;
        case Paste::Kind::Wifi:
            draft.type = typeIndex(u"wifi");
            draft.fields = {{QStringLiteral("Network name"), found.network},
                            {QStringLiteral("Security type"),
                             found.security == QLatin1String("WPA")      ? QStringLiteral("WPA2")
                              : found.security == QLatin1String("nopass") ? QStringLiteral("Open")
                                                                          : found.security}};
            break;
        case Paste::Kind::Card:
            draft.type = typeIndex(u"card");
            draft.fields = {{QStringLiteral("Cardholder name"), found.cardHolder},
                            {QStringLiteral("Card number"), found.cardNumber},
                            {QStringLiteral("Expiry date"), found.expiry},
                            {QStringLiteral("Security code"), found.securityCode}};
            break;
        }
        return draft;
    }

    void applyPending(Entry* entry)
    {
        if (!isActive() || !pending) {
            return;
        }
        const auto draft = *std::exchange(pending, std::nullopt);
        if (draft.type != 0) {
            const auto& type = types[draft.type];
            auto* attributes = entry->attributes();
            attributes->set(TypeAttribute, QString::fromLatin1(type.info.id));
            for (const auto& field : type.fields) {
                const auto name = QString::fromLatin1(field.name);
                const auto at = std::find_if(draft.fields.cbegin(), draft.fields.cend(), [&name](const auto& one) {
                    return one.first == name;
                });
                attributes->set(name, at == draft.fields.cend() ? QString() : at->second, field.protect);
            }
        }
        const auto put = [entry](const QString& value, void (Entry::*set)(const QString&)) {
            if (!value.isEmpty()) {
                (entry->*set)(value);
            }
        };
        put(draft.title, &Entry::setTitle);
        put(draft.url, &Entry::setUrl);
        put(draft.username, &Entry::setUsername);
        put(draft.password, &Entry::setPassword);
        put(draft.notes, &Entry::setNotes);
        if (!draft.code.isEmpty()) {
            auto key = draft.code;
            const bool address = key.startsWith(QLatin1String("otpauth:"), Qt::CaseInsensitive);
            const auto settings = address ? Totp::parseSettings(key)
                                          : Totp::createSettings(key.remove(QLatin1Char(' ')).remove(QLatin1Char('-')).toUpper());
            if (settings && !settings->key.isEmpty()) {
                entry->setTotp(settings);
            }
        }
    }

    const std::array<TypeInfo, TypeCount>& itemTypes()
    {
        static const std::array<TypeInfo, TypeCount> infos = [] {
            std::array<TypeInfo, TypeCount> out{};
            for (int i = 0; i < TypeCount; ++i) {
                out[i] = types[i].info;
            }
            return out;
        }();
        return infos;
    }

    QString typeName(const TypeInfo& type)
    {
        return Text::tr(type.name);
    }

    int typeIndex(QStringView id)
    {
        const auto trimmed = id.trimmed();
        if (trimmed.isEmpty()) {
            return -1;
        }
        for (int i = 0; i < TypeCount; ++i) {
            if (trimmed.compare(QLatin1String(types[i].info.id), Qt::CaseInsensitive) == 0) {
                return i;
            }
        }
        return -1;
    }

    const TypeInfo* findType(QStringView id)
    {
        const int index = typeIndex(id);
        return index >= 0 ? &itemTypes()[index] : nullptr;
    }

    int detectTypeIndex(const Entry* entry)
    {
        constexpr int LoginIndex = 0;
        constexpr int SecureNoteIndex = 1;
        if (!entry) {
            return LoginIndex;
        }
        const auto* attributes = entry->attributes();
        if (!attributes) {
            return LoginIndex;
        }
        if (attributes->contains(TypeAttribute) && !attributes->isProtected(TypeAttribute)) {
            const int index = typeIndex(attributes->value(TypeAttribute));
            if (index >= 0) {
                return index;
            }
        }
        if (entry->hasTotp() || !attributes->value(EntryAttributes::URLKey).isEmpty()) {
            return LoginIndex;
        }
        const bool hasUsername = !attributes->value(EntryAttributes::UserNameKey).isEmpty();
        const bool hasPassword = !attributes->value(EntryAttributes::PasswordKey).isEmpty();
        if (hasUsername && hasPassword) {
            return LoginIndex;
        }
        if (!hasUsername && !hasPassword && !attributes->value(EntryAttributes::NotesKey).isEmpty()) {
            return SecureNoteIndex;
        }
        return LoginIndex;
    }

    const TypeInfo& detectType(const Entry* entry)
    {
        return itemTypes()[detectTypeIndex(entry)];
    }

    TypeCounts countGroupByType(const Group* group, const Group* recycleBin)
    {
        TypeCounts counts{};
        accumulateGroup(group, recycleBin, counts);
        return counts;
    }
} // namespace Qafl::NewItem
