#include <QAbstractItemModel>
#include <QApplication>
#include <QCompleter>
#include <QDir>
#include <QElapsedTimer>
#include <QKeyEvent>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMetaObject>
#include <QPushButton>
#include <QSet>
#include <QTextStream>
#include <QToolBar>
#include <QThread>
#include <QTimer>

#include "../src/browserwindow.h"
#include "../src/videolistdelegate.h"

static bool waitUntil(const std::function<bool()> & predicate, int timeout_ms) {
	QElapsedTimer timer;
	timer.start();
	while (timer.elapsed() < timeout_ms) {
		if (predicate()) return true;
		QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
		QThread::msleep(20);
	}
	return predicate();
}

static qint64 logSize(const QString & path) {
	QFileInfo info(path);
	return info.exists() ? info.size() : 0;
}

static QStringList m3uUrls(const QString & path) {
	QStringList urls;
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) return urls;
	QTextStream in(&file);
	while (!in.atEnd()) {
		QString line = in.readLine().trimmed();
		if (!line.isEmpty() && !line.startsWith('#')) urls << line;
	}
	return urls;
}

static QString readLog(const QString & path) {
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly)) return QString();
	return QString::fromUtf8(file.readAll());
}

static qint64 rssKb() {
	QFile file("/proc/self/statm");
	if (!file.open(QIODevice::ReadOnly)) return 0;
	QList<QByteArray> fields = file.readAll().split(' ');
	if (fields.count() < 2) return 0;
	return fields.at(1).toLongLong() * 4096 / 1024;
}

static QString summarize(QListWidget * list) {
	if (!list || list->count() == 0) return "empty";
	QString first = list->item(0)->data(VideoListDelegate::TitleRole).toString();
	return QString("%1 items; first=%2").arg(list->count()).arg(first.left(60));
}

int main(int argc, char ** argv) {
	QApplication app(argc, argv);
	QTextStream out(stdout);
	int failures = 0;

	QString config = QDir::tempPath() + "/smtube-gui-test-" + QString::number(QCoreApplication::applicationPid());
	QDir().mkpath(config);

	BrowserWindow window(config);
	window.resize(900, 700);
	window.show();
	QCoreApplication::processEvents();

	QListWidget * list = window.findChild<QListWidget *>("resultsList");
	QLabel * header = window.findChild<QLabel *>("headerLabel");
	QLineEdit * search = window.findChild<QLineEdit *>("searchEdit");
	QPushButton * more = window.findChild<QPushButton *>("loadMoreButton");
	QCompleter * completer = window.findChild<QCompleter *>();
	const QString player_log = QString::fromLocal8Bit(qgetenv("SMTUBE_PLAYER_LOG"));
	const QString screenshot_path = QString::fromLocal8Bit(qgetenv("SMTUBE_SCREENSHOT"));

	if (!list || !header || !search || !more || !completer) {
		out << "FAIL: UI widgets not found\n";
		return 2;
	}

	out << "home header: " << header->text() << "\n";
	QToolBar * toolbar = window.findChild<QToolBar *>("navigationToolbar");
	out << "window=" << window.width() << "x" << window.height()
	    << " search=" << search->width() << "x" << search->height()
	    << " list=" << list->width() << "x" << list->height();
	if (toolbar) out << " toolbar=" << toolbar->width() << "x" << toolbar->height();
	out << "\n";
	if (search->width() < 200 || list->height() < 200) {
		out << "FAIL: unexpected widget geometry\n";
		failures++;
	}

	out << "== autocomplete ==\n";
	search->setFocus();
	search->setText("cric");
	QMetaObject::invokeMethod(&window, "onSearchTextEdited", Qt::DirectConnection,
	                          Q_ARG(QString, QString("cric")));
	bool got_suggestions = waitUntil([&]() { return completer->model()->rowCount() > 0; }, 20000);
	out << "suggestion rows: " << completer->model()->rowCount() << "\n";
	if (got_suggestions) {
		for (int i = 0; i < qMin(5, completer->model()->rowCount()); i++) {
			out << "  " << completer->model()->index(i, 0).data().toString() << "\n";
		}
	} else {
		out << "FAIL: no autocomplete suggestions\n";
		failures++;
	}

	if (completer->popup() && completer->popup()->isVisible()) {
		QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
		QApplication::sendEvent(search, &escape);
		bool closed = waitUntil([&]() { return !completer->popup()->isVisible(); }, 2000);
		out << "escape closes suggestions: " << closed << "\n";
		if (!closed) failures++;
	} else {
		out << "suggestion popup was not visible for the Escape check\n";
	}

	out << "== search ==\n";
	QElapsedTimer search_timer;
	search_timer.start();
	window.search("cricket");
	bool got_search = waitUntil([&]() { return list->count() > 0; }, 30000);
	out << "search latency: " << search_timer.elapsed() << " ms\n";
	out << "search: " << summarize(list) << " | " << header->text() << "\n";
	if (!got_search) failures++;
	int search_count = list->count();

	if (!player_log.isEmpty()) {
		if (!screenshot_path.isEmpty()) {
		window.grab().save(screenshot_path + "-search.png");
	}

	search->setFocus();
	QKeyEvent down(QEvent::KeyPress, Qt::Key_Down, Qt::NoModifier);
	QApplication::sendEvent(search, &down);
	bool list_focused = waitUntil([&]() { return list->hasFocus(); }, 2000);
	out << "down moves focus to results: " << list_focused << "\n";
	if (!list_focused) failures++;

	out << "== individual playback command ==\n";
		qint64 before = logSize(player_log);
		list->setCurrentRow(0);
		QMetaObject::invokeMethod(&window, "playSelected", Qt::DirectConnection);
		waitUntil([&]() { return logSize(player_log) > before; }, 5000);
		QString args = readLog(player_log).mid(int(before));
		out << "player args: " << args.trimmed() << "\n";
		if (!args.contains("watch?v=")) {
			out << "FAIL: player did not receive a video URL\n";
			failures++;
		}
	}

	if (more->isVisible() && more->isEnabled()) {
		out << "== search pagination ==\n";
		more->click();
		bool got_more = waitUntil([&]() { return list->count() > search_count; }, 30000);
		out << "search after load more: " << summarize(list) << "\n";
		if (!got_more) failures++;
	}

	out << "== non-English search ==\n";
	window.search(QString::fromUtf8("বাংলা গান"));
	bool got_bangla = waitUntil([&]() { return list->count() > 0; }, 30000);
	out << "bangla: " << summarize(list) << "\n";
	if (!got_bangla) failures++;

	out << "== playlist ==\n";
	window.loadUrl(QUrl("https://www.youtube.com/playlist?list=PLMC9KNkIncKtPzgY-5rmhvj7fax8fdxoj"));
	bool got_playlist = waitUntil([&]() { return list->count() > 0; }, 30000);
	out << "playlist: " << summarize(list) << " | " << header->text() << "\n";
	if (!got_playlist) failures++;
	if (got_playlist) {
		QString duration = list->item(0)->data(VideoListDelegate::DurationRole).toString();
		QString channel = list->item(0)->data(VideoListDelegate::ChannelRole).toString();
		out << "  channel=" << channel << " duration=" << duration << "\n";
		if (channel.isEmpty()) failures++;
	}
	if (!screenshot_path.isEmpty()) {
		window.grab().save(screenshot_path + "-playlist.png");
	}

	if (more->isVisible() && more->isEnabled()) {
		out << "== playlist pagination ==\n";
		int before = list->count();
		more->click();
		bool playlist_more = waitUntil([&]() { return list->count() > before; }, 30000);
		out << "playlist after load more: " << summarize(list) << "\n";
		if (!playlist_more) failures++;
	}

	if (!player_log.isEmpty()) {
		out << "== playlist playback queue ==\n";
		qint64 before = logSize(player_log);
		QMetaObject::invokeMethod(&window, "playAll", Qt::DirectConnection);
		waitUntil([&]() { return logSize(player_log) > before; }, 5000);
		QString queue_path = readLog(player_log).mid(int(before)).trimmed();
		out << "queue file: " << queue_path << "\n";
		QStringList urls = m3uUrls(queue_path);
		out << "queue entries: " << urls.count() << " of " << list->count() << "\n";
		if (urls.count() != list->count()) {
			out << "FAIL: playlist queue does not contain every loaded entry\n";
			failures++;
		} else if (!urls.isEmpty()) {
			QString first_id = list->item(0)->data(VideoListDelegate::VideoIdRole).toString();
			QString last_id = list->item(list->count() - 1)->data(VideoListDelegate::VideoIdRole).toString();
			if (!urls.first().contains(first_id) || !urls.last().contains(last_id)) {
				out << "FAIL: playlist queue order changed\n";
				failures++;
			}
		}
	}

	out << "== mix ==\n";
	window.loadUrl(QUrl("https://www.youtube.com/watch?v=dQw4w9WgXcQ&list=RDdQw4w9WgXcQ"));
	bool got_mix = waitUntil([&]() { return list->count() >= 20; }, 30000);
	out << "mix: " << summarize(list) << " | " << header->text() << "\n";
	if (!got_mix) failures++;
	int mix_count = list->count();
	if (got_mix) {
		QSet<QString> ids;
		for (int i = 0; i < list->count(); i++) ids.insert(list->item(i)->data(VideoListDelegate::VideoIdRole).toString());
		out << "  unique ids: " << ids.size() << "\n";
		if (ids.size() != list->count()) failures++;

		if (more->isVisible() && more->isEnabled()) {
			out << "== mix extension ==\n";
			more->click();
			bool extended = waitUntil([&]() { return list->count() > mix_count; }, 30000);
			out << "mix after more: " << summarize(list) << "\n";
			if (!extended) failures++;
			QSet<QString> ids2;
			for (int i = 0; i < list->count(); i++) ids2.insert(list->item(i)->data(VideoListDelegate::VideoIdRole).toString());
			if (ids2.size() != list->count()) {
				out << "FAIL: duplicate mix entries after extension\n";
				failures++;
			}
		}
	}

	if (!player_log.isEmpty()) {
		out << "== mix playback queue ==\n";
		qint64 before = logSize(player_log);
		QMetaObject::invokeMethod(&window, "playAll", Qt::DirectConnection);
		waitUntil([&]() { return logSize(player_log) > before; }, 5000);
		QString queue_path = readLog(player_log).mid(int(before)).trimmed();
		out << "queue file: " << queue_path << "\n";
		QStringList urls = m3uUrls(queue_path);
		out << "queue entries: " << urls.count() << " of " << list->count() << "\n";
		if (urls.count() != list->count()) {
			out << "FAIL: Mix queue does not contain every displayed entry\n";
			failures++;
		} else if (!urls.isEmpty()) {
			QString first_id = list->item(0)->data(VideoListDelegate::VideoIdRole).toString();
			QString last_id = list->item(list->count() - 1)->data(VideoListDelegate::VideoIdRole).toString();
			if (!urls.first().contains(first_id) || !urls.last().contains(last_id)) {
				out << "FAIL: Mix queue order changed\n";
				failures++;
			}
		}

		out << "== play from selected Mix entry ==\n";
		if (list->count() > 5) {
			int start = 5;
			QString expected_id = list->item(start)->data(VideoListDelegate::VideoIdRole).toString();
			before = logSize(player_log);
			list->setCurrentRow(start);
			QMetaObject::invokeMethod(&window, "playSelectedWithList", Qt::DirectConnection);
			waitUntil([&]() { return logSize(player_log) > before; }, 5000);
			QString tail_path = readLog(player_log).mid(int(before)).trimmed();
			QStringList tail = m3uUrls(tail_path);
			out << "queue from row " << start << ": " << tail.count() << " entries\n";
			if (tail.count() != list->count() - start || tail.isEmpty() ||
			    !tail.first().contains(expected_id)) {
				out << "FAIL: play-from-here queue is wrong\n";
				failures++;
			}
		}

		out << "== individual playlist entry command ==\n";
		if (list->count() > 3) {
			before = logSize(player_log);
			list->setCurrentRow(3);
			QMetaObject::invokeMethod(&window, "playSelected", Qt::DirectConnection);
			waitUntil([&]() { return logSize(player_log) > before; }, 5000);
			QString args = readLog(player_log).mid(int(before));
			out << "player args: " << args.trimmed() << "\n";
			if (!args.contains("watch?v=") || args.contains("list=")) {
				out << "FAIL: individual entry did not receive a plain video URL\n";
				failures++;
			}
		}
	}

	if (!player_log.isEmpty()) {
		out << "== youtu.be and Shorts URL recognition ==\n";
		const char * urls[] = {
			"https://youtu.be/dQw4w9WgXcQ",
			"https://www.youtube.com/shorts/dQw4w9WgXcQ"
		};
		for (int i = 0; i < 2; i++) {
			qint64 before = logSize(player_log);
			window.loadUrl(QUrl(QString::fromLatin1(urls[i])));
			waitUntil([&]() { return logSize(player_log) > before; }, 5000);
			QString args = readLog(player_log).mid(int(before));
			out << urls[i] << " -> " << args.trimmed() << "\n";
			if (!args.contains("watch?v=dQw4w9WgXcQ")) {
				out << "FAIL: URL was not normalized to a watch URL\n";
				failures++;
			}
		}
	}

	out << "== related ==\n";
	list->setCurrentRow(0);
	QMetaObject::invokeMethod(&window, "showRelated", Qt::DirectConnection);
	bool got_related = waitUntil([&]() { return list->count() > 0 && header->text() == "Related videos"; }, 30000);
	out << "related: " << summarize(list) << " | " << header->text() << "\n";
	if (!got_related) failures++;

	out << "== back navigation ==\n";
	QMetaObject::invokeMethod(&window, "goBack", Qt::DirectConnection);
	bool went_back = waitUntil([&]() { return list->count() >= 20 && header->text().contains("Mix", Qt::CaseInsensitive); }, 5000);
	out << "after back: " << summarize(list) << " | " << header->text() << "\n";
	if (!went_back) failures++;

	out << "== personalized home ==\n";
	QElapsedTimer home_timer;
	home_timer.start();
	window.loadHomePage();
	bool got_home = waitUntil([&]() { return header->text() == "For you" && list->count() > 0; }, 5000);
	out << "home: " << summarize(list) << " | " << header->text()
	    << " | " << home_timer.elapsed() << " ms\n";
	if (!got_home) failures++;
	bool has_reason = false;
	for (int i = 0; i < list->count(); i++) {
		QString meta = list->item(i)->data(VideoListDelegate::MetaRole).toString();
		if (meta.contains("Because you searched") || meta.contains("Recently played")) {
			has_reason = true;
			break;
		}
	}
	if (!has_reason) {
		out << "FAIL: home items have no personalization reason\n";
		failures++;
	}

	out << "== repeated searches / memory ==\n";
	qint64 rss_before = rssKb();
	const char * queries[] = { "music", "cricket highlights", "news", "guitar", "cooking", "music" };
	for (int i = 0; i < 6; i++) {
		window.search(QString::fromUtf8(queries[i]));
		waitUntil([&]() { return list->count() > 0; }, 30000);
	}
	QCoreApplication::processEvents();
	qint64 rss_after = rssKb();
	out << "rss before=" << rss_before << " kB after=" << rss_after
	    << " kB delta=" << (rss_after - rss_before) << " kB\n";
	if (rss_after - rss_before > 64 * 1024) {
		out << "FAIL: memory grew more than 64 MB during repeated searches\n";
		failures++;
	}

	window.close();
	QDir(config).removeRecursively();

	if (failures) {
		out << "FAILURES: " << failures << "\n";
		return 1;
	}
	out << "All GUI integration checks passed\n";
	return 0;
}
