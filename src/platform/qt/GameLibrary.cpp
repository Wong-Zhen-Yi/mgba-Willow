/* Copyright (c) 2026 mGBA contributors
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */
#include "GameLibrary.h"

#include "WillowLayout.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStyledItemDelegate>
#include <QVBoxLayout>

#include "willow/Library.h"

#include "moc_GameLibrary.cpp"

using namespace QGBA;

namespace {

enum GameRole { PathRole = Qt::UserRole, GamePlatformRole, LocationRole, ArtworkRole };

bool matchesLibrarySearch(const QListWidgetItem* item, const QString& query) {
	if (query.isEmpty()) {
		return true;
	}
	const QString title = item->text();
	const QString platform = item->data(GamePlatformRole).toString();
	// Platform matches are exact tokens so "gb" does not also hit GBA/GBC.
	const QStringList words = query.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
	for (const QString& word : words) {
		if (platform.compare(word, Qt::CaseInsensitive) == 0) {
			continue;
		}
		if (title.contains(word, Qt::CaseInsensitive)) {
			continue;
		}
		return false;
	}
	return true;
}

// Built on first use from the bundled title index.
const Willow::Library::ArtworkCatalog& artworkCatalog() {
	static const Willow::Library::ArtworkCatalog catalog([]() {
		QFile file(QStringLiteral(":/library-titles.json"));
		return file.open(QIODevice::ReadOnly) ? file.readAll().toStdString() : std::string();
	}());
	return catalog;
}

QString artworkCachePath(const QString& url) {
	return QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/library-artwork/") +
	    QString::fromLatin1(QCryptographicHash::hash(url.toUtf8(), QCryptographicHash::Sha256).toHex()) + ".png";
}

// Paint cards rather than creating a widget and loading artwork for every ROM.
class GameCardDelegate : public QStyledItemDelegate {
public:
	using QStyledItemDelegate::QStyledItemDelegate;

	QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override {
		return compact() ? QSize(168, 52) : QSize(192, 194);
	}

	void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override {
		painter->save();
		painter->setRenderHint(QPainter::Antialiasing);
		if (compact()) {
			paintRow(painter, option, index);
			painter->restore();
			return;
		}
		QRect card = option.rect.adjusted(5, 5, -5, -5);
		bool selected = option.state & QStyle::State_Selected;
		bool hovered = option.state & QStyle::State_MouseOver;
		painter->setPen(QPen(selected ? QColor("#d8c4ff") : QColor(hovered ? "#a38ab9" : "#49415b"), selected ? 2 : 1));
		painter->setBrush(QColor(hovered ? "#393044" : "#272335"));
		painter->drawRoundedRect(card, 13, 13);

		QRect art = card.adjusted(8, 8, -8, -62);
		QString platform = index.data(GamePlatformRole).toString();
		QColor accent(platform == QStringLiteral("GBA")     ? "#7996ff" :
		                  platform == QStringLiteral("GBC") ? "#5bcbb1" :
		                  platform == QStringLiteral("GB")  ? "#d2ad73" :
		                                                      "#c496ef");
		QLinearGradient gradient(art.topLeft(), art.bottomRight());
		gradient.setColorAt(0, accent.darker(170));
		gradient.setColorAt(1, QColor("#342b43"));
		painter->setPen(Qt::NoPen);
		painter->setBrush(gradient);
		painter->drawRoundedRect(art, 8, 8);

		QPixmap splash = qvariant_cast<QPixmap>(index.data(Qt::DecorationRole));
		QRect cartridge = art.adjusted(18, 17, -18, -9);
		painter->setPen(QPen(accent.lighter(120), 2));
		painter->setBrush(QColor(20, 28, 46, 130));
		painter->drawRoundedRect(cartridge, 7, 7);
		QRect label = cartridge.adjusted(8, 10, -8, -17);
		painter->drawRoundedRect(label, 3, 3);
		if (!splash.isNull()) {
			painter->save();
			QPainterPath clip;
			clip.addRoundedRect(label, 3, 3);
			painter->setClipPath(clip);
			painter->fillRect(label, Qt::black);
			QSize size = splash.size().scaled(label.size(), Qt::KeepAspectRatio);
			QRect target(QPoint(), size);
			target.moveCenter(label.center());
			painter->drawPixmap(target, splash);
			painter->restore();
		}
		painter->drawLine(cartridge.left() + 17, cartridge.bottom() - 9, cartridge.right() - 17,
		                  cartridge.bottom() - 9);

		QFont font = option.font;
		font.setPointSize(9);
		font.setBold(true);
		painter->setFont(font);
		painter->setPen(accent.lighter(150));
		painter->drawText(art.adjusted(9, 6, -9, -6), Qt::AlignTop | Qt::AlignLeft, platform);

		QRect title(card.left() + 10, art.bottom() + 6, card.width() - 20, 24);
		font.setPointSize(11);
		painter->setFont(font);
		painter->setPen(QColor("#f6f0ec"));
		painter->drawText(title, Qt::AlignVCenter,
		                  painter->fontMetrics().elidedText(index.data().toString(), Qt::ElideRight, title.width()));
		font.setPointSize(9);
		font.setBold(false);
		painter->setFont(font);
		painter->setPen(QColor("#c5b9cc"));
		painter->drawText(
		    title.translated(0, 21), Qt::AlignVCenter,
		    painter->fontMetrics().elidedText(index.data(LocationRole).toString(), Qt::ElideMiddle, title.width()));
		painter->restore();
	}

private:
	bool compact() const { return static_cast<const QListWidget*>(parent())->viewMode() == QListView::ListMode; }

	void paintRow(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const {
		const QRect row = option.rect.adjusted(1, 2, -1, -2);
		const bool selected = option.state & QStyle::State_Selected;
		painter->setPen(selected ? QColor("#d8c4ff") : QColor("#49415b"));
		painter->setBrush(QColor(selected ? "#3c344a" : "#272335"));
		painter->drawRoundedRect(row, 5, 5);
		const QRect art(row.left() + 8, row.top() + 6, 48, row.height() - 12);
		painter->fillRect(art, QColor("#1b1825"));
		const auto splash = qvariant_cast<QPixmap>(index.data(Qt::DecorationRole));
		if (!splash.isNull()) {
			QRect target(QPoint(), splash.size().scaled(art.size(), Qt::KeepAspectRatio));
			target.moveCenter(art.center());
			painter->drawPixmap(target, splash);
		}
		const QRect title = row.adjusted(66, 0, -60, 0);
		painter->setFont(option.font);
		painter->setPen(QColor("#f6f0ec"));
		painter->drawText(title, Qt::AlignVCenter,
		                  painter->fontMetrics().elidedText(index.data().toString(), Qt::ElideRight, title.width()));
		painter->setPen(QColor("#c5b9cc"));
		painter->drawText(row.adjusted(0, 0, -10, 0), Qt::AlignVCenter | Qt::AlignRight,
		                  index.data(GamePlatformRole).toString());
	}
};

QPushButton* makeButton(const QString& text, const QString& name, QWidget* parent) {
	auto* button = new QPushButton(text, parent);
	button->setObjectName(name);
	button->setCursor(Qt::PointingHandCursor);
	return button;
}

QLabel* makeLabel(const QString& text, const QString& name, QWidget* parent) {
	auto* label = new QLabel(text, parent);
	label->setObjectName(name);
	label->setTextFormat(Qt::PlainText);
	return label;
}

}

GameLibrary::GameLibrary(QWidget* parent)
    : QWidget(parent) {
	setObjectName("gameLibrary");
	setAttribute(Qt::WA_StyledBackground);
	setStyleSheet(QStringLiteral(
	    "#gameLibrary { background: #1b1825; }"
	    "#gameLibrary QWidget { color: #f6f0ec; }"
	    "#gameLibrary QLabel { background: transparent; }"
	    "#gameLibrary #navigation { background: #272335; border-bottom: 1px solid #49415b; }"
	    "#gameLibrary #brand { font-size: 23px; font-weight: 750; }"
	    "#gameLibrary #heading, #gameLibrary #featuredTitle { font-size: 25px; font-weight: 750; }"
	    "#gameLibrary #emptyTitle { font-size: 21px; font-weight: 650; }"
	    "#gameLibrary #count, #gameLibrary #folderPath, #gameLibrary #emptyText,"
	    "#gameLibrary #featuredDetails { color: #c5b9cc; }"
	    "#gameLibrary #featuredGame { background: #272335; border: 1px solid #49415b; border-radius: 12px; }"
	    "#gameLibrary #featuredArtwork { background: #1b1825; border-radius: 6px; }"
	    "#gameLibrary QPushButton, #gameLibrary QComboBox, #gameLibrary QLineEdit {"
	    " background: #272335; border: 1px solid #49415b; border-radius: 7px; padding: 7px 11px; }"
	    "#gameLibrary QPushButton:hover, #gameLibrary QComboBox:hover { border-color: #d8c4ff; }"
	    "#gameLibrary QPushButton:focus, #gameLibrary QComboBox:focus, #gameLibrary QLineEdit:focus {"
	    " border-color: #d8c4ff; }"
	    "#gameLibrary QPushButton:disabled { color: #a29aae; }"
	    "#gameLibrary #play, #gameLibrary #emptyChoose { background: #ffb688; color: #1b1825;"
	    " border-color: #ffb688; font-weight: 700; }"
	    "#gameLibrary #play:hover, #gameLibrary #emptyChoose:hover { background: #ffd1b5; }"
	    "#gameLibrary QListWidget { background: transparent; border: none; }"));

	auto* root = new QVBoxLayout(this);
	root->setContentsMargins(0, 0, 0, 0);
	root->setSpacing(0);
	auto* navigation = new QWidget(this);
	navigation->setObjectName("navigation");
	auto* nav = new QHBoxLayout(navigation);
	nav->setContentsMargins(18, 8, 18, 8);
	nav->setSpacing(8);
	nav->addWidget(makeLabel(tr("Willow"), "brand", navigation));
	nav->addStretch();
	m_layoutPicker = WillowLayout::makePicker(navigation);
	nav->addWidget(m_layoutPicker);
	auto* open = makeButton(tr("Open ROM…"), "openROM", navigation);
	nav->addWidget(open);
	auto* pairMobile = makeButton(tr("Pair iPhone…"), "pairMobile", navigation);
	nav->addWidget(pairMobile);
	connect(pairMobile, &QPushButton::clicked, this, &GameLibrary::mobilePairingRequested);
	auto* settings = makeButton(tr("Settings"), "settings", navigation);
	nav->addWidget(settings);
	root->addWidget(navigation);

	auto* content = new QVBoxLayout;
	content->setContentsMargins(18, 15, 18, 14);
	content->setSpacing(10);
	root->addLayout(content, 1);
	auto* header = new QHBoxLayout;
	m_heading = makeLabel(tr("Your games"), "heading", this);
	header->addWidget(m_heading, 1);
	auto* folder = makeButton(tr("Choose folder…"), "chooseFolder", this);
	header->addWidget(folder);
	content->addLayout(header);

	auto* tools = new QHBoxLayout;
	m_search = new QLineEdit(this);
	m_search->setObjectName("gameSearch");
	m_search->setPlaceholderText(tr("Search games or system"));
	m_search->setAccessibleName(tr("Search games or system"));
	m_search->setClearButtonEnabled(true);
	tools->addWidget(m_search, 1);
	auto* refreshButton = makeButton(tr("Refresh"), "refresh", this);
	tools->addWidget(refreshButton);
	content->addLayout(tools);
	m_count = makeLabel(QString(), "count", this);
	content->addWidget(m_count);

	m_pages = new QStackedWidget(this);
	m_games = new QListWidget(m_pages);
	m_games->setObjectName("gameCards");
	m_games->setAccessibleName(tr("Game cards. Select a game and press Play, or double-click to start."));
	m_games->setViewMode(QListView::IconMode);
	m_games->setResizeMode(QListView::Adjust);
	m_games->setMovement(QListView::Static);
	m_games->setSelectionMode(QAbstractItemView::SingleSelection);
	m_games->setUniformItemSizes(true);
	m_games->setWordWrap(false);
	m_games->setMouseTracking(true);
	m_games->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	m_games->setItemDelegate(new GameCardDelegate(m_games));
	m_pages->addWidget(m_games);

	auto* empty = new QWidget(m_pages);
	auto* emptyLayout = new QVBoxLayout(empty);
	emptyLayout->addStretch();
	m_emptyTitle = makeLabel(QString(), "emptyTitle", empty);
	m_emptyTitle->setAlignment(Qt::AlignCenter);
	emptyLayout->addWidget(m_emptyTitle);
	m_emptyText = makeLabel(QString(), "emptyText", empty);
	m_emptyText->setWordWrap(true);
	m_emptyText->setAlignment(Qt::AlignCenter);
	emptyLayout->addWidget(m_emptyText);
	m_emptyChoose = makeButton(tr("Choose your ROM folder"), "emptyChoose", empty);
	emptyLayout->addWidget(m_emptyChoose, 0, Qt::AlignHCenter);
	emptyLayout->addStretch();
	m_pages->addWidget(empty);
	m_collection = new QBoxLayout(QBoxLayout::TopToBottom);
	m_collection->setSpacing(10);
	m_feature = new QWidget(this);
	m_feature->setObjectName("featuredGame");
	m_feature->setAttribute(Qt::WA_StyledBackground);
	m_featureLayout = new QBoxLayout(QBoxLayout::LeftToRight, m_feature);
	m_featureLayout->setContentsMargins(14, 12, 14, 12);
	m_featureArt = makeLabel(QString(), "featuredArtwork", m_feature);
	m_featureArt->setAlignment(Qt::AlignCenter);
	m_featureArt->setFixedSize(184, 108);
	m_featureLayout->addWidget(m_featureArt);
	auto* details = new QVBoxLayout;
	details->setAlignment(Qt::AlignVCenter);
	m_featureTitle = makeLabel(QString(), "featuredTitle", m_feature);
	m_featureTitle->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
	m_featureTitle->setWordWrap(true);
	details->addWidget(m_featureTitle);
	m_featureDetails = makeLabel(QString(), "featuredDetails", m_feature);
	details->addWidget(m_featureDetails);
	m_play = makeButton(tr("Play game"), "play", m_feature);
	m_play->setEnabled(false);
	details->addWidget(m_play, 0, Qt::AlignLeft);
	m_featureLayout->addLayout(details, 1);
	m_collection->addWidget(m_feature);
	m_collection->addWidget(m_pages, 1);
	content->addLayout(m_collection, 1);
	m_folderLabel = makeLabel(QString(), "folderPath", this);
	m_folderLabel->setWordWrap(true);
	m_folderLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
	content->addWidget(m_folderLabel);

	connect(folder, &QPushButton::clicked, this, &GameLibrary::chooseFolder);
	connect(m_emptyChoose, &QPushButton::clicked, this, &GameLibrary::chooseFolder);
	connect(refreshButton, &QPushButton::clicked, this, &GameLibrary::refresh);
	connect(m_layoutPicker, qOverload<int>(&QComboBox::activated), this, [this](int index) {
		const auto layout = m_layoutPicker->itemData(index).toString();
		setLayoutMode(layout);
		emit layoutModeChanged(layout);
	});
	connect(open, &QPushButton::clicked, this, &GameLibrary::openRequested);
	connect(settings, &QPushButton::clicked, this, &GameLibrary::settingsRequested);
	connect(m_search, &QLineEdit::textChanged, this, &GameLibrary::filterGames);
	connect(m_games, &QListWidget::itemSelectionChanged, this, &GameLibrary::updateStatus);
	connect(m_games, &QListWidget::itemActivated, this, [this](QListWidgetItem* item) {
		if (!item->isHidden()) {
			launchSelected();
		}
	});
	connect(m_play, &QPushButton::clicked, this, &GameLibrary::launchSelected);
	connect(&m_scanTimer, &QTimer::timeout, this, &GameLibrary::scanBatch);
	m_artworkNetwork = new QNetworkAccessManager(this);
	m_scanTimer.setInterval(1);
	setLayoutMode(WillowLayout::Library);
}

GameLibrary::~GameLibrary() = default;

void GameLibrary::chooseFolder() {
	QString folder = QFileDialog::getExistingDirectory(this, tr("Choose your ROM folder"), m_folder);
	if (!folder.isEmpty()) {
		setFolder(folder);
	}
}

void GameLibrary::setFolder(const QString& folder) {
	QString normalized = folder.isEmpty() ? QString() : QDir(folder).absolutePath();
	bool changed = m_folder != normalized;
	m_folder = normalized;
	if (changed) {
		emit folderChanged(m_folder);
	}
	refresh();
}

void GameLibrary::setLayoutMode(const QString& layout) {
	m_layoutPicker->setCurrentIndex(qMax(0, m_layoutPicker->findData(layout)));
	const auto mode = m_layoutPicker->currentData().toString();
	const bool shelf = mode == WillowLayout::Shelf;
	const bool deck = mode == WillowLayout::Deck;
	m_games->setViewMode(shelf || deck ? QListView::ListMode : QListView::IconMode);
	m_games->setMovement(QListView::Static);
	m_games->setGridSize(QSize());
	m_heading->setText(shelf ? tr("Game shelf") : deck ? tr("Game deck") : tr("Your games"));
	m_collection->setDirection(shelf ? QBoxLayout::LeftToRight : QBoxLayout::TopToBottom);
	m_collection->removeWidget(m_feature);
	m_collection->insertWidget(shelf ? 1 : 0, m_feature, 0, shelf ? Qt::AlignTop : Qt::Alignment());
	m_feature->setMinimumWidth(shelf ? 284 : 0);
	m_feature->setMaximumWidth(shelf ? 284 : QWIDGETSIZE_MAX);
	m_featureLayout->setDirection(shelf    ? QBoxLayout::TopToBottom :
	                                  deck ? QBoxLayout::LeftToRight :
	                                         QBoxLayout::RightToLeft);
	m_featureArt->setFixedSize(shelf ? QSize(254, 152) : deck ? QSize(184, 108) : QSize(242, 136));
	updateStatus();
}

void GameLibrary::setRecentGame(const QString& path) {
	m_recentGame = path;
	updateStatus();
}

QListWidgetItem* GameLibrary::featuredGame() const {
	auto* selected = m_games->selectedItems().value(0, nullptr);
	if (selected && !selected->isHidden()) {
		return selected;
	}
	QListWidgetItem* first = nullptr;
	for (int i = 0; i < m_games->count(); ++i) {
		auto* item = m_games->item(i);
		if (item->isHidden()) {
			continue;
		}
		if (!first) {
			first = item;
		}
		if (!m_recentGame.isEmpty() && item->data(PathRole).toString() == m_recentGame) {
			return item;
		}
	}
	return first;
}

void GameLibrary::updateFeaturedGame(QListWidgetItem* item) {
	m_feature->setVisible(item != nullptr);
	m_play->setEnabled(item != nullptr);
	if (!item) {
		return;
	}
	m_featureTitle->setText(item->text());
	m_featureTitle->setToolTip(item->text());
	const bool shelf = m_layoutPicker->currentData().toString() == WillowLayout::Shelf;
	m_featureTitle->setMinimumHeight(shelf ? m_featureTitle->heightForWidth(m_featureArt->width()) : 0);
	const bool recent = !m_recentGame.isEmpty() && item->data(PathRole).toString() == m_recentGame;
	const auto platform = item->data(GamePlatformRole).toString();
	m_featureDetails->setText(recent ? tr("%1 · Recently played").arg(platform) : platform);
	m_play->setText(recent ? tr("Open game") : tr("Play game"));
	const auto art = qvariant_cast<QPixmap>(item->data(Qt::DecorationRole));
	m_featureArt->setPixmap(
	    art.isNull() ? QPixmap() : art.scaled(m_featureArt->size(), Qt::KeepAspectRatio, Qt::FastTransformation));
	if (art.isNull()) {
		m_featureArt->setText(platform);
	}
}

void GameLibrary::refresh() {
	m_scanTimer.stop();
	m_scanner.reset();
	m_games->clear();
	m_artworkQueue.clear();
	m_requestedArtwork.clear();
	QFileInfo directory(m_folder);
	if (!m_folder.isEmpty() && directory.isDir() && directory.isReadable()) {
		// The scanner skips links, so it never loops or leaves the chosen tree.
		m_scanner = std::make_unique<Willow::Library::Scanner>(m_folder.toStdString());
		m_scanTimer.start();
	}
	m_folderLabel->setText(m_folder.isEmpty() ? tr("Your folder choice is remembered on this computer.") :
	                                            tr("ROM folder: %1").arg(QDir::toNativeSeparators(m_folder)));
	updateStatus();
	if (!m_scanner) {
		emit scanFinished();
	}
}

void GameLibrary::scanBatch() {
	// Yield between batches so search, folder changes and window events remain responsive.
	std::string path, relativePath;
	for (int i = 0; i < 128 && m_scanner->next(&path, &relativePath); ++i) {
		Willow::Library::Game game;
		if (!Willow::Library::classify(path, relativePath, &game)) {
			continue;
		}
		const QString absolutePath = QString::fromStdString(game.path);
		auto* item = new QListWidgetItem(QString::fromStdString(game.title), m_games);
		item->setData(PathRole, absolutePath);
		item->setData(GamePlatformRole, QString::fromStdString(game.platform));
		item->setData(LocationRole, QString::fromStdString(game.relativePath));
		QString url = QString::fromStdString(artworkCatalog().url(game.romName, game.artworkPlatform));
		item->setData(ArtworkRole, url);
		if (!url.isEmpty()) {
			QPixmap cached(artworkCachePath(url));
			if (!cached.isNull()) {
				item->setData(Qt::DecorationRole, cached);
			} else if (!m_requestedArtwork.contains(url)) {
				m_requestedArtwork.insert(url);
				m_artworkQueue.enqueue(url);
			}
		}
		item->setToolTip(game.compressed ? tr("%1\nCompressed ROM: plays directly without extracting files.\n"
		                                      "For multi-game archives, Play opens the first compatible ROM.")
		                                       .arg(absolutePath) :
		                                   absolutePath);
		item->setHidden(!matchesLibrarySearch(item, m_search->text().trimmed()));
		if (game.compressed) {
			// Opening archives can take longer than ordinary file discovery. Yield after each one.
			break;
		}
	}
	loadArtwork();
	if (m_scanner->done()) {
		m_scanTimer.stop();
		m_scanner.reset();
		m_games->sortItems(Qt::AscendingOrder);
		updateStatus();
		emit scanFinished();
	} else {
		updateStatus();
	}
}

void GameLibrary::loadArtwork() {
	while (m_activeArtwork < 4 && !m_artworkQueue.isEmpty()) {
		QString url = m_artworkQueue.dequeue();
		QNetworkRequest request { QUrl(url) };
		QNetworkReply* reply = m_artworkNetwork->get(request);
		QTimer::singleShot(15000, reply, &QNetworkReply::abort);
		++m_activeArtwork;
		connect(reply, &QNetworkReply::finished, this, [this, reply, url]() {
			QByteArray bytes = reply->readAll();
			QPixmap image;
			if (reply->error() == QNetworkReply::NoError && image.loadFromData(bytes, "PNG")) {
				QString path = artworkCachePath(url);
				QDir().mkpath(QFileInfo(path).absolutePath());
				QSaveFile cache(path);
				if (cache.open(QIODevice::WriteOnly)) {
					cache.write(bytes);
					cache.commit();
				}
				// Match current model data: refresh/folder changes may have deleted the original cards.
				for (int i = 0; i < m_games->count(); ++i) {
					auto* item = m_games->item(i);
					if (item->data(ArtworkRole).toString() == url) {
						item->setData(Qt::DecorationRole, image);
					}
				}
				updateFeaturedGame(featuredGame());
			}
			reply->deleteLater();
			--m_activeArtwork;
			loadArtwork();
		});
	}
}

void GameLibrary::filterGames() {
	const QString query = m_search->text().trimmed();
	for (int i = 0; i < m_games->count(); ++i) {
		auto* item = m_games->item(i);
		item->setHidden(!matchesLibrarySearch(item, query));
	}
	updateStatus();
}

void GameLibrary::updateStatus() {
	int visible = 0;
	for (int i = 0; i < m_games->count(); ++i) {
		visible += !m_games->item(i)->isHidden();
	}
	m_count->setText(
	    m_scanner ?
	        tr("Finding games… %1 found").arg(m_games->count()) :
	        tr("%1 of %2 games · Game Boy / Game Boy Color / Game Boy Advance").arg(visible).arg(m_games->count()));
	m_pages->setCurrentIndex(visible ? 0 : 1);
	m_emptyChoose->setVisible(m_folder.isEmpty() || (!m_scanner && !m_games->count()));
	if (m_folder.isEmpty()) {
		m_emptyTitle->setText(tr("Your next adventure starts here"));
		m_emptyText->setText(tr("Choose the folder containing your ROMs. We’ll remember it for next time.\n"
		                        "Your files stay exactly where they are."));
	} else if (m_scanner) {
		m_emptyTitle->setText(tr("Finding your games…"));
		m_emptyText->setText(tr("Looking through your ROM folder and its subfolders."));
	} else if (!QFileInfo(m_folder).isDir() || !QFileInfo(m_folder).isReadable()) {
		m_emptyTitle->setText(tr("ROM folder unavailable"));
		m_emptyText->setText(tr("Reconnect the drive and refresh, or choose another folder.\n"
		                        "Your saved folder has not been forgotten."));
	} else if (!m_games->count()) {
		m_emptyTitle->setText(tr("No games in this folder yet"));
		QStringList formats { ".gba", ".agb", ".gb", ".gbc", ".sgb" };
#if defined(USE_LIBZIP) || defined(USE_MINIZIP)
		formats.append(".zip");
#endif
#ifdef USE_LZMA
		formats.append(".7z");
#endif
		m_emptyText->setText(tr("Add supported ROMs or compressed games (%1), then refresh.\n"
		                        "Subfolders are included. Nintendo DS games are not supported by mGBA.")
		                         .arg(formats.join(", ")));
	} else {
		m_emptyTitle->setText(tr("No matching games"));
		m_emptyText->setText(tr("Try another title or clear the search box."));
	}
	updateFeaturedGame(featuredGame());
}

void GameLibrary::launchSelected() {
	auto* item = featuredGame();
	if (!item) {
		return;
	}
	QString path = item->data(PathRole).toString();
	if (!QFileInfo(path).isFile()) {
		refresh();
		return;
	}
	emit gameSelected(path);
}

QString GameLibrary::gameId(const QString& path) {
	return QString::fromStdString(Willow::Library::gameId(path.toStdString()));
}

QList<GameLibrary::Entry> GameLibrary::entries() const {
	QList<Entry> games;
	games.reserve(m_games->count());
	for (int i = 0; i < m_games->count(); ++i) {
		const auto* item = m_games->item(i);
		games.append({ gameId(item->data(PathRole).toString()), item->text(), item->data(GamePlatformRole).toString(),
		               !item->data(Qt::DecorationRole).isNull() });
	}
	return games;
}

QImage GameLibrary::artwork(const QString& id, int width) const {
	for (int i = 0; i < m_games->count(); ++i) {
		const auto* item = m_games->item(i);
		if (gameId(item->data(PathRole).toString()) != id)
			continue;
		const auto image = item->data(Qt::DecorationRole).value<QPixmap>().toImage();
		return image.isNull() || image.width() <= width ? image :
		                                                  image.scaledToWidth(width, Qt::SmoothTransformation);
	}
	return { };
}

QString GameLibrary::gamePath(const QString& id) const {
	for (int i = 0; i < m_games->count(); ++i) {
		const auto path = m_games->item(i)->data(PathRole).toString();
		if (gameId(path) == id) {
			return path;
		}
	}
	return {};
}

bool GameLibrary::launch(const QString& id) {
	const auto path = gamePath(id);
	if (path.isEmpty()) {
		return false;
	}
	if (!QFileInfo(path).isFile()) {
		refresh();
		return false;
	}
	emit gameSelected(path);
	return true;
}
