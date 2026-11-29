// license:BSD-3-Clause
// copyright-holders:stonedDiscord
/*
    Japan Cash Machine Co.,Ltd. EBA-11 banknote validator

    PCB: 992-06-01A
    CPU: Mitsubishi M38867E8AFS (probable, JCM marking).
    RAM: T15M64A, 8K x 8 low-power CMOS static RAM.
    Crystal: 4.9152 MHz

    Firmware observations (EUR-SD2 ID-003E v3.10-07):
    - The SFR layout matches the Mitsubishi 3886 group (3886 Group
      datasheet, figures 7, 9, 16 and table 6).
    - CPUM is set to 0x05 at 0xd083: memory expansion mode, page 1 stack,
      XIN/2 CPU clock.  The reset vector is at 0xfffc, not 0xfffe.
    - RAM tests at 0x2411 cover 0x0040-0x00ff and 0x0100-0x01bf.
      Indirect tests at 0x248f cover 0x0440-0x1fff.  The T15M64A's
      full decoding is unconfirmed; the MCU has 1 KiB at 0x0040-0x043f.

    TODO:
    - Confirm the MCU marking and external RAM decoding.
    - Implement remaining MCU peripherals.
    - Emulate note sensors, transport motors, switches and serial I/O2 peripherals.
*/

#include "emu.h"

#include "bus/rs232/rs232.h"
#include "cpu/m6502/m3886.h"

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
	required_device<m38867_device> m_maincpu;

	void program_map(address_map &map) ATTR_COLD;
};

void eba11_state::program_map(address_map &map)
{
	map(0x0440, 0x1fff).ram();
	map(0x2000, 0xffff).rom().region("maincpu", 0x2000);
}

static INPUT_PORTS_START( eba11 )
INPUT_PORTS_END

static DEVICE_INPUT_DEFAULTS_START( serial )
	DEVICE_INPUT_DEFAULTS("RS232_TXBAUD", 0xff, RS232_BAUD_9600)
	DEVICE_INPUT_DEFAULTS("RS232_RXBAUD", 0xff, RS232_BAUD_9600)
	DEVICE_INPUT_DEFAULTS("RS232_DATABITS", 0xff, RS232_DATABITS_8)
	DEVICE_INPUT_DEFAULTS("RS232_PARITY", 0xff, RS232_PARITY_EVEN)
	DEVICE_INPUT_DEFAULTS("RS232_STOPBITS", 0xff, RS232_STOPBITS_2)
DEVICE_INPUT_DEFAULTS_END

void eba11_state::eba11(machine_config &config)
{
	M38867(config, m_maincpu, 4.9152_MHz_XTAL); // probable M38867E8AFS
	m_maincpu->set_addrmap(AS_PROGRAM, &eba11_state::program_map);

	rs232_port_device &serial(RS232_PORT(config, "serial", default_rs232_devices, nullptr));
	serial.set_option_device_input_defaults("null_modem", DEVICE_INPUT_DEFAULTS_NAME(serial));
	serial.rxd_handler().set(m_maincpu, FUNC(m38867_device::rxd_w));
	m_maincpu->txd_cb().set(serial, FUNC(rs232_port_device::write_txd));
}

ROM_START( eba11 )
	ROM_REGION( 0x20000, "maincpu", 0 )
	ROM_LOAD( "eba-10_11_eur-sd2_id-003e_v3,10-07.rom", 0x00000, 0x20000, CRC(b4bc75e4) SHA1(f36f3992a7fb0e2a9929359391725a0bf57ca921) )
ROM_END

} // anonymous namespace

SYST( 200?, eba11, 0, 0, eba11, eba11, eba11_state, empty_init, "Japan Cash Machine", "EBA-11", MACHINE_NOT_WORKING | MACHINE_NO_SOUND )
