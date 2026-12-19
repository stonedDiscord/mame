// license:BSD-3-Clause
// copyright-holders:stonedDiscord
/*

ADP
German Fruit Machines / Gambling Machines

Machines using a "Datenbank" CPU Board


CPU Board:
Enclosed in a metal case and battery backed SRAM that will clear itself
if the case is openend or the light detectors detect light.
Patent: DE4135767C2
----------
Drawing is of a newer 1MB revision, the older 512kb revision has parts on both sides.
The differences are the AT90S1200 instead of the ATmega48V and the SRAM is split up into 4 chips.
 ______________________________________________________
 |                                                    |
 |        X    /\          ATMEGA48V  LS              |
 |            /  \                LED                 |
 |  |||      MC68331                    3V Bat   |||  |
 |  |||  2    \  /                               |||  |
 |  |||  4     \/        CS                      |||  |
 |  |||  5     S                R4543            |||  |
 |  |||   5    R   573 245              3V Bat   |||  |
 |        7    A                                      |
 |        3 LS M   573                                |
 |____________________________________________________|

Parts:
 245    - 74VHC245 Octal Bus Transceiver
 573    - 74VHC573 Octal D-Type Latch
 X      - 32KHz Oscillator
 3V Bat - CR2032 Battery
 SRAM   - K6X8016C3B-UF55 512Kx16 bit Static RAM
 CS     - Case sensor
 LS     - Light sensor (phototransistor)

Protection:
The Atmega MCU on the CPU board handles protection, it
monitors the case and light sensors and clears the SRAM if tampering
is detected.
It also loads the initial bootloader from its internal EEPROM into the SRAM
over the BDM debug interface if the CPU is powered on with empty SRAM.
Patent: DE10142537A1
*/


#include "emu.h"

#include "cpu/m68000/m68020.h"
#include "cpu/m68000/m68000.h"
#include "machine/68340.h"
#include "machine/nvram.h"
#include "machine/rtc4543.h"
#include "machine/zulassungskarte2.h"
#include "video/hd63484.h"
#include "videocontroller.h"
#include "adp_steuereinheit.h"
#include "soundkarte.h"
#include "emupal.h"
#include "screen.h"

#include "stellafr.lh"
#include "jackj183.lh"

//#define VERBOSE 1
#include "logmacro.h"

namespace {

using board = adp_steuereinheit_device;

// outputs
// Board connector pin definitions are shared with the StellaFR driver.

class datenbank_state : public driver_device
{
public:
	datenbank_state(const machine_config &mconfig, device_type type, const char *tag) :
		driver_device(mconfig, type, tag),
		m_maincpu(*this, "maincpu"),
		m_steuereinheit(*this, "steuereinheit"),
		m_nvram(*this, "nvram"),
		m_rtc(*this, "rtc"),
		m_zlk(*this, "zlk"),
		m_soundkarte(*this, "soundboard"),
		m_anzdigit(*this, "anzdigit%u_%u", 0U, 0U),
		m_lamps(*this, "lamp%u_%u", 0U, 0U),
		m_leds(*this, "led%u", 0U)
	{ }

	void db512(machine_config &config);
	void db512_sound(machine_config &config);
	void jackpot(machine_config &config);
	void funland(machine_config &config);

protected:
	virtual void machine_start() override ATTR_COLD;
	virtual void machine_reset() override ATTR_COLD;

private:
	required_device<cpu_device> m_maincpu;
	required_device<board> m_steuereinheit;
	required_device<nvram_device> m_nvram;
	required_device<rtc4543_device> m_rtc;
	required_device<zulassungskarte2_device> m_zlk;
	optional_device<adp_soundkarte_device> m_soundkarte;
	output_finder<8, 4> m_anzdigit;
	output_finder<16,12> m_lamps;
	output_finder<2> m_leds;

	uint16_t m_gpt_port = 0;
	uint8_t m_zlk_data = 1;
	uint16_t gpt_port_r();
	void gpt_port_w(offs_t offset, uint16_t data, uint16_t mem_mask = ~0);

	uint16_t m_out_ma1 = 0;
	uint16_t m_out_ma2 = 0;
	uint16_t m_out_me = 0;
	uint16_t m_out_data3 = 0;
	uint16_t m_out_mux1 = 0;
	uint16_t m_out_mux2 = 0;
	uint8_t m_out_aw2 = 0;

	uint8_t m_strobe = 0;
	uint8_t m_anz_bank = 0;
	uint8_t m_anz_cycle = 0;
	int m_anz_prevpos = -1;
	uint8_t m_segments[4][8]{};

	uint8_t m_in_li1 = 0;
	uint8_t m_in_ma = 0;
	uint8_t m_in_t1 = 0;
	uint8_t m_in_t2 = 0;
	uint8_t m_in_emp2 = 0;
	uint8_t m_in_li2 = 0;

	uint8_t mux_r();
	void anz_strobe(uint8_t data);
	void jackpot_anz_strobe(uint8_t data);
	void update_digits();
	void mux_w(uint8_t data);
	void mux2_w(uint8_t data);
	void duart_output_w(uint8_t data);
	void lamp_w(bool second, uint16_t data);

	void funland_mem(address_map &map) ATTR_COLD;


	void mem_map(address_map &map) ATTR_COLD;
	void fc7_map(address_map &map) ATTR_COLD;

};


void datenbank_state::anz_strobe(uint8_t data)
{
	// Each latch transfers one segment line across eight positions. MUX1
	// carries the scan select in the first byte of each two-byte scan step.
	int const position = 7 - BIT(m_out_mux1, m_anz_bank ? 12 : 4, 3);
	if (!m_anz_bank)
	{
		if (position == 0 && m_anz_prevpos == 7)
			m_anz_cycle ^= 1;
		m_anz_prevpos = position;
	}

	int const field = 2 * m_anz_cycle + BIT(position, 2);
	uint8_t const segment = 1 << (2 * (position & 3) + m_anz_bank);
	for (int digit = 0; digit < 8; ++digit)
	{
		uint8_t &segments = m_segments[field][digit];
		segments = (segments & ~segment) | (BIT(data, 7 - digit) ? segment : 0);
	}

	m_anz_bank ^= 1;
	update_digits();
}

void datenbank_state::jackpot_anz_strobe(uint8_t data)
{
	// The J1.83 scanner at 001516 sends two ANZ1 bytes per row. The
	// first byte on MUX1 selects the row (ROM table at 0133E4).
	unsigned const select = BIT(m_out_mux1, m_anz_bank ? 12 : 4, 4);
	unsigned const half = m_anz_bank;
	m_anz_bank ^= 1;
	if (select != 0 && select < 9)
		return;
	unsigned const row = select ? 15 - select : 7;

	// Display 7's offsets at 03CF1C, in left-to-right order. The
	// writer at 006E04 puts each active-low font bit eight clocks apart.
	static constexpr uint8_t offsets[] = { 0x47, 0x07, 0x46, 0x43, 0x03, 0x42 };
	for (unsigned digit = 0; digit < std::size(offsets); ++digit)
	{
		uint8_t &glyph = m_segments[0][digit];
		for (unsigned bit = 0; bit < 7; ++bit)
		{
			unsigned const slot = offsets[digit] + 8 * bit;
			if ((slot >> 3) == (2 * row + half))
				glyph = (glyph & ~(1 << bit)) | (!BIT(data, 7 - (slot & 7)) << bit);
		}
		if (row == 7 && half)
			m_anzdigit[digit][0] = bitswap<7>(glyph, 3, 6, 5, 4, 1, 0, 2);
	}
}

void datenbank_state::update_digits()
{
	uint8_t decoded[4][8];
	for (int field = 0; field < 4; ++field)
	{
		for (int position = 0; position < 8; ++position)
		{
			uint8_t const segments = m_segments[field][position];
			decoded[field][position] = BIT(field, 0)
				? bitswap<7>(segments, 4, 1, 6, 5, 7, 3, 2)
				: bitswap<7>(segments, 3, 4, 2, 1, 0, 6, 5);
			// Publish in 4094 output order (Anzout0 = QP0).
			m_anzdigit[7 - position][field] = decoded[field][position];
		}
	}
}

void datenbank_state::lamp_w(bool second, uint16_t data)
{
	// LS0-LS11 are followed by the three LZ address bits and EnSDAp.
	// Showdown sends lamp data with EnSDAp set, so it cannot qualify the latch.
	unsigned const row = BIT(data, 12, 3) + (second ? 8 : 0);
	for (int column = 0; column < 12; ++column)
		m_lamps[row][column] = BIT(data, column);
}

void datenbank_state::mux2_w(uint8_t data)
{
	bool enme1  = BIT(data, board::U5_EN1ME);
	bool enme2  = BIT(data, board::U5_EN2ME);
	bool aw2    = BIT(data, board::U5_AW2);
	bool enmux1 = BIT(data, board::U5_ENMUX1); //enable lamps/buttons
	bool enmux2 = BIT(data, board::U5_ENMUX2);

	if (enme1)
	{
		LOG("1MA  %04x\n",m_out_ma1);
		LOG("ME   %04x\n",m_out_me);
		m_in_li1  = 0x00;
	}

	if (enme2)
	{
		LOG("2MA  %04x\n",m_out_ma2);
		m_in_emp2 = 0x00;
		m_in_li2  = 0x00;
	}

	m_out_aw2 = (m_out_aw2 << 1) | aw2;

	if (!enmux1 && BIT(m_strobe, board::U5_ENMUX1))
		m_anz_bank = 0;

	m_steuereinheit->serial_strobe_w(data);

	if (enmux1)
	{
		if (!BIT(m_strobe, board::U5_ENMUX1))
			lamp_w(false, m_out_mux1);
		m_in_li1 = 0x00;
	}

	if (enmux2)
	{
		if (!BIT(m_strobe, board::U5_ENMUX2))
			lamp_w(true, m_out_mux2);
		m_in_li2 = 0x00;
	}
	m_strobe = data;
}

uint8_t datenbank_state::mux_r()
{
	uint8_t data = 0x00;

	if (BIT(m_in_li1, 0))   data |= (1 << board::U10_OUTLI1);
	if (BIT(m_in_ma, 0))    data |= (1 << board::port_u10::U10_OUTMA);
	if (BIT(m_in_t1, 0))    data |= (1 << board::U10_OUTT1);
	if (BIT(m_in_t2, 0))    data |= (1 << board::port_u10::U10_OUTT2);
	if (BIT(m_in_emp2, 0))  data |= (1 << board::port_u10::U10_EMP2);
	if (BIT(m_in_li2, 0))   data |= (1 << board::port_u10::U10_LI2);

	m_in_li1 = m_in_li1 >> 1;
	m_in_ma = m_in_ma >> 1;
	m_in_t1 = m_in_t1 >> 1;
	m_in_t2 = m_in_t2 >> 1;
	m_in_emp2 = m_in_emp2 >> 1;
	m_in_li2 = m_in_li2 >> 1;

	return m_steuereinheit->serial_inputs(data);
}

void datenbank_state::mux_w(uint8_t data)
{
	// anz goes into one 74hc4094
	// mux has 2 chained for lamp cols 0 - 11, 3 bits for lz encoded and EnSDAp

	m_out_ma1   = (m_out_ma1   << 1) | BIT(data, board::U1_1MA); //double
	m_out_ma2   = (m_out_ma2   << 1) | BIT(data, board::U1_2MA);
	m_steuereinheit->serial_data_w(data);
	m_out_me    = (m_out_me    << 1) | BIT(data, board::U1_ME);
	m_out_data3 = (m_out_data3 << 1) | BIT(data, board::U1_D3OUT);
	m_out_mux1  = (m_out_mux1  << 1) | BIT(data, board::U1_MUX1);
	m_out_mux2  = (m_out_mux2  << 1) | BIT(data, board::U1_MUX2);
}

void datenbank_state::duart_output_w(uint8_t data)
{
	m_leds[0] = !BIT(data, board::PORT_O_LED0);
	m_leds[1] = !BIT(data, board::PORT_O_SDA);
	// ZLK host TX/clock line is DUART output bit 3.
	m_zlk->host_w(BIT(data, 3));
}

uint16_t datenbank_state::gpt_port_r()
{
	// GP7 is the bidirectional RTC data pin; the high byte is the DDR.
	if (!BIT(m_gpt_port, 15))
		return (m_gpt_port & ~0x0080) | (m_rtc->data_r() << 7);

	return m_gpt_port;
}

void datenbank_state::gpt_port_w(offs_t offset, uint16_t data, uint16_t mem_mask)
{
	COMBINE_DATA(&m_gpt_port);

	// Until the MC68331 GPT is emulated, handle its RTC GPIO here.
	uint8_t const pins = m_gpt_port & (m_gpt_port >> 8);
	m_rtc->wr_w(BIT(pins, 5));
	if (BIT(m_gpt_port, 15))
		m_rtc->data_w(BIT(pins, 7));
	m_rtc->ce_w(BIT(pins, 6));
	m_rtc->clk_w(BIT(pins, 4));
}

void datenbank_state::funland_mem(address_map &map)
{
	map.global_mask(0x00ffffff);
	map(0x000000, 0x0fffff).ram().share("nvram");
	// controlled by U17 74HC138
	map(0x800080, 0x80009f).rw("videocontroller0", FUNC(adp_videocontroller_device::read), FUNC(adp_videocontroller_device::write));
	map(0x8000c1, 0x8000c1).w(FUNC(datenbank_state::mux2_w)); // Y3 SP/ME II out
	map(0x800100, 0x800100).lr8(NAME([]() -> u8 { return 1; })); // sound board serial input idles high
	// The unconnected active-low button chain must idle high or the payout key repeats.
	map(0x800101, 0x800101).lr8(NAME([this]() { return u8(mux_r() | (1 << board::U10_OUTT1)); })).w(FUNC(datenbank_state::mux_w));
	map(0x800141, 0x800141).rw("steuereinheit:aysnd", FUNC(ay8910_device::data_r), FUNC(ay8910_device::address_w)); // Y5
	map(0x800143, 0x800143).w("steuereinheit:aysnd", FUNC(ay8910_device::data_w)); // Y5
	map(0x800180, 0x80019f).rw("steuereinheit:duart", FUNC(mc68681_device::read), FUNC(mc68681_device::write)).umask16(0x00ff);
	map(0x800197, 0x800197).w(m_steuereinheit, FUNC(board::coin_tx_w));
	// Y7 NC
	map(0xfff000, 0xffffff).ram();
	map(0xfff906, 0xfff907).rw(FUNC(datenbank_state::gpt_port_r), FUNC(datenbank_state::gpt_port_w));
}

void datenbank_state::mem_map(address_map &map)
{
	map.global_mask(0x00ffffff);
	map(0x000000, 0x0fffff).ram().share("nvram");
	map(0x000000, 0x0003ff).rom().region("nvram",0x1100);
	// controlled by U17 74HC138
	map(0x800001, 0x800001).w("steuereinheit:dac", FUNC(dac_byte_interface::data_w)); // Y0
	// Y1 device on cpu board
	// Y2 device on cpu board
	map(0x8000c1, 0x8000c1).w(FUNC(datenbank_state::mux2_w)); // Y3 SP/ME II out
	if (subdevice("soundboard"))
	{
		map(0x800100, 0x800100).r(m_soundkarte, FUNC(adp_soundkarte_device::data_r)); // Y4 sound board reply
		map(0x800101, 0x800101).r(FUNC(datenbank_state::mux_r)); // Y4 inputs
	}
	else
		map(0x800100, 0x800101).r(FUNC(datenbank_state::mux_r)); // Y4 inputs
	map(0x800101, 0x800101).w(FUNC(datenbank_state::mux_w)); // Y4 serial data
	map(0x800141, 0x800141).rw("steuereinheit:aysnd", FUNC(ay8910_device::data_r), FUNC(ay8910_device::address_w)); // Y5
	map(0x800143, 0x800143).w("steuereinheit:aysnd", FUNC(ay8910_device::data_w)); // Y5
	map(0x800180, 0x80019f).rw("steuereinheit:duart", FUNC(mc68681_device::read), FUNC(mc68681_device::write)).umask16(0x00ff); // Y6
	map(0x800197, 0x800197).w(m_steuereinheit, FUNC(board::coin_tx_w));
	// Y7 NC
	map(0xfff000, 0xffffff).ram();
	map(0xfff906, 0xfff907).rw(FUNC(datenbank_state::gpt_port_r), FUNC(datenbank_state::gpt_port_w));
}

void datenbank_state::fc7_map(address_map &map)
{
	map.global_mask(0x00ffffff);
	map(0xfffff5, 0xfffff5).r(m_steuereinheit, FUNC(board::irq_vector_r));
}

void datenbank_state::machine_start()
{
	save_item(NAME(m_out_ma1));
	save_item(NAME(m_out_ma2));
	save_item(NAME(m_out_me));
	save_item(NAME(m_out_data3));
	save_item(NAME(m_out_mux1));
	save_item(NAME(m_out_mux2));
	save_item(NAME(m_out_aw2));
	save_item(NAME(m_strobe));
	save_item(NAME(m_anz_bank));
	save_item(NAME(m_anz_cycle));
	save_item(NAME(m_anz_prevpos));
	save_item(NAME(m_segments));
	machine().save().register_postload(save_prepost_delegate(FUNC(datenbank_state::update_digits), this));

	save_item(NAME(m_gpt_port));
	save_item(NAME(m_zlk_data));

	if (!strcmp(machine().system().name, "asiasun"))
	{
		// Temporary service initialization bypass for testing.  NVRAM is loaded
		// after machine_start, and the firmware also clears these flags on boot.
		address_space &space = m_maincpu->space(AS_PROGRAM);
		space.install_read_handler(0x0d516c, 0x0d516d, read16smo_delegate(*this, []() { return uint16_t(0x5aa5); }, "test_init_marker_r"));
		space.install_read_handler(0x0d578c, 0x0d578d, read16smo_delegate(*this, []() { return uint16_t(0x5aa5); }, "test_init_marker_r"));
		// Temporary approval-card handshake bypass.  The real card shifts its
		// response through DUART IP3 and the task records success in dc424.
		space.install_read_handler(0x0dc424, 0x0dc424, read8smo_delegate(*this, []() { return uint8_t(3); }, "test_card_status_r"));
		// The periodic check also validates the card's model and approval number.
		// Keep this with the temporary handshake bypass until the card works.
		space.install_read_handler(0x0dc42c, 0x0dc42c, read8smo_delegate(*this, []() { return uint8_t(1); }, "test_card_identity_r"));
	}
}

void datenbank_state::machine_reset()
{
	m_gpt_port = 0;
	// The application distinguishes a cold start by the initial stack pointer.
	// Patch the writable vector because the CPU fetches it after machine_reset.
	m_maincpu->space(AS_PROGRAM).write_dword(0x000000, 0x000ffffe);

	// The boot ROM checks this marker in the CPU board's local work RAM.
	m_maincpu->space(AS_PROGRAM).write_dword(0xfffd00, 0x494e4954);

	m_out_mux1 = 0;
	m_strobe = 0;
	m_anz_bank = 0;
	m_anz_cycle = 0;
	m_anz_prevpos = -1;
	std::memset(m_segments, 0, sizeof(m_segments));
	update_digits();
}

static INPUT_PORTS_START( db512 )
	PORT_START("IN0")
	PORT_BIT( 0x0001, IP_ACTIVE_HIGH, IPT_GAMBLE_HIGH ) // Left
	PORT_BIT( 0x0002, IP_ACTIVE_HIGH, IPT_START )
	PORT_BIT( 0x0004, IP_ACTIVE_HIGH, IPT_SLOT_STOP1 )
	PORT_BIT( 0x0008, IP_ACTIVE_HIGH, IPT_SLOT_STOP2 )
	PORT_BIT( 0x0010, IP_ACTIVE_HIGH, IPT_GAMBLE_LOW ) // Right

	PORT_INCLUDE(adp_service_door)
INPUT_PORTS_END

void datenbank_state::db512(machine_config &config)
{
	// MC68331 (CPU32); use a 68020 core until its on-chip peripherals are available.
	M68020(config, m_maincpu, 16000000);
	m_maincpu->set_addrmap(AS_PROGRAM, &datenbank_state::mem_map);
	m_maincpu->set_addrmap(m68000_device::AS_CPU_SPACE, &datenbank_state::fc7_map);

	RTC4543(config, m_rtc, 32.768_kHz_XTAL);

	ADP_STEUEREINHEIT(config, m_steuereinheit, 0);
	m_steuereinheit->serienplan_callback(0).set(FUNC(datenbank_state::anz_strobe));
	m_steuereinheit->irq_callback().set_inputline(m_maincpu, M68K_IRQ_2); // ?
	m_steuereinheit->duart_output_callback().set(FUNC(datenbank_state::duart_output_w));
	m_steuereinheit->duart_input_callback().set([this]() { return ioport("DOOR")->read() | (m_zlk_data ? 0x08 : 0x00); });
	m_steuereinheit->psg_port_a_callback().set_ioport("IN0");

	// Keep the Datenbank PSG clock and audio routing.
	m_steuereinheit->set_psg_output(1_MHz_XTAL, 0.85);
	m_steuereinheit->disable_dac_audio();
	m_steuereinheit->set_serial_a_option(nullptr);

	ZULASSUNGSKARTE2(config, m_zlk, 16_MHz_XTAL);
	m_zlk->data_cb().set([this](int state) { m_zlk_data = state; });

	NVRAM(config, m_nvram, nvram_device::DEFAULT_NONE);
}

void datenbank_state::db512_sound(machine_config &config)
{
	db512(config);
	ADP_SOUNDKARTE(config, m_soundkarte);
	config.set_maximum_quantum(attotime::from_nsec(250));
	m_steuereinheit->duart_output_callback().append(m_soundkarte, FUNC(adp_soundkarte_device::duart_output_w));
}

void datenbank_state::jackpot(machine_config &config)
{
	db512_sound(config);
	m_steuereinheit->serienplan_callback(0).set(FUNC(datenbank_state::jackpot_anz_strobe));
}

void datenbank_state::funland(machine_config &config)
{
	db512(config);
	m_steuereinheit->subdevice<adp_bus_device>("muenzeinheit")->set_default_option("nri");
	m_steuereinheit->duart_input_callback().set([this]() { return (ioport("DOOR")->read() ^ 0x10) | (m_zlk_data ? 0x08 : 0x00); });

	m_maincpu->set_addrmap(AS_PROGRAM, &datenbank_state::funland_mem);

	ADP_VIDEOCONTROLLER_ENCODER(config, "videocontroller0").set_gfx_region(":gfx1").set_high_resolution(true).set_auto_configure_screen(false);

}

ROM_START(asiasun)
    ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD("asiasun.bin", 0x00000, 0x100000, CRC(449c5104) SHA1(991a71dbb54547bab6f86263d81f597fabda4964))

	ROM_REGION16_BE( 0x100000, "gfx1", 0 )
	ROM_LOAD16_BYTE("asian_sun_deutsch_video_f1_speicher_1_m27c4001.bin", 0x00000, 0x80000, CRC(048bb5f4) SHA1(f0d12c9bc3cc4dd26e16e8271ea96b609e5801e2))
	ROM_LOAD16_BYTE("asian_sun_deutsch_video_f1_speicher_2_m27c4001.bin", 0x00001, 0x80000, CRC(f0bb1263) SHA1(2bc58bda6375b4291cfb04919f6b6bc21109096d))
ROM_END

ROM_START( brisant )
    ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x00400, 0x00bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x00fc0, 0x00040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "brisant_ec1.xc.dec.bin",     0x001000, 0x052404, CRC(83b81f46) SHA1(5c83bf81f285cac8a918dc5fdcb270a57588a1b9) )
ROM_END

ROM_START( showdec1 )
    ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x00400, 0x00bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x00fc0, 0x00040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "showdown_ec1_decrypted.bin", 0x01000, 0x50c04, CRC(39f72304) SHA1(a4c383f83a8c455c59fd16af3608119b1fab4f5b) )
ROM_END

ROM_START( egyptfun )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "egypt_fun.bin", 0x001000, 0x081004, CRC(fd96bdc7) SHA1(e6edd33305452708349e7091db60e2dd80a4a0af) )
ROM_END

ROM_START( siriusje )
    ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x00400, 0x00bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x00fc0, 0x00040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "sirius_jackpot_ext_c2.xc.dec.bin",   0x001000, 0x018804, CRC(010a61e5) SHA1(1117ad3d97f0a08c4111ac52e9bf4edea0b0bac5) )
ROM_END

// Red Datenbank SRAM images combine the shared loader and EEPROM with the decrypted application.
// Application filenames come from the dump collection, and years from the firmware headers.

ROM_START( adp10cc2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "adp_1002_-_new_star_cc2.xc.dec.bin", 0x001000, 0x06e004, CRC(08c41905) SHA1(f4d6cbf2fe4b29a7521648c0d651dfd7b547bf86) )
ROM_END

ROM_START( adp100c2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "adp_1002_-_new_star_jackpot_c2.xc.dec.bin", 0x001000, 0x019404, CRC(97cc809d) SHA1(8371f77f663f5506dd69168f476ccca792e04387) )
ROM_END

ROM_START( alsunec1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "alsuna_ec1.xc.dec.bin", 0x001000, 0x047c04, CRC(b46a532e) SHA1(344776b5dcd8f0d03c015a6fcf7bc4280594f26f) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Alsuna.bin", 0x000000, 0x200000, CRC(c18bf1d3) SHA1(7f448524af421759dc140d098b7b5067e246481d) )
ROM_END

ROM_START( annotec1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "anno_tobak_g_ec1.xc.dec.bin", 0x001000, 0x048404, CRC(08348881) SHA1(02b4b41bc2b4424e25d5b18e74ae58dbf736e2bf) )
ROM_END

ROM_START( bluebac2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "blue_ball_12_c2_.xc.dec.bin", 0x001000, 0x051804, CRC(2f1b55f0) SHA1(ab1bb318f0f680b8003bb4afcdaad9f192b8642f) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Blue Ball.bin", 0x000000, 0x200000, CRC(6207bc91) SHA1(848ce3d959210717cb9f17f7c1b2fb459163ef53) )
ROM_END

ROM_START( bluepcc4 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "blue_power_d12_cc4.xc.dec.bin", 0x001000, 0x067c04, CRC(690c0aa0) SHA1(77657d4f5cded85cb8a4197a0248e3196cdeb58e) )
ROM_END

ROM_START( bobbycc1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "bobby_d12_cc1.xc.dec.bin", 0x001000, 0x071c04, CRC(dc45d4b3) SHA1(ff7d2a41ec42a3e0fa1683976228492adb729a71) )
ROM_END

ROM_START( bravoe3 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "bravo_e3.xc.dec.bin", 0x001000, 0x046040, CRC(91d1bbdd) SHA1(61bd1b7b6a0c33115b73ae648e69cd6c61fe0832) )
ROM_END

ROM_START( bravoh1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "bravo_h1.xc.dec.bin", 0x001000, 0x04f804, CRC(de2ff490) SHA1(d09c225c8f50d7369956650e59291eecd27a34fd) )
ROM_END

ROM_START( breakcc2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "break_out_cc2.xc.dec.bin", 0x001000, 0x061804, CRC(554af971) SHA1(6f75b0be04d3580812b08ed1cf665f10bf0b4df6) )
ROM_END

ROM_START( breakcc3 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "break_out_cc3.xc.dec.bin", 0x001000, 0x061804, CRC(12b794f9) SHA1(94a765219fd2007dc968dae9cf32bef43bcddce1) )
ROM_END

ROM_START( brillcc2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "brillant_d12_cc2.xc.dec.bin", 0x001000, 0x06b404, CRC(48a3f0a5) SHA1(db12883cced550c4335ae91e7fd4b965a23299e2) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Brillant.bin", 0x000000, 0x200000, CRC(174e796c) SHA1(ee4c9078cadfc08fe613acf6fe045ad7dd64f313) )
ROM_END

ROM_START( bungeec2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "bungee_ec2_.xc.dec.bin", 0x001000, 0x04a804, CRC(c3509899) SHA1(54127a19bafc3c986dc7c2495c946e9aa28ca249) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Bungee.bin", 0x000000, 0x200000, CRC(2dd69c08) SHA1(eb8dd00721f8f467b89ab792ff6090e2215111ba) )
ROM_END

ROM_START( cairocc3 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "cairo_150_d12_cc3.xc.dec.bin", 0x001000, 0x074c04, CRC(08244cca) SHA1(b289e10f22a8dcdf891eafdb3984fdd99c22f8b4) )
ROM_END

ROM_START( cairocc4 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "cairo_150_d12_cc4.xc.dec.bin", 0x001000, 0x074c04, CRC(b0ed650f) SHA1(6abd8c09100ec85ad04b248a3aefcc44bc381617) )
ROM_END

ROM_START( cashfcc3 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "cashfun_d12_cc3.xc.dec.bin", 0x001000, 0x06b804, CRC(86dc89f9) SHA1(8fd64136b308dac5cc5598b982d083fd54ba0d4a) )
ROM_END

ROM_START( casteec1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "castell_ec1.xc.dec.bin", 0x001000, 0x044c04, CRC(f35142c4) SHA1(7ae3ca61db80bf7a0466b6a70a561b9da4911aeb) )
ROM_END

ROM_START( chilicc1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "chili_d12_cc1.xc.dec.bin", 0x001000, 0x06b804, CRC(48b3e7f5) SHA1(439603fabd425f86f2a1af866da64c2f7817d5b1) )

	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Chilli.bin", 0x000000, 0x200000, CRC(4491b487) SHA1(a703318c14320436630041e6c2d23195d74f397f) )
ROM_END

ROM_START( chilicc2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "chili_d12_cc2.xc.dec.bin", 0x001000, 0x06b804, CRC(41696ded) SHA1(98d22d660ef1e609bc737d2b6bee1a05ab5edb61) )

	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Chilli.bin", 0x000000, 0x200000, CRC(4491b487) SHA1(a703318c14320436630041e6c2d23195d74f397f) )
ROM_END

ROM_START( cinemcc1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "cinema_d12_cc1.xc.dec.bin", 0x001000, 0x070004, CRC(ed67abf7) SHA1(cbe2adf7710bcfb72ddfd28d983f2442c63a70c8) )
ROM_END

ROM_START( crisscc2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "criss_cross_cc2.xc.dec.bin", 0x001000, 0x065004, CRC(be4e36c9) SHA1(5b977bb3e4e95e63c2b18754105a6245d5ee43c2) )
ROM_END

ROM_START( crococc2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "croco_d12_cc2.xc.dec.bin", 0x001000, 0x073804, CRC(3c4fb61d) SHA1(6d3e247c6c9b73708cd400a231ad967837ddfd94) )
ROM_END

ROM_START( cruiscc5 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "cruiser_cc5.xc.dec.bin", 0x001000, 0x074804, CRC(6e43c2e3) SHA1(7aeb2d398c1baeb28534a2685c524529b53fafdc) )

	ROM_REGION( 0x400000, "soundkarte", 0 )
	ROM_LOAD( "JS28F320J3D@TSOP56 adp Cruiser Dsp Flash .BIN", 0x000000, 0x400000, CRC(56b45015) SHA1(73081f68939703eab882a50c98fc3bbd9585c1dc) )
ROM_END

ROM_START( diegocc2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "diego_d12_cc2.xc.dec.bin", 0x001000, 0x06f804, CRC(f4758bb3) SHA1(26bca2f24ee0d6bd07978747d8ca6c0ba97ab456) )
ROM_END

ROM_START( diegocc3 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "diego_d12_cc3.xc.dec.bin", 0x001000, 0x06e404, CRC(adea5b32) SHA1(d4362d41e1e5d7613afc5049dfeee8af1ffc4b1f) )
ROM_END

ROM_START( dublicc3 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "dublin_d12_cc3.xc.dec.bin", 0x001000, 0x073804, CRC(b9663494) SHA1(fa76c8b772660cf8ef08b04af823880274b97b61) )
ROM_END

ROM_START( dublicc1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "dublin_d12_cc1.xc.dec.bin", 0x001000, 0x072c04, CRC(d9cd46b4) SHA1(8dd3c837c3fa9de79853bdd9e0236296ceae07fd) )
ROM_END

ROM_START( dynastc1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "dynasty_12_c1.xc.dec.bin", 0x001000, 0x04c804, CRC(2c5c62eb) SHA1(3e95893fc7c26a8353d61faea8707013b0900912) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Dynasty.bin", 0x000000, 0x200000, CRC(bafb4a59) SHA1(ede3b70381b15c5e7f6d5177ce1e4a1ddc863cd4) )
ROM_END

ROM_START( euroccc2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "eurocup cc2.xc.dec.bin", 0x001000, 0x065c04, CRC(7e2dd7f5) SHA1(a264d6e5e0bc30d0f50ea0f4deece128874e9b92) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Euro Cup.bin", 0x000000, 0x200000, CRC(c4dbc7db) SHA1(8dc62c4956a8f0c59a980f4ffafed7149432e053) )
ROM_END

ROM_START( focusec1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "focus_ec1.xc.dec.bin", 0x001000, 0x048404, CRC(1bb0a315) SHA1(f1457f9e3fab86ca9d25fd96eb9d1433824d7498) )
ROM_END

ROM_START( garanec1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "garant_g_ec1.xc.dec.bin", 0x001000, 0x04ac04, CRC(ce8643b5) SHA1(49b328fe792f45f4d8f217883f555acbb7f93014) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Garant G.bin", 0x000000, 0x200000, CRC(48f76a82) SHA1(7f20a21f46f751a5c267e49da0c3752ef15937f3) )
ROM_END

ROM_START( glueccc1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "glueckauf_d12_cc1.xc.dec.bin", 0x001000, 0x06bc04, CRC(75206efe) SHA1(598a6317cd4ed63ef0bb8f6c7b790b01aa34a9f1) )
ROM_END

ROM_START( goldcuc4 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "merkur_gold_cup_c4.xc.dec.bin", 0x001000, 0x04bc04, CRC(93d30746) SHA1(de3108b197938dae82a7fed4d6c544648b20afcd) )
ROM_END

ROM_START( goldscc1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "gold_star_d12_cc1.xc.dec.bin", 0x001000, 0x06a804, CRC(261de97d) SHA1(2cf2d690d007a3083c6dae61cfebd03dbf7302a7) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Gold Star.bin", 0x000000, 0x200000, CRC(10139c20) SHA1(06100edd352a86817b1453e1fb40ed24eef7fd23) )
ROM_END

ROM_START( goldenc1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "golden_fight_d12_c1.xc.dec.bin", 0x001000, 0x066c04, CRC(4d7f5584) SHA1(64acb97c18342cc9e754ada5cc37617e7ed00aa1) )

	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Golden_Fight.bin", 0x000000, 0x200000, CRC(779d3c1c) SHA1(dfc54323ffd193913fd9c4b1646df418957e3cfc) )
ROM_END

ROM_START( happyec1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "happy_ec1.xc.dec.bin", 0x001000, 0x047004, CRC(552f92e8) SHA1(23e373e819158d41d517d1ba8c30b0a8cb8ae1cb) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Happy.bin", 0x000000, 0x200000, CRC(a5ebb01f) SHA1(cd0fe4020888a633441574f50464e6a226a9885f) )
ROM_END

ROM_START( happyh1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "happy_h1.xc.dec.bin", 0x001000, 0x047404, CRC(f1bd6937) SHA1(38e7d314fefa5590d770ae43816cfc774e9e6dd1) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Happy.bin", 0x000000, 0x200000, CRC(a5ebb01f) SHA1(cd0fe4020888a633441574f50464e6a226a9885f) )
ROM_END

ROM_START( highlec2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "highlight_winner_ec2.xc.dec.bin", 0x001000, 0x044c04, CRC(4ab9d3ca) SHA1(ca7c6e5a59769449d25e2a8f6ade3ba7de31b73e) )
ROM_END

ROM_START( hotpecc2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "hot_pepper_cc2.xc.dec.bin", 0x001000, 0x068804, CRC(b06ffa47) SHA1(b2803b656821cf477e53f05e31b0d9f8d56c7702) )
ROM_END

ROM_START( impulcc2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "impuls_100_d12_cc2.xc.dec.bin", 0x001000, 0x06e004, CRC(24ac14ae) SHA1(1c2a26b23f4dc8c988b9ce3486278188d44a0f96) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Impulse 100.bin", 0x000000, 0x200000, CRC(10139c20) SHA1(06100edd352a86817b1453e1fb40ed24eef7fd23) )
ROM_END

ROM_START( jokergc1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "joker g c1.xc.dec.bin", 0x001000, 0x048404, CRC(bf53bd4b) SHA1(f503ff24573b397c951e0bf0454b32bcc305fac5) )
ROM_END

ROM_START( jokerec2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "joker_g_ec2.xc.dec.bin", 0x001000, 0x047404, CRC(88412fb2) SHA1(45d93031a3589619c34d5df2dca4c764211ee7cd) )
ROM_END

ROM_START( jokerhc1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "joker_herz_as_c1.xc.dec.bin", 0x001000, 0x038404, CRC(18ab335b) SHA1(d7ed486c50b9f6aecf1edb74daacda07deb7bb31) )
ROM_END

ROM_START( jokerhe1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "joker_herz_as_e1.xc.dec.bin", 0x001000, 0x036004, CRC(07603a7a) SHA1(7ac3e0d3f885002a6b73196a8c22a9ebc0b4b5c1) )
ROM_END

ROM_START( kaisecc2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "kaiser_bon_bon_d12_cc2.xc.dec.bin", 0x001000, 0x071c04, CRC(db360171) SHA1(36d12061390901cb30855eb29f1671a369d9fdc6) )
ROM_END

ROM_START( kaisecc3 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "kaiser_bon_bon_d12_cc3.xc.dec.bin", 0x001000, 0x072004, CRC(bb6f8d40) SHA1(e8cbf0b5dc19d3cda3caad76b10c167d7dd660de) )
ROM_END

ROM_START( kaisecc1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "kaiser_cool_d12_cc1.xc.dec.bin", 0x001000, 0x06d404, CRC(f9148b58) SHA1(5301b1bc6c49fca0abc04e81cdfae6c0136301f1) )
ROM_END

ROM_START( kmagicc1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "kaiser_magier_d12_cc1.xc.dec.bin", 0x001000, 0x06e404, CRC(a8b54411) SHA1(d34cb0efea1cbe518bc141b9f95bc84a465738cf) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Kaiser Magier.bin", 0x000000, 0x200000, CRC(10139c20) SHA1(06100edd352a86817b1453e1fb40ed24eef7fd23) )
ROM_END

ROM_START( ladyblc1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "lady_blue_quick_d12_c1.xc.dec.bin", 0x001000, 0x054004, CRC(9976161e) SHA1(a8286c2b93a078209133c49be3f22193064a7aa4) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Lady Blue.bin", 0x000000, 0x200000, CRC(6c88d9fc) SHA1(b236785c2565e6817c81c05e63a25316e22e6946) )
ROM_END

ROM_START( lifec2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "life_12_c2.xc.dec.bin", 0x001000, 0x04b404, CRC(dd9bc778) SHA1(cdc5f936e8d793c11663d83d4b0fb60813421355) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Mega Live.bin", 0x000000, 0x200000, CRC(17cae2a5) SHA1(8a2b3d68c2dc4d5b43ec035e8268fc322338215d) )
ROM_END

ROM_START( lifec1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "mega-life_c1.xc.dec.bin", 0x001000, 0x04f804, CRC(9a4c83a5) SHA1(99d895d6c735511a9a0ad7f93991f5508fc84e48) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Mega Live.bin", 0x000000, 0x200000, CRC(17cae2a5) SHA1(8a2b3d68c2dc4d5b43ec035e8268fc322338215d) )
ROM_END

ROM_START( mexiccc1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "mega-mexico_d12_cc1.xc.dec.bin", 0x001000, 0x06e804, CRC(76ea53da) SHA1(3d3473e80319fc3ac42629cd199e801c20265e36) )
ROM_END

ROM_START( pancc1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "mega-pan_d12_cc1.xc.dec.bin", 0x001000, 0x06bc04, CRC(1231c7f2) SHA1(2e66e198f2091c8af81a0edca532650f47fd5f30) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Mega Pan.bin", 0x000000, 0x200000, CRC(34bd61ca) SHA1(ca78643167bf2f384532e5a05e6a506466d0336d) )
ROM_END

ROM_START( roadcc1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "mega-road_d12_cc1.xc.dec.bin", 0x001000, 0x070804, CRC(afda39a8) SHA1(fc156d6a8d40dc6ae3f6785b02eb14555909f2a2) )
ROM_END

ROM_START( roadcc3 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "mega-road_d12_cc3.xc.dec.bin", 0x001000, 0x071404, CRC(c2ea0839) SHA1(034ba3d57b432132166c755009344945b0ecbca3) )
ROM_END

ROM_START( turboec2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "mega-turbo-sunny_12_ec2.xc.dec.bin", 0x001000, 0x047804, CRC(950fca18) SHA1(7631b8713b451763905d37a922df783aa99e2cf3) )
ROM_END

ROM_START( xec1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "mega-x_12_ec1.xc.dec.bin", 0x001000, 0x04a004, CRC(058e4b42) SHA1(86d48bc0c1ae204bb48957c08b4b0d7d7acd424f) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Maga X.bin", 0x000000, 0x200000, CRC(c584499a) SHA1(a9568245756bbcaa49c78d0308df0815d5bdfe11) )
ROM_END

ROM_START( xe1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "mega-x_e1.xc.dec.bin", 0x001000, 0x041804, CRC(325eea1d) SHA1(49ef70d93def7a25db656a43661b8e4028ca4b38) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Maga X.bin", 0x000000, 0x200000, CRC(c584499a) SHA1(a9568245756bbcaa49c78d0308df0815d5bdfe11) )
ROM_END

ROM_START( mega19c1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "mega199_12_c1.xc.dec.bin", 0x001000, 0x047804, CRC(633814ed) SHA1(d6a048322c00001b8c11d979cc9c2ec5c3e5bf66) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Mega 199.bin", 0x000000, 0x200000, CRC(9e88e43b) SHA1(4d116c05741d7d62f29d9f604df626e848c03020) )
ROM_END

ROM_START( mega199l )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "mega199_led.xc.dec.bin", 0x001000, 0x048c04, CRC(e4e420eb) SHA1(7f8e572bf0e18e00d5a5632dcc1b416b31987ec7) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Mega 199.bin", 0x000000, 0x200000, CRC(9e88e43b) SHA1(4d116c05741d7d62f29d9f604df626e848c03020) )
ROM_END

ROM_START( aircc1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "mega_air_d12_cc1.xc.dec.bin", 0x001000, 0x069804, CRC(f4dc9558) SHA1(29326356f4a0fbc6b4daf79d666e909f06aecc21) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Mega Air.bin", 0x000000, 0x200000, CRC(43f6587d) SHA1(e444cc86a17cd97b977d8ced9b80f44470c4a672) )
ROM_END

ROM_START( denverc1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "mega_denver_d12_c1.xc.dec.bin", 0x001000, 0x053c04, CRC(8e0d0ffc) SHA1(65a079bf69a2fd887b48367b9b5ea0bcbf27c2b0) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Denver.bin", 0x000000, 0x200000, CRC(554c406f) SHA1(4a6e0441c827ad448d9b8197fdda948e6c80dd83) )
ROM_END

ROM_START( denvecc2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "mega_denver_d12_cc2.xc.dec.bin", 0x001000, 0x06a804, CRC(6be54239) SHA1(b4eee184f07f1c583ee706164c813e455d282f5d) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Denver.bin", 0x000000, 0x200000, CRC(554c406f) SHA1(4a6e0441c827ad448d9b8197fdda948e6c80dd83) )
ROM_END

ROM_START( ghostcc1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "mega_ghost_d12_cc1.xc.dec.bin", 0x001000, 0x06bc04, CRC(0d16af01) SHA1(1b09574c5fda8a6741361b3327588cdce4d75306) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Ghost.bin", 0x000000, 0x200000, CRC(59f9a8e3) SHA1(e4a02dc6dcd118307cd36102e8d8cd3bde6998fd) )
ROM_END

ROM_START( pancc2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "mega_pan_d12_cc2.xc.dec.bin", 0x001000, 0x06b404, CRC(9955f5fb) SHA1(1a8becbf0f52d9717cf8ffaf2e1eed78e7b0e3cd) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Mega Pan.bin", 0x000000, 0x200000, CRC(34bd61ca) SHA1(ca78643167bf2f384532e5a05e6a506466d0336d) )
ROM_END

ROM_START( turboec1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "mega_turbo_sunny_12_ec1.xc.dec.bin", 0x001000, 0x047404, CRC(45a14ef1) SHA1(cb2320070fb9bbaa46be2283b6671512c7e75a5d) )
ROM_END

ROM_START( xec2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "mega_x_ec2.xc.dec.bin", 0x001000, 0x04a804, CRC(d96bc712) SHA1(d3f49beb8eafd121ab99d36b289c5239871f2baa) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Maga X.bin", 0x000000, 0x200000, CRC(c584499a) SHA1(a9568245756bbcaa49c78d0308df0815d5bdfe11) )
ROM_END

ROM_START( zackc1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "mega_zack_d12_c1.xc.dec.bin", 0x001000, 0x04f004, CRC(2eb95c8a) SHA1(e1718ef5aa06ef17a18dc02905d25b060d44eb76) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Mega Zack.bin", 0x000000, 0x200000, CRC(ceb3b890) SHA1(66f983e44ed94872c909a3ce906cdf278475a130) )
ROM_END

ROM_START( zackcc1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "mega_zack_d12_cc1.xc.dec.bin", 0x001000, 0x054004, CRC(b8bb5b34) SHA1(d3ee9031b97dd9b60b0f83bb8add613f10f93d75) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Mega Zack.bin", 0x000000, 0x200000, CRC(ceb3b890) SHA1(66f983e44ed94872c909a3ce906cdf278475a130) )
ROM_END

ROM_START( zackcc2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "mega_zack_d12_cc2.xc.dec.bin", 0x001000, 0x065804, CRC(95f26142) SHA1(c39b4a65df2e8c7a567ca4a6458b4650c492f9cf) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Mega Zack.bin", 0x000000, 0x200000, CRC(ceb3b890) SHA1(66f983e44ed94872c909a3ce906cdf278475a130) )
ROM_END

ROM_START( 2000ec1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "merkur_2000_ec1.xc.dec.bin", 0x001000, 0x045c04, CRC(c391c1b4) SHA1(0447518181fa9717321f790a96741bf4e26fc3c2) )
ROM_END

ROM_START( 5000c3 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "merkur_5000_12_c3_.xc.dec.bin", 0x001000, 0x04b404, CRC(e6a5b377) SHA1(4097f6a6b70d7bd26de08db7d5c08c01ec95cf3f) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Merkur 5000.bin", 0x000000, 0x200000, CRC(491469ac) SHA1(be2823528b0e501da26e65b0621d1c62a88b7d35) )
ROM_END

ROM_START( alsunac1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "merkur_alsuna_led_c1.xc.dec.bin", 0x001000, 0x048804, CRC(81f5debb) SHA1(9ccbdafe858c053d83f079de3bdf5d90e1cdd663) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Alsuna.bin", 0x000000, 0x200000, CRC(c18bf1d3) SHA1(7f448524af421759dc140d098b7b5067e246481d) )
ROM_END

ROM_START( alsuncc1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "merkur_alsuna_led_cc1.xc.dec.bin", 0x001000, 0x04e804, CRC(b8944126) SHA1(ac23331bd1673316299a80d6f6d377da22e80cbd) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Alsuna.bin", 0x000000, 0x200000, CRC(c18bf1d3) SHA1(7f448524af421759dc140d098b7b5067e246481d) )
ROM_END

ROM_START( azzurcc1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "merkur_azzuro_d12_cc1.xc.dec.bin", 0x001000, 0x064004, CRC(c62c453a) SHA1(4f4ac0006fd48fc6b20b26548eb62f6ec520be83) )
ROM_END

ROM_START( beamecc2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "merkur_beamer_cc2.xc.dec.bin", 0x001000, 0x064004, CRC(aeacc09b) SHA1(30d3fb05a89ad91e3abcf686fee5185fe1f9338b) )
ROM_END

ROM_START( cash2cc3 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "merkur_cashfire_cc3.xc.dec.bin", 0x001000, 0x064004, CRC(072707ae) SHA1(7a4359dd08ea16cbd4b8606b394b9068eeff167a) )
ROM_END

ROM_START( cashfcc4 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "merkur_cashfire_cc4.xc.dec.bin", 0x001000, 0x064404, CRC(56032b9b) SHA1(44f74e18274d8c839c7f982ce74b36b41f082807) )
ROM_END

ROM_START( charlyc1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "merkur_charly_d12_c1.xc.dec.bin", 0x001000, 0x053804, CRC(99317026) SHA1(3cfef27f0274602b854b5730447d47f57796f0a9) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Charly.bin", 0x000000, 0x200000, CRC(42332375) SHA1(50e97129cb4a8dceb9eaccc2faa9c709e5145efd) )
ROM_END

ROM_START( charlcc1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "merkur_charly_d12_cc1.xc.dec.bin", 0x001000, 0x058404, CRC(3844d5e2) SHA1(171d5afb53b3a04f3b7c3bfb3e2012fa202effd5) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Charly.bin", 0x000000, 0x200000, CRC(42332375) SHA1(50e97129cb4a8dceb9eaccc2faa9c709e5145efd) )
ROM_END

ROM_START( dorocc1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "merkur_doro_d12_cc1.xc.dec.bin", 0x001000, 0x062804, CRC(5afd56eb) SHA1(3432033e75048f34f5c3ec06dd8b2cbfe0e4a859) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Doro.bin", 0x000000, 0x200000, CRC(acf751a3) SHA1(d51ee32ec097c2819637f337b3eeb7023519a28f) )
ROM_END

ROM_START( euroccc1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "merkur_euro_cup_d12_cc1.xc.dec.bin", 0x001000, 0x068004, CRC(0eb073e2) SHA1(7bc2153016c01daab6af1c4f44b5f64e32244e73) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Euro Cup.bin", 0x000000, 0x200000, CRC(c4dbc7db) SHA1(8dc62c4956a8f0c59a980f4ffafed7149432e053) )
ROM_END

ROM_START( eurosec2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "merkur_eurostar_ec2.xc.dec.bin", 0x001000, 0x049804, CRC(f221eed7) SHA1(4041de62c52d4753d9ba93476b85cd7fc9b79d0a) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Euro Star.bin", 0x000000, 0x200000, CRC(439efe55) SHA1(77c6bedf387109d0e64cede21bc8310be2cc8e87) )
ROM_END

ROM_START( goldcuc3 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "merkur_gold_cup_c3.xc.dec.bin", 0x001000, 0x04c404, CRC(c82edecc) SHA1(b07a192d5bcfcf7f4b15ad4ec704336cabe22071) )
ROM_END

ROM_START( goldccc1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "merkur_gold_cup_led_cc1.xc.dec.bin", 0x001000, 0x051004, CRC(08bdc059) SHA1(481754e700af75ae62aab89697f950fde8703b33) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Gold Cup Led.bin", 0x000000, 0x200000, CRC(acf751a3) SHA1(d51ee32ec097c2819637f337b3eeb7023519a28f) )
ROM_END

ROM_START( goldpoc1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "merkur_goldpokal_d12_c1.xc.dec.bin", 0x001000, 0x05d404, CRC(57391233) SHA1(6e797e59aa450c912b287cc9370a50230a49ac94) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Gold Pokal.bin", 0x000000, 0x200000, CRC(acf751a3) SHA1(d51ee32ec097c2819637f337b3eeb7023519a28f) )
ROM_END

ROM_START( goldpoc2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "merkur_goldpokal_d12_c2.xc.dec.bin", 0x001000, 0x05b404, CRC(0a2aeb60) SHA1(775d049f19f479752fc75d0cf58013658cb8f192) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Gold Pokal.bin", 0x000000, 0x200000, CRC(acf751a3) SHA1(d51ee32ec097c2819637f337b3eeb7023519a28f) )
ROM_END

ROM_START( jackj183 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "merkur_jackpot_c_j1.83.xc.dec.bin", 0x001000, 0x044004, CRC(b999f1dc) SHA1(bef4d9f4b79900ca387a302ef38ee22ed0132612) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Jackpot.bin", 0x000000, 0x200000, CRC(a318289a) SHA1(1b9d61fbc63019d41926d5efbaf1713fd2034a9d) )
ROM_END

ROM_START( jackpj11 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "merkur_jackpot_sl._j1.1.xc.dec.bin", 0x001000, 0x03b804, CRC(364b4faf) SHA1(5433b075dd86cfa871fc1a4185bb1baac8c10378) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Jackpot.bin", 0x000000, 0x200000, CRC(a318289a) SHA1(1b9d61fbc63019d41926d5efbaf1713fd2034a9d) )
ROM_END

ROM_START( lasercc2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "merkur_laser_d12_cc2.xc.dec.bin", 0x001000, 0x06cc04, CRC(078ce0c7) SHA1(42f64fda0a03c613018ae6998e34da8d0b33b1ba) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Laser.bin", 0x000000, 0x200000, CRC(a8d6deb7) SHA1(310dcffef046b97e17a00ebf79247e022c60867e) )
ROM_END

ROM_START( lasercc4 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "merkur_laser_d12_cc4.xc.dec.bin", 0x001000, 0x06c404, CRC(130206f9) SHA1(d57586eade10e7d221f5c4fba9cb78258fce25f0) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Laser.bin", 0x000000, 0x200000, CRC(a8d6deb7) SHA1(310dcffef046b97e17a00ebf79247e022c60867e) )
ROM_END

ROM_START( luckycc5 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "merkur_lucky_star_d12_cc5.xc.dec.bin", 0x001000, 0x070804, CRC(8d0f6484) SHA1(a1c663f05184c26208ed795a7c1fc7115824ed0e) )
ROM_END

ROM_START( luckycc6 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "merkur_lucky_star_d12_cc6.xc.dec.bin", 0x001000, 0x070c04, CRC(3d2f2285) SHA1(3111db37ac51a1e5a2a0b4ada7b8e10778ae0bf2) )
ROM_END

ROM_START( mistrcc2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "merkur_mistral_d12_cc2.xc.dec.bin", 0x001000, 0x06bc04, CRC(99562e5e) SHA1(cc097037fcbed0128fd9559c95eb7ff3e852e42e) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Merkur Mistral.bin", 0x000000, 0x200000, CRC(1def5842) SHA1(c30058a1cafb12bf880b2666bfed1ac776e37c6d) )
ROM_END

ROM_START( mistrcc3 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "merkur_mistral_d12_cc3.xc.dec.bin", 0x001000, 0x06a804, CRC(4dbd2cc3) SHA1(50cc50c9ec89ba29a035ce6ef3a0583909b2f808) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Merkur Mistral.bin", 0x000000, 0x200000, CRC(1def5842) SHA1(c30058a1cafb12bf880b2666bfed1ac776e37c6d) )
ROM_END

ROM_START( orcac2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "merkur_orca_d12_c2.xc.dec.bin", 0x001000, 0x05e804, CRC(0705a7c2) SHA1(ea59b98afb1700b343101afed84efd34b0f3d879) )
ROM_END

ROM_START( rondocc1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "merkur_rondo_d12_cc1.xc.dec.bin", 0x001000, 0x06d804, CRC(129a803f) SHA1(3bf77bf236caeae47f8a58642eff78ef402823a8) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Rondo.bin", 0x000000, 0x200000, CRC(acf751a3) SHA1(d51ee32ec097c2819637f337b3eeb7023519a28f) )
ROM_END

ROM_START( rondocc2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "merkur_rondo_d12_cc2.xc.dec.bin", 0x001000, 0x06c804, CRC(00423751) SHA1(5244edfc53a77cc2fc5bb9a93f7ba7d4829bd62b) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Rondo.bin", 0x000000, 0x200000, CRC(acf751a3) SHA1(d51ee32ec097c2819637f337b3eeb7023519a28f) )
ROM_END

ROM_START( stixxc3 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "merkur_stixx_c3.xc.dec.bin", 0x001000, 0x04bc04, CRC(334b76b8) SHA1(dd25148ed31d6bb66362b5804546807c0f41a952) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Stixx.bin", 0x000000, 0x200000, CRC(7800c898) SHA1(17449ff3ffd92d468db9503d57a0b4d301e5c90c) )
ROM_END

ROM_START( stratoc1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "merkur_stratos_c1.xc.dec.bin", 0x001000, 0x049c04, CRC(a1973e05) SHA1(303559087d82730a9f08c6ddb128f2dbbd0ba521) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Stratos.bin", 0x000000, 0x200000, CRC(a368a1e9) SHA1(fa02118596e4c60676de3193b517d9040f3a20f2) )
ROM_END

ROM_START( sledc1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "merkur_stratos_led_c1.xc.dec.bin", 0x001000, 0x04a004, CRC(0ee56387) SHA1(08fc8f75c9d081e9dd76240faba49ff1d7412ef6) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Stratos.bin", 0x000000, 0x200000, CRC(a368a1e9) SHA1(fa02118596e4c60676de3193b517d9040f3a20f2) )
ROM_END

ROM_START( thundcc1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "merkur_thunder_d12_cc1.xc.dec.bin", 0x001000, 0x068404, CRC(956e5caa) SHA1(ea2e100a8c42239aaf8defd002967755ccfe3382) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Thunder.bin", 0x000000, 0x200000, CRC(aa1ab6df) SHA1(41157352893bf65e12624b9a03d28a9a45461d97) )
ROM_END

ROM_START( top18cc2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "merkur_top_180_d12_cc2.xc.dec.bin", 0x001000, 0x06f404, CRC(2f9fc696) SHA1(442157ce77263d6c54583d353441a06f0f739447) )
ROM_END

ROM_START( top18cc3 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "merkur_top_180_d12_cc3.xc.dec.bin", 0x001000, 0x06e004, CRC(6b78f2f6) SHA1(6e917c1e26608aa8af7f3db0d2d123d208a65ee0) )
ROM_END

ROM_START( tornacc1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "merkur_tornado_d12_cc1.xc.dec.bin", 0x001000, 0x06e004, CRC(9005076b) SHA1(44dc160b23962f047e44e16a03622c2f84348e13) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Tornado.bin", 0x000000, 0x200000, CRC(acf751a3) SHA1(d51ee32ec097c2819637f337b3eeb7023519a28f) )
ROM_END

ROM_START( towersc1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "merkur_towers_d12_c1.xc.dec.bin", 0x001000, 0x070c04, CRC(68b9aef3) SHA1(15203a9219fbdc3d09162aa1193d6d0540ae4ba8) )
ROM_END

ROM_START( worldcc1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "merkur_worldcup_d12_cc1.xc.dec.bin", 0x001000, 0x06b804, CRC(5969257e) SHA1(4d4e02b2eb087b0627bba1d247bffa0a46aee0a8) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "World Cup.bin", 0x000000, 0x200000, CRC(c19dad9d) SHA1(66140d53220f76d81abb4f90e5f9c2ac340c1114) )
ROM_END

ROM_START( xxlc2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "merkur_xxl_d12_c2.xc.dec.bin", 0x001000, 0x05e404, CRC(258ba676) SHA1(f05c851001c6282f58eb0e3e7373db94dfc7a783) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "XXL.bin", 0x000000, 0x200000, CRC(80490f1d) SHA1(42809573e5749a27239b973ddbfd9ff5f3e08290) )
ROM_END

ROM_START( xxlsupc1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "merkur_xxl_super_d12_c1.xc.dec.bin", 0x001000, 0x05f004, CRC(31a01dee) SHA1(814876f72e5ce6604c577875eeaa7835c6ff79c9) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "XXL Super.bin", 0x000000, 0x200000, CRC(f3565006) SHA1(e5920b0ad96df82a05d8b6f159f7f3dfe4404c9e) )
ROM_END

ROM_START( miamicc1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "miami_d12_cc1.xc.dec.bin", 0x001000, 0x06bc04, CRC(d6a0b8be) SHA1(5dcce83f14003c3f2be868a31bdf3c83b5ba4f23) )
ROM_END

ROM_START( miamicc2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "miami_d12_cc2.xc.dec.bin", 0x001000, 0x06ac04, CRC(34267ddb) SHA1(f8467769ce3ff7f88929889d663e2abba135279f) )
ROM_END

ROM_START( mosqucc2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "mosquito_cc2.xc.dec.bin", 0x001000, 0x06a404, CRC(83b80c1a) SHA1(72e2888d4464a7ed520b845b915b873ecadfd16a) )
ROM_END

ROM_START( newwicc3 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "new_winner_cc3.xc.dec.bin", 0x001000, 0x061004, CRC(515f5680) SHA1(6583117a79e2526126fb9da8fa5c845e7f72de10) )
ROM_END

ROM_START( newwicc4 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "new_winner_cc4.xc.dec.bin", 0x001000, 0x061404, CRC(6df69196) SHA1(135927a95a17aeefd555579e46da13cda62b0775) )
ROM_END

ROM_START( newwicc5 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "new_winner_cc5.xc.dec.bin", 0x001000, 0x061404, CRC(4b9d71fa) SHA1(f66c50eae00c9b77ce9f4550c71f94de289f0f71) )
ROM_END

ROM_START( nextgec3 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "next_generation_12_c3.xc.dec.bin", 0x001000, 0x050004, CRC(6a41ff2a) SHA1(264144c8a678242d5a0972e8977515c58fa9762f) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Next Generation.bin", 0x000000, 0x200000, CRC(1fd65439) SHA1(ea6f9957ea8cfbe8b07f26d513ec698a1840b28d) )
ROM_END

ROM_START( oceancc1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "ocean_d12_cc1.xc.dec.bin", 0x001000, 0x070804, CRC(7a1ffa07) SHA1(a8afb7ff3894b5a39955f67ca7ead1596864fd69) )
ROM_END

ROM_START( oceancc3 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "ocean_d12_cc3.xc.dec.bin", 0x001000, 0x06f004, CRC(0bea306b) SHA1(ef64029da77f4893cc5db0c2d3d2d65719c237b7) )
ROM_END

ROM_START( okta1cc1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "okta_150_d12_cc1.xc.dec.bin", 0x001000, 0x073804, CRC(6c445a37) SHA1(8e0501d59ad6f8b6baf674e69accd81a8af05cc9) )
ROM_END

ROM_START( okta1cc3 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "okta_150_d12_cc3.xc.dec.bin", 0x001000, 0x072804, CRC(f9bf5042) SHA1(0136dd01222de740c6a4926a20dd387ed8682352) )
ROM_END

ROM_START( olympec2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "olymp_12_ec2_.xc.dec.bin", 0x001000, 0x052404, CRC(54427a72) SHA1(3cb6885b01204bd5bf6e45d74774c5142f1b42f5) )
ROM_END

ROM_START( palacec1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "palace_ec1.xc.dec.bin", 0x001000, 0x04ac04, CRC(fbd1b892) SHA1(a8711e278909d16df7dc4178ff4d83fc4fc1b825) )
ROM_END

ROM_START( peppecc2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "pepper_d12_cc2.xc.dec.bin", 0x001000, 0x068004, CRC(7f072daa) SHA1(fb685d25183c401b9e327317e5fea48ca7da0dbe) )
ROM_END

ROM_START( playerc1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "players_inn_c1.xc.dec.bin", 0x001000, 0x06f004, CRC(3573d7c9) SHA1(639202780a43a1d8b5dca24f2927a3780fce43e8) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Players Inn.bin", 0x000000, 0x200000, CRC(c45731e4) SHA1(f65260b692282d4bd500c794069ff5cf8cfa3ed5) )
ROM_END

ROM_START( playerc2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "players_inn_c2_.xc.dec.bin", 0x001000, 0x06f804, CRC(f848a876) SHA1(6ff69f6254e82ab89e401c06d57889bb1221bf59) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Players Inn.bin", 0x000000, 0x200000, CRC(c45731e4) SHA1(f65260b692282d4bd500c794069ff5cf8cfa3ed5) )
ROM_END

ROM_START( pokerpc1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "poker_pot_c1.xc.dec.bin", 0x001000, 0x042c04, CRC(32ac352b) SHA1(62c487f930a95ccd63e7e58c58b399d31c0eb162) )
ROM_END

ROM_START( pokerpc2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "poker_pot_c2.xc.dec.bin", 0x001000, 0x045004, CRC(5ed391d1) SHA1(fa433c3e2f38cabaef51d3e4d6fc55967de18c90) )
ROM_END

ROM_START( pokercc2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "poker_star_d12_cc2.xc.dec.bin", 0x001000, 0x058004, CRC(7598fe01) SHA1(03a43b0925de4c86f93e2536147a25ca1c86c263) )
ROM_END

ROM_START( powerhc6 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "power_herz_as_c6.xc.dec.bin", 0x001000, 0x046c04, CRC(0b1a683e) SHA1(bfcbe5eafa2d82ecf89820b90953ae56525eba0d) )
ROM_END

ROM_START( primaec1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "prima_vera_g_ec1.xc.dec.bin", 0x001000, 0x047404, CRC(1e15ca4f) SHA1(253512c341307af6f67047e08991073d53cd8fc9) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Prima Vera G.bin", 0x000000, 0x200000, CRC(c4f946e8) SHA1(fc19682961734b014ad44e6fd09c486d3780736b) )
ROM_END

ROM_START( quicke36 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "quick-bingo_d_e3.6.xc.dec.bin", 0x001000, 0x037c04, CRC(f62cb578) SHA1(94cd0a17a591a9e72f115960747fe9d77d06ff84) )

	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Bingo.bin", 0x000000, 0x200000, CRC(d4da0043) SHA1(f3940e1dd626c8e7b1cb89043929c64e816692ed) )
ROM_END

ROM_START( rainbcc1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "rainbow_d12_cc1.xc.dec.bin", 0x001000, 0x068804, CRC(89377438) SHA1(dd0a394efb7fe46e0f2eda1ccdd227997fec8e71) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Rainbow.bin", 0x000000, 0x200000, CRC(acf751a3) SHA1(d51ee32ec097c2819637f337b3eeb7023519a28f) )
ROM_END

ROM_START( rodeoec1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "rodeo_g_ec1.xc.dec.bin", 0x001000, 0x04ac04, CRC(0df6977e) SHA1(d01328762facd2988d707e1afe0999909799b3b0) )
ROM_END

ROM_START( samec2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "sam_12_ec2.xc.dec.bin", 0x001000, 0x04b404, CRC(4f6f6eb8) SHA1(befe4e812035a089921db75696f302f077129cbd) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Mega Sam.bin", 0x000000, 0x200000, CRC(bafb4a59) SHA1(ede3b70381b15c5e7f6d5177ce1e4a1ddc863cd4) )
ROM_END

ROM_START( saphiec2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "saphir_euro_ec2.xc.dec.bin", 0x001000, 0x06ec04, CRC(ef8d8df4) SHA1(c70bd68cdd6e0c0e92cb5414cb99fabcd11824d2) )
ROM_END

ROM_START( scirocc1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "scirocco_d12_cc1.xc.dec.bin", 0x001000, 0x06b804, CRC(2c320b86) SHA1(991f78f8ae4544a15dd0d7e5c295e4774c4e515f) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Scirocco.bin", 0x000000, 0x200000, CRC(a9923e3f) SHA1(b7f123efc0a32d67c94da366e7f417c55367b5d9) )
ROM_END

ROM_START( scirocc2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "scirocco_d12_cc2.xc.dec.bin", 0x001000, 0x06c404, CRC(7ab51ecb) SHA1(35c104fbb90f659ad602930bbeafaa9c9b5888eb) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Scirocco.bin", 0x000000, 0x200000, CRC(a9923e3f) SHA1(b7f123efc0a32d67c94da366e7f417c55367b5d9) )
ROM_END

ROM_START( sektodc3 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "sekt_oder_selters_c3.xc.dec.bin", 0x001000, 0x03a804, CRC(b6aca3de) SHA1(9da6bd2ceaf7d43b60c027b131b3d385d4d9fed6) )
ROM_END

ROM_START( sharkc2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "shark_d12_c2.xc.dec.bin", 0x001000, 0x064004, CRC(c2649af5) SHA1(bf852e6a3253c1a6ba42f43f74bcf3dd6f1729f2) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Shark.bin", 0x000000, 0x200000, CRC(0e87d7e5) SHA1(cb5831849abb70820477ba68bbb1648e71dbca64) )
ROM_END

ROM_START( siriucc2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "sirius_cc2.xc.dec.bin", 0x001000, 0x065404, CRC(a62c1e38) SHA1(db64a16369435753169419627b84c4e03ad5f108) )
ROM_END

ROM_START( sjackcc2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "sirius_jackpot_cc2.xc.dec.bin", 0x001000, 0x06cc04, CRC(80d3d8d1) SHA1(d6f703db5dee7ee4b1d8943dfefcf04f0961e40b) )
ROM_END

ROM_START( sonnecc2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "sonne_cc2.xc.dec.bin", 0x001000, 0x069804, CRC(197b6e46) SHA1(12ea316c18fcaf676adc21d3066dc06e328defaf) )
ROM_END

ROM_START( sonneec1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "sonnenfreaks_ec1.xc.dec.bin", 0x001000, 0x044c04, CRC(71d1786b) SHA1(f1bcbac99dd7eed3108e102b226629a98a40fe87) )
ROM_END

ROM_START( sgec1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "sonnenfuerst_g_ec1.xc.dec.bin", 0x001000, 0x049404, CRC(bfc22e62) SHA1(e773c6aa88928d95e425a2ba64bafb7e812c795b) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Sonnenfürst G.bin", 0x000000, 0x200000, CRC(a48e7591) SHA1(850fb964b046ecd688c9c6330609b1f135cb2e4d) )
ROM_END

ROM_START( sonneec2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "sonnenfuerst_g_ec2.xc.dec.bin", 0x001000, 0x049804, CRC(696be740) SHA1(6c6773fd509f0e2c9fc5451f7f0240c3318c11ec) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Sonnenfürst G.bin", 0x000000, 0x200000, CRC(a48e7591) SHA1(850fb964b046ecd688c9c6330609b1f135cb2e4d) )
ROM_END

ROM_START( spaceec2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "space_star_ec2.xc.dec.bin", 0x001000, 0x044804, CRC(2e15f049) SHA1(71044d1b8ed45a633a1b91807c7845f34745b1f8) )
ROM_END

ROM_START( strikec2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "strike_12_ec2.xc.dec.bin", 0x001000, 0x06f404, CRC(7ac3e642) SHA1(33f5942cdf42b2025496fddc206482e1949783cd) )
ROM_END

ROM_START( superec1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "super_action_ec1.xc.dec.bin", 0x001000, 0x045804, CRC(f88f1c4c) SHA1(b90e2c1d1dc6cf8e34d312723d44782569a3537a) )
ROM_END

ROM_START( superah1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "super_action_h1.xc.dec.bin", 0x001000, 0x045c04, CRC(6f237ca4) SHA1(d33d5f652656b02ca5c52aa368d3c8fb50dc29b7) )
ROM_END

ROM_START( superje1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "super_jolli_e1.xc.dec.bin", 0x001000, 0x034804, CRC(b9f7fd2c) SHA1(004909faa14bb223e076cc87e8ae67a924697315) )
ROM_END

ROM_START( supercc3 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "super_taifun_d12_cc3.xc.dec.bin", 0x001000, 0x068c04, CRC(c6863c8c) SHA1(dfa966ecd8d6d4510258cf689c234e72c3b9e844) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Taifun.bin", 0x000000, 0x200000, CRC(16779c3a) SHA1(3ca50c0d82f8f0bbc31a452336527f073f03dee4) )
ROM_END

ROM_START( taifucc1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "taifun_12_cc1.xc.dec.bin", 0x001000, 0x052804, CRC(d6c0b12c) SHA1(ce35daa0739b91f71114212c2e554515d487154f) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Taifun.bin", 0x000000, 0x200000, CRC(16779c3a) SHA1(3ca50c0d82f8f0bbc31a452336527f073f03dee4) )
ROM_END

ROM_START( taifunc2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "taifun_c2.xc.dec.bin", 0x001000, 0x04d804, CRC(ba1060da) SHA1(38d5556118cecbe1b1e049d3900dfb51949892ca) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Taifun.bin", 0x000000, 0x200000, CRC(16779c3a) SHA1(3ca50c0d82f8f0bbc31a452336527f073f03dee4) )
ROM_END

ROM_START( taifunc1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "taifun_quick_d12_c1.xc.dec.bin", 0x001000, 0x04dc04, CRC(a724e33b) SHA1(e9b13cef2f6bfe2fdddb29dd2eda042197092891) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Taifun.bin", 0x000000, 0x200000, CRC(16779c3a) SHA1(3ca50c0d82f8f0bbc31a452336527f073f03dee4) )
ROM_END

ROM_START( tquickc2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "taifun_quick_d12_c2.xc.dec.bin", 0x001000, 0x04cc04, CRC(def8169c) SHA1(3feafb551a5e9ffddfcfde62825340a358e79404) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Taifun.bin", 0x000000, 0x200000, CRC(16779c3a) SHA1(3ca50c0d82f8f0bbc31a452336527f073f03dee4) )
ROM_END

ROM_START( tquiccc1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "taifun_quick_d12_cc1.xc.dec.bin", 0x001000, 0x052804, CRC(102e79b9) SHA1(8b71009b867c390fa83cbecbf64b5cd91775d361) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Taifun.bin", 0x000000, 0x200000, CRC(16779c3a) SHA1(3ca50c0d82f8f0bbc31a452336527f073f03dee4) )
ROM_END

ROM_START( texascc3 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "texas_d12_cc3.xc.dec.bin", 0x001000, 0x074804, CRC(ad43d28c) SHA1(61d78bb2c09ed3aba624a0252172590f893ad4ce) )
ROM_END

ROM_START( texascc4 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "texas_d12_cc4.xc.dec.bin", 0x001000, 0x074804, CRC(c8074fa1) SHA1(d06f26f96b78f2b94ebc99782aff7586932fbdcc) )
ROM_END

ROM_START( thundec1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "thunder d12 c1.xc.dec.bin", 0x001000, 0x064404, CRC(7d1ce95d) SHA1(ee85a567285cb06ee48720966dc16e6ace667f51) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Thunder.bin", 0x000000, 0x200000, CRC(aa1ab6df) SHA1(41157352893bf65e12624b9a03d28a9a45461d97) )
ROM_END

ROM_START( tooorcc3 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "tooor_cc3.xc.dec.bin", 0x001000, 0x06d004, CRC(de149f79) SHA1(3b50a86104bbe3b0b192db5c0e4fd5072fd74369) )
ROM_END

ROM_START( triplec1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "triple_poker_ec1.xc.dec.bin", 0x001000, 0x053c04, CRC(296c7c16) SHA1(f3e6870f9f2cb7738dcbcfa3e85f25927cf026a2) )
ROM_END

ROM_START( tripleh1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "triple_poker_h1.xc.dec.bin", 0x001000, 0x053c04, CRC(ef681658) SHA1(d84d9b422b2bc7378ce94e8aa3316d95b070de18) )
ROM_END

ROM_START( triplcc3 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "triple_power_cc3.xc.dec.bin", 0x001000, 0x06f804, CRC(772c5e58) SHA1(b4ddd36d6b99304c8029ec6b03ac0f83d109850d) )
ROM_END

ROM_START( trojaec2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "troja ec2.xc.dec.bin", 0x001000, 0x04c404, CRC(19e4cabb) SHA1(78cf2ea03e881d0ae90c3beb5272181228c70a7e) )
ROM_END

ROM_START( tuninec1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "tuning_mallorca_ec1.xc.dec.bin", 0x001000, 0x047804, CRC(f7d0d196) SHA1(b8f4147a86c3494082ca09e73a22189e2f7a2a03) )
ROM_END

ROM_START( trgec1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "tuning_rio_g_ec1.xc.dec.bin", 0x001000, 0x04ac04, CRC(b1ceca18) SHA1(42ce9493c82926181a2ad979547321f180538cb1) )
ROM_END

ROM_START( tdiscec1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "turbo_disc_ec1.xc.dec.bin", 0x001000, 0x045004, CRC(fc106349) SHA1(2cb4981634d1e62f0efd07ef2ab96007f855c0c3) )
ROM_END

ROM_START( twistcc1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "twist_d12_cc1.xc.dec.bin", 0x001000, 0x06b004, CRC(a022ccc3) SHA1(55ebc12611f51047d546d9a3a6cb73db835d5a1e) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Twist.bin", 0x000000, 0x200000, CRC(b68392dc) SHA1(d9ff445c9380636c5bdef1862ee8ffb023b6085c) )
ROM_END

ROM_START( twistcc2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "twist_d12_cc2.xc.dec.bin", 0x001000, 0x069c04, CRC(20ac597f) SHA1(43fd26dc0f7784e1fae05f11e30264504dffa1b7) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "Twist.bin", 0x000000, 0x200000, CRC(b68392dc) SHA1(d9ff445c9380636c5bdef1862ee8ffb023b6085c) )
ROM_END

ROM_START( wildwcc2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "wild_water_cc2.xc.dec.bin", 0x001000, 0x05d404, CRC(2412db47) SHA1(977612408584e8f49ef1768226aa7c367b656cec) )
ROM_END

ROM_START( wildwcc3 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "wild_water_cc3.xc.dec.bin", 0x001000, 0x05d404, CRC(be2ca341) SHA1(380bf80fb1d85a6660731e7aac4c912f48d9d856) )
ROM_END

ROM_START( winnecc1 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "winner_super_quick_d12_cc1.xc.dec.bin", 0x001000, 0x067c04, CRC(fd3bb34c) SHA1(92081b2922dfcb8f4eda8d6337dc6a4a8775c669) )
ROM_END

ROM_START( winnecc2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "winner_super_quick_d12_cc2.xc.dec.bin", 0x001000, 0x068404, CRC(42552933) SHA1(a2dd20a3c40d4aaffca617632865157d306cea5b) )
ROM_END

ROM_START( worldcc2 )
	ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x000400, 0x000bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x000fc0, 0x000040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "world_cup_c2_.xc.dec.bin", 0x001000, 0x04c804, CRC(64657d54) SHA1(c83a2f1c2c1fb88084807b7528c4970bf2d62671) )
	ROM_REGION( 0x200000, "soundkarte", 0 )
	ROM_LOAD( "World Cup.bin", 0x000000, 0x200000, CRC(c19dad9d) SHA1(66140d53220f76d81abb4f90e5f9c2ac340c1114) )
ROM_END

} // anonymous namespace

GAMEL( 1998, showdec1,  0, db512, db512, datenbank_state, empty_init, ROT0, "Mega",   "Showdown",           MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 1999, bravoe3,   0, db512, db512, datenbank_state, empty_init, ROT0, "Mega", "Bravo E3", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 1999, bravoh1,   0, db512, db512, datenbank_state, empty_init, ROT0, "Mega", "Bravo H1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 1999, brisant,   0, db512, db512, datenbank_state, empty_init, ROT0, "Mega",   "Brisant",           MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 1999, olympec2,  0, db512, db512, datenbank_state, empty_init, ROT0, "Mega", "Olymp 12 EC2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2000, bungeec2,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Mega", "Bungee EC2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2000, jackj183,  0, jackpot, db512, datenbank_state, empty_init, ROT0, "Merkur", "Merkur Jackpot C J1.83", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_jackj183 )
GAMEL( 2000, jackpj11,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Merkur", "Merkur Jackpot SL. J1.1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2000, jokerec2,  0, db512, db512, datenbank_state, empty_init, ROT0, "Merkur", "Joker G EC2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2000, saphiec2,  0, db512, db512, datenbank_state, empty_init, ROT0, "Mega", "Saphir Euro EC2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2000, turboec1,  0, db512, db512, datenbank_state, empty_init, ROT0, "Mega", "Mega Turbo Sunny 12 EC1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2000, turboec2,  0, db512, db512, datenbank_state, empty_init, ROT0, "Mega", "Mega-Turbo-Sunny 12 EC2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2000, xe1,       0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Mega", "Mega-X E1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2001, 2000ec1,   0, db512, db512, datenbank_state, empty_init, ROT0, "Merkur", "Merkur 2000 EC1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2001, alsunac1,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Merkur", "Merkur Alsuna LED C1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2001, alsuncc1,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Merkur", "Merkur Alsuna LED CC1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2001, alsunec1,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Merkur", "Alsuna EC1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2001, annotec1,  0, db512, db512, datenbank_state, empty_init, ROT0, "Merkur", "Anno Tobak G EC1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2001, casteec1,  0, db512, db512, datenbank_state, empty_init, ROT0, "Merkur", "Castell EC1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2001, eurosec2,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Merkur", "Merkur Eurostar EC2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2001, focusec1,  0, db512, db512, datenbank_state, empty_init, ROT0, "Merkur", "Focus EC1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2001, garanec1,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Merkur", "Garant G EC1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2001, goldccc1,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Merkur", "Merkur Gold Cup LED CC1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2001, goldcuc3,  0, db512, db512, datenbank_state, empty_init, ROT0, "Merkur", "Merkur Gold Cup C3", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2001, goldcuc4,  0, db512, db512, datenbank_state, empty_init, ROT0, "Merkur", "Merkur Gold Cup C4", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2001, happyec1,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Merkur", "Happy EC1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2001, happyh1,   0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Merkur", "Happy H1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2001, highlec2,  0, db512, db512, datenbank_state, empty_init, ROT0, "Merkur", "Highlight Winner EC2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2001, jokergc1,  0, db512, db512, datenbank_state, empty_init, ROT0, "Merkur", "Joker G C1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2001, jokerhe1,  0, db512, db512, datenbank_state, empty_init, ROT0, "Merkur", "Joker Herz As E1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2001, palacec1,  0, db512, db512, datenbank_state, empty_init, ROT0, "Merkur", "Palace EC1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2001, playerc1,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Mega", "Players Inn C1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2001, playerc2,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Mega", "Players Inn C2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2001, primaec1,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Merkur", "Prima Vera G EC1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2001, rodeoec1,  0, db512, db512, datenbank_state, empty_init, ROT0, "Merkur", "Rodeo G EC1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2001, samec2,    0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Mega", "Sam 12 EC2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2001, sektodc3,  0, db512, db512, datenbank_state, empty_init, ROT0, "Merkur", "Sekt oder Selters C3", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2001, sgec1,     0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Merkur", "Sonnenfuerst G EC1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2001, sonneec1,  0, db512, db512, datenbank_state, empty_init, ROT0, "Merkur", "Sonnenfreaks EC1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2001, sonneec2,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Merkur", "Sonnenfuerst G EC2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2001, spaceec2,  0, db512, db512, datenbank_state, empty_init, ROT0, "Merkur", "Space Star EC2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2001, superah1,  0, db512, db512, datenbank_state, empty_init, ROT0, "Merkur", "Super Action H1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2001, superec1,  0, db512, db512, datenbank_state, empty_init, ROT0, "Merkur", "Super Action EC1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2001, superje1,  0, db512, db512, datenbank_state, empty_init, ROT0, "Merkur", "Super Jolli E1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2001, taifucc1,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Merkur", "Taifun 12 CC1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2001, taifunc1,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Merkur", "Taifun Quick D12 C1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2001, taifunc2,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Merkur", "Taifun C2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2001, tdiscec1,  0, db512, db512, datenbank_state, empty_init, ROT0, "Merkur", "Turbo Disc EC1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2001, tquiccc1,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Merkur", "Taifun Quick D12 CC1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2001, tquickc2,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Merkur", "Taifun Quick D12 C2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2001, trgec1,    0, db512, db512, datenbank_state, empty_init, ROT0, "Merkur", "Tuning Rio G EC1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2001, triplec1,  0, db512, db512, datenbank_state, empty_init, ROT0, "Merkur", "Triple Poker EC1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2001, tripleh1,  0, db512, db512, datenbank_state, empty_init, ROT0, "Merkur", "Triple Poker H1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2001, trojaec2,  0, db512, db512, datenbank_state, empty_init, ROT0, "Merkur", "Troja EC2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2001, tuninec1,  0, db512, db512, datenbank_state, empty_init, ROT0, "Merkur", "Tuning Mallorca EC1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2001, worldcc2,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Merkur", "World Cup C2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2001, xec1,      0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Mega", "Mega-X 12 EC1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2002, 5000c3,    0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Merkur", "Merkur 5000 12 C3", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2002, charlcc1,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Merkur", "Merkur Charly D12 CC1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2002, charlyc1,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Merkur", "Merkur Charly D12 C1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2002, dynastc1,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Mega", "Dynasty 12 C1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2002, goldenc1,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Merkur", "Golden Fight D12 C1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2002, goldpoc1,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Merkur", "Merkur Goldpokal D12 C1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2002, goldpoc2,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Merkur", "Merkur Goldpokal D12 C2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2002, jokerhc1,  0, db512, db512, datenbank_state, empty_init, ROT0, "Merkur", "Joker Herz As C1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2002, lifec2,    0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Mega", "Life 12 C2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2002, mega199l,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Mega", "Mega199 LED", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2002, mega19c1,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Mega", "Mega199 12 C1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2002, pokerpc1,  0, db512, db512, datenbank_state, empty_init, ROT0, "Merkur", "Poker Pot C1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2002, pokerpc2,  0, db512, db512, datenbank_state, empty_init, ROT0, "Merkur", "Poker Pot C2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2002, powerhc6,  0, db512, db512, datenbank_state, empty_init, ROT0, "Merkur", "Power Herz As C6", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2002, quicke36,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Merkur", "Quick-Bingo D E3.6", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2002, sledc1,    0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Merkur", "Merkur Stratos LED C1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2002, stratoc1,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Merkur", "Merkur Stratos C1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2002, strikec2,  0, db512, db512, datenbank_state, empty_init, ROT0, "Mega", "Strike 12 EC2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2002, xec2,      0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Mega", "Mega X EC2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2002, xxlc2,     0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Merkur", "Merkur XXL D12 C2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2002, zackc1,    0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Mega", "Mega Zack D12 C1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2003, aircc1,    0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Mega", "Mega Air D12 CC1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2003, azzurcc1,  0, db512, db512, datenbank_state, empty_init, ROT0, "Merkur", "Merkur Azzuro D12 CC1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2003, bluebac2,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Mega", "Blue Ball 12 C2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2003, bobbycc1,  0, db512, db512, datenbank_state, empty_init, ROT0, "Merkur", "Bobby D12 CC1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2003, chilicc1,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Mega", "Chili D12 CC1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2003, chilicc2,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Mega", "Chili D12 CC2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2003, denvecc2,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Mega", "Mega Denver D12 CC2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2003, denverc1,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Mega", "Mega Denver D12 C1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2003, dorocc1,   0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Merkur", "Merkur Doro D12 CC1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2003, goldscc1,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Mega", "Gold Star D12 CC1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2003, ladyblc1,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Merkur", "Lady Blue Quick D12 C1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2003, lifec1,    0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Mega", "Mega-Life C1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2003, mistrcc2,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Merkur", "Merkur Mistral D12 CC2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2003, mistrcc3,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Merkur", "Merkur Mistral D12 CC3", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2003, nextgec3,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Mega", "Next Generation 12 C3", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2003, orcac2,    0, db512, db512, datenbank_state, empty_init, ROT0, "Merkur", "Merkur Orca D12 C2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2003, pancc1,    0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Mega", "Mega-Pan D12 CC1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2003, pancc2,    0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Mega", "Mega Pan D12 CC2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2003, pokercc2,  0, db512, db512, datenbank_state, empty_init, ROT0, "Merkur", "Poker Star D12 CC2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2003, rainbcc1,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Merkur", "Rainbow D12 CC1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2003, rondocc1,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Merkur", "Merkur Rondo D12 CC1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2003, rondocc2,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Merkur", "Merkur Rondo D12 CC2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2003, sharkc2,   0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Mega", "Shark D12 C2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2003, stixxc3,   0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Merkur", "Merkur Stixx C3", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2003, thundcc1,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Merkur", "Merkur Thunder D12 CC1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2003, thundec1,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Merkur", "Thunder D12 C1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2003, tornacc1,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Merkur", "Merkur Tornado D12 CC1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2003, towersc1,  0, db512, db512, datenbank_state, empty_init, ROT0, "Merkur", "Merkur Towers D12 C1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2003, xxlsupc1,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Merkur", "Merkur XXL Super D12 C1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2003, zackcc1,   0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Mega", "Mega Zack D12 CC1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2003, zackcc2,   0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Mega", "Mega Zack D12 CC2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2004, asiasun,   0, funland, db512, datenbank_state, empty_init, ROT0, "Stella",   "Asian Sun",           MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2004, brillcc2,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Merkur", "Brillant D12 CC2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2004, diegocc2,  0, db512, db512, datenbank_state, empty_init, ROT0, "Merkur", "Diego D12 CC2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2004, diegocc3,  0, db512, db512, datenbank_state, empty_init, ROT0, "Merkur", "Diego D12 CC3", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2004, egyptfun,  0, db512, db512, datenbank_state, empty_init, ROT0, "Mega", "Egypt Fun", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2004, euroccc1,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Merkur", "Merkur Euro Cup D12 CC1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2004, euroccc2,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Merkur", "Eurocup CC2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2004, ghostcc1,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Mega", "Mega Ghost D12 CC1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2004, glueccc1,  0, db512, db512, datenbank_state, empty_init, ROT0, "Merkur", "Glueckauf D12 CC1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2004, kaisecc1,  0, db512, db512, datenbank_state, empty_init, ROT0, "Kaiser Spiele", "Kaiser Cool D12 CC1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2004, kmagicc1,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Kaiser Spiele", "Kaiser Magier D12 CC1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2004, mexiccc1,  0, db512, db512, datenbank_state, empty_init, ROT0, "Mega", "Mega-Mexico D12 CC1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2004, miamicc1,  0, db512, db512, datenbank_state, empty_init, ROT0, "Mega", "Miami D12 CC1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2004, oceancc1,  0, db512, db512, datenbank_state, empty_init, ROT0, "Mega", "Ocean D12 CC1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2004, oceancc3,  0, db512, db512, datenbank_state, empty_init, ROT0, "Mega", "Ocean D12 CC3", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2004, roadcc1,   0, db512, db512, datenbank_state, empty_init, ROT0, "Mega", "Mega-Road D12 CC1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2004, supercc3,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Merkur", "Super Taifun D12 CC3", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2005, adp100c2,  0, db512, db512, datenbank_state, empty_init, ROT0, "Merkur", "ADP 1002 - New Star Jackpot C2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2005, beamecc2,  0, db512, db512, datenbank_state, empty_init, ROT0, "Merkur", "Merkur Beamer CC2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2005, bluepcc4,  0, db512, db512, datenbank_state, empty_init, ROT0, "Mega", "Blue Power D12 CC4", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2005, breakcc2,  0, db512, db512, datenbank_state, empty_init, ROT0, "Merkur", "Break Out CC2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2005, breakcc3,  0, db512, db512, datenbank_state, empty_init, ROT0, "Merkur", "Break Out CC3", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2005, cairocc3,  0, db512, db512, datenbank_state, empty_init, ROT0, "Mega", "Cairo 150 D12 CC3", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2005, cairocc4,  0, db512, db512, datenbank_state, empty_init, ROT0, "Mega", "Cairo 150 D12 CC4", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2005, cash2cc3,  0, db512, db512, datenbank_state, empty_init, ROT0, "Merkur", "Merkur Cashfire CC3", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2005, cashfcc3,  0, db512, db512, datenbank_state, empty_init, ROT0, "Merkur", "Cashfun D12 CC3", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2005, cashfcc4,  0, db512, db512, datenbank_state, empty_init, ROT0, "Merkur", "Merkur Cashfire CC4", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2005, cinemcc1,  0, db512, db512, datenbank_state, empty_init, ROT0, "Mega", "Cinema D12 CC1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2005, crococc2,  0, db512, db512, datenbank_state, empty_init, ROT0, "Mega", "Croco D12 CC2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2005, dublicc1,  0, db512, db512, datenbank_state, empty_init, ROT0, "Mega", "Dublin D12 CC1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2005, dublicc3,  0, db512, db512, datenbank_state, empty_init, ROT0, "Mega", "Dublin D12 CC3", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2005, impulcc2,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Kaiser Spiele", "Impuls 100 D12 CC2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2005, kaisecc2,  0, db512, db512, datenbank_state, empty_init, ROT0, "Kaiser Spiele", "Kaiser Bon Bon D12 CC2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2005, kaisecc3,  0, db512, db512, datenbank_state, empty_init, ROT0, "Kaiser Spiele", "Kaiser Bon Bon D12 CC3", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2005, lasercc2,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Merkur", "Merkur Laser D12 CC2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2005, lasercc4,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Merkur", "Merkur Laser D12 CC4", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2005, luckycc5,  0, db512, db512, datenbank_state, empty_init, ROT0, "Merkur", "Merkur Lucky Star D12 CC5", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2005, luckycc6,  0, db512, db512, datenbank_state, empty_init, ROT0, "Merkur", "Merkur Lucky Star D12 CC6", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2005, mosqucc2,  0, db512, db512, datenbank_state, empty_init, ROT0, "Merkur", "Mosquito CC2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2005, okta1cc1,  0, db512, db512, datenbank_state, empty_init, ROT0, "Mega", "Okta 150 D12 CC1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2005, okta1cc3,  0, db512, db512, datenbank_state, empty_init, ROT0, "Mega", "Okta 150 D12 CC3", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2005, peppecc2,  0, db512, db512, datenbank_state, empty_init, ROT0, "Mega", "Pepper D12 CC2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2005, roadcc3,   0, db512, db512, datenbank_state, empty_init, ROT0, "Mega", "Mega-Road D12 CC3", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2005, scirocc1,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Merkur", "Scirocco D12 CC1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2005, scirocc2,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Merkur", "Scirocco D12 CC2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2005, texascc3,  0, db512, db512, datenbank_state, empty_init, ROT0, "Mega", "Texas D12 CC3", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2005, texascc4,  0, db512, db512, datenbank_state, empty_init, ROT0, "Mega", "Texas D12 CC4", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2005, top18cc2,  0, db512, db512, datenbank_state, empty_init, ROT0, "Merkur", "Merkur Top 180 D12 CC2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2005, top18cc3,  0, db512, db512, datenbank_state, empty_init, ROT0, "Merkur", "Merkur Top 180 D12 CC3", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2005, twistcc1,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Merkur", "Twist D12 CC1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2005, twistcc2,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Merkur", "Twist D12 CC2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2005, winnecc1,  0, db512, db512, datenbank_state, empty_init, ROT0, "Mega", "Winner Super Quick D12 CC1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2005, winnecc2,  0, db512, db512, datenbank_state, empty_init, ROT0, "Mega", "Winner Super Quick D12 CC2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2005, worldcc1,  0, db512_sound, db512, datenbank_state, empty_init, ROT0, "Merkur", "Merkur Worldcup D12 CC1", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2006, crisscc2,  0, db512, db512, datenbank_state, empty_init, ROT0, "Mega", "Criss Cross CC2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2006, miamicc2,  0, db512, db512, datenbank_state, empty_init, ROT0, "Mega", "Miami D12 CC2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2006, newwicc3,  0, db512, db512, datenbank_state, empty_init, ROT0, "Mega", "New Winner CC3", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2006, newwicc4,  0, db512, db512, datenbank_state, empty_init, ROT0, "Mega", "New Winner CC4", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2006, newwicc5,  0, db512, db512, datenbank_state, empty_init, ROT0, "Mega", "New Winner CC5", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2006, siriucc2,  0, db512, db512, datenbank_state, empty_init, ROT0, "Mega", "Sirius CC2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2006, siriusje,  0, db512, db512, datenbank_state, empty_init, ROT0, "Mega",   "Sirius Jackpot Nug",           MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2006, sonnecc2,  0, db512, db512, datenbank_state, empty_init, ROT0, "Kaiser Spiele", "Sonne CC2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2006, tooorcc3,  0, db512, db512, datenbank_state, empty_init, ROT0, "Mega", "Tooor CC3", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2006, triplcc3,  0, db512, db512, datenbank_state, empty_init, ROT0, "Mega", "Triple Power CC3", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2006, wildwcc2,  0, db512, db512, datenbank_state, empty_init, ROT0, "Mega", "Wild Water CC2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2006, wildwcc3,  0, db512, db512, datenbank_state, empty_init, ROT0, "Mega", "Wild Water CC3", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2007, adp10cc2,  0, db512, db512, datenbank_state, empty_init, ROT0, "Merkur", "ADP 1002 - New Star CC2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2007, cruiscc5,  0, db512, db512, datenbank_state, empty_init, ROT0, "Kaiser Spiele", "Cruiser CC5", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2007, hotpecc2,  0, db512, db512, datenbank_state, empty_init, ROT0, "Mega", "Hot Pepper CC2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL( 2007, sjackcc2,  0, db512, db512, datenbank_state, empty_init, ROT0, "Mega", "Sirius Jackpot CC2", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
