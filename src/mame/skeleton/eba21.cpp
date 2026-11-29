// license:BSD-3-Clause
// copyright-holders:stonedDiscord
/*
    Japan Cash Machine Co.,Ltd. EBA-21 banknote validator

    TODO:
    - needs an M32C execution core
    - Identify the exact MCU
    - Establish the boot mapping, RAM and peripheral decoding.
    - Emulate note sensors, transport motors, switches and ID003 serial I/O.
*/

#include "emu.h"

namespace {

class eba21_state : public driver_device
{
public:
	eba21_state(const machine_config &mconfig, device_type type, const char *tag) :
		driver_device(mconfig, type, tag)
	{
	}

	void eba21(machine_config &config) ATTR_COLD;
};

static INPUT_PORTS_START( eba21 )
INPUT_PORTS_END

void eba21_state::eba21(machine_config &config)
{
	// M32C CPU not emulated yet.
}

ROM_START( eba21 )
	ROM_REGION( 0x40000, "maincpu", 0 )
	ROM_LOAD( "eba21_eur2-sd2_id003e-05_v418-05.bin", 0x00000, 0x40000, CRC(73616642) SHA1(81a107a8e28df7553a2edc561e87ad1075073a22) )
ROM_END

} // anonymous namespace

SYST( 201?, eba21, 0, 0, eba21, eba21, eba21_state, empty_init, "Japan Cash Machine", "EBA-21", MACHINE_NOT_WORKING | MACHINE_NO_SOUND )
