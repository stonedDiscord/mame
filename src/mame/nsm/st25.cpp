// license:BSD-3-Clause
// copyright-holders:stonedDiscord

/***************************************************************************

Skeleton driver for NSM/Löwen ST25 platform of gambling machines
Infos can be found at https://wiki.goldserie.de/index.php?title=Spiel_und_System_Modul_25

CPU: NEC V25 (D70322L-8) with customer specific internal ROM NSM-GA-1093
RAM: Mosel-Vitelic V62C518256LL-70P 32Kx8 SRAM


  NSM STE25.1 216575A/1012
  ___________________________________________________________________________________
 |                 __________                             XTAL       SERIAL         |
 | .              |TL7705ACP|           ______________  16.000 MHz                  |
 | .               __________          | NEC JAPAN   |                ___________   |
 | .              |74HCT574 |          |D70322L-8-232|                |74HC123N |   |
 | .               __________          | NSM-GA-1093 |                ____________  |
 | .              |74HCT245N|          | 9937EK001   |                |V62C518256|  |
 | .                                   |_____________|                              |
 | .           ___________               __________   __________   _____________    |
 | .          |74HC32N   |              |74HC138N |  |74HC04N  |  | Spiel und   |   |
 | .           ___________   __________  __________   __________  | System      |   |
 |     RST    |74HC08N   |  |74HC368B1| |74AS138N |  |74HCT21N |  | Modul       |   |
 | .           ___________               __________   __________  | ROM Module  |   |
 | .          |74HC00N   |              |74HC4050N|  |74HC04N  |  | [SCC2692AC] |   |
 | .           ___________                                        |             |   |
 | .          |74HC32N   |                                XTAL    | [M27C4001 ] |   |
 | .                                                    3.686MHz  |_____________|   |
 |             +SERVICE+                                           __________       |
 |                                                                | OKI     |       |
 |                                                                | M6376   |       |
 |                                 TDA2005                        |__________       |
 | .                 VOL         __HEATSINK__                                       |
 | .                                                                                |
 |__________________________________________________________________________________|

 Rom Module
  ______________
 | [CONNECTOR]  |
 |              |
 |  TMS27C020   | // Program ROM IC2
 |              |
 |M48T18-150PC1 | // Timekeeper RAM IC3
 |              |
 |  TMS27C020   | // Sound ROM IC1
 |              |
 | [CONNECTOR]  |
 ________________

 Sets without a Timekeeper dump need a factory initialization. This normally means holding
 4 on the service keyboard while powering up with a code in the Timekeeper. The driver
 provides both if it hasn't been done yet. Blizzard and Tango don't need this, they
 initialize the memory themselves and start on the second boot.

 Messages that are not emulation faults:
 E88 - battery-backed memory failed its check. It is repaired, but can take several
       further resets to clear.
 E61 - "Uhr stellen", the clock has to be set in the service menu.

 Unimint Arena reference: https://www.youtube.com/watch?v=EEvGKFtBhi8
 Xeno reference: https://www.youtube.com/watch?v=EGBh0htXmbc

***************************************************************************/

#include "emu.h"

#include "bus/rs232/rs232.h"
#include "cpu/nec/v25.h"
#include "cpu/tms370/tms370.h"
#include "cpu/pic16_mid/pic16_mid.h"
#include "cpu/pic16c5x/pic16c5x.h"
#include "machine/mc68681.h"
#include "machine/steppers.h"
#include "machine/timekpr.h"
#include "sound/okim6376.h"
#include "video/hd44780.h"
#include "video/pwm.h"

#include "st25.lh"
#include "arenau.lh"
#include "cashcas.lh"

#include "diserial.h"
#include "emupal.h"
#include "screen.h"
#include "speaker.h"


namespace {

class nsm_bus_device : public device_t, public device_buffered_serial_interface<16>
{
public:
	nsm_bus_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock);

	auto tx_handler() { return m_tx_handler.bind(); }
	INPUT_CHANGED_MEMBER(coin_inserted);
	void use_coin_firmware() { m_coin_firmware = true; }
	void use_early_payout() { m_early_payout = true; } // The payout controller identifies itself as AM instead of Am.
	void use_reset_announcement() { m_announce_reset = true; } // The host waits for the coin validator instead of resetting it.
	void use_late_peripherals() { m_late_peripherals = true; } // The host expects a three-digit validator version.
	void coin_txd(int state)
	{
		m_coin_txd = state;
		m_tx_handler(m_coin_txd && m_bus_txd);
	}

protected:
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;
	virtual void tra_callback() override;
	virtual void received_byte(u8 data) override;

private:
	TIMER_CALLBACK_MEMBER(reset_complete);
	TIMER_CALLBACK_MEMBER(banknote_status);
	TIMER_CALLBACK_MEMBER(coin_timeout);

	devcb_write_line m_tx_handler;
	emu_timer *m_reset_timer = nullptr;
	emu_timer *m_banknote_status_timer = nullptr;
	emu_timer *m_coin_timer = nullptr;
	char m_command[10]{};
	u8 m_command_length = 0;
	bool m_coin_pending = false;
	bool m_coin_firmware = false;
	bool m_early_payout = false;
	bool m_late_peripherals = false;
	bool m_announce_reset = false;
	bool m_coin_txd = true;
	bool m_bus_txd = true;
};

DEFINE_DEVICE_TYPE_PRIVATE(NSM_BUS, nsm_bus_device, nsm_bus_device, "nsm_bus", "NSM Bus peripherals (HLE)")

nsm_bus_device::nsm_bus_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock) :
	device_t(mconfig, NSM_BUS, tag, owner, clock),
	device_buffered_serial_interface(mconfig, *this),
	m_tx_handler(*this)
{
}

void nsm_bus_device::device_start()
{
	m_reset_timer = timer_alloc(FUNC(nsm_bus_device::reset_complete), this);
	m_banknote_status_timer = timer_alloc(FUNC(nsm_bus_device::banknote_status), this);
	m_coin_timer = timer_alloc(FUNC(nsm_bus_device::coin_timeout), this);
	save_item(NAME(m_command));
	save_item(NAME(m_command_length));
	save_item(NAME(m_coin_pending));
	save_item(NAME(m_coin_txd));
	save_item(NAME(m_bus_txd));
}

void nsm_bus_device::device_reset()
{
	clear_fifo();
	receive_register_reset();
	transmit_register_reset();
	set_data_frame(1, 8, PARITY_ODD, STOP_BITS_1);
	set_rate(9600);
	// Timing measured from the EMP firmware, which repeats this until it is acknowledged.
	if (m_announce_reset)
		m_reset_timer->adjust(attotime::from_msec(1400), 0, attotime::from_msec(487));
	else
		m_reset_timer->adjust(attotime::never);
	m_banknote_status_timer->adjust(attotime::never);
	m_coin_timer->adjust(attotime::never);
	m_coin_pending = false;
	m_command_length = 0;
	m_coin_txd = m_bus_txd = true;
	m_tx_handler(1);
}

void nsm_bus_device::tra_callback()
{
	// Both peripherals release the shared return line when idle.
	m_bus_txd = transmit_register_get_data_bit();
	m_tx_handler(m_coin_txd && m_bus_txd);
}

INPUT_CHANGED_MEMBER(nsm_bus_device::coin_inserted)
{
	if (!m_coin_firmware && newval && !m_coin_pending && fifo_empty() && is_transmit_register_empty())
	{
		m_coin_pending = true;
		for (const char byte : std::string_view(":MB7\n"))
			transmit_byte(byte);
		m_coin_timer->adjust(attotime::from_seconds(1));
	}
}

TIMER_CALLBACK_MEMBER(nsm_bus_device::coin_timeout)
{
	m_coin_pending = false;
}

TIMER_CALLBACK_MEMBER(nsm_bus_device::reset_complete)
{
	for (const char byte : std::string_view(":MR\n"))
		transmit_byte(byte);
}

TIMER_CALLBACK_MEMBER(nsm_bus_device::banknote_status)
{
	for (const char byte : std::string_view(":SS\n"))
		transmit_byte(byte);
}

void nsm_bus_device::received_byte(u8 data)
{
	if (is_receive_framing_error() || is_receive_parity_error())
	{
		m_command_length = 0;
		return;
	}

	if (data == ':' || data == 0x06)
	{
		m_command[0] = data;
		m_command_length = 1;
		return;
	}

	if (m_command_length && m_command_length < std::size(m_command) && data != '\n')
	{
		m_command[m_command_length++] = data;
		return;
	}

	if (m_command_length && data == '\n')
	{
		const std::string_view command(m_command, m_command_length);
		std::string_view reply;
		// Leave coin and payout requests and acknowledgements to the EMP on equipped boards.
		if (m_coin_firmware && command.size() >= 2 && (command[1] == 'M' || command[1] == 'A'))
		{
			m_command_length = 0;
			return;
		}

		if (command == "\x06MR")
			m_reset_timer->adjust(attotime::never);
		else if (command == ":MR")
		{
			m_coin_pending = false;
			m_coin_timer->adjust(attotime::never);
			reply = "\x06MR\n";
			// The firmware waits for a separate reset completion message after the ACK.
			m_reset_timer->adjust(attotime::from_msec(20));
		}
		else if (command == ":SS")
		{
			reply = "\x06SS\n";
			// The banknote validator sends a separate status message after the ACK.
			m_banknote_status_timer->adjust(attotime::from_msec(20));
		}
		else if (command == ":MC")
			reply = m_late_peripherals ? "\x06MC 4.00\n" : "\x06MC 2.0\n"; // Coin validator version.
		else if (command == ":SC")
			reply = "\x06SC 4.00\n"; // Banknote validator version.
		else if (command == ":MP")
			reply = "\x06MP 000000\n"; // Validator identification.
		else if (command == ":AM")
			reply = m_early_payout ? "\x06" "AM\n" : "\x06" "Am\n"; // Payout controller type.
		else if (command.size() == 6 && command.starts_with(":Mw"))
		{
			// Extended frames carry a seven-bit end-around sum before the newline.
			transmit_byte(0x06);
			unsigned checksum = 0x06;
			for (const u8 byte : command.substr(1, 4))
			{
				transmit_byte(byte);
				checksum += byte;
				checksum = (checksum & 0xff) + (checksum >> 8);
			}
			checksum &= 0x7f;
			if (checksum == 0x06 || checksum == '\n' || checksum == ':')
				++checksum;
			transmit_byte(checksum);
			transmit_byte('\n');
		}
		else if (command == "\x06MB7" && m_coin_pending)
		{
			// The host acknowledges the detected coin before the validator reports acceptance.
			m_coin_pending = false;
			m_coin_timer->adjust(attotime::never);
			reply = ":MK7\n";
		}
		else if (command.starts_with(":M") || command.starts_with(":S") || command.starts_with(":F"))
		{
			// The remaining validator commands are acknowledged by repeating them.
			transmit_byte(0x06);
			reply = command.substr(1);
			for (const char byte : reply)
				transmit_byte(byte);
			reply = "\n";
		}

		for (const char byte : reply)
			transmit_byte(byte);
	}
	m_command_length = 0;
}

class st25_state : public driver_device
{
public:
	st25_state(const machine_config &mconfig, device_type type, const char *tag) :
		driver_device(mconfig, type, tag),
		m_maincpu(*this, "maincpu"),
		m_motorcpu(*this, "motor25_2"),
		m_motorrom(*this, "motor25_2"),
		m_motor_latch(*this, "motor_latch%u", 0U),
		m_reels(*this, "reel%u", 0U),
		m_rtc(*this, "nvram"),
		m_oki(*this, "oki"),
		m_duart(*this, "duart"),
		m_rs232(*this, "rs232"),
		m_lcd(*this, "lcd"),
		m_service_port(*this, "SERVICE"),
		m_service_keys(*this, { "SERVICE_TOPK", "SERVICE_BOTK" }),
		m_port15(*this, "PORT15"),
		m_port16(*this, "PORT16"),
		m_port17(*this, "PORT17"),
		m_lamps(*this, "lamps"),
		m_digits(*this, "digits"),
		m_outputs(*this, "out%d", 0U),
		m_digit_outputs(*this, "digit%d", 0U)
	{ }

	void st25_1(machine_config &config) ATTR_COLD;
	void st25_1_early(machine_config &config) ATTR_COLD;
	void st25_1_late(machine_config &config) ATTR_COLD;
	void st25_2(machine_config &config) ATTR_COLD;
	void st25_4(machine_config &config) ATTR_COLD;
	void st25_3(machine_config &config) ATTR_COLD;
	void st25_3_late(machine_config &config) ATTR_COLD;
	void multiclassic(machine_config &config) ATTR_COLD;

protected:
	virtual void machine_start() override ATTR_COLD;
	virtual void machine_reset() override ATTR_COLD;

private:
	u16 m_service = 0;
	bool m_service_data = true;
	bool m_service_clock = true;
	bool m_service_lower_bank = false;
	required_device<v25_device> m_maincpu;
	optional_device<pic16c57_device> m_motorcpu;
	required_region_ptr<u16> m_motorrom;
	output_finder<2> m_motor_latch;
	required_device_array<stepper_device, 3> m_reels;
	required_device<m48t58_device> m_rtc;
	required_device<okim6376_device> m_oki;
	required_device<scn2681_device> m_duart;
	required_device<rs232_port_device> m_rs232;
	required_device<hd44780_device> m_lcd;
	required_ioport m_service_port;
	required_ioport_array<2> m_service_keys;
	required_ioport m_port15;
	required_ioport m_port16;
	required_ioport m_port17;
	required_device<pwm_display_device> m_lamps;
	required_device<pwm_display_device> m_digits;
	output_finder<128> m_outputs;
	output_finder<16> m_digit_outputs;
	u8 m_motor_outputs = 0;
	u8 m_motor_status = 0;
	u8 m_motor_portb = 0;
	u8 m_motor_portc = 0;
	u8 m_reel_optics = 0;
	u32 m_coin_latch = 0;
	bool m_motor_firmware = false;
	emu_timer *m_motor_timer = nullptr;
	u8 m_board_shift = 0;
	u8 m_protection = 0;
	u64 m_output_shift = 0;
	u32 m_input_shift = 0;
	bool m_input_clock = true;

	void io_map(address_map &map) ATTR_COLD;
	void program_map_st25(address_map &map) ATTR_COLD;
	void program_map_st25_1(address_map &map) ATTR_COLD;
	void program_map_st25_3(address_map &map) ATTR_COLD;
	void coin_map(address_map &map) ATTR_COLD;
	void coin_latch_w(u8 data);
	u8 coin_sensors_r(offs_t offset);

	u8 protection_r();
	void protection_w(u8 data);
	void sound_strobe_w(u8 data);
	void p0_w(u8 data);
	static constexpr offs_t FACTORY_CODE = 0x1fee; // Timekeeper offset

	bool factory_init_pending();
	u8 service_keys_r();
	void service_data_w(int state);
	void board_data_w(int state);
	void service_clock_w(int state);
	void input_clock_w(int state);
	void service_strobe_w(u8 data);
	void loadin_w(u8 data);
	void loadout_w(u8 data);
	void lamp_w(offs_t offset, u8 data);
	void loadmot_w(u8 data);
	void motor_portc_w(u8 data);
	TIMER_CALLBACK_MEMBER(motor_status_ready);
	HD44780_PIXEL_UPDATE(lcd_pixel_update);
};


void st25_state::io_map(address_map &map)
{
	///ICC3 74HC138 inputs A13-15

	map(0x0000, 0x1fff).w(FUNC(st25_state::service_strobe_w)); // Y0 Service strobe
	map(0x2000, 0x3fff).w(FUNC(st25_state::loadout_w)); // Y1 IOS load out
	map(0x4000, 0x5fff).w(FUNC(st25_state::loadmot_w)); // Y2 IOS load mot
	map(0x6000, 0x7fff).w(FUNC(st25_state::loadin_w)); // Y3 IOS load in
	map(0x8000, 0x9fff).noprw(); // Y4 ICB1B oscillator ?
	map(0xa000, 0xbfff).w(FUNC(st25_state::sound_strobe_w)); // Y5 Sound ST
	map(0xc000, 0xdfff).rw(m_duart, FUNC(scn2681_device::read), FUNC(scn2681_device::write)); // Y6 DUART
	map(0xe000, 0xffff).noprw(); // Y7
}

void st25_state::program_map_st25(address_map &map)
{
	  // ICC4 74AS138 inputs A17-19
	  // O0 - V62C518256 mirrored 4 times
	  map(0x00000, 0x07fff).ram().mirror(0x18000);
	  // O1-O3, jumper on O1, goes to ROM module
	  map(0x20000, 0x7ffff).rom().region("module", 0x20000);
	  // O4, wrapped around
	  map(0x80000, 0x9ffff).rom().region("module", 0x00000);
	  // O5, 8KB timekeeper on ROM module mirrored
	  map(0xa0000, 0xa1fff).rw(m_rtc, FUNC(m48t58_device::read), FUNC(m48t58_device::write)).mirror(0x1e000);
	  // O6 NC
	  map(0xc0000, 0xdffff).noprw();
	  // internal to CPU
	  map(0xfc000, 0xfffff).rom().region("maskrom", 0);
}

void st25_state::program_map_st25_1(address_map &map)
{
	program_map_st25(map);
	map(0xe0000, 0xfbfff).noprw();
}

void st25_state::program_map_st25_3(address_map &map)
{
	program_map_st25(map);
	map(0xe0000, 0xfbfff).rom().region("onboard", 0);
	// Module protection. Helios accesses D4010 and the later sets D4020. The full decoding is unknown.
	map(0xd4010, 0xd4011).rw(FUNC(st25_state::protection_r), FUNC(st25_state::protection_w));
	map(0xd4020, 0xd4021).rw(FUNC(st25_state::protection_r), FUNC(st25_state::protection_w));
}

u8 st25_state::protection_r()
{
	// The startup code writes a byte, then loops until it reads the same
	// byte shifted left by one position. It only ever tests the value 99.
	return m_protection << 1;
}

void st25_state::protection_w(u8 data)
{
	m_protection = data;
}

void st25_state::sound_strobe_w(u8 data)
{
	// ICC3's active-low Y5 pulses ICE7's /ST through D209.
	m_oki->st_w(0);
	m_oki->st_w(1);
}

void st25_state::p0_w(u8 data)
{
	// Both firmwares sample PT with P05 high, then sample it again with P05 low.
	m_service_lower_bank = !BIT(data, 5);
}

bool st25_state::factory_init_pending()
{
	// The software clears the code once it has initialized the memory.
	return m_rtc->read(FACTORY_CODE) == 0xbd && m_rtc->read(FACTORY_CODE + 1) == 0x2e;
}

u8 st25_state::service_keys_r()
{
	// PT7 is the firmware's inhibit input. Keep it low during normal operation.
	constexpr u8 idle = 0x7f;
	if (BIT(m_service_port->read(), 7))
		return idle;

	// The firmware takes the keys in the first sample, then masks them
	// out of the second sample to identify keys from the other bank.
	u8 upper = m_service_keys[0]->read() & idle;
	if (factory_init_pending())
		upper &= ~0x01; // Simulate holding 4 until the memory is initialized.
	return m_service_lower_bank ? upper & m_service_keys[1]->read() : upper;
}

void st25_state::service_data_w(int state)
{
	m_service_data = state;
}

void st25_state::board_data_w(int state)
{
	m_board_shift = (m_board_shift << 1) | (state ? 1 : 0);
}

void st25_state::service_clock_w(int state)
{
	// Both TxD0 and SCK0 are inverted before reaching the service keyboard.
	if (m_service_clock && !state)
	{
		m_service = (m_service << 1) | !m_service_data;
		m_output_shift = (m_output_shift << 1) | !m_service_data;
	}
	m_service_clock = state;
}

void st25_state::input_clock_w(int state)
{
	if (m_input_clock && !state)
	{
		// LB905 connects port 11's QS' output to port 17 (drawing 120791).
		// The V25 changes TxD0 after the falling SCK0 edge, so the return
		// path through the seven 4094s sees the preceding bit. The
		// polarity at RxD0 matches the original TxD0 level.
		m_input_shift = (m_input_shift << 1) | !BIT(m_output_shift, 56);
		m_maincpu->rxd_w<0>(BIT(m_input_shift, 23));
	}
	m_input_clock = state;
}

void st25_state::loadin_w(u8 data)
{
	m_input_shift = ((m_port15->read() | m_motor_status) << 16) | (m_port16->read() << 8) | m_port17->read();
}

void st25_state::service_strobe_w(u8 data)
{
	// The data byte is shifted out before the control byte.
	m_lcd->rs_w(BIT(m_service, 0));
	// 1 NC
	m_lcd->db_w(m_service >> 8);
	m_lcd->e_w(BIT(m_service, 4));
}

void st25_state::loadout_w(u8 data)
{
	// I/O board 25.3, drawing 120791. Port 7 selects the columns on ST9G
	// for both lamp matrices. Ports 6 (ST9H) and 10 (ST9L) drive their rows.
	const u8 columns = ~u8(m_output_shift >> 16);
	const u8 rows1 = m_output_shift >> 8;
	const u8 rows2 = m_output_shift >> 40;
	m_lamps->matrix(columns, rows1 | (u16(rows2) << 8));

	// Port 7 also selects the common anodes on ST9E. Ports 8 and 9
	// drive the segment cathodes on ST9F and ST9C, respectively.
	const u8 segments1 = ~u8(m_output_shift >> 24);
	const u8 segments2 = ~u8(m_output_shift >> 32);
	m_digits->matrix_partial(0, 8, columns, segments1);
	m_digits->matrix_partial(8, 8, columns, segments2);
}

void st25_state::lamp_w(offs_t offset, u8 data)
{
	const unsigned column = offset & 7;
	const unsigned row = offset >> 6;

	// Arena drawing 120833 numbers the lamps in each column from row 8 down to row 1.
	m_outputs[(row / 8) * 64 + column * 8 + (row & 7)] = data != 0;
}

void st25_state::loadmot_w(u8 data)
{
	// LOADMOT strobes the 4094 at port 5 on the motor board.
	const u8 command = ~u8(m_output_shift);
	if (!m_motor_firmware && command != m_motor_outputs)
	{
		// The PIC returns a five-bit status on port 15.
		// Model the reset and initialization sequence used by the host.
		switch (command)
		{
		case 0xb0:
		case 0xc8:
			m_motor_status = 0;
			m_motor_timer->adjust(attotime::never);
			break;
		case 0x80:
			if (m_motor_outputs == 0xc8)
				m_motor_timer->adjust(attotime::from_msec(40));
			break;
		}
	}
	m_motor_outputs = command;
}

void st25_state::motor_portc_w(u8 data)
{
	// The PIC strobes the two external latches on RC6 and RC7.
	const u8 rising = data & ~m_motor_portc;
	if (BIT(rising, 6))
	{
		m_motor_latch[0] = m_motor_portb;
		m_reels[0]->update(bitswap<4>(m_motor_portb, 1, 2, 3, 0));
		m_reels[1]->update(bitswap<4>(m_motor_portb >> 4, 1, 2, 3, 0));
	}
	if (BIT(rising, 7))
	{
		m_motor_latch[1] = m_motor_portb;
		m_reels[2]->update(bitswap<4>(m_motor_portb, 1, 2, 3, 0));
	}
	m_motor_portc = data;
	m_motor_status = data & 0x1f;
}

TIMER_CALLBACK_MEMBER(st25_state::motor_status_ready)
{
	m_motor_status = 0x1f;
}

HD44780_PIXEL_UPDATE(st25_state::lcd_pixel_update)
{
	// The 16-character module places both eight-character controller lines side by side.
	if (line < 2 && pos < 8)
		bitmap.pix(y, (line * 8 + pos) * 6 + x) = state;
}

static INPUT_PORTS_START(st25)
	PORT_START("COIN")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_COIN1 ) PORT_CHANGED_MEMBER("nsm_bus", FUNC(nsm_bus_device::coin_inserted), 0)

	PORT_START("SERVICE")
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_CUSTOM ) PORT_READ_LINE_DEVICE_MEMBER("oki", FUNC(okim6376_device::busy_r))
	PORT_BIT( 0x47, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_CONFNAME( 0x10, 0x10, "Door Contact (TK)" )
	PORT_CONFSETTING(    0x10, "Open" )
	PORT_CONFSETTING(    0x00, "Closed" )
	// Later software decodes handshake pulses from an optional Duo hopper here.
	// It waits for the end of the handshake if the line is always high.
	PORT_CONFNAME( 0x20, 0x00, "Stand Input (STD)" )
	PORT_CONFSETTING(    0x20, "High" )
	PORT_CONFSETTING(    0x00, "Low" )
	PORT_CONFNAME( 0x80, 0x00, "Service Keyboard" )
	PORT_CONFSETTING(    0x80, "Disconnected" )
	PORT_CONFSETTING(    0x00, "Connected" )

	PORT_START("SERVICE_TOPK")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_CODE(KEYCODE_4_PAD) PORT_NAME("4")
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_CODE(KEYCODE_5_PAD) PORT_NAME("5")
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_CODE(KEYCODE_6_PAD) PORT_NAME("6")
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_CODE(KEYCODE_1_PAD) PORT_NAME("1")
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_CODE(KEYCODE_2_PAD) PORT_NAME("2")
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_CODE(KEYCODE_3_PAD) PORT_NAME("3")
	PORT_BIT( 0xc0, IP_ACTIVE_LOW, IPT_UNUSED )

	PORT_START("SERVICE_BOTK")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_CODE(KEYCODE_ASTERISK) PORT_NAME("*")
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_CODE(KEYCODE_0_PAD) PORT_NAME("0")
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_CODE(KEYCODE_ENTER_PAD) PORT_NAME("#")
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_CODE(KEYCODE_7_PAD) PORT_NAME("7")
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_CODE(KEYCODE_8_PAD) PORT_NAME("8")
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_CODE(KEYCODE_9_PAD) PORT_NAME("9")
	PORT_BIT( 0xc0, IP_ACTIVE_LOW, IPT_UNUSED )

	PORT_START("PORT15") // Motor board 25.2, drawing 119596
	PORT_BIT( 0x1f, IP_ACTIVE_HIGH, IPT_UNUSED ) // PIC16C57 return lines
	PORT_CONFNAME( 0x20, 0x20, "Port 15 Bit 5 (4H Pin 3)" )
	PORT_CONFSETTING(    0x20, "High" )
	PORT_CONFSETTING(    0x00, "Low" )
	PORT_CONFNAME( 0x40, 0x40, "Port 15 Bit 6 (4H Pin 1)" )
	PORT_CONFSETTING(    0x40, "High" )
	PORT_CONFSETTING(    0x00, "Low" )
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_UNUSED ) // R482 pull-up

	PORT_START("PORT16")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_UNUSED )
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_UNUSED )
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_UNUSED )
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_UNUSED )
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_UNUSED )
	PORT_BIT( 0x20, IP_ACTIVE_HIGH, IPT_UNUSED )
	PORT_BIT( 0x40, IP_ACTIVE_HIGH, IPT_UNUSED )
	PORT_BIT( 0x80, IP_ACTIVE_HIGH, IPT_UNUSED )

	PORT_START("PORT17")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_GAMBLE_BOOK )
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_SLOT_STOP2 )
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_SLOT_STOP1 )
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_GAMBLE_BET )
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_GAMBLE_HIGH )
	PORT_BIT( 0x20, IP_ACTIVE_HIGH, IPT_GAMBLE_LOW )
	PORT_BIT( 0x40, IP_ACTIVE_HIGH, IPT_START )
	PORT_BIT( 0x80, IP_ACTIVE_HIGH, IPT_GAMBLE_PAYOUT )
INPUT_PORTS_END

// The EMP firmware at 4a48 reads these four pins together to select the interface.
// It accepts 04, 0c, 10 and 20, and only 20 keeps the 9600 baud NSM bus.
// The physical switch arrangement and polarity are unconfirmed.
static INPUT_PORTS_START(multiclassic)
	PORT_INCLUDE(st25)

	PORT_START("EMP_E")
	PORT_BIT(0xc3, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_DIPNAME( 0x04, 0x00, "Coin Unit PE2" )
	PORT_DIPSETTING( 0x00, DEF_STR( Off ) )
	PORT_DIPSETTING( 0x04, DEF_STR( On ) )
	PORT_DIPNAME( 0x08, 0x00, "Coin Unit PE3" )
	PORT_DIPSETTING( 0x00, DEF_STR( Off ) )
	PORT_DIPSETTING( 0x08, DEF_STR( On ) )
	PORT_DIPNAME( 0x10, 0x00, "Coin Unit PE4" )
	PORT_DIPSETTING( 0x00, DEF_STR( Off ) )
	PORT_DIPSETTING( 0x10, DEF_STR( On ) )
	PORT_DIPNAME( 0x20, 0x20, "Coin Unit PE5" )
	PORT_DIPSETTING( 0x00, DEF_STR( Off ) )
	PORT_DIPSETTING( 0x20, DEF_STR( On ) )
INPUT_PORTS_END

void st25_state::machine_start()
{
	m_motor_firmware = !m_motorcpu || m_motorrom[0x07ff] != 0xffff;
	if (m_motorcpu && m_motor_firmware)
		m_motorcpu->set_config(m_motorrom[0x0fff]);

	save_item(NAME(m_service));
	save_item(NAME(m_service_data));
	save_item(NAME(m_service_clock));
	save_item(NAME(m_service_lower_bank));
	m_motor_timer = timer_alloc(FUNC(st25_state::motor_status_ready), this);
	save_item(NAME(m_motor_outputs));
	save_item(NAME(m_motor_status));
	save_item(NAME(m_motor_portb));
	save_item(NAME(m_motor_portc));
	save_item(NAME(m_reel_optics));
	save_item(NAME(m_coin_latch));
	save_item(NAME(m_board_shift));
	save_item(NAME(m_protection));
	save_item(NAME(m_output_shift));
	save_item(NAME(m_input_shift));
	save_item(NAME(m_input_clock));
}

void st25_state::machine_reset()
{
	m_service_lower_bank = false;
	m_motor_outputs = m_motor_firmware ? 0xff : 0;
	m_motor_status = 0;
	m_motor_portb = 0;
	m_motor_portc = 0;
	m_motor_latch[0] = 0;
	m_motor_latch[1] = 0;
	if (!m_motor_firmware)
		m_motorcpu->suspend(SUSPEND_REASON_DISABLE, true);
	m_motor_timer->adjust(attotime::never);

	// Also initialize NVRAM saved before the default contents included the code.
	// The code reads 0000 afterwards, and in all Timekeeper dumps.
	const u8 *const defaults = memregion("nvram") ? memregion("nvram")->base() : nullptr;
	if (defaults && defaults[FACTORY_CODE] == 0xbd && defaults[FACTORY_CODE + 1] == 0x2e
			&& m_rtc->read(FACTORY_CODE) == 0xff && m_rtc->read(FACTORY_CODE + 1) == 0xff)
	{
		m_rtc->write(FACTORY_CODE, defaults[FACTORY_CODE]);
		m_rtc->write(FACTORY_CODE + 1, defaults[FACTORY_CODE + 1]);
	}

	// Tobago can loop indefinitely while reading its history if the
	// Timekeeper has no saved history pointer. Reconstruct the empty
	// history pointer from the firmware's ring base (A130:008A).
	constexpr offs_t history_pointer = 0x13ee;
	if (!strcmp(machine().system().name, "tobago")
			&& m_rtc->read(history_pointer + 0) == 0xff
			&& m_rtc->read(history_pointer + 1) == 0xff
			&& m_rtc->read(history_pointer + 2) == 0xff
			&& m_rtc->read(history_pointer + 3) == 0xff)
	{
		m_rtc->write(history_pointer + 0, 0x8a);
		m_rtc->write(history_pointer + 1, 0x00);
		m_rtc->write(history_pointer + 2, 0x30);
		m_rtc->write(history_pointer + 3, 0xa1);
	}
}

void st25_state::st25_1(machine_config &config)
{
	V25(config, m_maincpu, 16_MHz_XTAL);
	m_maincpu->set_addrmap(AS_IO, &st25_state::io_map);
	m_maincpu->set_addrmap(AS_PROGRAM, &st25_state::program_map_st25_1);

	// P13 reads the MSM6376's /BUSY and P17 senses the service keyboard.
	m_maincpu->set_p1_input_mask(0xf8);
	m_maincpu->p1_in_cb().set_ioport("SERVICE");
	m_maincpu->p0_out_cb().set(FUNC(st25_state::p0_w));
	m_maincpu->pt_in_cb().set(FUNC(st25_state::service_keys_r));
	m_maincpu->p2_out_cb().set(m_oki, FUNC(okim6376_device::write));
	m_maincpu->txd_handler<0>().set(FUNC(st25_state::service_data_w));
	m_maincpu->txd_handler<1>().set(FUNC(st25_state::board_data_w));
	m_maincpu->sck_out_cb().set(FUNC(st25_state::service_clock_w));
	m_maincpu->rxclk_out_cb().set(FUNC(st25_state::input_clock_w));

	// Provisional 25.2 interface. The clock and reel geometry need verification.
	PIC16C57(config, m_motorcpu, 4_MHz_XTAL);
	m_motorcpu->read_a().set([this]() { return 0x0f ^ m_reel_optics; });
	m_motorcpu->read_b().set([this]() { return m_motor_outputs; });
	m_motorcpu->write_b().set([this](offs_t, u8 data, u8 mem_mask)
	{
		m_motor_portb = (m_motor_portb & ~mem_mask) | data;
	});
	m_motorcpu->write_c().set(FUNC(st25_state::motor_portc_w));
	config.set_perfect_quantum(m_motorcpu);

	// RA0–RA2 read the active-low reel index sensors. The firmware's phase
	// table drives two reels through RC6's latch and the third through RC7's.
	for (unsigned i = 0; i < m_reels.size(); ++i)
	{
		STEPPER(config, m_reels[i]);
		m_reels[i]->set_max_steps(96);
		m_reels[i]->set_start_index(0);
		m_reels[i]->set_end_index(6);
		m_reels[i]->set_index_pattern(0);
		m_reels[i]->set_init_phase(0);
		m_reels[i]->optic_handler().set([this, i](int state)
		{
			m_reel_optics = (m_reel_optics & ~(1U << i)) | (unsigned(state) << i);
		});
	}

	nsm_bus_device &nsm_bus(NSM_BUS(config, "nsm_bus", 0));
	m_maincpu->txd_handler<1>().append(nsm_bus, FUNC(nsm_bus_device::rx_w));
	nsm_bus.tx_handler().set(m_maincpu, FUNC(v25_device::rxd_w<1>));

	PWM_DISPLAY(config, m_lamps).set_size(8, 16);
	m_lamps->output_x().set(FUNC(st25_state::lamp_w));
	PWM_DISPLAY(config, m_digits).set_size(16, 8);
	m_digits->set_segmask(0xffff, 0xff);
	m_digits->output_digit().set([this](offs_t offset, u64 data) { m_digit_outputs[offset] = data; });

	RS232_PORT(config, m_rs232); // NSM DATAprint

	M48T58(config, m_rtc, 0); // ST M48T18-150PC1

	SCN2681(config, m_duart, 3.6864_MHz_XTAL); // Philips SCC2692AC1N28
	// Serial A: Card Reader
	// Serial B: Duo

	// Service (1x16 character LCD)
	screen_device &screen(SCREEN(config, "screen").set_lcd());
	screen.set_refresh_hz(50);
	screen.set_vblank_time(ATTOSECONDS_IN_USEC(2500));
	screen.set_screen_update(m_lcd, FUNC(hd44780_device::screen_update));
	screen.set_size(6*16, 8*1);
	screen.set_visarea_full();
	screen.set_palette("palette");

	PALETTE(config, "palette", palette_device::MONOCHROME_INVERTED);

	HD44780(config, m_lcd, 270'000);
	m_lcd->set_lcd_size(2, 8);
	m_lcd->set_pixel_update_cb(FUNC(st25_state::lcd_pixel_update));

	config.set_default_layout(layout_st25);

	// Sound hardware
	SPEAKER(config, "mono").front_center();
	OKIM6376(config, m_oki, 64000).add_route(ALL_OUTPUTS, "mono", 0.8); // clock adjustable by a glued pot
}

void st25_state::st25_1_early(machine_config &config)
{
	st25_1(config);
	subdevice<nsm_bus_device>("nsm_bus")->use_early_payout();
}

void st25_state::st25_1_late(machine_config &config)
{
	st25_1(config);
	subdevice<nsm_bus_device>("nsm_bus")->use_late_peripherals();
}

void st25_state::st25_2(machine_config &config)
{
	st25_1_late(config);

	// ATMEGA8515 on the ROM module
}

void st25_state::st25_3(machine_config &config)
{
	st25_2(config);
	m_maincpu->set_addrmap(AS_PROGRAM, &st25_state::program_map_st25_3);
	// extra onboard region
}

void st25_state::st25_3_late(machine_config &config)
{
	st25_3(config);
	subdevice<nsm_bus_device>("nsm_bus")->use_reset_announcement();
}

void st25_state::multiclassic(machine_config &config)
{
	st25_3(config);

	// The EMP sets BAUD to 15 at 218d. Assuming internal SCI clocking,
	// 9,600 baud requires a 4.9152 MHz system clock, a quarter of the crystal frequency.
	// The exact part is unconfirmed, it was chosen to match the RAM and EEPROM the firmware uses.
	tms370c256a_device &coin(TMS370C256A(config, "coin", 19.6608_MHz_XTAL));
	coin.set_addrmap(AS_PROGRAM, &st25_state::coin_map);
	auto &bus = *subdevice<nsm_bus_device>("nsm_bus");
	bus.use_coin_firmware();
	m_maincpu->txd_handler<1>().append(coin, FUNC(tms370_device::rxd_w));
	coin.txd_handler().set(bus, FUNC(nsm_bus_device::coin_txd));
	coin.port_e_in().set_ioport("EMP_E");
	coin.spi_tx().set(FUNC(st25_state::coin_latch_w));
	coin.adc_in().set(FUNC(st25_state::coin_sensors_r));
	coin.int1_in().set_constant(1); // The EMP waits for this line before it tests the coin path. Possibly a supply monitor.
}

void st25_state::coin_latch_w(u8 data)
{
	// Four chained output registers. The routine at 2e19 always sends all of them.
	m_coin_latch = (m_coin_latch << 8) | data;
}

u8 st25_state::coin_sensors_r(offs_t offset)
{
	// Idle levels chosen from the limits in the EMP self-test, no coin is simulated.
	// Channel 7 detects a coin on a string ("Fadenalarm"), 6d22 accepts 33 to 42.
	if (offset == 7)
		return 0x3b;

	// The other channels read light barriers. The test at 3f28 turns their
	// light sources off with these two bits and expects less than 2.
	return (BIT(m_coin_latch, 8, 2) == 3) ? 0x00 : 0xc0;
}

void st25_state::coin_map(address_map &map)
{
	// Address decoding is provisional.
	map(0x1020, 0x102f).ram();
	map(0x10c0, 0x10ff).ram();
	map(0x2000, 0xffff).rom().region("coin", 0x2000);
}

void st25_state::st25_4(machine_config &config)
{
	st25_3(config);
	config.device_remove("motor25_2");

	// Clock and pin assignments inferred from firmware, pending PCB verification.
	pic16c65b_device &motor(PIC16C65B(config, "motor25_4", 4_MHz_XTAL));
	// RA4 low at reset selects the standalone test loop at 0x720.
	motor.read_a().set_constant(0x10);
	motor.read_c().set([this]() { return m_motor_outputs; });
	motor.read_e().set([this]() { return 0x07 ^ m_reel_optics; });
	motor.write_a().set([this](u8 data) { m_motor_status = data & 0x1f; });
	motor.write_d().set([this](u8 data)
	{
		m_motor_latch[0] = data;
		m_reels[0]->update(bitswap<4>(data, 1, 2, 3, 0));
		m_reels[1]->update(bitswap<4>(data >> 4, 1, 2, 3, 0));
	});
	motor.write_b().set([this](u8 data)
	{
		m_motor_latch[1] = data;
		m_reels[2]->update(bitswap<4>(data, 1, 2, 3, 0));
	});
	config.set_perfect_quantum("motor25_4");
}

// The board revision used by each set remains to be verified.
#define ST25_MOTOR_ROMS \
	ROM_DEFAULT_BIOS("motor25_2") \
	ROM_SYSTEM_BIOS(0, "none", "No motor controller") \
	ROM_SYSTEM_BIOS(1, "motor25_2", "Motor controller 25.2") \
	ROM_SYSTEM_BIOS(2, "motor25_4", "Motor controller 25.4 (firmware only)") \
	ROM_REGION16_LE(0x2000, "motor25_2", ROMREGION_ERASEFF) \
	ROMX_LOAD("nsm_motorsteuerung_25.2_120366_17.09.1996_microchip-pic16c57.bin", 0x0000, 0x2000, CRC(24d15ad1) SHA1(82580e58c9622c41753f787c33f1c0404e47d3cf), ROM_BIOS(1)) \
	ROM_REGION16_LE(0x4016, "motor25_4", 0) \
	ROMX_LOAD("nsm_motorsteuerung_25.4_121937_18.05.1999_microchip-pic16c65b.bin", 0x0000, 0x4016, CRC(285aca0b) SHA1(14dc294f3c6e22ea3da13dab2e34178dc23b66bd), ROM_BIOS(2))

// No Timekeeper dump. Offsets 1FEE and 1FF0 hold the code 11965 (2EBD), which allows
// the factory initialization.
#define ST25_BLANK_TIMEKEEPER \
	ROM_REGION(0x2000, "nvram", ROMREGION_ERASEFF) \
	ROM_FILL(0x1fee, 1, 0xbd) \
	ROM_FILL(0x1fef, 1, 0x2e) \
	ROM_FILL(0x1ff0, 1, 0xbd) \
	ROM_FILL(0x1ff1, 1, 0x2e)

ROM_START(alphar)
	ST25_MOTOR_ROMS

	ROM_REGION(0x4000, "maskrom", 0)
	ROM_LOAD("d70322.icc2", 0x0000, 0x4000, CRC(a3be4fee) SHA1(3e19009d90f71ab21d927cdd31dc60dda652e045))

	ROM_REGION(0x80000, "module", ROMREGION_ERASEFF)
	ROM_LOAD("w27e40.ic2", 0x00000, 0x80000, CRC(3cba9ebe) SHA1(f49a00e0d6f6e34e7fa24bc4339e51c6834bba67))

	ST25_BLANK_TIMEKEEPER

	ROM_REGION(0x200000, "oki", ROMREGION_ERASEFF)
	ROM_LOAD("w27e40.ic1",   0x00000, 0x80000, CRC(f893b557) SHA1(194135c0cbcb270ebeb297c2f2e26e6101b44daf))
	ROM_RELOAD(0x100000, 0x80000)

	ROM_REGION(0x20000, "onboard", ROMREGION_ERASEFF)
	ROM_LOAD("ste25.3_09.06.01.ice3", 0x00000, 0x10000, CRC(9518b025) SHA1(e7a1928e17d70e0fd04e45e3a125967c55e9b813))
	ROM_RELOAD(0x10000, 0x10000)
ROM_END

ROM_START(amarillo)
	ST25_MOTOR_ROMS

	ROM_REGION(0x4000, "maskrom", 0)
	ROM_LOAD("d70322.icc2", 0x0000, 0x4000, CRC(a3be4fee) SHA1(3e19009d90f71ab21d927cdd31dc60dda652e045))

	ROM_REGION(0x80000, "module", ROMREGION_ERASEFF)
	ROM_LOAD("27c040.ic2", 0x00000, 0x80000, CRC(b5058562) SHA1(c96ca309ca8214dcaeeef41ac29e8c325c08a9d9))

	ST25_BLANK_TIMEKEEPER

	ROM_REGION(0x200000, "oki", ROMREGION_ERASEFF)
	ROM_LOAD("27c040.ic1", 0x00000, 0x80000, CRC(2114485c) SHA1(ee0bb436367e87bacfe703d0a8ee98c5362e0014))
	ROM_RELOAD(0x100000, 0x80000)
	ROM_LOAD("27c4001_snd", 0x80000, 0x80000, CRC(2ccf9464) SHA1(02b16fe7465ad28ce96f38390fafbceafca2d23c))
	ROM_RELOAD(0x180000, 0x80000)

	ROM_REGION(0x20000, "onboard", ROMREGION_ERASEFF)
	ROM_LOAD("ste25.3_09.06.01.ice3", 0x00000, 0x10000, CRC(9518b025) SHA1(e7a1928e17d70e0fd04e45e3a125967c55e9b813))
	ROM_RELOAD(0x10000, 0x10000)
ROM_END

ROM_START(arenau)
	ST25_MOTOR_ROMS

	ROM_REGION(0x4000, "maskrom", 0)
	ROM_LOAD("d70322.icc2", 0x0000, 0x4000, CRC(a3be4fee) SHA1(3e19009d90f71ab21d927cdd31dc60dda652e045))

	ROM_REGION(0x80000, "module", ROMREGION_ERASEFF)
	ROM_LOAD("27c2001.ic2", 0x00000, 0x40000, CRC(2348e6c3) SHA1(7708a2ffc3b5154bd1793fb7332e26125cdc9696))
	ROM_RELOAD(0x40000, 0x40000)

	ST25_BLANK_TIMEKEEPER

	ROM_REGION(0x200000, "oki", ROMREGION_ERASEFF)
	ROM_LOAD("27c4001.ic1", 0x00000, 0x80000, CRC(93cdf476) SHA1(5b80e76bd04056ff53c7e11cfc5364cea30e4aed))
	ROM_RELOAD(0x100000, 0x80000)
ROM_END

ROM_START(avanti)
	ST25_MOTOR_ROMS

	ROM_REGION(0x4000, "maskrom", 0)
	ROM_LOAD("d70322.icc2", 0x0000, 0x4000, CRC(a3be4fee) SHA1(3e19009d90f71ab21d927cdd31dc60dda652e045))

	ROM_REGION(0x80000, "module", ROMREGION_ERASEFF)
	ROM_LOAD("avantie_w27e040.ic2", 0x00000, 0x80000, CRC(14278f3a) SHA1(82a8a5e35e0eee8f4dbcb0e7b6491528c6444fad))

	ST25_BLANK_TIMEKEEPER

	ROM_REGION(0x200000, "oki", ROMREGION_ERASEFF)
	ROM_LOAD("avantie_w27e040.ic1", 0x00000, 0x80000, CRC(47defe53) SHA1(65c246e9051fa1b0f9a855331d55282c6b4ccbc0))
	ROM_RELOAD(0x100000, 0x80000)

	ROM_REGION(0x20000, "onboard", ROMREGION_ERASEFF)
	ROM_LOAD("ste25.3_09.06.01.ice3", 0x00000, 0x10000, CRC(9518b025) SHA1(e7a1928e17d70e0fd04e45e3a125967c55e9b813))
	ROM_RELOAD(0x10000, 0x10000)
ROM_END

ROM_START(ballermn)
	ST25_MOTOR_ROMS

	ROM_REGION(0x4000, "maskrom", 0)
	ROM_LOAD("d70322.icc2", 0x0000, 0x4000, CRC(a3be4fee) SHA1(3e19009d90f71ab21d927cdd31dc60dda652e045))

	ROM_REGION(0x80000, "module", ROMREGION_ERASEFF)
	ROM_LOAD("27c2001.ic2", 0x00000, 0x40000, CRC(a20915f1) SHA1(cd7e1339bc635a8e16381858b93fe28f04fa725d))
	ROM_RELOAD(0x40000, 0x40000)

	ST25_BLANK_TIMEKEEPER

	ROM_REGION(0x200000, "oki", ROMREGION_ERASEFF)
	ROM_LOAD("27c4001.ic1", 0x00000, 0x80000, CRC(1dd6fee1) SHA1(bdd0e478069f822d2b940aa449ec61e9f07d4b3b))
	ROM_RELOAD(0x100000, 0x80000)
ROM_END

ROM_START(bgaction)
	ST25_MOTOR_ROMS

	ROM_REGION(0x4000, "maskrom", 0)
	ROM_LOAD("d70322.icc2", 0x0000, 0x4000, CRC(a3be4fee) SHA1(3e19009d90f71ab21d927cdd31dc60dda652e045))

	ROM_REGION(0x80000, "module", ROMREGION_ERASEFF)
	ROM_LOAD("27c020a.ic2", 0x00000, 0x80000, CRC(177e3fee) SHA1(a4ca38dfdf79eb3524381ea3b6fa7700ad24a966))

	ROM_REGION(0x2000, "nvram", 0)
	ROM_LOAD("m48t18.ic3", 0x00000, 0x2000, CRC(5b1e8172) SHA1(3ee9dfcba8fea095b6e003ba20bbc57fbeb5359e))

	ROM_REGION(0x200000, "oki", ROMREGION_ERASEFF)
	ROM_LOAD("27c040.ic1",   0x00000, 0x80000, CRC(8c708e53) SHA1(ef91a5a21ba69ad2870f7201bb4d90b4bc94c4ec))
	ROM_RELOAD(0x100000, 0x80000)
ROM_END

ROM_START(bigkick)
	ST25_MOTOR_ROMS

	ROM_REGION(0x04000, "maskrom", 0)
	ROM_LOAD("d70322.icc2", 0x00000, 0x04000, CRC(a3be4fee) SHA1(3e19009d90f71ab21d927cdd31dc60dda652e045))

	ROM_REGION(0x80000, "module", ROMREGION_ERASEFF)
	ROM_LOAD("w27e040_big_kick_st25.ic2", 0x00000, 0x80000, CRC(7277e039) SHA1(67e17c675aa68b3e828027c12ea7f51a6ead9549))

	ST25_BLANK_TIMEKEEPER

	ROM_REGION(0x200000, "oki", ROMREGION_ERASEFF)
	ROM_LOAD("w27e040_big_kick_st25.ic1", 0x00000, 0x80000, CRC(fa752fed) SHA1(5da6f37ebe0095fc74a1c54df86bb3ca492e92f4))
	ROM_RELOAD(0x100000, 0x80000)

	ROM_REGION(0x20000, "onboard", ROMREGION_ERASEFF)
	ROM_LOAD("ste25.3_09.06.01.ice3", 0x00000, 0x10000, CRC(9518b025) SHA1(e7a1928e17d70e0fd04e45e3a125967c55e9b813))
	ROM_RELOAD(0x10000, 0x10000)
ROM_END

ROM_START(blizzard)
	ST25_MOTOR_ROMS

	ROM_REGION(0x4000, "maskrom", 0)
	ROM_LOAD("d70322.icc2", 0x0000, 0x4000, CRC(a3be4fee) SHA1(3e19009d90f71ab21d927cdd31dc60dda652e045))

	ROM_REGION(0x80000, "module", ROMREGION_ERASEFF)
	ROM_LOAD("tms27c020dip32_blizzard_pgm_119438_170296.ic2", 0x00000, 0x40000, CRC(7ff91608) SHA1(988335313141ca63d06abab6fd2542b167c5c04a))
	ROM_RELOAD(0x40000, 0x40000)

	ROM_REGION(0x200000, "oki", ROMREGION_ERASEFF)
	ROM_LOAD("tms27c020dip32_blizzard_snd_118999_090595.ic1", 0x00000, 0x80000, CRC(4a609ee5) SHA1(a65aa3cb57f36c56d19cbc1116541dc4a320c6bc))
	ROM_RELOAD(0x100000, 0x80000)
ROM_END

ROM_START(boosters)
	ST25_MOTOR_ROMS

	ROM_REGION(0x04000, "maskrom", 0)
	ROM_LOAD("d70322.icc2", 0x00000, 0x04000, CRC(a3be4fee) SHA1(3e19009d90f71ab21d927cdd31dc60dda652e045))

	ROM_REGION(0x80000, "module", ROMREGION_ERASEFF)
	ROM_LOAD("w27e040_booster_speed_st25.ic2", 0x00000, 0x80000, CRC(9d86d9b9) SHA1(32c6845210807549bf7808b8815a0ac98f2b203a))

	ROM_REGION(0x02000, "nvram", 0)
	ROM_LOAD("m48t18_100pc1_zlk_ok_2033_2.ic3", 0x00000, 0x02000, CRC(e8135250) SHA1(00e4f427911c29ffd478eef57c6db43ecda40eb2))

	ROM_REGION(0x200000, "oki", ROMREGION_ERASEFF)
	ROM_LOAD("w27e040_booster_speed_st25.ic1", 0x00000, 0x80000, CRC(11c8eead) SHA1(2bac833eb0d894fa54c01311b7dbf35b16e1f984))
	ROM_RELOAD(0x100000, 0x80000)
	ROM_LOAD("lowen_165126_14.08.02.icf5", 0x80000, 0x80000, NO_DUMP )
	ROM_RELOAD(0x180000, 0x80000)

	ROM_REGION(0x20000, "onboard", ROMREGION_ERASEFF)
	ROM_LOAD("ste25.3_09.06.01.ice3", 0x00000, 0x10000, CRC(9518b025) SHA1(e7a1928e17d70e0fd04e45e3a125967c55e9b813))
	ROM_RELOAD(0x10000, 0x10000)
ROM_END

ROM_START(cashcas)
	ST25_MOTOR_ROMS

	ROM_REGION(0x04000, "maskrom", 0)
	ROM_LOAD("d70322.icc2", 0x00000, 0x04000, CRC(a3be4fee) SHA1(3e19009d90f71ab21d927cdd31dc60dda652e045))

	ROM_REGION(0x80000, "module", ROMREGION_ERASEFF)
	ROM_LOAD("122687.ic2", 0x00000, 0x40000, CRC(5876c615) SHA1(f63cbd79fd2d77856dc3a629d6ae220b39a172c4))
	ROM_RELOAD(0x40000, 0x40000)

	ROM_REGION(0x02000, "nvram", ROMREGION_ERASE00)
	ROM_LOAD("cash casino_2033.bin", 0x00000, 0x01ff8, CRC(f2c3e8c9) SHA1(c468cb9ec01a75dd671109b85f155a01d93f7f0e)) // Dump omits the eight RTC registers

	ROM_REGION(0x200000, "oki", ROMREGION_ERASEFF)
	ROM_LOAD("121508.ic1", 0x00000, 0x80000, CRC(99ede17c) SHA1(aa9967eea025da56c0796ff7203230b480f484e4))
	ROM_RELOAD(0x100000, 0x80000)
ROM_END

ROM_START(cttower)
	ST25_MOTOR_ROMS

	ROM_REGION(0x04000, "maskrom", 0)
	ROM_LOAD("d70322.icc2", 0x00000, 0x04000, CRC(a3be4fee) SHA1(3e19009d90f71ab21d927cdd31dc60dda652e045))

	ROM_REGION(0x80000, "module", ROMREGION_ERASEFF)
	ROM_LOAD("panther_city_tower.ic2", 0x00000, 0x80000, CRC(454f200b) SHA1(087ca6b34fc7b5d14fc9ab3f32dc46254acb54a9))

	ST25_BLANK_TIMEKEEPER

	ROM_REGION(0x200000, "oki", ROMREGION_ERASEFF)
	ROM_LOAD("panther_city_tower_musik.ic1", 0x00000, 0x80000, CRC(0dcf91a7) SHA1(2e29b55c83bfd649dd92c087eeaa887676755e9f))
	ROM_RELOAD(0x100000, 0x80000)
	ROM_LOAD("m27c2001dip32_city_tower_0705.icf5", 0x80000, 0x40000, CRC(e4fbff9c) SHA1(f2081d43051e05ddc54879cf4080746eb8fa43f8))
	ROM_RELOAD(0xc0000, 0x40000)
	ROM_RELOAD(0x180000, 0x40000)
	ROM_RELOAD(0x1c0000, 0x40000)
ROM_END

ROM_START(colossos)
	ST25_MOTOR_ROMS

	ROM_REGION(0x04000, "maskrom", 0)
	ROM_LOAD("d70322.icc2", 0x00000, 0x04000, CRC(a3be4fee) SHA1(3e19009d90f71ab21d927cdd31dc60dda652e045))

	ROM_REGION(0x80000, "module", ROMREGION_ERASEFF)
	ROM_LOAD("w27c40.ic2", 0x00000, 0x80000, CRC(724d0d1e) SHA1(f8f1d78e101757afddbbe47b14c0c17ee77e800e))

	ST25_BLANK_TIMEKEEPER

	ROM_REGION(0x200000, "oki", ROMREGION_ERASEFF)
	ROM_LOAD("w27c40.ic1", 0x00000, 0x80000, CRC(11c8eead) SHA1(2bac833eb0d894fa54c01311b7dbf35b16e1f984))
	ROM_RELOAD(0x100000, 0x80000)

	ROM_REGION(0x20000, "onboard", ROMREGION_ERASEFF)
	ROM_LOAD("ste25.3_09.06.01.ice3", 0x00000, 0x10000, CRC(9518b025) SHA1(e7a1928e17d70e0fd04e45e3a125967c55e9b813))
	ROM_RELOAD(0x10000, 0x10000)
ROM_END

ROM_START(galaktca)
	ST25_MOTOR_ROMS

	ROM_REGION(0x04000, "maskrom", 0)
	ROM_LOAD("d70322.icc2", 0x00000, 0x04000, CRC(a3be4fee) SHA1(3e19009d90f71ab21d927cdd31dc60dda652e045))

	ROM_REGION(0x80000, "module", ROMREGION_ERASEFF)
	ROM_LOAD("galaktica_124460.ic2_w27e040_12.ic2", 0x00000, 0x80000, CRC(a99c6250) SHA1(a9129eeec99c630b0a3e6355deedb86a1ae5062c))

	ST25_BLANK_TIMEKEEPER

	ROM_REGION(0x200000, "oki", ROMREGION_ERASEFF)
	ROM_LOAD("galaktica_124461.ic1_w27e040_12.ic1", 0x00000, 0x80000, CRC(0e8acf71) SHA1(184472d62e094a724cd21954459e872f8d1b30c8))
	ROM_RELOAD(0x100000, 0x80000)

	ROM_REGION(0x20000, "onboard", ROMREGION_ERASEFF)
	ROM_LOAD("ste25.3_09.06.01.ice3", 0x00000, 0x10000, CRC(9518b025) SHA1(e7a1928e17d70e0fd04e45e3a125967c55e9b813))
	ROM_RELOAD(0x10000, 0x10000)
ROM_END

ROM_START(jamaica)
	ST25_MOTOR_ROMS

	ROM_REGION(0x04000, "maskrom", 0)
	ROM_LOAD("d70322.icc2", 0x00000, 0x04000, CRC(a3be4fee) SHA1(3e19009d90f71ab21d927cdd31dc60dda652e045))

	ROM_REGION(0x80000, "module", ROMREGION_ERASEFF)
	ROM_LOAD("panther_jamaica.ic2", 0x00000, 0x80000, CRC(a7119368) SHA1(e50174bd7bb2ba00ab9fda3995007d60f0811242))

	ST25_BLANK_TIMEKEEPER

	ROM_REGION(0x200000, "oki", ROMREGION_ERASEFF)
	ROM_LOAD("panther_jamaica_musik.ic1", 0x00000, 0x80000, CRC(7dee50d4) SHA1(1d96ee159b07db84c4f0373f5df4df648ecef786))
	ROM_RELOAD(0x100000, 0x80000)
ROM_END

ROM_START(macaor)
	ST25_MOTOR_ROMS

	ROM_REGION(0x04000, "maskrom", 0)
	ROM_LOAD("d70322.icc2", 0x00000, 0x04000, CRC(a3be4fee) SHA1(3e19009d90f71ab21d927cdd31dc60dda652e045))

	ROM_REGION(0x80000, "module", ROMREGION_ERASEFF)
	ROM_LOAD("123742.ic2", 0x00000, 0x80000, CRC(3eeb68c3) SHA1(09f606988608dc89b1714347145b5b01352aa144))

	ST25_BLANK_TIMEKEEPER

	ROM_REGION(0x200000, "oki", ROMREGION_ERASEFF)
	ROM_LOAD("123623.ic1", 0x00000, 0x80000, CRC(dccc242f) SHA1(9c0df10dc0028286a02dada673fa56bd6f137f67))
	ROM_RELOAD(0x100000, 0x80000)

	ROM_REGION(0x20000, "onboard", ROMREGION_ERASEFF)
	ROM_LOAD("ste25.3_09.06.01.ice3", 0x00000, 0x10000, CRC(9518b025) SHA1(e7a1928e17d70e0fd04e45e3a125967c55e9b813))
	ROM_RELOAD(0x10000, 0x10000)
ROM_END

ROM_START(majesto)
	ST25_MOTOR_ROMS

	ROM_REGION(0x04000, "maskrom", 0)
	ROM_LOAD("d70322.icc2", 0x00000, 0x04000, CRC(a3be4fee) SHA1(3e19009d90f71ab21d927cdd31dc60dda652e045))

	ROM_REGION(0x80000, "module", ROMREGION_ERASEFF)
	ROM_LOAD("majesto_m27c2001_st2_122559_28.09.02.ic2", 0x00000, 0x40000, CRC(e08a308c) SHA1(7e015508949e32fd86334ae0e95baf11ca5e26b2))
	ROM_RELOAD(0x40000, 0x40000)

	ROM_REGION(0x02000, "nvram", 0)
	ROM_LOAD("majesto_2033_m48t18.ic3", 0x00000, 0x02000, CRC(3e7d6bf6) SHA1(0863371517a4acb6744fa2ed98b01a675c008b9b))

	ROM_REGION(0x200000, "oki", ROMREGION_ERASEFF)
	ROM_LOAD("majesto_st1_m27c4001_121308_17.09.98_euro.ic1", 0x00000, 0x80000, CRC(59033ced) SHA1(39b0821dc2b347677f2803ba1a2c570231f89102))
	ROM_RELOAD(0x100000, 0x80000)
ROM_END

ROM_START(matrixx)
	ST25_MOTOR_ROMS

	ROM_REGION(0x4000, "maskrom", 0)
	ROM_LOAD("d70322.icc2", 0x0000, 0x4000, CRC(a3be4fee) SHA1(3e19009d90f71ab21d927cdd31dc60dda652e045))

	ROM_REGION(0x80000, "module", ROMREGION_ERASEFF)
	ROM_LOAD("winbondw27e040_12.ic2", 0x00000, 0x80000, CRC(6def28eb) SHA1(baab03b436277185aee806aff5f9d804a5bc4664))

	ROM_REGION(0x02000, "nvram", 0)
	ROM_LOAD("tk_m48t18_100pc1.ic3", 0x00000, 0x02000, CRC(675c3ac6) SHA1(11c97bf008b588ec415eeba830fdfabf8d0ce580))

	ROM_REGION(0x200000, "oki", ROMREGION_ERASEFF)
	ROM_LOAD("winbondw27e040_12.ic1", 0x00000, 0x80000, CRC(11c8eead) SHA1(2bac833eb0d894fa54c01311b7dbf35b16e1f984))
	ROM_RELOAD(0x100000, 0x80000)
	ROM_LOAD("winbondw27e040_12_sound_10_08_02", 0x80000, 0x80000, CRC(2ccf9464) SHA1(02b16fe7465ad28ce96f38390fafbceafca2d23c))
	ROM_RELOAD(0x180000, 0x80000)

	ROM_REGION(0x20000, "onboard", ROMREGION_ERASEFF)
	ROM_LOAD("ste25.3_09.06.01.ice3", 0x00000, 0x10000, CRC(9518b025) SHA1(e7a1928e17d70e0fd04e45e3a125967c55e9b813))
	ROM_RELOAD(0x10000, 0x10000)
ROM_END

ROM_START(mtclssic)
	ST25_MOTOR_ROMS

	ROM_REGION(0x20000, "coin", 0) // coin unit
	ROM_LOAD("w29ee011__191_043_v5.05_10.05.04__emp_nsm_euro", 0x00000, 0x20000, CRC(079de5e5) SHA1(7f634769a5d9f56d6dae7a66e21b155b21787c36))

	ROM_REGION(0x04000, "maskrom", 0)
	ROM_LOAD("d70322.icc2", 0x00000, 0x04000, CRC(a3be4fee) SHA1(3e19009d90f71ab21d927cdd31dc60dda652e045))

	ROM_REGION(0x80000, "module", ROMREGION_ERASEFF)
	ROM_LOAD("w27e040_tsop32_123986_15.09.2004.ic2", 0x00000, 0x80000, CRC(123e9290) SHA1(c252640ae166fba6b8b76474f3ad2162c0521e87))

	ROM_REGION(0x02000, "nvram", 0)
	ROM_LOAD("m48t18_100pc1_l.ic3", 0x00000, 0x02000, CRC(5814553f) SHA1(7bcfe719f6305a19c0db3b95ab13c81a773b2a46))

	ROM_REGION(0x200000, "oki", ROMREGION_ERASEFF)
	ROM_LOAD("w27e040_tsop32_123774_02.07.2004.ic1", 0x00000, 0x80000, CRC(80d754c3) SHA1(b30d18a89d1e9d3dc54687d6a355a3a3d0957c5c))
	ROM_RELOAD(0x100000, 0x80000)
	ROM_LOAD("w27e040_tsop32_123775_02.07.2004_back_panel.icf5", 0x80000, 0x80000, CRC(633d0f1e) SHA1(1ba518c5fb7367bf2a43b079a8f8b8db5c6fc5af))
	ROM_RELOAD(0x180000, 0x80000)

	ROM_REGION(0x20000, "onboard", ROMREGION_ERASEFF)
	ROM_LOAD("ste25.3_09.06.01.ice3", 0x00000, 0x10000, CRC(9518b025) SHA1(e7a1928e17d70e0fd04e45e3a125967c55e9b813))
	ROM_RELOAD(0x10000, 0x10000)
ROM_END

ROM_START(purpurr)
	ST25_MOTOR_ROMS

	ROM_REGION(0x4000, "maskrom", 0)
	ROM_LOAD("d70322.icc2", 0x0000, 0x4000, CRC(a3be4fee) SHA1(3e19009d90f71ab21d927cdd31dc60dda652e045))

	ROM_REGION(0x80000, "module", ROMREGION_ERASEFF)
	ROM_LOAD("pur_pur_royal_2804_w27e020.ic2", 0x00000, 0x40000, CRC(f7058b6a) SHA1(ad307de9dc979e6c21237b893bb186fc75533b60))
	ROM_RELOAD(0x40000, 0x40000)

	ST25_BLANK_TIMEKEEPER

	ROM_REGION(0x200000, "oki", ROMREGION_ERASEFF)
	ROM_LOAD("pur_pur_royal_musik_m27c4001.ic1", 0x00000, 0x80000, CRC(5d7f46d1) SHA1(5fe866c2fc13c8b8a1bd0e14f81a0f7fc3fd0c82))
	ROM_RELOAD(0x100000, 0x80000)
ROM_END

ROM_START(robin)
	ST25_MOTOR_ROMS

	ROM_REGION(0x04000, "maskrom", 0)
	ROM_LOAD("d70322.icc2", 0x00000, 0x04000, CRC(a3be4fee) SHA1(3e19009d90f71ab21d927cdd31dc60dda652e045))

	ROM_REGION(0x80000, "module", ROMREGION_ERASEFF)
	ROM_LOAD("m27c2001_panther_robin_1705.ic2", 0x00000, 0x40000, CRC(1e465f8d) SHA1(63cd069c867c54f24af893ec2d6ad36016b7e179))
	ROM_RELOAD(0x40000, 0x40000)

	ST25_BLANK_TIMEKEEPER

	ROM_REGION(0x200000, "oki", ROMREGION_ERASEFF)
	ROM_LOAD("m27c4001_panther_robin_musik.ic1", 0x00000, 0x80000, CRC(0dcf91a7) SHA1(2e29b55c83bfd649dd92c087eeaa887676755e9f))
	ROM_RELOAD(0x100000, 0x80000)
ROM_END

ROM_START(stakeoff)
	ST25_MOTOR_ROMS

	ROM_REGION(0x4000, "maskrom", 0)
	ROM_LOAD("d70322.icc2", 0x0000, 0x4000, CRC(a3be4fee) SHA1(3e19009d90f71ab21d927cdd31dc60dda652e045))

	ROM_REGION(0x80000, "module", ROMREGION_ERASEFF)
	ROM_LOAD("27c020a.ic2", 0x00000, 0x40000, CRC(b1553dc1) SHA1(d04d1e0d7cf553588d6abf2f5c95e0d8a761f8b6))
	ROM_RELOAD(0x40000, 0x40000)

	ROM_REGION(0x02000, "nvram", 0)
	ROM_LOAD("super_take_off_e_m48t18_100pc1.ic3", 0x00000, 0x02000, CRC(0091ed01) SHA1(3de7a61b145b50255b8374a537c31de505ede370))

	ROM_REGION(0x200000, "oki", ROMREGION_ERASEFF)
	ROM_LOAD("27c040.ic1",   0x00000, 0x80000, CRC(d9592e5e) SHA1(5de917a1c584a39a85e6f356d25924a65eaddf89))
	ROM_RELOAD(0x100000, 0x80000)
ROM_END

ROM_START(spasch)
	ST25_MOTOR_ROMS

	ROM_REGION(0x4000, "maskrom", 0)
	ROM_LOAD("d70322.icc2", 0x0000, 0x4000, CRC(a3be4fee) SHA1(3e19009d90f71ab21d927cdd31dc60dda652e045))

	ROM_REGION(0x80000, "module", ROMREGION_ERASEFF)
	ROM_LOAD("124253.ic2", 0x00000, 0x80000, CRC(fe23b37a) SHA1(9d461b01d05c6e71e3d32800a429ad3f733d7274))

	ST25_BLANK_TIMEKEEPER

	ROM_REGION(0x200000, "oki", ROMREGION_ERASEFF)
	ROM_LOAD("124254.ic1",   0x00000, 0x80000, CRC(f893b557) SHA1(194135c0cbcb270ebeb297c2f2e26e6101b44daf))
	ROM_RELOAD(0x100000, 0x80000)

	ROM_REGION(0x20000, "onboard", ROMREGION_ERASEFF)
	ROM_LOAD("ste25.3_09.06.01.ice3", 0x00000, 0x10000, CRC(9518b025) SHA1(e7a1928e17d70e0fd04e45e3a125967c55e9b813))
	ROM_RELOAD(0x10000, 0x10000)
ROM_END

ROM_START(tango)
	ST25_MOTOR_ROMS

	ROM_REGION(0x04000, "maskrom", 0)
	ROM_LOAD("d70322.icc2", 0x00000, 0x04000, CRC(a3be4fee) SHA1(3e19009d90f71ab21d927cdd31dc60dda652e045))

	ROM_REGION(0x80000, "module", ROMREGION_ERASEFF)
	ROM_LOAD("am27c020_nsm_tango.ic2", 0x00000, 0x40000, CRC(7c0fec14) SHA1(9c2c463c9b39dd1167203c67fb6632d9379a37fe))
	ROM_RELOAD(0x40000, 0x40000)

	ROM_REGION(0x200000, "oki", ROMREGION_ERASEFF)
	ROM_LOAD("tms27c040_nsm_tango.ic1", 0x00000, 0x80000, CRC(fee679c1) SHA1(c702d41805b05ccc50a2291eb30950a4be9a6e75))
	ROM_RELOAD(0x100000, 0x80000)
ROM_END

ROM_START(tobago)
	ST25_MOTOR_ROMS

	ROM_REGION(0x04000, "maskrom", 0)
	ROM_LOAD("d70322.icc2", 0x00000, 0x04000, CRC(a3be4fee) SHA1(3e19009d90f71ab21d927cdd31dc60dda652e045))

	ROM_REGION(0x80000, "module", ROMREGION_ERASEFF)
	ROM_LOAD("27c2001.ic2", 0x00000, 0x40000, CRC(dc7e529b) SHA1(3bf7b3e0a27c808061c47515513fa6e76d26cd63))
	ROM_RELOAD(0x40000, 0x40000)

	ST25_BLANK_TIMEKEEPER

	ROM_REGION(0x200000, "oki", ROMREGION_ERASEFF)
	ROM_LOAD("27c4001.ic1", 0x00000, 0x80000, CRC(d1d6a78a) SHA1(bef512186af630f938d429c3db4d88ae9523272a))
	ROM_RELOAD(0x100000, 0x80000)
ROM_END

ROM_START(helios)
	ST25_MOTOR_ROMS

	ROM_REGION(0x04000, "maskrom", 0)
	ROM_LOAD("d70322.icc2", 0x00000, 0x04000, CRC(a3be4fee) SHA1(3e19009d90f71ab21d927cdd31dc60dda652e045))

	ROM_REGION(0x80000, "module", ROMREGION_ERASEFF)
	ROM_LOAD("w27e040_ic2_programm_helios030926.bin", 0x00000, 0x80000, CRC(8152b16d) SHA1(8e499674aa54976014df0701eea7ad6cc2c14d12))

	ST25_BLANK_TIMEKEEPER

	ROM_REGION(0x200000, "oki", ROMREGION_ERASEFF)
	ROM_LOAD("w27e040_ic1_sound_helios030926.bin", 0x00000, 0x80000, CRC(18fe68a8) SHA1(147fad3330ecba5017c1db18f12e079e47436ed5))
	ROM_RELOAD(0x100000, 0x80000)

	ROM_REGION(0x20000, "onboard", ROMREGION_ERASEFF)
	ROM_LOAD("onboard.ice3", 0x00000, 0x10000, NO_DUMP)
	ROM_RELOAD(0x10000, 0x10000)
ROM_END

ROM_START(supwilly)
	ST25_MOTOR_ROMS

	ROM_REGION(0x04000, "maskrom", 0)
	ROM_LOAD("d70322.icc2", 0x00000, 0x04000, CRC(a3be4fee) SHA1(3e19009d90f71ab21d927cdd31dc60dda652e045))

	ROM_REGION(0x80000, "module", ROMREGION_ERASEFF)
	ROM_LOAD("ic2_programm_superwilly.bin", 0x00000, 0x80000, CRC(5f88a56e) SHA1(726357d1ad48897b50c2017f35a3ad957fffa3d6))

	ST25_BLANK_TIMEKEEPER

	ROM_REGION(0x200000, "oki", ROMREGION_ERASEFF)
	ROM_LOAD("ic1_sound_superwilly.bin", 0x00000, 0x80000, CRC(b9e787c6) SHA1(c1bbb5627c042bb5c4b0d3ce24b6b0953a1f6265))
	ROM_RELOAD(0x100000, 0x80000)

	ROM_REGION(0x20000, "onboard", ROMREGION_ERASEFF)
	ROM_LOAD("onboard.ice3", 0x00000, 0x10000, NO_DUMP)
	ROM_RELOAD(0x10000, 0x10000)
ROM_END

// The module protection check is at 59f11.
ROM_START(bluedice)
	ST25_MOTOR_ROMS

	ROM_REGION(0x04000, "maskrom", 0)
	ROM_LOAD("d70322.icc2", 0x00000, 0x04000, CRC(a3be4fee) SHA1(3e19009d90f71ab21d927cdd31dc60dda652e045))

	ROM_REGION(0x80000, "module", ROMREGION_ERASEFF)
	ROM_LOAD("bluedice.bin", 0x00000, 0x80000, CRC(54cb7d50) SHA1(b38d0399436ae08a5bc6e22a6565b69fa90fa64f))

	ST25_BLANK_TIMEKEEPER

	ROM_REGION(0x200000, "oki", ROMREGION_ERASEFF)
	ROM_LOAD("bluedice.ic1", 0x00000, 0x80000, NO_DUMP)

	ROM_REGION(0x20000, "onboard", ROMREGION_ERASEFF)
	ROM_LOAD("onboard.ice3", 0x00000, 0x10000, NO_DUMP)
	ROM_RELOAD(0x10000, 0x10000)
ROM_END

// The D70322 boot ROM checks for f1 0e at 0x200f7 or 0x200f5.
// This module fails both checks. Verify the dump and module mapping.
ROM_START(xeins)
	ROM_REGION16_LE(0x2000, "motor25_2", ROMREGION_ERASEFF)
	ROM_REGION16_LE(0x4016, "motor25_4", 0)
	ROM_LOAD("cpu_st25.4_x_eins_pic16c65b.bin", 0x00000, 0x04016, CRC(7fef5949) SHA1(0c45aced9b6d5115a675a3558dce4102d6f6e9ef))

	ROM_REGION(0x04000, "maskrom", 0)
	ROM_LOAD("d70322.icc2", 0x00000, 0x04000, CRC(a3be4fee) SHA1(3e19009d90f71ab21d927cdd31dc60dda652e045))

	ROM_REGION(0x80000, "module", ROMREGION_ERASEFF)
	ROM_LOAD("x-eins.bin", 0x00000, 0x80000, CRC(d153a270) SHA1(c217e5dd78efbd362b73bcfcf514a43e3ec782f6))

	ROM_REGION(0x200000, "oki", ROMREGION_ERASEFF)
	ROM_LOAD("x-eins.ic1", 0x00000, 0x80000, NO_DUMP)

	ROM_REGION(0x20000, "onboard", ROMREGION_ERASEFF)
	ROM_LOAD("onboard.ice3", 0x00000, 0x10000, NO_DUMP)
	ROM_RELOAD(0x10000, 0x10000)
ROM_END

ROM_START(xeno)
	ST25_MOTOR_ROMS

	ROM_REGION(0x04000, "maskrom", 0)
	ROM_LOAD("d70322.icc2", 0x00000, 0x04000, CRC(a3be4fee) SHA1(3e19009d90f71ab21d927cdd31dc60dda652e045))

	ROM_REGION(0x80000, "module", ROMREGION_ERASEFF)
	ROM_LOAD("w27e040_xeno_125227.ic2", 0x00000, 0x80000, CRC(349e38d1) SHA1(0e97ad119cf6864aee826da4c1d560094ff6f22d))

	ST25_BLANK_TIMEKEEPER

	ROM_REGION(0x200000, "oki", ROMREGION_ERASEFF)
	ROM_LOAD("w27e040_xeno_125227.ic1", 0x00000, 0x80000, CRC(a37314b8) SHA1(b3bb3bacb6a12057b10f3f5e9a039924abf1d43d))
	ROM_RELOAD(0x100000, 0x80000)
	ROM_LOAD("w27e040_xeno_125228.ic5", 0x80000, 0x80000, CRC(f3475039) SHA1(62e7a132d88976249ec2c047bf47d39a60636ec9))
	ROM_RELOAD(0x180000, 0x80000)

	ROM_REGION(0x20000, "onboard", ROMREGION_ERASEFF)
	ROM_LOAD("ste25.3_09.06.01.ice3", 0x00000, 0x10000, CRC(9518b025) SHA1(e7a1928e17d70e0fd04e45e3a125967c55e9b813))
	ROM_RELOAD(0x10000, 0x10000)
ROM_END


#undef ST25_BLANK_TIMEKEEPER
#undef ST25_MOTOR_ROMS

} // anonymous namespace


//   YEAR  NAME    PARENT   MACHINE INPUT    CLASS   INIT        ROT   COMPANY         FULLNAME                                                  FLAGS
GAME(1995, blizzard,  0,     st25_1_early, st25, st25_state, empty_init, ROT0, u8"Löwen",  "Blizzard",          MACHINE_NO_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK)
GAME(1995, tango,     0,     st25_1_early, st25, st25_state, empty_init, ROT0, u8"Löwen",  "Tango",             MACHINE_NO_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK)
GAME(1996, tobago,    0,     st25_1_early, st25, st25_state, empty_init, ROT0, "Bergmann", "Tobago",            MACHINE_NO_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK)
GAME(1997, ballermn,  0,     st25_1_early, st25, st25_state, empty_init, ROT0, "Panther",  "Ballermann 6",      MACHINE_NO_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK)
GAMEL(1998, arenau,    0,     st25_1, st25, st25_state, empty_init, ROT0, u8"Löwen",  "Unimint Arena",    MACHINE_IMPERFECT_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_arenau)
GAME(1998, cttower,   0,     st25_1_early, st25, st25_state, empty_init, ROT0, "Panther",  "City Tower",        MACHINE_NO_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK)
GAME(1998, jamaica,   0,     st25_1_early, st25, st25_state, empty_init, ROT0, u8"Löwen",  "Jamaica",           MACHINE_NO_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK)
GAME(1998, majesto,   0,     st25_1, st25, st25_state, empty_init, ROT0, u8"Löwen",  "Majesto",           MACHINE_NO_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK)
GAME(1998, purpurr,   0,     st25_1_late, st25, st25_state, empty_init, ROT0, "Panther",  "Pur Pur Royal",     MACHINE_NO_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK)
GAMEL(1999, cashcas,   0,     st25_1, st25, st25_state, empty_init, ROT0, u8"Löwen",  "Cash Casino",      MACHINE_IMPERFECT_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_cashcas)
GAME(1999, robin,     0,     st25_1_early, st25, st25_state, empty_init, ROT0, "Panther",  "Robin",             MACHINE_NO_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK)
GAME(2000, bgaction,  0,     st25_2, st25, st25_state, empty_init, ROT0, "Panther",  "Big Action 3000 E", MACHINE_NO_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK)
GAME(2001, helios,    0,     st25_3, st25, st25_state, empty_init, ROT0, u8"Löwen",  "Triomint Helios",   MACHINE_NO_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK)
GAME(2001, stakeoff,  0,     st25_2, st25, st25_state, empty_init, ROT0, "Panther",  "Super Take Off E",  MACHINE_NO_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK)
GAME(2002, boosters,  0,     st25_3, st25, st25_state, empty_init, ROT0, u8"Löwen",  "Booster Speed",     MACHINE_NO_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK)
GAME(2003, colossos,  0,     st25_3, st25, st25_state, empty_init, ROT0, u8"Löwen",  "Colossos",          MACHINE_NO_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK)
GAME(2003, matrixx,   0,     st25_3, st25, st25_state, empty_init, ROT0, u8"Löwen",  "Matrixx",           MACHINE_NO_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK)
GAME(2004, avanti,    0,     st25_3, st25, st25_state, empty_init, ROT0, u8"Löwen",  "Avanti",            MACHINE_NO_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK)
GAME(2004, macaor,    0,     st25_3, st25, st25_state, empty_init, ROT0, u8"Löwen",  "Rotamint Macao",    MACHINE_NO_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK)
GAME(2004, mtclssic,  0,     multiclassic, multiclassic, st25_state, empty_init, ROT0, u8"Löwen",  "Multiclassic",      MACHINE_NO_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK)
GAME(2005, alphar,    0,     st25_3, st25, st25_state, empty_init, ROT0, u8"Löwen",  "Rotamint Alpha",    MACHINE_NO_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK)
GAME(2005, spasch,    0,     st25_3, st25, st25_state, empty_init, ROT0, u8"Löwen",  "Super Pasch",       MACHINE_NO_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK)
GAME(2005, supwilly,  0,     st25_3, st25, st25_state, empty_init, ROT0, "Panther",  "Super Willy",       MACHINE_NO_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK)
GAME(2006, bigkick,   0,     st25_3, st25, st25_state, empty_init, ROT0, u8"Löwen",  "Big Kick",          MACHINE_NO_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK)
GAME(2006, galaktca,  0,     st25_3_late, st25, st25_state, empty_init, ROT0, u8"Löwen",  "Galaktica",         MACHINE_NO_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK)
GAME(2007, amarillo,  0,     st25_3, st25, st25_state, empty_init, ROT0, u8"Löwen",  "Amarillo",          MACHINE_NO_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK)
GAME(2007, bluedice,  0,     st25_3_late, st25, st25_state, empty_init, ROT0, u8"Löwen",  "Blue Dice",         MACHINE_NO_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK)
GAME(2007, xeno,      0,     st25_3_late, st25, st25_state, empty_init, ROT0, u8"Löwen",  "Xeno",              MACHINE_NO_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK)
GAME(2009, xeins,     0,     st25_4, st25, st25_state, empty_init, ROT0, u8"Löwen",  "X-Eins",            MACHINE_NO_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK)
