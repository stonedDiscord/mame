// license:BSD-3-Clause
// copyright-holders:stonedDiscord
/******************************************************************************

NSM Steuereinheit 95

These are TMS9995 boards, newer than the 3850/3853 hardware in f8.cpp.

  Steuereinheit 95
  +-------------------------------------------------------------------+
  | connectors   [logic] [P201]              [74LS138]                |
  |              Q201                       [74LS14]    [74LS123]     |
  |              13 MHz [ICB3: TMS9995NL]    [74LS153]                |
  | [74LS139]                                                         |
  |                     [ICB5: 113561]       [74LS00]                 |
  | [74LS139]           [ICB6: 113562]       [74LS85]                 |
  | [unpopulated]       [ICB7: 113563]       [74LS151]    [74LS14]    |
  | [unpopulated]       [ICB8: empty]        [74LS240]                |
  |                                                                   |
  | output transistors  [4021] [4042]        [4021]       [ES1]       |
  |                     [4021] [74LS174]                [74LS132]     |
  |                                                                   |
  | LEDs                [logic] [74LS241] [14-pin IC]    [74LS123]    |
  |                     [ST2G connector]   P202                       |
  | power components                      capacitors   [heatsink]     |
  +-------------------------------------------------------------------+

TODO:
- Obtain and identify ROM dumps and game names.
- Trace memory and CRU decoding, inputs, outputs, interrupts and reset.
- Establish external storage devices and sound on the original 95 board.
- Verify CPU oscillator marking and 95E-II PSG clock divider/bus wiring.

******************************************************************************/

#include "emu.h"

#include "cpu/tms9900/tms9995.h"
#include "sound/ay8910.h"

#include "speaker.h"

namespace {

class st95_state : public driver_device
{
public:
	st95_state(const machine_config &mconfig, device_type type, const char *tag) :
		driver_device(mconfig, type, tag),
		m_maincpu(*this, "maincpu")
	{ }

	void st95(machine_config &config) ATTR_COLD;
	void st95eii(machine_config &config) ATTR_COLD;

private:
	required_device<tms9995_device> m_maincpu;

	void mem_map(address_map &map) ATTR_COLD;
};

void st95_state::mem_map(address_map &map)
{
	// Placeholder until program ROMs and the board's decoding are available.
	map(0x0000, 0xffff).rom().region("maincpu", 0);
}

static INPUT_PORTS_START(st95)
INPUT_PORTS_END

void st95_state::st95(machine_config &config)
{
	TMS9995(config, m_maincpu, 13_MHz_XTAL); // Q201 marking in board photos
	m_maincpu->set_addrmap(AS_PROGRAM, &st95_state::mem_map);
}

void st95_state::st95eii(machine_config &config)
{
	st95(config);

	SPEAKER(config, "mono").front_center();
	// TODO: verify divider; data/control and port A wiring are unknown.
	AY8912(config, "aysnd", 13_MHz_XTAL / 8).add_route(ALL_OUTPUTS, "mono", 0.5);
}

ROM_START(nsmst95)
	ROM_REGION(0x10000, "maincpu", ROMREGION_ERASEFF)
	// Program ROMs not available; capacities and mapping unknown.
ROM_END

ROM_START(nsm95eii)
	ROM_REGION(0x10000, "maincpu", ROMREGION_ERASEFF)
	// Program ROMs not available; capacities and mapping unknown.
ROM_END

} // anonymous namespace

// Board identification only; specific games and release years are unknown.
SYST(198?, nsmst95,  0, 0, st95,    st95, st95_state, empty_init, "NSM", "Steuereinheit 95 (undumped board)",     MACHINE_NOT_WORKING | MACHINE_NO_SOUND)
SYST(199?, nsm95eii, 0, 0, st95eii, st95, st95_state, empty_init, "NSM", "Steuereinheit 95E-II (undumped board)", MACHINE_NOT_WORKING | MACHINE_NO_SOUND)
