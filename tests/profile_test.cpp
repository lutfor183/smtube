#include <QCoreApplication>
#include <QDateTime>
#include <QDebug>
#include <QTemporaryDir>
#include <QFileInfo>

#include "../src/userprofile.h"

static int failures = 0;

#define CHECK(cond, msg) do { \
	if (!(cond)) { qCritical() << "FAIL:" << msg; failures++; } \
	else { qInfo() << "ok:" << msg; } \
} while (0)

static YouTubeItem video(const QString & id, const QString & title) {
	YouTubeItem item;
	item.kind = YouTubeItem::Video;
	item.videoId = id;
	item.title = title;
	item.channel = "Channel";
	item.duration = "1:00";
	item.thumbnailUrl = "https://i.ytimg.com/vi/" + id + "/hqdefault.jpg";
	return item;
}

int main(int argc, char ** argv) {
	QCoreApplication app(argc, argv);
	QTemporaryDir dir;
	CHECK(dir.isValid(), "temporary dir");
	QString path = dir.path() + "/profile.json";

	UserProfile profile(path);
	CHECK(profile.homeItems().isEmpty(), "empty profile has no home items");
	CHECK(!profile.needsRefresh(QDateTime::currentSecsSinceEpoch()), "empty profile does not refresh");

	profile.recordSearch("cricket");
	profile.recordSearch("music");
	profile.recordSearch("cricket");
	CHECK(profile.recentSearches() == (QStringList() << "cricket" << "music"), "searches are unique and most recent first");
	CHECK(profile.topInterest() == "cricket", "top interest");
	CHECK(profile.suggestQueries("cri") == (QStringList() << "cricket"), "local suggestions");

	profile.recordPlayed(video("aaaaaaaaaaa", "Cricket A"));
	profile.recordPlayed(video("ccccccccccc", "Music C"));

	QList<YouTubeItem> cricket_items;
	cricket_items << video("aaaaaaaaaaa", "Cricket A")
	              << video("bbbbbbbbbbb", "Cricket B");
	QList<YouTubeItem> music_items;
	music_items << video("bbbbbbbbbbb", "Cricket B")
	            << video("ccccccccccc", "Music C");
	profile.recordResults("cricket", cricket_items);
	profile.recordResults("music", music_items);

	qint64 now = QDateTime::currentSecsSinceEpoch();
	CHECK(!profile.needsRefresh(now), "fresh home cache is not refreshed");
	CHECK(profile.needsRefresh(now + UserProfile::kHomeTtlSeconds + 1), "stale home cache is refreshed");
	profile.markRefreshAttempt(now + UserProfile::kHomeTtlSeconds + 2);
	CHECK(!profile.needsRefresh(now + UserProfile::kHomeTtlSeconds + 3), "failed refresh is backed off");
	CHECK(profile.needsRefresh(now + UserProfile::kHomeTtlSeconds + UserProfile::kRefreshRetrySeconds + 3), "refresh retry after backoff");

	QList<YouTubeItem> home = profile.homeItems();
	CHECK(home.count() == 3, "home items are deduplicated");
	CHECK(home.at(0).title == "Music C" && home.at(0).reason.contains("Recently played"), "most recent played item first");
	CHECK(home.at(1).title == "Cricket A" && home.at(1).reason.contains("Recently played"), "second played item");
	CHECK(home.at(2).title == "Cricket B" && home.at(2).reason.contains("cricket"), "search section item with reason");

	CHECK(profile.save(), "save profile");
	CHECK(QFileInfo(path).size() > 0, "profile file written");

	UserProfile loaded(path);
	CHECK(loaded.load(), "load profile");
	CHECK(loaded.recentSearches() == profile.recentSearches(), "searches survive reload");
	CHECK(loaded.topInterest() == "cricket", "top interest survives reload");
	QList<YouTubeItem> loaded_home = loaded.homeItems();
	CHECK(loaded_home.count() == 3, "home items survive reload");
	CHECK(loaded_home.at(0).videoId == "ccccccccccc", "played order survives reload");
	CHECK(loaded_home.at(2).reason.contains("cricket"), "home reasons survive reload");

	if (failures) {
		qCritical() << failures << "profile test(s) failed";
		return 1;
	}
	qInfo() << "All profile tests passed";
	return 0;
}
