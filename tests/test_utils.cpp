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

#include <string_view>
#include "gtest/gtest.h"
#include "Utils.h"

using namespace ncxmms2;

TEST(Utils, GetFileType)
{
    EXPECT_EQ(Utils::FileType::Media, Utils::getFileType("track.mp3"));
    EXPECT_EQ(Utils::FileType::Media, Utils::getFileType(std::string_view("track.FLAC")));
    EXPECT_EQ(Utils::FileType::Playlist, Utils::getFileType("/music/list.m3u"));
    EXPECT_EQ(Utils::FileType::Unknown, Utils::getFileType("noextension"));
    EXPECT_EQ(Utils::FileType::Unknown, Utils::getFileType(".mp3"));
    EXPECT_EQ(Utils::FileType::Unknown, Utils::getFileType("file."));

    for (const char *suffix : {"cue", "m3u", "pls", "asx"})
        EXPECT_EQ(Utils::FileType::Playlist, Utils::getFileType(std::string("file.") + suffix));

    for (const char *suffix : {"mp3", "flac", "ape", "ogg", "wma", "wav", "mp4", "aac", "alac", "mod"})
        EXPECT_EQ(Utils::FileType::Media, Utils::getFileType(std::string("file.") + suffix));
}
