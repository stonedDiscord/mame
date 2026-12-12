// license:BSD-3-Clause
// copyright-holders:stonedDiscord
/*
    Japan Cash Machine Co., Ltd. EBA-410 bill acceptor.

    CPU: Renesas 740 family. (?)
*/

#include "emu.h"
#include "cpu/m6502/m50734.h"

namespace {

class eba410_state : public driver_device
{
public:
	eba410_state(const machine_config &mconfig, device_type type, const char *tag) :
		driver_device(mconfig, type, tag),
		m_maincpu(*this, "maincpu"),
		m_ram(*this, "ram")
	{ }

	void eba410(machine_config &config) ATTR_COLD;

private:
	required_device<m50734_device> m_maincpu;
	required_shared_ptr<uint8_t> m_ram;

	void mem_map(address_map &map) ATTR_COLD;
};

void eba410_state::mem_map(address_map &map)
{
	// EPROM (M27C512, 64 KiB) is decoded only for CPU addresses 0x2000-0xFFFF;
	// on-chip RAM and peripherals occupy 0x0000-0x01FF.
	// The dumped image contains a header and data before the executable code.
	// The reset/vector mapping is not yet understood, so don't patch the dump.
	map(0x0000, 0x01ff).ram().share("ram");
	map(0x2000, 0xffff).rom().region("maincpu", 0x2000);
}

void eba410_state::eba410(machine_config &config)
{
	M50734(config, m_maincpu, 8'000'000); // clock unknown
	m_maincpu->set_addrmap(AS_PROGRAM, &eba410_state::mem_map);
}

static INPUT_PORTS_START( eba410 )
INPUT_PORTS_END

ROM_START( eba410 )
	ROM_REGION( 0x10000, "maincpu", 0 )
	ROM_DEFAULT_BIOS( "v302deu" )
	ROM_SYSTEM_BIOS( 0, "v302deu",  "V3.02 DEU/EUR2 ID-061GE Wechsler (2001-10-05)" )
	ROMX_LOAD( "m27c512_eba410-sd2-v3.02cs1_edf_wechsler.bin", 0x0000, 0x10000, CRC(8c34cb54) SHA1(e29e7aad413b31874cf891479a6c2b3b16493072), ROM_BIOS(0) )
	ROM_SYSTEM_BIOS( 1, "v302eur2", "V3.02-04 EUR2 ID-062E (2002-01-18)" )
	ROMX_LOAD( "eba410_sd2_euro2.bin",                         0x0000, 0x10000, CRC(283adcf4) SHA1(df34cb27537eb7c6fa6144fbd9c4acd6d19d5770), ROM_BIOS(1) )
	ROM_SYSTEM_BIOS( 2, "v310eur2", "V3.10 EUR2 ID-062E (2003-01-16)" )
	ROMX_LOAD( "eba410_sd2_euro3.bin",                         0x0000, 0x10000, CRC(e0ef9a03) SHA1(97b0b3cd4e81012cb82236f83d552567b21feec1), ROM_BIOS(2) )
	ROM_SYSTEM_BIOS( 3, "v310n5",   "V3.10 EUR2 ID-062E neue 5er (2003-01-16)" )
	ROMX_LOAD( "eba410-neue5er-m27c512@dip28.bin",             0x0000, 0x10000, CRC(da28aa38) SHA1(61d128f933e399b4c035242504727cc831840ca0), ROM_BIOS(3) )
	ROM_SYSTEM_BIOS( 4, "v310fb",   "V3.10 EUR2 ID-062E neue 5er Fallkasse (2003-01-14)" )
	ROMX_LOAD( "m27c512_eba-410_sd2_fallk.neue_5er.bin",       0x0000, 0x10000, CRC(9bf83938) SHA1(c481b30babd603ec0a1a456f9b959d3bc3897831), ROM_BIOS(4) )
ROM_END

} // anonymous namespace

SYST( 200?, eba410, 0, 0, eba410, eba410, eba410_state, empty_init, "Japan Cash Machine", "EBA-410 SD2", MACHINE_NOT_WORKING | MACHINE_NO_SOUND )
