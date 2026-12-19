/**
 *  This file is a part of ncxmms2, an XMMS2 Client.
 *
 *  Copyright (C) 2011-2027 Pavel Kunavin <tusk.kun@gmail.com>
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

#ifndef VISUALIZERWINDOW_H
#define VISUALIZERWINDOW_H

#include <string>

#include "../Visualizer/SpectrumVisualizer.h"
#include "../lib/Window.h"

namespace ncxmms2 {

class Timer;

class VisualizerWindow : public Window
{
public:
    VisualizerWindow(const std::string& ipcPath, const Rectangle& rect,
                     Window *parent = nullptr);
    ~VisualizerWindow();

    virtual void keyPressedEvent(const KeyEvent& keyEvent);

protected:
    virtual void paint(const Rectangle& rect);
    virtual void showEvent();

private:
    SpectrumVisualizer m_spectrum;
    Timer *m_refreshTimer;
    int m_noDataTicks;
    bool m_showHint;
    std::string m_errorMessage;

    void updateSpectrum();
    void stopWithError(const std::string& message);
};
} // ncxmms2

#endif // VISUALIZERWINDOW_H
