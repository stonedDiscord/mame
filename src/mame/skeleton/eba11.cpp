// license:BSD-3-Clause
// copyright-holders:stonedDiscord
/*
    Japan Cash Machine Co.,Ltd.EBA-11 banknote validator

    PCB: 992-06-01A
    CPU: Mitsubishi MELPS 740 family, JCM logo only; no original part marking.
    Crystal: 4.9152 MHz
    Program flash: Winbond W29C010-70

    TODO:
    - Identify the exact Mitsubishi MELPS 740 MCU (M37450 is a placeholder).
    - Identify the remaining RAM and external I/O decoding.
    - Emulate note sensors, transport motors, switches and ID003 serial I/O.
*/

#include "emu.h"

#include "cpu/m6502/m3745x.h"

namespace {

class eba11_state : public driver_device
{
public:
	eba11_state(const machine_config &mconfig, device_type type, const char *tag) :
		driver_device(mconfig, type, tag),
		m_maincpu(*this, "maincpu")
	{
	}

	void eba11(machine_config &config) ATTR_COLD;

private:
	required_device<cpu_device> m_maincpu;

	void program_map(address_map &map) ATTR_COLD;
};

void eba11_state::program_map(address_map &map)
{
	map(0x0040, 0x01bf).ram();
	map(0x2000, 0xffff).rom().region("maincpu", 0x2000);
}

static INPUT_PORTS_START( eba11 )
INPUT_PORTS_END

void eba11_state::eba11(machine_config &config)
{
	M37450(config, m_maincpu, 4.9152_MHz_XTAL); // placeholder MCU; peripheral register layout differs from the firmware
	m_maincpu->set_addrmap(AS_PROGRAM, &eba11_state::program_map);
}

ROM_START( eba11 )
	ROM_REGION( 0x20000, "maincpu", 0 )
	ROM_LOAD( "eba-10_11_eur-sd2_id-003e_v3.10-07.rom", 0x00000, 0x20000, CRC(b4bc75e4) SHA1(f36f3992a7fb0e2a9929359391725a0bf57ca921) )
ROM_END

} // anonymous namespace

SYST( 200?, eba11, 0, 0, eba11, eba11, eba11_state, empty_init, "Japan Cash Machine", "EBA-11", MACHINE_NOT_WORKING | MACHINE_NO_SOUND )
