/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gui/styles/qafl/QaflEmptyPlace.h"

#include "gui/styles/qafl/QaflMark.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflType.h"

#include <QBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>

namespace Qafl
{
    namespace
    {
        QLabel* words(QWidget* parent, const char* name, Type::Style style)
        {
            auto* label = new QLabel(parent);
            label->setObjectName(QLatin1String(name));
            label->setTextFormat(Qt::PlainText);
            label->setWordWrap(true);
            label->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
            Type::apply(label, style);
            return label;
        }
    } // namespace

    class EmptyPlace::Logo final : public QWidget
    {
    public:
        explicit Logo(QWidget* parent)
            : QWidget(parent)
        {
            setFixedSize(Metrics::size(56, 56));
            setAttribute(Qt::WA_TransparentForMouseEvents);
        }

        void setLocked(bool locked)
        {
            m_locked = locked;
            update();
        }

    protected:
        void paintEvent(QPaintEvent*) override
        {
            QPainter painter(this);
            Mark::paint(painter, QRectF(rect()), m_locked ? Mark::Locked : Mark::Open, m_locked && isDark());
        }

    private:
        bool m_locked = false;
    };

    EmptyPlace::EmptyPlace(QWidget* parent)
        : QWidget(parent)
        , m_logo(new Logo(this))
        , m_title(words(this, "qaflEmptyPlaceTitle", Type::title))
        , m_sentence(words(this, "qaflEmptyPlaceSentence", Type::body))
        , m_buttons(new QHBoxLayout)
    {
        m_sentence->setProperty("qaflSecondary", true);
        m_title->setMaximumWidth(Metrics::s(460));
        m_sentence->setMaximumWidth(Metrics::s(400));
        m_buttons->setContentsMargins(0, Metrics::s(Metrics::Space2), 0, 0);
        m_buttons->setSpacing(Metrics::s(Metrics::Space2));
        m_buttons->addStretch(1);
        m_buttons->addStretch(1);

        const auto centered = [](QWidget* child) {
            // The words take the width they are allowed, and stand in the middle of whatever is left.
            auto* line = new QHBoxLayout;
            line->setContentsMargins(0, 0, 0, 0);
            line->addStretch(1);
            line->addWidget(child, 100);
            line->addStretch(1);
            return line;
        };
        auto* column = new QVBoxLayout(this);
        column->setContentsMargins(Metrics::margins(Metrics::Space6, Metrics::Space6));
        column->setSpacing(Metrics::s(10));
        column->addStretch(2);
        column->addWidget(m_logo, 0, Qt::AlignHCenter);
        column->addSpacing(Metrics::s(6));
        column->addLayout(centered(m_title));
        column->addLayout(centered(m_sentence));
        column->addLayout(m_buttons);
        column->addStretch(3);
    }

    void EmptyPlace::set(const QString& title, const QString& sentence)
    {
        m_title->setText(title);
        m_sentence->setText(sentence);
        m_sentence->setVisible(!sentence.isEmpty());
        setAccessibleName(title);
    }

    QString EmptyPlace::title() const
    {
        return m_title->text();
    }

    QPushButton* EmptyPlace::add(const QString& text, const char* look)
    {
        auto* button = new QPushButton(text, this);
        button->setProperty(look, true);
        button->setAutoDefault(false);
        button->setMinimumHeight(Metrics::s(38));
        Type::apply(button, Type::controlLabel);
        m_buttons->insertWidget(m_buttons->count() - 1, button);
        return button;
    }

    void EmptyPlace::setLocked(bool locked)
    {
        m_logo->setLocked(locked);
    }

    QPushButton* EmptyPlace::addMainButton(const QString& text)
    {
        return add(text, "qaflPrimaryButton");
    }

    QPushButton* EmptyPlace::addButton(const QString& text)
    {
        return add(text, "qaflSecondaryButton");
    }
} // namespace Qafl
