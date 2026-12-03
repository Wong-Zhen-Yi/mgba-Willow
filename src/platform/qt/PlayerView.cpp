/* Copyright (c) 2026 mGBA contributors
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, you can obtain one at http://mozilla.org/MPL/2.0/. */
#include "PlayerView.h"

#include <QGridLayout>
#include <QLabel>
#include <QPushButton>
#include <QStyle>

#include <mgba/internal/gba/input.h>

#include "moc_PlayerView.cpp"

using namespace QGBA;

PlayerView::PlayerView(QWidget* parent)
    : QWidget(parent)
    , m_layout(new QVBoxLayout(this))
    , m_header(new QWidget(this))
    , m_screen(new QWidget(this))
    , m_statusRow(new QWidget(this))
    , m_gamepad(new QWidget(this))
    , m_title(new QLabel(m_header))
    , m_status(new QLabel(m_statusRow))
    , m_autoPlay(new QPushButton(tr("Auto Play"), m_statusRow)) {
	setObjectName("willowPlayer");
	m_screen->setObjectName("playerScreen");
	setStyleSheet(QStringLiteral(
	    "QWidget#willowPlayer { background: #161b18; }"
	    "QWidget#playerScreen { background: #38413a; border-radius: 16px; }"
	    "QLabel { color: #aeb8a8; }"
	    "QPushButton { color: #ecf0de; background: #303a32; border: 1px solid #4d5b4f;"
	    " border-radius: 10px; padding: 0 10px; font-weight: bold; min-height: 42px; }"
	    "QPushButton:focus { border: 2px solid #d8efac; }"
	    "QPushButton:disabled { color: #aeb8a8; }"
	    "QPushButton[faceKey=\"true\"] { color: #172313; background: #a3bb7e; border-radius: 28px; }"
	    "QPushButton[directionKey=\"true\"] { border: 0; border-radius: 0; padding: 0; font-size: 16px; }"
	    "QPushButton:pressed, QPushButton[held=\"true\"] { color: #1b2817; background: #d8efac; }"
	    "QPushButton:checked { color: #d8efac; border-color: #d8efac; }"));

	auto* wordmark = new QLabel(tr("Willow <span style=\"color:#d8efac\">Mobile</span>"), m_header);
	wordmark->setStyleSheet("font-size: 22px; font-weight: bold; color: #ecf0de;");
	m_title->setTextFormat(Qt::PlainText);
	m_title->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	auto* heading = new QVBoxLayout;
	heading->setSpacing(2);
	heading->addWidget(wordmark);
	heading->addWidget(m_title);
	auto* header = new QHBoxLayout(m_header);
	header->setContentsMargins(0, 0, 0, 0);
	header->addLayout(heading, 1);
	auto* settings = new QPushButton(tr("Settings"), m_header);
	auto* games = new QPushButton(tr("Games"), m_header);
	games->setToolTip(tr("Close the current game and return to the library"));
	settings->setFocusPolicy(Qt::TabFocus);
	games->setFocusPolicy(Qt::TabFocus);
	header->addWidget(settings);
	header->addWidget(games);
	connect(settings, &QPushButton::clicked, this, &PlayerView::settingsRequested);
	connect(games, &QPushButton::clicked, this, &PlayerView::gamesRequested);

	m_screenLayout = new QVBoxLayout(m_screen);
	m_screenLayout->setContentsMargins(2, 2, 2, 2);
	auto* statusRow = new QHBoxLayout(m_statusRow);
	statusRow->setContentsMargins(0, 0, 0, 0);
	m_status->setTextFormat(Qt::PlainText);
	m_status->setWordWrap(true);
	m_status->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
	statusRow->addWidget(m_status, 1);
	statusRow->addWidget(m_autoPlay);
	m_autoPlay->setCheckable(true);
	m_autoPlay->setFocusPolicy(Qt::TabFocus);
	connect(m_autoPlay, &QPushButton::clicked, this, &PlayerView::autoPlayRequested);

	auto* gamepad = new QVBoxLayout(m_gamepad);
	gamepad->setContentsMargins(0, 0, 0, 0);
	gamepad->setSpacing(12);
	auto* top = new QHBoxLayout;
	top->addWidget(addKey(GBA_KEY_L, tr("L")), 1);
	top->addWidget(addKey(GBA_KEY_SELECT, tr("Select")), 1);
	top->addWidget(addKey(GBA_KEY_START, tr("Start")), 1);
	top->addWidget(addKey(GBA_KEY_R, tr("R")), 1);
	gamepad->addLayout(top);

	auto* dpad = new QGridLayout;
	dpad->setSpacing(0);
	const auto direction = [this, dpad](int key, const QString& arrow, const QString& name, int row, int column) {
		auto* button = addKey(key, arrow, name);
		button->setProperty("directionKey", true);
		button->setFixedSize(46, 46);
		dpad->addWidget(button, row, column);
	};
	direction(GBA_KEY_UP, QStringLiteral("\u25b2"), tr("Up"), 0, 1);
	direction(GBA_KEY_LEFT, QStringLiteral("\u25c0"), tr("Left"), 1, 0);
	direction(GBA_KEY_RIGHT, QStringLiteral("\u25b6"), tr("Right"), 1, 2);
	direction(GBA_KEY_DOWN, QStringLiteral("\u25bc"), tr("Down"), 2, 1);
	auto* center = new QWidget(m_gamepad);
	center->setStyleSheet("background: #303a32;");
	dpad->addWidget(center, 1, 1);

	auto* b = addKey(GBA_KEY_B, tr("B"));
	auto* a = addKey(GBA_KEY_A, tr("A"));
	for (auto* button : { b, a }) {
		button->setProperty("faceKey", true);
		button->setFixedSize(56, 56);
	}
	auto* primary = new QHBoxLayout;
	primary->addLayout(dpad);
	primary->addStretch(1);
	auto* actions = new QGridLayout;
	actions->setHorizontalSpacing(10);
	actions->setVerticalSpacing(0);
	actions->setRowMinimumHeight(0, 30);
	actions->setRowMinimumHeight(1, 26);
	actions->setRowMinimumHeight(2, 30);
	actions->addWidget(b, 1, 0, 2, 1, Qt::AlignBottom);
	actions->addWidget(a, 0, 1, 2, 1, Qt::AlignTop);
	primary->addLayout(actions);
	primary->setAlignment(actions, Qt::AlignVCenter);
	gamepad->addLayout(primary);

	m_layout->setContentsMargins(16, 14, 16, 16);
	m_layout->setSpacing(8);
	// Keep the phone's control width when the desktop window is maximized.
	const auto addCenteredRow = [this](QWidget* widget) {
		widget->setMaximumWidth(480);
		auto* row = new QHBoxLayout;
		row->addStretch();
		row->addWidget(widget, 1);
		row->addStretch();
		m_layout->addLayout(row);
	};
	addCenteredRow(m_header);
	m_layout->addWidget(m_screen, 1);
	addCenteredRow(m_statusRow);
	addCenteredRow(m_gamepad);
}

QPushButton* PlayerView::addKey(int key, const QString& label, const QString& accessibleName) {
	auto* button = new QPushButton(label, m_gamepad);
	button->setAccessibleName(accessibleName.isEmpty() ? label : accessibleName);
	button->setFocusPolicy(Qt::NoFocus);
	m_buttons[key] = button;
	const unsigned bit = 1U << key;
	connect(button, &QPushButton::pressed, this, [this, bit]() {
		m_keys |= bit;
		emit keysChanged(m_keys);
	});
	connect(button, &QPushButton::released, this, [this, bit]() {
		m_keys &= ~bit;
		emit keysChanged(m_keys);
	});
	return button;
}

void PlayerView::setDisplay(QWidget* display) {
	m_screenLayout->addWidget(display);
}

void PlayerView::setFullscreen(bool fullscreen) {
	if (m_fullscreen == fullscreen) {
		return;
	}
	m_fullscreen = fullscreen;
	releaseKeys();
	for (auto* widget : { m_header, m_statusRow, m_gamepad }) {
		widget->setVisible(!fullscreen);
	}
	m_layout->setContentsMargins(fullscreen ? QMargins() : QMargins(16, 14, 16, 16));
	m_layout->setSpacing(fullscreen ? 0 : 8);
	m_screenLayout->setContentsMargins(fullscreen ? QMargins() : QMargins(2, 2, 2, 2));
}

QSize PlayerView::chromeSize() const {
	if (m_fullscreen) {
		return QSize(0, 0);
	}
	const auto margins = m_layout->contentsMargins() + m_screenLayout->contentsMargins();
	return QSize(margins.left() + margins.right(),
	             margins.top() + margins.bottom() + 3 * m_layout->spacing() + m_header->sizeHint().height() +
	                 m_statusRow->sizeHint().height() + m_gamepad->sizeHint().height());
}

void PlayerView::setGameTitle(const QString& title) {
	m_title->setText(title);
	m_title->setToolTip(title);
}

void PlayerView::setStatus(const QString& status) {
	m_statusMessage = status;
	updateStatus();
}

void PlayerView::updateStatus() {
	QString status = m_statusMessage;
	if (m_paused) {
		status = status.isEmpty() ? tr("Paused") : tr("Paused. %1").arg(status);
	}
	m_status->setText(status);
	m_status->setToolTip(status);
}

void PlayerView::setPaused(bool paused) {
	m_paused = paused;
	if (paused) {
		releaseKeys();
	}
	m_gamepad->setEnabled(!paused);
	updateStatus();
}

void PlayerView::setAutoPlayRunning(bool running) {
	m_autoPlay->setChecked(running);
	m_autoPlay->setText(running ? tr("Stop Auto Play") : tr("Auto Play"));
}

void PlayerView::setEffectiveKeys(unsigned keys) {
	const unsigned changed = m_effectiveKeys ^ keys;
	m_effectiveKeys = keys;
	for (unsigned key = 0; key < m_buttons.size(); ++key) {
		const unsigned bit = 1U << key;
		if (changed & bit) {
			auto* button = m_buttons[key];
			button->setProperty("held", bool(keys & bit));
			button->style()->unpolish(button);
			button->style()->polish(button);
			button->update();
		}
	}
}

void PlayerView::releaseKeys() {
	if (!m_keys) {
		return;
	}
	m_keys = 0;
	for (auto* button : m_buttons) {
		button->setDown(false);
	}
	emit keysChanged(0);
}

void PlayerView::hideEvent(QHideEvent* event) {
	releaseKeys();
	QWidget::hideEvent(event);
}
