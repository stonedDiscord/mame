// license:BSD-3-Clause
// copyright-holders:stonedDiscord
/*
 * Höfer CC-KAZ
 *
 * A bottle vending machine built by Höfer for Coca-Cola
 *
 *
 *
 *********************************************/

#include "emu.h"
#include "cpu/m6800/m6800.h"
#include "machine/6821pia.h"
#include "machine/6850acia.h"
#include "machine/clock.h"
#include "machine/mc146818.h"
#include "video/hd44780.h"
#include "emupal.h"
#include "screen.h"

namespace {

class cocacola_state : public driver_device
{
public:
	cocacola_state(const machine_config &mconfig, device_type type, const char * tag)
		: driver_device(mconfig, type, tag)
		, m_maincpu(*this, "maincpu")
		, m_pia(*this, "pia")
		, m_acia0(*this, "acia0")
		, m_acia1(*this, "acia1")
		, m_rtc(*this, "rtc")
		, m_lcd(*this, "lcd")

	{ }

	void cocacola(machine_config &config);

protected:
	HD44780_PIXEL_UPDATE(pixel_update);

	virtual void machine_start() override ATTR_COLD;
	virtual void machine_reset() override ATTR_COLD;

	required_device<m6802_cpu_device> m_maincpu;
	required_device<pia6821_device> m_pia;
	required_device<acia6850_device> m_acia0;
	required_device<acia6850_device> m_acia1;
	required_device<mc146818_device> m_rtc;

	required_device<hd44780_device> m_lcd;

	void cocacola_palette(palette_device &palette) const;
	void cocacola_map(address_map &map);
};

void cocacola_state::cocacola_palette(palette_device &palette) const
{
	palette.set_pen_color(0, rgb_t(138, 146, 112)); // green LCD background
	palette.set_pen_color(1, rgb_t(16, 20, 16));    // black pixel
}

HD44780_PIXEL_UPDATE(cocacola_state::pixel_update)
{
	if (x < 5 && y < 8 && line == 0 && pos < 8)
		bitmap.pix(y, pos * 6 + x) = state;
}

void cocacola_state::machine_reset()
{
	m_maincpu->reset();
}

void cocacola_state::machine_start()
{

}

void cocacola_state::cocacola_map(address_map &map)
{
	map(0x0000, 0x07ff).ram();
	map(0x2000, 0x3fff).ram();
	map(0x4000, 0x400b).ram();
	map(0x400c, 0x400c).w(m_rtc, FUNC(mc146818_device::address_w));
	map(0x400d, 0x400d).rw(m_rtc, FUNC(mc146818_device::data_r), FUNC(mc146818_device::data_w));
	map(0x400e, 0x400f).ram();
	map(0x4010, 0x4013).rw(m_pia, FUNC(pia6821_device::read), FUNC(pia6821_device::write));
	map(0x4014, 0x401f).ram();
	map(0x4020, 0x4021).rw(m_acia0, FUNC(acia6850_device::read), FUNC(acia6850_device::write));
	map(0x4022, 0x403f).ram();
	// The firmware waits on ACIA status bit 1 at 0x4040 and writes data at 0x4041.
	map(0x4040, 0x4041).rw(m_acia1, FUNC(acia6850_device::read), FUNC(acia6850_device::write));
	map(0x4042, 0x47ff).ram();
	map(0x6000, 0x6000).rw(m_lcd, FUNC(hd44780_device::data_r), FUNC(hd44780_device::data_w));
	map(0x6001, 0x6001).rw(m_lcd, FUNC(hd44780_device::control_r), FUNC(hd44780_device::control_w));
	map(0x6002, 0x67ff).ram();
	map(0x8000, 0xffff).rom().region("maincpu", 0);
}

//===================

static INPUT_PORTS_START( cocacola )
	PORT_START("INA")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_BUTTON1 )
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_BUTTON2 )
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_BUTTON3 )
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_BUTTON4 )
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_BUTTON5 )
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_BUTTON6 )
	PORT_BIT( 0xc0, IP_ACTIVE_LOW, IPT_BUTTON7 )

	PORT_START("DSW1")
	PORT_DIPNAME( 0x01, 0x01, "Light barrier" )  PORT_DIPLOCATION("SW1:1")
	PORT_DIPSETTING( 0x01, DEF_STR( On ) )
	PORT_DIPSETTING( 0x00, DEF_STR( Off ) )
	PORT_DIPNAME( 0x02, 0x02, "Setup" )    PORT_DIPLOCATION("SW1:2")
	PORT_DIPSETTING( 0x02, DEF_STR( On ) )
	PORT_DIPSETTING( 0x00, DEF_STR( Off ) )
	PORT_DIPNAME( 0x04, 0x04, "Test" )    PORT_DIPLOCATION("SW1:3")
	PORT_DIPSETTING( 0x04, DEF_STR( On ) )
	PORT_DIPSETTING( 0x00, DEF_STR( Off ) )
	PORT_DIPNAME( 0x08, 0x08, "Empty lamps" )    PORT_DIPLOCATION("SW1:4")
	PORT_DIPSETTING( 0x08, DEF_STR( On ) )
	PORT_DIPSETTING( 0x00, DEF_STR( Off ) )
	PORT_DIPNAME( 0x10, 0x10, "Clear" )    PORT_DIPLOCATION("SW1:5")
	PORT_DIPSETTING( 0x10, DEF_STR( On ) )
	PORT_DIPSETTING( 0x00, DEF_STR( Off ) )
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_BUTTON1 ) PORT_NAME("Star")
	PORT_BIT( 0x40, IP_ACTIVE_HIGH, IPT_UNUSED )
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_UNKNOWN ) // boot waits at 0x88d0 for PB7 high
INPUT_PORTS_END

void cocacola_state::cocacola(machine_config &config)
{
	m6802_cpu_device &maincpu(M6802(config, m_maincpu, XTAL(4'000'000))); // TODO: verify clock
	maincpu.set_ram_enable(false);
	maincpu.set_addrmap(AS_PROGRAM, &cocacola_state::cocacola_map);
	maincpu.set_periodic_int(FUNC(cocacola_state::irq0_line_hold), attotime::from_hz(100));

	PIA6821(config, m_pia);
	m_pia->readpb_handler().set_ioport("DSW1");

	ACIA6850(config, m_acia0, 0);
	ACIA6850(config, m_acia1, 0);

	clock_device &acia_clock(CLOCK(config, "acia_clock", 153'600)); // 9600 * 16, TODO: verify clock
	acia_clock.signal_handler().set(m_acia0, FUNC(acia6850_device::write_txc));
	acia_clock.signal_handler().append(m_acia0, FUNC(acia6850_device::write_rxc));
	acia_clock.signal_handler().append(m_acia1, FUNC(acia6850_device::write_txc));
	acia_clock.signal_handler().append(m_acia1, FUNC(acia6850_device::write_rxc));

	MC146818(config, m_rtc, 32.768_kHz_XTAL);

	screen_device &screen(SCREEN(config, "screen"));
	screen.set_refresh_hz(50);
	screen.set_screen_update(m_lcd, FUNC(hd44780_device::screen_update));
	screen.set_size(8*6, 8);
	screen.set_visarea(0, 8*6-1, 0, 8-1);
	screen.set_physical_aspect(8*6, 8);
	screen.set_palette("palette");

	hd44780_device &hd44780(HD44780(config, m_lcd, 270'000));
	hd44780.set_lcd_size(1, 8);
	hd44780.set_pixel_update_cb(FUNC(cocacola_state::pixel_update));

	PALETTE(config, "palette", FUNC(cocacola_state::cocacola_palette), 2);
}

ROM_START( cckaz )
	ROM_REGION(0x10000, "maincpu", 0)
	ROM_LOAD( "hofer_cckaz_6.0.u9", 0x00, 0x8000, CRC(80931f30) SHA1(a01261df38c2996b55bdfe973b78f4ccaec0a2f7) )
ROM_END

} // anonymous namespace


//    YEAR  NAME    PARENT  COMPAT   MACHINE  INPUT    CLASS          INIT        COMPANY               FULLNAME           FLAGS
COMP( 1990, cckaz,    0,      0, cocacola, cocacola,cocacola_state,empty_init, u8"Höfer",           "Coca-Cola",        MACHINE_NOT_WORKING | MACHINE_NO_SOUND_HW )
