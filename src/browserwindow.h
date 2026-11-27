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

#ifndef BROWSERWINDOW_H
#define BROWSERWINDOW_H

#include <QMainWindow>
#include <QList>
#include <QUrl>

#include "youtubeitem.h"

#ifdef USE_PLAYERS
#include "players.h"
#else
#include "hcplayer.h"
#endif

class QAction;
class QCompleter;
class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QPushButton;
class QSettings;
class QStringListModel;
class QTimer;
class QToolBar;
class QToolButton;
class QEvent;

class ThumbnailCache;
class UserProfile;
class VideoListDelegate;
class YouTubeClient;

class BrowserWindow : public QMainWindow
{
	Q_OBJECT

public:
	BrowserWindow(const QString & config_dir, QWidget * parent = 0, Qt::WindowFlags flags = QFlag(0));
	~BrowserWindow();

public slots:
	void loadUrl(const QUrl & url);
	void loadHomePage() { showHome(); }
	void search(const QString & term);

protected slots:
	void executeSearch();
	void onSearchTextEdited(const QString & text);
	void onSuggestionsReady(const QString & query, const QStringList & suggestions);
	void onSuggestionActivated(const QString & text);

	void onPageReady(int kind, const YouTubePage & page, bool append);
	void onRequestFailed(int kind, const QString & error, bool append);

	void onItemActivated(QListWidgetItem * item);
	void onScrollChanged(int value);
	void showContextMenu(const QPoint & pos);

	void playSelected();
	void playSelectedWithList();
	void playAll();
	void showRelated();
	void startMix();
	void openPlaylistItem();

	void loadMore();
	void goBack();
	void reload();
	void copyLink();
	void openInBrowser();

	void focusSearch();
	void showConfigDialog();
	void showAbout();

protected:
	bool eventFilter(QObject * object, QEvent * event);
	void resizeEvent(QResizeEvent * event);

	enum ViewMode {
		HomeView,
		SearchView,
		PlaylistView,
		MixView,
		RelatedView
	};

	struct ViewState {
		ViewState() : mode(HomeView), playlistMix(false) {}
		ViewMode mode;
		QString query;
		QString title;
		QString playlistId;
		QString baseVideoId;
		QString continuation;
		QList<YouTubeItem> items;
		bool playlistMix;
	};

	void setupUi();
	void setupMenus();

	void saveConfig();
	void loadConfig();

	void showHome();
	void startSearch(const QString & query);
	void refreshHome(bool force = false);
	void openPlaylist(const QString & playlistId, const QString & seedVideoId = QString(), bool push_history = true);
	void openRelated(const QString & videoId);
	void showView(const ViewState & view, bool push_history);

	void applyView();
	void clearItems();
	void appendItems(const QList<YouTubeItem> & items);
	void addItem(const YouTubeItem & item);
	void updateHeader();
	void updateContinuationButton();
	void updatePlaybackActions();
	void setLoading(bool loading, const QString & message = QString());
	void loadVisibleThumbnails();

	void playItem(const YouTubeItem & item, bool with_list);
	void playUrl(const QString & url);
	void playQueue(int start_index);
	QString writeQueuePlaylist(int start_index);
	void openWith(int player_id, const QUrl & url);
	void openWith(const QString & player, const QUrl & url);

#ifdef STYLE_SWITCHING
	void setStyle(QString style);
#endif

	YouTubeItem selectedItem() const;
	QString currentPageUrl() const;

	YouTubeClient * m_client;
	UserProfile * m_profile;
	ThumbnailCache * m_thumbnails;
	VideoListDelegate * m_delegate;

	QToolBar * m_toolbar;
	QLineEdit * m_search;
	QCompleter * m_completer;
	QStringListModel * m_suggestModel;
	QTimer * m_suggestTimer;
	QString m_suggestQuery;

	QLabel * m_header;
	QLabel * m_details;
	QListWidget * m_list;
	QPushButton * m_moreButton;

	QAction * m_homeAction;
	QAction * m_backAction;
	QAction * m_reloadAction;
	QAction * m_playAction;
	QAction * m_playWithListAction;
	QAction * m_playAllAction;
	QAction * m_relatedAction;
	QAction * m_mixAction;
	QAction * m_copyAction;
	QAction * m_browserAction;
	QAction * m_toggleToolbarAct;
	QAction * m_toggleStatusbarAct;

	QSettings * m_settings;
	QString m_home_query;
	ViewState m_view;
	QList<ViewState> m_history;
	bool m_loading;
	bool m_suppressReturn;
	bool m_home_refreshing;

#ifdef USE_PLAYERS
	Players m_players;
#endif
#ifdef STYLE_SWITCHING
	QString m_defaultStyle;
#endif
};

#endif
