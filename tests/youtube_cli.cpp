#include <QCoreApplication>
#include <QDebug>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QNetworkProxy>
#include <QSet>
#include <QTextStream>

#include "../src/youtubeclient.h"

struct Result {
	YouTubePage page;
	QString error;
	bool ok;
	Result() : ok(false) {}
};

static Result waitForPage(YouTubeClient * client, const std::function<void()> & request) {
	Result result;
	QEventLoop loop;
	QMetaObject::Connection ready = QObject::connect(client, &YouTubeClient::pageReady,
		[&](int, const YouTubePage & page, bool) {
			result.page = page;
			result.ok = true;
			loop.quit();
		});
	QMetaObject::Connection failed = QObject::connect(client, &YouTubeClient::requestFailed,
		[&](int, const QString & error, bool) {
			result.error = error;
			loop.quit();
		});
	request();
	loop.exec();
	QObject::disconnect(ready);
	QObject::disconnect(failed);
	return result;
}

static QStringList waitForSuggestions(YouTubeClient * client, const QString & query) {
	QStringList result;
	QEventLoop loop;
	QMetaObject::Connection c = QObject::connect(client, &YouTubeClient::suggestionsReady,
		[&](const QString &, const QStringList & suggestions) {
			result = suggestions;
			loop.quit();
		});
	client->suggest(query);
	loop.exec();
	QObject::disconnect(c);
	return result;
}

int main(int argc, char ** argv) {
	QCoreApplication app(argc, argv);
	QTextStream out(stdout);

	QStringList arguments = app.arguments();
	if (arguments.contains("--failure")) {
		int index = arguments.indexOf("--failure");
		int port = index + 1 < arguments.count() ? arguments.at(index + 1).toInt() : 9;
		QString kind = index + 2 < arguments.count() ? arguments.at(index + 2) : "network";
		QNetworkProxy proxy(QNetworkProxy::HttpProxy, "127.0.0.1", port);
		QNetworkProxy::setApplicationProxy(proxy);
		YouTubeClient client;
		QElapsedTimer timer;
		timer.start();
		Result result = waitForPage(&client, [&]() { client.search("cricket"); });
		out << "failure kind=" << kind << " port=" << port << " elapsed=" << timer.elapsed()
		    << "ms error=" << result.error << "\n";
		if (result.error.isEmpty()) {
			out << "FAIL: expected a request failure\n";
			return 1;
		}
		if (kind == "timeout" && !result.error.contains("timed out", Qt::CaseInsensitive)) {
			out << "FAIL: expected a timeout message\n";
			return 1;
		}
		if (kind == "network" && !result.error.contains("Network error", Qt::CaseInsensitive)) {
			out << "FAIL: expected a network error message\n";
			return 1;
		}
		return 0;
	}

	YouTubeClient client;
	int failures = 0;

	out << "== suggestions ==\n";
	QStringList suggestions = waitForSuggestions(&client, "cric");
	out << "cric -> " << suggestions.mid(0, 6).join(" | ") << "\n";
	if (suggestions.isEmpty()) { out << "FAIL: no suggestions\n"; failures++; }

	out << "== search ==\n";
	QElapsedTimer search_timer;
	search_timer.start();
	Result search = waitForPage(&client, [&]() { client.search("cricket"); });
	out << "search latency: " << search_timer.elapsed() << " ms\n";
	out << "cricket -> " << search.page.items.count() << " items, continuation="
	    << (!search.page.continuation.isEmpty()) << ", error=" << search.error << "\n";
	if (!search.ok || search.page.items.isEmpty()) failures++;
	for (int i = 0; i < qMin(3, search.page.items.count()); i++) {
		const YouTubeItem & item = search.page.items.at(i);
		out << "  " << item.videoId << " | " << item.title.left(70) << " | " << item.channel
		    << " | " << item.duration << " | " << item.views << " | " << item.published << "\n";
	}

	if (!search.page.continuation.isEmpty()) {
		out << "== search continuation ==\n";
		Result more = waitForPage(&client, [&]() { client.search("cricket", search.page.continuation, true); });
		out << "more -> " << more.page.items.count() << " items, error=" << more.error << "\n";
		if (!more.ok || more.page.items.isEmpty()) failures++;
	}

	out << "== non-English search ==\n";
	Result bangla = waitForPage(&client, [&]() { client.search(QString::fromUtf8("বাংলা গান")); });
	out << "bangla -> " << bangla.page.items.count() << " items, error=" << bangla.error << "\n";
	if (!bangla.ok || bangla.page.items.isEmpty()) failures++;

	out << "== playlist ==\n";
	const QString playlist_id = "PLMC9KNkIncKtPzgY-5rmhvj7fax8fdxoj";
	QElapsedTimer playlist_timer;
	playlist_timer.start();
	Result playlist = waitForPage(&client, [&]() { client.loadPlaylist(playlist_id); });
	out << "playlist latency: " << playlist_timer.elapsed() << " ms\n";
	out << "playlist -> " << playlist.page.items.count() << " items, title=" << playlist.page.title
	    << ", continuation=" << (!playlist.page.continuation.isEmpty())
	    << ", error=" << playlist.error << "\n";
	if (!playlist.ok || playlist.page.items.isEmpty()) failures++;
	if (playlist.page.items.count() >= 2) {
		out << "  first: " << playlist.page.items.at(0).videoId << " | " << playlist.page.items.at(0).title.left(60) << "\n";
		out << "  last:  " << playlist.page.items.last().videoId << " | " << playlist.page.items.last().title.left(60) << "\n";
	}
	if (!playlist.page.continuation.isEmpty()) {
		Result more = waitForPage(&client, [&]() {
			client.loadPlaylist(playlist_id, playlist.page.continuation, true);
		});
		out << "playlist continuation -> " << more.page.items.count() << " items, error=" << more.error << "\n";
		if (!more.ok || more.page.items.isEmpty()) failures++;
	}

	out << "== mix ==\n";
	const QString seed = "dQw4w9WgXcQ";
	const QString mix_id = "RD" + seed;
	Result mix = waitForPage(&client, [&]() { client.loadMix(mix_id, seed, false); });
	out << "mix -> " << mix.page.items.count() << " items, error=" << mix.error << "\n";
	if (!mix.ok || mix.page.items.isEmpty()) failures++;
	QSet<QString> known;
	for (int i = 0; i < mix.page.items.count(); i++) known.insert(mix.page.items.at(i).videoId);
	if (!mix.page.items.isEmpty()) {
		QString last_id = mix.page.items.last().videoId;
		Result more = waitForPage(&client, [&]() { client.loadMix(mix_id, last_id, true); });
		int fresh = 0;
		for (int i = 0; i < more.page.items.count(); i++) {
			if (!known.contains(more.page.items.at(i).videoId)) fresh++;
		}
		out << "mix continuation -> " << more.page.items.count() << " queue entries, "
		    << fresh << " new, error=" << more.error << "\n";
		if (!more.ok || fresh == 0) failures++;
	}

	out << "== related ==\n";
	Result related = waitForPage(&client, [&]() { client.loadRelated(seed); });
	int unique_related = 0;
	QSet<QString> related_ids;
	for (int i = 0; i < related.page.items.count(); i++) related_ids.insert(related.page.items.at(i).videoId);
	unique_related = related_ids.size();
	out << "related -> " << related.page.items.count() << " items (" << unique_related
	    << " unique), continuation=" << (!related.page.continuation.isEmpty())
	    << ", error=" << related.error << "\n";
	if (!related.ok || unique_related == 0) failures++;
	if (!related.page.continuation.isEmpty()) {
		Result more_related = waitForPage(&client, [&]() {
			client.loadRelated(seed, related.page.continuation, true);
		});
		out << "related continuation -> " << more_related.page.items.count()
		    << " items, error=" << more_related.error << "\n";
		if (!more_related.ok || more_related.page.items.isEmpty()) failures++;
	}

	if (failures) {
		out << "FAILURES: " << failures << "\n";
		return 1;
	}
	out << "All network checks passed\n";
	return 0;
}
