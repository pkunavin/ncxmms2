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

#ifndef SPECTRUMVISUALIZER_H
#define SPECTRUMVISUALIZER_H

#include <memory>
#include <string>
#include <vector>

#include "../lib/Colors.h"

namespace ncxmms2 {

class Painter;
class Window;

namespace xmms2 {
class VisualizationClient;
}

/*  Reusable 16-bands-per-channel PCM spectrum analyzer. It owns the
 *  visualization connection, calculates the FFT and knows how to render
 *  itself into an arbitrary rectangle.
 */
class SpectrumVisualizer
{
public:
    explicit SpectrumVisualizer(const std::string& ipcPath);
    ~SpectrumVisualizer();

    static void loadPalette(Window *window, const std::string& className);

    bool start();
    void stop();
    bool isStarted() const;
    void reset();
    bool update();
    bool gotData() const;
    int fps() const;
    const std::string& error() const;

    void paint(Painter& painter, Window *window,
               int x, int y, int width, int height) const;

private:
    enum
    {
        BandsNumber = 16,
        HistoryFrames = 4096,
        SpectrumFftSize = HistoryFrames,
        SpectrumBins = SpectrumFftSize / 2,
        PcmSamples = 1024,
        MaxPendingChunks = 512
    };

    std::string m_ipcPath;
    std::unique_ptr<xmms2::VisualizationClient> m_client;
    int m_fps;
    float m_peakFalloff;
    int m_idleTicks;
    bool m_gotData;

    std::vector<short> m_leftHistory;
    std::vector<short> m_rightHistory;
    std::vector<float> m_window;
    std::vector<float> m_leftBarHeights;
    std::vector<float> m_rightBarHeights;
    std::vector<float> m_leftPeaks;
    std::vector<float> m_rightPeaks;
    std::vector<int> m_bandFirstBins;
    std::vector<int> m_bandLastBins;

    void appendPcm(const short *pcm, int samples);
    void updateBarHeights(bool newData);
    void computeBandLevels(const short *samples, float *levels);
    bool hasVisibleBars() const;
    void drawBar(Painter& painter, int x, int y, int width, int height,
                 float level, float peak, Window *window) const;
    Color barColor(Window *window, int row, int height) const;
    Color barPeakColor(Window *window) const;
};
} // ncxmms2

#endif // SPECTRUMVISUALIZER_H
