/* Copyright (c) 2026 mGBA contributors
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, you can obtain one at http://mozilla.org/MPL/2.0/. */
#pragma once

#include <QPair>
#include <QWidget>

#include <array>

class QBoxLayout;
class QComboBox;
class QLabel;
class QPushButton;
class QVBoxLayout;

namespace QGBA {

class PlayerView : public QWidget {
	Q_OBJECT

public:
	explicit PlayerView(QWidget* parent = nullptr);

	QWidget* screen() const { return m_screen; }
	void setDisplay(QWidget* display);
	void setLayoutMode(const QString& layout);
	void setDeckGames(const QList<QPair<QString, QString>>& games);
	void setFullscreen(bool fullscreen);
	QSize chromeSize() const;
	void setGameTitle(const QString& title);
	void setStatus(const QString& status);
	void setPaused(bool paused);
	void setAutoPlayRunning(bool running);
	void setEffectiveKeys(unsigned keys);
	void releaseKeys();

signals:
	void gamesRequested();
	void layoutModeChanged(const QString& layout);
	void deckGameRequested(const QString& id);
	void settingsRequested();
	void autoPlayRequested();
	void pauseRequested(bool paused);
	void keysChanged(unsigned keys);

protected:
	void hideEvent(QHideEvent* event) override;

private:
	QPushButton* addKey(int key, const QString& label, const QString& accessibleName = {});
	void updateStatus();

	QVBoxLayout* m_layout;
	QVBoxLayout* m_screenLayout;
	QBoxLayout* m_bodyLayout;
	QVBoxLayout* m_controlsLayout;
	QComboBox* m_layoutPicker;
	QComboBox* m_deckGames;
	QWidget* m_header;
	QWidget* m_screen;
	QWidget* m_statusRow;
	QWidget* m_gamepad;
	QLabel* m_title;
	QLabel* m_status;
	QPushButton* m_pause;
	QPushButton* m_autoPlay;
	std::array<QPushButton*, 10> m_buttons {};
	QString m_statusMessage;
	unsigned m_keys = 0;
	unsigned m_effectiveKeys = 0;
	bool m_fullscreen = false;
	bool m_deck = false;
	bool m_paused = false;
};

}
