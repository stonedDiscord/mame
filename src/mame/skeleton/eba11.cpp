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
    - The DIP scan at 0x5760 uses P51 for parallel load, P52 for clock
      and P50 for serial data.  Switch 1 is shifted out first, active low.

    Reference: EBA Anleitung_revB, EBA-10 operation manual, chapter 2,
    page 13 (ID-003 DIP settings); chapter 7 (performance tests).

    TODO:
    - Confirm the MCU marking and external RAM decoding.
    - Implement remaining MCU peripherals.
    - Emulate note sensors, transport motors and serial I/O2 peripherals.
    - Confirm switch 2/3 functions for this firmware revision.
    - Determine selection of the likely Deutsche Mark/euro currency-data banks in v3.02.
*/

#include "emu.h"

#include "bus/rs232/rs232.h"
#include "cpu/m6502/m3886.h"
#include "machine/74165.h"

#include "eba11.lh"

namespace {

class eba11_state : public driver_device
{
public:
	eba11_state(const machine_config &mconfig, device_type type, const char *tag) :
		driver_device(mconfig, type, tag),
		m_maincpu(*this, "maincpu"),
		m_dip_shift(*this, "dips"),
		m_dsw(*this, "DSW"),
		m_interface_leds(*this, "interface_led%u", 0U),
		m_diagnostic_led(*this, "diagnostic_led")
	{
	}

	void eba11(machine_config &config) ATTR_COLD;

protected:
	virtual void machine_start() override ATTR_COLD;

private:
	required_device<m38867_device> m_maincpu;
	required_device<ttl165_device> m_dip_shift;
	required_ioport m_dsw;
	output_finder<8> m_interface_leds;
	output_finder<> m_diagnostic_led;
	bool m_dip_serial = false;

	void program_map(address_map &map) ATTR_COLD;
	void p5_w(u8 data);
	void interface_w(u8 data);
};

void eba11_state::machine_start()
{
	save_item(NAME(m_dip_serial));
}

void eba11_state::interface_w(u8 data)
{
	// Active-low interface latch: VEND1-4, BSY, STKF, ABN, VALID.
	for (unsigned i = 0; i < 8; i++)
		m_interface_leds[i] = BIT(~data, i);
}

void eba11_state::p5_w(u8 data)
{
	m_dip_shift->shift_load_w(BIT(data, 1));
	m_dip_shift->clock_w(BIT(data, 2));
}

void eba11_state::program_map(address_map &map)
{
	map(0x0440, 0x1fff).ram();
	map(0x2000, 0xffff).rom().region("maincpu", 0x2000);
	map(0x2000, 0x2000).w(FUNC(eba11_state::interface_w));
}

static INPUT_PORTS_START( eba11 )
	PORT_START("DSW")
	PORT_DIPNAME(0x01, 0x01, "Test Mode") PORT_DIPLOCATION("SW1:1")
	PORT_DIPSETTING(0x01, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPUNKNOWN_DIPLOC(0x02, 0x02, "SW1:2")
	PORT_DIPUNKNOWN_DIPLOC(0x04, 0x04, "SW1:3")
	PORT_DIPNAME(0x08, 0x08, "Inhibit Denomination 1") PORT_DIPLOCATION("SW1:4")
	PORT_DIPSETTING(0x08, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x10, 0x10, "Inhibit Denomination 2") PORT_DIPLOCATION("SW1:5")
	PORT_DIPSETTING(0x10, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x20, 0x20, "Inhibit Denomination 3") PORT_DIPLOCATION("SW1:6")
	PORT_DIPSETTING(0x20, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x40, 0x40, "Inhibit Denomination 4") PORT_DIPLOCATION("SW1:7")
	PORT_DIPSETTING(0x40, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x80, 0x80, "Inhibit Denomination 5") PORT_DIPLOCATION("SW1:8")
	PORT_DIPSETTING(0x80, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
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
	m_maincpu->read_port<5>().set([this] () -> u8 { return 0xfe | m_dip_serial; });
	m_maincpu->write_port<5>().set(FUNC(eba11_state::p5_w));
	m_maincpu->write_port<8>().set([this] (u8 data) { m_diagnostic_led = BIT(~data, 4); });

	TTL165(config, m_dip_shift);
	m_dip_shift->data_callback().set([this] () { return bitswap<8>(m_dsw->read(), 0, 1, 2, 3, 4, 5, 6, 7); });
	m_dip_shift->qh_callback().set([this] (int state) { m_dip_serial = state; });

	rs232_port_device &serial(RS232_PORT(config, "serial", default_rs232_devices, nullptr));
	serial.set_option_device_input_defaults("null_modem", DEVICE_INPUT_DEFAULTS_NAME(serial));
	serial.rxd_handler().set(m_maincpu, FUNC(m38867_device::rxd_w));
	m_maincpu->txd_cb().set(serial, FUNC(rs232_port_device::write_txd));

	config.set_default_layout(layout_eba11);
}

ROM_START( eba11 )
	ROM_REGION( 0x20000, "maincpu", 0 )
	ROM_DEFAULT_BIOS("v310e5")
	ROM_SYSTEM_BIOS( 0, "v310e5", "EUR2 ID003E v3.10-07 (Neue 5er)" )
	ROMX_LOAD( "eba-10_11_eur-sd2_id-003e_v3,10-07.rom", 0x00000, 0x20000, CRC(b4bc75e4) SHA1(f36f3992a7fb0e2a9929359391725a0bf57ca921), ROM_BIOS(0) )

	// Archive name: M27C1001 EBA-10-11(EUR2) SD2 V3.10-07.  Different currency data from "Neue 5er".
	ROM_SYSTEM_BIOS( 1, "v310e", "EUR2 ID003E v3.10-07" )
	ROMX_LOAD( "eba-10_11_eur2-sd2_id003e_v3.10-07.bin", 0x00000, 0x20000, CRC(3029c3fc) SHA1(8075acb08e4e383e1cc2498e6e207f6384ddcf6b), ROM_BIOS(1) )

	// Archive name: M27C1001 EBA-11(EUR2)-SD2-V3.02.  Both halves contain code, with different currency data.
	ROM_SYSTEM_BIOS( 2, "v302e", "DEU/EUR2 ID003E v3.02" )
	ROMX_LOAD( "eba-11_deu-eur2-sd2_id003e_v3.02.bin", 0x00000, 0x20000, CRC(ac80bd43) SHA1(1dc25f43b07f80ee2160b2e706cc842f42a84f7f), ROM_BIOS(2) )

	// Archive name: M27C1001 EBA-11 Bergmann Euro.bin.
	ROM_SYSTEM_BIOS( 3, "v310a2", "EUR2 ID-0A2 v3.10 (Bergmann)" )
	ROMX_LOAD( "eba-11_eur2-sd2_id-0a2_v3.10.bin", 0x00000, 0x20000, CRC(d37cf45e) SHA1(44b0691713282eb6b2c9920cb554e4e9b93cf990), ROM_BIOS(3) )
ROM_END

} // anonymous namespace

SYST( 200?, eba11, 0, 0, eba11, eba11, eba11_state, empty_init, "Japan Cash Machine", "EBA-11", MACHINE_NOT_WORKING | MACHINE_NO_SOUND )
