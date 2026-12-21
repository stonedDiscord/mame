// license:BSD-3-Clause
// copyright-holders:stonedDiscord

/*
Tech used by Bergmann Automaten GmbH from 2000 on
GSE stands for Gerätesteuereinheit (device control unit)

Main board
CPU Z8S18020VSC
RAM CY62256LL

Rom Module:
  ______________
 | [CONNECTOR]  |
 |              |
 |   M27C512    | // Sound ROM IC5
 |              |
 |    M6376     | // Sound CPU
 |              |
 |   M27C4001   | // Program ROM IC4
 |   M48T35     | // Timekeeper RAM
 | [CONNECTOR]  |
 |______________|

Reel controller:
USP-52, 40-pin device labelled "V 1.43/26.10.00 USP 52". The part number
is obscured by the label and the controller program is undumped.

IFC:
Service display with 5 digits and 4 buttons, it takes in the serial data from the main board,
displays the information and carries it on.

TODO:
- Identify remaining cabinet inputs and the remaining serial bus peripherals.
- Complete the coin unit and reel controller protocols and timing.
- Verify the sound clock and remaining sound control lines.
- Reel motors, payout hardware and cabinet lamp assignments.
*/

#include "emu.h"

#include "bus/rs232/rs232.h"
#include "cpu/z180/z180.h"
#include "machine/timekpr.h"
#include "sound/okim6376.h"

#include "speaker.h"

#include <bit>

#include "cr7a.lh"

//#define VERBOSE 1
#include "logmacro.h"

namespace {

class gse3_state : public driver_device
{
public:
	gse3_state(const machine_config &mconfig, device_type type, const char *tag)
		: driver_device(mconfig, type, tag)
		, m_maincpu(*this, "maincpu")
		, m_timekeeper(*this, "m48t35")
		, m_oki(*this, "oki")
		, m_digits(*this, "digit%u", 0U)
		, m_cabinet_digits(*this, "cabinet_digit%u", 0U)
		, m_ifc_digits(*this, "ifc_digit%u", 0U)
		, m_lamps(*this, "lamp%u%u", 0U, 0U)
		, m_reel_stop(*this, "reel%u", 0U)
		, m_reel_running(*this, "reel_running%u", 0U)
		, m_led(*this, "led_error")
	{
	}

	void gse3(machine_config &config);

	DECLARE_INPUT_CHANGED_MEMBER(coin_unit_changed);

protected:
	virtual void machine_start() override ATTR_COLD;
	virtual void machine_reset() override ATTR_COLD;

private:
	required_device<z8s180_device> m_maincpu;
	required_device<m48t35_device> m_timekeeper;
	required_device<okim6376_device> m_oki;
	output_finder<6> m_digits;
	output_finder<16> m_cabinet_digits;
	output_finder<5> m_ifc_digits;
	output_finder<21, 8> m_lamps;
	output_finder<3> m_reel_stop;
	output_finder<3> m_reel_running;
	output_finder<> m_led;

	u8 m_control = 0xff;
	u8 m_bus_address = 0;
	u8 m_address_shift = 0;
	u8 m_output_shift[16] = {};
	u32 m_input_shift = 0xffffff;

	u8 m_smp_count = 0;
	u8 m_smp_command = 0;
	u8 m_smp_data = 0;
	u8 m_reel_position[3] = {};
	u8 m_running = 0;
	u16 m_smp_reply = 0;

	u8 m_pending_coins = 0;
	u8 m_coin_command = 0;
	u8 m_coin_count = 0;
	u8 m_coin_index = 0;
	bool m_coin_enabled = false;
	bool m_coin_online = false;
	u16 m_coin_reply = 0;
	u64 m_coin_start = 0;

	void update_reels();
	void coin_w(u8 data);
	void smp_clock(bool bit);
	void control_w(u8 data);
	void lamps_w(unsigned row, unsigned bits, bool invert = false);
	void sound_w(u8 data);
	u8 status_r();

	void mem_map(address_map &map);
	void io_map(address_map &map);

};

void gse3_state::machine_start()
{
	save_item(NAME(m_control));
	save_item(NAME(m_bus_address));
	save_item(NAME(m_address_shift));
	save_item(NAME(m_output_shift));
	save_item(NAME(m_input_shift));
	save_item(NAME(m_pending_coins));
	save_item(NAME(m_coin_command));
	save_item(NAME(m_coin_count));
	save_item(NAME(m_coin_index));
	save_item(NAME(m_coin_enabled));
	save_item(NAME(m_coin_online));
	save_item(NAME(m_coin_reply));
	save_item(NAME(m_coin_start));
	save_item(NAME(m_smp_reply));
	save_item(NAME(m_running));
	save_item(NAME(m_reel_position));
	save_item(NAME(m_smp_data));
	save_item(NAME(m_smp_command));
	save_item(NAME(m_smp_count));
	machine().save().register_postload(save_prepost_delegate(FUNC(gse3_state::update_reels), this));
}

void gse3_state::machine_reset()
{
	m_control = 0xff;
	m_bus_address = 0;
	m_address_shift = 0;
	std::fill(std::begin(m_output_shift), std::end(m_output_shift), 0);
	m_input_shift = 0xffffff;
	m_pending_coins = 0;
	m_coin_command = m_coin_count = m_coin_index = 0;
	m_coin_reply = 0;
	m_coin_start = 0;
	m_coin_enabled = false;
	m_coin_online = false;
	m_smp_count = m_smp_command = m_smp_data = m_running = 0;
	m_smp_reply = 0;
	std::fill(std::begin(m_reel_position), std::end(m_reel_position), 0);
	update_reels();
}

void gse3_state::update_reels()
{
	for (unsigned i = 0; i < std::size(m_reel_position); ++i)
	{
		m_reel_stop[i] = m_reel_position[i];
		m_reel_running[i] = BIT(m_running, i);
	}
}

u8 gse3_state::status_r()
{
	// Bit 5 is the active-low sound busy signal
	// Bit 7 is the serial bus return line.
	// TODO: Identify other inputs.
	bool serial = BIT(m_input_shift, 23);
	if (!m_bus_address && m_coin_reply)
	{
		// The receive loop samples every 140 CPU cycles (approximate).
		u64 const bit = (m_maincpu->total_cycles() - m_coin_start) / 140;
		serial = (bit >= 10) || BIT(m_coin_reply, bit);
	}
	return (serial << 7) | (m_oki->busy_r() << 5) | 0x5f;
}

INPUT_CHANGED_MEMBER(gse3_state::coin_unit_changed)
{
	if (param)
	{
		if (!newval || !m_coin_enabled)
			return;

		m_pending_coins |= param;
	}

	// INT1 requests a fresh coin unit status poll. The handler at 1F5A
	// acknowledges the interrupt on port 86 before scheduling the poll.
	if (m_coin_online)
		m_maincpu->set_input_line(Z180_INPUT_LINE_IRQ1, ASSERT_LINE);
}

void gse3_state::sound_w(u8 data)
{
	// Seven-bit phrase number and active-low ST.
	m_oki->write(data & 0x7f);
	m_oki->st_w(BIT(data, 7));
}

// Partial coin unit protocol. The host writes once per bit period, even
// for consecutive identical bits. Timing is approximate.
void gse3_state::coin_w(u8 data)
{
	if (m_bus_address == 0xf)
	{
		// Start, seven data bits LSB first, odd parity, low and stop.
		if (m_coin_count == 11 || (!m_coin_count && BIT(data, 4)))
			return;
		if (m_coin_count >= 1 && m_coin_count <= 8)
			m_coin_command = (m_coin_command >> 1) | (BIT(data, 4) << 7);
		if (++m_coin_count == 11)
		{
			if (!BIT(data, 4) || !(std::popcount(m_coin_command) & 1))
			{
				m_coin_count = 0;
				return;
			}
			// Report an already open door when the host establishes communication.
			if (!m_coin_online)
			{
				m_coin_online = true;
				if (ioport("DOOR")->read())
					m_maincpu->set_input_line(Z180_INPUT_LINE_IRQ1, ASSERT_LINE);
			}
			m_coin_index = 0;
			m_coin_command &= 0x7f;
			if (m_coin_command == 0x10 || m_coin_command == 0x20)
				m_coin_enabled = m_coin_command == 0x20;
		}
	}
	else if (!m_bus_address && (m_coin_count == 11 || m_coin_reply))
	{
		if (BIT(m_control, 3) && !BIT(data, 3))
		{
			if (m_coin_reply)
			{
				// Host acknowledges the stop bit.
				m_coin_reply = 0;
				return;
			}

			// Echo the command, then send status with bit 7 set on the last byte.
			u8 value = m_coin_command;
			if (m_coin_index)
			{
				value = 0x80;
				if (m_coin_command == 0x02)
					value |= 0x17; // minimum coin unit revision for CCS on Crown 7A
				else if (m_coin_command == 0x40)
					value |= ioport("DOOR")->read() | (m_pending_coins ? 0x10 : 0);
				else if (m_coin_command == 0x60 && m_pending_coins)
				{
					// Crown 7A decodes bits 6-3 as a coin channel (table at 5EB1).
					u8 const channel = 2 * std::countr_zero(m_pending_coins) + 1;
					m_pending_coins &= m_pending_coins - 1;
					value = (channel << 3) | 1; // one coin
					if (!m_pending_coins)
						value |= 0x80;
				}
				else if (m_coin_command == 0x41 && m_coin_index == 1)
					value = m_coin_enabled ? 0x50 : 0x40;
				else if ((m_coin_command == 0x50 && m_coin_index < 5) ||
						(m_coin_command == 0x52 && m_coin_index < 6) || // no CCS changer attached
						(m_coin_command == 0x70 && m_coin_index < 3))
					value = 0;
				if (BIT(value, 7))
					m_coin_count = 0;
			}
			++m_coin_index;
			// Start, eight data bits, even parity, stop.
			m_coin_start = m_maincpu->total_cycles();
			m_coin_reply = 0x400 | ((std::popcount(value) & 1) << 9) | (value << 1);
		}
	}
}

// Stepper motor processor, serial address E. The data latch clocks this
// link directly. Both directions use MSB first and odd parity.
void gse3_state::smp_clock(bool bit)
{
	m_input_shift = 0xffffff;
	if (m_smp_reply)
	{
		// Eight data bits, parity and a final strobe from the host.
		if (m_smp_reply != 0x8000 && BIT(m_smp_reply, 15))
			m_input_shift = 0x7fffff;
		m_smp_reply <<= 1;
		return;
	}

	if (m_smp_count < 8)
	{
		m_smp_command = (m_smp_command << 1) | bit;
		if (++m_smp_count == 8 && (std::popcount(m_smp_command) & 1))
			m_input_shift = 0x7fffff; // acknowledge
		return;
	}

	m_smp_count = 0;
	if (!(std::popcount(m_smp_command) & 1))
		return;

	// Minimal three-reel model. Stops are instantaneous for now.
	u8 const command = m_smp_command & 0x7f;
	unsigned const reel = command & 7;
	u8 reply;
	if ((command & 0x70) == 0x60)
		m_smp_data = (m_smp_data >> 4) | (command << 4);
	else if (command >= 0x20 && command <= 0x22)
	{
		m_running |= 1U << reel;
		update_reels();
	}
	else if (command >= 0x30 && command <= 0x32)
	{
		m_running &= ~(1U << reel);
		m_reel_position[reel] = m_smp_data;
		update_reels();
	}
	else
	{
		if (command >= 0x70 && command <= 0x72)
			reply = 0x03; // reel status, no faults
		else if (command == 0x78)
			reply = m_running | ioport("PAYOUT")->read(); // Crown 7A tests bit 6 at 8359
		else if (command >= 0x38 && command <= 0x3a)
			reply = m_reel_position[reel];
		else
			return;

		// The low marker bit keeps the reply active through the last strobe.
		m_smp_reply = (reply << 8) | ((~std::popcount(reply) & 1) << 7) | 0x40;
	}
}

void gse3_state::lamps_w(unsigned row, unsigned bits, bool invert)
{
	for (unsigned i = 0; i < bits; ++i)
		m_lamps[row + i / 8][i % 8] = BIT(m_output_shift[15 - i / 8], i % 8) ^ invert;
}

void gse3_state::control_w(u8 data)
{
	// The firmware sends a four-bit address followed by up to 128 data bits.
	// Data is inverted on bit 3; clock, data latch and address latch are active low.
	if (BIT(m_control, 5) && !BIT(data, 5))
	{
		m_address_shift = ((m_address_shift << 1) | !BIT(data, 3)) & 0x0f;
		for (unsigned i = 0; i < std::size(m_output_shift) - 1; ++i)
			m_output_shift[i] = (m_output_shift[i] << 1) | BIT(m_output_shift[i + 1], 7);
		m_output_shift[15] = (m_output_shift[15] << 1) | !BIT(data, 3);
		m_input_shift = (m_input_shift << 1) | 1;
	}

	if (BIT(m_control, 6) && !BIT(data, 6))
	{
		m_bus_address = m_address_shift;
		if (m_bus_address == 0xf)
		{
			m_coin_count = 0;
			m_coin_reply = 0;
		}
	}
	else if (BIT(data, 6) && BIT(data, 5))
		coin_w(data);

	if (BIT(m_control, 4) && !BIT(data, 4))
	{
		switch (m_bus_address)
		{
		case 0x4:
			// Crown 7A reads the active-low cabinet buttons into EB40 (table at C04D).
			m_input_shift = (ioport("BUTTONS")->read() << 16) | 0xffff;
			break;
		case 0x9:
			// IFC identification nibble, buttons and active-low DIP switches.
			// The serial return line is inverted by the host.
			m_input_shift = 0x500000 | (ioport("IFC_KEYS")->read() << 16) | ioport("IFC")->read();
			break;
		case 0xe:
			smp_clock(!BIT(data, 3));
			break;
		case 0x8:
			// IFC: five segment bytes at EB80-EB84, followed by a control byte.
			// Keep the existing diagnostic outputs for the complete chain.
			for (unsigned i = 0; i < 6; ++i)
			{
				u8 const segments = m_output_shift[15 - i] ^ 0xff;
				m_digits[i] = bitswap<8>(segments, 3, 1, 5, 4, 2, 7, 6, 0);
				if (i < 5)
					m_ifc_digits[i] = bitswap<8>(segments, 3, 1, 5, 4, 2, 7, 6, 0);
			}
			break;
		case 0x6:
			// Cabinet displays at EB60-EB6F, including startup errors.
			for (unsigned i = 0; i < 16; ++i)
				m_cabinet_digits[i] = bitswap<8>(~m_output_shift[15 - i], 3, 1, 5, 4, 2, 7, 6, 0);
			break;
		// Serial output lengths from the Crown 7A table at 26B4.
		// Keep partial bytes separate from the preceding address bits.
		case 0x1: lamps_w(0, 48); break;
		case 0x2: lamps_w(6, 14); break;
		case 0x3: lamps_w(8, 14); break;
		case 0x5: lamps_w(10, 8, true); break;
		case 0x7: lamps_w(11, 8); break;
		case 0xa: lamps_w(12, 10); break;
		case 0xc: lamps_w(14, 5); break;
		case 0xb: lamps_w(15, 48); break;
		default:
			m_input_shift = 0xffffff;
			break;
		}
	}

	m_led = BIT(data, 7);
	m_control = data;
}

void gse3_state::mem_map(address_map &map)
{
	map(0x00000, 0x0ffff).rom().region("maincpu", 0);
	map(0x80000, 0x87fff).ram();
	map(0xc0000, 0xc7fff).rw(m_timekeeper, FUNC(m48t35_device::read), FUNC(m48t35_device::write));
}

void gse3_state::io_map(address_map &map)
{
	map.global_mask(0xff);
	map.unmap_value_high();
	map(0x80, 0x80).portr("DSW2");
	map(0x81, 0x81).r(FUNC(gse3_state::status_r));
	map(0x82, 0x82).w(FUNC(gse3_state::control_w));
	map(0x83, 0x83).portr("DSW1");
	map(0x84, 0x84).nopw(); // unknown
	map(0x85, 0x85).w(FUNC(gse3_state::sound_w));
	map(0x86, 0x86).lw8(NAME([this](u8 data) { m_maincpu->set_input_line(Z180_INPUT_LINE_IRQ1, CLEAR_LINE); }));
}

static INPUT_PORTS_START( gse3 )
	PORT_START("DSW1") // all unlabeled
	PORT_BIT(0x7f, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_CONFNAME(0x80, 0x00, "Power-on Self-test")
	PORT_CONFSETTING(0x00, DEF_STR(On))
	PORT_CONFSETTING(0x80, DEF_STR(Off))

	PORT_START("DSW2")
	PORT_DIPNAME(0x01, 0x01, "Currency") PORT_DIPLOCATION("SW2:1")
	PORT_DIPSETTING(   0x01, "Euro")
	PORT_DIPSETTING(   0x00, "DM")
	PORT_BIT(0xfe, IP_ACTIVE_LOW, IPT_UNUSED) //unlabeled

	PORT_START("COIN")
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_COIN1) PORT_NAME("Coin 1 (10 Cent / 10 Pf)") PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(gse3_state::coin_unit_changed), 0x01)
	PORT_BIT(0x02, IP_ACTIVE_HIGH, IPT_COIN2) PORT_NAME("Coin 2 (50 Cent / 50 Pf)") PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(gse3_state::coin_unit_changed), 0x02)
	PORT_BIT(0x04, IP_ACTIVE_HIGH, IPT_COIN3) PORT_NAME("Coin 3 (1 Euro / 1 DM)") PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(gse3_state::coin_unit_changed), 0x04)
	PORT_BIT(0x08, IP_ACTIVE_HIGH, IPT_COIN4) PORT_NAME("Coin 4 (2 Euro / 2 DM)") PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(gse3_state::coin_unit_changed), 0x08)

	PORT_START("DOOR")
	PORT_BIT(0x20, IP_ACTIVE_HIGH, IPT_DOOR) PORT_CODE(KEYCODE_O) PORT_NAME("Front Door") PORT_TOGGLE PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(gse3_state::coin_unit_changed), 0)

	PORT_START("PAYOUT")
	PORT_BIT(0x40, IP_ACTIVE_HIGH, IPT_GAMBLE_PAYOUT) PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(gse3_state::coin_unit_changed), 0)

	PORT_START("BUTTONS")
	PORT_BIT(0x04, IP_ACTIVE_HIGH, IPT_BUTTON5) PORT_CODE(KEYCODE_V) PORT_NAME("Risk Right")
	PORT_BIT(0x08, IP_ACTIVE_HIGH, IPT_BUTTON4) PORT_CODE(KEYCODE_C) PORT_NAME("Stop Centre / Right")
	PORT_BIT(0x10, IP_ACTIVE_HIGH, IPT_BUTTON3) PORT_CODE(KEYCODE_X) PORT_NAME("Repeat")
	PORT_BIT(0x20, IP_ACTIVE_HIGH, IPT_START1)
	PORT_BIT(0x40, IP_ACTIVE_HIGH, IPT_BUTTON1) PORT_CODE(KEYCODE_Z) PORT_NAME("Risk Left")
	PORT_BIT(0x83, IP_ACTIVE_HIGH, IPT_UNUSED)

	PORT_START("IFC_KEYS")
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_OTHER) PORT_CODE(KEYCODE_4_PAD) PORT_NAME("IFC T4 - Previous")
	PORT_BIT(0x02, IP_ACTIVE_HIGH, IPT_OTHER) PORT_CODE(KEYCODE_3_PAD) PORT_NAME("IFC T3 - Select / Cancel")
	PORT_BIT(0x04, IP_ACTIVE_HIGH, IPT_OTHER) PORT_CODE(KEYCODE_2_PAD) PORT_NAME("IFC T2 - Next")
	PORT_BIT(0x08, IP_ACTIVE_HIGH, IPT_OTHER) PORT_CODE(KEYCODE_1_PAD) PORT_NAME("IFC T1 - Clear")

	PORT_START("IFC")
	PORT_DIPNAME(0x01, 0x00, "Disable Sound") PORT_DIPLOCATION("SW3:1") // Sound abgeschaltet
	PORT_DIPSETTING(   0x00, DEF_STR(Off))
	PORT_DIPSETTING(   0x01, DEF_STR(On))
	PORT_DIPNAME(0x02, 0x00, "Disable Pause melody") PORT_DIPLOCATION("SW3:2") // Pausenmelodie abgeschaltet
	PORT_DIPSETTING(   0x00, DEF_STR(Off))
	PORT_DIPSETTING(   0x02, DEF_STR(On))
	PORT_DIPNAME(0x04, 0x00, "Disable Door alarm") PORT_DIPLOCATION("SW3:3") // Türöffnungsalarm abgeschaltet
	PORT_DIPSETTING(   0x00, DEF_STR(Off))
	PORT_DIPSETTING(   0x04, DEF_STR(On))
	PORT_DIPNAME(0x08, 0x00, "Delay Program start") PORT_DIPLOCATION("SW3:4") // Programmstart verzögert
	PORT_DIPSETTING(   0x00, DEF_STR(Off))
	PORT_DIPSETTING(   0x08, DEF_STR(On))
	PORT_DIPNAME(0x10, 0x00, "Display coin mech errors") PORT_DIPLOCATION("SW3:5") // Verl. Fehleranz., Münzabtastg.
	PORT_DIPSETTING(   0x00, DEF_STR(Off))
	PORT_DIPSETTING(   0x10, DEF_STR(On))
	PORT_DIPNAME(0x20, 0x00, "Forced to OFF") PORT_DIPLOCATION("SW3:6") // Festgelegt auf OFF
	PORT_DIPSETTING(   0x00, DEF_STR(Off))
	PORT_DIPSETTING(   0x20, DEF_STR(On))
	PORT_DIPNAME(0x40, 0x00, "Enable bill acceptor") PORT_DIPLOCATION("SW3:7") // Betrieb m. Banknotenleser
	PORT_DIPSETTING(   0x00, DEF_STR(Off))
	PORT_DIPSETTING(   0x40, DEF_STR(On))
	PORT_DIPNAME(0x80, 0x00, "Coin input limit") PORT_DIPLOCATION("SW3:8") // Einwurfbegrenzung "EIN"
	PORT_DIPSETTING(   0x00, DEF_STR(Off))
	PORT_DIPSETTING(   0x80, DEF_STR(On))
INPUT_PORTS_END

void gse3_state::gse3(machine_config &config)
{
	Z8S180(config, m_maincpu, 4_MHz_XTAL/2);
	m_maincpu->set_addrmap(AS_PROGRAM, &gse3_state::mem_map);
	m_maincpu->set_addrmap(AS_IO, &gse3_state::io_map);
	m_maincpu->txa0_wr_callback().set("rs232a", FUNC(rs232_port_device::write_txd));
	m_maincpu->txa1_wr_callback().set("rs232b", FUNC(rs232_port_device::write_txd));

	rs232_port_device &rs232a(RS232_PORT(config, "rs232a", default_rs232_devices, nullptr));
	rs232a.rxd_handler().set(m_maincpu, FUNC(z180_device::rxa0_w));

	rs232_port_device &rs232b(RS232_PORT(config, "rs232b", default_rs232_devices, nullptr));
	rs232b.rxd_handler().set(m_maincpu, FUNC(z180_device::rxa1_w));

	M48T35(config, m_timekeeper, 0);

	OKIM6376(config, m_oki, 128'000).add_route(ALL_OUTPUTS, "mono", 1.0); // unverified

	SPEAKER(config, "mono").front_center();
}

ROM_START( cr1000 )
	ROM_REGION( 0x10000, "maincpu", 0 )
	ROM_LOAD( "m27c512.ic4", 0x00000, 0x10000, CRC(6c900adf) SHA1(89b3a2b28a479d5a1e55adeba78701cf573eca6b) )

	ROM_REGION( 0x80000, "oki", 0 )
	ROM_LOAD( "sound_v1.0.ic5", 0x00000, 0x80000, CRC(139dada6) SHA1(1885cf3fc76805e942ce8644f4d0d42d7302c98e) )
ROM_END

ROM_START( cr7a12 )
	ROM_REGION( 0x10000, "maincpu", 0 )
	ROM_LOAD( "v1.1_01.01.02_7a_spiel_27c512.ic4", 0x00000, 0x10000, CRC(5189a613) SHA1(a290917c026e4dafdf482fcc92d75c298c6baadc) )

	ROM_REGION( 0x80000, "oki", 0 )
	ROM_LOAD( "sound_v1.0.ic5", 0x00000, 0x80000, CRC(139dada6) SHA1(1885cf3fc76805e942ce8644f4d0d42d7302c98e) )

	// Reconstructed Timekeeper default. At 02b7 the program expects 97 at
	// E090, stored with redundant copies offset by 5e and 33 (routine 3069).
	ROM_REGION( 0x8000, "m48t35", ROMREGION_ERASEFF )
	ROM_FILL( 0x6090, 1, 0x97 )
	ROM_FILL( 0x6093, 1, 0xf5 )
	ROM_FILL( 0x6096, 1, 0xca )
ROM_END

ROM_START( cr7a15 )
	ROM_REGION( 0x10000, "maincpu", 0 )
	ROM_LOAD( "m27c512.ic4", 0x00000, 0x10000, CRC(5189a613) SHA1(a290917c026e4dafdf482fcc92d75c298c6baadc) )

	ROM_REGION( 0x80000, "oki", 0 )
	ROM_LOAD( "sound_v1.0.ic5", 0x00000, 0x80000, CRC(139dada6) SHA1(1885cf3fc76805e942ce8644f4d0d42d7302c98e) )

	ROM_REGION( 0x2000, "nvram", ROMREGION_ERASEFF )
	ROM_LOAD( "m48t18", 0x00000, 0x01ff8, CRC(a66c719b) SHA1(ca325c8082ef84441bd54897a3ce8f4bc9bf6105) )
ROM_END

ROM_START( cr7aplus )
	ROM_REGION( 0x40000, "maincpu", 0 )
	ROM_LOAD( "m27c2001_v2.14.ic4", 0x00000, 0x40000, CRC(51be6995) SHA1(dffdeb28cbc4b7e1f865a6dfd01adcfa5df26904) )

	ROM_REGION( 0x80000, "oki", 0 )
	ROM_LOAD( "sound_v1.0.ic5", 0x00000, 0x80000, CRC(139dada6) SHA1(1885cf3fc76805e942ce8644f4d0d42d7302c98e) )
ROM_END

ROM_START( cr7apl84 )
	ROM_REGION( 0x20000, "maincpu", 0 )
	ROM_LOAD( "crown_7a_plus_ablauf_01.2084", 0x00000, 0x20000, CRC(1dfa8096) SHA1(f9fa772c3b9624ab19eefc51f5b04af569beecdb) )

	ROM_REGION( 0x80000, "oki", 0 )
	ROM_LOAD( "sound_v1.0.ic5", 0x00000, 0x80000, CRC(139dada6) SHA1(1885cf3fc76805e942ce8644f4d0d42d7302c98e) )
ROM_END

ROM_START( cr7aroy )
	ROM_REGION( 0x10000, "maincpu", 0 )
	ROM_LOAD( "am27c512.ic4", 0x00000, 0x10000, CRC(82630d68) SHA1(118eeafa34a12f53ce2e233115c18703b0a85c8a) )

	ROM_REGION( 0x80000, "oki", 0 )
	ROM_LOAD( "sound_v1.0.ic5", 0x00000, 0x80000, CRC(139dada6) SHA1(1885cf3fc76805e942ce8644f4d0d42d7302c98e) )
ROM_END

ROM_START( crclssic )
	ROM_REGION( 0x40000, "maincpu", 0 )
	ROM_LOAD( "m27c2001 v1.20.ic4", 0x00000, 0x40000, CRC(ae31d847) SHA1(dc9ced0f8b4ec6eaf57d6e9e34cc596f22c5b19a) )

	ROM_REGION( 0x80000, "oki", 0 )
	ROM_LOAD( "nm27c040_v1.7.ic5", 0x00000, 0x80000, CRC(eb601947) SHA1(4c5d6519fd20adb273108b747315ac3beb3bad31) )
ROM_END

ROM_START( crcobra )
	ROM_REGION( 0x40000, "maincpu", 0 )
	ROM_LOAD( "m27c2001_v_2.20-16.03.04.ic4", 0x00000, 0x40000, CRC(c6f3bff5) SHA1(f728523de4d94489d89ad4a66daf0e389cdb05ea) )

	ROM_REGION( 0x80000, "oki", 0 )
	ROM_LOAD( "sound_v1.0.ic5", 0x00000, 0x80000, CRC(139dada6) SHA1(1885cf3fc76805e942ce8644f4d0d42d7302c98e) )
ROM_END

ROM_START( crdpower )
	ROM_REGION( 0x10000, "maincpu", 0 )
	ROM_LOAD( "fm27c512.ic4 v1.0", 0x00000, 0x10000, CRC(b3581f33) SHA1(eee0e37a0979413be8868dfe60bdabdb00778f0c) )

	ROM_REGION( 0x80000, "oki", 0 )
	ROM_LOAD( "sound_v1.0.ic5", 0x00000, 0x80000, CRC(139dada6) SHA1(1885cf3fc76805e942ce8644f4d0d42d7302c98e) )
ROM_END

ROM_START( crdpwers )
	ROM_REGION( 0x40000, "maincpu", 0 )
	ROM_LOAD( "m27c2001_v1.30_20.02.06.ic4", 0x00000, 0x40000, CRC(df9e3206) SHA1(6ceb011291d127babf54c41a8d720460e2433557) )

	ROM_REGION( 0x80000, "oki", 0 )
	ROM_LOAD( "nm27c040_v1.6.ic5", 0x00000, 0x80000, CRC(7e1bcf1b) SHA1(5b510298f683e3b95cfe5658417f4c2d9f8a53bf) )
ROM_END

ROM_START( creldora )
	ROM_REGION( 0x40000, "maincpu", 0 )
	ROM_LOAD( "m27c2001_v1.1-09.04.03.ic4", 0x00000, 0x40000, CRC(8659d47e) SHA1(0cda309cb51c95a7cfcdbf1e0556d6db61e75232) )

	ROM_REGION( 0x80000, "oki", 0 )
	ROM_LOAD( "sound_v1.0.ic5", 0x00000, 0x80000, CRC(139dada6) SHA1(1885cf3fc76805e942ce8644f4d0d42d7302c98e) )
ROM_END

ROM_START( crla )
	ROM_REGION( 0x40000, "maincpu", 0 )
	ROM_LOAD( "m27c2001.ic4", 0x00000, 0x40000, CRC(ff720a1d) SHA1(943abf8081aeb73503cac9f869434b4ee1f12050) )

	ROM_REGION( 0x80000, "oki", 0 )
	ROM_LOAD( "m27c4001.ic5", 0x00000, 0x80000, CRC(c1bcb2ef) SHA1(e1297ddd93fad2a7b2a97725fa866d6de2072afa) )
ROM_END

ROM_START( crmm )
	ROM_REGION( 0x40000, "maincpu", 0 )
	ROM_LOAD( "m27c2001.ic4", 0x00000, 0x40000, CRC(84917a08) SHA1(743225a624a4ab6e5b43a2ac20f1ae91ed4348b7) )

	ROM_REGION( 0x80000, "oki", 0 )
	ROM_LOAD( "nm27c040 v1.6.ic5", 0x00000, 0x80000, CRC(7e1bcf1b) SHA1(5b510298f683e3b95cfe5658417f4c2d9f8a53bf) )
ROM_END

ROM_START( crmamba )
	ROM_REGION( 0x40000, "maincpu", 0 )
	ROM_LOAD( "m27c2001.ic4", 0x00000, 0x40000, CRC(26494191) SHA1(57525f67aa9e2e41d0514066656d6c3e79eda417) )

	ROM_REGION( 0x80000, "oki", 0 )
	ROM_LOAD( "sound_v1.0.ic5", 0x00000, 0x80000, CRC(139dada6) SHA1(1885cf3fc76805e942ce8644f4d0d42d7302c98e) )
ROM_END

ROM_START( crmaxa2 )
	ROM_REGION( 0x10000, "maincpu", 0 )
	ROM_LOAD( "m27c512.ic4", 0x00000, 0x10000, CRC(9a9ea176) SHA1(62d28ee2b570d8ec84e3dac73460b8807ee5084e) )

	ROM_REGION( 0x80000, "oki", 0 )
	ROM_LOAD( "sound_v1.0.ic5", 0x00000, 0x80000, CRC(139dada6) SHA1(1885cf3fc76805e942ce8644f4d0d42d7302c98e) )
ROM_END

ROM_START( crmumm )
	ROM_REGION( 0x40000, "maincpu", 0 )
	ROM_LOAD( "m27c2001.ic4", 0x00000, 0x40000, CRC(67722a44) SHA1(2092f42ba5192f5331e1fcc7ceca9b30fd9e2d51) )

	ROM_REGION( 0x80000, "oki", 0 )
	ROM_LOAD( "m27c4001.ic5", 0x00000, 0x80000, CRC(c1bcb2ef) SHA1(e1297ddd93fad2a7b2a97725fa866d6de2072afa) )
ROM_END

ROM_START( crpneer )
	ROM_REGION( 0x40000, "maincpu", 0 )
	ROM_LOAD( "m27c2001.ic4", 0x00000, 0x40000, CRC(7570eaaf) SHA1(5e890bcf58695b6a487913817345aa51e5562d88) )

	ROM_REGION( 0x80000, "oki", 0 )
	ROM_LOAD( "sound_v1.0.ic5", 0x00000, 0x80000, CRC(139dada6) SHA1(1885cf3fc76805e942ce8644f4d0d42d7302c98e) )
ROM_END

ROM_START( crpact )
	ROM_REGION( 0x40000, "maincpu", 0 )
	ROM_LOAD( "m27c2001_v1.30.ic4", 0x00000, 0x40000, CRC(df616540) SHA1(6b96633e830d1ec6080aa1a48f1196ce171f39f8) )

	ROM_REGION( 0x80000, "oki", 0 )
	ROM_LOAD( "sound_v1.0.ic5", 0x00000, 0x80000, CRC(139dada6) SHA1(1885cf3fc76805e942ce8644f4d0d42d7302c98e) )
ROM_END

ROM_START( crpmax )
	ROM_REGION( 0x10000, "maincpu", 0 )
	ROM_LOAD( "fm27c512.ic4", 0x00000, 0x10000, CRC(9a9ea176) SHA1(62d28ee2b570d8ec84e3dac73460b8807ee5084e) )

	ROM_REGION( 0x80000, "oki", 0 )
	ROM_LOAD( "sound_v1.0.ic5", 0x00000, 0x80000, CRC(139dada6) SHA1(1885cf3fc76805e942ce8644f4d0d42d7302c98e) )
ROM_END

ROM_START( crpacta )
	ROM_REGION( 0x40000, "maincpu", 0 )
	ROM_LOAD( "m27c2001_v1.30-23.09.03_spieleprogramm", 0x00000, 0x40000, CRC(df616540) SHA1(6b96633e830d1ec6080aa1a48f1196ce171f39f8) )

	ROM_REGION( 0x80000, "oki", 0 )
	ROM_LOAD( "sound_v1.0.ic5", 0x00000, 0x80000, CRC(139dada6) SHA1(1885cf3fc76805e942ce8644f4d0d42d7302c98e) )
ROM_END

ROM_START( crqttro )
	ROM_REGION( 0x40000, "maincpu", 0 )
	ROM_LOAD( "m27c2001_v1.20-24.03.05.ic4", 0x00000, 0x40000, CRC(85e9179d) SHA1(7cc9ef140931f72c63f5572ba77c468061b65e2e) )

	ROM_REGION( 0x80000, "oki", 0 )
	ROM_LOAD( "fm27c040.ic5", 0x00000, 0x80000, CRC(7e1bcf1b) SHA1(5b510298f683e3b95cfe5658417f4c2d9f8a53bf) )
ROM_END

ROM_START( crroyal )
	ROM_REGION( 0x40000, "maincpu", 0 )
	ROM_LOAD( "m27c2001.ic4", 0x00000, 0x40000, CRC(b1fa3a07) SHA1(117b78d65386976b9856514a8148ca95563bd98b) )

	ROM_REGION( 0x80000, "oki", 0 )
	ROM_LOAD( "sound_v1.0.ic5", 0x00000, 0x80000, CRC(139dada6) SHA1(1885cf3fc76805e942ce8644f4d0d42d7302c98e) )
ROM_END

ROM_START( crtt )
	ROM_REGION( 0x40000, "maincpu", 0 )
	ROM_LOAD( "m27c2001.ic4", 0x00000, 0x40000, CRC(67a29e9c) SHA1(f966851b8593320a6763186be93c2214ce1cb177) )

	ROM_REGION( 0x80000, "oki", 0 )
	ROM_LOAD( "m27c4001_v1.0.ic5", 0x00000, 0x80000, CRC(c1bcb2ef) SHA1(e1297ddd93fad2a7b2a97725fa866d6de2072afa) )
ROM_END

ROM_START( crtopt )
	ROM_REGION( 0x40000, "maincpu", 0 )
	ROM_LOAD( "m27c2001.ic4", 0x00000, 0x40000, CRC(89c20df1) SHA1(451087876a78c0d41846987387a121cdbda289a4) )

	ROM_REGION( 0x80000, "oki", 0 )
	ROM_LOAD( "sound_v1.0.ic5", 0x00000, 0x80000, CRC(139dada6) SHA1(1885cf3fc76805e942ce8644f4d0d42d7302c98e) )
ROM_END

ROM_START( crviper )
	ROM_REGION( 0x40000, "maincpu", 0 )
	ROM_LOAD( "m27c2001.ic4", 0x00000, 0x40000, CRC(4416b848) SHA1(09ab4ab9d9944ac44bf5adcca218fc9fea77d005) )

	ROM_REGION( 0x80000, "oki", 0 )
	ROM_LOAD( "sound_v1.0.ic5", 0x00000, 0x80000, CRC(139dada6) SHA1(1885cf3fc76805e942ce8644f4d0d42d7302c98e) )
ROM_END

} // anonymous namespace

GAMEL( 2000,   cr7a12, 0, gse3, gse3, gse3_state, empty_init, ROT0, "Bergmann Automaten", "Crown 7A (12 Sek)",        MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_cr7a )
GAMEL( 2000,   cr7a15, 0, gse3, gse3, gse3_state, empty_init, ROT0, "Bergmann Automaten", "Crown 7A (15 Sek)",        MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_cr7a )
GAMEL( 2000,  crmaxa2, 0, gse3, gse3, gse3_state, empty_init, ROT0, "Bergmann Automaten", "Crown Maxi Action II",     MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_cr7a )	
GAMEL( 2001, crdpower, 0, gse3, gse3, gse3_state, empty_init, ROT0, "Bergmann Automaten", "Crown Double Power",       MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_cr7a )
GAMEL( 2001,   crpmax, 0, gse3, gse3, gse3_state, empty_init, ROT0, "Bergmann Automaten", "Crown Power Maxi",         MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_cr7a )
GAMEL( 2002,   cr1000, 0, gse3, gse3, gse3_state, empty_init, ROT0, "Bergmann Automaten", "Crown 1000",               MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_cr7a )
GAMEL( 2002, cr7aplus, 0, gse3, gse3, gse3_state, empty_init, ROT0, "Bergmann Automaten", "Crown 7A Plus",            MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_cr7a )
GAMEL( 2002, cr7apl84, 0, gse3, gse3, gse3_state, empty_init, ROT0, "Bergmann Automaten", "Crown 7A Plus (2084)",     MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_cr7a )
GAMEL( 2003,  cr7aroy, 0, gse3, gse3, gse3_state, empty_init, ROT0, "Bergmann Automaten", "Crown 7A Royal",           MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_cr7a )
GAMEL( 2003,  crcobra, 0, gse3, gse3, gse3_state, empty_init, ROT0, "Bergmann Automaten", "Crown Cobra",              MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_cr7a )
GAMEL( 2003, creldora, 0, gse3, gse3, gse3_state, empty_init, ROT0, "Bergmann Automaten", "Crown Eldorado",           MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_cr7a )
GAMEL( 2003,   crpact, 0, gse3, gse3, gse3_state, empty_init, ROT0, "Bergmann Automaten", "Crown Power Action",	      MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_cr7a )
GAMEL( 2003,  crpacta, 0, gse3, gse3, gse3_state, empty_init, ROT0, "Bergmann Automaten", "Crown Power Action (alt)", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_cr7a )
GAMEL( 2003,  crviper, 0, gse3, gse3, gse3_state, empty_init, ROT0, "Bergmann Automaten", "Crown Viper",              MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_cr7a )	
GAMEL( 2004,     crmm, 0, gse3, gse3, gse3_state, empty_init, ROT0, "Bergmann Automaten", "Crown MM",                 MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_cr7a )
GAMEL( 2004,  crmamba, 0, gse3, gse3, gse3_state, empty_init, ROT0, "Bergmann Automaten", "Crown Mamba",              MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_cr7a )
GAMEL( 2004,  crroyal, 0, gse3, gse3, gse3_state, empty_init, ROT0, "Bergmann Automaten", "Crown Royal",              MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_cr7a )
GAMEL( 2004,   crtopt, 0, gse3, gse3, gse3_state, empty_init, ROT0, "Bergmann Automaten", "Crown Top Ten",            MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_cr7a )
GAMEL( 2005, crclssic, 0, gse3, gse3, gse3_state, empty_init, ROT0, "Bergmann Automaten", "Crown Classic",            MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_cr7a )	
GAMEL( 2005,     crla, 0, gse3, gse3, gse3_state, empty_init, ROT0, "Bergmann Automaten", "Crown L.A.",               MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_cr7a )
GAMEL( 2005,  crqttro, 0, gse3, gse3, gse3_state, empty_init, ROT0, "Bergmann Automaten", "Crown Quattro",	          MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_cr7a )
GAMEL( 2005,     crtt, 0, gse3, gse3, gse3_state, empty_init, ROT0, "Bergmann Automaten", "Crown TT",                 MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_cr7a )
GAMEL( 2006, crdpwers, 0, gse3, gse3, gse3_state, empty_init, ROT0, "Bergmann Automaten", "Crown Double Power Super", MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_cr7a )
GAMEL( 2006,   crmumm, 0, gse3, gse3, gse3_state, empty_init, ROT0, "Bergmann Automaten", "Crown Mumm",               MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_cr7a )
GAMEL( 200?,  crpneer, 0, gse3, gse3, gse3_state, empty_init, ROT0, "Bergmann Automaten", "Crown Pioneer",            MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_cr7a )
