/*  SMTube, a small YouTube browser for SMPlayer
    Copyright (C) 2015-2026 Ricardo Villalba <ricardo@smplayer.info>

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.
*/

#ifndef VIDEOLISTDELEGATE_H
#define VIDEOLISTDELEGATE_H

#include <QStyledItemDelegate>

class ThumbnailCache;

class VideoListDelegate : public QStyledItemDelegate
{
	Q_OBJECT

public:
	enum Roles {
		TitleRole = Qt::UserRole + 1,
		ChannelRole,
		DurationRole,
		MetaRole,
		ThumbKeyRole,
		ThumbUrlRole,
		KindRole,
		PlaylistRole,
		VideoIdRole
	};

	explicit VideoListDelegate(ThumbnailCache * thumbnails, QObject * parent = 0);

	QSize sizeHint(const QStyleOptionViewItem & option, const QModelIndex & index) const;
	void paint(QPainter * painter, const QStyleOptionViewItem & option,
	           const QModelIndex & index) const;

private:
	ThumbnailCache * m_thumbnails;
};

#endif
