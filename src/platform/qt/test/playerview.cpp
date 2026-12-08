/* Copyright (c) 2026 mGBA contributors
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */
#include "../PlayerView.h"

#include <QApplication>
#include <QComboBox>
#include <QMouseEvent>
#include <QPushButton>

#include <mgba/internal/gba/input.h>

#include <cstdlib>
#include <iostream>

#define CHECK(condition)                                                           \
	do {                                                                           \
		if (!(condition)) {                                                        \
			std::cerr << "Failed line " << __LINE__ << ": " << #condition << '\n'; \
			std::abort();                                                          \
		}                                                                          \
	} while (0)

int main(int argc, char** argv) {
	QApplication app(argc, argv);
	QGBA::PlayerView player;
	auto* display = new QWidget(player.screen());
	player.setDisplay(display);
	player.resize(QSize(480, 640));
	player.show();
	app.processEvents();

	QPushButton* a = nullptr;
	QPushButton* autoPlay = nullptr;
	QPushButton* pause = nullptr;
	for (auto* button : player.findChildren<QPushButton*>()) {
		if (button->accessibleName() == "A") {
			a = button;
		}
		if (button->text() == QStringLiteral("▶ Auto Play")) {
			autoPlay = button;
		}
		if (button->text() == "Pause") {
			pause = button;
		}
	}
	CHECK(a && a->isVisible());
	CHECK(autoPlay && autoPlay->isVisible());
	CHECK(pause && pause->isVisible());
	bool pauseRequested = false;
	QObject::connect(&player, &QGBA::PlayerView::pauseRequested,
	                 [&pauseRequested](bool value) { pauseRequested = value; });
	pause->click();
	CHECK(pauseRequested);
	CHECK(display->mapTo(&player, QPoint()).y() < a->mapTo(&player, QPoint()).y());
	CHECK(player.size() - display->size() == player.chromeSize());

	unsigned keys = 0;
	QObject::connect(&player, &QGBA::PlayerView::keysChanged, [&keys](unsigned value) { keys = value; });
	const auto pressA = [&]() {
		const QPoint center = a->rect().center();
		QMouseEvent press(QEvent::MouseButtonPress, center, a->mapToGlobal(center), Qt::LeftButton, Qt::LeftButton,
		                  Qt::NoModifier);
		QCoreApplication::sendEvent(a, &press);
		CHECK(keys == (1U << GBA_KEY_A));
	};
	pressA();
	player.setFullscreen(true);
	app.processEvents();
	CHECK(keys == 0);
	CHECK(!a->isVisible() && !autoPlay->isVisible());
	CHECK(display->parentWidget() == player.screen());
	CHECK(display->mapTo(&player, QPoint()) == QPoint());
	CHECK(display->size() == player.size());

	player.setFullscreen(false);
	app.processEvents();
	CHECK(a->isVisible() && autoPlay->isVisible());
	CHECK(player.size() - display->size() == player.chromeSize());
	player.setAutoPlayRunning(true);
	CHECK(autoPlay->text() == QStringLiteral("■ Stop Auto Play") && autoPlay->isChecked());
	pressA();
	player.setPaused(true);
	CHECK(keys == 0 && !a->isEnabled() && pause->text() == "Resume");
	player.setPaused(false);
	CHECK(a->isEnabled());

	player.resize(QSize(1000, 640));
	app.processEvents();
	const auto* gamepad = a->parentWidget();
	CHECK(gamepad->width() == 480);
	CHECK(gamepad->x() == (player.width() - gamepad->width()) / 2);
	player.setLayoutMode("deck");
	player.setDeckGames({ { "fixture", "Another game" } });
	app.processEvents();
	auto* deckGames = player.findChild<QComboBox*>(QString(), Qt::FindDirectChildrenOnly);
	CHECK(deckGames && deckGames->isVisible() && deckGames->itemText(1) == "Another game");
	QString requestedGame;
	QObject::connect(&player, &QGBA::PlayerView::deckGameRequested,
	                 [&requestedGame](const QString& id) { requestedGame = id; });
	deckGames->activated(1);
	CHECK(requestedGame == "fixture");
	CHECK(gamepad->x() > display->mapTo(&player, QPoint()).x() + display->width());
	CHECK(player.size() - display->size() == player.chromeSize());
	player.setFullscreen(true);
	app.processEvents();
	CHECK(display->size() == player.size());
	player.setFullscreen(false);
	player.setLayoutMode("shelf");
	app.processEvents();
	CHECK(!deckGames->isVisible());
	CHECK(gamepad->y() > display->mapTo(&player, QPoint()).y() + display->height());
	return 0;
}
