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

#include <algorithm>
#include <cmath>
#include <cstring>

#include "SpectrumVisualizer.h"
#include "../Settings.h"
#include "../XmmsUtils/VisualizationClient.h"

#include "../lib/Painter.h"
#include "../lib/Palette.h"
#include "../lib/Window.h"

using namespace ncxmms2;

namespace {

enum
{
    RoleBarLow = Palette::RoleUser,
    RoleBarMid,
    RoleBarHigh,
    RoleBarPeak
};

const float Pi = 3.14159265358979323846f;

const double BandFrequencies[] =
{
    20.0, 31.5, 50.0, 80.0, 125.0, 200.0, 315.0, 500.0,
    800.0, 1250.0, 2000.0, 3150.0, 5000.0, 8000.0, 12500.0, 20000.0
};
const int BandFrequenciesNumber = sizeof(BandFrequencies) / sizeof(BandFrequencies[0]);

const float SpectrumDynamicRangeDb = 60.0f;

const char32_t FullBlock = 0x2588; // █
const char32_t PeakMarker = 0x2500; // ─
const char32_t PartialBlocks[] =
{
    0,
    0x2581, // ▁
    0x2582, // ▂
    0x2583, // ▃
    0x2584, // ▄
    0x2585, // ▅
    0x2586, // ▆
    0x2587  // ▇
};

// In-place radix-2 Cooley-Tukey FFT.
void fft(float *real, float *imag, int n)
{
    for (int i = 1, j = 0; i < n; ++i) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;

        if (i < j) {
            std::swap(real[i], real[j]);
            std::swap(imag[i], imag[j]);
        }
    }

    for (int length = 2; length <= n; length <<= 1) {
        const float angle = -2.0f * Pi / length;
        const float wLengthReal = std::cos(angle);
        const float wLengthImag = std::sin(angle);

        for (int i = 0; i < n; i += length) {
            float wReal = 1.0f;
            float wImag = 0.0f;
            for (int k = 0; k < length / 2; ++k) {
                const float evenReal = real[i + k];
                const float evenImag = imag[i + k];
                const float oddReal = real[i + k + length / 2] * wReal
                                    - imag[i + k + length / 2] * wImag;
                const float oddImag = real[i + k + length / 2] * wImag
                                    + imag[i + k + length / 2] * wReal;

                real[i + k] = evenReal + oddReal;
                imag[i + k] = evenImag + oddImag;
                real[i + k + length / 2] = evenReal - oddReal;
                imag[i + k + length / 2] = evenImag - oddImag;

                const float nextWReal = wReal * wLengthReal - wImag * wLengthImag;
                wImag = wReal * wLengthImag + wImag * wLengthReal;
                wReal = nextWReal;
            }
        }
    }
}

} // namespace

SpectrumVisualizer::SpectrumVisualizer(const std::string& ipcPath) :
    m_ipcPath(ipcPath),
    m_client(new xmms2::VisualizationClient()),
    m_fps(Settings::value("VisualizerScreen", "fps", 40)),
    m_peakFalloff(Settings::value("VisualizerScreen", "peakFalloff", 40) / 100.0f),
    m_idleTicks(0),
    m_gotData(false)
{
    if (m_fps < 1)
        m_fps = 1;
    else if (m_fps > 120)
        m_fps = 120;

    if (m_peakFalloff < 0.0f)
        m_peakFalloff = 0.0f;

    m_leftHistory.assign(HistoryFrames, short(0));
    m_rightHistory.assign(HistoryFrames, short(0));
    m_leftBarHeights.assign(BandsNumber, 0.0f);
    m_rightBarHeights.assign(BandsNumber, 0.0f);
    m_leftPeaks.assign(BandsNumber, 0.0f);
    m_rightPeaks.assign(BandsNumber, 0.0f);

    m_window.resize(SpectrumFftSize);
    for (int i = 0; i < SpectrumFftSize; ++i) {
        m_window[i] = 0.5f - 0.5f * std::cos(2.0f * Pi * i / SpectrumFftSize);
    }

    m_bandFirstBins.resize(BandsNumber);
    m_bandLastBins.resize(BandsNumber);
    const double nyquist = 44100 / 2.0;
    for (int band = 0; band < BandsNumber; ++band) {
        const double center = BandFrequencies[band];
        const double low = band == 0
                           ? center * center / BandFrequencies[1]
                           : std::sqrt(BandFrequencies[band - 1] * center);
        const double high = band + 1 == BandFrequenciesNumber
                            ? nyquist
                            : std::sqrt(center * BandFrequencies[band + 1]);

        int firstBin = int(std::ceil(low * SpectrumFftSize / 44100));
        int lastBin = int(std::ceil(high * SpectrumFftSize / 44100)) - 1;

        firstBin = std::max(1, firstBin);
        lastBin = std::min(SpectrumBins - 1, lastBin);

        if (lastBin < firstBin) {
            int nearestBin = int(std::round(center * SpectrumFftSize / 44100));
            nearestBin = std::max(1, std::min(SpectrumBins - 1, nearestBin));
            firstBin = nearestBin;
            lastBin = nearestBin;
        }

        m_bandFirstBins[band] = firstBin;
        m_bandLastBins[band] = lastBin;
    }
}

SpectrumVisualizer::~SpectrumVisualizer()
{
}

void SpectrumVisualizer::loadPalette(Window *window, const std::string& className)
{
    window->loadPalette(className,
                        {
                            {"BarLow",  RoleBarLow },
                            {"BarMid",  RoleBarMid },
                            {"BarHigh", RoleBarHigh},
                            {"BarPeak", RoleBarPeak}
                        });
}

bool SpectrumVisualizer::start()
{
    if (m_client->isStarted())
        return true;

    if (!m_client->isConnected() && !m_client->connect(m_ipcPath))
        return false;

    return m_client->start();
}

void SpectrumVisualizer::stop()
{
    m_client->stop();
}

bool SpectrumVisualizer::isStarted() const
{
    return m_client->isStarted();
}

void SpectrumVisualizer::reset()
{
    std::fill(m_leftHistory.begin(), m_leftHistory.end(), short(0));
    std::fill(m_rightHistory.begin(), m_rightHistory.end(), short(0));
    std::fill(m_leftBarHeights.begin(), m_leftBarHeights.end(), 0.0f);
    std::fill(m_rightBarHeights.begin(), m_rightBarHeights.end(), 0.0f);
    std::fill(m_leftPeaks.begin(), m_leftPeaks.end(), 0.0f);
    std::fill(m_rightPeaks.begin(), m_rightPeaks.end(), 0.0f);
    m_idleTicks = 0;
    m_gotData = false;
}

bool SpectrumVisualizer::update()
{
    if (!m_client->isStarted())
        return false;

    short chunk[PcmSamples];
    bool newData = false;
    for (int i = 0; i < MaxPendingChunks; ++i) {
        const int read = m_client->chunkGet(chunk, 0, 0);
        if (read < 0)
            return false;
        if (read == 0)
            break;

        appendPcm(chunk, std::min(read, int(PcmSamples)));
        newData = true;
    }

    if (newData) {
        m_idleTicks = 0;
        m_gotData = true;
        updateBarHeights(true);
        return true;
    }

    ++m_idleTicks;

    const int idleTicksLimit = std::max(2, m_fps / 4);
    if (m_idleTicks < idleTicksLimit)
        return false;

    if (!hasVisibleBars())
        return false;

    updateBarHeights(false);
    return true;
}

bool SpectrumVisualizer::gotData() const
{
    return m_gotData;
}

int SpectrumVisualizer::fps() const
{
    return m_fps;
}

const std::string& SpectrumVisualizer::error() const
{
    return m_client->lastError();
}

void SpectrumVisualizer::appendPcm(const short *pcm, int samples)
{
    const int frames = samples / 2;
    if (frames <= 0)
        return;

    if (frames >= HistoryFrames) {
        const int offset = frames - HistoryFrames;
        std::copy(pcm + offset, pcm + offset + HistoryFrames, m_leftHistory.begin());
        std::copy(pcm + frames + offset, pcm + frames + offset + HistoryFrames,
                  m_rightHistory.begin());
        return;
    }

    const int keep = HistoryFrames - frames;
    std::memmove(m_leftHistory.data(), m_leftHistory.data() + frames,
                 keep * sizeof(short));
    std::memmove(m_rightHistory.data(), m_rightHistory.data() + frames,
                 keep * sizeof(short));
    std::copy(pcm, pcm + frames, m_leftHistory.begin() + keep);
    std::copy(pcm + frames, pcm + 2 * frames, m_rightHistory.begin() + keep);
}

void SpectrumVisualizer::updateBarHeights(bool newData)
{
    float leftTargets[BandsNumber] = {0.0f};
    float rightTargets[BandsNumber] = {0.0f};

    if (newData) {
        computeBandLevels(m_leftHistory.data(), leftTargets);
        computeBandLevels(m_rightHistory.data(), rightTargets);
    }

    const float falloff = std::max(0.02f, 2.5f / m_fps);
    const float peakFalloff = m_peakFalloff / m_fps;

    for (int band = 0; band < BandsNumber; ++band) {
        if (leftTargets[band] >= m_leftBarHeights[band])
            m_leftBarHeights[band] = leftTargets[band];
        else
            m_leftBarHeights[band] = std::max(leftTargets[band],
                                              m_leftBarHeights[band] - falloff);

        if (m_leftBarHeights[band] >= m_leftPeaks[band])
            m_leftPeaks[band] = m_leftBarHeights[band];
        else
            m_leftPeaks[band] = std::max(m_leftBarHeights[band],
                                         m_leftPeaks[band] - peakFalloff);

        if (rightTargets[band] >= m_rightBarHeights[band])
            m_rightBarHeights[band] = rightTargets[band];
        else
            m_rightBarHeights[band] = std::max(rightTargets[band],
                                               m_rightBarHeights[band] - falloff);

        if (m_rightBarHeights[band] >= m_rightPeaks[band])
            m_rightPeaks[band] = m_rightBarHeights[band];
        else
            m_rightPeaks[band] = std::max(m_rightBarHeights[band],
                                          m_rightPeaks[band] - peakFalloff);
    }
}

void SpectrumVisualizer::computeBandLevels(const short *samples, float *levels)
{
    float fftReal[SpectrumFftSize];
    float fftImag[SpectrumFftSize];

    for (int i = 0; i < SpectrumFftSize; ++i) {
        fftReal[i] = samples[i] / 32768.0f * m_window[i];
        fftImag[i] = 0.0f;
    }

    fft(fftReal, fftImag, SpectrumFftSize);

    float magnitudes[SpectrumBins];
    for (int bin = 0; bin < SpectrumBins; ++bin) {
        magnitudes[bin] = 2.0f * std::sqrt(fftReal[bin] * fftReal[bin]
                                         + fftImag[bin] * fftImag[bin])
                          / SpectrumFftSize;
    }

    for (int band = 0; band < BandsNumber; ++band) {
        float energy = 0.0f;
        for (int bin = m_bandFirstBins[band]; bin <= m_bandLastBins[band]; ++bin)
            energy += magnitudes[bin] * magnitudes[bin];

        const float amplitude = std::sqrt(energy);
        if (amplitude <= 0.0f) {
            levels[band] = 0.0f;
        } else {
            const float db = 20.0f * std::log10(amplitude);
            levels[band] = std::min(1.0f, std::max(0.0f,
                                                   (db + SpectrumDynamicRangeDb)
                                                   / SpectrumDynamicRangeDb));
        }
    }
}

bool SpectrumVisualizer::hasVisibleBars() const
{
    return std::any_of(m_leftBarHeights.begin(), m_leftBarHeights.end(),
                       [](float level) {return level > 0.0f;})
        || std::any_of(m_rightBarHeights.begin(), m_rightBarHeights.end(),
                       [](float level) {return level > 0.0f;})
        || std::any_of(m_leftPeaks.begin(), m_leftPeaks.end(),
                       [](float level) {return level > 0.0f;})
        || std::any_of(m_rightPeaks.begin(), m_rightPeaks.end(),
                       [](float level) {return level > 0.0f;});
}

void SpectrumVisualizer::paint(Painter& painter, Window *window,
                               int x, int y, int width, int height) const
{
    if (width <= 0 || height <= 0)
        return;

    const int centerGap = width >= 2 * BandsNumber + 2 ? 2 : 0;
    const int groupWidth = (width - centerGap) / 2;
    if (groupWidth <= 0)
        return;

    int barGap = groupWidth >= 3 * BandsNumber ? 1 : 0;
    int barWidth = (groupWidth - (BandsNumber - 1) * barGap) / BandsNumber;
    if (barWidth <= 0) {
        barGap = 0;
        barWidth = groupWidth / BandsNumber;
    }
    if (barWidth <= 0)
        return;

    const int usedWidth = BandsNumber * barWidth + (BandsNumber - 1) * barGap;
    const int leftOffset = (groupWidth - usedWidth) / 2;
    const int leftStart = x + leftOffset;
    const int rightStart = x + width - groupWidth + leftOffset;
    const int stride = barWidth + barGap;

    for (int band = 0; band < BandsNumber; ++band) {
        const int bandX = leftStart + band * stride;
        drawBar(painter, bandX, y, barWidth, height,
                m_leftBarHeights[band], m_leftPeaks[band], window);
        drawBar(painter, rightStart + band * stride, y, barWidth, height,
                m_rightBarHeights[band], m_rightPeaks[band], window);
    }
}

void SpectrumVisualizer::drawBar(Painter& painter, int x, int y, int width,
                                 int height, float level, float peak,
                                 Window *window) const
{
    if (width > 0 && level > 0.0f) {
        int eighths = int(level * height * 8.0f + 0.5f);
        if (eighths > 0) {
            int fullCells = eighths / 8;
            int partialCell = eighths % 8;
            if (fullCells >= height) {
                fullCells = height;
                partialCell = 0;
            }

            for (int row = 0; row < fullCells; ++row) {
                painter.setColor(barColor(window, row, height));
                for (int dx = 0; dx < width; ++dx) {
                    painter.move(x + dx, y + height - 1 - row);
                    painter.printChar(FullBlock);
                }
            }

            if (partialCell > 0) {
                painter.setColor(barColor(window, fullCells, height));
                for (int dx = 0; dx < width; ++dx) {
                    painter.move(x + dx, y + height - 1 - fullCells);
                    painter.printChar(PartialBlocks[partialCell]);
                }
            }
        }
    }

    if (m_peakFalloff > 0.0f && width > 0 && peak > level + 0.001f) {
        int peakEighths = int(peak * height * 8.0f + 0.5f);
        int peakCell = peakEighths / 8;
        if (peakEighths % 8)
            ++peakCell;
        peakCell = std::min(peakCell, height - 1);

        if (peakCell >= 0) {
            painter.setColor(barPeakColor(window));
            for (int dx = 0; dx < width; ++dx) {
                painter.move(x + dx, y + height - 1 - peakCell);
                painter.printChar(PeakMarker);
            }
        }
    }
}

Color SpectrumVisualizer::barColor(Window *window, int row, int height) const
{
    const Palette& palette = window->palette();
    const Palette::ColorGroup group = window->hasFocus() ? Palette::GroupActive
                                                         : Palette::GroupInactive;

    const float position = height > 1 ? float(row) / (height - 1) : 0.0f;
    if (position < 0.5f)
        return palette.color(group, RoleBarLow, ColorGreen);
    if (position < 0.8f)
        return palette.color(group, RoleBarMid, ColorYellow);
    return palette.color(group, RoleBarHigh, ColorRed);
}

Color SpectrumVisualizer::barPeakColor(Window *window) const
{
    const Palette& palette = window->palette();
    const Palette::ColorGroup group = window->hasFocus() ? Palette::GroupActive
                                                         : Palette::GroupInactive;
    return palette.color(group, RoleBarPeak, ColorWhite);
}
