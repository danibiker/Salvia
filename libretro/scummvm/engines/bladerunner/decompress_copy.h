/* ScummVM - Graphic Adventure Engine
 *
 * ScummVM is the legal property of its developers, whose names
 * are too numerous to list here. Please refer to the COPYRIGHT
 * file distributed with this source distribution.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 */

#ifndef BLADERUNNER_DECOMPRESS_COPY_H
#define BLADERUNNER_DECOMPRESS_COPY_H

#include "common/scummsys.h"

namespace BladeRunner {

/**
 * Copy from the data already decompressed, where src can be right before dst:
 * then the bytes just written are repeated. Reading them back one by one stalls
 * the CPU of some consoles (Xbox 360), so the long runs are copied in blocks.
 */
static inline void decompressCopy(uint8 *dst, const uint8 *src, uint32 count) {
	const size_t distance = dst - src;

	if (count >= 16) {
		if (src > dst || distance >= count) {
			if (src > dst && (size_t)(src - dst) < count) {
				memmove(dst, src, count);
			} else {
				memcpy(dst, src, count);
			}
			return;
		}
		if (distance == 1) {
			memset(dst, *src, count);
			return;
		}
		if (distance > 0) {
			// The available part doubles on each step
			uint32 available = distance;
			while (count > available) {
				memcpy(dst, src, available);
				dst += available;
				count -= available;
				available *= 2;
			}
			memcpy(dst, src, count);
			return;
		}
	}

	while (count--) {
		*dst++ = *src++;
	}
}

} // End of namespace BladeRunner

#endif
