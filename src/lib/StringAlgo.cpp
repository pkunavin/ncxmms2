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

#include <algorithm>

#include "StringAlgo.h"

namespace ncxmms2 {

namespace {

constexpr char toLowerAsciiChar(char ch) noexcept
{
    return ch >= 'A' && ch <= 'Z' ? static_cast<char>(ch + ('a' - 'A')) : ch;
}

} // namespace

void toLowerAscii(char *str)
{
    while (*str) {
        *str = toLowerAsciiChar(*str);
        ++str;
    }
}

void toLowerAscii(std::string *str)
{
    std::ranges::transform(*str, str->begin(), toLowerAsciiChar);
}

} // ncxmms2
