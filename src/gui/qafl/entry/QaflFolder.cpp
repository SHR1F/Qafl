/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "gui/qafl/entry/QaflFolder.h"

#include "config-keepassx.h"
#include "core/Clock.h"
#include "core/Config.h"
#include "core/Database.h"
#include "core/Group.h"
#include "core/Metadata.h"
#include "gui/DatabaseIcons.h"
#include "gui/DatabaseWidget.h"
#include "gui/EditWidgetIcons.h"
#include "gui/Icons.h"
#include "gui/MessageBox.h"
#include "gui/PasswordWidget.h"
#include "gui/qafl/entry/QaflEditCard_p.h"
#include "gui/qafl/settings/QaflSettingsPages.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/qafl/windows/QaflWindowForm.h"
#include "gui/styles/qafl/QaflDateBox.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflRows.h"
#include "gui/styles/qafl/QaflSheet.h"
#include "gui/styles/qafl/QaflType.h"
#include "keeshare/KeeShare.h"
#include "keeshare/KeeShareSettings.h"
#include "keeshare/group/EditGroupWidgetKeeShare.h"
#ifdef KPXC_FEATURE_BROWSER
#include "browser/BrowserService.h"
#endif

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDateTimeEdit>
#include <QDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QToolButton>
#include <QVBoxLayout>

namespace Qafl::Folder
{
    using namespace SettingsPages;
    using Edit::detail::GhostButton;

    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::Folder)
        };

        constexpr int Never = 0;
        constexpr int OnADate = -1;

        enum SignInWindow
        {
            LikeAbove,
            AlsoThere,
            OnlyThere,
            NeverThere,
        };

        Group::TriState flipped(Group::TriState answer)
        {
            return answer == Group::Enable ? Group::Disable : answer == Group::Disable ? Group::Enable : Group::Inherit;
        }

        QString sharedWords(const Group* folder)
        {
            const auto reference = KeeShare::referenceOf(folder);
            const auto file = isolateLtr(QFileInfo(reference.path).fileName());
            switch (reference.type) {
            case KeeShareSettings::ImportFrom:
                return Text::tr("Receives from %1").arg(file);
            case KeeShareSettings::ExportTo:
                return Text::tr("Sends to %1").arg(file);
            case KeeShareSettings::SynchronizeWith:
                return Text::tr("Sends to and receives from %1").arg(file);
            default:
                return Text::tr("For family, with its own password (KeeShare).");
            }
        }

        // Sharing one folder as an encrypted file. KeeShare's own controls do the work.
        void openSharing(QWidget* over, DatabaseWidget* database, Group* draft, const std::function<void()>& changed)
        {
            auto* window = new QDialog(over);
            window->setObjectName(QStringLiteral("qaflFolderSharing"));
            Sheet::deleteAfterUse(window);
            window->setProperty("qaflSheetRoom", 500);
            QObject::connect(database, &DatabaseWidget::databaseLockRequested, window, &QDialog::reject);
            const auto before = KeeShare::referenceOf(draft);
            const bool shared = before.type != KeeShareSettings::Inactive;

            Windows::Form form(window, Text::tr("Share “%1” as a file").arg(isolateBidi(draft->name())));
            auto* parts = new EditGroupWidgetKeeShare(window);
            parts->setGroup(draft, database->database());
            parts->hide();

            auto where = form.rows();
            auto* way = parts->findChild<QComboBox*>(QStringLiteral("typeComboBox"));
            const QString names[] = {Text::tr("Not shared"),
                                     Text::tr("Only receive from it"),
                                     Text::tr("Only send to it"),
                                     Text::tr("Send and receive")};
            for (int i = 0; i < way->count(); ++i) {
                way->setItemText(i, names[way->itemData(i).toInt()]);
            }
            addLabeledOption(form.page(), where, new QLabel(Text::tr("What the file is for"), where.card), way, {});
            auto* folders = parts->findChild<QCheckBox*>(QStringLiteral("keepGroupsCheckbox"));
            addSwitch(form.page(), where, folders, Text::tr("Keep the folders inside it"), {});
            finalizeSection(where);

            auto* file = parts->findChild<QLineEdit*>(QStringLiteral("pathEdit"));
            auto* pick = parts->findChild<QToolButton*>(QStringLiteral("pathSelectionButton"));
            pick->setText(Text::tr("Choose…"));
            auto* place = new QWidget(window);
            auto* line = new QHBoxLayout(place);
            line->setContentsMargins(0, 0, 0, 0);
            line->setSpacing(Metrics::s(Metrics::Space2));
            line->addWidget(file, 1);
            line->addWidget(pick);
            setLtrText(file);
            form.addField(Text::tr("File"), place);
            file->setAccessibleName(Text::tr("File"));
            auto* password = parts->findChild<PasswordWidget*>(QStringLiteral("passwordEdit"));
            form.addField(Text::tr("Its own password"),
                          password,
                          Text::tr("Give it to the other person yourself. Their Qafl or KeePassXC opens the file with it."));
            auto* told = parts->findChild<QWidget*>(QStringLiteral("messageWidget"));
            const bool telling = !told->isHidden();
            form.add(told);

            auto* done = new QPushButton(shared ? Text::tr("Save") : Text::tr("Start sharing"), window);
            done->setObjectName(QStringLiteral("qaflFolderShareDone"));
            done->setDefault(true);
            auto* stop = shared ? new QPushButton(Text::tr("Stop sharing"), window) : nullptr;
            auto* leave = new QPushButton(Text::tr("Cancel"), window);
            leave->setAutoDefault(false);
            form.endWith(done, stop ? QList<QPushButton*>{stop} : QList<QPushButton*>{}, leave);
            for (auto* part : QList<QWidget*>{way, file, pick, password}) {
                part->show();
            }
            told->setVisible(telling);
            if (!shared) {
                way->setCurrentIndex(way->findData(int(KeeShareSettings::SynchronizeWith)));
            }

            const auto ready = [way, file, done] {
                done->setEnabled(way->currentData().toInt() == KeeShareSettings::Inactive || !file->text().isEmpty());
            };
            ready();
            QObject::connect(way, &QComboBox::currentIndexChanged, done, ready);
            QObject::connect(file, &QLineEdit::textChanged, done, ready);
            QObject::connect(done, &QPushButton::clicked, window, [window, file, draft] {
                auto now = KeeShare::referenceOf(draft); // what is typed counts, also while its field has the focus
                now.path = file->text();
                KeeShare::setReferenceTo(draft, now);
                window->accept();
            });
            if (stop) {
                stop->setObjectName(QStringLiteral("qaflFolderShareStop"));
                stop->setAutoDefault(false);
                QObject::connect(stop, &QPushButton::clicked, window, [window, draft] {
                    KeeShare::setReferenceTo(draft, KeeShareSettings::Reference());
                    window->accept();
                });
            }
            QObject::connect(leave, &QPushButton::clicked, window, &QDialog::reject);
            QObject::connect(window, &QDialog::rejected, over, [draft, before] { KeeShare::setReferenceTo(draft, before); });
            QObject::connect(window, &QDialog::finished, over, changed);
            window->open();
        }

        class Window final : public QDialog
        {
        public:
            Window(DatabaseWidget* database,
                   Group* folder,
                   Group* inside,
                   bool isNew,
                   const std::function<void(bool)>& finished)
                : QDialog(database->window())
                , m_database(database)
                , m_folder(folder)
                , m_inside(inside)
                , m_draft(folder->clone(Entry::CloneNoFlags, Group::CloneNoFlags))
                , m_new(isNew)
                , m_finished(finished)
            {
                setObjectName(QStringLiteral("qaflFolderWindow"));
                Sheet::deleteAfterUse(this);
                setProperty("qaflSheetRoom", 500);
                Windows::Form form(this, isNew ? Text::tr("New folder") : Text::tr("Folder"));
                addName(form);
                auto rows = form.rows();
                addPlace(form, rows);
                addSharing(form, rows);
                addMore(form, rows);
                finalizeSection(rows);

                m_save = new QPushButton(Text::tr("Save"), this);
                m_save->setObjectName(QStringLiteral("qaflFolderSave"));
                m_save->setDefault(true);
                auto* leave = new QPushButton(Text::tr("Cancel"), this);
                leave->setObjectName(QStringLiteral("qaflFolderCancel"));
                leave->setAutoDefault(false);
                form.endWith(m_save, {}, leave);
                connect(m_save, &QPushButton::clicked, this, &Window::save);
                connect(leave, &QPushButton::clicked, this, &Window::reject);
                connect(m_name, &QLineEdit::textChanged, this, [this] { m_save->setEnabled(!m_name->text().trimmed().isEmpty()); });
                m_save->setEnabled(!m_name->text().trimmed().isEmpty());

                // A vault that locks takes the window with it, and nothing is asked.
                connect(database, &DatabaseWidget::databaseLockRequested, this, &Window::leave);
                connect(database, &DatabaseWidget::databaseReplaced, this, &Window::leave);
                refreshAbove();
                m_before = answers();
                m_name->setFocus();
                m_name->selectAll();
            }

            void reject() override
            {
                if (m_folder && answers() != m_before && !onlyNamed()) {
                    const auto question = [](const char* text) { return QCoreApplication::translate("EditGroupWidget", text); };
                    const auto answer = MessageBox::question(this,
                                                             question("Keep the changes to this folder?"),
                                                             question("Group has unsaved changes"),
                                                             MessageBox::Cancel | MessageBox::Save | MessageBox::Discard,
                                                             MessageBox::Cancel);
                    if (m_left || answer == MessageBox::Cancel) { // or the vault locked under the question
                        return;
                    }
                    if (answer == MessageBox::Save) {
                        save();
                        return;
                    }
                }
                leave();
            }

        private:
            void leave()
            {
                if (!m_left) {
                    m_left = true;
                    QDialog::reject();
                    m_finished(false);
                }
            }

            // --- The name and the picture ------------------------------------------------------------------------

            void addName(Windows::Form& form)
            {
                auto* line = new QWidget(this);
                auto* parts = new QHBoxLayout(line);
                parts->setContentsMargins(0, 0, 0, 0);
                parts->setSpacing(Metrics::s(Metrics::Space2));
                m_picture = new GhostButton(line, [this] { return picture(); });
                m_picture->setObjectName(QStringLiteral("qaflFolderPicture"));
                m_picture->setIconSize(Metrics::size(20, 20));
                m_picture->setAccessibleName(Text::tr("Change its picture"));
                m_picture->setToolTip(Text::tr("Change its picture"));
                m_name = new QLineEdit(m_draft->name(), line);
                m_name->setObjectName(QStringLiteral("qaflFolderName"));
                parts->addWidget(m_picture);
                parts->addWidget(m_name, 1);
                form.addField(Text::tr("Name"), line);
                m_name->setAccessibleName(Text::tr("Name"));
                form.page().tabOrder << m_name << m_picture;
                m_look.uuid = m_draft->iconUuid();
                m_look.number = m_draft->iconNumber();
                m_picture->refreshIcon();
                connect(m_picture, &QToolButton::clicked, this, [this] {
                    Edit::detail::choosePicture(m_database, m_draft->uuid(), m_look, std::nullopt, [this](const IconStruct& now) {
                        m_look = now;
                        if (m_look.uuid.isNull() && m_look.number < 0) {
                            m_look.number = Group::DefaultIconNumber;
                        }
                        m_picture->refreshIcon();
                    });
                });
            }

            QIcon picture() const
            {
                return m_look.uuid.isNull()
                           ? QIcon(databaseIcons()->icon(m_look.number, IconSize::Medium))
                           : QIcon(Icons::customIconPixmap(m_database->database().data(), m_look.uuid, IconSize::Medium));
            }

            // --- Where it is -------------------------------------------------------------------------------------

            void addPlace(Windows::Form& form, Section& rows)
            {
                if (!m_inside) {
                    return;
                }
                m_place = addChoice(form.page(), rows, "qaflFolderInside", Text::tr("Inside"), {});
                m_place->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
                m_place->setMinimumWidth(Metrics::s(220));
                const auto vault = m_database->database();
                const auto* deleted = vault->metadata()->recycleBin();
                for (auto* group : vault->rootGroup()->groupsRecursive(true)) {
                    const bool here = group == m_inside;
                    if (!here && (Edit::detail::isInside(group, m_folder) || (deleted && Edit::detail::isInside(group, deleted)))) {
                        continue;
                    }
                    m_place->addItem(group->parentGroup() ? Edit::detail::pathOf(group) : Text::tr("Nothing, it stands alone"),
                                     group->uuid());
                }
                m_place->setCurrentIndex(m_place->findData(m_inside->uuid()));
                connect(m_place, &QComboBox::currentIndexChanged, this, &Window::refreshAbove);
#ifdef KPXC_FEATURE_BROWSER
                addOffer(form, rows);
#endif
            }

            Group* above() const
            {
                auto* group = m_place ? m_database->database()->rootGroup()->findGroupByUuid(m_place->currentData().toUuid()) : nullptr;
                return group ? group : m_inside.data();
            }

            // A choice of yes, no, or whatever the folder above says.
            QComboBox* addRule(Windows::Form& form,
                               Section& rows,
                               const char* name,
                               const QString& title,
                               const QString& help,
                               Group::TriState now,
                               const std::function<bool(const Group*)>& saidAbove)
            {
                auto* rule = addChoice(form.page(), rows, name, title, help);
                rule->addItem(QString(), int(Group::Inherit));
                rule->addItem(Text::tr("Yes"), int(Group::Enable));
                rule->addItem(Text::tr("No"), int(Group::Disable));
                rule->setCurrentIndex(rule->findData(int(now)));
                m_said.append([this, rule, saidAbove] {
                    const auto* group = above();
                    const bool yes = group ? saidAbove(group) : saidAbove(nullptr);
                    rule->setItemText(0, yes ? Text::tr("Same as above: yes") : Text::tr("Same as above: no"));
                });
                m_more.append(rule->parentWidget());
                return rule;
            }

            void refreshAbove()
            {
                for (const auto& say : m_said) {
                    say();
                }
            }

#ifdef KPXC_FEATURE_BROWSER
            static bool saysAbove(const Group* group, const QString& option)
            {
                return group && group->resolveBrowserOptionEnabled(option);
            }

            void addOffer(Windows::Form& form, Section& rows)
            {
                if (!config()->get(Config::Browser_Enabled).toBool()) {
                    return;
                }
                const auto own = m_draft->resolveCustomDataTriState(BrowserService::OPTION_HIDE_ENTRY, false);
                m_offer = new QCheckBox(rows.card);
                m_offer->setObjectName(QStringLiteral("qaflFolderOffer"));
                m_offer->setChecked(own == Group::Inherit ? !saysAbove(m_inside, BrowserService::OPTION_HIDE_ENTRY)
                                                          : own == Group::Disable);
                addSwitch(form.page(), rows, m_offer, Text::tr("Offer its items in the browser"), {});
            }

            void addBrowserRules(Windows::Form& form, Section& rows)
            {
                if (!m_offer) {
                    return;
                }
                const auto own = [this](const QString& option) { return m_draft->resolveCustomDataTriState(option, false); };
                m_submit = addRule(form, rows, "qaflFolderSubmit", Text::tr("Sign in after filling"), {},
                                   flipped(own(BrowserService::OPTION_SKIP_AUTO_SUBMIT)),
                                   [](const Group* group) { return !saysAbove(group, BrowserService::OPTION_SKIP_AUTO_SUBMIT); });
                m_www = addRule(form, rows, "qaflFolderWww", Text::tr("Count www. as the same website"), {},
                                own(BrowserService::OPTION_OMIT_WWW),
                                [](const Group* group) { return saysAbove(group, BrowserService::OPTION_OMIT_WWW); });

                m_signIn = addChoice(form.page(), rows, "qaflFolderSignIn", Text::tr("In the browser's own sign-in window"), {});
                m_signIn->addItem(Text::tr("Same as above"), LikeAbove);
                m_signIn->addItem(Text::tr("Fill there too"), AlsoThere);
                m_signIn->addItem(Text::tr("Fill only there"), OnlyThere);
                m_signIn->addItem(Text::tr("Never fill there"), NeverThere);
                const auto only = own(BrowserService::OPTION_ONLY_HTTP_AUTH);
                const auto never = own(BrowserService::OPTION_NOT_HTTP_AUTH);
                m_signIn->setCurrentIndex(only == Group::Enable                                 ? OnlyThere
                                          : never == Group::Enable                              ? NeverThere
                                          : only == Group::Inherit && never == Group::Inherit ? LikeAbove
                                                                                                : AlsoThere);
                m_more.append(m_signIn->parentWidget());

                m_browser = addChoice(form.page(), rows, "qaflFolderBrowser", Text::tr("Only for this browser"), {});
                m_browser->addItem(Text::tr("Same as above"));
                m_browser->addItem(Text::tr("Any browser"), QString());
                for (auto key : m_database->database()->metadata()->customData()->keys()) {
                    if (key.startsWith(CustomData::BrowserKeyPrefix)) {
                        key.remove(CustomData::BrowserKeyPrefix);
                        m_browser->addItem(key, key);
                    }
                }
                const auto* data = m_draft->customData();
                if (data->contains(BrowserService::OPTION_RESTRICT_KEY)) {
                    const auto key = data->value(BrowserService::OPTION_RESTRICT_KEY);
                    if (m_browser->findData(key) < 0) { // a browser that is not connected any more
                        m_browser->addItem(key, key);
                    }
                    m_browser->setCurrentIndex(m_browser->findData(key));
                }
                m_more.append(m_browser->parentWidget());
            }

            void saveBrowserRules()
            {
                if (!m_offer) {
                    return;
                }
                const auto set = [this](const QString& option, Group::TriState answer) {
                    m_draft->setCustomDataTriState(option, answer);
                };
                if (changed(m_offer)) {
                    // The same answer as the folder above is no answer of its own.
                    const bool hide = !m_offer->isChecked();
                    set(BrowserService::OPTION_HIDE_ENTRY,
                        hide == saysAbove(above(), BrowserService::OPTION_HIDE_ENTRY) ? Group::Inherit
                        : hide                                                         ? Group::Enable
                                                                                       : Group::Disable);
                }
                if (changed(m_submit)) {
                    set(BrowserService::OPTION_SKIP_AUTO_SUBMIT, flipped(answerOf(m_submit)));
                }
                if (changed(m_www)) {
                    set(BrowserService::OPTION_OMIT_WWW, answerOf(m_www));
                }
                if (changed(m_signIn)) {
                    const int there = m_signIn->currentData().toInt();
                    const auto otherwise = there == LikeAbove ? Group::Inherit : Group::Disable;
                    set(BrowserService::OPTION_ONLY_HTTP_AUTH, there == OnlyThere ? Group::Enable : otherwise);
                    set(BrowserService::OPTION_NOT_HTTP_AUTH, there == NeverThere ? Group::Enable : otherwise);
                }
                if (changed(m_browser)) {
                    if (m_browser->currentIndex() == 0) {
                        m_draft->customData()->remove(BrowserService::OPTION_RESTRICT_KEY);
                    } else {
                        m_draft->customData()->set(BrowserService::OPTION_RESTRICT_KEY, m_browser->currentData().toString());
                    }
                }
            }
#endif

            static Group::TriState answerOf(const QComboBox* rule)
            {
                return static_cast<Group::TriState>(rule->currentData().toInt());
            }

            // --- Sharing -----------------------------------------------------------------------------------------

            void addSharing(Windows::Form& form, Section& rows)
            {
                if (!m_inside) { // the whole vault is shared by sharing its file
                    return;
                }
                m_share = addActionRow(form.page(), rows, "qaflFolderShare", {}, Text::tr("Share as an encrypted file"),
                                       sharedWords(m_draft.data()));
                m_share->setEnd(ListRow::End::Arrow);
                connect(m_share, &QAbstractButton::clicked, this, [this] {
                    m_draft->setName(m_name->text().trimmed());
                    openSharing(this, m_database, m_draft.data(), [this] {
                        m_share->setWords(Text::tr("Share as an encrypted file"), sharedWords(m_draft.data()));
                    });
                });
            }

            // --- Everything else ---------------------------------------------------------------------------------

            void addMore(Windows::Form& form, Section& rows)
            {
                auto* more = addActionRow(form.page(), rows, "qaflFolderMore", {},
                                          Text::tr("Notes, expiry, typing and search"), {});
                more->setEnd(ListRow::End::Unfold);
                more->setCheckable(true);

                m_notes = new QPlainTextEdit(m_draft->notes(), rows.card);
                m_notes->setObjectName(QStringLiteral("qaflFolderNotes"));
                m_notes->setPlaceholderText(Text::tr("Notes"));
                m_notes->setAccessibleName(Text::tr("Notes"));
                m_notes->setTabChangesFocus(true);
                m_notes->setFixedHeight(Metrics::s(76));
                styleProperty(m_notes, "qaflFieldFrame", true);
                addPart(rows, m_notes);
                form.page().tabOrder.append(m_notes);

                addExpiry(form, rows);
                m_search = addRule(form, rows, "qaflFolderSearch", Text::tr("Find its items in search"), {},
                                   m_draft->searchingEnabled(),
                                   [](const Group* group) { return !group || group->resolveSearchingEnabled(); });
                m_typing = addRule(form, rows, "qaflFolderTyping", Text::tr("Type its items into other apps"), {},
                                   m_draft->autoTypeEnabled(),
                                   [](const Group* group) { return !group || group->resolveAutoTypeEnabled(); });
                m_order = addChoice(form.page(), rows, "qaflFolderOrder", Text::tr("What it types"), {});
                m_order->addItem(Text::tr("Same as above"));
                m_order->addItem(Text::tr("An order of its own"));
                m_order->setCurrentIndex(m_draft->defaultAutoTypeSequence().isEmpty() ? 0 : 1);
                m_more.append(m_order->parentWidget());
                m_sequence = new QLineEdit(m_draft->defaultAutoTypeSequence(), rows.card);
                if (m_sequence->text().isEmpty()) {
                    m_sequence->setText(m_folder->effectiveAutoTypeSequence());
                }
                m_sequence->setObjectName(QStringLiteral("qaflFolderSequence"));
                m_sequence->setAccessibleName(Text::tr("An order of its own"));
                Type::apply(m_sequence, Type::mono);
                setLtrText(m_sequence);
                auto* sequence = addPart(rows, m_sequence);
                form.page().tabOrder.append(m_sequence);
#ifdef KPXC_FEATURE_BROWSER
                addBrowserRules(form, rows);
#endif
                if (!m_new) {
                    const auto& times = m_folder->timeInfo();
                    addPart(rows, makeCaption(rows.card, Text::tr("Made on %1, changed on %2.")
                                                             .arg(formatDate(times.creationTime().toLocalTime()),
                                                                  formatDate(times.lastModificationTime().toLocalTime()))));
                }

                const auto show = [this, more, sequence] {
                    for (auto* part : std::as_const(m_more)) {
                        const bool fits = part == sequence                   ? m_order->currentIndex() == 1
                                          : part == m_date->parentWidget() ? m_expires->currentData().toInt() != Never
                                                                             : true;
                        setRowShown(part, more->isChecked() && fits);
                    }
                };
                show();
                connect(more, &QAbstractButton::toggled, this, show);
                connect(m_order, &QComboBox::currentIndexChanged, this, show);
                connect(m_expires, &QComboBox::currentIndexChanged, this, show);
            }

            // Something wider than a row, at the row's own margins.
            QWidget* addPart(Section& rows, QWidget* part)
            {
                auto* room = new QWidget(rows.card);
                auto* lines = new QVBoxLayout(room);
                lines->setContentsMargins(Metrics::margins(RowPadding, 10));
                lines->addWidget(part);
                SettingsPages::detail::addOptionRow(rows, room, false, true);
                m_more.append(room);
                return room;
            }

            void addExpiry(Windows::Form& form, Section& rows)
            {
                m_expires = addChoice(form.page(), rows, "qaflFolderExpires", Text::tr("Expires"), {});
                m_expires->addItem(Text::tr("Never"), Never);
                m_expires->addItem(Text::tr("In a month"), 1);
                m_expires->addItem(Text::tr("In 6 months"), 6);
                m_expires->addItem(Text::tr("In a year"), 12);
                m_expires->addItem(Text::tr("On a date"), OnADate);
                m_more.append(m_expires->parentWidget());
                const auto& times = m_draft->timeInfo();
                m_date = new QDateTimeEdit(rows.card);
                m_date->setObjectName(QStringLiteral("qaflFolderExpiryDate"));
                m_date->setAccessibleName(Text::tr("Expiry date"));
                m_date->setMinimumWidth(Metrics::s(ComboMinWidth));
                dressDateBox(m_date);
                m_date->setDateTime((times.expires() ? times.expiryTime() : Clock::currentDateTimeUtc()).toLocalTime());
                m_more.append(addSettingsRow(form.page(), rows, Text::tr("Expiry date"), {}, m_date));
                form.page().tabOrder.append(m_date);
                m_expires->setCurrentIndex(m_expires->findData(times.expires() ? OnADate : Never));
                connect(m_expires, &QComboBox::currentIndexChanged, this, [this] {
                    if (const int months = m_expires->currentData().toInt(); months > 0) {
                        m_date->setDateTime(Clock::currentDateTime().addMonths(months));
                    }
                });
            }

            // --- What changed ------------------------------------------------------------------------------------

            QVariantList answers() const
            {
                QVariantList now{m_look.uuid, m_look.number, int(m_look.applyTo), m_notes->toPlainText(),
                                 KeeShareSettings::Reference::serialize(KeeShare::referenceOf(m_draft.data()))};
                for (const auto* control : controls()) {
                    now.append(valueOf(control));
                }
                return now;
            }

            QList<const QWidget*> controls() const
            {
                return {m_name, m_place, m_offer, m_expires, m_date, m_search, m_typing, m_order, m_sequence,
                        m_submit, m_www, m_signIn, m_browser};
            }

            static QVariant valueOf(const QWidget* control)
            {
                if (const auto* choice = qobject_cast<const QComboBox*>(control)) {
                    return choice->currentIndex();
                }
                if (const auto* toggle = qobject_cast<const QCheckBox*>(control)) {
                    return toggle->isChecked();
                }
                if (const auto* line = qobject_cast<const QLineEdit*>(control)) {
                    return line->text();
                }
                if (const auto* date = qobject_cast<const QDateTimeEdit*>(control)) {
                    return date->dateTime();
                }
                return {};
            }

            bool changed(const QWidget* control) const
            {
                const auto all = controls();
                const int at = int(m_before.size() - all.size() + all.indexOf(control));
                return m_before.at(at) != valueOf(control);
            }

            // A new folder that only got a name is quickly made again.
            bool onlyNamed() const
            {
                auto now = answers();
                const auto name = now.size() - controls().size(); // the first of the controls
                now[name] = m_before.at(name);
                return m_new && now == m_before;
            }

            void save()
            {
                if (!m_folder || !m_save->isEnabled()) {
                    return;
                }
                auto* target = above();
                m_draft->setName(m_name->text().trimmed());
                m_draft->setNotes(m_notes->toPlainText());
                m_draft->setExpires(m_expires->currentData().toInt() != Never);
                if (m_draft->timeInfo().expires()) {
                    m_draft->setExpiryTime(m_date->dateTime().toUTC());
                }
                m_draft->setSearchingEnabled(answerOf(m_search));
                m_draft->setAutoTypeEnabled(answerOf(m_typing));
                m_draft->setDefaultAutoTypeSequence(m_order->currentIndex() == 1 ? m_sequence->text() : QString());
#ifdef KPXC_FEATURE_BROWSER
                saveBrowserRules();
#endif
                if (m_look.uuid.isNull()) {
                    m_draft->setIcon(m_look.number);
                } else {
                    m_draft->setIcon(m_look.uuid);
                }
                m_folder->copyDataFrom(m_draft.data());
                if (m_look.applyTo & ApplyIconToOptions::CHILD_GROUPS) {
                    m_folder->applyGroupIconToChildGroups();
                }
                if (m_look.applyTo & ApplyIconToOptions::CHILD_ENTRIES) {
                    m_folder->applyGroupIconToChildEntries();
                }
                m_left = true;
                QDialog::accept();
                m_finished(true);
                if (m_folder && target && target != m_folder->parentGroup() && target != m_folder) {
                    m_folder->setParent(target);
                }
            }

            QPointer<DatabaseWidget> m_database;
            QPointer<Group> m_folder;
            QPointer<Group> m_inside;
            const QScopedPointer<Group> m_draft;
            const bool m_new;
            bool m_left = false;
            const std::function<void(bool)> m_finished;
            IconStruct m_look;
            QVariantList m_before;
            QList<std::function<void()>> m_said;
            QList<QWidget*> m_more; // what shows once "Notes, expiry…" is open
            QPushButton* m_save = nullptr;
            GhostButton* m_picture = nullptr;
            QLineEdit* m_name = nullptr;
            QComboBox* m_place = nullptr;
            QCheckBox* m_offer = nullptr;
            ListRow* m_share = nullptr;
            QPlainTextEdit* m_notes = nullptr;
            QComboBox* m_expires = nullptr;
            QDateTimeEdit* m_date = nullptr;
            QComboBox* m_search = nullptr;
            QComboBox* m_typing = nullptr;
            QComboBox* m_order = nullptr;
            QLineEdit* m_sequence = nullptr;
            QComboBox* m_submit = nullptr;
            QComboBox* m_www = nullptr;
            QComboBox* m_signIn = nullptr;
            QComboBox* m_browser = nullptr;
        };
    } // namespace

    void edit(DatabaseWidget* database,
              Group* folder,
              Group* inside,
              bool isNew,
              const std::function<void(bool)>& finished)
    {
        (new Window(database, folder, inside, isNew, finished))->open();
    }
} // namespace Qafl::Folder
