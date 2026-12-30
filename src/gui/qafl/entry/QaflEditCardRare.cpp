/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-3.0-or-later
 */

// The rows under the form. Each one says in a line what it holds, and opens right under itself, so the rare
// things stay one press away and never in the way.

#include "gui/qafl/entry/QaflEditCard_p.h"

#include "autotype/AutoType.h"
#include "autotype/WindowSelectComboBox.h"
#include "config-keepassx.h"
#include "core/Clock.h"
#include "core/Config.h"
#include "core/Database.h"
#include "core/EntryAttachments.h"
#include "core/Global.h"
#include "core/Group.h"
#include "core/Metadata.h"
#include "gui/DatabaseIcons.h"
#include "gui/DatabaseWidget.h"
#include "gui/EditWidgetIcons.h"
#include "gui/Icons.h"
#include "gui/qafl/home/QaflNewItem.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/qafl/shell/QaflLayout.h"
#include "gui/qafl/safety/QaflWatchtower.h"
#include "gui/styles/qafl/QaflDateBox.h"
#include "gui/styles/qafl/QaflIcons.h"
#include "gui/styles/qafl/QaflSheet.h"
#include "gui/styles/qafl/QaflSmallWindow.h"
#include "gui/widgets/ElidedLabel.h"
#ifdef KPXC_FEATURE_BROWSER
#include "browser/BrowserService.h"
#endif

#include <QApplication>
#include <QDateTimeEdit>
#include <QGuiApplication>
#include <QListView>
#include <QMenu>
#include <QPushButton>
#include <QRadioButton>
#include <QScreen>
#include <QScrollArea>

#include <algorithm>

namespace Qafl::Edit::detail
{
    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::Edit::Card)
        };

        constexpr int Never = 0;
        constexpr int OnADate = -1;

        enum BasicSignIn
        {
            AlsoThere,
            OnlyThere,
            NeverThere,
        };

        QLabel* smallHeading(const QString& text, QWidget* parent)
        {
            auto* label = new QLabel(text, parent);
            label->setTextFormat(Qt::PlainText);
            label->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
            Type::apply(label, Type::bodyStrong);
            return label;
        }
    } // namespace

    QString pathOf(const Group* group)
    {
        QStringList names;
        for (const auto* at = group; at && at->parentGroup(); at = at->parentGroup()) {
            names.prepend(at->name());
        }
        return names.isEmpty() ? group->name()
                               : formatBreadcrumb(names, QGuiApplication::layoutDirection() == Qt::RightToLeft);
    }

    bool isInside(const Group* group, const Group* ancestor)
    {
        for (; group; group = group->parentGroup()) {
            if (group == ancestor) {
                return true;
            }
        }
        return false;
    }

    Card::Fold Card::addFold(const char* name, const QString& glyph, const QString& title)
    {
        Fold fold;
        fold.row = new ListRow(m_folds);
        fold.row->setObjectName(QString::fromLatin1(name) + QStringLiteral("Row"));
        fold.row->setGlyph(glyph);
        fold.row->setWords(title);
        fold.row->setEnd(ListRow::End::Unfold);
        fold.row->setCheckable(true);
        fold.body = new QWidget(m_folds);
        fold.body->setObjectName(QString::fromLatin1(name) + QStringLiteral("Body"));
        fold.layout = new QVBoxLayout(fold.body);
        fold.layout->setContentsMargins(Metrics::s(18), Metrics::s(14), Metrics::s(18), Metrics::s(18));
        fold.layout->setSpacing(Metrics::s(Metrics::Space4));
        fold.body->hide();
        m_folds->addRow(fold.row);
        m_folds->addRow(fold.body);
        connect(fold.row, &QAbstractButton::toggled, this, [this, fold](bool open) { setFoldOpen(fold, open); });
        return fold;
    }

    void Card::setFoldOpen(const Fold& fold, bool open)
    {
        {
            const QSignalBlocker blocked(fold.row);
            fold.row->setChecked(open);
        }
        fold.row->update();
        fold.body->setVisible(open);
        rebuildTabOrder();
        if (open) {
            // What just opened should be seen, and the row that opened it should stay where the pointer is.
            QMetaObject::invokeMethod(
                this,
                [this, fold] {
                    if (!m_retired && fold.body->isVisible()) {
                        m_scroll->ensureWidgetVisible(fold.body, 0, Metrics::s(Metrics::Space4));
                        m_scroll->ensureWidgetVisible(fold.row, 0, Metrics::s(Metrics::Space4));
                    }
                },
                Qt::QueuedConnection);
        }
    }

    void Card::openFoldOf(const QWidget* widget)
    {
        for (const auto* fold : {&m_codeFold, &m_placeFold, &m_extrasFold, &m_fillingFold}) {
            if (fold->body && fold->body->isAncestorOf(widget)) {
                fold->row->show();
                setFoldOpen(*fold, true);
            }
        }
    }

    // --- Folder and tags -------------------------------------------------------------------------------------

    void Card::addPlaceFold()
    {
        m_placeFold = addFold("qaflEditPlace", QStringLiteral("folder"), tr("Folder and tags"));
        auto* body = m_placeFold.body;

        m_folder = new Choice(tr("Folder"), "qaflEditFolder", body);
        const auto database = m_database->database();
        const auto* deleted = database->metadata()->recycleBin();
        const bool inDeleted = m_group && deleted && isInside(m_group, deleted);
        for (auto* group : database->rootGroup()->groupsRecursive(true)) {
            if (deleted && isInside(group, deleted) && group != m_group) {
                continue;
            }
            m_folder->addItem(pathOf(group), group->uuid());
        }
        m_folder->setCurrentIndex(m_group ? m_folder->findData(m_group->uuid()) : 0);
        m_folder->setEnabled(!inDeleted);
        auto* folderRow = new QHBoxLayout;
        folderRow->setContentsMargins(0, 0, 0, 0);
        folderRow->addWidget(m_folder, 1);
        m_placeFold.layout->addLayout(field(tr("Folder"), m_folder, folderRow));
        connect(m_folder, &QComboBox::currentIndexChanged, this, [this] {
            refreshFolderRules();
            refreshFolds();
        });

        m_tags = new EditTags(body);
        m_tags->setAccessibleName(tr("Tags"));
        m_tags->setPlaceholderText(tr("Add tag"));
        m_tags->setProperty("qaflCardTags", isRightToLeft());
        m_tags->tags(m_originalTags);
        auto known = database->tagList();
        known.removeIf([](const QString& tag) { return Layout::isFavoriteTag(tag); });
        m_tags->completion(known);
        auto* tagsRow = new QHBoxLayout;
        tagsRow->setContentsMargins(0, 0, 0, 0);
        tagsRow->addWidget(m_tags, 1);
        m_placeFold.layout->addLayout(field(tr("Tags"), m_tags, tagsRow));
        connect(m_tags, &TagsEdit::tagsEdited, this, &Card::refreshFolds);
    }

    Group* Card::chosenGroup() const
    {
        const auto uuid = m_folder->currentData().toUuid();
        auto* group = uuid.isNull() ? nullptr : m_database->database()->rootGroup()->findGroupByUuid(uuid);
        return group ? group : m_group.data();
    }

    // --- Expiry, files, extra fields -------------------------------------------------------------------------

    void Card::addExtrasFold()
    {
        m_extrasFold = addFold("qaflEditExtras", QStringLiteral("paperclip"), tr("Expiry, files, extra fields"));
        auto* body = m_extrasFold.body;

        m_expires = new Choice(tr("Expires"), "qaflEditExpires", body);
        m_expires->addItem(tr("Never"), Never);
        m_expires->addItem(tr("In a month"), 1);
        m_expires->addItem(tr("In 3 months"), 3);
        m_expires->addItem(tr("In 6 months"), 6);
        m_expires->addItem(tr("In a year"), 12);
        m_expires->addItem(tr("In 2 years"), 24);
        m_expires->addItem(tr("On a date"), OnADate);
        m_expiryDate = new QDateTimeEdit(body);
        m_expiryDate->setObjectName(QStringLiteral("qaflEditExpiryDate"));
        m_expiryDate->setAccessibleName(tr("Expiry date"));
        m_expiryDate->setMinimumHeight(Metrics::s(36));
        dressDateBox(m_expiryDate);
        const auto& times = m_entry->timeInfo();
        m_expiryDate->setDateTime((times.expires() ? times.expiryTime() : Clock::currentDateTimeUtc()).toLocalTime());
        m_expires->setCurrentIndex(m_expires->findData(times.expires() ? OnADate : Never));
        m_expiryDate->setVisible(times.expires());
        auto* expiryRow = new QHBoxLayout;
        expiryRow->setContentsMargins(0, 0, 0, 0);
        expiryRow->setSpacing(Metrics::s(Metrics::Space2));
        expiryRow->addWidget(m_expires, 1);
        expiryRow->addWidget(m_expiryDate, 1);
        m_extrasFold.layout->addLayout(field(tr("Expires"), m_expires, expiryRow));
        connect(m_expires, &QComboBox::currentIndexChanged, this, [this] {
            refreshExpiry(m_expires->currentData().toInt());
            refreshFolds();
        });
        connect(m_expiryDate, &QDateTimeEdit::dateTimeChanged, this, [this] {
            const QSignalBlocker blocked(m_expires);
            m_expires->setCurrentIndex(m_expires->findData(OnADate));
            refreshFolds();
        });

        auto* leaveOut = new SwitchLine(tr("Leave out of Safety"), "qaflEditExcluded", body);
        m_excluded = leaveOut->check();
        m_excluded->setChecked(m_entry->excludeFromReports());
        connect(m_excluded, &QCheckBox::toggled, this, &Card::refreshFolds);
        m_extrasFold.layout->addWidget(leaveOut);

        auto* files = new QVBoxLayout;
        files->setContentsMargins(0, 0, 0, 0);
        files->setSpacing(Metrics::s(Metrics::Space1));
        files->addWidget(smallHeading(tr("Files"), body));
        m_fileLines = new QVBoxLayout;
        m_fileLines->setContentsMargins(0, 0, 0, 0);
        m_fileLines->setSpacing(0);
        files->addLayout(m_fileLines);
        auto* attach = button(tr("Add a file"), "qaflEditAttachFile", body);
        attach->setProperty("qaflOnTint", true);
        connect(attach, &QPushButton::clicked, this, &Card::addAttachment);
        files->addWidget(attach, 0, Qt::AlignLeading);
        m_extrasFold.layout->addLayout(files);
        refreshFiles();

        m_extrasHost = new QWidget(body);
        m_extras = new QVBoxLayout(m_extrasHost);
        m_extras->setContentsMargins(0, 0, 0, 0);
        m_extras->setSpacing(Metrics::s(Metrics::Space3));
        m_extrasHost->hide();
        auto* extras = new QVBoxLayout;
        extras->setContentsMargins(0, 0, 0, 0);
        extras->setSpacing(Metrics::s(Metrics::Space2));
        extras->addWidget(smallHeading(tr("Extra fields"), body));
        extras->addWidget(m_extrasHost);
        addFieldMenu(extras);
        m_extrasFold.layout->addLayout(extras);
    }

    void Card::refreshExpiry(int months)
    {
        m_expiryDate->setVisible(months != Never);
        if (months > 0) {
            const QSignalBlocker blocked(m_expiryDate);
            m_expiryDate->setDateTime(Clock::currentDateTime().addMonths(months));
        }
    }

    void Card::refreshFiles()
    {
        while (auto* item = m_fileLines->takeAt(0)) {
            delete item->widget();
            delete item;
        }
        const auto* files = m_attachments ? m_attachments.get() : m_entry->attachments();
        for (const auto& name : files->keys()) {
            auto* line = new QWidget(m_extrasFold.body);
            line->setObjectName(QStringLiteral("qaflEditFile"));
            auto* row = new QHBoxLayout(line);
            row->setContentsMargins(0, 0, 0, 0);
            row->setSpacing(Metrics::s(Metrics::Space2));
            auto* words = new ElidedLabel(line);
            words->setTextFormat(Qt::PlainText);
            words->setElideMode(Qt::ElideMiddle);
            words->setRawText(isolateLtr(name));
            words->setToolTip(name);
            // A file name reads left to right and still starts at the reading edge.
            words->setAlignment((isRightToLeft() ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignAbsolute | Qt::AlignVCenter);
            Type::apply(words, Type::body);
            row->addWidget(words, 1);
            auto* size = new QLabel(formatFileSize(files->value(name).size()), line);
            size->setProperty("qaflEditFieldLabel", true);
            Type::apply(size, Type::caption);
            applySecondaryColor(size);
            row->addWidget(size);
            auto* remove = new GhostButton(line, [] {
                return icons()->icon(QStringLiteral("trash"), true, QColor(current().textSecondary));
            });
            remove->setObjectName(QStringLiteral("qaflEditRemoveFile"));
            remove->setAccessibleName(tr("Remove %1").arg(isolateLtr(name)));
            remove->setToolTip(tr("Remove %1").arg(isolateLtr(name)));
            row->addWidget(remove);
            connect(remove, &QToolButton::clicked, this, [this, name] {
                if (!m_attachments) {
                    m_attachments = std::make_unique<EntryAttachments>();
                    m_attachments->copyDataFrom(m_entry->attachments());
                }
                m_attachments->remove(name);
                // The button that was pressed goes away with its line.
                QMetaObject::invokeMethod(this, [this] {
                    if (!m_retired) {
                        refreshFiles();
                        refreshFolds();
                        rebuildTabOrder();
                    }
                }, Qt::QueuedConnection);
            });
            m_fileLines->addWidget(line);
        }
    }

    void Card::addFieldMenu(QVBoxLayout* into)
    {
        auto* add = button(tr("Add a field"), "qaflEditAddField", m_extrasFold.body);
        add->setProperty("qaflOnTint", true);
        auto* menu = new QMenu(add);
        menu->setObjectName("qaflEditFieldMenu");
        struct FieldChoice
        {
            QString label;
            QIcon icon;
            bool protect;
        };
        const QList<FieldChoice> choices{
            {tr("Text"), IconTheme::outlineIcon(QStringLiteral("notepad-text")), false},
            {tr("Hidden text"), icons()->icon(QLatin1String(IconTheme::CrossedEye)), true},
            {tr("URL"), icons()->icon(QStringLiteral("web")), false},
            {tr("Email"), IconTheme::outlineIcon(QStringLiteral("mail-open")), false},
            {tr("Phone"), IconTheme::outlineIcon(QStringLiteral("tablet-smartphone")), false},
            {tr("Date"), icons()->icon(QStringLiteral("entry-expire")), false},
        };
        for (const auto& item : choices) {
            menu->addAction(item.icon, item.label, this, [this, label = item.label, protect = item.protect] {
                addNewAttribute(label, protect);
            });
        }
        menu->addAction(icons()->icon(QStringLiteral("totp")), tr("One-time code"), this, &Card::openTotp);
        menu->addAction(icons()->icon(QStringLiteral("database-change-key")),
                        tr("Password"),
                        this,
                        [this] { addNewAttribute(tr("Password"), true); });
        connect(add, &QPushButton::clicked, this, [add, menu] {
            menu->ensurePolished();
            const int offset = add->isRightToLeft() ? add->width() - menu->sizeHint().width() : 0;
            auto position = add->mapToGlobal(QPoint(offset, add->height()));
            if (position.y() + menu->sizeHint().height() > add->screen()->availableGeometry().bottom()) {
                position.setY(add->mapToGlobal(QPoint()).y() - menu->sizeHint().height());
            }
            menu->popup(position);
        });
        into->addWidget(add, 0, Qt::AlignLeading);
    }

    // --- How it fills ----------------------------------------------------------------------------------------

#ifdef KPXC_FEATURE_BROWSER
    void Card::addBrowserFilling(QWidget* body)
    {
        const auto* data = m_entry->customData();
        const auto on = [data](const QString& option) { return data->value(option) == TRUE_STR; };
        auto* browser = new QVBoxLayout;
        browser->setContentsMargins(0, 0, 0, 0);
        browser->setSpacing(Metrics::s(Metrics::Space1));
        browser->addWidget(smallHeading(tr("In the browser"), body));
        auto* offer = new SwitchLine(tr("Offer this item"), "qaflEditOffer", body);
        m_offer = offer->check();
        m_offer->setChecked(!on(BrowserService::OPTION_HIDE_ENTRY));
        browser->addWidget(offer);
        auto* submit = new SwitchLine(tr("Sign in after filling"), "qaflEditSubmit", body);
        m_submit = submit->check();
        m_submit->setChecked(!on(BrowserService::OPTION_SKIP_AUTO_SUBMIT));
        browser->addWidget(submit);
        m_basicSignIn = new Choice(tr("In the browser's own sign-in window"), "qaflEditBasicSignIn", body);
        m_basicSignIn->addItem(tr("Fill there too"), AlsoThere);
        m_basicSignIn->addItem(tr("Fill only there"), OnlyThere);
        m_basicSignIn->addItem(tr("Never fill there"), NeverThere);
        m_basicSignIn->setCurrentIndex(on(BrowserService::OPTION_ONLY_HTTP_AUTH)  ? OnlyThere
                                       : on(BrowserService::OPTION_NOT_HTTP_AUTH) ? NeverThere
                                                                                  : AlsoThere);
        auto* basicRow = new QHBoxLayout;
        basicRow->setContentsMargins(0, 0, 0, 0);
        basicRow->addWidget(m_basicSignIn, 1);
        browser->addLayout(field(tr("In the browser's own sign-in window"), m_basicSignIn, basicRow));
        m_folderDecides = new QLabel(tr("The folder decides what is grey here."), body);
        m_folderDecides->setObjectName(QStringLiteral("qaflEditFolderDecides"));
        m_folderDecides->setProperty("qaflEditFieldLabel", true);
        m_folderDecides->setTextFormat(Qt::PlainText);
        m_folderDecides->setWordWrap(true);
        Type::apply(m_folderDecides, Type::caption);
        applySecondaryColor(m_folderDecides);
        browser->addWidget(m_folderDecides);
        m_fillingFold.layout->addLayout(browser);
        connect(m_offer, &QCheckBox::toggled, this, &Card::refreshFolds);
        connect(m_submit, &QCheckBox::toggled, this, &Card::refreshFolds);
        connect(m_basicSignIn, &QComboBox::currentIndexChanged, this, &Card::refreshFolds);
    }
#endif

    void Card::addFillingFold()
    {
        m_fillingFold = addFold("qaflEditFilling", QStringLiteral("auto-type"), tr("How it fills"));
        auto* body = m_fillingFold.body;
#ifdef KPXC_FEATURE_BROWSER
        if (config()->get(Config::Browser_Enabled).toBool()) {
            addBrowserFilling(body);
        }
#endif

        auto* typing = new QVBoxLayout;
        typing->setContentsMargins(0, 0, 0, 0);
        typing->setSpacing(Metrics::s(Metrics::Space2));
        typing->addWidget(smallHeading(tr("In other apps, by typing"), body));
        auto* types = new SwitchLine(tr("Type this item into apps"), "qaflEditAutoType", body);
        m_autoType = types->check();
        m_autoType->setChecked(m_entry->autoTypeEnabled());
        typing->addWidget(types);

        m_order = new Choice(tr("What it types"), "qaflEditOrder", body);
        m_order->addItem(tr("What the folder says"));
        m_order->addItem(tr("My own order"));
        m_order->setCurrentIndex(m_entry->defaultAutoTypeSequence().isEmpty() ? 0 : 1);
        m_sequence = line(tr("My own order"), "qaflEditSequence", m_entry->effectiveAutoTypeSequence(), true, body);
        Type::apply(m_sequence, Type::mono);
        auto* order = new QVBoxLayout;
        order->setContentsMargins(0, 0, 0, 0);
        order->setSpacing(Metrics::s(6));
        order->addWidget(m_order);
        order->addWidget(m_sequence);
        typing->addLayout(field(tr("What it types"), m_order, order));

        typing->addSpacing(Metrics::s(Metrics::Space1));
        auto* also = new QLabel(tr("Also in windows named"), body);
        also->setProperty("qaflEditFieldLabel", true);
        also->setTextFormat(Qt::PlainText);
        also->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
        Type::apply(also, Type::captionStrong);
        typing->addWidget(also);
        m_windowLines = new QVBoxLayout;
        m_windowLines->setContentsMargins(0, 0, 0, 0);
        m_windowLines->setSpacing(Metrics::s(Metrics::Space3));
        typing->addLayout(m_windowLines);
        auto* addWindow = button(tr("Add a window"), "qaflEditAddWindow", body);
        addWindow->setProperty("qaflOnTint", true);
        typing->addWidget(addWindow, 0, Qt::AlignLeading);
        m_fillingFold.layout->addLayout(typing);
        for (const auto& association : m_entry->autoTypeAssociations()->getAll()) {
            addWindowLine(association);
        }

        const auto refresh = [this] {
            m_sequence->setVisible(m_order->currentIndex() == 1);
            refreshFolds();
        };
        m_sequence->setVisible(m_order->currentIndex() == 1);
        connect(m_autoType, &QCheckBox::toggled, this, &Card::refreshFolds);
        connect(m_order, &QComboBox::currentIndexChanged, this, refresh);
        connect(addWindow, &QPushButton::clicked, this, [this] {
            addWindowLine({});
            refreshFolds();
            rebuildTabOrder();
            m_windows.constLast().window->setFocus(Qt::OtherFocusReason);
        });
        refreshFolderRules();
    }

    void Card::addWindowLine(const AutoTypeAssociations::Association& association)
    {
        auto* line = new QWidget(m_fillingFold.body);
        auto* rows = new QVBoxLayout(line);
        rows->setContentsMargins(0, 0, 0, 0);
        rows->setSpacing(Metrics::s(6));
        auto* first = new QHBoxLayout;
        first->setContentsMargins(0, 0, 0, 0);
        first->setSpacing(Metrics::s(Metrics::Space1));
        auto* window = new WindowSelectComboBox(line);
        window->setObjectName(QStringLiteral("qaflEditWindow"));
        window->setEditable(true);
        window->setAccessibleName(tr("Window name"));
        window->setMinimumHeight(Metrics::s(36));
        window->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        window->lineEdit()->setPlaceholderText(tr("Window name, * stands for anything"));
        window->lineEdit()->setText(association.window);
        first->addWidget(window, 1);
        auto* remove = new GhostButton(line, [] {
            return icons()->icon(QStringLiteral("trash"), true, QColor(current().textSecondary));
        });
        remove->setObjectName(QStringLiteral("qaflEditRemoveWindow"));
        remove->setAccessibleName(tr("Remove this window"));
        remove->setToolTip(tr("Remove this window"));
        first->addWidget(remove);
        rows->addLayout(first);
        auto* sequence = this->line(tr("What it types there"), "qaflEditWindowSequence", association.sequence, true, line);
        sequence->setPlaceholderText(tr("The usual order"));
        const auto suitFont = [sequence] {
            Type::apply(sequence, sequence->text().isEmpty() ? Type::body : Type::mono);
        };
        suitFont();
        connect(sequence, &QLineEdit::textChanged, sequence, suitFont);
        rows->addWidget(sequence);
        m_windowLines->addWidget(line);
        m_windows.append({line, window, sequence});
        connect(remove, &QToolButton::clicked, this, [this, line] {
            m_windows.removeIf([line](const WindowLine& one) { return one.widget == line; });
            line->hide();
            line->deleteLater();
            refreshFolds();
            rebuildTabOrder();
        });
    }

    // A folder can settle these for everything in it. Then the switch shows what the folder says and stays still.
    void Card::refreshFolderRules()
    {
#ifdef KPXC_FEATURE_BROWSER
        if (!m_offer) {
            return;
        }
        const auto* group = chosenGroup();
        const auto decided = [group](const QString& option) {
            return group && group->resolveCustomDataTriState(option) != Group::Inherit;
        };
        const auto says = [group](const QString& option) { return group->resolveBrowserOptionEnabled(option); };
        const bool offer = decided(BrowserService::OPTION_HIDE_ENTRY);
        const bool submit = decided(BrowserService::OPTION_SKIP_AUTO_SUBMIT);
        const bool basic = decided(BrowserService::OPTION_ONLY_HTTP_AUTH) || decided(BrowserService::OPTION_NOT_HTTP_AUTH);
        if (offer) {
            m_offer->setChecked(!says(BrowserService::OPTION_HIDE_ENTRY));
        }
        if (submit) {
            m_submit->setChecked(!says(BrowserService::OPTION_SKIP_AUTO_SUBMIT));
        }
        if (basic) {
            m_basicSignIn->setCurrentIndex(says(BrowserService::OPTION_ONLY_HTTP_AUTH)  ? OnlyThere
                                           : says(BrowserService::OPTION_NOT_HTTP_AUTH) ? NeverThere
                                                                                        : AlsoThere);
        }
        m_offer->parentWidget()->setEnabled(!offer);
        m_submit->parentWidget()->setEnabled(!submit);
        m_basicSignIn->setEnabled(!basic);
        m_folderDecides->setVisible(offer || submit || basic);
#endif
    }

    // --- What the rows say -----------------------------------------------------------------------------------

    void Card::refreshFolds()
    {
        if (m_retired || !m_ready) {
            return;
        }
        const QString comma = isRightToLeft() ? QStringLiteral("، ") : QStringLiteral(", ");
        const QString stop = QStringLiteral(". ");

        QStringList code;
        code << (hasTotpConfigured() ? tr("On") : tr("Off"));
        if (const auto codes = Watchtower::parseRecoveryCodes(recoveryRaw()).size(); codes > 0) {
            code << tr("%n recovery code(s)", nullptr, int(codes));
        }
        m_codeFold.row->setWords(tr("One-time code"),
                                 code.size() == 1 && !hasTotpConfigured()
                                     ? tr("The six digits a site asks for after the password.")
                                     : code.join(comma));

        const auto tags = m_tags->tags();
        const QString folder = isolateBidi(m_folder->currentText());
        m_placeFold.row->setWords(tr("Folder and tags"),
                                  tags.isEmpty() ? folder : folder + stop + tags.join(comma));

        QStringList extras;
        if (const int when = m_expires->currentData().toInt(); when == OnADate) {
            extras << tr("Expires on %1").arg(isolateLtr(formatDate(m_expiryDate->date())));
        } else if (when != Never) {
            extras << tr("Expires: %1").arg(m_expires->currentText());
        }
        const auto* files = m_attachments ? m_attachments.get() : m_entry->attachments();
        if (const auto count = files->keys().size(); count > 0) {
            extras << tr("%n file(s)", nullptr, int(count));
        }
        const auto fields = std::count_if(m_rows.cbegin(), m_rows.cend(), [this](const AttributeRow& row) { return row.host == m_extras; });
        if (fields > 0) {
            extras << tr("%n extra field(s)", nullptr, int(fields));
        }
        if (m_excluded->isChecked()) {
            extras << tr("Left out of Safety");
        }
        m_extrasFold.row->setWords(tr("Expiry, files, extra fields"), extras.isEmpty() ? tr("None") : extras.join(comma));

        QStringList filling;
        if (m_offer && !m_offer->isChecked()) {
            filling << tr("Not offered in the browser");
        } else {
            if (m_submit && !m_submit->isChecked()) {
                filling << tr("Fills without signing in");
            }
            if (m_basicSignIn && m_basicSignIn->currentIndex() == OnlyThere) {
                filling << tr("Only in the browser's sign-in window");
            }
        }
        if (!m_autoType->isChecked()) {
            filling << tr("Not typed into apps");
        } else {
            if (m_order->currentIndex() == 1) {
                filling << tr("Types in your own order");
            }
            if (!m_windows.isEmpty()) {
                filling << tr("%n window(s) named", nullptr, int(m_windows.size()));
            }
        }
        m_fillingFold.row->setWords(tr("How it fills"),
                                    filling.isEmpty() ? tr("The usual way") : filling.join(comma));
    }

    // --- Reading and writing ---------------------------------------------------------------------------------

    Rare Card::rare() const
    {
        Rare now;
        const auto* group = chosenGroup();
        now.group = group ? group->uuid() : QUuid();
        now.expires = m_expires->currentData().toInt() != Never;
        if (now.expires) {
            now.expiry = m_expiryDate->dateTime().toUTC();
            now.expiry.setTime(QTime(now.expiry.time().hour(), now.expiry.time().minute(), now.expiry.time().second()));
        }
        now.excluded = m_excluded->isChecked();
        now.autoType = m_autoType->isChecked();
        if (m_order->currentIndex() == 1) {
            now.sequence = m_sequence->text();
        }
        for (const auto& line : m_windows) {
            const AutoTypeAssociations::Association one{line.window->currentText(), line.sequence->text()};
            if (!one.window.trimmed().isEmpty()) {
                now.windows.append(one);
            }
        }
        if (m_offer) {
            if (m_offer->isEnabled()) {
                now.hidden = !m_offer->isChecked();
            }
            if (m_submit->isEnabled()) {
                now.noSubmit = !m_submit->isChecked();
            }
            if (m_basicSignIn->isEnabled()) {
                now.basicSignIn = m_basicSignIn->currentIndex();
            }
        }
        now.iconUuid = m_iconUuid;
        now.iconNumber = m_iconNumber;
        return now;
    }

    // Only what changed is written: an item keeps every other value exactly as it was.
    void Card::writeRare(Entry* entry, const Rare& wanted) const
    {
        const auto& before = m_rareBefore;
        if (wanted.expires != before.expires || wanted.expiry != before.expiry) {
            entry->setExpires(wanted.expires);
            if (wanted.expires) {
                entry->setExpiryTime(wanted.expiry);
            }
        }
        if (wanted.excluded != before.excluded) {
            entry->setExcludeFromReports(wanted.excluded);
        }
        if (wanted.autoType != before.autoType) {
            entry->setAutoTypeEnabled(wanted.autoType);
        }
        if (wanted.sequence != before.sequence) {
            entry->setDefaultAutoTypeSequence(wanted.sequence);
        }
        if (wanted.windows != before.windows) {
            AutoTypeAssociations windows;
            for (const auto& one : wanted.windows) {
                windows.add(one);
            }
            entry->autoTypeAssociations()->copyDataFrom(&windows);
        }
#ifdef KPXC_FEATURE_BROWSER
        const auto put = [entry](const QString& option, bool on) {
            // "Off" is the usual, so it is only written over an earlier "on".
            if (on || entry->customData()->contains(option)) {
                entry->customData()->set(option, on ? TRUE_STR : FALSE_STR);
            }
        };
        if (wanted.hidden && wanted.hidden != before.hidden) {
            put(BrowserService::OPTION_HIDE_ENTRY, *wanted.hidden);
        }
        if (wanted.noSubmit && wanted.noSubmit != before.noSubmit) {
            put(BrowserService::OPTION_SKIP_AUTO_SUBMIT, *wanted.noSubmit);
        }
        if (wanted.basicSignIn && wanted.basicSignIn != before.basicSignIn) {
            put(BrowserService::OPTION_ONLY_HTTP_AUTH, *wanted.basicSignIn == OnlyThere);
            put(BrowserService::OPTION_NOT_HTTP_AUTH, *wanted.basicSignIn == NeverThere);
        }
#endif
        if (wanted.iconUuid != before.iconUuid || wanted.iconNumber != before.iconNumber) {
            if (wanted.iconUuid.isNull()) {
                entry->setIcon(wanted.iconNumber);
            } else {
                entry->setIcon(wanted.iconUuid);
            }
        }
    }

    // A typing order with a mistake is told once. Saving again keeps it, as it always could.
    bool Card::checkSequences()
    {
        QList<QLineEdit*> lines;
        if (m_order->currentIndex() == 1) {
            lines.append(m_sequence);
        }
        for (const auto& one : m_windows) {
            lines.append(one.sequence);
        }
        QStringList written;
        for (const auto* one : lines) {
            written << one->text();
        }
        const auto all = written.join(u'\n');
        if (all == m_sequencesToldOff && !all.isEmpty()) {
            return true;
        }
        for (auto* one : lines) {
            QString error;
            if (!one->text().isEmpty() && !AutoType::verifyAutoTypeSyntax(one->text(), m_entry, error)) {
                openFoldOf(one);
                one->setFocus(Qt::OtherFocusReason);
                m_scroll->ensureWidgetVisible(one);
                showProblem(tr("The typing order has a mistake: %1 Save again to keep it anyway.")
                                .arg(error.endsWith(u'.') ? error : error + u'.'));
                m_sequencesToldOff = all;
                return false;
            }
        }
        return true;
    }

    QStringList Card::changedNames() const
    {
        QStringList names;
        const auto add = [&names](bool changed, const QString& name) {
            if (changed) {
                names << name;
            }
        };
        const auto now = rare();
        const auto& before = m_rareBefore;
        add(m_title->text() != original(EntryAttributes::TitleKey), tr("title"));
        add(m_username->text() != original(EntryAttributes::UserNameKey), tr("username"));
        add(m_password->text() != original(EntryAttributes::PasswordKey), tr("password"));
        add(m_url->text() != original(EntryAttributes::URLKey) || websitesChanged(), tr("website"));
        add(notes() != originalNotes(), tr("notes"));
        add(m_totpDraft != nullptr && attributesChanged(), tr("one-time code"));
        add(recoveryCodesModified(), tr("recovery codes"));
        add(m_totpDraft == nullptr && attributesChanged(), tr("fields"));
        add(now.group != before.group, tr("folder"));
        add(m_tags->tags() != m_originalTags, tr("tags"));
        add(m_attachments && *m_attachments != *m_entry->attachments(), tr("files"));
        add(now.expires != before.expires || now.expiry != before.expiry, tr("expiry"));
        add(now.excluded != before.excluded, tr("Safety"));
        add(now.iconUuid != before.iconUuid || now.iconNumber != before.iconNumber, tr("picture"));
        add(now.autoType != before.autoType || now.sequence != before.sequence || now.windows != before.windows
                || now.hidden != before.hidden || now.noSubmit != before.noSubmit
                || now.basicSignIn != before.basicSignIn,
            tr("how it fills"));
        return names;
    }

    // --- The picture -----------------------------------------------------------------------------------------

    void Card::refreshPicture()
    {
        if (!m_ready || !m_entry) {
            return;
        }
        const int side = Metrics::s(64);
        const bool untouched = m_iconUuid == m_rareBefore.iconUuid && m_iconNumber == m_rareBefore.iconNumber;
        const bool isLogin = QLatin1String(NewItem::detectType(m_entry).id) == QLatin1String("login");
        QPixmap picture;
        if (untouched && (!m_iconUuid.isNull() || !isLogin)) {
            picture = IconTheme::entryIconPixmap(m_entry, IconSize::Large, m_picture, side);
        } else if (!m_iconUuid.isNull()) {
            picture = Icons::customIconPixmap(m_database->database().data(), m_iconUuid, IconSize::Large);
        } else {
            // The letters follow the name while it is being written.
            picture = IconTheme::draftIconPixmap(m_title->text(), m_url->text(), m_iconNumber, IconSize::Large, m_picture, side);
        }
        m_picture->setPicture(picture);
    }

    void Card::openPicture()
    {
        IconStruct now;
        now.uuid = m_iconUuid;
        now.number = m_iconNumber;
        choosePicture(m_database, m_entry->uuid(), now, m_url->text(), [card = QPointer<Card>(this)](const IconStruct& chosen) {
            if (card && !card->m_retired) {
                card->m_iconUuid = chosen.uuid;
                card->m_iconNumber = chosen.number < 0 ? Entry::DefaultIconNumber : chosen.number;
                card->refreshPicture();
            }
        });
    }

    void choosePicture(DatabaseWidget* database,
                       const QUuid& owner,
                       const IconStruct& now,
                       const std::optional<QString>& address,
                       const std::function<void(const IconStruct&)>& chosen)
    {
        auto* over = address ? static_cast<QWidget*>(database) : QApplication::activeModalWidget();
        auto* window = new SmallWindow(over ? over : database, Text::tr("Picture"), SmallWindow::Width::Wide);
        window->setObjectName(QStringLiteral("qaflEditPictureWindow"));
        Sheet::deleteAfterUse(window);
        window->closeWith(database);
        auto* choice = new EditWidgetIcons(window);
        choice->setShowApplyIconToButton(!address); // a folder can hand its picture on to what is in it
        choice->load(owner, database->database(), now, address.value_or(QString()));
        // Only the list that is being picked from shows.
        const QPair<const char*, const char*> lists[] = {{"defaultIconsRadio", "defaultIconsView"},
                                                         {"customIconsRadio", "customIconsView"}};
        for (const auto& [radioName, viewName] : lists) {
            auto* radio = choice->findChild<QRadioButton*>(QLatin1String(radioName));
            auto* view = choice->findChild<QListView*>(QLatin1String(viewName));
            if (radio && view) {
                view->setFrameShape(QFrame::NoFrame);
                view->setVisible(radio->isChecked());
                QObject::connect(radio, &QRadioButton::toggled, view, &QWidget::setVisible);
            }
        }
        window->body()->addWidget(choice);
        auto* told = window->addText({});
        told->hide();
        QObject::connect(choice, &EditWidgetIcons::messageEditEntry, told, [told](const QString& text) {
            told->setText(text);
            told->setVisible(!text.isEmpty());
        });
        QObject::connect(choice, &EditWidgetIcons::messageEditEntryDismiss, told, &QWidget::hide);
        auto* done = window->addMainButton(Text::tr("Use it"));
        done->setObjectName(QStringLiteral("qaflEditPictureDone"));
        QObject::connect(done, &QPushButton::clicked, window, &QDialog::accept);
        QObject::connect(window->addWordButton(Text::tr("Cancel")), &QPushButton::clicked, window, &QDialog::reject);
        QObject::connect(window, &QDialog::accepted, choice, [choice, chosen] { chosen(choice->state()); });
        window->open();
    }
} // namespace Qafl::Edit::detail
