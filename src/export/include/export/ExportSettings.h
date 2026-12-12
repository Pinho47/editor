// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "core/Rational.h"
#include <string>

namespace editor::exporter {

struct ExportSettings {
    std::string outputPath;
    int width{1280};
    int height{720};
    core::Rational fps{30, 1};
    int bitrateMbps{50};
     
     
    std::string videoCodec{"h264"};
     
    std::string encoderPreference{"auto"};
     
     
    bool preferHardware{true};
    int sampleRate{48000};
    int audioChannels{2};
    int audioBitrateKbps{192};
    bool enableAudio{true};
    bool intraOnly{false};
};

}
