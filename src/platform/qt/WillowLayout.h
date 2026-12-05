/* Copyright (c) 2026 mGBA contributors
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */
#ifndef QGBA_WILLOW_LAYOUT_H
#define QGBA_WILLOW_LAYOUT_H

#include <QComboBox>
#include <QCoreApplication>

namespace QGBA {
namespace WillowLayout {

constexpr char Setting[] = "willowLayout";
constexpr char Library[] = "library";
constexpr char Deck[] = "deck";
constexpr char Shelf[] = "shelf";

inline QComboBox* makePicker(QWidget* parent) {
	auto* picker = new QComboBox(parent);
	picker->setObjectName(Setting);
	picker->setAccessibleName(QCoreApplication::translate("WillowLayout", "Willow layout"));
	picker->addItem(QCoreApplication::translate("WillowLayout", "Library"), QString::fromLatin1(Library));
	picker->addItem(QCoreApplication::translate("WillowLayout", "Deck"), QString::fromLatin1(Deck));
	picker->addItem(QCoreApplication::translate("WillowLayout", "Shelf"), QString::fromLatin1(Shelf));
	return picker;
}

}
}

#endif
