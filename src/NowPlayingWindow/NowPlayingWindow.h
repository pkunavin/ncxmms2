/**
 *  This file is a part of ncxmms2, an XMMS2 Client.
 *
 *  Copyright (C) 2011-2018 Pavel Kunavin <tusk.kun@gmail.com>
 *
 *  This program is free software; you can redistribute it and/or
 *  modify it under the terms of the GNU General Public License
 *  as published by the Free Software Foundation; either version 2
 *  of the License, or (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 */

#ifndef NOWPLAYINGWINDOW_H
#define NOWPLAYINGWINDOW_H

#include <libsoup/soup.h>

#include <memory>
#include <string>
#include <vector>

#include "../Song.h"
#include "../Visualizer/SpectrumVisualizer.h"
#include "../XmmsUtils/Result.h"
#include "../lib/Window.h"

namespace ncxmms2 {

namespace xmms2 {
class Client;
}

class Painter;
class Timer;

class NowPlayingWindow : public Window
{
public:
    NowPlayingWindow(xmms2::Client *xmmsClient, const std::string& ipcPath,
                     const Rectangle& rect, Window *parent = nullptr);
    ~NowPlayingWindow();

protected:
    virtual void paint(const Rectangle& rect);
    virtual void showEvent();

private:
    enum class RequestKind
    {
        Info,
        ItunesInfo,
        Cover,
        ItunesCover
    };

    struct RequestState
    {
        NowPlayingWindow *window;
    };

    struct RequestContext
    {
        std::shared_ptr<RequestState> state;
        int generation;
        RequestKind kind;
        SoupMessage *message;
    };

    struct MbInfo
    {
        bool valid;
        std::string source;
        std::string releaseId;
        std::string title;
        std::string date;
        std::string country;
        std::string label;
        std::string catalogNumber;
        std::string releaseType;
        std::string status;
        std::string copyright;
        int trackCount;

        MbInfo() : valid(false), trackCount(0) {}
    };

    struct InfoLine
    {
        enum class Kind
        {
            Blank,
            Header,
            Field
        };

        Kind kind;
        std::string label;
        std::string value;

        InfoLine(Kind kind_) : kind(kind_) {}
        InfoLine(Kind kind_, const std::string& label_, const std::string& value_) :
            kind(kind_), label(label_), value(value_) {}
    };

    xmms2::Client *m_xmmsClient;
    int m_songId;
    bool m_hasSong;
    bool m_fetchRemoteInfo;
    bool m_itunesTried;
    SpectrumVisualizer m_spectrum;
    Timer *m_spectrumTimer;
    Song m_song;
    MbInfo m_mbInfo;
    std::vector<InfoLine> m_infoLines;
    std::string m_coverPath;
    std::string m_coverStatus;
    std::string m_status;

    std::shared_ptr<RequestState> m_requestState;
    SoupSession *m_session;
    GCancellable *m_cancellable;
    guint m_timeoutId;
    guint m_coverTimeoutId;
    int m_coverTimeout;
    int m_generation;
    RequestKind m_pendingKind;

    void loadCurrentSong();
    void loadSong(int id);
    void handleCurrentId(const xmms2::Expected<int>& id);
    void handleCurrentIdChanged(const xmms2::Expected<int>& id);
    void handleSongInfo(const xmms2::Expected<xmms2::PropDict>& info);
    void handleEntryChanged(const xmms2::Expected<int>& id);

    void buildInfoLines();
    void updateCoverFromSongInfo(const xmms2::PropDict& info);
    void handleEmbeddedCover(const xmms2::Expected<std::string>& data);
    void findRemoteInfo();
    void searchItunes();
    void startCoverRequest(const std::string& releaseId);
    void startCoverUrl(RequestKind kind, const std::string& url);
    void startRequest(RequestKind kind, const std::string& url);
    void cancelRequest();
    void handleInfoData(const std::string& data);
    void handleItunesData(const std::string& data);
    void handleCoverData(const std::string& data, RequestKind kind);
    void onRequestFailed(RequestKind kind, const std::string& error);
    void startCoverSearchTimeout();
    void stopCoverSearchTimeout();
    static void onResponse(GObject *source, GAsyncResult *result, gpointer data);
    static gboolean onRequestTimeout(gpointer data);
    static gboolean onCoverTimeout(gpointer data);

    std::string coverCachePath() const;
    bool saveCoverData(const std::string& data);
    bool loadCachedCover();

    int coverAreaWidth(int width) const;
    bool drawCover(Painter& painter, int width, int height) const;
    void drawCoverPlaceholder(Painter& painter, int width, int height);
    int drawInfo(Painter& painter, int x, int width, int height);
    void drawHeader(Painter& painter, int x, int y, int width,
                    const std::string& text);
    void drawField(Painter& painter, int x, int y, int width,
                   const std::string& label, const std::string& value);
    void updateSpectrum();
};
} // ncxmms2

#endif // NOWPLAYINGWINDOW_H
