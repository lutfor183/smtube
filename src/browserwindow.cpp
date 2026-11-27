/*  SMTube, a small YouTube browser for SMPlayer
    Copyright (C) 2015-2026 Ricardo Villalba <ricardo@smplayer.info>

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program; if not, write to the Free Software
    Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
*/

#include "browserwindow.h"

#include "youtubeclient.h"
#include "youtubeparser.h"
#include "youtubeurl.h"
#include "userprofile.h"
#include "thumbnailcache.h"
#include "videolistdelegate.h"
#include "links.h"

#include "desktopinfo.h"

#ifdef USE_CONFIG_DIALOG
#include "configdialog.h"
#endif

#ifdef ABOUT_DIALOG
#include "about.h"
#endif

#include <QAbstractItemView>
#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QCompleter>
#include <QDateTime>
#include <QDir>
#include <QDesktopServices>
#include <QEvent>
#include <QFile>
#include <QFont>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QNetworkProxyFactory>
#include <QProcess>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollBar>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QTextStream>
#include <QShortcut>
#include <QStatusBar>
#include <QStringListModel>
#include <QStyle>
#include <QTimer>
#include <QToolBar>
#include <QVBoxLayout>

namespace {
const int kSuggestionDelay = 250;
const int kMaxHistory = 25;

QString itemKey(const YouTubeItem & item) {
	return QString::number(int(item.kind)) + ":" +
	       (item.kind == YouTubeItem::Playlist ? item.playlistId : item.videoId);
}
}

BrowserWindow::BrowserWindow(const QString & config_path, QWidget * parent, Qt::WindowFlags flags)
	: QMainWindow(parent, flags)
	, m_client(0)
	, m_profile(0)
	, m_thumbnails(0)
	, m_delegate(0)
	, m_toolbar(0)
	, m_search(0)
	, m_completer(0)
	, m_suggestModel(0)
	, m_suggestTimer(0)
	, m_header(0)
	, m_details(0)
	, m_list(0)
	, m_moreButton(0)
	, m_settings(0)
	, m_loading(false)
	, m_suppressReturn(false)
	, m_home_refreshing(false)
{
	setWindowTitle("SMTube");
	setWindowIcon(QPixmap(":/icons/smtube.png"));

	m_settings = new QSettings(config_path + "/smtube2.ini", QSettings::IniFormat, this);
	m_profile = new UserProfile(config_path + "/profile.json");
	m_profile->load();

	QNetworkProxyFactory::setUseSystemConfiguration(true);

#ifdef STYLE_SWITCHING
	m_defaultStyle = qApp->style()->objectName();
#endif

	m_client = new YouTubeClient(this);
	m_thumbnails = new ThumbnailCache(this);

	setupUi();
	setupMenus();

	connect(m_client, &YouTubeClient::suggestionsReady, this, &BrowserWindow::onSuggestionsReady);
	connect(m_client, &YouTubeClient::pageReady, this, &BrowserWindow::onPageReady);
	connect(m_client, &YouTubeClient::requestFailed, this, &BrowserWindow::onRequestFailed);
	connect(m_thumbnails, &ThumbnailCache::loaded, this, [this](const QString &) {
		m_list->viewport()->update();
	});

	loadConfig();

	showHome();
}

BrowserWindow::~BrowserWindow() {
	saveConfig();
	if (m_profile) {
		m_profile->save();
		delete m_profile;
		m_profile = 0;
	}
}

void BrowserWindow::setupUi() {
	QWidget * central = new QWidget(this);
	QVBoxLayout * layout = new QVBoxLayout(central);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(0);

	m_header = new QLabel(central);
	m_header->setObjectName("headerLabel");
	m_header->setTextFormat(Qt::PlainText);
	m_header->setContentsMargins(12, 10, 12, 0);
	QFont header_font = m_header->font();
	header_font.setBold(true);
	header_font.setPointSize(header_font.pointSize() + 2);
	m_header->setFont(header_font);

	m_details = new QLabel(central);
	m_details->setObjectName("detailsLabel");
	m_details->setTextFormat(Qt::PlainText);
	m_details->setContentsMargins(12, 2, 12, 6);
	QFont details_font = m_details->font();
	details_font.setPointSize(qMax(details_font.pointSize() - 1, 7));
	m_details->setFont(details_font);

	m_list = new QListWidget(central);
	m_list->setObjectName("resultsList");
	m_list->setUniformItemSizes(true);
	m_list->setSelectionMode(QAbstractItemView::SingleSelection);
	m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
	m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	m_list->setContextMenuPolicy(Qt::CustomContextMenu);
	m_list->setFocusPolicy(Qt::StrongFocus);
	m_delegate = new VideoListDelegate(m_thumbnails, this);
	m_list->setItemDelegate(m_delegate);

	m_moreButton = new QPushButton(tr("Load more"), central);
	m_moreButton->setObjectName("loadMoreButton");
	m_moreButton->setVisible(false);

	QHBoxLayout * bottom = new QHBoxLayout;
	bottom->setContentsMargins(12, 4, 12, 8);
	bottom->addWidget(m_moreButton);
	bottom->addStretch(1);

	layout->addWidget(m_header);
	layout->addWidget(m_details);
	layout->addWidget(m_list, 1);
	layout->addLayout(bottom);
	setCentralWidget(central);

	m_toolbar = addToolBar(tr("Navigation"));
	m_toolbar->setObjectName("navigationToolbar");
	m_toolbar->setMovable(false);

	m_homeAction = new QAction(QPixmap(":/icons/go-home.png"), tr("Home"), this);
	m_homeAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_H));
	m_backAction = new QAction(style()->standardIcon(QStyle::SP_ArrowBack), tr("Back"), this);
	m_backAction->setShortcut(QKeySequence(Qt::ALT | Qt::Key_Left));
	m_backAction->setEnabled(false);
	m_reloadAction = new QAction(style()->standardIcon(QStyle::SP_BrowserReload), tr("Reload"), this);
	m_reloadAction->setShortcut(QKeySequence::Refresh);
	m_playAction = new QAction(style()->standardIcon(QStyle::SP_MediaPlay), tr("Play"), this);
	m_playWithListAction = new QAction(tr("Play from here (queue)"), this);
	m_playAllAction = new QAction(tr("Play all"), this);
	m_relatedAction = new QAction(tr("Show related videos"), this);
	m_mixAction = new QAction(tr("Start a Mix"), this);
	m_copyAction = new QAction(tr("Copy link"), this);
	m_browserAction = new QAction(tr("Open in web browser"), this);

	m_search = new QLineEdit(this);
	m_search->setObjectName("searchEdit");
	m_search->setPlaceholderText(tr("Search YouTube or paste a URL"));
	m_search->setClearButtonEnabled(true);
	m_search->setMinimumWidth(220);
	m_search->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
	m_search->installEventFilter(this);

	m_completer = new QCompleter(this);
	m_suggestModel = new QStringListModel(this);
	m_completer->setModel(m_suggestModel);
	m_completer->setCompletionMode(QCompleter::UnfilteredPopupCompletion);
	m_completer->setCaseSensitivity(Qt::CaseInsensitive);
	m_completer->setMaxVisibleItems(12);
	m_search->setCompleter(m_completer);

	m_toolbar->addAction(m_homeAction);
	m_toolbar->addAction(m_backAction);
	m_toolbar->addAction(m_reloadAction);
	m_toolbar->addSeparator();
	m_toolbar->addWidget(m_search);
	m_toolbar->addAction(m_playAction);

	connect(m_homeAction, &QAction::triggered, this, &BrowserWindow::showHome);
	connect(m_backAction, &QAction::triggered, this, &BrowserWindow::goBack);
	connect(m_reloadAction, &QAction::triggered, this, &BrowserWindow::reload);
	connect(m_playAction, &QAction::triggered, this, &BrowserWindow::playSelected);
	connect(m_search, &QLineEdit::returnPressed, this, &BrowserWindow::executeSearch);
	connect(m_search, &QLineEdit::textEdited, this, &BrowserWindow::onSearchTextEdited);
	connect(m_completer, QOverload<const QString &>::of(&QCompleter::activated),
	        this, &BrowserWindow::onSuggestionActivated);
	connect(m_list, &QListWidget::itemActivated, this, &BrowserWindow::onItemActivated);
	connect(m_list, &QListWidget::currentItemChanged, this, [this](QListWidgetItem *, QListWidgetItem *) {
		updatePlaybackActions();
	});
	connect(m_list, &QWidget::customContextMenuRequested, this, &BrowserWindow::showContextMenu);
	connect(m_list->verticalScrollBar(), &QScrollBar::valueChanged, this, &BrowserWindow::onScrollChanged);
	connect(m_moreButton, &QPushButton::clicked, this, &BrowserWindow::loadMore);

	m_suggestTimer = new QTimer(this);
	m_suggestTimer->setSingleShot(true);
	m_suggestTimer->setInterval(kSuggestionDelay);
	connect(m_suggestTimer, &QTimer::timeout, this, [this]() {
		QString query = m_search->text().trimmed();
		if (!query.isEmpty()) m_client->suggest(query);
	});

	QShortcut * focus_shortcut = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_L), this);
	connect(focus_shortcut, &QShortcut::activated, this, &BrowserWindow::focusSearch);
	QShortcut * find_shortcut = new QShortcut(QKeySequence::Find, this);
	connect(find_shortcut, &QShortcut::activated, this, &BrowserWindow::focusSearch);

	statusBar()->showMessage(tr("Ready"));
}

void BrowserWindow::setupMenus() {
	QMenu * navigation = menuBar()->addMenu(tr("&Navigation"));
	navigation->addAction(m_homeAction);
	navigation->addAction(m_backAction);
	navigation->addAction(m_reloadAction);
	navigation->addSeparator();

	QMenu * playback = menuBar()->addMenu(tr("&Playback"));
	playback->addAction(m_playAction);
	playback->addAction(m_playWithListAction);
	playback->addAction(m_playAllAction);
	playback->addSeparator();
	playback->addAction(m_relatedAction);
	playback->addAction(m_mixAction);
	playback->addSeparator();
	playback->addAction(m_copyAction);
	playback->addAction(m_browserAction);

	connect(m_playWithListAction, &QAction::triggered, this, &BrowserWindow::playSelectedWithList);
	connect(m_playAllAction, &QAction::triggered, this, &BrowserWindow::playAll);
	connect(m_relatedAction, &QAction::triggered, this, &BrowserWindow::showRelated);
	connect(m_mixAction, &QAction::triggered, this, &BrowserWindow::startMix);
	connect(m_copyAction, &QAction::triggered, this, &BrowserWindow::copyLink);
	connect(m_browserAction, &QAction::triggered, this, &BrowserWindow::openInBrowser);

	QMenu * view_menu = menuBar()->addMenu(tr("&View"));
	m_toggleToolbarAct = new QAction(tr("Toolbar"), this);
	m_toggleToolbarAct->setCheckable(true);
	m_toggleToolbarAct->setChecked(true);
	connect(m_toggleToolbarAct, &QAction::toggled, m_toolbar, &QToolBar::setVisible);
	m_toggleStatusbarAct = new QAction(tr("Statusbar"), this);
	m_toggleStatusbarAct->setCheckable(true);
	m_toggleStatusbarAct->setChecked(true);
	connect(m_toggleStatusbarAct, &QAction::toggled, statusBar(), &QStatusBar::setVisible);
	view_menu->addAction(m_toggleToolbarAct);
	view_menu->addAction(m_toggleStatusbarAct);

#ifdef USE_CONFIG_DIALOG
	view_menu->addSeparator();
	QAction * settings_action = new QAction(tr("&Settings"), this);
	connect(settings_action, &QAction::triggered, this, &BrowserWindow::showConfigDialog);
	view_menu->addAction(settings_action);
#endif

	navigation->addSeparator();
	QAction * quit_action = new QAction(tr("&Quit"), this);
	quit_action->setShortcut(QKeySequence::Quit);
	connect(quit_action, &QAction::triggered, this, &BrowserWindow::close);
	navigation->addAction(quit_action);

	QMenu * help = menuBar()->addMenu(tr("&Help"));

	QAction * about_action = new QAction(tr("&About SMTube"), this);
	connect(about_action, &QAction::triggered, this, &BrowserWindow::showAbout);
	help->addAction(about_action);

	updatePlaybackActions();
}

void BrowserWindow::resizeEvent(QResizeEvent * event) {
	QMainWindow::resizeEvent(event);
	QTimer::singleShot(0, this, &BrowserWindow::loadVisibleThumbnails);
}

bool BrowserWindow::eventFilter(QObject * object, QEvent * event) {
	if (object == m_search && event->type() == QEvent::KeyPress) {
		QKeyEvent * key_event = static_cast<QKeyEvent *>(event);
		if (key_event->key() == Qt::Key_Escape &&
		    m_completer && m_completer->popup() && m_completer->popup()->isVisible()) {
			m_completer->popup()->hide();
			return true;
		}
		if (key_event->key() == Qt::Key_Down &&
		    (!m_completer || !m_completer->popup() || !m_completer->popup()->isVisible())) {
			if (m_list->count() > 0) {
				m_list->setFocus();
				if (m_list->currentRow() < 0) m_list->setCurrentRow(0);
				return true;
			}
		}
	}
	return QMainWindow::eventFilter(object, event);
}

void BrowserWindow::focusSearch() {
	m_search->setFocus();
	m_search->selectAll();
}

void BrowserWindow::onSearchTextEdited(const QString & text) {
	m_suggestTimer->stop();
	m_suggestQuery = text.trimmed();

	if (m_suggestQuery.isEmpty()) {
		m_client->cancelSuggest();
		if (m_completer && m_completer->popup()) m_completer->popup()->hide();
		if (m_suggestModel) m_suggestModel->setStringList(QStringList());
		return;
	}

	QStringList local;
	if (m_profile) local = m_profile->suggestQueries(m_suggestQuery, 5);
	if (!local.isEmpty() && m_suggestModel) {
		m_suggestModel->setStringList(local);
		if (m_search->hasFocus()) m_completer->complete();
	}
	m_suggestTimer->start();
}

void BrowserWindow::onSuggestionsReady(const QString & query, const QStringList & suggestions) {
	if (m_search->text().trimmed() != query) return;
	if (!m_suggestModel) return;

	QStringList merged;
	if (m_profile) merged = m_profile->suggestQueries(query, 5);
	for (int i = 0; i < suggestions.count(); i++) {
		if (!merged.contains(suggestions.at(i), Qt::CaseInsensitive)) merged << suggestions.at(i);
	}
	while (merged.count() > 15) merged.removeLast();

	m_suggestModel->setStringList(merged);
	if (merged.isEmpty() || !m_search->hasFocus()) {
		if (m_completer && m_completer->popup()) m_completer->popup()->hide();
		return;
	}
	m_completer->complete();
}

void BrowserWindow::onSuggestionActivated(const QString & text) {
	m_search->setText(text);
	m_suppressReturn = true;
	executeSearch();
	QTimer::singleShot(0, this, [this]() { m_suppressReturn = false; });
}

void BrowserWindow::executeSearch() {
	if (m_suppressReturn) return;
	QString text = m_search->text().trimmed();
	if (text.isEmpty()) return;

	YouTubeUrl youtube_url = YouTubeUrl::parse(text);
	if (youtube_url.isValid()) {
		loadUrl(QUrl(text));
		return;
	}
	if (text.startsWith("http://", Qt::CaseInsensitive) ||
	    text.startsWith("https://", Qt::CaseInsensitive)) {
		loadUrl(QUrl(text));
		return;
	}
	if (m_completer && m_completer->popup()) m_completer->popup()->hide();
	startSearch(text);
}

void BrowserWindow::search(const QString & term) {
	QString text = term.trimmed();
	if (text.isEmpty()) return;

	YouTubeUrl youtube_url = YouTubeUrl::parse(text);
	if (youtube_url.isValid()) {
		loadUrl(QUrl(text));
		return;
	}
	if (text.startsWith("http://", Qt::CaseInsensitive) ||
	    text.startsWith("https://", Qt::CaseInsensitive)) {
		loadUrl(QUrl(text));
		return;
	}
	startSearch(text);
}

void BrowserWindow::startSearch(const QString & query) {
	QString q = query.trimmed();
	if (q.isEmpty()) return;

	m_suggestTimer->stop();
	m_client->cancelSuggest();
	if (m_completer && m_completer->popup()) m_completer->popup()->hide();
	m_suggestModel->setStringList(QStringList());

	if (m_profile) {
		m_profile->recordSearch(q);
		m_profile->save();
	}

	ViewState view;
	view.mode = SearchView;
	view.query = q;
	view.title = tr("Results for \"%1\"").arg(q);

	showView(view, true);
	m_search->setText(q);
	setLoading(true, tr("Searching YouTube..."));
	m_client->search(q);
}

void BrowserWindow::loadUrl(const QUrl & url) {
	if (!url.isValid()) {
		search(url.toString());
		return;
	}

	YouTubeUrl youtube_url = YouTubeUrl::parse(url);
	switch (youtube_url.type) {
	case YouTubeUrl::Video:
		playUrl("https://www.youtube.com/watch?v=" + youtube_url.videoId);
		return;
	case YouTubeUrl::Playlist:
		openPlaylist(youtube_url.playlistId);
		return;
	case YouTubeUrl::Mix:
		openPlaylist(youtube_url.playlistId, youtube_url.videoId);
		return;
	case YouTubeUrl::VideoInPlaylist:
		openPlaylist(youtube_url.playlistId, youtube_url.videoId);
		return;
	case YouTubeUrl::Unknown:
		break;
	}

	QString scheme = url.scheme().toLower();
	if (scheme == "http" || scheme == "https") {
		QDesktopServices::openUrl(url);
		statusBar()->showMessage(tr("Opened in the external web browser."), 5000);
	} else {
		search(url.toString());
	}
}

void BrowserWindow::openPlaylist(const QString & playlistId, const QString & seedVideoId, bool push_history) {
	QString id = playlistId;
	if (id.startsWith("VL")) id = id.mid(2);
	if (!YouTubeUrl::isValidPlaylistId(id)) {
		statusBar()->showMessage(tr("Invalid playlist or Mix identifier."), 8000);
		return;
	}

	const bool mix = id.startsWith("RD");
	QString seed = seedVideoId;
	if (mix && seed.isEmpty()) seed = YouTubeUrl::mixSeed(id);

	ViewState view;
	view.mode = mix ? MixView : PlaylistView;
	view.playlistId = id;
	view.baseVideoId = seed;
	view.playlistMix = mix;
	view.title = mix ? tr("YouTube Mix") : tr("Playlist");

	showView(view, push_history);
	setLoading(true, mix ? tr("Loading Mix...") : tr("Loading playlist..."));

	if (mix) {
		if (seed.isEmpty()) {
			setLoading(false);
			m_details->setText(tr("This Mix URL does not identify a seed video. Open it from a video to load the Mix."));
			return;
		}
		m_client->loadMix(id, seed, false);
	} else {
		m_client->loadPlaylist(id, QString(), false);
	}
}

void BrowserWindow::openRelated(const QString & videoId) {
	if (!YouTubeUrl::isValidVideoId(videoId)) return;

	ViewState view;
	view.mode = RelatedView;
	view.baseVideoId = videoId;
	view.title = tr("Related videos");
	showView(view, true);
	setLoading(true, tr("Loading related videos..."));
	m_client->loadRelated(videoId);
}

void BrowserWindow::showHome() {
	if (m_view.mode == HomeView) {
		refreshHome(false);
		focusSearch();
		return;
	}

	ViewState view;
	view.mode = HomeView;
	view.title = tr("For you");
	if (m_profile) view.items = m_profile->homeItems(60);
	showView(view, true);
	refreshHome(false);
	focusSearch();
}

void BrowserWindow::refreshHome(bool force) {
	if (m_home_refreshing || !m_profile) return;
	if (m_view.mode != HomeView) return;

	QString interest = m_profile->topInterest();
	if (interest.isEmpty()) return;
	if (!force && !m_profile->needsRefresh(QDateTime::currentSecsSinceEpoch())) return;

	m_home_refreshing = true;
	m_home_query = interest;
	m_profile->markRefreshAttempt(QDateTime::currentSecsSinceEpoch());
	m_profile->save();
	setLoading(true, tr("Updating your home page..."));
	m_client->loadHome(interest);
}

void BrowserWindow::showView(const ViewState & view, bool push_history) {
	m_home_refreshing = false;
	m_client->cancelContent();
	m_client->cancelSuggest();
	m_suggestTimer->stop();
	if (m_completer && m_completer->popup()) m_completer->popup()->hide();

	if (push_history && (m_view.mode != HomeView || !m_view.items.isEmpty())) {
		m_history << m_view;
		while (m_history.count() > kMaxHistory) m_history.removeFirst();
	}

	m_view = view;
	setLoading(false);
	applyView();
}

void BrowserWindow::applyView() {
	clearItems();
	for (int i = 0; i < m_view.items.count(); i++) addItem(m_view.items.at(i));

	if (m_view.mode == SearchView) {
		if (m_search->text() != m_view.query) m_search->setText(m_view.query);
	}

	updateHeader();
	updateContinuationButton();
	updatePlaybackActions();
	QTimer::singleShot(0, this, &BrowserWindow::loadVisibleThumbnails);

	if ((m_view.mode == PlaylistView || m_view.mode == MixView) &&
	    !m_view.baseVideoId.isEmpty()) {
		for (int i = 0; i < m_list->count(); i++) {
			if (m_list->item(i)->data(VideoListDelegate::VideoIdRole).toString() == m_view.baseVideoId) {
				m_list->setCurrentRow(i);
				m_list->scrollToItem(m_list->item(i), QAbstractItemView::PositionAtCenter);
				break;
			}
		}
	}
}

void BrowserWindow::clearItems() {
	m_list->clear();
}

void BrowserWindow::addItem(const YouTubeItem & item) {
	QListWidgetItem * list_item = new QListWidgetItem(item.title);
	list_item->setData(VideoListDelegate::TitleRole, item.title);
	list_item->setData(VideoListDelegate::ChannelRole, item.channel);
	list_item->setData(VideoListDelegate::DurationRole, item.duration);

	QStringList meta;
	if (!item.views.isEmpty()) meta << item.views;
	if (!item.published.isEmpty()) meta << item.published;
	if (!item.extra.isEmpty()) meta << item.extra;
	if (!item.reason.isEmpty()) meta << item.reason;
	list_item->setData(VideoListDelegate::MetaRole, meta.join("  •  "));
	list_item->setData(VideoListDelegate::ThumbKeyRole, item.thumbnailKey());
	list_item->setData(VideoListDelegate::ThumbUrlRole, item.thumbnailUrl);
	list_item->setData(VideoListDelegate::KindRole, int(item.kind));
	list_item->setData(VideoListDelegate::PlaylistRole, item.playlistId);
	list_item->setData(VideoListDelegate::VideoIdRole, item.videoId);

	QString tooltip = item.title;
	if (!item.channel.isEmpty()) tooltip += "\n" + item.channel;
	if (!meta.isEmpty()) tooltip += "\n" + meta.join("  •  ");
	list_item->setToolTip(tooltip);
	list_item->setSizeHint(QSize(200, 102));

	m_list->addItem(list_item);
}

void BrowserWindow::loadVisibleThumbnails() {
	if (!m_list || !m_thumbnails) return;
	if (m_list->count() == 0) return;

	int first = m_list->indexAt(QPoint(2, 2)).row();
	int last = m_list->indexAt(QPoint(2, m_list->viewport()->height() - 2)).row();
	if (first < 0) first = 0;
	if (last < 0) last = m_list->count() - 1;

	for (int i = first; i <= last && i < m_list->count(); i++) {
		QListWidgetItem * item = m_list->item(i);
		QString key = item->data(VideoListDelegate::ThumbKeyRole).toString();
		QString url = item->data(VideoListDelegate::ThumbUrlRole).toString();
		if (!key.isEmpty() && !url.isEmpty()) m_thumbnails->request(key, url);
	}
}

void BrowserWindow::appendItems(const QList<YouTubeItem> & items) {
	QSet<QString> seen;
	for (int i = 0; i < m_view.items.count(); i++) seen.insert(itemKey(m_view.items.at(i)));

	for (int i = 0; i < items.count(); i++) {
		const YouTubeItem & item = items.at(i);
		QString key = itemKey(item);
		if (seen.contains(key)) continue;
		seen.insert(key);
		m_view.items << item;
		addItem(item);
	}
}

void BrowserWindow::onPageReady(int kind, const YouTubePage & page, bool append) {
	ViewMode expected = HomeView;
	switch (kind) {
	case YouTubeClient::SearchRequest: expected = SearchView; break;
	case YouTubeClient::PlaylistRequest: expected = PlaylistView; break;
	case YouTubeClient::MixRequest: expected = MixView; break;
	case YouTubeClient::RelatedRequest: expected = RelatedView; break;
	case YouTubeClient::HomeRequest: expected = HomeView; break;
	}
	if (m_view.mode != expected) return;

	if (kind == YouTubeClient::HomeRequest) {
		if (m_profile) {
			m_profile->recordResults(m_home_query, page.items);
			m_profile->save();
			m_view.items = m_profile->homeItems(60);
		}
		m_home_refreshing = false;
		m_view.title = tr("For you");
		clearItems();
		for (int i = 0; i < m_view.items.count(); i++) addItem(m_view.items.at(i));
		setLoading(false);
		updateHeader();
		updateContinuationButton();
		updatePlaybackActions();
		statusBar()->showMessage(tr("Home page updated."), 3000);
		QTimer::singleShot(0, this, &BrowserWindow::loadVisibleThumbnails);
		return;
	}

	if (!append) {
		m_view.items.clear();
		m_list->clear();
	}

	int previous_count = m_view.items.count();
	appendItems(page.items);
	const bool added_items = m_view.items.count() > previous_count;

	if (!page.title.isEmpty() &&
	    (m_view.mode == PlaylistView || m_view.mode == MixView)) {
		m_view.title = page.title;
	}
	if (!page.playlistId.isEmpty() &&
	    (m_view.mode == PlaylistView || m_view.mode == MixView)) {
		m_view.playlistId = page.playlistId;
	}
	if (m_view.mode == MixView && m_view.title.isEmpty()) {
		m_view.title = tr("YouTube Mix");
	}

	m_view.continuation = page.continuation;
	setLoading(false);

	if (!append && kind == YouTubeClient::SearchRequest && m_profile) {
		m_profile->recordResults(m_view.query, page.items);
		m_profile->save();
	}

	updateHeader();
	updateContinuationButton();
	updatePlaybackActions();

	if (append && !added_items) {
		m_details->setText(tr("No new entries were returned."));
	}

	bool seed_selected = false;
	if (!append && (m_view.mode == PlaylistView || m_view.mode == MixView) &&
	    !m_view.baseVideoId.isEmpty()) {
		for (int i = 0; i < m_list->count(); i++) {
			if (m_list->item(i)->data(VideoListDelegate::VideoIdRole).toString() == m_view.baseVideoId) {
				m_list->setCurrentRow(i);
				m_list->scrollToItem(m_list->item(i), QAbstractItemView::PositionAtCenter);
				seed_selected = true;
				break;
			}
		}
	}

	if (!append && !m_view.items.isEmpty()) {
		m_list->setFocus();
		if (!seed_selected && m_list->currentRow() < 0) m_list->setCurrentRow(0);
	}
	QTimer::singleShot(0, this, &BrowserWindow::loadVisibleThumbnails);
}

void BrowserWindow::onRequestFailed(int kind, const QString & error, bool append) {
	ViewMode expected = HomeView;
	switch (kind) {
	case YouTubeClient::SearchRequest: expected = SearchView; break;
	case YouTubeClient::PlaylistRequest: expected = PlaylistView; break;
	case YouTubeClient::MixRequest: expected = MixView; break;
	case YouTubeClient::RelatedRequest: expected = RelatedView; break;
	case YouTubeClient::HomeRequest: expected = HomeView; break;
	}
	if (m_view.mode != expected) return;

	if (kind == YouTubeClient::HomeRequest) {
		m_home_refreshing = false;
		setLoading(false);
		statusBar()->showMessage(tr("Could not update the home page: %1").arg(error), 8000);
		return;
	}

	setLoading(false);
	if (append) {
		m_details->setText(tr("Could not load more results: %1").arg(error));
	} else {
		m_details->setText(error);
	}
	statusBar()->showMessage(error, 8000);
	updateContinuationButton();
}

void BrowserWindow::updateHeader() {
	QString title;
	QString details;
	const int count = m_view.items.count();

	switch (m_view.mode) {
	case HomeView:
		if (!m_view.items.isEmpty()) {
			title = tr("For you");
			QStringList interests = m_profile ? m_profile->recentSearches(3) : QStringList();
			if (!interests.isEmpty()) {
				details = tr("Based on: %1   •   F5 to refresh").arg(interests.join(", "));
			} else {
				details = tr("%1 recommendations   •   F5 to refresh").arg(count);
			}
		} else {
			title = tr("SMTube");
			details = tr("Search YouTube or paste a video, playlist or Mix URL.\n"
			             "Ctrl+L: search   Enter: play   Down: results   Esc: close suggestions");
		}
		break;
	case SearchView:
		title = m_view.title;
		details = tr("%1 results").arg(count);
		break;
	case PlaylistView:
		title = m_view.title.isEmpty() ? tr("Playlist") : m_view.title;
		details = tr("%1 videos").arg(count);
		break;
	case MixView:
		title = m_view.title.isEmpty() ? tr("YouTube Mix") : m_view.title;
		details = tr("%1 entries in this Mix").arg(count);
		break;
	case RelatedView:
		title = m_view.title;
		details = count == 1 ? tr("1 related video") : tr("%1 related videos").arg(count);
		break;
	}

	m_header->setText(title);
	m_details->setText(details);

	QString window_title = title;
	if (window_title.size() > 80) window_title = window_title.left(77) + "...";
	setWindowTitle(m_view.mode == HomeView ? "SMTube" : tr("%1 - SMTube").arg(window_title));
}

void BrowserWindow::updateContinuationButton() {
	bool can_load_more = false;
	if (!m_loading && !m_view.items.isEmpty()) {
		if (m_view.mode == MixView) {
			can_load_more = true;
		} else if (m_view.mode == SearchView ||
		           m_view.mode == PlaylistView ||
		           m_view.mode == RelatedView) {
			can_load_more = !m_view.continuation.isEmpty();
		}
	}

	m_moreButton->setVisible(can_load_more);
	m_moreButton->setEnabled(can_load_more);
	m_moreButton->setText(m_view.mode == MixView ? tr("More from this Mix") : tr("Load more"));
}

void BrowserWindow::setLoading(bool loading, const QString & message) {
	m_loading = loading;
	if (!message.isEmpty()) statusBar()->showMessage(message);
	updateContinuationButton();
	updatePlaybackActions();
}

void BrowserWindow::updatePlaybackActions() {
	YouTubeItem item = selectedItem();
	bool has_item = item.isValid();
	bool is_video = has_item && item.kind == YouTubeItem::Video;
	bool is_playlist = has_item && item.kind == YouTubeItem::Playlist;
	bool has_queue = (m_view.mode == PlaylistView || m_view.mode == MixView) &&
	                 !m_view.items.isEmpty();

	m_playAction->setEnabled(has_item);
	m_playAction->setText(is_playlist ? tr("Open playlist") : tr("Play"));
	m_playWithListAction->setEnabled(is_video && !item.playlistId.isEmpty());
	m_playAllAction->setEnabled(has_queue);
	m_relatedAction->setEnabled(is_video);
	m_mixAction->setEnabled(is_video);
	m_copyAction->setEnabled(has_item || !currentPageUrl().isEmpty());
	m_browserAction->setEnabled(has_item || !currentPageUrl().isEmpty());
	m_backAction->setEnabled(!m_history.isEmpty());
}

YouTubeItem BrowserWindow::selectedItem() const {
	YouTubeItem item;
	QListWidgetItem * list_item = m_list->currentItem();
	if (!list_item) return item;

	item.kind = YouTubeItem::Kind(list_item->data(VideoListDelegate::KindRole).toInt());
	item.title = list_item->data(VideoListDelegate::TitleRole).toString();
	item.channel = list_item->data(VideoListDelegate::ChannelRole).toString();
	item.videoId = list_item->data(VideoListDelegate::VideoIdRole).toString();
	item.playlistId = list_item->data(VideoListDelegate::PlaylistRole).toString();
	item.duration = list_item->data(VideoListDelegate::DurationRole).toString();
	return item;
}

void BrowserWindow::onItemActivated(QListWidgetItem * item) {
	if (!item) return;
	item->setSelected(true);
	m_list->setCurrentItem(item);
	YouTubeItem you_item = selectedItem();
	if (!you_item.isValid()) return;

	if (you_item.kind == YouTubeItem::Playlist) {
		openPlaylistItem();
	} else {
		playItem(you_item, false);
	}
}

void BrowserWindow::playSelected() {
	YouTubeItem item = selectedItem();
	if (!item.isValid()) return;
	if (item.kind == YouTubeItem::Playlist) openPlaylistItem();
	else playItem(item, false);
}

void BrowserWindow::playSelectedWithList() {
	YouTubeItem item = selectedItem();
	if (!item.isValid() || item.kind != YouTubeItem::Video) return;
	if (m_view.mode == MixView || m_view.mode == PlaylistView) {
		playQueue(m_list->currentRow());
	} else {
		playItem(item, true);
	}
}

void BrowserWindow::openPlaylistItem() {
	YouTubeItem item = selectedItem();
	if (item.kind != YouTubeItem::Playlist || item.playlistId.isEmpty()) return;
	openPlaylist(item.playlistId, item.videoId);
}

void BrowserWindow::playAll() {
	if ((m_view.mode == MixView || m_view.mode == PlaylistView) &&
	    !m_view.items.isEmpty()) {
		playQueue(0);
	}
}

QString BrowserWindow::writeQueuePlaylist(int start_index) {
	if (start_index < 0) start_index = 0;
	if (start_index >= m_view.items.count()) return QString();

	QString queue_dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
	if (queue_dir.isEmpty()) queue_dir = QDir::tempPath();
	QDir().mkpath(queue_dir);
	QString path = queue_dir + "/queue.m3u";
	QFile file(path);
	if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) return QString();

	QTextStream out(&file);
	out.setCodec("UTF-8");
	out << "#EXTM3U\n";
	int count = 0;
	for (int i = start_index; i < m_view.items.count(); i++) {
		const YouTubeItem & item = m_view.items.at(i);
		if (item.kind != YouTubeItem::Video || item.videoId.isEmpty()) continue;
		QString title = item.title;
		title.replace('\n', ' ').replace('\r', ' ');
		out << "#EXTINF:-1," << title << "\n";
		out << item.videoUrl(false) << "\n";
		count++;
	}
	file.close();
	if (count == 0) {
		QFile::remove(path);
		return QString();
	}

	return path;
}

void BrowserWindow::playQueue(int start_index) {
	if (m_profile) {
		for (int i = qMax(start_index, 0); i < m_view.items.count(); i++) {
			if (m_view.items.at(i).kind == YouTubeItem::Video) {
				m_profile->recordPlayed(m_view.items.at(i));
				m_profile->save();
				break;
			}
		}
	}

	QString path = writeQueuePlaylist(start_index);
	if (path.isEmpty()) {
		statusBar()->showMessage(tr("There are no playable entries in this list."), 8000);
		return;
	}
#ifdef USE_PLAYERS
	QList<Player> available = m_players.availablePlayers();
	if (available.isEmpty()) {
		statusBar()->showMessage(tr("No supported media player was found. Check the Settings dialog."), 8000);
		return;
	}
	openWith(available.first().name(), QUrl::fromLocalFile(path));
#else
	openWith(0, QUrl::fromLocalFile(path));
#endif
}

void BrowserWindow::showRelated() {
	YouTubeItem item = selectedItem();
	if (item.kind == YouTubeItem::Video) openRelated(item.videoId);
}

void BrowserWindow::startMix() {
	YouTubeItem item = selectedItem();
	if (item.kind != YouTubeItem::Video) return;
	openPlaylist("RD" + item.videoId, item.videoId);
}

void BrowserWindow::playItem(const YouTubeItem & item, bool with_list) {
	if (item.kind != YouTubeItem::Video) return;
	QString url = item.videoUrl(with_list);
	if (url.isEmpty()) return;
	if (m_profile) {
		m_profile->recordPlayed(item);
		m_profile->save();
	}
	playUrl(url);
}

void BrowserWindow::playUrl(const QString & url) {
	if (url.isEmpty()) return;

#ifdef USE_PLAYERS
	QList<Player> available = m_players.availablePlayers();
	if (available.isEmpty()) {
		statusBar()->showMessage(tr("No supported media player was found. Check the Settings dialog."), 8000);
		return;
	}
	openWith(available.first().name(), QUrl(url));
#else
	openWith(0, QUrl(url));
#endif
}

void BrowserWindow::openWith(const QString & player, const QUrl & url) {
#ifdef USE_PLAYERS
	int id = m_players.findName(player);
	if (id != -1) openWith(id, url);
	else statusBar()->showMessage(tr("Media player not found."), 5000);
#else
	openWith(0, url);
#endif
}

void BrowserWindow::openWith(int player_id, const QUrl & url) {
	qDebug() << "BrowserWindow::openWith:" << player_id << url.toString();

#ifdef USE_PLAYERS
	QString binary = m_players.item(player_id).executable();
	QString player_name = m_players.item(player_id).name();
	QString arguments = m_players.item(player_id).arguments();
	bool support_streaming_sites = m_players.item(player_id).supportStreamingSites();
#else
	QString binary = HCPLAYER_EXECUTABLE;
	QString player_name = HCPLAYER_NAME;
	QString arguments = HCPLAYER_ARGUMENTS;
	bool support_streaming_sites = HCPLAYER_STREAMINGSITES;
#endif

	bool is_youtube = url.host().contains("youtube.com") || url.host().contains("youtu.be");
	bool direct_play = !is_youtube || support_streaming_sites;

	if (direct_play) {
#ifdef USE_QPROCESS
		QStringList arg_list = arguments.split(' ', Qt::SkipEmptyParts);
		QString target = url.isLocalFile() ? url.toLocalFile() : url.toString();
		for (int n = 0; n < arg_list.count(); n++) {
			arg_list[n] = arg_list[n].replace("%u", target);
			arg_list[n] = arg_list[n].replace("%t", "");
		}
		qDebug() << "BrowserWindow::openWith: command:" << binary << arg_list;
		if (!QProcess::startDetached(binary, arg_list)) {
			statusBar()->showMessage(tr("Could not start %1.").arg(player_name), 8000);
		}
#else
		Q_UNUSED(binary)
		Q_UNUSED(arguments)
		statusBar()->showMessage(tr("Playback is not available in this build."), 8000);
#endif
	} else {
		statusBar()->showMessage(tr("%1 cannot play YouTube URLs directly. Choose a player with video-site support, such as SMPlayer.").arg(player_name), 10000);
	}
}

void BrowserWindow::loadMore() {
	if (m_loading) return;

	QString message = tr("Loading more results...");
	switch (m_view.mode) {
	case SearchView:
		if (m_view.continuation.isEmpty()) return;
		setLoading(true, message);
		m_client->search(m_view.query, m_view.continuation, true);
		break;
	case PlaylistView:
		if (m_view.continuation.isEmpty()) return;
		setLoading(true, message);
		m_client->loadPlaylist(m_view.playlistId, m_view.continuation, true);
		break;
	case RelatedView:
		if (m_view.continuation.isEmpty()) return;
		setLoading(true, message);
		m_client->loadRelated(m_view.baseVideoId, m_view.continuation, true);
		break;
	case MixView:
		if (m_view.items.isEmpty()) return;
		{
			QString last_id;
			for (int i = m_view.items.count() - 1; i >= 0; i--) {
				if (!m_view.items.at(i).videoId.isEmpty()) {
					last_id = m_view.items.at(i).videoId;
					break;
				}
			}
			if (last_id.isEmpty()) return;
			setLoading(true, tr("Loading more from this Mix..."));
			m_client->loadMix(m_view.playlistId, last_id, true);
		}
		break;
	case HomeView:
		break;
	}
}

void BrowserWindow::goBack() {
	m_client->cancelContent();
	m_client->cancelSuggest();
	m_suggestTimer->stop();
	setLoading(false);

	if (m_history.isEmpty()) {
		ViewState view;
		m_view = view;
		applyView();
		return;
	}

	m_view = m_history.takeLast();
	applyView();
	updatePlaybackActions();
}

void BrowserWindow::reload() {
	if (m_view.mode == HomeView) {
		refreshHome(true);
		return;
	}

	m_client->cancelContent();
	setLoading(true, tr("Reloading..."));
	switch (m_view.mode) {
	case SearchView:
		m_client->search(m_view.query);
		break;
	case PlaylistView:
		m_client->loadPlaylist(m_view.playlistId);
		break;
	case MixView:
		m_client->loadMix(m_view.playlistId, m_view.baseVideoId, false);
		break;
	case RelatedView:
		m_client->loadRelated(m_view.baseVideoId);
		break;
	case HomeView:
		break;
	}
}

void BrowserWindow::onScrollChanged(int value) {
	loadVisibleThumbnails();
	if (m_loading) return;
	if (m_view.mode == MixView) return;
	if (!m_moreButton->isVisible()) return;

	QScrollBar * bar = m_list->verticalScrollBar();
	if (bar->maximum() > 0 && value >= bar->maximum()) {
		loadMore();
	}
}

void BrowserWindow::showContextMenu(const QPoint & pos) {
	QListWidgetItem * item = m_list->itemAt(pos);
	if (item) m_list->setCurrentItem(item);
	updatePlaybackActions();

	QMenu menu(this);
	menu.addAction(m_playAction);
	menu.addAction(m_playWithListAction);
	menu.addAction(m_playAllAction);
	menu.addSeparator();
	menu.addAction(m_relatedAction);
	menu.addAction(m_mixAction);
	menu.addSeparator();
	menu.addAction(m_copyAction);
	menu.addAction(m_browserAction);
	menu.exec(m_list->viewport()->mapToGlobal(pos));
}

QString BrowserWindow::currentPageUrl() const {
	switch (m_view.mode) {
	case SearchView:
		return "https://www.youtube.com/results?search_query=" +
		       QString::fromUtf8(QUrl::toPercentEncoding(m_view.query));
	case PlaylistView:
		if (!m_view.playlistId.isEmpty()) {
			return "https://www.youtube.com/playlist?list=" + m_view.playlistId;
		}
		break;
	case MixView:
		if (!m_view.playlistId.isEmpty()) {
			QString seed = m_view.baseVideoId;
			if (seed.isEmpty() && !m_view.items.isEmpty()) seed = m_view.items.first().videoId;
			if (!seed.isEmpty()) {
				return "https://www.youtube.com/watch?v=" + seed + "&list=" + m_view.playlistId;
			}
			return "https://www.youtube.com/playlist?list=" + m_view.playlistId;
		}
		break;
	case RelatedView:
		if (!m_view.baseVideoId.isEmpty()) {
			return "https://www.youtube.com/watch?v=" + m_view.baseVideoId;
		}
		break;
	case HomeView:
		return "https://www.youtube.com/";
	}
	return QString();
}

void BrowserWindow::copyLink() {
	YouTubeItem item = selectedItem();
	QString url;
	if (item.isValid()) {
		if (item.kind == YouTubeItem::Playlist) url = item.playlistUrl();
		else url = item.videoUrl(!item.playlistId.isEmpty());
	}
	if (url.isEmpty()) url = currentPageUrl();
	if (url.isEmpty()) return;

	QApplication::clipboard()->setText(url);
	statusBar()->showMessage(tr("Link copied to the clipboard."), 3000);
}

void BrowserWindow::openInBrowser() {
	YouTubeItem item = selectedItem();
	QString url;
	if (item.isValid()) {
		if (item.kind == YouTubeItem::Playlist) url = item.playlistUrl();
		else url = item.videoUrl(!item.playlistId.isEmpty());
	}
	if (url.isEmpty()) url = currentPageUrl();
	if (url.isEmpty()) return;
	QDesktopServices::openUrl(QUrl(url));
}

void BrowserWindow::showAbout() {
#ifdef ABOUT_DIALOG
	About d(this);
	d.exec();
#else
	QMessageBox::about(this, tr("About..."),
		tr("YouTube Browser for SMPlayer") +
		"<p>&copy; 2015-2026 Ricardo Villalba &lt;ricardo@smplayer.info&gt;");
#endif
}

#ifdef USE_CONFIG_DIALOG
void BrowserWindow::showConfigDialog() {
	ConfigDialog d(this);

#ifdef USE_PLAYERS
	d.setPlayers(m_players.allPlayers());
	d.setDefaultPlayers(m_players.defaultPlayers());
#endif
#ifdef FONT_CHANGE
	d.setDefaultFont(qApp->font());
#endif
#ifdef STYLE_SWITCHING
	d.setStyle(qApp->style()->objectName());
#endif

	if (d.exec() == QDialog::Accepted) {
#ifdef USE_PLAYERS
		m_players.setAllPlayers(d.players());
#endif
#ifdef FONT_CHANGE
		QFont new_font = d.defaultFont();
		if (qApp->font() != new_font) qApp->setFont(new_font);
#endif
#ifdef STYLE_SWITCHING
		setStyle(d.style());
#endif
		updatePlaybackActions();
	}
}
#endif

void BrowserWindow::saveConfig() {
	qDebug() << "BrowserWindow::saveConfig";

	m_settings->beginGroup("window");
	m_settings->setValue("size", size());
	m_settings->setValue("pos", pos());
	m_settings->setValue("font", qApp->font().toString());
#ifdef STYLE_SWITCHING
	m_settings->setValue("style", qApp->style()->objectName());
#endif
	m_settings->endGroup();

	m_settings->beginGroup("view");
	m_settings->setValue("toolbar", m_toggleToolbarAct->isChecked());
	m_settings->setValue("statusbar", m_toggleStatusbarAct->isChecked());
	m_settings->endGroup();

	m_settings->beginGroup("General");
	m_settings->endGroup();

#ifdef USE_PLAYERS
	m_players.save(m_settings);
#endif
}

void BrowserWindow::loadConfig() {
	qDebug() << "BrowserWindow::loadConfig";

	m_settings->beginGroup("window");
	resize(m_settings->value("size", QSize(780, 640)).toSize());
	move(m_settings->value("pos", pos()).toPoint());
	QFont font;
	QString current_font = qApp->font().toString();
	font.fromString(m_settings->value("font", current_font).toString());
	qApp->setFont(font);
#ifdef STYLE_SWITCHING
	setStyle(m_settings->value("style", "").toString());
#endif
	m_settings->endGroup();

	if (!DesktopInfo::isInsideScreen(this)) {
		move(DesktopInfo::topLeftPrimaryScreen());
		qWarning("BrowserWindow::loadConfig: window is outside of the screen, moved to 0x0");
	}

	m_settings->beginGroup("view");
	m_toggleToolbarAct->setChecked(m_settings->value("toolbar", true).toBool());
	m_toggleStatusbarAct->setChecked(m_settings->value("statusbar", true).toBool());
	m_settings->endGroup();

	m_settings->beginGroup("General");
	m_settings->endGroup();

#ifdef USE_PLAYERS
	m_players.load(m_settings);
#endif
}

#ifdef STYLE_SWITCHING
void BrowserWindow::setStyle(QString style) {
	if (style.isEmpty()) style = m_defaultStyle;
	QString current_style = qApp->style()->objectName();
	if (!style.isEmpty() && style != current_style) {
		qApp->setStyle(style);
	}
}
#endif

#include "moc_browserwindow.cpp"
