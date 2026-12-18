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

#include "VisualizerWindow.h"
#include "../lib/KeyEvent.h"
#include "../lib/Painter.h"
#include "../lib/Palette.h"
#include "../lib/Rectangle.h"
#include "../lib/Timer.h"

using namespace ncxmms2;

VisualizerWindow::VisualizerWindow(const std::string& ipcPath, const Rectangle& rect,
                                   Window *parent) :
    Window(rect, parent),
    m_spectrum(ipcPath),
    m_refreshTimer(new Timer(this)),
    m_noDataTicks(0),
    m_showHint(false)
{
    setName("Visualizer");
    SpectrumVisualizer::loadPalette(this, "VisualizerWindow");
    m_refreshTimer->timeout_Connect(&VisualizerWindow::updateSpectrum, this);
}

VisualizerWindow::~VisualizerWindow()
{
    m_refreshTimer->stop();
    m_spectrum.stop();
}

void VisualizerWindow::keyPressedEvent(const KeyEvent& keyEvent)
{
    Window::keyPressedEvent(keyEvent);
}

void VisualizerWindow::paint(const Rectangle& rect)
{
    NCXMMS2_UNUSED(rect);

    Painter painter(this);
    painter.clearWindow();

    if (!m_errorMessage.empty()) {
        painter.move(0, lines() / 2);
        painter.squeezedPrint(m_errorMessage, cols());
        painter.flush();
        return;
    }

    m_spectrum.paint(painter, this, 0, 0, cols(), lines());

    if (m_showHint) {
        static const char hint1[] = "No visualization data.";
        static const char hint2[] =
            "Add 'effect.order.N = visualization' to the XMMS2 config and restart playback.";

        const Palette& currentPalette = palette();
        const Palette::ColorGroup group = hasFocus() ? Palette::GroupActive
                                                      : Palette::GroupInactive;
        painter.setColorPair(currentPalette.color(group, Palette::RoleText),
                             currentPalette.color(group, Palette::RoleBackground));

        const int hint1X = std::max(0, (cols() - int(sizeof(hint1) - 1)) / 2);
        const int hint2X = std::max(0, (cols() - int(sizeof(hint2) - 1)) / 2);
        const int hintY = lines() / 2;

        painter.move(hint1X, hintY);
        painter.printString(hint1);
        painter.move(hint2X, std::min(hintY + 1, lines() - 1));
        painter.squeezedPrint(hint2, cols());
    }

    painter.flush();
}

void VisualizerWindow::showEvent()
{
    m_refreshTimer->stop();
    m_spectrum.stop();
    m_spectrum.reset();
    m_errorMessage.clear();
    m_noDataTicks = 0;
    m_showHint = false;

    if (!m_spectrum.start()) {
        stopWithError(m_spectrum.error());
        return;
    }

    m_refreshTimer->startMs(1000 / m_spectrum.fps());
    updateSpectrum();
}

void VisualizerWindow::updateSpectrum()
{
    if (isHidden()) {
        m_refreshTimer->stop();
        m_spectrum.stop();
        return;
    }

    if (!m_spectrum.isStarted())
        return;

    bool repaint = m_spectrum.update();

    if (m_spectrum.gotData()) {
        m_noDataTicks = 0;
        if (m_showHint) {
            m_showHint = false;
            repaint = true;
        }
    } else {
        ++m_noDataTicks;
        if (!m_showHint && m_noDataTicks >= 2 * m_spectrum.fps()) {
            m_showHint = true;
            repaint = true;
        }
    }

    if (repaint)
        update();
}

void VisualizerWindow::stopWithError(const std::string& message)
{
    m_errorMessage = message.empty() ? "visualization is not available" : message;
    m_spectrum.stop();
    m_refreshTimer->stop();
    update();
}
