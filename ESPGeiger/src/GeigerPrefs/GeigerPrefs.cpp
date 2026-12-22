/*
  GeigerPrefs.cpp - ESPGeiger's own prefs: counter, lifetime, LED, HV pin.

  Copyright (C) 2025 @steadramon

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
#include "App/MeasureIds.h"
#include "Corium/Module/Module.h"
#include "Corium/Module/Registry.h"
#include "Corium/Prefs/Prefs.h"
#include "GeigerKeys.h"
#include "App/AppKeys.h"
#include "Corium/Logger/Logger.h"
#include "Corium/System/DeviceInfo.h"
#include "Corium/System/PinSafety.h"
#include "Corium/System/FastMillis.h"
#include "Corium/Output/LedSignal.h"
#include "BlipLed/BlipLed.h"
#include "Corium/Output/PulseEngine.h"
#include "App/LedPatterns.h"
#include "Corium/Util/MathUtil.h"
#if M_HAS_COUNTER
#include "Counter/Counter.h"
#include "Counter/CounterMaths.h"
#include "Counter/Tube.h"
#include "GeigerInput/GeigerInput.h"
#endif
#include "Corium/Platform/Chip.h"
#if M_HAS_COUNTER
#if GEIGER_IS_TEST(GEIGER_TYPE)
#include "GeigerInput/GeigerInputTest.h"
#endif
#if GEIGER_IS_UDPRX(GEIGER_TYPE)
#include "GeigerInput/Type/UdpRx.h"
CORIUM_PSTR(IN_P_URCH, UDPRX_CHIPID_PAT);
// Default to modem sleep where multicast still gets in
#if CORIUM_HAS_SLEEP_MCAST
#define UDPRX_RXMODE_DEFAULT "1"
#else
#define UDPRX_RXMODE_DEFAULT "2"
#endif
// Lives in UdpRx.cpp, keeps WiFiUDP.h out of here
extern "C" void udprx_notify_prefs_saved();
#endif
#if GEIGER_IS_GPIO(GEIGER_TYPE)
#include "Corium/Platform/linux/LinuxGpio.h"
#endif
#ifdef CORIUM_LINUX_STATION
#include "Corium/Platform/linux/LinuxMain.h"
#include "GeigerInput/GmcTrial.h"
#endif

CORIUM_PSTR(K_LIFE_EN,        "life_en");
CORIUM_PSTR(K_RX_PIN,         "rx_pin");
CORIUM_PSTR(K_TX_PIN,         "tx_pin");
CORIUM_PSTR(K_PCNT_FILTER,    "pcnt_filter");
CORIUM_PSTR(K_PCNT_PULL,      "pcnt_pull");
CORIUM_PSTR(K_GPIO_CHIP,      "gpio_chip");
CORIUM_PSTR(K_GPIO_EDGE,      "gpio_edge");
CORIUM_PSTR(K_GPIO_PULL,      "gpio_pull");
CORIUM_PSTR(K_COUNT_MODE,     "count_mode");
CORIUM_PSTR(K_COUNT_KEPT,     "count_kept");
CORIUM_PSTR(K_DEBOUNCE,       "debounce");
CORIUM_PSTR(K_PULSE_WIDTH_US, "pulse_width_us");
CORIUM_PSTR(K_CPM_WINDOW,     "cpm_window");
CORIUM_PSTR(K_CPM_MODE,       "cpm_mode");
CORIUM_PSTR(K_TUBE_HDR,       "_tube_hdr");
CORIUM_PSTR(K_TUBE_BOX,       "_tube_box");
CORIUM_PSTR(K_COUNTER_BOX,    "_counter_box");
CORIUM_PSTR(K_DET_HDR,        "_det_hdr");
CORIUM_PSTR(K_DOSE_HDR,       "_dose_hdr");
CORIUM_PSTR(K_COUNT_HDR,      "_count_hdr");
CORIUM_PSTR(K_DEAD_TIME_US,   "dead_time_us");
CORIUM_PSTR(K_BG_USVH,        "bg_usvh");
CORIUM_PSTR(K_QUIET_MIN,      "quiet_min");
CORIUM_PSTR(K_BLIP_LED,       "blip_led");
CORIUM_PSTR(K_BLIP_BRIGHT,    "blip_bright");
CORIUM_PSTR(K_PWM_PIN,        "pwm_pin");
#ifdef CORIUM_LINUX_STATION
CORIUM_PSTR(K_INPUT,          "input");
CORIUM_PSTR(K_TTY,            "tty");
CORIUM_PSTR(K_BAUD,           "baud");
CORIUM_PSTR(K_PROBED,         "probed");
#endif

// Debounce only applies to interrupt counting
#if GEIGER_IS_PULSE(GEIGER_TYPE) && (!defined(USE_PCNT) || defined(PCNT_SELECTABLE))
#define PREF_DEBOUNCE
#endif
// Which rows this build has
#ifndef RXPIN_BLOCKED
#define PREF_RX_PIN
#endif
#if defined(GEIGER_TXPIN) && GEIGER_TXPIN != -1 && !defined(TXPIN_BLOCKED)
#define PREF_TX_PIN
#endif
#if GEIGER_TYPE == GEIGER_TYPE_TEST || GEIGER_TYPE == GEIGER_TYPE_TESTPULSE
#define PREF_PULSE_WIDTH
#endif
#if !defined(GEIGER_MODEL_FIXED) && !GEIGER_IS_TEST(GEIGER_TYPE)
#define PREF_MODEL
#endif

// pin and serial type need a reboot

class CounterPrefs : public corium::Module {
public:
  const char* name() override { return PSTR("counter"); }
  uint8_t priority() override { return CORIUM_PRIORITY_HARDWARE - 1; }  // counter pins claimed first
  uint8_t displayOrder() override { return 12; }
  const corium::PrefGroup* prefsGroup() override;
#if defined(PCNT_SELECTABLE) || defined(CORIUM_LINUX_STATION)
  const corium::PrefShow* prefsShow() override;
#endif
  void onPrefsLoaded() override;
  void onPrefsSaved() override;
  corium::LegacyRows legacyAliases() override;
};

static CounterPrefs counterprefs;
CORIUM_REGISTER_MODULE(counterprefs)

// unused labels drop out of the build
CORIUM_PSTR(IN_L_STY, "Serial type");
#ifdef CORIUM_LINUX_STATION
CORIUM_PSTR(IN_L_INP, "Counts from");
CORIUM_PSTR(IN_O_INP, "Not chosen|Serial|UDP receiver|GPIO line");
CORIUM_PSTR(IN_H_INP, "Nothing counts or is shared until one is chosen");
CORIUM_PSTR(IN_L_TTY, "Serial port");
CORIUM_PSTR(IN_H_TTY, "A name in /dev/serial/by-id. Blank = the --geiger-tty option, else the one port udev links in /dev/espgeiger");
CORIUM_PSTR(IN_P_TTY, "/dev/serial/by-id/[A-Za-z0-9._:\\-]+");
CORIUM_PSTR(IN_L_BAU, "Baud");
CORIUM_PSTR(IN_H_BAU, "0 = the serial type's own");
#endif
CORIUM_PSTR(IN_L_CPW, "CPM window (CPM-only counters)");
CORIUM_PSTR(IN_H_CPW, "Window (s). Lower = responsive, higher = smooth");
#if GEIGER_IS_GPIO(GEIGER_TYPE)
CORIUM_PSTR(IN_L_RXP, "GPIO line");
CORIUM_PSTR(IN_H_RXP, "Number on the chip below, a Pi's BCM number. -1 = off");
CORIUM_PSTR(IN_L_GCH, "GPIO chip");
CORIUM_PSTR(IN_H_GCH, "Blank = the board's own. A number (4), gpiochip4, a /dev path, or part of its label");
CORIUM_PSTR(IN_L_GED, "GPIO edge");
CORIUM_PSTR(IN_O_GED, "Falling|Rising|Both");
CORIUM_PSTR(IN_H_GED, "Falling is the usual. Both counts every pulse twice.");
CORIUM_PSTR(IN_L_GPL, "GPIO pull");
CORIUM_PSTR(IN_O_GPL, "As the board has it|Pull-up|Pull-down");
#else
CORIUM_PSTR(IN_L_RXP, "RX pin");
#define IN_H_RXP nullptr
#endif
CORIUM_PSTR(IN_L_TXP, "TX pin");
CORIUM_PSTR(IN_L_PCF, "PCNT filter");
CORIUM_PSTR(IN_H_PCF, "Hardware mode. Ignores pulses under N x 12.5 ns (200 = 2.5 us), 0 = off");
CORIUM_PSTR(IN_L_PCP, "PCNT pull");
CORIUM_PSTR(IN_O_PCP, "None|Pull-up|Pull-down");
CORIUM_PSTR(IN_L_CNT, "Count with");
CORIUM_PSTR(IN_O_CNT, "Hardware|Interrupt");
CORIUM_PSTR(IN_H_CNT, "Hardware uses the chip's pulse counter. Interrupt counts in software, with the Debounce filter");
CORIUM_PSTR(IN_L_DBN, "Debounce (us)");
CORIUM_PSTR(IN_H_DBN, "Filters electrical noise, 100-300 typical");
CORIUM_PSTR(IN_L_PWU, "Pulse width");
CORIUM_PSTR(IN_H_PWU, "Simulated pulse width (us)");
CORIUM_PSTR(IN_L_DTU, "Tube dead time (us)");
CORIUM_PSTR(IN_H_DTU, "From the datasheet, 0 = off. SBM-20 = 190");
CORIUM_PSTR(IN_L_CMM, "CPM mode");
CORIUM_PSTR(IN_O_CMM, "Fast start|Live ring|Fixed 60s|Bucket|Adaptive fast");
CORIUM_PSTR(IN_L_DET, "Input");
CORIUM_PSTR(IN_L_DOSE, "Dose &amp; alarms");
CORIUM_PSTR(IN_L_COUNT, "Counting");
CORIUM_PSTR(IN_L_TUB, "Tube");
CORIUM_PSTR(IN_H_TUB, "Sent to ESPGeiger Stations");
CORIUM_PSTR(IN_L_GMD, "Geiger model");
CORIUM_PSTR(IN_L_CTR, "Counter");
CORIUM_PSTR(IN_H_GMD, "Your counter's name, e.g. GC10, ESPGeiger-HW");
CORIUM_PSTR(IN_L_THD, "Tube detects");
CORIUM_PSTR(IN_L_TBA, "\xCE\xB1 Alpha");
CORIUM_PSTR(IN_H_TBA, "Detects alpha radiation");
CORIUM_PSTR(IN_L_TBB, "\xCE\xB2 Beta");
CORIUM_PSTR(IN_H_TBB, "Detects beta radiation");
CORIUM_PSTR(IN_L_TBG, "\xCE\xB3 Gamma");
CORIUM_PSTR(IN_H_TBG, "Detects gamma radiation");
CORIUM_PSTR(IN_L_URMD, "Source mode");
CORIUM_PSTR(IN_O_URMD, "Specific device|Sum all sources");
CORIUM_PSTR(IN_H_URMD, "Specific: source chip ID below, blank = first source heard");
CORIUM_PSTR(IN_L_URCH, "Source chip ID");
CORIUM_PSTR(IN_H_URCH, "6-hex chip ID of the source, Specific mode only");
CORIUM_PSTR(IN_L_URGP, "Group / listen IP");
CORIUM_PSTR(IN_H_URGP, "239.x = multicast, else unicast listen");
CORIUM_PSTR(IN_L_URRM, "RX sleep");
CORIUM_PSTR(IN_O_URRM, "Light (low power)|Modem (balanced)|None (always on)");
#ifdef NO_PCNT_ENV
#define COUNT_MODE_DEF "1"   // _no_pcnt envs
#else
#define COUNT_MODE_DEF "0"
#endif
CORIUM_PSTR(CT_L_RAT, "Dose ratio");
CORIUM_PSTR(CT_H_RAT, "CPM per uSv/h");
CORIUM_PSTR(CT_L_WRN, "Warning CPM");
CORIUM_PSTR(CT_H_OFF, "0 = off");
CORIUM_PSTR(CT_L_ALR, "Alert CPM");
CORIUM_PSTR(CT_L_LE,  "Track lifetime");
CORIUM_PSTR(CT_H_LE,  "Keep lifetime clicks and dose across restarts");
CORIUM_PSTR(CT_L_BG,  "Background (uSv/h)");
CORIUM_PSTR(CT_H_BG,  "Typical background here, 0.01-1. Use 0.1 if unsure.");
CORIUM_PSTR(CT_L_QM,  "No count warning after (min)");
CORIUM_PSTR(CT_H_QM,  "At least this long with no counts. Slow tubes need more.");

// a -D one is the row default too
#if defined(USE_PCNT) && !defined(PCNT_FILTER)
#define PCNT_FILTER 200
#endif

static const corium::Pref COUNTER_PREF_ITEMS[] PROGMEM = {
  // Tube first, its own box, then the counter's
#ifdef PREF_MODEL
  {K_TUBE_BOX,        IN_L_TUB, nullptr, nullptr, nullptr, 0, 0, 0, corium::P_BOX, 0},
  {EG_K_TUBE,         IN_L_TUB, IN_H_TUB, "0", TUBE_OPTS, 0, Tube::COUNT - 1, 0, corium::P_ENUM, 0},
  {EG_K_GEIGER_MODEL, IN_L_GMD, IN_H_GMD, GEIGER_MODEL, nullptr, 0, 0, CORIUM_NAME_MAX, corium::P_STRING, 0},
  {K_TUBE_HDR,        IN_L_THD, nullptr, nullptr, nullptr, 0, 0, 0, corium::P_LABEL, 0},
  {EG_K_TUBE_ALPHA,   IN_L_TBA, IN_H_TBA, "0", nullptr, 0, 0, 0, corium::P_BOOL, corium::P_INLINE},
  {EG_K_TUBE_BETA,    IN_L_TBB, IN_H_TBB, "0", nullptr, 0, 0, 0, corium::P_BOOL, corium::P_INLINE},
  {EG_K_TUBE_GAMMA,   IN_L_TBG, IN_H_TBG, "0", nullptr, 0, 0, 0, corium::P_BOOL, corium::P_INLINE},
  {K_COUNTER_BOX,     IN_L_CTR, nullptr, nullptr, nullptr, 0, 0, 0, corium::P_BOX, 0},
#endif
  // only with a row under it
#if GEIGER_IS_SERIAL(GEIGER_TYPE) || GEIGER_IS_UDPRX(GEIGER_TYPE) || defined(PREF_RX_PIN)
  {K_DET_HDR,         IN_L_DET, nullptr, nullptr, nullptr, 0, 0, 0, corium::P_HEADER, 0},
#endif
#ifdef CORIUM_LINUX_STATION
  {K_INPUT,           IN_L_INP, IN_H_INP, "0", IN_O_INP, 0, 3, 0, corium::P_ENUM, corium::P_REBOOT},
#endif
  // Source selector
#if GEIGER_IS_SERIAL(GEIGER_TYPE)
  {EG_K_SERIAL_TYPE,  IN_L_STY, nullptr, STR(GEIGER_SERIALTYPE), SerialFormat::TYPE_OPTS,
   GEIGER_STYPE_GC10, GEIGER_STYPE_MAX, 0, corium::P_ENUM, corium::P_REBOOT},
#ifdef CORIUM_LINUX_STATION
  {K_TTY,             IN_L_TTY, IN_H_TTY, "", IN_P_TTY, 0, 0, 128, corium::P_STRING, corium::P_REBOOT | corium::P_LOCAL},
  {K_BAUD,            IN_L_BAU, IN_H_BAU, "0", nullptr, 0, 4000000, 0, corium::P_UINT, corium::P_ADVANCED | corium::P_REBOOT},
  {K_PROBED,          nullptr, nullptr, "0", nullptr, 0, 1, 0, corium::P_BOOL, corium::P_HIDDEN | corium::P_LOCAL},
#endif
#endif
  // UDP source, no pins
#ifdef CORIUM_LINUX
#define URRM_FLAGS (corium::P_ADVANCED | corium::P_HIDDEN)   // no radio on a host
#else
#define URRM_FLAGS corium::P_ADVANCED
#endif
#if GEIGER_IS_UDPRX(GEIGER_TYPE)
  {EG_K_UDPRX_MODE,   IN_L_URMD, IN_H_URMD, "0",                  IN_O_URMD,   0, 1,     0,  corium::P_ENUM,   0},
  {EG_K_UDPRX_CHIPID, IN_L_URCH, IN_H_URCH, "",                   IN_P_URCH,   0, 0,     CHIPID_LEN,  corium::P_STRING, 0},
  {EG_K_UDPRX_GROUP,  IN_L_URGP, IN_H_URGP, UDPRX_DEFAULT_GROUP, EG_P_IP,      0, 0,     CORIUM_IPV4_MAX, corium::P_STRING, corium::P_ADVANCED},
  {EG_K_UDPRX_PORT,   EG_L_PRT,  nullptr,   STR(UDPRX_DEFAULT_PORT), nullptr,  1, 65535, 0,  corium::P_UINT,   corium::P_ADVANCED},
  {EG_K_UDPRX_RXMODE, IN_L_URRM, nullptr,   UDPRX_RXMODE_DEFAULT, IN_O_URRM,   0, 2,     0,  corium::P_ENUM,   URRM_FLAGS},
#endif
  // Pins
#ifdef PREF_RX_PIN
  {K_RX_PIN,          IN_L_RXP, IN_H_RXP, STR(GEIGER_RXPIN), nullptr, -1, MAX_GPIO_PIN, 0, corium::P_INT, corium::P_REBOOT | corium::P_PIN | corium::P_PIN_IRQ},
#endif
#if GEIGER_IS_GPIO(GEIGER_TYPE)
  {K_GPIO_CHIP,       IN_L_GCH, IN_H_GCH, "", nullptr, 0, 0, sizeof(LinuxGpioCfg::chip) - 1, corium::P_STRING, corium::P_ADVANCED | corium::P_REBOOT},
  {K_GPIO_EDGE,       IN_L_GED, IN_H_GED, "0", IN_O_GED, 0, 2, 0, corium::P_ENUM, corium::P_ADVANCED | corium::P_REBOOT},
  {K_GPIO_PULL,       IN_L_GPL, nullptr,  "0", IN_O_GPL, 0, 2, 0, corium::P_ENUM, corium::P_ADVANCED | corium::P_REBOOT},
#endif
#ifdef PREF_TX_PIN
  {K_TX_PIN,          IN_L_TXP, nullptr, STR(GEIGER_TXPIN), nullptr, -1, MAX_GPIO_PIN, 0, corium::P_INT, corium::P_ADVANCED | corium::P_REBOOT | corium::P_PIN_OUT},
#endif
  // Conversion and alarms
  {K_DOSE_HDR,        IN_L_DOSE, nullptr, nullptr, nullptr, 0, 0, 0, corium::P_HEADER, 0},
  {EG_K_RATIO,        CT_L_RAT, CT_H_RAT, STR(GEIGER_RATIO), nullptr, 1, 100000, 0, corium::P_FLOAT, 0},
  {EG_K_WARN,         CT_L_WRN, CT_H_OFF, STR(GEIGER_WARN_CPM), nullptr, 0, 9999, 0,  corium::P_UINT,   0},
  {EG_K_ALERT,        CT_L_ALR, CT_H_OFF, STR(GEIGER_ALERT_CPM), nullptr, 0, 9999, 0,  corium::P_UINT,   0},
  {K_LIFE_EN,         CT_L_LE,  CT_H_LE,  "1",     nullptr, 0, 1,    0,  corium::P_BOOL,   corium::P_ADVANCED},
  {K_BG_USVH,         CT_L_BG,  CT_H_BG,  STR(GEIGER_ASSUMED_BG_USVH), nullptr, 0, 1, 0, corium::P_FLOAT, corium::P_ADVANCED},
  {K_QUIET_MIN,       CT_L_QM,  CT_H_QM,  STR(GEIGER_QUIET_MIN), nullptr, 5, 360, 0, corium::P_UINT, corium::P_ADVANCED},
  // Signal conditioning, all advanced
  {K_COUNT_HDR,       IN_L_COUNT, nullptr, nullptr, nullptr, 0, 0, 0, corium::P_HEADER, corium::P_ADVANCED},
#ifdef PCNT_SELECTABLE
  {K_COUNT_MODE,      IN_L_CNT, IN_H_CNT, COUNT_MODE_DEF, IN_O_CNT, 0, 1, 0, corium::P_ENUM, corium::P_ADVANCED | corium::P_REBOOT},
#endif
#ifdef NO_PCNT_ENV
  {K_COUNT_KEPT,      nullptr,  nullptr,  "0", nullptr, 0, 1, 0, corium::P_BOOL, corium::P_HIDDEN | corium::P_LOCAL},
#endif
#ifdef USE_PCNT
  {K_PCNT_FILTER,     IN_L_PCF, IN_H_PCF, STR(PCNT_FILTER), nullptr, 0, 1023, 0, corium::P_UINT, corium::P_ADVANCED},
  {K_PCNT_PULL,       IN_L_PCP, nullptr,  STR(PCNT_PIN_PULL_DEFAULT), IN_O_PCP, 0, 2, 0, corium::P_ENUM, corium::P_ADVANCED},
#endif
#ifdef PREF_DEBOUNCE
  {K_DEBOUNCE,       IN_L_DBN, IN_H_DBN, STR(GEIGER_DEBOUNCE), nullptr, 0, 10000, 0, corium::P_UINT, corium::P_ADVANCED},
#endif
#ifdef PREF_PULSE_WIDTH
  {K_PULSE_WIDTH_US,  IN_L_PWU, IN_H_PWU, STR(GEIGER_PULSE_WIDTH), nullptr, 10, 2000, 0, corium::P_UINT, corium::P_ADVANCED},
#endif
  // CPM calculation
#if GEIGER_IS_SERIAL(GEIGER_TYPE)
  {K_CPM_WINDOW,      IN_L_CPW, IN_H_CPW, "30", nullptr, 1, 60, 0, corium::P_UINT, corium::P_SLIDER | corium::P_ADVANCED | corium::P_REBOOT},
#endif
  {K_CPM_MODE,        IN_L_CMM, nullptr, "3", IN_O_CMM, 0, 4, 0, corium::P_ENUM, corium::P_ADVANCED},
#if GEIGER_IS_PULSE(GEIGER_TYPE)
  {K_DEAD_TIME_US,    IN_L_DTU, IN_H_DTU, STR(GEIGER_DEAD_TIME_DEFAULT), nullptr, 0, 1000, 0, corium::P_UINT, corium::P_ADVANCED},
#endif
};

static const corium::PrefGroup COUNTER_PREF_GROUP PROGMEM = {
  "counter", "Counter", 1,
  COUNTER_PREF_ITEMS,
  sizeof(COUNTER_PREF_ITEMS) / sizeof(COUNTER_PREF_ITEMS[0]),
  corium::P_CAT_INPUT,
};

const corium::PrefGroup* CounterPrefs::prefsGroup() { return &COUNTER_PREF_GROUP; }

#ifdef CORIUM_LINUX_STATION
// rows per input, the bit is the Input value
CORIUM_PSTR(IN_W_INP, "counter.input");
static const uint16_t SHOW_SER  = 1u << GEIGER_IN_SERIAL;
static const uint16_t SHOW_UDP  = 1u << GEIGER_IN_UDPRX;
static const uint16_t SHOW_GPIO = 1u << GEIGER_IN_GPIO;

static const corium::PrefShow COUNTER_SHOW[] PROGMEM = {
  {EG_K_SERIAL_TYPE,  IN_W_INP, SHOW_SER},
  {K_TTY,             IN_W_INP, SHOW_SER},
  {K_BAUD,            IN_W_INP, SHOW_SER},
  {K_CPM_WINDOW,      IN_W_INP, SHOW_SER},
  {EG_K_UDPRX_MODE,   IN_W_INP, SHOW_UDP},
  {EG_K_UDPRX_CHIPID, IN_W_INP, SHOW_UDP},
  {EG_K_UDPRX_GROUP,  IN_W_INP, SHOW_UDP},
  {EG_K_UDPRX_PORT,   IN_W_INP, SHOW_UDP},
  {EG_K_UDPRX_RXMODE, IN_W_INP, SHOW_UDP},
  {K_RX_PIN,          IN_W_INP, SHOW_GPIO},
  {K_GPIO_CHIP,       IN_W_INP, SHOW_GPIO},
  {K_GPIO_EDGE,       IN_W_INP, SHOW_GPIO},
  {K_GPIO_PULL,       IN_W_INP, SHOW_GPIO},
  {K_DEBOUNCE,        IN_W_INP, SHOW_GPIO},
  {K_DEAD_TIME_US,    IN_W_INP, SHOW_GPIO},
  {},
};

const corium::PrefShow* CounterPrefs::prefsShow() { return COUNTER_SHOW; }
#elif defined(PCNT_SELECTABLE)
// rows per count mode
CORIUM_PSTR(IN_W_CNT, "counter.count_mode");
static const uint16_t SHOW_PCNT = 1u << 0;
static const uint16_t SHOW_ISR  = 1u << 1;

static const corium::PrefShow COUNTER_SHOW[] PROGMEM = {
  {K_PCNT_FILTER, IN_W_CNT, SHOW_PCNT},
  {K_DEBOUNCE,    IN_W_CNT, SHOW_ISR},
  {},
};

const corium::PrefShow* CounterPrefs::prefsShow() { return COUNTER_SHOW; }
#endif

#if GEIGER_IS_GPIO(GEIGER_TYPE)
// --geiger-gpio options fill the rows while no line is set, then the rows rule. Input reads the program's struct,
// filled from the rows here, boot only
static void gpio_rows() {
  LinuxGpioCfg& c = lx_gpio_cfg();
  if (c.line >= 0 && corium::Prefs::getInt("counter", K_RX_PIN) < 0) {
    char n[12];
    bool ok = true;
    snprintf(n, sizeof(n), "%d", c.line);
    ok = corium::Prefs::put("counter", K_RX_PIN, n) && ok;
    ok = corium::Prefs::put("counter", K_GPIO_CHIP, c.chip) && ok;
    snprintf(n, sizeof(n), "%d", (int)c.edge);
    ok = corium::Prefs::put("counter", K_GPIO_EDGE, n) && ok;
    snprintf(n, sizeof(n), "%d", (int)c.bias);
    ok = corium::Prefs::put("counter", K_GPIO_PULL, n) && ok;
    if (!ok || !corium::Prefs::commit(false)) corium::Log::console(PSTR("Counter: the GPIO options were not kept (%s)"), corium::Prefs::refused() ? corium::Prefs::refused() : PSTR("write failed"));
  }
  snprintf(c.chip, sizeof(c.chip), "%s", corium::Prefs::getString("counter", K_GPIO_CHIP));
  c.edge = (LinuxGpio::Edge)corium::Prefs::getUInt("counter", K_GPIO_EDGE);
  c.bias = (LinuxGpio::Bias)corium::Prefs::getUInt("counter", K_GPIO_PULL);
}
#endif

// Pins and count mode are only read at boot, the isr and port keep what they started with
#if defined(PREF_RX_PIN) || defined(PCNT_SELECTABLE) || defined(PREF_TX_PIN)
static void boot_pins() {
  static bool s_set = false;
  if (s_set) return;
  s_set = true;
#ifdef PCNT_SELECTABLE
  gcounter.input()->use_pcnt(corium::Prefs::getUInt("counter", K_COUNT_MODE) == 0);
#endif
#if GEIGER_IS_GPIO(GEIGER_TYPE)
  gpio_rows();
#endif
#ifdef PREF_RX_PIN
#ifdef CORIUM_LINUX_STATION
  if (gcounter.chosen() == GEIGER_IN_GPIO)
#endif
  gcounter.set_rx_pin((int)corium::Prefs::getInt("counter", K_RX_PIN));
#endif
#ifdef PREF_TX_PIN
  gcounter.set_tx_pin((int)corium::Prefs::getInt("counter", K_TX_PIN));
#endif
#ifdef NO_PCNT_ENV
  // Stored so a plain bin keeps the interrupt, not over a damaged file
  // Committed here, a save's callback can't commit
  if (corium::Prefs::getBool("counter", K_COUNT_KEPT) || corium::Prefs::damaged("counter")) return;
  if (!corium::Prefs::put("counter", K_COUNT_KEPT, "1") || !corium::Prefs::commit(false))
    corium::Log::console(PSTR("Counter: interrupt not kept, next boot tries again"));
#endif
}
#else
static void boot_pins() {}   // none on this build
#endif

#ifdef CORIUM_LINUX_STATION
// --geiger-input, --geiger-serial-type: 0 = not given
static uint8_t s_opt_input = 0;
static uint8_t s_opt_stype = 0;

struct StypeName { const char* name; uint8_t type; };
static const StypeName STYPES[] = {
  {"gc10", GEIGER_STYPE_GC10}, {"gc10nx", GEIGER_STYPE_GC10NX}, {"mightyohm", GEIGER_STYPE_MIGHTYOHM},
  {"espgeiger", GEIGER_STYPE_ESPGEIGER}, {"template", GEIGER_STYPE_TEMPLATE}, {"gmc", GEIGER_STYPE_GMC},
};

static uint8_t input_named(const char* v) {
  if (!strcmp(v, "serial")) return GEIGER_IN_SERIAL;
  if (!strcmp(v, "udp")) return GEIGER_IN_UDPRX;
  if (!strcmp(v, "gpio")) return GEIGER_IN_GPIO;
  return GEIGER_IN_NONE;
}

static uint8_t stype_named(const char* v) {
  for (const StypeName& s : STYPES) {
    if (!strcmp(v, s.name)) return s.type;
  }
  return 0;
}

// false: not a counter option, or not a value it takes
bool lx_app_opt(const char* o, const char* v) {
  if (!strcmp(o, "--geiger-input")) {
    s_opt_input = input_named(v);
    return s_opt_input != 0;
  }
  if (!strcmp(o, "--geiger-serial-type")) {
    s_opt_stype = stype_named(v);
    return s_opt_stype != 0;
  }
  return false;
}

// udev's one counter port, when no row or option names one
static char s_udev[64];
static bool s_udev_serial = false;   // Serial takes its port from LX_PORT_DIR
static const char* s_trial = nullptr;

// before every open, so a late plug-in is found
static bool udev_find(char* path, size_t cap) {
  return lx_ports(LX_PORT_DIR, path, cap) == 1 && path[0];
}

// nothing chosen, never tried: the trial asks the one port once
static void trial_port() {
  if (lx_ports(LX_PORT_DIR, s_udev, sizeof(s_udev)) == 1 && s_udev[0] && !corium::Prefs::getBool("counter", K_PROBED)) s_trial = s_udev;
}

const char* lx_trial_port() { return s_trial; }

// why Serial has no port, as it is now
const char* lx_port_note() {
  if (!s_udev_serial) return "";
  char p[8];
  const size_t n = lx_ports(LX_PORT_DIR, p, sizeof(p));   // only the count
  return n > 1 ? "several counter ports found, set the Serial port" : n ? "" : "no counter port found yet, plug it in or set the Serial port";
}

// the Input row of /info
void lx_input_text(char* buf, size_t cap) {
  static const char* const NAMES[] = {"not chosen, Config &gt; Input", "Serial", "UDP receiver", "GPIO line"};
  const uint8_t in = gcounter.chosen();
  const char* note = in == GEIGER_IN_SERIAL ? lx_port_note() : "";
  snprintf(buf, cap, "%s%s%s", NAMES[in < sizeof(NAMES) / sizeof(NAMES[0]) ? in : 0], note[0] ? ", " : "", note);
}

// mark before the open, a crash must not retry
bool lx_trial_mark() {
  return corium::Prefs::put("counter", K_PROBED, "1") && corium::Prefs::commit(false);
}

// a GMC answered: Serial, GMC, its port by name, its baud when it is not the type's own
bool lx_trial_found(const char* path, uint32_t baud) {
  char n[12];
  char by[96];
  bool ok = corium::Prefs::put("counter", K_INPUT, "1");
  snprintf(n, sizeof(n), "%u", GEIGER_STYPE_GMC);
  ok = corium::Prefs::put("counter", EG_K_SERIAL_TYPE, n) && ok;
  if (baud != LX_TRIAL_BAUDS[0]) {
    snprintf(n, sizeof(n), "%lu", (unsigned long)baud);
    ok = corium::Prefs::put("counter", K_BAUD, n) && ok;
  }
  // no by-id name: the row stays blank and the udev port is used
  if (lx_byid(LX_BYID_DIR, path, by, sizeof(by)) && !corium::Prefs::put("counter", K_TTY, by))
    corium::Log::console(PSTR("Counter: the port name %s was not kept, the udev port is used"), by);
  ok = ok && corium::Prefs::commit(false);
  if (!ok) corium::Log::console(PSTR("Counter: the GMC on %s was found, the settings were not kept"), path);
  else corium::Log::console(PSTR("Counter: a GMC on %s, the input is Serial, restarting"), path);
  return ok;
}

// options fill empty rows only, a clash is logged. Once a run
static bool s_filled = false;

// rows the options wrote: one commit for all
struct Kept {
  bool put = false;
  bool ok = true;
};

static void put_row(const char* key, uint32_t v, Kept& k) {
  char n[12];
  snprintf(n, sizeof(n), "%lu", (unsigned long)v);
  k.ok = corium::Prefs::put("counter", key, n) && k.ok;
  k.put = true;
}

// the input in force: the row, else the options'
static uint8_t fill_input(uint8_t want, Kept& k) {
  const uint8_t have = (uint8_t)corium::Prefs::getUInt("counter", K_INPUT);
  if (have) {
    if (want && want != have) corium::Log::console(PSTR("Counter: the options say input %u, the Input row is %u and stays"), want, have);
    return have;
  }
  if (!want) return 0;
  put_row(K_INPUT, want, k);
  if (want == GEIGER_IN_SERIAL && s_opt_stype) put_row(EG_K_SERIAL_TYPE, s_opt_stype, k);
  return want;
}

static void fill_baud(Kept& k) {
  const uint32_t baud = lx_opt_baud();
  const uint32_t row = corium::Prefs::getUInt("counter", K_BAUD);
  if (baud && !row) put_row(K_BAUD, baud, k);
  else if (baud && baud != row) corium::Log::console(PSTR("Counter: --geiger-baud %lu is not used, the Baud row is %lu"), (unsigned long)baud, (unsigned long)row);
}

// the row's port, else the option's, else the one udev tagged
static void fill_port(const char* tty, uint8_t input) {
  const char* row_tty = corium::Prefs::getString("counter", K_TTY);
  if (row_tty[0] && tty && strcmp(row_tty, tty)) corium::Log::console(PSTR("Counter: --geiger-tty %s is not used, the Serial port row is %s"), tty, row_tty);
  const char* port = row_tty[0] ? row_tty : tty;
  lx_gser_set(port, corium::Prefs::getUInt("counter", K_BAUD));
  if (port) return;
  if (input == GEIGER_IN_SERIAL) {
    s_udev_serial = true;
    lx_gser_find(udev_find, LX_PORT_DIR);
  } else if (!input) {
    trial_port();
  }
}

// the options into the rows, then the port
static void fill_rows() {
  if (s_filled) return;
  s_filled = true;
  const char* tty = lx_opt_tty();
  uint8_t want = s_opt_input;
  if (!want && tty) want = GEIGER_IN_SERIAL;
  if (!want && lx_gpio_cfg().line >= 0) want = GEIGER_IN_GPIO;
  Kept k;
  const uint8_t input = fill_input(want, k);
  if (!input) corium::Log::console(PSTR("Counter: no input chosen, nothing is counted: Config > Input"));
  fill_baud(k);
  if (k.put && (!k.ok || !corium::Prefs::commit(false))) {
    corium::Log::console(PSTR("Counter: the options were not kept (%s)"), corium::Prefs::refused() ? corium::Prefs::refused() : PSTR("write failed"));
  }
  fill_port(tty, input);
}

// the Input row at boot, after the options
static uint8_t boot_input() {
  fill_rows();
  return (uint8_t)corium::Prefs::getUInt("counter", K_INPUT);
}

// rows the chosen input has no use for
static const char* model_row(const char* m) { return gcounter.chosen() == GEIGER_IN_UDPRX ? "" : m; }   // the receiver names itself
static uint32_t dead_row(uint32_t d) { return gcounter.chosen() == GEIGER_IN_GPIO ? d : 0; }   // a tube's, not a counter's
#endif

#if GEIGER_IS_SERIAL(GEIGER_TYPE)
static void serial_window() {
#ifdef CORIUM_LINUX_STATION
  if (gcounter.chosen() != GEIGER_IN_SERIAL) return;
#endif
  uint8_t type = (uint8_t)corium::Prefs::getUInt("counter", EG_K_SERIAL_TYPE);
  uint8_t window = (uint8_t)corium::Prefs::getUInt("counter", K_CPM_WINDOW);
  if (SerialFormat::has_cps(type)) window = GEIGER_CPM_COUNT;
  gcounter.set_cpm_window(window);
}
#endif

void CounterPrefs::onPrefsLoaded() {
#ifdef CORIUM_LINUX_STATION
  gcounter.pick(boot_input());   // first: what follows is for the input it built
#endif
#if GEIGER_IS_SERIAL(GEIGER_TYPE)
  serial_window();
#endif
  boot_pins();
#ifdef USE_PCNT
  gcounter.set_pcnt_filter((int)corium::Prefs::getUInt("counter", K_PCNT_FILTER));
  gcounter.apply_pcnt_filter();
  gcounter.set_pin_pull((int)corium::Prefs::getUInt("counter", K_PCNT_PULL));
#endif
#ifdef PREF_DEBOUNCE
  gcounter.set_debounce((int)corium::Prefs::getUInt("counter", K_DEBOUNCE));
#endif
#ifdef PREF_PULSE_WIDTH
  set_pulse_width_us((int)corium::Prefs::getUInt("counter", K_PULSE_WIDTH_US));
#endif
#ifdef PREF_MODEL
  {
    const char* m = corium::Prefs::getString("counter", EG_K_GEIGER_MODEL);
#ifdef CORIUM_LINUX_STATION
    m = model_row(m);
#endif
    if (m[0] != '\0') Tube::set_model(m);
  }
#endif
#if GEIGER_IS_PULSE(GEIGER_TYPE)
  {
    uint32_t dead = corium::Prefs::getUInt("counter", K_DEAD_TIME_US);
#ifdef CORIUM_LINUX_STATION
    dead = dead_row(dead);
#endif
#ifdef PREF_DEBOUNCE
    // With interrupts nothing counts inside the debounce either. 0 dead time stays off
    uint32_t dbn = corium::Prefs::getUInt("counter", K_DEBOUNCE);
    if (dead && dbn > dead && !gcounter.has_pcnt()) dead = dbn;
#endif
    gcounter.set_dead_time_us((uint16_t)dead);
  }
#endif
  gcounter.set_cpm_mode((uint8_t)corium::Prefs::getUInt("counter", K_CPM_MODE));
  gcounter.set_ratio(corium::Prefs::getFloat("counter", EG_K_RATIO));
  gcounter.set_background(corium::Prefs::getFloat("counter", K_BG_USVH),
                          corium::Prefs::getUInt("counter", K_QUIET_MIN) * 60UL);
  gcounter.set_warning((int)corium::Prefs::getUInt("counter", EG_K_WARN));
  gcounter.set_alert((int)corium::Prefs::getUInt("counter", EG_K_ALERT));
  gcounter.set_lifetime_enabled(corium::Prefs::getUInt("counter", K_LIFE_EN) != 0);
}

// pins, serial type and cpm window are corium::P_REBOOT
void CounterPrefs::onPrefsSaved() {
  onPrefsLoaded();
#if GEIGER_IS_UDPRX(GEIGER_TYPE)
  udprx_notify_prefs_saved();
#endif
}

// legacy import
static const corium::LegacyAlias COUNTER_LEGACY[] PROGMEM = {
  {"geigerRatio", "ratio"},
  {"geigerWarn",  "warn"},
  {"geigerAlert", "alert"},
#ifdef PREF_RX_PIN
  {"geigerRX", "rx_pin"},
#endif
#ifdef PREF_TX_PIN
  {"geigerTX", "tx_pin"},
#endif
#ifdef USE_PCNT
  {"pcntFilter",    "pcnt_filter"},
  {"pcntPull",      "pcnt_pull"},
#endif
#ifdef PREF_DEBOUNCE
  {"geigerDebounce","debounce"},
#endif
  {},
};
corium::LegacyRows CounterPrefs::legacyAliases() { return COUNTER_LEGACY; }

// Lifetime prefs, own group

class LifePrefs : public corium::Module {
public:
  const char* name() override { return PSTR("life"); }
  uint8_t displayOrder() override { return 0; }
  const corium::PrefGroup* prefsGroup() override;
  void onPrefsLoaded() override;
  void onPrefsSaved() override {}   // live counts stay
};

static LifePrefs lifeprefs;
CORIUM_REGISTER_MODULE(lifeprefs)

static const corium::Pref LIFE_PREF_ITEMS[] PROGMEM = {
  {EG_K_CLK,  nullptr, nullptr, "0", nullptr, 0, 0, CORIUM_U32_MAX_LEN, corium::P_STRING, corium::P_HIDDEN | corium::P_LOCAL | corium::P_KEEP},
  {EG_K_CLKR, nullptr, nullptr, "0", nullptr, 0, 0, CORIUM_U32_MAX_LEN, corium::P_STRING, corium::P_HIDDEN | corium::P_LOCAL | corium::P_KEEP},
  {EG_K_FBT,  nullptr, nullptr, "0", nullptr, 0, 0, CORIUM_U32_MAX_LEN, corium::P_STRING, corium::P_HIDDEN | corium::P_LOCAL | corium::P_KEEP},
  {EG_K_SECS, nullptr, nullptr, "0", nullptr, 0, 0, CORIUM_U32_MAX_LEN, corium::P_STRING, corium::P_HIDDEN | corium::P_LOCAL | corium::P_KEEP},
};

static const corium::PrefGroup LIFE_PREF_GROUP PROGMEM = {
  "life", "Lifetime", 1,
  LIFE_PREF_ITEMS,
  sizeof(LIFE_PREF_ITEMS) / sizeof(LIFE_PREF_ITEMS[0]),
};

const corium::PrefGroup* LifePrefs::prefsGroup() { return &LIFE_PREF_GROUP; }

void LifePrefs::onPrefsLoaded() {
  gcounter.set_lifetime_clicks(corium::Prefs::getUInt("life", EG_K_CLK));
  gcounter.set_lifetime_rollover(corium::Prefs::getUInt("life", EG_K_CLKR));
  gcounter.set_first_boot_ts(corium::Prefs::getUInt("life", EG_K_FBT));
  gcounter.set_lifetime_seconds(corium::Prefs::getUInt("life", EG_K_SECS));
}

#endif   // M_HAS_COUNTER

// default for led.pin, -1 = none
#ifndef LED_SEND_RECEIVE
#if defined(ESP8266) || defined(CONFIG_IDF_TARGET_ESP32)
#define LED_SEND_RECEIVE 2
#else
#define LED_SEND_RECEIVE -1   // C3/S3 boards have no plain LED on 2
#endif
#endif
#ifdef ESP8266
#define LED_PIN_BLOCKED   // every esp8266 module has it on 2
#endif
#ifndef LED_SEND_RECEIVE_ON
#ifdef ESP8266
#define LED_SEND_RECEIVE_ON LOW
#else
#define LED_SEND_RECEIVE_ON HIGH
#endif
#endif

#if M_HAS_COUNTER && (!defined(DISABLE_INTERNAL_BLIP) || defined(GEIGER_BLIPLED))
#define LED_BLIP
#define LED_LABEL  "Blip LED"
#define LED_ENABLE K_BLIP_LED
#else
#define LED_LABEL  "Status LED"
#define LED_ENABLE nullptr
#endif
// not the 8266 HW's inside LED, hw32 has the beeper
#if !defined(ESPGEIGER_HW) || defined(ESPGEIGER_HW32)
#define LED_QUIET
#endif

// every build
class LedPrefs : public corium::Module {
public:
  const char* name() override { return PSTR("led"); }
#ifdef CORIUM_LINUX
  uint8_t displayOrder() override { return 0; }   // no LED on a host yet
#else
  uint8_t displayOrder() override { return 14; }
#endif
  const corium::PrefGroup* prefsGroup() override;
  void onPrefsLoaded() override;
  void begin() override {
    corium::Registry::on(TOPIC_SENT, this);
#if M_HAS_COUNTER
    corium::Registry::on(Counter::TOPIC_ALARM, this);
#endif
  }
  void loop(unsigned long now) override;
#if M_HAS_COUNTER
private:
  static constexpr uint32_t ALERT_MS = 1000;
  bool _alert = false;
  uint32_t _alert_at = 0;
#endif
};

// While alert and not snoozed, play the pattern each second
void LedPrefs::loop(unsigned long now) {
  if (corium::Registry::events(this) & (1u << TOPIC_SENT)) corium::LedSignal::play(LED_ACTIVITY);
#if M_HAS_COUNTER
  if (!gcounter.is_alert() || gcounter.is_snoozed()) {
    _alert = false;
    return;
  }
  if (!_alert) {
    _alert = true;
    _alert_at = now;
  }
  if (corium::dueEvery(now, _alert_at, ALERT_MS)) corium::LedSignal::play(LED_ALERT);
  corium::Registry::dueAt(this, _alert_at);
#else
  (void)now;
#endif
}

static LedPrefs ledprefs;
CORIUM_REGISTER_MODULE(ledprefs)

void led_hold_tick() {
#ifdef LED_PIN_BLOCKED
  // The board's fixed pin, attach it before Boot::end
  static bool s_attached = false;
  if (!s_attached) {
    s_attached = true;
    corium::LedSignal::attach();
  }
  corium::LedSignal::play(LED_ACK);
#endif
}

CORIUM_PSTR(LD_L_PIN, "Status LED pin");
CORIUM_PSTR(LD_H_PIN, "Onboard LED GPIO, -1 = off");
#if LED_SEND_RECEIVE_ON == LOW
#define LD_POL_DEF "1"
#else
#define LD_POL_DEF "0"
#endif
CORIUM_PSTR(LD_L_BLP, "Blip LED");
CORIUM_PSTR(LD_H_BLP, "Flash LED on each count");
#ifdef GEIGER_BLIPLED
CORIUM_PSTR(LD_L_BRT, "Internal brightness");
#else
CORIUM_PSTR(LD_L_BRT, "Blip brightness");
#endif
CORIUM_PSTR(LD_O_MOD, "Pulse|Fade");
CORIUM_PSTR(LD_H_QFR, "Silence the blip LED and beeper from this time, blank = off. Alarms still sound");
#ifdef ESPGEIGER_HW
#define LD_PULSE_DEF "2"
#define LD_BRT_DEF   "100"
#else
#define LD_PULSE_DEF "20"
#define LD_BRT_DEF   "80"
#endif

static const corium::Pref LED_PREF_ITEMS[] PROGMEM = {
#ifdef LED_BLIP
  {K_BLIP_LED,      LD_L_BLP, LD_H_BLP, "1",    nullptr, 0, 1,     0, corium::P_BOOL, 0},
  {EG_K_MODE,       EG_L_MOD, nullptr,  "0",     LD_O_MOD, 0,  1,     0, corium::P_ENUM, corium::P_ADVANCED},
  {EG_K_PULSE_MS,   EG_L_PUL, EG_H_PUL, LD_PULSE_DEF, nullptr, 1, 50,  0, corium::P_UINT, corium::P_ADVANCED},
  {EG_K_FADE_SHIFT, EG_L_FAD, nullptr,  "1",     EG_O_FAD, 0,  2,     0, corium::P_ENUM, corium::P_ADVANCED},
  {K_BLIP_BRIGHT,   LD_L_BRT, EG_H_VOL, LD_BRT_DEF, nullptr, 0, 100,  0, corium::P_UINT, corium::P_SLIDER},
#ifdef LED_QUIET
  {EG_K_QUIET_FROM, EG_L_QFR, LD_H_QFR, "",      nullptr, 0,   0,     CORIUM_HHMM_MAX, corium::P_STRING, corium::P_TIME | corium::P_ADVANCED},
  {EG_K_QUIET_TO,   EG_L_QTO, EG_H_QTO, "",      nullptr, 0,   0,     CORIUM_HHMM_MAX, corium::P_STRING, corium::P_TIME | corium::P_ADVANCED},
#endif
#endif
#ifndef LED_PIN_BLOCKED
  {EG_K_PIN,        LD_L_PIN, LD_H_PIN, STR(LED_SEND_RECEIVE), nullptr, -1, MAX_GPIO_PIN, 0, corium::P_INT, corium::P_ADVANCED | corium::P_REBOOT | corium::P_PIN_OUT},
  {EG_K_POLARITY,   EG_L_POL, nullptr, LD_POL_DEF, EG_O_POL, 0, 1, 0, corium::P_ENUM, corium::P_ADVANCED | corium::P_REBOOT},
#endif
};

static const corium::PrefGroup LED_PREF_GROUP PROGMEM = {
  "led", LED_LABEL, 1,
  LED_PREF_ITEMS,
  sizeof(LED_PREF_ITEMS) / sizeof(LED_PREF_ITEMS[0]),
  corium::P_CAT_SYSTEM, LED_ENABLE, 0,
};

const corium::PrefGroup* LedPrefs::prefsGroup() { return &LED_PREF_GROUP; }

void LedPrefs::onPrefsLoaded() {
  // Pin read at boot only, attach() takes it once
  static bool s_pin_read = false;
  if (!s_pin_read) {
    s_pin_read = true;
#ifdef LED_PIN_BLOCKED
    corium::LedSignal::usePin(LED_SEND_RECEIVE, LED_SEND_RECEIVE_ON == LOW);
#else
    corium::LedSignal::usePin((int)corium::Prefs::getInt("led", EG_K_PIN),
                       corium::Prefs::getUInt("led", EG_K_POLARITY) == 1);
#endif
  }
#ifdef LED_BLIP
  gcounter.set_blip_led(corium::Prefs::getBool("led", K_BLIP_LED));
  uint32_t blip_pct = corium::Prefs::getUInt("led", K_BLIP_BRIGHT);
  uint32_t blip_level = brightnessCurve(blip_pct, 255);
  if (blip_pct && !blip_level) blip_level = 1;
  gcounter.set_blip_brightness((uint8_t)blip_level);
  // UI is Pulse|Fade
  bool fade            = (corium::Prefs::getUInt("led", EG_K_MODE) == 1);
  uint8_t engine_mode  = fade ? corium::PulseEngine::MODE_FADE : corium::PulseEngine::MODE_PULSE;
  uint8_t fade_idx     = (uint8_t)corium::Prefs::getUInt("led", EG_K_FADE_SHIFT);
  uint16_t pulse_us    = (uint16_t)(corium::Prefs::getUInt("led", EG_K_PULSE_MS) * 1000);
#ifdef LED_FLASH_ENGINE
  BlipLed::setConfig(engine_mode, pulse_us, fade_idx, 0);
#else
  corium::LedSignal::setFlashConfig(engine_mode, pulse_us, fade_idx);
#endif
#ifdef LED_QUIET
  gcounter.set_quiet_hours(
    corium::Prefs::getString("led", EG_K_QUIET_FROM),
    corium::Prefs::getString("led", EG_K_QUIET_TO)
  );
#endif
#endif
}

#if defined(ESPG_HV) && !defined(ESPGEIGER_HW)
#include "HV/HV.h"

class HVPinPrefs : public corium::Module {
public:
  const char* name() override { return PSTR("hvpin"); }
  bool coreModule() override { return true; }   // the pin parks in safe mode
  uint8_t displayOrder() override { return 14; }
  const corium::PrefGroup* prefsGroup() override;
  void onPrefsLoaded() override;
};

static HVPinPrefs hvpinprefs;
CORIUM_REGISTER_MODULE(hvpinprefs)

CORIUM_PSTR(HV_L_PWM, "HV PWM pin");
CORIUM_PSTR(HV_H_PWM, "HV generator PWM GPIO, -1 = off");

static const corium::Pref HV_PIN_PREF_ITEMS[] PROGMEM = {
  {K_PWM_PIN, HV_L_PWM, HV_H_PWM, STR(GEIGER_PWMPIN), nullptr, -1, MAX_GPIO_PIN, 0, corium::P_INT, corium::P_REBOOT | corium::P_PIN_OUT | corium::P_PIN_PWM},
};

static const corium::PrefGroup HV_PIN_PREF_GROUP PROGMEM = {
  "hvpin", "HV Hardware", 1,
  HV_PIN_PREF_ITEMS,
  sizeof(HV_PIN_PREF_ITEMS) / sizeof(HV_PIN_PREF_ITEMS[0]),
  corium::P_CAT_SYSTEM | corium::P_CAT_BOARD, nullptr, 0,
};

const corium::PrefGroup* HVPinPrefs::prefsGroup() { return &HV_PIN_PREF_GROUP; }

// Boot only, a live change to -1 would leave the pwm unguarded
void HVPinPrefs::onPrefsLoaded() {
  static bool s_set = false;
  if (s_set) return;
  s_set = true;
  int pin = (int)corium::Prefs::getInt("hvpin", K_PWM_PIN);
  hv.set_pwm_pin(pin);
  corium::Log::console(PSTR("HV: pwm_pin=%d"), pin);
}
#endif
