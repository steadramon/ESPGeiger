/*
  Idf5.h - calls the libs still make that idf 5.5 dropped

  Copyright (C) 2026 @steadramon

  This program is free software: you can redistribute it and/or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation, either version 3 of the License, or
  (at your option) any later version.

  This program is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
  GNU General Public License for more details.

  You should have received a copy of the GNU General Public License
  along with this program.  If not, see <https://www.gnu.org/licenses/>.
*/

#ifndef CORIUM_IDF5_H
#define CORIUM_IDF5_H

#include "Corium/Platform/Chip.h"

#if CORIUM_ARDUINO3
#include <soc/io_mux_reg.h>
// NeoPixelBus 2.8.4 on the s3
static inline void gpio_hal_iomux_func_sel(uint32_t reg, uint32_t func) { PIN_FUNC_SELECT(reg, func); }
#endif

#endif
