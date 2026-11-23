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

Sound  and I/O board:
---------------------
"Steuereinheit 68000"
 _________________________________________________________________________________
 |                        TS271CN    74HC02                        ****  ****    |
 |*         74HC573      ________________                          P1    P2     *|
 |*                      | YM2149F      |                                       *|
 |*         74HC574  ||| |______________|   74HC393  74HC4015 ||| MX7224KN      *|
 |P3                 |||                                      |||              P6|
 |*         74HC245  ||| ________________   3.6864M  74HC125  ||| TL7705ACP     *|
 |*   L4974A         ||| |SCN68681C1N40 |                     |||               *|
 |*                  ||| |______________|   74HC32   74AC138  |||               *|
 |P7                 |||                                      |||              P8|
 |*                        TC428CPA                                             *|
 |*                                                                             *|
 |*    P11  P12    P13    P14       P15   P16   P17      P18   P19   P20  P21   *|
 |P9   **** *****  *****  ****  OO  ****  ****  *******  ****  ****  ***  *** P10|
 |_______________________________________________________________________________|

Parts:

 YM2149F         - Yamaha PSG
 SCN68681C1N40   - Dual Asynchronous Receiver/transmitter (DUART);
 TS271CN         - Programmable Low Power CMOS Single Op-amp
 MX7224KN        - Maxim CMOS 8-bit DAC with Output Amplifier
 TL7705ACP       - Supply Voltage Supervisor
 TC428CPA        - Dual CMOS High-speed Driver
 L4974A          - ST 3.5A Switching Regulator
 OO              - LEDs (red); "Fehlerdiagnose siehe Fehlertable"

Connectors:

 Two connectors to link with Video Board
 P1  - Türöffnungen [1-6]
 P2  - PSG In/Out [1-6]
 P3  - Lautsprecher [1-6]
 P6  - Service - Test Gerät [1-6]
 P7  - Maschine [1-8]
 P8  - Münzeinheit [1-8]
 P9  - Akzeptor [1-4]
 P10 - Fadenfoul [1-4]
 P11 - Netzteil [1-5]
 P12 - Serienplan [1-8]
 P13 - Serienplan 2 [1-8]
 P14 - Münzeinheit 2 [1-8]
 P15 - I2C-Bus [1-4]
 P16 - Kodierg. [1-4]
 P17 - TTL-Ein-/Ausgänge (PSG-Port) [1-10]
 P18 - RS485 Aus [1-2]
 P19 - RS485 Ein [1-2]
 P20 - Serielle-S. [1-5]
 P21 - Türschalter [1-4]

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
#include "sound/ay8910.h"
#include "sound/dac.h"
#include "video/hd63484.h"
#include "video/ramdac.h"
#include "emupal.h"
#include "screen.h"

#include "speaker.h"

#include "stellafr.lh"

//#define VERBOSE 1
#include "logmacro.h"

namespace {

enum
{
	PORT_I_SDA,
	PORT_I_COIN,
	PORT_I_IP2, //bridged to IP5
	PORT_I_MISO,
	PORT_I_DOOR,
	PORT_I_IP5
};

enum
{
	PORT_O_ALARM,
	PORT_O_EN_COIN,
	PORT_O_EN_SPK,
	PORT_O_PROT_OD,
	PORT_O_SCL,
	PORT_O_LED0,
	PORT_O_SDA,
	PORT_O_SPZ
};

enum
{
	PORT_A_IO0,
	PORT_A_IO1,
	PORT_A_IO2,
	PORT_A_IO3,
	PORT_A_IO4,
	PORT_A_IO5,
	PORT_A_RESET,
	PORT_A_DOOR_SIN
};

enum
{
	PORT_B_IO0,
	PORT_B_IO1,
	PORT_B_DAC,
	PORT_B_COIN_AW,
	PORT_B_RS485_OUT_EN,
	PORT_B_RS485_IN_EN,
	PORT_B_DOOR_SCK,
	PORT_B_DOOR_SOUT
};

// outputs
enum
{
	U1_1MA, //shared with output to service keyboard
	U1_2MA,
	U1_ME,
	U1_D3OUT,
	U1_ANZ1,
	U1_MUX1,
	U1_ANZ2, //shared with output to coin unit 2
	U1_MUX2
};

enum
{
	U5_EN1ME, // shared machine1 and coin unit 1
	U5_EN2ME,
	U5_AW1,
	U5_AW2,
	U5_ENANZ1, //shared with output to service keyboard
	U5_ENMUX1, //share with muxma
	U5_ENANZ2, //shared with output to coin unit 2
	U5_ENMUX2
};

// inputs
enum
{
	U10_OUTLI1,
	U10_OUTEMP1,
	U10_OUTMA,
	U10_OUTST,
	U10_OUTT1,
	U10_OUTT2,
	U10_OUTEMP2,
	U10_OUTLI2
};

class datenbank_state : public driver_device
{
public:
	datenbank_state(const machine_config &mconfig, device_type type, const char *tag) :
		driver_device(mconfig, type, tag),
		m_maincpu(*this, "maincpu"),
		m_duart(*this, "duart"),
		m_nvram(*this, "nvram"),
		m_rtc(*this, "rtc"),
		m_zlk(*this, "zlk"),
		m_dac(*this, "dac"),
		m_digits(*this, "digit%u", 0U),
		m_lamps(*this, "lamp%u%u", 0U, 0U),
		m_leds(*this, "led%u", 0U),
		m_in0(*this, "IN0")
	{ }

	void showdownec1(machine_config &config);
	void funland(machine_config &config);

protected:
	virtual void machine_start() override ATTR_COLD;
	virtual void machine_reset() override ATTR_COLD;

private:
	required_device<cpu_device> m_maincpu;
	required_device<mc68681_device> m_duart;
	required_device<nvram_device> m_nvram;
	required_device<rtc4543_device> m_rtc;
	required_device<zulassungskarte2_device> m_zlk;
	required_device<ad7224_device> m_dac;
	output_finder<8> m_digits;
	output_finder<16,12> m_lamps;
	output_finder<2> m_leds;
	required_ioport m_in0;

	uint16_t m_gpt_port = 0;
	uint8_t m_zlk_data = 1;
	uint16_t gpt_port_r();
	void gpt_port_w(offs_t offset, uint16_t data, uint16_t mem_mask = ~0);

	uint16_t m_out_ma1;
	uint16_t m_out_ma2;
	uint16_t m_out_me;
	uint16_t m_out_data3;
	uint8_t m_out_anz1;
	uint16_t m_out_mux1;
	uint8_t m_out_anz2;
	uint16_t m_out_mux2;
	uint8_t m_out_aw1;
	uint8_t m_out_aw2;

	uint8_t m_in_li1 = 0;
	uint8_t m_in_emp1 = 0;
	uint8_t m_in_ma = 0;
	uint8_t m_in_st = 0;
	uint8_t m_in_t1 = 0;
	uint8_t m_in_t2 = 0;
	uint8_t m_in_emp2 = 0;
	uint8_t m_in_li2 = 0;

	uint8_t mux_r();
	void anz_w(bool second, uint8_t data);
	void aw_w(bool second, bool data);
	void mux_w(uint8_t data);
	void mux2_w(uint8_t data);
	void st_w(uint16_t data);
	void duart_output_w(uint8_t data);
	void sound_output_w(uint8_t data);

	// External sound board MCU HLE (AT89C2051 program not dumped).
	// KleineSoundkarte also has four M29F040s and a YAC516 DAC.
	// Asian Sun uses DUART OPR0/OPR2 for clock/data and the high-byte
	// bit 0 at $800100 for replies.  Sample playback remains unemulated.
	bool m_sound_clock = true, m_sound_data = true, m_sound_line = true;
	uint8_t m_sound_mode = 0, m_sound_bits = 0, m_sound_byte = 0;
	uint8_t m_sound_reply = 0, m_sound_ident = 0;
	void ay8910_portb_w(uint8_t data);
	void lamp_w(bool second, uint8_t row, uint16_t data);

	void fstation_hd63484_map(address_map &map) ATTR_COLD;
	void funland_mem(address_map &map) ATTR_COLD;

	void ramdac_map(address_map &map) ATTR_COLD;

	void mem_map(address_map &map) ATTR_COLD;
	void fc7_map(address_map &map) ATTR_COLD;

};


void datenbank_state::anz_w(bool second, uint8_t data)
{
	LOG("ANZ %02x\n",data);
}

void datenbank_state::aw_w(bool second, bool data)
{
	if (second)
		m_out_aw2 = (m_out_aw2 << 1) | data;
	else
		m_out_aw1 = (m_out_aw1 << 1) | data;
}

void datenbank_state::lamp_w(bool second, uint8_t row, uint16_t data)
{
	if (row > 7)
		return; // inhibit flag set
	uint8_t lrow = (row & 0x07) + (second ? 8 : 0);
	for (int i = 0; i < 12; i++)
	{
		bool lamp_value = BIT(data, i);
		m_lamps[lrow][i] = lamp_value;
	}
}

void datenbank_state::st_w(uint16_t data)
{
	LOG("ST %04x\n",data);
}

void datenbank_state::mux_w(uint8_t data)
{
	bool enme1  = BIT(data,U5_EN1ME);
	bool enme2  = BIT(data,U5_EN2ME);
	bool aw1    = BIT(data,U5_AW1);
	bool aw2    = BIT(data,U5_AW2);
	bool enanz1 = BIT(data,U5_ENANZ1); //enable 7seg
	bool enmux1 = BIT(data,U5_ENMUX1); //enable lamps/buttons
	bool enanz2 = BIT(data,U5_ENANZ2);
	bool enmux2 = BIT(data,U5_ENMUX2);

	if (enme1)
	{
		LOG("1MA  %04x\n",m_out_ma1);
		LOG("ME   %04x\n",m_out_me);
		m_in_emp1 = 0x00;
		m_in_li1  = 0x00;
	}

	if (enme2)
	{
		LOG("2MA  %04x\n",m_out_ma2);
		m_in_emp2 = 0x00;
		m_in_li2  = 0x00;
	}

	aw_w(false, aw1);
	aw_w(true, aw2);

	if (enanz1)
	{
		anz_w(false, m_out_anz1);
		st_w(m_out_ma1);
		m_in_st = 0x00;
	}

	if (enmux1)
	{
		lamp_w(false, (m_out_mux1 >> 12), m_out_mux1 & 0x0FFF);
		m_in_li1 = 0x00;
	}

	if (enanz2)
		anz_w(true, m_out_anz2);

	if (enmux2)
	{
		lamp_w(true, (m_out_mux2 >> 12), m_out_mux2 & 0x0FFF);
		m_in_li2 = 0x00;
	}
}

uint8_t datenbank_state::mux_r()
{
	uint8_t data = 0x00;

	if (BIT(m_in_li1, 0))   data |= (1 << U10_OUTLI1);
	if (BIT(m_in_emp1, 0))  data |= (1 << U10_OUTEMP1);
	if (BIT(m_in_ma, 0))    data |= (1 << U10_OUTMA);
	if (BIT(m_in_st, 0))    data |= (1 << U10_OUTST);
	if (BIT(m_in_t1, 0))    data |= (1 << U10_OUTT1);
	if (BIT(m_in_t2, 0))    data |= (1 << U10_OUTT2);
	if (BIT(m_in_emp2, 0))  data |= (1 << U10_OUTEMP2);
	if (BIT(m_in_li2, 0))   data |= (1 << U10_OUTLI2);

	m_in_li1 = m_in_li1 >> 1;
	m_in_emp1 = m_in_emp1 >> 1;
	m_in_ma = m_in_ma >> 1;
	m_in_st = m_in_st >> 1;
	m_in_t1 = m_in_t1 >> 1;
	m_in_t2 = m_in_t2 >> 1;
	m_in_emp2 = m_in_emp2 >> 1;
	m_in_li2 = m_in_li2 >> 1;

	return data;
}

void datenbank_state::mux2_w(uint8_t data)
{
	// anz goes into one 74hc4094
	// mux has 2 chained for lamp cols 0 - 11, 3 bits for lz encoded and EnSDAp

	m_out_ma1   = (m_out_ma1   << 1) | BIT(data,U1_1MA); //double
	m_out_ma2   = (m_out_ma2   << 1) | BIT(data,U1_2MA);
	m_out_me    = (m_out_me    << 1) | BIT(data,U1_ME);
	m_out_data3 = (m_out_data3 << 1) | BIT(data,U1_D3OUT);
	m_out_anz1  = (m_out_anz1  << 1) | BIT(data,U1_ANZ1);
	m_out_mux1  = (m_out_mux1  << 1) | BIT(data,U1_MUX1);
	m_out_anz2  = (m_out_anz2  << 1) | BIT(data,U1_ANZ2); //double
	m_out_mux2  = (m_out_mux2  << 1) | BIT(data,U1_MUX2);
}

void datenbank_state::duart_output_w(uint8_t data)
{
	m_leds[0] = !BIT(data, PORT_O_LED0);
	m_leds[1] = !BIT(data, PORT_O_SDA);
	// ZLK host TX/clock line is DUART output bit 3.
	m_zlk->host_w(BIT(data, 3));
}

void datenbank_state::sound_output_w(uint8_t data)
{
	// The callback supplies physical pin levels, inverted relative to OPR.
	bool const clock = !BIT(data, 0);
	bool const input = !BIT(data, 2);
	bool const rising = !m_sound_clock && clock;
	bool const falling = m_sound_clock && !clock;

	if (m_sound_clock && clock && input != m_sound_data)
	{
		m_sound_mode = input ? 0 : 1;
		m_sound_bits = 0;
		m_sound_byte = 0;
	}
	else if (m_sound_mode == 1 && rising)
	{
		if (m_sound_bits < 8)
		{
			m_sound_byte |= uint8_t(input) << m_sound_bits;
			if (++m_sound_bits == 8)
			{
				if (m_sound_byte == 0xff)
				{
					m_sound_reply = 0xfe;
					m_sound_ident = 0;
				}
				else if (m_sound_byte == 0xfb)
				{
					// Asian Sun expects 18400e3a, least significant byte first.
					m_sound_reply = uint8_t(0x18400e3aU >> (8 * m_sound_ident));
					m_sound_ident = (m_sound_ident + 1) & 3;
				}
			}
		}
		else if (++m_sound_bits >= 10)
			m_sound_mode = 0;
	}
	else if (!m_sound_mode && falling && input)
	{
		m_sound_mode = 2;
		m_sound_bits = 1;
		m_sound_byte = m_sound_reply;
		m_sound_reply = 0; // no active channels; sample playback is not emulated yet
	}
	else if (m_sound_mode == 2)
	{
		if (falling)
		{
			++m_sound_bits;
			if (m_sound_bits >= 2 && m_sound_bits < 10)
				m_sound_line = BIT(m_sound_byte, m_sound_bits - 2);
		}
		else if (rising && m_sound_bits >= 10)
		{
			m_sound_mode = 0;
			m_sound_line = true;
		}
	}
	m_sound_clock = clock;
	m_sound_data = input;
}

void datenbank_state::ay8910_portb_w(uint8_t data)
{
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
	map(0x800080, 0x800083).rw("acrtc", FUNC(hd63484_device::read16), FUNC(hd63484_device::write16));
	map(0x800089, 0x800089).w("ramdac", FUNC(ramdac_device::index_w));
	map(0x80008b, 0x80008b).w("ramdac", FUNC(ramdac_device::pal_w));
	map(0x80008c, 0x80008d).rw("ramdac", FUNC(ramdac_device::mask_r), FUNC(ramdac_device::mask_w));
	map(0x8000c1, 0x8000c1).w(FUNC(datenbank_state::mux2_w)); // Y3 SP/ME II out
	map(0x800100, 0x800100).lr8(NAME([this]() { return uint8_t(m_sound_line); })); // sound board serial data
	map(0x800101, 0x800101).rw(FUNC(datenbank_state::mux_r), FUNC(datenbank_state::mux_w)); // Y4 SP/ME I out / Inputs
	map(0x800141, 0x800141).rw("aysnd", FUNC(ay8910_device::data_r), FUNC(ay8910_device::address_w)); // Y5
	map(0x800143, 0x800143).w("aysnd", FUNC(ay8910_device::data_w)); // Y5
	map(0x800180, 0x80019f).rw(m_duart, FUNC(mc68681_device::read), FUNC(mc68681_device::write)).umask16(0x00ff);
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
	map(0x800001, 0x800001).w(m_dac, FUNC(dac_byte_interface::data_w)); // Y0
	// Y1 device on cpu board
	// Y2 device on cpu board
	map(0x8000c1, 0x8000c1).w(FUNC(datenbank_state::mux2_w)); // Y3 SP/ME II out
	map(0x800100, 0x800101).rw(FUNC(datenbank_state::mux_r), FUNC(datenbank_state::mux_w)); // Y4 SP/ME I out / Inputs
	map(0x800141, 0x800141).rw("aysnd", FUNC(ay8910_device::data_r), FUNC(ay8910_device::address_w)); // Y5
	map(0x800143, 0x800143).w("aysnd", FUNC(ay8910_device::data_w)); // Y5
	map(0x800180, 0x80019f).rw(m_duart, FUNC(mc68681_device::read), FUNC(mc68681_device::write)).umask16(0x00ff); // Y6
	// Y7 NC
	map(0xfff000, 0xffffff).ram();
	map(0xfff906, 0xfff907).rw(FUNC(datenbank_state::gpt_port_r), FUNC(datenbank_state::gpt_port_w));
}

void datenbank_state::fc7_map(address_map &map)
{
	map.global_mask(0x00ffffff);
	map(0xfffff5, 0xfffff5).r(m_duart, FUNC(mc68681_device::get_irq_vector));
}

void datenbank_state::machine_start()
{
	save_item(NAME(m_gpt_port));
	save_item(NAME(m_zlk_data));
	save_item(NAME(m_sound_clock));
	save_item(NAME(m_sound_data));
	save_item(NAME(m_sound_line));
	save_item(NAME(m_sound_mode));
	save_item(NAME(m_sound_bits));
	save_item(NAME(m_sound_byte));
	save_item(NAME(m_sound_reply));
	save_item(NAME(m_sound_ident));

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
	m_sound_clock = true;
	m_sound_data = true;
	m_sound_line = true;
	m_sound_mode = 0;
	m_sound_bits = 0;
	m_sound_byte = 0;
	m_sound_reply = 0;
	m_sound_ident = 0;
	// The application distinguishes a cold start by the initial stack pointer.
	// Patch the writable vector because the CPU fetches it after machine_reset.
	m_maincpu->space(AS_PROGRAM).write_dword(0x000000, 0x000ffffe);

	// The boot ROM checks this marker in the CPU board's local work RAM.
	m_maincpu->space(AS_PROGRAM).write_dword(0xfffd00, 0x494e4954);

	m_out_mux1 = 0;
}

static INPUT_PORTS_START( showdownec1 )
	PORT_START("IN0")
	PORT_BIT( 0x0001, IP_ACTIVE_HIGH, IPT_GAMBLE_HIGH ) // Left
	PORT_BIT( 0x0002, IP_ACTIVE_HIGH, IPT_START )
	PORT_BIT( 0x0004, IP_ACTIVE_HIGH, IPT_SLOT_STOP1 )
	PORT_BIT( 0x0008, IP_ACTIVE_HIGH, IPT_SLOT_STOP2 )
	PORT_BIT( 0x0010, IP_ACTIVE_HIGH, IPT_GAMBLE_LOW ) // Right
INPUT_PORTS_END

static INPUT_PORTS_START( asiasun )
	PORT_INCLUDE(showdownec1)

	PORT_START("DUART_IN")
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_DOOR) PORT_NAME("Service Door") PORT_CODE(KEYCODE_O) PORT_TOGGLE
INPUT_PORTS_END

void datenbank_state::ramdac_map(address_map &map)
{
	// The firmware expands four-bit components to eight bits (00, 11, ... ff).
	map(0x000, 0x3ff).rw("ramdac", FUNC(ramdac_device::ramdac_pal_r), FUNC(ramdac_device::ramdac_rgb888_w));
}

void datenbank_state::fstation_hd63484_map(address_map &map)
{
	map(0x00000, 0x7ffff).rom().region("gfx1", 0);
	map(0x80000, 0xfffff).ram();
}

void datenbank_state::showdownec1(machine_config &config)
{
	// MC68331 (CPU32); use a 68020 core until its on-chip peripherals are available.
	M68020(config, m_maincpu, 16000000);
	m_maincpu->set_addrmap(AS_PROGRAM, &datenbank_state::mem_map);
	m_maincpu->set_addrmap(m68000_device::AS_CPU_SPACE, &datenbank_state::fc7_map);

	RTC4543(config, m_rtc, 32.768_kHz_XTAL);

	MC68681(config, m_duart, 3686400);
	m_duart->irq_cb().set_inputline(m_maincpu, M68K_IRQ_2); // ?
	m_duart->outport_cb().set(FUNC(datenbank_state::duart_output_w));

	ZULASSUNGSKARTE2(config, m_zlk, 16_MHz_XTAL);
	m_zlk->data_cb().set([this](int state) { m_zlk_data = state; });
	m_duart->inport_cb().set([this]() { return m_zlk_data ? 0x08 : 0x00; });

	NVRAM(config, m_nvram, nvram_device::DEFAULT_NONE);

	AD7224(config, m_dac, 0);

	SPEAKER(config, "mono").front_center();
	ay8910_device &aysnd(YM2149(config, "aysnd", 1000000));
	aysnd.add_route(ALL_OUTPUTS, "mono", 0.85);
	aysnd.port_a_read_callback().set_ioport("IN0");
	aysnd.port_b_write_callback().set(FUNC(datenbank_state::ay8910_portb_w));
}

void datenbank_state::funland(machine_config &config)
{
	showdownec1(config);
	m_duart->inport_cb().set([this]() { return ioport("DUART_IN")->read() | (m_zlk_data ? 0x08 : 0x00); });

	m_maincpu->set_addrmap(AS_PROGRAM, &datenbank_state::funland_mem);
	m_duart->outport_cb().append(FUNC(datenbank_state::sound_output_w));

	screen_device &screen(SCREEN(config, "screen"));
	screen.set_refresh_hz(60);
	screen.set_vblank_time(ATTOSECONDS_IN_USEC(2500));
	screen.set_size(640, 480);
	screen.set_visarea_full();
	screen.set_screen_update("acrtc", FUNC(hd63484_device::update_screen));
	screen.set_palette("palette");

	PALETTE(config, "palette", palette_device::BLACK, 0x100);
	ramdac_device &ramdac(RAMDAC(config, "ramdac", "palette"));
	ramdac.set_addrmap(0, &datenbank_state::ramdac_map);

	hd63484_device &acrtc(HD63484(config, "acrtc", 0));
	// Automatic timing currently reduces the programmed display to two pixels.
	// Use the board's 640x480 display until its ACRTC timing is understood.
	acrtc.set_auto_configure_screen(false);
	acrtc.set_addrmap(0, &datenbank_state::fstation_hd63484_map);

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

ROM_START( siriusje )
    ROM_REGION32_BE( 0x100000, "nvram", ROMREGION_ERASE00 )
	ROM_LOAD( "loader_rote.bin", 0x00400, 0x00bc0, CRC(6f6a4f49) SHA1(fd2ec05d52aeea588edcf6e22c7f6bc6dfb8d0d1) )
	ROM_LOAD( "eeprom_512kb_at90s1200.bin", 0x00fc0, 0x00040, CRC(900fa426) SHA1(386b562b827665273fbc251f7c212651fff8c315) )
	ROM_LOAD( "sirius_jackpot_ext_c2.xc.dec.bin",   0x001000, 0x018804, CRC(010a61e5) SHA1(1117ad3d97f0a08c4111ac52e9bf4edea0b0bac5) )
ROM_END

} // anonymous namespace

GAMEL(1998, showdec1,             0, showdownec1, showdownec1, datenbank_state, empty_init, ROT0, "Mega",   "Showdown",           MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL(1999, brisant,             0, showdownec1, showdownec1, datenbank_state, empty_init, ROT0, "Mega",   "Brisant",           MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL(2004, asiasun,             0, funland, asiasun, datenbank_state, empty_init, ROT0, "Stella",   "Asian Sun",           MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
GAMEL(2006, siriusje,             0, showdownec1, showdownec1, datenbank_state, empty_init, ROT0, "Mega",   "Sirius Jackpot Nug",           MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_stellafr )
