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

#include "config.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>

#include <fcntl.h>
#include <unistd.h>

#include <glib.h>
#include <glib/gstdio.h>
#include <libsoup/soup.h>

#include "NowPlayingWindow.h"
#include "../Settings.h"
#include "../Utils.h"
#include "../Log.h"
#include "../XmmsUtils/Client.h"
#include "../XmmsUtils/Types.h"

#include "../lib/Painter.h"
#include "../lib/Palette.h"
#include "../lib/Rectangle.h"
#include "../lib/Timer.h"

#include "../../3rdparty/json-parser/json.h"

#if HAVE_COVER_ART
#include <caca.h>
#include <Imlib2.h>
#ifdef None
#undef None
#endif
#endif

using namespace ncxmms2;

namespace {

const char *BrowserUserAgent =
    "Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 (KHTML, like Gecko) "
    "Chrome/131.0.0.0 Safari/537.36";

std::string formatDuration(int ms)
{
    if (ms < 0)
        return std::string();
    
    const int seconds = ms / 1000;
    return Utils::format("%d:%02d", seconds / 60, seconds % 60);
}

const json_value *jsonObjectGet(const json_value *object, const char *key)
{
    if (!object || object->type != json_object)
        return nullptr;
    
    for (unsigned int i = 0; i < object->u.object.length; ++i) {
        if (!std::strcmp(object->u.object.values[i].name, key))
            return object->u.object.values[i].value;
    }
    return nullptr;
}

const json_value *jsonArrayGet(const json_value *array, unsigned int index)
{
    if (!array || array->type != json_array || index >= array->u.array.length)
        return nullptr;
    return array->u.array.values[index];
}

std::string jsonString(const json_value *value)
{
    if (!value || value->type != json_string)
        return std::string();
    return std::string(value->u.string.ptr, value->u.string.length);
}

std::string jsonObjectString(const json_value *object, const char *key)
{
    return jsonString(jsonObjectGet(object, key));
}

int jsonObjectInt(const json_value *object, const char *key, int defaultValue)
{
    const json_value *value = jsonObjectGet(object, key);
    if (!value || value->type != json_integer)
        return defaultValue;
    return int(value->u.integer);
}

std::string lowercase(const std::string& value)
{
    gchar *lower = g_utf8_strdown(value.c_str(), -1);
    std::string result(lower);
    g_free(lower);
    return result;
}

class StderrSilencer
{
public:
    StderrSilencer() : m_saved(-1)
    {
        m_saved = dup(STDERR_FILENO);
        const int devNull = open("/dev/null", O_WRONLY);
        if (devNull >= 0) {
            dup2(devNull, STDERR_FILENO);
            close(devNull);
        }
    }
    
    ~StderrSilencer()
    {
        if (m_saved >= 0) {
            dup2(m_saved, STDERR_FILENO);
            close(m_saved);
        }
    }
    
private:
    int m_saved;
};

bool isValidImageData(const std::string& data)
{
    const unsigned char *bytes = reinterpret_cast<const unsigned char *>(data.data());
    const size_t size = data.size();
    
    if (size >= 3 && bytes[0] == 0xFF && bytes[1] == 0xD8 && bytes[2] == 0xFF)
        return true; // JPEG
    
    if (size >= 8 && std::memcmp(bytes, "\x89PNG\r\n\x1a\n", 8) == 0)
        return true; // PNG
    
    if (size >= 6
        && (std::memcmp(bytes, "GIF87a", 6) == 0
            || std::memcmp(bytes, "GIF89a", 6) == 0))
        return true; // GIF
    
    if (size >= 2 && std::memcmp(bytes, "BM", 2) == 0)
        return true; // BMP
    
    if (size >= 12
        && std::memcmp(bytes, "RIFF", 4) == 0
        && std::memcmp(bytes + 8, "WEBP", 4) == 0)
        return true; // WebP
    
    if (size >= 4
        && (std::memcmp(bytes, "II*\0", 4) == 0
            || std::memcmp(bytes, "MM\0*", 4) == 0))
        return true; // TIFF
    
    return false;
}

bool isValidImageFile(const std::string& path)
{
    gchar *contents = nullptr;
    gsize length = 0;
    GError *error = nullptr;
    if (!g_file_get_contents(path.c_str(), &contents, &length, &error)) {
        g_clear_error(&error);
        return false;
    }
    
    const bool valid = isValidImageData(std::string(contents, length));
    g_free(contents);
    if (!valid)
        return false;
    
#if HAVE_COVER_ART
    // Header checks are not enough: the image loader must be able to decode it.
    StderrSilencer silence;
    int loadError = 0;
    Imlib_Image image = imlib_load_image_with_errno_return(path.c_str(), &loadError);
    if (!image) {
        NCXMMS2_LOG_ERROR("NowPlaying: can't decode image '%s' (errno %d)",
                          path.c_str(), loadError);
        return false;
    }
    imlib_free_image();
#endif
    
    return true;
}

#if HAVE_COVER_ART
Color cacaColorToNcxmms2(uint8_t color)
{
    switch (color) {
        case CACA_BLACK:      return ColorBlack;
        case CACA_BLUE:       return ColorBlue;
        case CACA_GREEN:      return ColorGreen;
        case CACA_CYAN:       return ColorCyan;
        case CACA_RED:        return ColorRed;
        case CACA_MAGENTA:    return ColorMagenta;
        case CACA_BROWN:      return ColorYellow;
        case CACA_LIGHTGRAY:  return ColorWhite;
        case CACA_DARKGRAY:   return ColorBlack;
        case CACA_LIGHTBLUE:  return ColorBlue;
        case CACA_LIGHTGREEN: return ColorGreen;
        case CACA_LIGHTCYAN:  return ColorCyan;
        case CACA_LIGHTRED:   return ColorRed;
        case CACA_LIGHTMAGENTA: return ColorMagenta;
        case CACA_YELLOW:     return ColorYellow;
        case CACA_WHITE:      return ColorWhite;
        default:              return ColorDefault;
    }
}
#endif

} // namespace

NowPlayingWindow::NowPlayingWindow(xmms2::Client *xmmsClient, const std::string& ipcPath,
                                   const Rectangle& rect, Window *parent) :
    Window(rect, parent),
    m_xmmsClient(xmmsClient),
    m_songId(-1),
    m_hasSong(false),
    m_fetchRemoteInfo(Settings::value("NowPlayingScreen", "fetchRemoteInfo", true)),
    m_itunesTried(false),
    m_spectrum(ipcPath),
    m_spectrumTimer(new Timer(this)),
    m_requestState(new RequestState()),
    m_session(soup_session_new_with_options("user-agent", BrowserUserAgent, nullptr)),
    m_cancellable(nullptr),
    m_timeoutId(0),
    m_coverTimeoutId(0),
    m_coverTimeout(Settings::value("NowPlayingScreen", "coverTimeout", 15)),
    m_generation(0),
    m_pendingKind(RequestKind::Info)
{
    setName("Now playing");
    SpectrumVisualizer::loadPalette(this, "NowPlayingWindow");
    m_requestState->window = this;
    
    if (m_coverTimeout < 1)
        m_coverTimeout = 1;
    else if (m_coverTimeout > 120)
        m_coverTimeout = 120;
    
    m_infoLines.emplace_back(InfoLine::Kind::Header, std::string(),
                             "Nothing is playing.");
    m_status = "No song is playing.";
    
    m_xmmsClient->playbackCurrentIdChanged_Connect(&NowPlayingWindow::handleCurrentIdChanged, this);
    m_xmmsClient->medialibEntryChanged_Connect(&NowPlayingWindow::handleEntryChanged, this);
    m_spectrumTimer->timeout_Connect(&NowPlayingWindow::updateSpectrum, this);
}

NowPlayingWindow::~NowPlayingWindow()
{
    m_spectrumTimer->stop();
    m_spectrum.stop();
    m_requestState->window = nullptr;
    cancelRequest();
    stopCoverSearchTimeout();
    soup_session_abort(m_session);
    g_object_unref(m_session);
}

void NowPlayingWindow::paint(const Rectangle& rect)
{
    NCXMMS2_UNUSED(rect);
    
    Painter painter(this);
    painter.clearWindow();
    
    const int coverWidth = coverAreaWidth(cols());
    if (coverWidth > 0) {
        if (!drawCover(painter, coverWidth, lines()))
            drawCoverPlaceholder(painter, coverWidth, lines());
    }
    
    // The cover is drawn with its own color pairs. Restore the normal window
    // colors before drawing the text part.
    const Palette& currentPalette = this->palette();
    const Palette::ColorGroup group = hasFocus() ? Palette::GroupActive
                                                  : Palette::GroupInactive;
    painter.setColorPair(currentPalette.color(group, Palette::RoleText),
                         currentPalette.color(group, Palette::RoleBackground));
    
    const int textX = coverWidth > 0 ? coverWidth + 2 : 0;
    const int textWidth = cols() - textX;
    if (textX >= cols() || textWidth <= 0) {
        painter.flush();
        return;
    }
    
    // Keep the cover status and spectrum at a fixed position: the height of
    // the spectrum no longer depends on the number of song info lines.
    const bool showSpectrum = lines() >= 10;
    const int spectrumHeight = showSpectrum ? std::max(5, std::min(14, lines() / 3)) : 0;
    const int spectrumTop = lines() - spectrumHeight;
    const int infoHeight = std::max(0, spectrumTop - 1);
    
    drawInfo(painter, textX, textWidth, infoHeight);
    
    if (showSpectrum) {
        m_spectrum.paint(painter, this, textX, spectrumTop, textWidth, spectrumHeight);
    }
    
    painter.flush();
}

void NowPlayingWindow::showEvent()
{
    Window::showEvent();
    loadCurrentSong();
    
    m_spectrumTimer->stop();
    m_spectrum.stop();
    m_spectrum.reset();
    if (m_spectrum.start())
        m_spectrumTimer->startMs(1000 / m_spectrum.fps());
    
    updateSpectrum();
}

void NowPlayingWindow::updateSpectrum()
{
    if (isHidden()) {
        m_spectrumTimer->stop();
        m_spectrum.stop();
        return;
    }
    
    if (!m_spectrum.isStarted())
        return;
    
    if (m_spectrum.update())
        update();
}

void NowPlayingWindow::loadCurrentSong()
{
    m_xmmsClient->playbackGetCurrentId()(&NowPlayingWindow::handleCurrentId, this);
}

void NowPlayingWindow::loadSong(int id)
{
    cancelRequest();
    stopCoverSearchTimeout();
    
    m_songId = id;
    m_hasSong = false;
    m_itunesTried = false;
    m_mbInfo = MbInfo();
    m_coverPath.clear();
    m_coverStatus = "Cover: loading...";
    m_status = "Loading song info...";
    
    buildInfoLines();
    update();
    
    m_xmmsClient->medialibGetInfo(id)(&NowPlayingWindow::handleSongInfo, this);
}

void NowPlayingWindow::handleCurrentId(const xmms2::Expected<int>& id)
{
    if (id.isError() || id.value() <= 0) {
        cancelRequest();
        stopCoverSearchTimeout();
        m_songId = -1;
        m_hasSong = false;
        m_mbInfo = MbInfo();
        m_coverPath.clear();
        m_coverStatus.clear();
        m_status = "No song is playing.";
        buildInfoLines();
        update();
        return;
    }
    
    loadSong(id.value());
}

void NowPlayingWindow::handleCurrentIdChanged(const xmms2::Expected<int>& id)
{
    if (isHidden())
        return;
    
    handleCurrentId(id);
}

void NowPlayingWindow::handleSongInfo(const xmms2::Expected<xmms2::PropDict>& info)
{
    if (info.isError()) {
        NCXMMS2_LOG_ERROR("%s", info.error());
        m_status = Utils::format("Can't load song info: %s", info.error().toString());
        buildInfoLines();
        update();
        return;
    }
    
    m_song.loadInfo(info.value());
    m_hasSong = true;
    m_status.clear();
    
    updateCoverFromSongInfo(info.value());
    buildInfoLines();
    update();
    
    findRemoteInfo();
}

void NowPlayingWindow::handleEntryChanged(const xmms2::Expected<int>& id)
{
    if (isHidden() || !m_hasSong)
        return;
    
    if (id.isValid() && id.value() == m_songId)
        loadSong(m_songId);
}

void NowPlayingWindow::updateCoverFromSongInfo(const xmms2::PropDict& info)
{
    stopCoverSearchTimeout();
    
#if HAVE_COVER_ART
    // Prefer a valid cached cover: this avoids trying to decode bad embedded
    // artwork over and over again.
    if (loadCachedCover())
        return;
    
    const StringRef pictureHash = info.value<StringRef>("picture_front");
    if (!pictureHash.isNull() && pictureHash.c_str()[0] != '\0') {
        m_coverStatus = "Cover: loading embedded artwork...";
        startCoverSearchTimeout();
        m_xmmsClient->bindataRetrieve(pictureHash.c_str())(
            &NowPlayingWindow::handleEmbeddedCover, this);
        return;
    }
    
    m_coverStatus = "Cover: searching...";
    startCoverSearchTimeout();
#else
    NCXMMS2_UNUSED(info);
    m_coverStatus = "Cover: cover art support is not available";
#endif
}

void NowPlayingWindow::handleEmbeddedCover(const xmms2::Expected<std::string>& data)
{
    if (data.isValid() && !data->empty() && saveCoverData(data.value())) {
        m_coverStatus = "Cover: embedded artwork";
    } else if (!loadCachedCover()) {
        m_coverStatus = "Cover: searching...";
    }
    
    buildInfoLines();
    update();
}

void NowPlayingWindow::findRemoteInfo()
{
    if (!m_fetchRemoteInfo) {
        m_status = "Remote info is disabled.";
        if (m_coverPath.empty()) {
            m_coverStatus = "Cover: remote info disabled";
            stopCoverSearchTimeout();
        }
        buildInfoLines();
        update();
        return;
    }
    
    std::string artist = !m_song.albumArtist().empty()
                         ? m_song.albumArtist()
                         : m_song.artist();
    const std::string album = m_song.album();
    
    if (artist.empty() || album.empty()) {
        m_status = "Artist or album tag is missing.";
        if (m_coverPath.empty()) {
            m_coverStatus = "Cover: no album tag";
            stopCoverSearchTimeout();
        }
        buildInfoLines();
        update();
        return;
    }
    
    const std::string query = "release:\"" + album + "\" AND artist:\"" + artist + "\"";
    gchar *escapedQuery = g_uri_escape_string(query.c_str(), nullptr, TRUE);
    const std::string url = std::string("https://musicbrainz.org/ws/2/release/?query=")
                          + escapedQuery + "&fmt=json&limit=5";
    g_free(escapedQuery);
    
    m_status = "Loading album info...";
    buildInfoLines();
    update();
    
    startRequest(RequestKind::Info, url);
}

void NowPlayingWindow::startCoverRequest(const std::string& releaseId)
{
    if (releaseId.empty())
        return;
    
    startCoverUrl(RequestKind::Cover,
                  "https://coverartarchive.org/release/" + releaseId + "/front-500");
}

void NowPlayingWindow::startCoverUrl(RequestKind kind, const std::string& url)
{
#if HAVE_COVER_ART
    if (url.empty() || !m_coverPath.empty())
        return;
    
    m_status = "Loading cover...";
    buildInfoLines();
    update();
    
    startRequest(kind, url);
#else
    NCXMMS2_UNUSED(kind);
    NCXMMS2_UNUSED(url);
#endif
}

void NowPlayingWindow::searchItunes()
{
    if (m_itunesTried) {
        m_status = "Album info is not available.";
        if (m_coverPath.empty()) {
            m_coverStatus = "Cover: not found";
            stopCoverSearchTimeout();
        }
        buildInfoLines();
        update();
        return;
    }
    m_itunesTried = true;
    
    std::string artist = !m_song.albumArtist().empty()
                         ? m_song.albumArtist()
                         : m_song.artist();
    const std::string album = m_song.album();
    
    if (artist.empty() || album.empty()) {
        m_status = "Artist or album tag is missing.";
        if (m_coverPath.empty()) {
            m_coverStatus = "Cover: no album tag";
            stopCoverSearchTimeout();
        }
        buildInfoLines();
        update();
        return;
    }
    
    const std::string term = artist + " " + album;
    gchar *escapedTerm = g_uri_escape_string(term.c_str(), nullptr, TRUE);
    const std::string url = std::string("https://itunes.apple.com/search?term=")
                          + escapedTerm + "&entity=album&limit=10";
    g_free(escapedTerm);
    
    m_status = "Searching iTunes...";
    buildInfoLines();
    update();
    
    startRequest(RequestKind::ItunesInfo, url);
}

void NowPlayingWindow::startRequest(RequestKind kind, const std::string& url)
{
    cancelRequest();
    
    SoupMessage *message = soup_message_new("GET", url.c_str());
    if (!message) {
        onRequestFailed(kind, "invalid URL");
        return;
    }
    
    m_pendingKind = kind;
    m_cancellable = g_cancellable_new();
    m_timeoutId = g_timeout_add_seconds(8, &NowPlayingWindow::onRequestTimeout, this);
    
    RequestContext *context = new RequestContext{m_requestState, ++m_generation, kind, message};
    soup_session_send_and_read_async(m_session, message, G_PRIORITY_DEFAULT, m_cancellable,
                                     &NowPlayingWindow::onResponse, context);
}

void NowPlayingWindow::cancelRequest()
{
    ++m_generation;
    
    if (m_timeoutId) {
        g_source_remove(m_timeoutId);
        m_timeoutId = 0;
    }
    
    if (m_cancellable) {
        g_cancellable_cancel(m_cancellable);
        g_object_unref(m_cancellable);
        m_cancellable = nullptr;
    }
}

void NowPlayingWindow::onResponse(GObject *source, GAsyncResult *result, gpointer data)
{
    RequestContext *context = static_cast<RequestContext*>(data);
    NowPlayingWindow *window = context->state->window;
    const int generation = context->generation;
    const RequestKind kind = context->kind;
    SoupMessage *message = context->message;
    delete context;
    
    GError *error = nullptr;
    GBytes *bytes = soup_session_send_and_read_finish(SOUP_SESSION(source), result, &error);
    
    std::string payload;
    if (bytes) {
        gsize length = 0;
        const void *dataPtr = g_bytes_get_data(bytes, &length);
        payload.assign(static_cast<const char*>(dataPtr), length);
    }
    
    const guint status = message ? soup_message_get_status(message) : 0;
    g_object_unref(message);
    if (bytes)
        g_bytes_unref(bytes);
    
    if (!window || generation != window->m_generation) {
        g_clear_error(&error);
        return;
    }
    
    if (window->m_timeoutId) {
        g_source_remove(window->m_timeoutId);
        window->m_timeoutId = 0;
    }
    if (window->m_cancellable) {
        g_object_unref(window->m_cancellable);
        window->m_cancellable = nullptr;
    }
    
    if (error) {
        const bool cancelled = g_error_matches(error, G_IO_ERROR, G_IO_ERROR_CANCELLED);
        const std::string errorMessage = error->message;
        g_clear_error(&error);
        
        if (!cancelled)
            window->onRequestFailed(kind, errorMessage);
        return;
    }
    
    if (status >= 400) {
        window->onRequestFailed(kind, Utils::format("HTTP status %u", status));
        return;
    }
    
    switch (kind) {
        case RequestKind::Info:
            window->handleInfoData(payload);
            break;

        case RequestKind::ItunesInfo:
            window->handleItunesData(payload);
            break;

        case RequestKind::Cover:
        case RequestKind::ItunesCover:
            window->handleCoverData(payload, kind);
            break;
    }
}

void NowPlayingWindow::startCoverSearchTimeout()
{
    stopCoverSearchTimeout();
    m_coverTimeoutId = g_timeout_add_seconds(m_coverTimeout,
                                             &NowPlayingWindow::onCoverTimeout, this);
}

void NowPlayingWindow::stopCoverSearchTimeout()
{
    if (m_coverTimeoutId) {
        g_source_remove(m_coverTimeoutId);
        m_coverTimeoutId = 0;
    }
}

gboolean NowPlayingWindow::onCoverTimeout(gpointer data)
{
    NowPlayingWindow *window = static_cast<NowPlayingWindow*>(data);
    window->m_coverTimeoutId = 0;
    
    if (!window->m_coverPath.empty())
        return FALSE;
    
    window->cancelRequest();
    window->m_coverStatus = "Cover: not found";
    window->buildInfoLines();
    window->update();
    return FALSE;
}

gboolean NowPlayingWindow::onRequestTimeout(gpointer data)
{
    NowPlayingWindow *window = static_cast<NowPlayingWindow*>(data);
    window->m_timeoutId = 0;
    ++window->m_generation;
    
    if (window->m_cancellable) {
        g_cancellable_cancel(window->m_cancellable);
        g_object_unref(window->m_cancellable);
        window->m_cancellable = nullptr;
    }
    
    window->onRequestFailed(window->m_pendingKind, "request timed out");
    return FALSE;
}

void NowPlayingWindow::handleInfoData(const std::string& data)
{
    json_settings settings = {0, 0, nullptr, nullptr, nullptr, 0};
    char errorString[json_error_max + 1];
    errorString[json_error_max] = '\0';
    
    json_value *root = json_parse_ex(&settings, data.c_str(), data.size(), errorString);
    if (!root) {
        NCXMMS2_LOG_ERROR("NowPlaying: MusicBrainz response error: %s", errorString);
        searchItunes();
        return;
    }
    
    m_mbInfo = MbInfo();
    const json_value *releases = jsonObjectGet(root, "releases");
    const json_value *release = jsonArrayGet(releases, 0);
    if (release) {
        m_mbInfo.releaseId = jsonObjectString(release, "id");
        m_mbInfo.title = jsonObjectString(release, "title");
        m_mbInfo.date = jsonObjectString(release, "date");
        m_mbInfo.country = jsonObjectString(release, "country");
        m_mbInfo.status = jsonObjectString(release, "status");
        m_mbInfo.trackCount = jsonObjectInt(release, "track-count", 0);
        
        const json_value *releaseGroup = jsonObjectGet(release, "release-group");
        m_mbInfo.releaseType = jsonObjectString(releaseGroup, "primary-type");
        
        const json_value *labelInfo = jsonArrayGet(jsonObjectGet(release, "label-info"), 0);
        if (labelInfo) {
            m_mbInfo.catalogNumber = jsonObjectString(labelInfo, "catalog-number");
            m_mbInfo.label = jsonObjectString(jsonObjectGet(labelInfo, "label"), "name");
        }
        
        m_mbInfo.valid = !m_mbInfo.releaseId.empty();
    }
    json_value_free(root);
    
    if (!m_mbInfo.valid) {
        searchItunes();
        return;
    }
    
    m_mbInfo.source = "MusicBrainz";
    m_status = "Album info loaded from MusicBrainz.";
    buildInfoLines();
    update();
    
    if (m_coverPath.empty())
        startCoverRequest(m_mbInfo.releaseId);
}

void NowPlayingWindow::handleItunesData(const std::string& data)
{
    json_settings settings = {0, 0, nullptr, nullptr, nullptr, 0};
    char errorString[json_error_max + 1];
    errorString[json_error_max] = '\0';
    
    json_value *root = json_parse_ex(&settings, data.c_str(), data.size(), errorString);
    if (!root) {
        m_status = "Album info is not available.";
        buildInfoLines();
        update();
        return;
    }
    
    const json_value *results = jsonObjectGet(root, "results");
    const std::string artist = lowercase(!m_song.albumArtist().empty()
                                        ? m_song.albumArtist()
                                        : m_song.artist());
    const std::string album = lowercase(m_song.album());
    
    const json_value *bestResult = nullptr;
    int bestScore = 0;
    for (unsigned int i = 0; results && results->type == json_array
                            && i < results->u.array.length; ++i) {
        const json_value *result = jsonArrayGet(results, i);
        if (!result)
            continue;
        
        const std::string resultArtist = lowercase(jsonObjectString(result, "artistName"));
        const std::string resultAlbum = lowercase(jsonObjectString(result, "collectionName"));
        
        int score = 0;
        if (!artist.empty()) {
            if (resultArtist == artist)
                score += 100;
            else if (resultArtist.find(artist) != std::string::npos
                     || artist.find(resultArtist) != std::string::npos)
                score += 50;
        }
        if (!album.empty()) {
            if (resultAlbum == album)
                score += 100;
            else if (resultAlbum.find(album) != std::string::npos
                     || album.find(resultAlbum) != std::string::npos)
                score += 50;
        }
        
        if (score > bestScore) {
            bestScore = score;
            bestResult = result;
        }
    }
    
    if (!bestResult || bestScore <= 0) {
        m_status = "Album info is not available.";
        if (m_coverPath.empty()) {
            m_coverStatus = "Cover: not found";
            stopCoverSearchTimeout();
        }
        json_value_free(root);
        buildInfoLines();
        update();
        return;
    }
    
    m_mbInfo = MbInfo();
    m_mbInfo.valid = true;
    m_mbInfo.source = "iTunes";
    m_mbInfo.title = jsonObjectString(bestResult, "collectionName");
    m_mbInfo.releaseType = jsonObjectString(bestResult, "collectionType");
    m_mbInfo.country = jsonObjectString(bestResult, "country");
    m_mbInfo.trackCount = jsonObjectInt(bestResult, "trackCount", 0);
    m_mbInfo.copyright = jsonObjectString(bestResult, "copyright");
    
    std::string releaseDate = jsonObjectString(bestResult, "releaseDate");
    if (releaseDate.size() > 10)
        releaseDate.resize(10);
    m_mbInfo.date = releaseDate;
    
    std::string artworkUrl = jsonObjectString(bestResult, "artworkUrl100");
    const std::string::size_type sizePos = artworkUrl.find("/100x100bb");
    if (sizePos != std::string::npos)
        artworkUrl.replace(sizePos, 10, "/600x600bb");
    
    json_value_free(root);
    
    m_status = "Album info loaded from iTunes.";
    buildInfoLines();
    update();
    
    if (m_coverPath.empty() && !artworkUrl.empty())
        startCoverUrl(RequestKind::ItunesCover, artworkUrl);
}

void NowPlayingWindow::handleCoverData(const std::string& data, RequestKind kind)
{
    if (!saveCoverData(data)) {
        m_coverStatus = isValidImageData(data)
                        ? "Cover: can't save artwork"
                        : "Cover: invalid artwork";
    } else {
        m_coverStatus = kind == RequestKind::ItunesCover
                        ? "Cover: iTunes"
                        : "Cover: Cover Art Archive";
    }
    
    buildInfoLines();
    update();
}

void NowPlayingWindow::onRequestFailed(RequestKind kind, const std::string& error)
{
    NCXMMS2_LOG_ERROR("NowPlaying: %s", error);
    
    switch (kind) {
        case RequestKind::Info:
            m_status = "MusicBrainz is not available, trying iTunes...";
            buildInfoLines();
            update();
            searchItunes();
            return;
            
        case RequestKind::ItunesInfo:
            // Network/HTTP errors are not a definitive "no cover" answer.
            // Leave the cover search running until its timeout expires.
            m_status = "Album info is not available.";
            break;
            
        case RequestKind::Cover:
            if (!m_itunesTried) {
                m_coverStatus = "Cover: trying iTunes...";
                buildInfoLines();
                update();
                searchItunes();
                return;
            }
            m_coverStatus = "Cover: not found";
            stopCoverSearchTimeout();
            break;
            
        case RequestKind::ItunesCover:
            // Let the cover timeout decide when to stop showing "searching".
            break;
    }
    
    buildInfoLines();
    update();
}

std::string NowPlayingWindow::coverCachePath() const
{
    std::string key = m_song.artist() + "\n" + m_song.album();
    if (m_song.artist().empty() || m_song.album().empty())
        key = Utils::format("song:%d", m_song.id());
    
    gchar *checksum = g_compute_checksum_for_string(G_CHECKSUM_SHA1, key.c_str(), -1);
    std::string fileName(checksum);
    g_free(checksum);
    
    const std::string directory = std::string(g_get_user_cache_dir())
                                + "/ncxmms2/covers";
    g_mkdir_with_parents(directory.c_str(), 0755);
    return directory + "/" + fileName + ".img";
}

bool NowPlayingWindow::saveCoverData(const std::string& data)
{
    if (!isValidImageData(data)) {
        NCXMMS2_LOG_ERROR("NowPlaying: invalid cover image data (%d bytes)",
                          int(data.size()));
        return false;
    }
    
    // Write to a temporary file first so that invalid artwork doesn't destroy
    // a previously cached valid cover. Use a unique name: Imlib2 caches
    // failed loads by file name.
    static int tempCounter = 0;
    const std::string path = coverCachePath();
    const std::string tempPath = path + Utils::format(".tmp.%d.img", ++tempCounter);
    
    GError *error = nullptr;
    if (!g_file_set_contents(tempPath.c_str(), data.data(), data.size(), &error)) {
        NCXMMS2_LOG_ERROR("NowPlaying: can't save cover: %s", error->message);
        g_error_free(error);
        return false;
    }
    
    if (!isValidImageFile(tempPath)) {
        g_unlink(tempPath.c_str());
        return false;
    }
    
    if (g_rename(tempPath.c_str(), path.c_str()) != 0) {
        NCXMMS2_LOG_ERROR("NowPlaying: can't replace cover cache");
        g_unlink(tempPath.c_str());
        return false;
    }
    
    m_coverPath = path;
    stopCoverSearchTimeout();
    return true;
}

bool NowPlayingWindow::loadCachedCover()
{
    const std::string path = coverCachePath();
    if (!g_file_test(path.c_str(), G_FILE_TEST_IS_REGULAR))
        return false;
    
    if (!isValidImageFile(path)) {
        NCXMMS2_LOG_ERROR("NowPlaying: removing invalid cached cover '%s'",
                          path.c_str());
        g_unlink(path.c_str());
        return false;
    }
    
    m_coverPath = path;
    m_coverStatus = "Cover: cached";
    stopCoverSearchTimeout();
    return true;
}

int NowPlayingWindow::coverAreaWidth(int width) const
{
    if (width < 40)
        return 0;
    
    int coverWidth = width * 2 / 5;
    coverWidth = std::max(16, std::min(coverWidth, width - 20));
    return coverWidth;
}

bool NowPlayingWindow::drawCover(Painter& painter, int width, int height) const
{
    NCXMMS2_UNUSED(painter);
    NCXMMS2_UNUSED(width);
    NCXMMS2_UNUSED(height);
    
#if HAVE_COVER_ART
    if (m_coverPath.empty())
        return false;
    
    StderrSilencer silence;
    int loadError = 0;
    Imlib_Image image = imlib_load_image_with_errno_return(m_coverPath.c_str(), &loadError);
    if (!image) {
        NCXMMS2_LOG_ERROR("NowPlaying: can't load cover '%s' (errno %d)",
                          m_coverPath.c_str(), loadError);
        return false;
    }
    
    imlib_context_set_image(image);
    const int imageWidth = imlib_image_get_width();
    const int imageHeight = imlib_image_get_height();
    if (imageWidth <= 0 || imageHeight <= 0) {
        imlib_free_image();
        return false;
    }
    
    const double imageAspect = double(imageHeight) / imageWidth;
    const double cellAspect = 2.0;
    
    int targetRows = int(width * imageAspect / cellAspect);
    int targetCols = width;
    if (targetRows > height) {
        targetRows = height;
        targetCols = int(targetRows * cellAspect / imageAspect);
    }
    targetRows = std::max(1, std::min(targetRows, height));
    targetCols = std::max(1, std::min(targetCols, width));
    
    const int xOffset = (width - targetCols) / 2;
    const int yOffset = (height - targetRows) / 2;
    
    DATA32 *data = imlib_image_get_data_for_reading_only();
    if (!data) {
        imlib_free_image();
        return false;
    }
    
    caca_canvas_t *canvas = caca_create_canvas(targetCols, targetRows);
    caca_dither_t *dither = caca_create_dither(32, imageWidth, imageHeight,
                                               imageWidth * 4,
                                               0x00ff0000, 0x0000ff00,
                                               0x000000ff, 0xff000000);
    if (!canvas || !dither) {
        NCXMMS2_LOG_ERROR("NowPlaying: can't initialize cover renderer");
    }
    
    if (canvas && dither) {
        caca_set_dither_color(dither, "full16");
        caca_set_dither_charset(dither, "shades");
        caca_set_dither_algorithm(dither, "fstein");
        caca_set_dither_antialias(dither, "prefilter");
        caca_dither_bitmap(canvas, 0, 0, targetCols, targetRows, dither, data);
        
        for (int y = 0; y < targetRows; ++y) {
            for (int x = 0; x < targetCols; ++x) {
                const uint32_t character = caca_get_char(canvas, x, y);
                const uint32_t attr = caca_get_attr(canvas, x, y);
                const uint8_t foreground = caca_attr_to_ansi_fg(attr);
                const uint8_t background = caca_attr_to_ansi_bg(attr);
                
                painter.setColorPair(cacaColorToNcxmms2(foreground),
                                     cacaColorToNcxmms2(background));
                painter.move(xOffset + x, yOffset + y);
                painter.printChar(char32_t(character));
            }
        }
    }
    
    const bool success = canvas && dither;
    
    if (dither)
        caca_free_dither(dither);
    if (canvas)
        caca_free_canvas(canvas);
    imlib_free_image();
    
    return success;
#else
    return false;
#endif
}

void NowPlayingWindow::drawCoverPlaceholder(Painter& painter, int width, int height)
{
    if (width <= 0 || height <= 0)
        return;
    
    painter.drawRect(0, 0, width, height);
    
    std::string message = !m_coverStatus.empty() ? m_coverStatus : "No cover";
    int x = std::max(0, (width - int(message.size())) / 2);
    int y = height / 2;
    painter.move(x, y);
    painter.squeezedPrint(message, width);
}

void NowPlayingWindow::buildInfoLines()
{
    m_infoLines.clear();
    
    if (!m_hasSong) {
        m_infoLines.emplace_back(InfoLine::Kind::Header, std::string(), m_status);
        return;
    }
    
    auto addField = [this](const char *label, const std::string& value) {
        if (!value.empty())
            m_infoLines.emplace_back(InfoLine::Kind::Field, label, value);
    };
    
    addField("Artist",      m_song.artist());
    addField("Album",       m_song.album());
    addField("Title",       m_song.title());
    if (m_song.albumArtist() != m_song.artist())
        addField("Album artist", m_song.albumArtist());
    if (m_song.trackNumber() > 0)
        addField("Track",   std::to_string(m_song.trackNumber()));
    addField("Year",        m_song.date());
    addField("Genre",       m_song.genre());
    addField("Duration",    formatDuration(m_song.duration()));
    if (m_song.bitrate() > 0)
        addField("Bitrate", Utils::format("%d kbps", m_song.bitrate() / 1000));
    if (m_song.samplerate() > 0)
        addField("Sample rate", Utils::format("%d Hz", m_song.samplerate()));
    addField("File",        m_song.fileName());
    
    m_infoLines.emplace_back(InfoLine::Kind::Blank);
    m_infoLines.emplace_back(InfoLine::Kind::Header, std::string(), "Album info");
    
    if (m_mbInfo.valid) {
        addField("Source",      m_mbInfo.source);
        addField("Released",    m_mbInfo.date);
        addField("Country",     m_mbInfo.country);
        addField("Label",       m_mbInfo.label);
        addField("Catalog",     m_mbInfo.catalogNumber);
        if (m_mbInfo.trackCount > 0)
            addField("Tracks",  std::to_string(m_mbInfo.trackCount));
        addField("Type",        m_mbInfo.releaseType);
        addField("Status",      m_mbInfo.status);
        addField("Copyright",   m_mbInfo.copyright);
    } else if (!m_status.empty()) {
        m_infoLines.emplace_back(InfoLine::Kind::Field, "Status", m_status);
    }
}

int NowPlayingWindow::drawInfo(Painter& painter, int x, int width, int height)
{
    if (x >= cols() || width <= 0)
        return 0;
    
    int y = 0;
    for (const InfoLine& line : m_infoLines) {
        if (y >= height)
            break;
        
        switch (line.kind) {
            case InfoLine::Kind::Blank:
                ++y;
                break;
                
            case InfoLine::Kind::Header:
                drawHeader(painter, x, y, width, line.value);
                ++y;
                break;
                
            case InfoLine::Kind::Field:
                drawField(painter, x, y, width, line.label, line.value);
                ++y;
                break;
        }
    }
    
    return std::min(y, height);
}

void NowPlayingWindow::drawHeader(Painter& painter, int x, int y, int width,
                                  const std::string& text)
{
    painter.setBold(true);
    painter.move(x, y);
    painter.squeezedPrint(text, width);
    painter.setBold(false);
}

void NowPlayingWindow::drawField(Painter& painter, int x, int y, int width,
                                 const std::string& label, const std::string& value)
{
    const int labelWidth = std::min(15, width);
    
    painter.setBold(true);
    painter.move(x, y);
    std::string fullLabel = label + ":";
    fullLabel.resize(labelWidth, ' ');
    painter.squeezedPrint(fullLabel, labelWidth);
    painter.setBold(false);
    
    if (width > labelWidth) {
        painter.move(x + labelWidth, y);
        painter.squeezedPrint(value, width - labelWidth);
    }
}
