// license:BSD-3-Clause
// copyright-holders:stonedDiscord
/*
    Japan Cash Machine Co., Ltd. EBA-410 bill acceptor.

    CPU: Renesas 740 family.
    EPROM: M27C512 (64 KiB, DIP-28).
*/

#include "emu.h"

namespace {

class eba410_state : public driver_device
{
public:
	eba410_state(const machine_config &mconfig, device_type type, const char *tag) :
		driver_device(mconfig, type, tag)
	{
	}

	void eba410(machine_config &config) ATTR_COLD;
};

void eba410_state::eba410(machine_config &config)
{
	// Renesas 740-family CPU (m740_device) not yet mapped for this board.
}

static INPUT_PORTS_START( eba410 )
INPUT_PORTS_END

// V3.02, 2001-10-05 — DEU & EUR2, SD2, ID-061GE (Wechsler/vending machine variant)
ROM_START( eba410 )
	ROM_REGION( 0x10000, "maincpu", 0 )
	ROM_LOAD( "m27c512_eba410-sd2-v3.02cs1_edf_wechsler.bin", 0x0000, 0x10000, CRC(8c34cb54) SHA1(e29e7aad413b31874cf891479a6c2b3b16493072) )
ROM_END

// V3.02-04, 2002-01-18 — EUR2, SD2, ID-062E (normal)
ROM_START( eba410a )
	ROM_REGION( 0x10000, "maincpu", 0 )
	ROM_LOAD( "eba410_sd2_euro2.bin", 0x0000, 0x10000, CRC(283adcf4) SHA1(df34cb27537eb7c6fa6144fbd9c4acd6d19d5770) )
ROM_END

// V3.10, 2003-01-16 — EUR2, SD2, ID-062E (normal)
ROM_START( eba410b )
	ROM_REGION( 0x10000, "maincpu", 0 )
	ROM_LOAD( "eba410_sd2_euro3.bin", 0x0000, 0x10000, CRC(e0ef9a03) SHA1(97b0b3cd4e81012cb82236f83d552567b21feec1) )
ROM_END

// V3.10, 2003-01-16 — EUR2, SD2, ID-062E (neue 5er / new €5 note, normal)
ROM_START( eba410c )
	ROM_REGION( 0x10000, "maincpu", 0 )
	ROM_LOAD( "eba410-neue5er-m27c512@dip28.bin", 0x0000, 0x10000, CRC(da28aa38) SHA1(61d128f933e399b4c035242504727cc831840ca0) )
ROM_END

// V3.10, 2003-01-14 — EUR2, SD2, ID-062E (neue 5er, Fallkasse/cash-box variant)
ROM_START( eba410d )
	ROM_REGION( 0x10000, "maincpu", 0 )
	ROM_LOAD( "m27c512_eba-410_sd2_fallk.neue_5er.bin", 0x0000, 0x10000, CRC(9bf83938) SHA1(c481b30babd603ec0a1a456f9b959d3bc3897831) )
ROM_END

} // anonymous namespace

SYST( 200?, eba410,  0,       0, eba410, eba410, eba410_state, empty_init, "Japan Cash Machine", "EBA-410 SD2 (V3.02, DEU/EUR2 ID-061GE, Wechsler)", MACHINE_NOT_WORKING | MACHINE_NO_SOUND )
SYST( 200?, eba410a, eba410,  0, eba410, eba410, eba410_state, empty_init, "Japan Cash Machine", "EBA-410 SD2 (V3.02-04, EUR2 ID-062E)",             MACHINE_NOT_WORKING | MACHINE_NO_SOUND )
SYST( 200?, eba410b, eba410,  0, eba410, eba410, eba410_state, empty_init, "Japan Cash Machine", "EBA-410 SD2 (V3.10, EUR2 ID-062E)",                MACHINE_NOT_WORKING | MACHINE_NO_SOUND )
SYST( 201?, eba410c, eba410,  0, eba410, eba410, eba410_state, empty_init, "Japan Cash Machine", "EBA-410 SD2 (V3.10, EUR2 ID-062E, neue 5er)",      MACHINE_NOT_WORKING | MACHINE_NO_SOUND )
SYST( 201?, eba410d, eba410,  0, eba410, eba410, eba410_state, empty_init, "Japan Cash Machine", "EBA-410 SD2 (V3.10, EUR2 ID-062E, Fallkasse)",     MACHINE_NOT_WORKING | MACHINE_NO_SOUND )
