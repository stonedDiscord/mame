// license:BSD-3-Clause
// copyright-holders:stonedDiscord
/*

Merkur Minidrucker

CPU: SC80C31BCGN
RAM: LH5164A
      __________
     |  L7805   |
_____|          |_____
| P1      LH5164D    |
|      74HC573/EP    |
| O                  |
|      SC80C31BCGN   |
| 74HC86             |
|  74HC14  L6221  XT |
| 74HC4051     P2    |
|S1 S2    LED        |
|_____________________

O = Optocoupler
XT = Crystal 11059P110
P1 = Serial cable connector
P2 = Print head connector
S1 = On/Off switch
S2 = BCD code switch
EP = DIP-28 EPROM socket

*/

#include "emu.h"

#include "bus/rs232/rs232.h"
#include "cpu/mcs51/i80c51.h"
#include "machine/bitmap_printer.h"

#include <algorithm>
#include <iterator>

namespace {

class minid_state : public driver_device
{
public:
	minid_state(const machine_config &mconfig, device_type type, const char *tag) :
		driver_device(mconfig, type, tag),
		m_maincpu(*this, "maincpu"),
		m_printer(*this, "printer"),
		m_rs232(*this, "rs232"),
		m_bcdswitch(*this, "S2"),
		m_motor(*this, "motor"),
		m_led(*this, "led")
	{ }

	void minid(machine_config &config) ATTR_COLD;

protected:
	virtual void machine_start() override ATTR_COLD;
	virtual void machine_reset() override ATTR_COLD;

private:
	static constexpr unsigned HEADS = 4;
	static constexpr unsigned CELL_WIDTH = 6;
	static constexpr unsigned CHARS_PER_HEAD = 6;
	static constexpr unsigned DOTS_PER_HEAD = CHARS_PER_HEAD * CELL_WIDTH;
	static constexpr unsigned SCAN_STEPS = HEADS * DOTS_PER_HEAD;
	static constexpr unsigned FIRST_DOT = 3;

	TIMER_CALLBACK_MEMBER(transport_tick);
	void finish_scan();
	uint8_t port1_r();
	void port1_w(uint8_t data);
	uint8_t port3_r();
	void port3_w(uint8_t data);

	void minid_data(address_map &map) ATTR_COLD;
	void minid_map(address_map &map) ATTR_COLD;

	required_device<mcs51_cpu_device> m_maincpu;
	required_device<bitmap_printer_device> m_printer;
	required_device<rs232_port_device> m_rs232;
	required_ioport m_bcdswitch;
	output_finder<> m_motor;
	output_finder<> m_led;

	emu_timer *m_transport_timer = nullptr;
	uint8_t m_port1 = 0xff;
	uint8_t m_port3 = 0xff;
	uint8_t m_sensor = 0x20;
	uint32_t m_scan_step = 0;
	bool m_row[SCAN_STEPS]{};
};

void minid_state::minid_map(address_map &map)
{
	map(0x0000, 0x7fff).rom();
}

void minid_state::minid_data(address_map &map)
{
	map(0x0000, 0x1fff).ram();
}

static INPUT_PORTS_START( minid )
	PORT_START("S2")
	PORT_CONFNAME( 0x0f, 0x0, "Datenauswahl" )
	PORT_CONFSETTING(    0x00, "L-G-S" )
	PORT_CONFSETTING(    0x01, "L-D" )
	PORT_CONFSETTING(    0x02, "L-G" )
	PORT_CONFSETTING(    0x03, "I-S" )
	PORT_CONFSETTING(    0x04, "L-D-S" )
	PORT_CONFSETTING(    0x05, "I-G-S" )
	PORT_CONFSETTING(    0x06, "I-D-S" )
	PORT_CONFSETTING(    0x07, "L-D-S-K-Li" )
	PORT_CONFSETTING(    0x08, "L-G-S-K-Li" )
	PORT_CONFSETTING(    0x09, "Werkstest" )

	PORT_DIPNAME( 0x10, 0x10, "S1" ) PORT_DIPLOCATION("S1:1")
	PORT_DIPSETTING(      0x10, "Drucker im Normalbetrieb" )
	PORT_DIPSETTING(      0x0, "Drucker zieht Papier ein" )

INPUT_PORTS_END

void minid_state::machine_start()
{
	m_transport_timer = timer_alloc(FUNC(minid_state::transport_tick), this);
	save_item(NAME(m_port1));
	save_item(NAME(m_port3));
	save_item(NAME(m_sensor));
	save_item(NAME(m_scan_step));
	save_item(NAME(m_row));
}

void minid_state::machine_reset()
{
	m_port1 = 0xff;
	m_port3 = 0xff;
	m_motor = 0;
	m_sensor = 0x20;
	m_scan_step = 0;
	m_transport_timer->adjust(attotime::never);
}

void minid_state::finish_scan()
{
	int const y = m_printer->m_ypos;
	for (unsigned x = 0; x < std::size(m_row); ++x)
		if (m_row[x])
			m_printer->draw_pixel(x, y, rgb_t::black());

	m_printer->setheadpos(0, y + 1);
	m_printer->check_new_page();
}

uint8_t minid_state::port1_r()
{
	return 0x9f | m_sensor;
}

void minid_state::port1_w(uint8_t data)
{
	if (BIT(m_port1 ^ data, 4))
	{
		if (BIT(data, 4) && m_scan_step == FIRST_DOT + SCAN_STEPS - 1)
			finish_scan();
		m_motor = !BIT(data, 4);
		m_sensor = 0x20;
		m_scan_step = 0;
		m_transport_timer->adjust(BIT(data, 4) ? attotime::never : attotime::from_msec(1));
	}
	else if (!BIT(data, 4) && m_scan_step >= FIRST_DOT)
	{
		unsigned const step = m_scan_step - FIRST_DOT;
		unsigned const head = step % HEADS;
		unsigned const column = head * DOTS_PER_HEAD + step / HEADS;
		// At each P1.6 edge the firmware releases P1.0–P1.3, then
		// pulls the selected head line low to fire a dot.
		if (BIT(m_port1 & ~data, head))
			m_row[column] = true;
	}
	m_port1 = data;
	m_led = BIT(data, 7);
}

TIMER_CALLBACK_MEMBER(minid_state::transport_tick)
{
	// Approximate mechanism timing. Pulse the index between scans and
	// leave time for the firmware to prepare the next glyph row.
	switch (m_scan_step)
	{
	case 0:
		m_sensor |= 0x20;
		std::fill(std::begin(m_row), std::end(m_row), false);
		break;
	case 1:
		m_sensor &= ~0x20;
		break;
	case FIRST_DOT + SCAN_STEPS - 1:
		finish_scan();
		m_scan_step = 0;
		m_transport_timer->adjust(attotime::from_msec(3));
		return;
	default:
		m_sensor ^= 0x40;
		break;
	}

	++m_scan_step;
	m_transport_timer->adjust(attotime::from_usec(200));
}

uint8_t minid_state::port3_r()
{
	// P3.3 and P3.4 select one active-low BCD switch bit on P3.5.
	unsigned const select = (m_port3 >> 3) & 3;
	uint8_t const switches = m_bcdswitch->read();
	return 0xda | (BIT(switches, 4) << 2) | (!BIT(switches, select) << 5) | m_rs232->rxd_r();
}

void minid_state::port3_w(uint8_t data)
{
	m_port3 = data;

	// TXD (P3.1)
	m_rs232->write_txd(BIT(data, 1) ? 1 : 0);
}

void minid_state::minid(machine_config &config)
{
	I80C31(config, m_maincpu, 11.0592_MHz_XTAL);
	m_maincpu->set_addrmap(AS_PROGRAM, &minid_state::minid_map);
	m_maincpu->set_addrmap(AS_DATA, &minid_state::minid_data);

	m_maincpu->port_in_cb<1>().set(FUNC(minid_state::port1_r));
	m_maincpu->port_out_cb<1>().set(FUNC(minid_state::port1_w));
	m_maincpu->port_in_cb<3>().set(FUNC(minid_state::port3_r));
	m_maincpu->port_out_cb<3>().set(FUNC(minid_state::port3_w));

	// Use a 1024-row buffer for the continuous paper roll.
	BITMAP_PRINTER(config, m_printer, SCAN_STEPS, 1024, 72, 72);
	m_printer->set_continuous_feed(true);

	RS232_PORT(config, m_rs232, default_rs232_devices, nullptr);
}

ROM_START( minidr )
	ROM_REGION( 0x8000, "maincpu", 0 )
	ROM_DEFAULT_BIOS("doppd112")
	ROM_SYSTEM_BIOS( 0, "v06", "V 0.6" )
	ROMX_LOAD( "mini_drucker_v_0.6.bin", 0x0000, 0x8000, CRC(c478258e) SHA1(d846e20d92254117b2cf652cc90a11de8c9fd6da), ROM_BIOS(0) )
	ROM_SYSTEM_BIOS( 1, "v110", "V 1.10" )
	ROMX_LOAD( "mini_drucker_v_1.10.bin", 0x0000, 0x8000, CRC(4b61ee4f) SHA1(e3fd04deb667afedf9b70ac9ce84b185c6240e4a), ROM_BIOS(1) )
	ROM_SYSTEM_BIOS( 2, "v112", "V 1.12" )
	ROMX_LOAD( "mini_drucker_v_1.12.bin", 0x0000, 0x8000, BAD_DUMP CRC(836beb99) SHA1(a847c9ee6f6e9173fa8d2fd9b75089128d5baecd), ROM_BIOS(2) ) // 1bit flipped
	ROM_SYSTEM_BIOS( 3, "doppd112", "V 1.12 Doppeldruck" )
	ROMX_LOAD( "mini_drucker_v_1.12_doppeldruck.bin", 0x0000, 0x8000, CRC(69551c40) SHA1(92513716555ac48000b0fe8cba394dd7f22e10e8), ROM_BIOS(3) )
ROM_END

} // anonymous namespace

SYST( 1992, minidr, 0, 0, minid, minid, minid_state, empty_init, "Merkur", "Mini-Drucker", MACHINE_NOT_WORKING | MACHINE_NO_SOUND_HW )
