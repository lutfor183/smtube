#include <QCoreApplication>
#include <QDebug>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include "../src/youtubeparser.h"
#include "../src/youtubeurl.h"

static int failures = 0;

#define CHECK(cond, msg) do { \
	if (!(cond)) { qCritical() << "FAIL:" << msg; failures++; } \
	else { qInfo() << "ok:" << msg; } \
} while (0)

static QJsonObject videoRenderer(const QString & id, const QString & title, const QString & channel,
                                 const QString & duration, const QString & views,
                                 const QString & published) {
	QJsonObject title_obj;
	title_obj.insert("runs", QJsonArray() << QJsonObject{{"text", title}});
	QJsonObject length; length.insert("simpleText", duration);
	QJsonObject view_count; view_count.insert("simpleText", views);
	QJsonObject published_obj; published_obj.insert("simpleText", published);
	QJsonObject owner;
	owner.insert("runs", QJsonArray() << QJsonObject{{"text", channel}});
	QJsonObject thumb;
	thumb.insert("thumbnails", QJsonArray()
	             << QJsonObject{{"url", "https://i.ytimg.com/vi/" + id + "/hqdefault.jpg"},
	                            {"width", 480}, {"height", 270}});
	QJsonObject renderer;
	renderer.insert("videoId", id);
	renderer.insert("title", title_obj);
	renderer.insert("ownerText", owner);
	renderer.insert("lengthText", length);
	renderer.insert("viewCountText", view_count);
	renderer.insert("publishedTimeText", published_obj);
	renderer.insert("thumbnail", thumb);
	return renderer;
}

static QJsonObject lockup(const QString & id, const QString & title, const QString & channel,
                          const QString & duration) {
	QJsonObject badge; badge.insert("text", duration);
	QJsonObject overlay; overlay.insert("thumbnailBadgeViewModel", badge);
	QJsonObject bottom; bottom.insert("badges", QJsonArray() << QJsonObject{{"thumbnailBadgeViewModel", badge}});
	QJsonObject image; image.insert("sources", QJsonArray()
	              << QJsonObject{{"url", "https://i.ytimg.com/vi/" + id + "/hqdefault.jpg"},
	                             {"width", 336}, {"height", 188}});
	QJsonObject thumbnail_vm; thumbnail_vm.insert("image", image);
	thumbnail_vm.insert("overlays", QJsonArray() << QJsonObject{{"thumbnailBottomOverlayViewModel", bottom}});
	QJsonObject content_image; content_image.insert("thumbnailViewModel", thumbnail_vm);

	QJsonObject title_obj; title_obj.insert("content", title);
	QJsonObject metadata_vm;
	metadata_vm.insert("title", title_obj);
	QJsonObject part1; part1.insert("text", QJsonObject{{"content", channel}});
	QJsonObject part2; part2.insert("text", QJsonObject{{"content", "1.2M views"}});
	QJsonObject part3; part3.insert("text", QJsonObject{{"content", "2 days ago"}});
	QJsonObject row1; row1.insert("metadataParts", QJsonArray() << part1);
	QJsonObject row2; row2.insert("metadataParts", QJsonArray() << part2 << part3);
	QJsonObject content_meta; content_meta.insert("metadataRows", QJsonArray() << row1 << row2);
	QJsonObject inner; inner.insert("contentMetadataViewModel", content_meta);
	metadata_vm.insert("metadata", inner);
	QJsonObject metadata; metadata.insert("lockupMetadataViewModel", metadata_vm);

	QJsonObject renderer;
	renderer.insert("contentId", id);
	renderer.insert("contentType", "LOCKUP_CONTENT_TYPE_VIDEO");
	renderer.insert("contentImage", content_image);
	renderer.insert("metadata", metadata);
	return renderer;
}

static QJsonObject continuation(const QString & token, const QString & request) {
	QJsonObject cmd;
	cmd.insert("token", token);
	cmd.insert("request", request);
	QJsonObject endpoint; endpoint.insert("continuationCommand", cmd);
	QJsonObject item; item.insert("continuationEndpoint", endpoint);
	QJsonObject renderer; renderer.insert("continuationItemRenderer", item);
	return renderer;
}

static void testUrls() {
	YouTubeUrl u;
	u = YouTubeUrl::parse("https://www.youtube.com/watch?v=dQw4w9WgXcQ");
	CHECK(u.type == YouTubeUrl::Video && u.videoId == "dQw4w9WgXcQ", "watch URL");
	u = YouTubeUrl::parse("https://youtu.be/dQw4w9WgXcQ");
	CHECK(u.type == YouTubeUrl::Video && u.videoId == "dQw4w9WgXcQ", "youtu.be URL");
	u = YouTubeUrl::parse("https://www.youtube.com/shorts/dQw4w9WgXcQ");
	CHECK(u.type == YouTubeUrl::Video && u.videoId == "dQw4w9WgXcQ", "shorts URL");
	u = YouTubeUrl::parse("https://www.youtube.com/playlist?list=PLFgquLnL59alCl_2TQvOiD5Vgm1hCaGSI");
	CHECK(u.type == YouTubeUrl::Playlist && u.playlistId.startsWith("PL"), "playlist URL");
	u = YouTubeUrl::parse("https://www.youtube.com/watch?v=dQw4w9WgXcQ&list=PLFgquLnL59alCl_2TQvOiD5Vgm1hCaGSI");
	CHECK(u.type == YouTubeUrl::VideoInPlaylist && u.videoId == "dQw4w9WgXcQ", "video in playlist URL");
	u = YouTubeUrl::parse("https://www.youtube.com/watch?v=dQw4w9WgXcQ&list=RDdQw4w9WgXcQ");
	CHECK(u.type == YouTubeUrl::Mix && u.playlistId == "RDdQw4w9WgXcQ", "mix URL");
	u = YouTubeUrl::parse("https://www.youtube.com/playlist?list=RDAMVMdQw4w9WgXcQ");
	CHECK(u.type == YouTubeUrl::Mix && u.videoId == "dQw4w9WgXcQ", "mix URL without v parameter");
	u = YouTubeUrl::parse("https://vimeo.com/12345");
	CHECK(u.type == YouTubeUrl::Unknown, "non-YouTube URL");
	u = YouTubeUrl::parse("just a search");
	CHECK(u.type == YouTubeUrl::Unknown, "plain text is not a URL");
}

static void testSuggestions() {
	QByteArray plain = "[\"cric\",[\"cricket\",\"cricket live\",\"cricket highlights\",\"cricket news\"],[],{}]";
	QStringList s = YouTubeParser::parseSuggestions(plain);
	CHECK(s.count() == 4 && s.first() == "cricket" && s.last() == "cricket news", "plain suggestions JSON");
	QByteArray jsonp = "window.google.ac.h([\"cric\",[[\"cricket\",0],[\"cricket live\",0]],{}])";
	s = YouTubeParser::parseSuggestions(jsonp);
	CHECK(s.count() == 2 && s.at(1) == "cricket live", "JSONP suggestions");
}

static void testSearch() {
	QJsonObject root;
	QJsonArray contents;
	contents << QJsonObject{{"videoRenderer", videoRenderer("dQw4w9WgXcQ", "A title", "A channel", "3:34", "1M views", "2 days ago")}};
	contents << QJsonObject{{"videoRenderer", videoRenderer("aaaaaaaaaaa", "Second", "Other", "1:00:00", "No views", "1 year ago")}};
	QJsonObject section;
	section.insert("contents", contents);
	QJsonObject section_list;
	section_list.insert("contents", QJsonArray() << QJsonObject{{"itemSectionRenderer", section}}
	                                            << continuation("SEARCH_TOKEN", "CONTINUATION_REQUEST_TYPE_SEARCH"));
	QJsonObject primary;
	primary.insert("sectionListRenderer", section_list);
	QJsonObject two_column;
	two_column.insert("primaryContents", primary);
	root.insert("contents", QJsonObject{{"twoColumnSearchResultsRenderer", two_column}});

	// A chip continuation must not become the search continuation.
	QJsonObject chip;
	QJsonObject chip_cmd; chip_cmd.insert("token", "CHIP_TOKEN");
	chip_cmd.insert("request", "CONTINUATION_REQUEST_TYPE_SEARCH");
	QJsonObject chip_nav; chip_nav.insert("continuationCommand", chip_cmd);
	QJsonObject chip_renderer; chip_renderer.insert("navigationEndpoint", chip_nav);
	QJsonObject chip_cloud; chip_cloud.insert("chips", QJsonArray() << QJsonObject{{"chipCloudChipRenderer", chip_renderer}});
	QJsonObject header; header.insert("searchHeaderRenderer", QJsonObject{{"chipBar", QJsonObject{{"chipCloudRenderer", chip_cloud}}}});
	root.insert("header", header);

	YouTubePage page = YouTubeParser::parseSearch(root);
	CHECK(page.items.count() == 2, "search item count");
	CHECK(page.items.at(0).videoId == "dQw4w9WgXcQ", "search preserves order");
	CHECK(page.items.at(0).title == "A title", "search title");
	CHECK(page.items.at(0).channel == "A channel", "search channel");
	CHECK(page.items.at(0).duration == "3:34", "search duration");
	CHECK(page.items.at(0).views == "1M views" && page.items.at(0).published == "2 days ago", "search views/date");
	CHECK(page.continuation == "SEARCH_TOKEN", "search continuation skips chips");
}

static void testPlaylist() {
	QJsonObject root;
	QJsonArray items;
	items << QJsonObject{{"lockupViewModel", lockup("dQw4w9WgXcQ", "First video", "First channel", "3:34")}};
	items << QJsonObject{{"lockupViewModel", lockup("aaaaaaaaaaa", "Second video", "Second channel", "10:01")}};
	items << continuation("BROWSE_TOKEN", "CONTINUATION_REQUEST_TYPE_BROWSE");
	QJsonObject section; section.insert("contents", items);
	QJsonObject section_list; section_list.insert("contents", QJsonArray() << QJsonObject{{"itemSectionRenderer", section}});
	QJsonObject contents; contents.insert("sectionListRenderer", section_list);
	root.insert("contents", contents);

	QJsonObject pmr; pmr.insert("title", "My playlist");
	root.insert("metadata", QJsonObject{{"playlistMetadataRenderer", pmr}});

	YouTubePage page = YouTubeParser::parsePlaylist(root, "PLFgquLnL59alCl_2TQvOiD5Vgm1hCaGSI");
	CHECK(page.title == "My playlist", "playlist title");
	CHECK(page.items.count() == 2, "playlist item count");
	CHECK(page.items.at(0).videoId == "dQw4w9WgXcQ" && page.items.at(1).videoId == "aaaaaaaaaaa", "playlist order");
	CHECK(page.items.at(0).duration == "3:34", "playlist duration from lockup badge");
	CHECK(page.items.at(0).channel == "First channel", "playlist channel");
	CHECK(page.items.at(0).views == "1.2M views" && page.items.at(0).published == "2 days ago", "playlist metadata rows");
	CHECK(page.items.at(0).playlistId == "PLFgquLnL59alCl_2TQvOiD5Vgm1hCaGSI", "playlist id is attached");
	CHECK(page.continuation == "BROWSE_TOKEN", "playlist continuation");
}

static void testContinuationViewModel() {
	QJsonObject root;
	QJsonObject cmd;
	cmd.insert("token", "VIEWMODEL_TOKEN");
	cmd.insert("request", "CONTINUATION_REQUEST_TYPE_BROWSE");
	QJsonObject innertube;
	innertube.insert("continuationCommand", cmd);
	QJsonObject view_model;
	view_model.insert("continuationCommand", QJsonObject{{"token", ""}});
	view_model.insert("innertubeCommand", innertube);
	QJsonObject item;
	item.insert("continuationItemViewModel", view_model);
	QJsonObject section;
	section.insert("contents", QJsonArray() << item);
	QJsonObject section_list;
	section_list.insert("contents", QJsonArray() << QJsonObject{{"itemSectionRenderer", section}});
	QJsonObject contents;
	contents.insert("sectionListRenderer", section_list);
	root.insert("contents", contents);

	YouTubePage page = YouTubeParser::parsePlaylist(root, "PLMC9KNkIncKtPzgY-5rmhvj7fax8fdxoj");
	CHECK(page.continuation == "VIEWMODEL_TOKEN", "continuationItemViewModel token");
}

static void testMix() {
	QJsonObject root;
	QJsonArray items;
	for (int i = 0; i < 3; i++) {
		QString id = QString("aaaaaaaaaa%1").arg(i);
		QJsonObject title; title.insert("simpleText", QString("Mix %1").arg(i));
		QJsonObject length; length.insert("simpleText", "4:00");
		QJsonObject byline; byline.insert("runs", QJsonArray() << QJsonObject{{"text", "Channel"}});
		QJsonObject watch;
		watch.insert("videoId", id);
		watch.insert("playlistId", "RDdQw4w9WgXcQ");
		QJsonObject nav; nav.insert("watchEndpoint", watch);
		QJsonObject renderer;
		renderer.insert("videoId", id);
		renderer.insert("title", title);
		renderer.insert("lengthText", length);
		renderer.insert("longBylineText", byline);
		renderer.insert("navigationEndpoint", nav);
		items << QJsonObject{{"playlistPanelVideoRenderer", renderer}};
	}
	QJsonObject playlist; playlist.insert("contents", items);
	QJsonObject wnr; wnr.insert("playlist", playlist);
	QJsonObject two_column; two_column.insert("watchNextResults", wnr);
	root.insert("contents", QJsonObject{{"twoColumnWatchNextResults", two_column}});

	YouTubePage page = YouTubeParser::parseMix(root, "RDdQw4w9WgXcQ");
	CHECK(page.items.count() == 3, "mix item count");
	CHECK(page.items.at(0).videoId == "aaaaaaaaaa0" && page.items.at(2).videoId == "aaaaaaaaaa2", "mix order");
	CHECK(page.items.at(1).playlistId == "RDdQw4w9WgXcQ", "mix playlist id");
}

static void testInvalidInput() {
	CHECK(YouTubeParser::parseSuggestions("not json at all").isEmpty(), "invalid suggestion JSON is ignored");
	CHECK(YouTubeParser::parseSuggestions("").isEmpty(), "empty suggestion response is ignored");
	YouTubePage empty = YouTubeParser::parseSearch(QJsonObject());
	CHECK(empty.items.isEmpty() && empty.continuation.isEmpty(), "empty search response is safe");
	empty = YouTubeParser::parsePlaylist(QJsonObject(), "PLMC9KNkIncKtPzgY-5rmhvj7fax8fdxoj");
	CHECK(empty.items.isEmpty(), "empty playlist response is safe");
}

static void testError() {
	QJsonObject root;
	QJsonObject alert;
	alert.insert("text", QJsonObject{{"simpleText", "This video is unavailable"}});
	root.insert("alerts", QJsonArray() << QJsonObject{{"alertRenderer", alert}});
	CHECK(YouTubeParser::errorText(root) == "This video is unavailable", "alert error text");
}

int main(int argc, char ** argv) {
	QCoreApplication app(argc, argv);
	testUrls();
	testSuggestions();
	testSearch();
	testPlaylist();
	testContinuationViewModel();
	testMix();
	testInvalidInput();
	testError();
	if (failures) {
		qCritical() << failures << "test(s) failed";
		return 1;
	}
	qInfo() << "All parser tests passed";
	return 0;
}
