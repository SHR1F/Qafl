/*
 *  Copyright (C) 2026 Qafl contributors
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 2 or (at your option)
 *  version 3 of the License.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "gui/qafl/vault/QaflImport.h"
#include "gui/styles/qafl/QaflMetrics.h"

#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/styles/qafl/QaflIcons.h"
#include "gui/styles/qafl/QaflDoor.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflType.h"

#include "gui/Icons.h"
#include "gui/PasswordWidget.h"
#include "gui/csvImport/CsvImportWidget.h"
#include "gui/wizard/ImportWizard.h"
#include "gui/wizard/ImportWizardPageReview.h"
#include "gui/wizard/ImportWizardPageSelect.h"

#include <QAbstractButton>
#include <QAbstractItemModel>
#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QEvent>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QGroupBox>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMouseEvent>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QRadioButton>
#include <QScreen>
#include <QScrollArea>
#include <QSortFilterProxyModel>
#include <QSpacerItem>
#include <QSpinBox>
#include <QStyle>
#include <QTableView>
#include <QTableWidget>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWizardPage>

#include <functional>
#include <vector>

namespace Qafl::Import
{
    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::Import)
        };

        constexpr int SourcePageId = 0;
        constexpr int SelectPageId = 1;
        constexpr int ReviewPageId = 2;
        constexpr int StepCount = 3;

        constexpr int InputHeight = 40;
        constexpr int TileHeight = 64;
        constexpr qreal TileRadius = 12.0;
        constexpr int TileIconSize = 36;
        constexpr int ReviewRowHeight = 40;

        // CsvParserModel column indices (see CsvImportWidget.cpp).
        constexpr int CsvColGroup = 0;
        constexpr int CsvColTitle = 1;
        constexpr int CsvColUsername = 2;
        constexpr int CsvColPassword = 3;
        constexpr int CsvColUrl = 4;
        constexpr int CsvColTags = 5;
        constexpr int CsvColNotes = 6;
        constexpr int CsvColTotp = 7;

        QLabel* plainLabel(const QString& text, bool secondary = false)
        {
            auto* label = new QLabel(text);
            label->setTextFormat(Qt::PlainText);
            label->setWordWrap(true);
            if (secondary) {
                label->setProperty("qaflSecondary", true);
            }
            return label;
        }

        QString isolateLtr(const QString& text)
        {
            return QStringLiteral("\u2066%1\u2069").arg(text);
        }

        struct SourceSpec
        {
            const char* id;
            ImportWizard::ImportType format;
            bool isBrand;
            bool showUnencryptedWarning;
            const char* explicitLetters; // non-null override (e.g. "1P")
            const char* fallbackIcon;    // Lucide icon name when !isBrand
            QString title;
            QString subtitle;
            QString accessibleName;
            QString instruction;
        };

        std::vector<SourceSpec> buildSources()
        {
            auto brand = [](const char* id,
                            ImportWizard::ImportType format,
                            bool unencryptedWarning,
                            const char* name,
                            const char* explicitLetters,
                            const QString& subtitle,
                            const QString& accessibleName,
                            const QString& instruction) {
                SourceSpec spec;
                spec.id = id;
                spec.format = format;
                spec.isBrand = true;
                spec.showUnencryptedWarning = unencryptedWarning;
                spec.explicitLetters = explicitLetters;
                spec.fallbackIcon = nullptr;
                spec.title = QString::fromLatin1(name);
                spec.subtitle = subtitle;
                spec.accessibleName = accessibleName;
                spec.instruction = instruction;
                return spec;
            };

            auto generic = [](const char* id,
                              ImportWizard::ImportType format,
                              bool unencryptedWarning,
                              const char* iconName,
                              const QString& title,
                              const QString& subtitle,
                              const QString& accessibleName,
                              const QString& instruction) {
                SourceSpec spec;
                spec.id = id;
                spec.format = format;
                spec.isBrand = false;
                spec.showUnencryptedWarning = unencryptedWarning;
                spec.explicitLetters = nullptr;
                spec.fallbackIcon = iconName;
                spec.title = title;
                spec.subtitle = subtitle;
                spec.accessibleName = accessibleName;
                spec.instruction = instruction;
                return spec;
            };

            return {
                brand("1pux",
                      ImportWizard::IMPORT_OPUX,
                      true,
                      "1Password",
                      "1P",
                      Text::tr("1PUX export (.1pux)"),
                      Text::tr("1Password (1PUX)"),
                      Text::tr("In 1Password, choose File › Export and pick 1PUX.")),
                brand("opvault",
                      ImportWizard::IMPORT_OPVAULT,
                      false,
                      "1Password",
                      "1P",
                      Text::tr("OPVault folder (.opvault)"),
                      Text::tr("1Password (OPVault)"),
                      Text::tr("Locate your 1Password .opvault folder, then enter the vault password below.")),
                brand("bitwarden",
                      ImportWizard::IMPORT_BITWARDEN,
                      true,
                      "Bitwarden",
                      nullptr,
                      Text::tr("JSON export (.json)"),
                      Text::tr("Bitwarden (JSON)"),
                      Text::tr("In Bitwarden, open Tools › Export vault and choose .json (not encrypted).")),
                brand("protonpass",
                      ImportWizard::IMPORT_PROTONPASS,
                      true,
                      "Proton Pass",
                      nullptr,
                      Text::tr("JSON export (.json)"),
                      Text::tr("Proton Pass (JSON)"),
                      Text::tr("In Proton Pass, open Settings › Export and choose JSON (unencrypted).")),
                brand("chrome",
                      ImportWizard::IMPORT_CSV,
                      true,
                      "Chrome",
                      nullptr,
                      Text::tr("CSV export (.csv)"),
                      Text::tr("Chrome (CSV)"),
                      Text::tr("Open Passwords in your browser settings and choose Export passwords.")),
                brand("edge",
                      ImportWizard::IMPORT_CSV,
                      true,
                      "Edge",
                      nullptr,
                      Text::tr("CSV export (.csv)"),
                      Text::tr("Edge (CSV)"),
                      Text::tr("Open Passwords in your browser settings and choose Export passwords.")),
                brand("firefox",
                      ImportWizard::IMPORT_CSV,
                      true,
                      "Firefox",
                      nullptr,
                      Text::tr("CSV export (.csv)"),
                      Text::tr("Firefox (CSV)"),
                      Text::tr("Open about:logins, click ⋯ and choose Export logins.")),
                brand("safari",
                      ImportWizard::IMPORT_CSV,
                      true,
                      "Safari",
                      nullptr,
                      Text::tr("CSV export (.csv)"),
                      Text::tr("Safari (CSV)"),
                      Text::tr("In Safari, choose File › Export › Passwords.")),
                brand("keepass1",
                      ImportWizard::IMPORT_KEEPASS1,
                      false,
                      "KeePass 1",
                      nullptr,
                      Text::tr("KeePass 1 database (.kdb)"),
                      Text::tr("KeePass 1 (.kdb)"),
                      Text::tr("Choose your KeePass 1 (.kdb) file and enter its master password or key file. "
                               "To open a .kdbx vault directly, use Open vault instead.")),
                generic("remote",
                        ImportWizard::IMPORT_REMOTE,
                        false,
                        "remote-sync",
                        Text::tr("Remote vault"),
                        Text::tr("Remote database (.kdbx)"),
                        Text::tr("Remote vault (.kdbx)"),
                        Text::tr("Enter the command that downloads your remote .kdbx vault, along with its password "
                                 "or key file.")),
                generic("other",
                        ImportWizard::IMPORT_CSV,
                        true,
                        "csv",
                        Text::tr("Other app"),
                        Text::tr("CSV export (.csv)"),
                        Text::tr("Other app (CSV)"),
                        Text::tr("Export your passwords as a .csv file from your current app, then choose the file "
                                 "below.")),
            };
        }

        // Warning icon that follows palette/theme changes (matches NoteIcon in QaflNewVault.cpp).
        class WarningIcon final : public QLabel
        {
        public:
            explicit WarningIcon(QWidget* parent)
                : QLabel(parent)
            {
                setFixedSize(Metrics::s(20), Metrics::s(20));
                setAlignment(Qt::AlignCenter);
                refresh();
            }

        protected:
            void changeEvent(QEvent* event) override
            {
                QLabel::changeEvent(event);
                if (event->type() == QEvent::PaletteChange || event->type() == QEvent::StyleChange) {
                    refresh();
                }
            }

        private:
            void refresh()
            {
                setPixmap(icons()
                              ->icon(QStringLiteral("dialog-warning"), true, QColor(current().warningIcon))
                              .pixmap(Metrics::size(16, 16), devicePixelRatioF()));
            }
        };

        // Source choice tile (64 px tall, 12 px radius, letter tile or Lucide icon + name + format hint).
        class SourceTile final : public QAbstractButton
        {
        public:
            SourceTile(int index,
                       const SourceSpec& spec,
                       std::function<void(int)> onActivate,
                       std::function<void(int, int)> onArrow,
                       QWidget* parent)
                : QAbstractButton(parent)
                , m_index(index)
                , m_spec(spec)
                , m_onActivate(std::move(onActivate))
                , m_onArrow(std::move(onArrow))
            {
                setObjectName(QStringLiteral("qaflImportTile_%1").arg(QLatin1String(spec.id)));
                setProperty("qaflImportType", static_cast<int>(spec.format));
                setProperty("qaflImportSourceId", QLatin1String(spec.id));
                setText(spec.accessibleName);
                setAccessibleName(spec.accessibleName);
                setAccessibleDescription(spec.subtitle);
                setCheckable(true);
                setCursor(Qt::PointingHandCursor);
                setFocusPolicy(Qt::StrongFocus);
                setFixedHeight(Metrics::s(TileHeight));
                setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
                setAttribute(Qt::WA_Hover, true);
            }

            QSize sizeHint() const override
            {
                return {Metrics::s(260), Metrics::s(TileHeight)};
            }

        protected:
            void mouseDoubleClickEvent(QMouseEvent* event) override
            {
                if (event->button() == Qt::LeftButton) {
                    setChecked(true);
                    if (m_onActivate) {
                        m_onActivate(m_index);
                    }
                    event->accept();
                    return;
                }
                QAbstractButton::mouseDoubleClickEvent(event);
            }

            void keyPressEvent(QKeyEvent* event) override
            {
                const int key = event->key();
                if ((key == Qt::Key_Return || key == Qt::Key_Enter) && !event->isAutoRepeat()) {
                    setChecked(true);
                    if (m_onActivate) {
                        m_onActivate(m_index);
                    }
                    event->accept();
                    return;
                }
                if (key == Qt::Key_Left || key == Qt::Key_Right || key == Qt::Key_Up || key == Qt::Key_Down
                    || key == Qt::Key_Home || key == Qt::Key_End) {
                    if (m_onArrow) {
                        m_onArrow(m_index, key);
                    }
                    event->accept();
                    return;
                }
                QAbstractButton::keyPressEvent(event);
            }

            void paintEvent(QPaintEvent*) override
            {
                const auto t = current();
                const bool selected = isChecked();
                const bool hover = !selected && underMouse();
                const bool focus = hasFocus();

                QPainter painter(this);
                painter.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);

                const QColor fill(selected ? t.accentSubtle : (hover ? t.bgControlHover : t.bgSurface));
                const QColor border(selected || focus ? t.accent : (hover ? t.borderStrong : t.borderSubtle));
                const qreal penWidth = focus ? focusRingWidth() : (selected ? 2 : 1);
                const qreal half = penWidth / 2.0;

                painter.setBrush(fill);
                painter.setPen(QPen(border, penWidth));
                painter.drawRoundedRect(QRectF(rect()).adjusted(half, half, -half, -half),
                                        TileRadius - half,
                                        TileRadius - half);

                const auto visual = [this](const QRect& logical) {
                    return QStyle::visualRect(layoutDirection(), rect(), logical);
                };

                const QRect iconRect =
                    visual(QRect(Metrics::s(14), (height() - TileIconSize) / 2, TileIconSize, TileIconSize));
                if (m_spec.isBrand) {
                    const QString letters = m_spec.explicitLetters
                        ? QString::fromLatin1(m_spec.explicitLetters)
                        : IconTheme::letters(m_spec.title);
                    const int hue = IconTheme::letterTileHue(m_spec.title);
                    const QPixmap tile = IconTheme::letterTile(letters, hue, TileIconSize, devicePixelRatioF());
                    painter.drawPixmap(iconRect, tile);
                } else {
                    painter.setPen(Qt::NoPen);
                    painter.setBrush(QColor(selected ? t.accentSelected : t.bgControl));
                    painter.drawRoundedRect(QRectF(iconRect), Metrics::sf(9.0), Metrics::sf(9.0));
                    const QColor iconColor(selected ? t.accentSubtleText : t.textPrimary);
                    const QIcon icon = icons()->icon(QLatin1String(m_spec.fallbackIcon), true, iconColor);
                    const QRect glyphRect(iconRect.center().x() - 9, iconRect.center().y() - 9, 18, 18);
                    icon.paint(&painter, glyphRect, Qt::AlignCenter);
                }

                const QRect textBounds =
                    visual(QRect(Metrics::s(62), Metrics::s(10), qMax(0, width() - 76), height() - 20));
                const QFont titleFont = Type::bodyStrong();
                const QFont subFont = Type::caption();
                const int titleH = QFontMetrics(titleFont).height();
                const int subH = QFontMetrics(subFont).height();
                const int gap = 2;
                const int top = textBounds.top() + qMax(0, (textBounds.height() - titleH - subH - gap) / 2);

                const QRect titleRect(textBounds.left(), top, textBounds.width(), titleH);
                const QRect subRect(textBounds.left(), top + titleH + gap, textBounds.width(), subH);
                const int align = QStyle::visualAlignment(layoutDirection(), Qt::AlignLeading | Qt::AlignVCenter);

                painter.setFont(titleFont);
                painter.setPen(QColor(selected ? t.accentSubtleText : t.textPrimary));
                const QString elidedTitle = painter.fontMetrics().elidedText(m_spec.title, Qt::ElideRight, titleRect.width());
                painter.drawText(titleRect, align, m_spec.isBrand ? isolateLtr(elidedTitle) : elidedTitle);

                painter.setFont(subFont);
                painter.setPen(QColor(selected ? t.textSelectedSecondary : t.textSecondary));
                const QString elidedSub = painter.fontMetrics().elidedText(m_spec.subtitle, Qt::ElideRight, subRect.width());
                painter.drawText(subRect, align, elidedSub);
            }

        private:
            const int m_index;
            const SourceSpec m_spec;
            std::function<void(int)> m_onActivate;
            std::function<void(int, int)> m_onArrow;
        };

        // Filters out secret columns (Password, Notes, TOTP), metadata columns, and trailing skipped-row
        // padding from the CSV review table while leaving upstream CsvParserModel untouched for buildDatabase().
        class SafeCsvPreviewProxy final : public QSortFilterProxyModel
        {
        public:
            SafeCsvPreviewProxy(QSpinBox* skipSpin, QObject* parent)
                : QSortFilterProxyModel(parent)
                , m_skipSpin(skipSpin)
            {
            }

            QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override
            {
                if (role == Qt::ToolTipRole || role == Qt::StatusTipRole || role == Qt::WhatsThisRole) {
                    return {};
                }
                return QSortFilterProxyModel::data(index, role);
            }

        protected:
            bool filterAcceptsRow(int sourceRow, const QModelIndex&) const override
            {
                const int total = sourceModel() ? sourceModel()->rowCount() : 0;
                const int skipped = m_skipSpin ? m_skipSpin->value() : 0;
                return sourceRow < qMax(0, total - skipped);
            }

            bool filterAcceptsColumn(int sourceColumn, const QModelIndex&) const override
            {
                if (sourceColumn == CsvColPassword || sourceColumn == CsvColNotes || sourceColumn == CsvColTotp) {
                    return false;
                }
                return sourceColumn == CsvColGroup || sourceColumn == CsvColTitle || sourceColumn == CsvColUsername
                    || sourceColumn == CsvColUrl || sourceColumn == CsvColTags;
            }

        private:
            QPointer<QSpinBox> m_skipSpin;
        };

        struct StepHeader
        {
            QWidget* root = nullptr;
            QLabel* step = nullptr;
            QLabel* title = nullptr;
            QLabel* subtitle = nullptr;
        };

        StepHeader createHeader(QWidget* parent, int stepNumber, const QString& title, const QString& subtitle)
        {
            StepHeader h;
            h.root = new QWidget(parent);
            h.root->setObjectName(QStringLiteral("qaflImportHeader"));
            auto* layout = new QVBoxLayout(h.root);
            layout->setContentsMargins(0, 0, 0, Metrics::s(Metrics::Space2));
            layout->setSpacing(Metrics::s(Metrics::Space1));

            h.step = plainLabel(Text::tr("Step %1 of %2").arg(stepNumber).arg(StepCount), true);
            h.step->setObjectName(QStringLiteral("qaflStepLabel"));
            Type::apply(h.step, Type::caption);
            layout->addWidget(h.step);

            h.title = plainLabel(title);
            h.title->setObjectName(QStringLiteral("qaflStepTitle"));
            Type::apply(h.title, Type::title);
            layout->addWidget(h.title);

            h.subtitle = plainLabel(subtitle, true);
            h.subtitle->setObjectName(QStringLiteral("qaflStepSubtitle"));
            Type::apply(h.subtitle, Type::body);
            layout->addWidget(h.subtitle);

            return h;
        }

        // Step 1 page: "Where are your passwords now?"
        // Also registers the 8 upstream fields on the exact upstream widgets of ImportWizardPageSelect
        // (since removing and re-inserting selectPage at id 1 clears its previously registered wizard fields).
        class SourcePage final : public QWizardPage
        {
        public:
            SourcePage(ImportWizardPageSelect* /*selectPage*/,
                       const std::vector<SourceSpec>& sources,
                       std::function<void(int)> onSelect,
                       std::function<void()> onContinue,
                       QWidget* parent)
                : QWizardPage(parent)
                , m_onSelect(std::move(onSelect))
                , m_onContinue(std::move(onContinue))
            {
                setObjectName(QStringLiteral("qaflImportSourcePage"));
                setTitle({});
                setSubTitle({});

                // The upstream select page registers the 8 import fields itself when it is re-added.

                auto* root = new QVBoxLayout(this);
                root->setContentsMargins(0, 0, 0, 0);
                root->setSpacing(Metrics::s(Metrics::Space3));

                const auto header = createHeader(this,
                                                 1,
                                                 Text::tr("Where are your passwords now?"),
                                                 Text::tr("Choose the app or browser you are moving from."));
                root->addWidget(header.root);

                auto* scroll = new QScrollArea(this);
                scroll->setObjectName(QStringLiteral("qaflImportSourceScroll"));
                scroll->setFrameShape(QFrame::NoFrame);
                scroll->setWidgetResizable(true);
                scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
                scroll->setFocusPolicy(Qt::NoFocus);

                auto* container = new QWidget(scroll);
                container->setObjectName(QStringLiteral("qaflImportTileGrid"));
                container->setAccessibleName(Text::tr("Source app"));
                auto* grid = new QGridLayout(container);
                grid->setContentsMargins(Metrics::margins(2, 2));
                grid->setHorizontalSpacing(10);
                grid->setVerticalSpacing(10);
                grid->setColumnStretch(0, 1);
                grid->setColumnStretch(1, 1);

                m_group = new QButtonGroup(this);
                m_group->setExclusive(true);

                const auto handleActivate = [this](int index) {
                    selectIndex(index, false);
                    if (m_onContinue) {
                        m_onContinue();
                    }
                };
                const auto handleArrow = [this](int index, int key) {
                    moveFocusByKey(index, key);
                };

                m_tiles.reserve(sources.size());
                for (int i = 0; i < static_cast<int>(sources.size()); ++i) {
                    auto* tile = new SourceTile(i, sources[static_cast<size_t>(i)], handleActivate, handleArrow, container);
                    m_group->addButton(tile, i);
                    grid->addWidget(tile, i / 2, i % 2);
                    m_tiles.push_back(tile);
                }
                grid->setRowStretch((static_cast<int>(sources.size()) + 1) / 2, 1);

                connect(m_group, &QButtonGroup::idToggled, this, [this](int id, bool checked) {
                    if (checked) {
                        m_selectedIndex = id;
                        if (m_onSelect) {
                            m_onSelect(id);
                        }
                    }
                });

                scroll->setWidget(container);
                root->addWidget(scroll, 1);
            }

            void initializePage() override
            {
                selectIndex(m_selectedIndex, true);
            }

            void selectIndex(int index, bool focusTile)
            {
                if (index < 0 || index >= static_cast<int>(m_tiles.size())) {
                    return;
                }
                m_selectedIndex = index;
                auto* tile = m_tiles[static_cast<size_t>(index)];
                if (!tile->isChecked()) {
                    tile->setChecked(true);
                } else if (m_onSelect) {
                    m_onSelect(index);
                }
                if (focusTile) {
                    tile->setFocus(Qt::OtherFocusReason);
                }
            }

        private:
            void moveFocusByKey(int from, int key)
            {
                const int count = static_cast<int>(m_tiles.size());
                if (count <= 0) {
                    return;
                }
                const bool rtl = isRightToLeft();
                const int nextColKey = rtl ? Qt::Key_Left : Qt::Key_Right;
                const int prevColKey = rtl ? Qt::Key_Right : Qt::Key_Left;

                int target = from;
                if (key == nextColKey) {
                    target = qMin(count - 1, from + 1);
                } else if (key == prevColKey) {
                    target = qMax(0, from - 1);
                } else if (key == Qt::Key_Down) {
                    if (from + 2 < count) {
                        target = from + 2;
                    } else if ((from % 2) == 1 && from + 1 < count) {
                        target = from + 1;
                    }
                } else if (key == Qt::Key_Up) {
                    if (from - 2 >= 0) {
                        target = from - 2;
                    }
                } else if (key == Qt::Key_Home) {
                    target = 0;
                } else if (key == Qt::Key_End) {
                    target = count - 1;
                }

                if (target != from) {
                    selectIndex(target, true);
                }
            }

            QButtonGroup* m_group = nullptr;
            std::vector<SourceTile*> m_tiles;
            int m_selectedIndex = 0;
            std::function<void(int)> m_onSelect;
            std::function<void()> m_onContinue;
        };

        class Flow final : public QObject
        {
        public:
            explicit Flow(ImportWizard* wizard)
                : QObject(wizard)
                , m_wizard(wizard)
                , m_sources(buildSources())
            {
            }

            void install()
            {
                m_selectPage = qobject_cast<ImportWizardPageSelect*>(m_wizard->page(0));
                m_reviewPage = qobject_cast<ImportWizardPageReview*>(m_wizard->page(1));
                if (!m_selectPage || !m_reviewPage) {
                    return;
                }

                m_wizard->setWindowTitle(Text::tr("Import passwords"));
                m_wizard->setPixmap(QWizard::BackgroundPixmap, QPixmap());
                m_wizard->setWizardStyle(QWizard::ClassicStyle);
                m_wizard->setOption(QWizard::NoBackButtonOnStartPage, true);
                constexpr int DoorWidth = 260;
                m_wizard->setMinimumSize(Metrics::s(640 + DoorWidth), Metrics::s(680));
                auto* door = new Door::Side(Text::tr("Bring your passwords"),
                                            Text::tr("Qafl reads the file on this computer and puts what is in it behind your door."));
                door->setObjectName(QStringLiteral("qaflImportDoor"));
                door->standIn(m_wizard, Metrics::s(DoorWidth));

                // Re-order pages as 0: Source, 1: Select (export + file), 2: Review.
                m_wizard->removePage(0);
                m_wizard->removePage(1);

                m_sourcePage = new SourcePage(
                    m_selectPage,
                    m_sources,
                    [this](int index) { applySourceSelection(index); },
                    [this] {
                        if (m_wizard->currentId() == SourcePageId) {
                            m_wizard->next();
                        }
                    },
                    m_wizard);

                m_wizard->setPage(SourcePageId, m_sourcePage);
                m_wizard->setPage(SelectPageId, m_selectPage);
                m_wizard->setPage(ReviewPageId, m_reviewPage);
                m_wizard->setStartId(SourcePageId);

                polishSelectPage();
                styleButtons();

                connect(m_wizard, &QWizard::currentIdChanged, this, &Flow::handlePageChanged);
                m_sourcePage->selectIndex(0, false);
            }

        private:
            void styleButtons()
            {
                m_wizard->setButtonText(QWizard::NextButton, Text::tr("Continue"));
                m_wizard->setButtonText(QWizard::FinishButton, Text::tr("Import"));
                m_wizard->setButtonText(QWizard::BackButton, Text::tr("Back"));
                m_wizard->setButtonText(QWizard::CancelButton, Text::tr("Cancel"));

                for (const auto id : {QWizard::NextButton, QWizard::FinishButton}) {
                    if (auto* btn = m_wizard->button(id)) {
                        btn->setProperty("qaflPrimaryButton", true);
                        Qafl::repolish(btn);
                    }
                }
                for (const auto id : {QWizard::BackButton, QWizard::CancelButton}) {
                    if (auto* btn = m_wizard->button(id)) {
                        btn->setProperty("qaflSecondaryButton", true);
                        Qafl::repolish(btn);
                    }
                }
            }

            void polishSelectPage()
            {
                m_selectPage->setTitle({});
                m_selectPage->setSubTitle({});

                if (auto* list = m_selectPage->findChild<QListWidget*>(QStringLiteral("importTypeList"))) {
                    list->hide();
                }

                auto* pageLayout = qobject_cast<QVBoxLayout*>(m_selectPage->layout());
                if (pageLayout) {
                    pageLayout->setSpacing(Metrics::s(Metrics::Space3));
                    for (int i = 0; i < pageLayout->count(); ++i) {
                        if (auto* spacer = pageLayout->itemAt(i)->spacerItem();
                            spacer && spacer->sizeHint().height() == 10) {
                            spacer->changeSize(0, 0, QSizePolicy::Fixed, QSizePolicy::Fixed);
                        }
                    }
                    m_selectHeader = createHeader(m_selectPage, 2, {}, {});
                    pageLayout->insertWidget(0, m_selectHeader.root);
                }

                if (auto* inputFields = m_selectPage->findChild<QWidget*>(QStringLiteral("inputFields"))) {
                    inputFields->setMinimumWidth(0);
                    if (auto* form = qobject_cast<QFormLayout*>(inputFields->layout())) {
                        form->setRowWrapPolicy(QFormLayout::WrapAllRows);
                        form->setContentsMargins(0, Metrics::s(Metrics::Space1), 0, 0);
                        form->setVerticalSpacing(8);
                    }
                }

                if (auto* edit = m_selectPage->findChild<QLineEdit*>(QStringLiteral("importFileEdit"))) {
                    edit->setMinimumHeight(Metrics::s(InputHeight));
                    edit->setLayoutDirection(Qt::LeftToRight);
                    edit->setAccessibleName(Text::tr("Import file"));
                }
                if (auto* btn = m_selectPage->findChild<QPushButton*>(QStringLiteral("importFileButton"))) {
                    btn->setMinimumHeight(Metrics::s(InputHeight));
                    btn->setAccessibleName(Text::tr("Browse for import file"));
                }
                if (auto* pw = m_selectPage->findChild<PasswordWidget*>(QStringLiteral("passwordEdit"))) {
                    if (auto* line = pw->findChild<QLineEdit*>(QStringLiteral("passwordEdit"))) {
                        line->setMinimumHeight(Metrics::s(InputHeight));
                        setLtrText(line);
                        Type::apply(line, Type::mono);
                        line->setAccessibleName(Text::tr("Password"));
                    }
                }
                if (auto* edit = m_selectPage->findChild<QLineEdit*>(QStringLiteral("keyFileEdit"))) {
                    edit->setMinimumHeight(Metrics::s(InputHeight));
                    edit->setLayoutDirection(Qt::LeftToRight);
                    edit->setAccessibleName(Text::tr("Key file"));
                }
                if (auto* btn = m_selectPage->findChild<QPushButton*>(QStringLiteral("keyFileButton"))) {
                    btn->setMinimumHeight(Metrics::s(InputHeight));
                    btn->setAccessibleName(Text::tr("Browse for key file"));
                }
                if (auto* edit = m_selectPage->findChild<QLineEdit*>(QStringLiteral("downloadCommand"))) {
                    edit->setMinimumHeight(Metrics::s(InputHeight));
                    edit->setLayoutDirection(Qt::LeftToRight);
                    edit->setAccessibleName(Text::tr("Download command"));
                }
                if (auto* btn = m_selectPage->findChild<QToolButton*>(QStringLiteral("downloadCommandHelpButton"))) {
                    btn->setAccessibleName(Text::tr("Remote database help"));
                }
                if (auto* input = m_selectPage->findChild<QPlainTextEdit*>(QStringLiteral("downloadCommandInput"))) {
                    input->setLayoutDirection(Qt::LeftToRight);
                    input->setTabChangesFocus(true);
                    input->setAccessibleName(Text::tr("Command input"));
                }

                // Destination controls stay live on selectPage for upstream validatePage() / updateDatabaseChoices()
                // and are surfaced cleanly on Step 3 (Review).
                if (auto* label = m_selectPage->findChild<QLabel*>(QStringLiteral("importIntoLabel"))) {
                    label->hide();
                }
                if (auto* box = m_selectPage->findChild<QGroupBox*>(QStringLiteral("importIntoGroupBox"))) {
                    box->hide();
                }

                // Calm warning line under the file picker.
                m_warningNote = new QFrame(m_selectPage);
                m_warningNote->setObjectName(QStringLiteral("qaflImportWarningNote"));
                m_warningNote->setProperty("qaflNote", QStringLiteral("warning"));
                m_warningNote->setAttribute(Qt::WA_StyledBackground, true);
                auto* row = new QHBoxLayout(m_warningNote);
                row->setContentsMargins(Metrics::margins(12, 10));
                row->setSpacing(Metrics::s(10));
                row->addWidget(new WarningIcon(m_warningNote), 0, Qt::AlignTop);
                auto* text = plainLabel(Text::tr("Export files are not encrypted. Delete the file after importing."));
                text->setObjectName(QStringLiteral("qaflImportWarningText"));
                row->addWidget(text, 1);

                if (pageLayout) {
                    const int insertPos = qMax(1, pageLayout->count() - 1);
                    pageLayout->insertWidget(insertPos, m_warningNote);
                }
            }

            void applySourceSelection(int index)
            {
                if (index < 0 || index >= static_cast<int>(m_sources.size()) || !m_selectPage) {
                    return;
                }
                m_currentSource = index;
                const auto& source = m_sources[static_cast<size_t>(index)];

                if (auto* list = m_selectPage->findChild<QListWidget*>(QStringLiteral("importTypeList"))) {
                    int targetRow = -1;
                    for (int row = 0; row < list->count(); ++row) {
                        if (list->item(row)->data(Qt::UserRole).toInt() == static_cast<int>(source.format)) {
                            targetRow = row;
                            break;
                        }
                    }
                    if (targetRow >= 0) {
                        // Upstream itemSelected() resizes window() based on hidden child visibility; preserve our size.
                        const QSize keepSize = m_wizard->size();
                        if (list->currentRow() != targetRow) {
                            list->setCurrentRow(targetRow);
                        }
                        m_wizard->setField(QStringLiteral("ImportType"), static_cast<int>(source.format));
                        if (m_wizard->size() != keepSize) {
                            m_wizard->resize(keepSize);
                        }
                    }
                }

                updateSelectCopy();
            }

            void updateSelectCopy()
            {
                if (!m_selectPage || m_currentSource < 0 || m_currentSource >= static_cast<int>(m_sources.size())) {
                    return;
                }
                const auto& source = m_sources[static_cast<size_t>(m_currentSource)];
                if (m_selectHeader.title) {
                    m_selectHeader.title->setText(Text::tr("Export from %1").arg(source.title));
                }
                if (m_selectHeader.subtitle) {
                    m_selectHeader.subtitle->setText(source.instruction);
                }
                if (m_warningNote) {
                    m_warningNote->setVisible(source.showUnencryptedWarning);
                }
                if (auto* pw = m_selectPage->findChild<PasswordWidget*>(QStringLiteral("passwordEdit"))) {
                    if (auto* line = pw->findChild<QLineEdit*>(QStringLiteral("passwordEdit"))) {
                        line->setPlaceholderText(source.format == ImportWizard::IMPORT_BITWARDEN
                                                     ? Text::tr("Leave blank for unencrypted exports")
                                                     : QString{});
                    }
                }
            }

            void handlePageChanged(int id)
            {
                if (id == SelectPageId) {
                    updateSelectCopy();
                } else if (id == ReviewPageId) {
                    polishReviewPage();
                    // Upstream setupDatabasePreview() temporarily raises scrollArea's minimum size
                    // for CSV before polishReviewPage() clears it; restore the calm wizard size.
                    if (m_wizard->width() > m_calmSize.width() || m_wizard->height() > m_calmSize.height()) {
                        m_wizard->resize(m_calmSize.expandedTo(m_wizard->minimumSize()));
                    }
                }
                const QSize minSize = m_wizard->minimumSize();
                if (m_wizard->width() < minSize.width() || m_wizard->height() < minSize.height()) {
                    m_wizard->resize(m_wizard->size().expandedTo(minSize));
                }
                if (id != ReviewPageId) {
                    m_calmSize = m_wizard->size().expandedTo(minSize);
                }
            }

            static void styleReviewTable(QTableView* table)
            {
                table->setMinimumSize(0, Metrics::s(180));
                table->setFrameShape(QFrame::NoFrame);
                table->setShowGrid(false);
                table->setAlternatingRowColors(false);
                table->setSelectionMode(QAbstractItemView::NoSelection);
                table->setEditTriggers(QAbstractItemView::NoEditTriggers);
                table->setTabKeyNavigation(false);
                table->verticalHeader()->hide();
                table->verticalHeader()->setSectionResizeMode(QHeaderView::Fixed);
                table->verticalHeader()->setDefaultSectionSize(ReviewRowHeight);
                table->verticalHeader()->setMinimumSectionSize(ReviewRowHeight);
                // The CSV preview calls resizeRowsToContents() after each parse; keep the calm 40 px rows.
                auto* rows = table->verticalHeader();
                QObject::connect(rows, &QHeaderView::sectionResized, rows, [rows](int index, int, int size) {
                    if (size != ReviewRowHeight) {
                        rows->resizeSection(index, ReviewRowHeight);
                    }
                });
                for (int row = 0; row < rows->count(); ++row) {
                    rows->resizeSection(row, ReviewRowHeight);
                }
                table->horizontalHeader()->setStretchLastSection(true);
                table->horizontalHeader()->setHighlightSections(false);
                table->horizontalHeader()->setDefaultAlignment(Qt::AlignLeading | Qt::AlignVCenter);
                // One line per row: long values elide instead of wrapping, and columns share the width.
                table->setWordWrap(false);
                table->setTextElideMode(Qt::ElideRight);
                table->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
                table->setAccessibleName(Text::tr("Items to import"));
            }

            QWidget* buildDestinationSection(QWidget* parent)
            {
                auto* srcNew = m_selectPage->findChild<QRadioButton*>(QStringLiteral("newDatabaseRadio"));
                auto* srcExisting = m_selectPage->findChild<QRadioButton*>(QStringLiteral("existingDatabaseRadio"));
                auto* srcCombo = m_selectPage->findChild<QComboBox*>(QStringLiteral("existingDatabaseChoice"));
                auto* srcTemp = m_selectPage->findChild<QRadioButton*>(QStringLiteral("temporaryDatabaseRadio"));
                if (!srcNew || !srcExisting || !srcCombo || !srcTemp) {
                    return nullptr;
                }

                auto* section = new QWidget(parent);
                section->setObjectName(QStringLiteral("qaflDestinationSection"));
                auto* layout = new QVBoxLayout(section);
                layout->setContentsMargins(0, Metrics::s(Metrics::Space2), 0, 0);
                layout->setSpacing(Metrics::s(6));

                auto* heading = plainLabel(Text::tr("Import into"));
                heading->setObjectName(QStringLiteral("qaflDestinationTitle"));
                Type::apply(heading, Type::bodyStrong);
                layout->addWidget(heading);

                auto* newRadio = new QRadioButton(Text::tr("New vault"), section);
                newRadio->setObjectName(QStringLiteral("qaflDestNewRadio"));
                newRadio->setAccessibleName(Text::tr("New vault"));

                auto* existingRow = new QHBoxLayout;
                existingRow->setContentsMargins(0, 0, 0, 0);
                existingRow->setSpacing(Metrics::s(Metrics::Space2));
                auto* existingRadio = new QRadioButton(Text::tr("Current vault:"), section);
                existingRadio->setObjectName(QStringLiteral("qaflDestExistingRadio"));
                existingRadio->setAccessibleName(Text::tr("Current vault"));
                existingRadio->setEnabled(srcExisting->isEnabled());
                if (!srcExisting->isEnabled()) {
                    existingRadio->setToolTip(Text::tr("No unlocked vaults available"));
                }

                auto* existingCombo = new QComboBox(section);
                existingCombo->setObjectName(QStringLiteral("qaflDestExistingCombo"));
                existingCombo->setAccessibleName(Text::tr("Destination vault and folder"));
                existingCombo->setMinimumHeight(Metrics::s(InputHeight));
                for (int i = 0; i < srcCombo->count(); ++i) {
                    if (srcCombo->itemText(i).isEmpty() && !srcCombo->itemData(i).isValid()) {
                        existingCombo->insertSeparator(existingCombo->count());
                    } else {
                        existingCombo->addItem(srcCombo->itemText(i), srcCombo->itemData(i));
                    }
                }
                if (srcCombo->currentIndex() >= 0 && srcCombo->currentIndex() < existingCombo->count()) {
                    existingCombo->setCurrentIndex(srcCombo->currentIndex());
                }
                existingRow->addWidget(existingRadio);
                existingRow->addWidget(existingCombo, 1);

                auto* tempRadio = new QRadioButton(Text::tr("Temporary vault"), section);
                tempRadio->setObjectName(QStringLiteral("qaflDestTempRadio"));
                tempRadio->setAccessibleName(Text::tr("Temporary vault"));
                tempRadio->setVisible(!srcTemp->isHidden());

                layout->addWidget(newRadio);
                layout->addLayout(existingRow);
                layout->addWidget(tempRadio);

                if (srcExisting->isChecked() && srcExisting->isEnabled()) {
                    existingRadio->setChecked(true);
                } else if (srcTemp->isChecked() && !srcTemp->isHidden()) {
                    tempRadio->setChecked(true);
                } else {
                    newRadio->setChecked(true);
                }
                existingCombo->setEnabled(existingRadio->isChecked() && existingRadio->isEnabled());

                const auto syncToUpstream = [wizard = QPointer<ImportWizard>(m_wizard),
                                             srcNew = QPointer<QRadioButton>(srcNew),
                                             srcExisting = QPointer<QRadioButton>(srcExisting),
                                             srcCombo = QPointer<QComboBox>(srcCombo),
                                             srcTemp = QPointer<QRadioButton>(srcTemp),
                                             newRadio,
                                             existingRadio,
                                             existingCombo,
                                             tempRadio] {
                    if (!wizard || !srcNew || !srcExisting || !srcCombo || !srcTemp) {
                        return;
                    }
                    existingCombo->setEnabled(existingRadio->isChecked() && existingRadio->isEnabled());
                    if (existingRadio->isChecked() && existingCombo->currentIndex() >= 0) {
                        srcExisting->setChecked(true);
                        srcCombo->setCurrentIndex(existingCombo->currentIndex());
                        wizard->setField(QStringLiteral("ImportIntoType"), ImportWizard::EXISTING_DATABASE);
                        wizard->setField(QStringLiteral("ImportInto"), existingCombo->currentData());
                    } else if (tempRadio->isChecked()) {
                        srcTemp->setChecked(true);
                        wizard->setField(QStringLiteral("ImportIntoType"), ImportWizard::TEMPORARY_DATABASE);
                        wizard->setField(QStringLiteral("ImportInto"), QVariant{});
                    } else {
                        srcNew->setChecked(true);
                        wizard->setField(QStringLiteral("ImportIntoType"), ImportWizard::NEW_DATABASE);
                        wizard->setField(QStringLiteral("ImportInto"), QVariant{});
                    }
                };

                connect(newRadio, &QRadioButton::toggled, section, [syncToUpstream](bool checked) {
                    if (checked) {
                        syncToUpstream();
                    }
                });
                connect(existingRadio, &QRadioButton::toggled, section, [syncToUpstream](bool checked) {
                    if (checked) {
                        syncToUpstream();
                    }
                });
                connect(tempRadio, &QRadioButton::toggled, section, [syncToUpstream](bool checked) {
                    if (checked) {
                        syncToUpstream();
                    }
                });
                connect(existingCombo, &QComboBox::currentIndexChanged, section, [syncToUpstream](int) {
                    syncToUpstream();
                });

                return section;
            }

            void polishReviewPage()
            {
                if (!m_reviewPage) {
                    return;
                }
                m_reviewPage->setTitle({});
                m_reviewPage->setSubTitle({});

                auto* pageLayout = qobject_cast<QVBoxLayout*>(m_reviewPage->layout());
                if (!pageLayout) {
                    return;
                }
                pageLayout->setContentsMargins(0, 0, 0, 0);
                pageLayout->setSpacing(Metrics::s(10));

                const auto header = createHeader(m_reviewPage,
                                                 3,
                                                 Text::tr("Review"),
                                                 Text::tr("Check what will be imported before adding it to your vault."));
                pageLayout->insertWidget(0, header.root);

                auto* countRow = new QHBoxLayout;
                countRow->setContentsMargins(0, 0, 0, 0);
                countRow->setSpacing(Metrics::s(Metrics::Space2));
                auto* countLabel = plainLabel({}, false);
                countLabel->setObjectName(QStringLiteral("qaflImportCountLabel"));
                Type::apply(countLabel, Type::bodyStrong);
                countRow->addWidget(countLabel);
                countRow->addStretch();

                const QString filePath = m_wizard->field(QStringLiteral("ImportFile")).toString();
                if (!filePath.isEmpty()) {
                    auto* fileCaption = plainLabel(isolateLtr(QFileInfo(filePath).fileName()), true);
                    fileCaption->setObjectName(QStringLiteral("qaflImportFileCaption"));
                    fileCaption->setToolTip(filePath);
                    Type::apply(fileCaption, Type::caption);
                    countRow->addWidget(fileCaption);
                }
                pageLayout->insertLayout(1, countRow);

                if (auto* filenameLabel = m_reviewPage->findChild<QLabel*>(QStringLiteral("filenameLabel"))) {
                    filenameLabel->hide();
                }
                if (auto* previewLabel = m_reviewPage->findChild<QLabel*>(QStringLiteral("previewLabel"))) {
                    previewLabel->hide();
                }
                if (auto* scroll = m_reviewPage->findChild<QScrollArea*>(QStringLiteral("scrollArea"))) {
                    scroll->setMinimumSize(0, 0);
                    scroll->setFrameShape(QFrame::NoFrame);
                    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
                }

                if (auto* csv = m_reviewPage->findChild<CsvImportWidget*>()) {
                    polishCsvReview(csv, countLabel);
                } else if (auto* table = m_reviewPage->findChild<QTableWidget*>()) {
                    // Upstream non-CSV preview columns: Group(0), Title(1), Username(2), Password(3), Url(4).
                    // Remove the password column completely so no password exists in the view or accessible tree.
                    if (table->columnCount() >= 4) {
                        table->removeColumn(3);
                    }
                    styleReviewTable(table);
                    countLabel->setText(Text::tr("%n item(s) will be imported", nullptr, table->rowCount()));
                } else {
                    countLabel->setText(Text::tr("%n item(s) will be imported", nullptr, 0));
                }

                if (auto* destination = buildDestinationSection(m_reviewPage)) {
                    pageLayout->addWidget(destination);
                }

                if (!filePath.isEmpty() && QFileInfo::exists(filePath)) {
                    const QString ext = QFileInfo(filePath).suffix().toLower();
                    if (ext == QLatin1String("csv") || ext == QLatin1String("json") || ext == QLatin1String("xml")
                        || ext == QLatin1String("txt") || ext == QLatin1String("1pif")
                        || ext == QLatin1String("1pux")) {
                        auto* trashCheck = new QCheckBox(
                            Text::tr("Move plaintext export file to Recycle Bin after import"), m_reviewPage);
                        trashCheck->setObjectName(QStringLiteral("qaflImportTrashCheck"));
                        trashCheck->setChecked(false);
                        Type::apply(trashCheck, Type::body);
                        pageLayout->addWidget(trashCheck, 0, Qt::AlignLeading);
                    }
                }
            }

            static void polishCsvReview(CsvImportWidget* csv, QLabel* countLabel)
            {
                auto* table = csv->findChild<QTableView*>(QStringLiteral("tableViewFields"));
                auto* columnBox = csv->findChild<QGroupBox*>(QStringLiteral("ColumnAssociation"));
                auto* encodingBox = csv->findChild<QGroupBox*>(QStringLiteral("Encoding"));
                auto* previewBox = csv->findChild<QGroupBox*>(QStringLiteral("previewLayout"));
                auto* sizeLabel = csv->findChild<QLabel*>(QStringLiteral("labelSizeRowsCols"));
                auto* skipSpin = csv->findChild<QSpinBox*>(QStringLiteral("spinBoxSkip"));

                if (sizeLabel) {
                    sizeLabel->hide();
                }
                if (previewBox) {
                    previewBox->setTitle({});
                    previewBox->setProperty("qaflFlatGroup", true);
                    Qafl::repolish(previewBox);
                }

                // Ensure every CSV column combo has an accessible name matching its field label.
                if (columnBox) {
                    const std::pair<const char*, const char*> pairs[] = {
                        {"groupCombo", "groupLabel"},
                        {"titleCombo", "titleLabel"},
                        {"usernameCombo", "usernameLabel"},
                        {"passwordCombo", "passwordLabel"},
                        {"urlCombo", "urlLabel"},
                        {"tagsCombo", "tagsLabel"},
                        {"notesCombo", "notesLabel"},
                        {"totpCombo", "totpLabel"},
                        {"iconCombo", "iconLabel"},
                        {"lastModifiedCombo", "lastModifiedLabel"},
                        {"createdCombo", "createdLabel"},
                    };
                    for (const auto& pair : pairs) {
                        auto* combo = columnBox->findChild<QComboBox*>(QLatin1String(pair.first));
                        auto* label = columnBox->findChild<QLabel*>(QLatin1String(pair.second));
                        if (combo && label && combo->accessibleName().isEmpty()) {
                            combo->setAccessibleName(label->text());
                        }
                    }
                }

                if (table && table->model()) {
                    auto* sourceModel = table->model();
                    auto* proxy = new SafeCsvPreviewProxy(skipSpin, table);
                    proxy->setSourceModel(sourceModel);
                    table->setModel(proxy);
                    styleReviewTable(table);
                    for (int c = 0; c < table->horizontalHeader()->count(); ++c) {
                        table->horizontalHeader()->setSectionResizeMode(c, QHeaderView::Stretch);
                    }

                    const auto updateCount = [countLabel = QPointer<QLabel>(countLabel),
                                              sourceModel = QPointer<QAbstractItemModel>(sourceModel),
                                              skipSpin = QPointer<QSpinBox>(skipSpin)] {
                        if (!countLabel || !sourceModel) {
                            return;
                        }
                        const int skipped = skipSpin ? skipSpin->value() : 0;
                        const int count = qMax(0, sourceModel->rowCount() - skipped);
                        countLabel->setText(Text::tr("%n item(s) will be imported", nullptr, count));
                    };
                    QObject::connect(sourceModel, &QAbstractItemModel::modelReset, countLabel, updateCount);
                    QObject::connect(sourceModel, &QAbstractItemModel::layoutChanged, countLabel, updateCount);
                    if (skipSpin) {
                        QObject::connect(skipSpin,
                                         &QSpinBox::valueChanged,
                                         countLabel,
                                         [updateCount, proxy = QPointer<SafeCsvPreviewProxy>(proxy)](int) {
                                             if (proxy) {
                                                 proxy->invalidate();
                                             }
                                             updateCount();
                                         });
                    }
                    updateCount();
                } else {
                    countLabel->setText(Text::tr("%n item(s) will be imported", nullptr, 0));
                }

                // Keep CSV column & encoding options reachable in place behind a calm toggle, collapsed by default.
                if (columnBox && encodingBox) {
                    columnBox->hide();
                    encodingBox->hide();
                    auto* toggle = new QPushButton(Text::tr("CSV options…"), csv);
                    toggle->setObjectName(QStringLiteral("qaflCsvOptionsToggle"));
                    toggle->setAccessibleName(Text::tr("CSV options"));
                    toggle->setCheckable(true);
                    toggle->setAutoDefault(false);
                    toggle->setProperty("qaflLinkButton", true);
                    toggle->setCursor(Qt::PointingHandCursor);
                    Qafl::repolish(toggle);

                    QObject::connect(toggle, &QPushButton::toggled, csv, [columnBox, encodingBox](bool shown) {
                        columnBox->setVisible(shown);
                        encodingBox->setVisible(shown);
                    });

                    if (auto* csvLayout = qobject_cast<QVBoxLayout*>(csv->layout())) {
                        csvLayout->setSpacing(Metrics::s(Metrics::Space2));
                        csvLayout->insertWidget(0, toggle, 0, Qt::AlignLeading);
                    }
                }
            }

            ImportWizard* const m_wizard;
            std::vector<SourceSpec> m_sources;
            QPointer<SourcePage> m_sourcePage;
            QPointer<ImportWizardPageSelect> m_selectPage;
            QPointer<ImportWizardPageReview> m_reviewPage;
            StepHeader m_selectHeader;
            QPointer<QFrame> m_warningNote;
            QSize m_calmSize{640, 680};
            int m_currentSource = 0;
        };
    } // namespace

    void install(ImportWizard* wizard)
    {
        if (!wizard) {
            return;
        }
        (new Flow(wizard))->install();
    }

    void discardExport(ImportWizard* wizard)
    {
        const auto* trashCheck = wizard ? wizard->findChild<QCheckBox*>(QStringLiteral("qaflImportTrashCheck")) : nullptr;
        if (!trashCheck || !trashCheck->isChecked()) {
            return;
        }
        const QString filePath = wizard->field(QStringLiteral("ImportFile")).toString();
        if (QFileInfo::exists(filePath)) {
            QFile::moveToTrash(filePath);
        }
    }
} // namespace Qafl::Import
