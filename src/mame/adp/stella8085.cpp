// license:BSD-3-Clause
// copyright-holders:stonedDiscord

/*

Elektronische Steuereinheit
8085 based hardware
Lots of lamps and 8 7-segment LEDs

Main components:
Siemens SAB 8085AH-2-P (CPU)
Sharp LH5164D-10L or Sony CXK5816PN-12L (SRAM)
Siemens SAB 8256 A 2 P (MUART)
NEC D8279C-2 (keyboard & display interface)
AMI or Micrel S50240 (sound)

At least 4 different boards exist:
4040-000-101 (6 ROM slots, TC5514 RAM) used in excellent
4087-000-101 (3 ROM slots, RTC HD146818) used in doppelpot
4109-000-101 (2 ROM slots, RTC 62421A) used in kniffi
4382-000-101 (2 ROM slots, RTC 62421A) used in dicemstr

Dice Master reference: https://www.youtube.com/watch?v=NlB06dMxjME
Merkur Disc reference: https://www.youtube.com/watch?v=1NjJPkzg9Mk
Nova Kniffi reference: https://www.youtube.com/watch?v=YBq2Z1irXek

With blank battery-backed RAM, press Up 1,- and Initialize at the same time.
Opening the door puts the machine into service mode where the keys on the service keyboard actually do something.
*/


#include "emu.h"

#include "cpu/i8085/i8085.h"
#include "machine/i8255.h"
#include "machine/i8256.h"
#include "machine/i8279.h"
#include "machine/mc146818.h"
#include "machine/msm6242.h"
#include "machine/nvram.h"
#include "machine/steppers.h"
#include "sound/beep.h"

#include "bus/rs232/rs232.h"

#include "speaker.h"

#include "adpservice.lh"
#include "bahia.lh"
#include "disc2000.lh"

#define VERBOSE 1
#include "logmacro.h"


namespace {

class stella_payout_device : public device_t
{
public:
	stella_payout_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);

	uint8_t eject_w(uint8_t data);
	uint8_t barriers() const { return m_barriers; }

protected:
	void device_start() override ATTR_COLD;
	void device_reset() override ATTR_COLD;

private:
	TIMER_CALLBACK_MEMBER(coin_travel);

	emu_timer *m_timer[4];
	uint8_t m_ejectors = 0;
	uint8_t m_barriers = 0;
};

DEFINE_DEVICE_TYPE_PRIVATE(STELLA_PAYOUT, stella_payout_device, stella_payout_device, "stella_payout", "Stella coin payout unit")

stella_payout_device::stella_payout_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock) :
	device_t(mconfig, STELLA_PAYOUT, tag, owner, clock)
{
}

void stella_payout_device::device_start()
{
	for (auto &timer : m_timer)
		timer = timer_alloc(FUNC(stella_payout_device::coin_travel), this);

	save_item(NAME(m_ejectors));
	save_item(NAME(m_barriers));
}

void stella_payout_device::device_reset()
{
	for (auto *timer : m_timer)
		timer->enable(false);

	m_ejectors = 0;
	m_barriers = 0;
}

uint8_t stella_payout_device::eject_w(uint8_t data)
{
	// A high AW latch bit turns on the transistor that pulls the ejector pin low.
	const uint8_t rising = (data & 0x0f) & ~m_ejectors;
	m_ejectors = data & 0x0f;
	for (unsigned channel = 0; channel < std::size(m_timer); ++channel)
		if (BIT(rising, channel) && !m_timer[channel]->enabled())
			m_timer[channel]->adjust(attotime::from_msec(10), channel); // MEGA 21 Point waits less than 20 ms

	return rising;
}

TIMER_CALLBACK_MEMBER(stella_payout_device::coin_travel)
{
	const uint8_t mask = 1 << param;
	m_barriers ^= mask;
	if (m_barriers & mask)
		m_timer[param]->adjust(attotime::from_msec(40), param);
}

// Wheel motor with its index light barrier. The step count and the optical disc are
// derived from the position tracking in the programs, not measured on real wheels.
class stella_wheel_device : public device_t
{
public:
	enum class disc : uint8_t
	{
		LIGHT_MARK, // one opening at the index position
		DARK_MARK,  // one flag at the index position
		NARROW_MARK, // one flag that is only one step wide
		SLOTTED     // an opening every eight steps, with a wider one at the index position
	};

	template <typename T>
	stella_wheel_device(const machine_config &mconfig, T &&tag, device_t *owner, unsigned steps, disc type) :
		stella_wheel_device(mconfig, std::forward<T>(tag), owner, uint32_t(0))
	{
		m_steps = steps;
		m_disc = type;
	}
	stella_wheel_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);

	void phase_w(uint8_t data); // two coils, one step for each quadrature transition
	void step_w(int state);     // single line, one step for each edge
	int index_r() const;

protected:
	void device_start() override ATTR_COLD;

private:
	void advance(int steps);

	output_finder<> m_pos_out;
	uint16_t m_steps = 48;
	disc m_disc = disc::LIGHT_MARK;
	uint16_t m_pos = 0;
	uint8_t m_lines = 0;
};

DEFINE_DEVICE_TYPE_PRIVATE(STELLA_WHEEL, stella_wheel_device, stella_wheel_device, "stella_wheel", "Stella wheel")

stella_wheel_device::stella_wheel_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock) :
	device_t(mconfig, STELLA_WHEEL, tag, owner, clock),
	m_pos_out(*this, "pos")
{
}

void stella_wheel_device::device_start()
{
	save_item(NAME(m_pos));
	save_item(NAME(m_lines));
}

void stella_wheel_device::advance(int steps)
{
	m_pos = (m_pos + m_steps + steps) % m_steps;
	m_pos_out = m_pos;
}

void stella_wheel_device::phase_w(uint8_t data)
{
	// The programs step through 0, 1, 3, 2.
	static constexpr uint8_t PHASE[4] = { 0, 1, 3, 2 };
	const uint8_t delta = (PHASE[data & 3] - PHASE[m_lines & 3]) & 3;
	m_lines = data & 3;
	if (delta == 1)
		advance(1);
	else if (delta == 3)
		advance(-1);
}

void stella_wheel_device::step_w(int state)
{
	if (state != m_lines)
	{
		m_lines = state;
		advance(1);
	}
}

int stella_wheel_device::index_r() const
{
	switch (m_disc)
	{
	case disc::DARK_MARK:
		return m_pos >= 3;
	case disc::NARROW_MARK:
		return m_pos != 0;
	case disc::SLOTTED:
		return (m_pos % 8) < ((m_pos < 8) ? 6 : 2);
	default:
		return m_pos < 6;
	}
}

class stella8085_state : public driver_device
{
public:
	stella8085_state(const machine_config &mconfig, device_type type, const char *tag) :
		driver_device(mconfig, type, tag),
		m_maincpu(*this, "maincpu"),
		m_uart(*this, "muart"),
		m_rs232(*this, "rs232"),
		m_kdc(*this, "kdc"),
		m_payout(*this, "payout"),
		m_motor(*this, "motor%u", 0U),
		m_wheel(*this, "wheel%u", 0U),
		m_tz(*this, "TZ%u", 0U),
		m_coin(*this, "COIN"),
		m_dsw(*this, "DSW"),
		m_digits(*this, "digit%u", 0U),
		m_lamps(*this, "lamp%u%u", 0U, 0U),
		m_counters(*this, "counter%u", 0U),
		m_bus_digits(*this, "bdigit%u", 0U),
		m_beep(*this, "beeper")
	{ }

	void dicemstr(machine_config &config) ATTR_COLD;
	void doppelpot(machine_config &config) ATTR_COLD;
	void excellent(machine_config &config) ATTR_COLD;
	void herzas(machine_config &config) ATTR_COLD;
	void juwel(machine_config &config) ATTR_COLD;
	void kniffi(machine_config &config) ATTR_COLD;
	void macao(machine_config &config) ATTR_COLD;
	void mastro(machine_config &config) ATTR_COLD;
	void mmax(machine_config &config) ATTR_COLD;
	void rasant(machine_config &config) ATTR_COLD;
	void sesam(machine_config &config) ATTR_COLD;
	void superpro(machine_config &config) ATTR_COLD;
	void treffasm(machine_config &config) ATTR_COLD;

	void init_treffasm() ATTR_COLD;
	DECLARE_INPUT_CHANGED_MEMBER(dip_changed);
	ioport_value coin_lim_r() const;
	ioport_value coin_lig_r() const;
	ioport_value coin_lia_r() const;
	ioport_value disc2000_lig_r() const;
	ioport_value disc2000_lia_r() const;
	ioport_value dicemstr_lia_r() const;
	ioport_value electronic_lim_r() const;
	ioport_value electronic_lia_r() const;
	ioport_value dual_lia_r() const;
	ioport_value key_return_r() const;
	ioport_value emitter_r() const { return !m_short_test; }
	template <unsigned Counter> ioport_value counter_not_zero_r() const;

protected:
	void machine_start() override ATTR_COLD;
	void machine_reset() override ATTR_COLD;

	void mainboard(machine_config &config, const XTAL &clock) ATTR_COLD;
	void board_4087(machine_config &config) ATTR_COLD;
	void board_4109(machine_config &config) ATTR_COLD;
	void coded_wheels(machine_config &config) ATTR_COLD;
	void phase_wheels(machine_config &config, unsigned steps, stella_wheel_device::disc type) ATTR_COLD;
	void card_wheels(machine_config &config, unsigned count) ATTR_COLD;

private:
	uint8_t m_digit = 0U;
	uint8_t m_kbd_sl = 0x00;
	bool m_kbd_bd = false;
	uint8_t m_optic = 0x00;

	// coin acceptor sequencer: an IPT_COIN press is replayed as the light-barrier
	// sequence the firmware validates for the selected coin unit.
	uint8_t m_coin_seq = 0;       // 0 = idle, otherwise the current step
	uint8_t m_coin_lim = 0;       // LIM denomination bit for the coin being inserted
	// Physical RL levels: lines idle HIGH, a coin/eject pulses them LOW (the i8279
	// inverts for the firmware). These hold which line is currently pulled low.
	uint8_t m_coin_keys = 0;      // previous IPT_COIN key state, for edge detection

	bool m_short_test = true;     // coin-barrier self-test state, controlled by port A D6

	uint16_t m_count[3] = { 0, 0, 0 };  // G/M/S up-down counter values (excellent layout)
	uint8_t m_io71_last = 0;            // previous io71 value, for counter coil edge detection

	uint8_t m_wheel_bank = 0;           // Mega Max wheel light barrier selection

	bool m_is_4087 = false;

	uint8_t m_bus_last = 0;          // last value written to the display bus
	uint16_t m_bus_shift[2][5] = { }; // display shift registers, per group and data line

	required_device<i8085a_cpu_device> m_maincpu;
	required_device<i8256_device> m_uart;
	required_device<rs232_port_device> m_rs232;
	required_device<i8279_device> m_kdc;
	required_device<stella_payout_device> m_payout;
	optional_device_array<stepper_device, 5> m_motor;
	optional_device_array<stella_wheel_device, 6> m_wheel;
	required_ioport_array<8> m_tz;
	required_ioport m_coin;
	required_ioport m_dsw;
	output_finder<16> m_digits;
	output_finder<8, 8> m_lamps;
	output_finder<3> m_counters;
	output_finder<40> m_bus_digits;
	required_device<beep_device> m_beep;
	emu_timer *m_sound_timer;
	emu_timer *m_coin_timer;
	emu_timer *m_rst55_timer;     // 556+4040+4051 chain -> CD4013 -> RST5.5 note-advance clock
	emu_timer *m_rst55_ack_timer;  // compatibility timing for boards without verified latch wiring
	bool m_rst55_latched = false;
	attotime m_sound_count_start;
	uint8_t m_sound_data = 0;     // last value latched by ICH6
	uint8_t m_snd_chan = 0;       // 4051 channel = sound byte bits 4,5 = note-advance rate

	void sound_clock_start();
	void sound_clock_select();
	void update_rst55();
	void update_tone();
	void update_dip_switches();

	void large_program_map(address_map &map) ATTR_COLD;
	void treffasm_opcodes_map(address_map &map) ATTR_COLD;
	void program_4087_map(address_map &map) ATTR_COLD;
	void program_4040_map(address_map &map) ATTR_COLD;
	void io_map(address_map &map) ATTR_COLD;
	void io_4040_map(address_map &map) ATTR_COLD;
	void io_4109_map(address_map &map) ATTR_COLD;
	void treffasm_io_map(address_map &map) ATTR_COLD;

	// I8256 ports
	uint8_t lw_r(); //P1.0-P1.3
	void machine1_w(uint8_t data);
	void machine2_w(uint8_t data);
	void update_optics();
	uint8_t wheel_index_r();
	uint8_t wheel_index_mux_r();
	void wheel_phase_w(uint8_t data);
	void wheel_phase5_w(uint8_t data);
	void sesam_motor_w(uint8_t data);
	void sesam_motor5_w(uint8_t data);
	void wheel_step_w(uint8_t data);

	// coin acceptor
	TIMER_CALLBACK_MEMBER(coin_seq_tick);

	// I8279 Interface
	uint8_t kbd_rl_r();
	void kbd_sl_w(uint8_t data);
	void kbd_bd_w(uint8_t data);
	void disp_w(uint8_t data);
	void output_digit(uint8_t i, uint8_t data);

	void io00(uint8_t data) ATTR_COLD;
	void io70(uint8_t data) ATTR_COLD;
	void io71(uint8_t data) ATTR_COLD;
	void sounddev(uint8_t data) ATTR_COLD;
	void display_bus_w(uint8_t data);
	uint8_t io9r() ATTR_COLD;
	void io9w(uint8_t data) ATTR_COLD;

	void makesound(uint8_t tone, uint8_t octave, int duration_ms);
	int soundfreq(uint8_t channel, uint8_t octave);
	TIMER_CALLBACK_MEMBER(sound_stop);
	TIMER_CALLBACK_MEMBER(rst55_tick);
	TIMER_CALLBACK_MEMBER(rst55_ack_tick);
	IRQ_CALLBACK_MEMBER(legacy_sound_irq_ack);
};

// Note-advance rate for the RST5.5 sound interrupt: a 556 -> 4040 -> 4051 chain
// (selected by the sound byte's D4/D5) clocks the CD4013 flip-flop on RST5.5.
// The 1:2:4:8 ratio follows the 4040 taps. TODO: the absolute values are estimates.
// The 4087 schematic has R122 = 1M, R121 = 220K and C121 = 1uF, which gives an
// implausible 0.9 s per 4040 clock. Measure ICL10 pin 5 or C121 on a real board.
static constexpr int SND_PERIOD_US[4] = { 60000, 120000, 240000, 480000 };

void stella8085_state::machine_start()
{
	m_sound_timer = timer_alloc(FUNC(stella8085_state::sound_stop), this);
	m_coin_timer = timer_alloc(FUNC(stella8085_state::coin_seq_tick), this);
	m_rst55_timer = timer_alloc(FUNC(stella8085_state::rst55_tick), this);
	m_rst55_ack_timer = timer_alloc(FUNC(stella8085_state::rst55_ack_tick), this);

	save_item(NAME(m_digit));
	save_item(NAME(m_kbd_sl));
	save_item(NAME(m_sound_data));
	save_item(NAME(m_snd_chan));
	save_item(NAME(m_rst55_latched));
	save_item(NAME(m_sound_count_start));
	save_item(NAME(m_optic));
	save_item(NAME(m_coin_seq));
	save_item(NAME(m_coin_lim));
	save_item(NAME(m_coin_keys));
	save_item(NAME(m_short_test));
	save_item(NAME(m_count));
	save_item(NAME(m_io71_last));
	save_item(NAME(m_wheel_bank));
	save_item(NAME(m_bus_last));
	save_item(NAME(m_bus_shift));
	machine().save().register_postload(save_prepost_delegate(FUNC(stella8085_state::update_dip_switches), this));
}

void stella8085_state::machine_reset()
{
	m_kbd_sl = 0;
	m_coin_timer->adjust(attotime::never);
	m_coin_seq = 0;
	m_sound_timer->adjust(attotime::never);
	// Reset clears the three output latches. This leaves the acceptor ground
	// disconnected, the coin gate locked and the speaker unmuted.
	io70(0);
	io71(0);
	sounddev(0);
	m_rst55_ack_timer->adjust(attotime::never);
	sound_clock_start();
	update_dip_switches();
}

INPUT_CHANGED_MEMBER(stella8085_state::dip_changed)
{
	update_dip_switches();
}

void stella8085_state::update_dip_switches()
{
	const uint8_t switches = m_dsw->read();
	m_maincpu->set_input_line(INPUT_LINE_HALT, BIT(switches, 1) ? ASSERT_LINE : CLEAR_LINE);
	m_maincpu->set_input_line(INPUT_LINE_RESET, BIT(switches, 2) ? ASSERT_LINE : CLEAR_LINE);
	kbd_sl_w(m_kbd_sl);
	update_rst55();
}

void stella8085_state::large_program_map(address_map &map)
{
	map(0x0000, 0x7fff).rom(); // ICE6
	map(0x8000, 0x9fff).ram().share("nvram"); // ICC6
	map(0xa000, 0xffff).rom(); // ICD6
}

void stella8085_state::treffasm_opcodes_map(address_map &map)
{
	map(0x0000, 0x7fff).rom().region("opcodes", 0);
	map(0x8000, 0x9fff).ram().share("nvram");
	map(0xa000, 0xffff).rom().region("opcodes", 0xa000);
}

void stella8085_state::program_4087_map(address_map &map)
{
	map(0x0000, 0x8fff).rom(); // ICE6, ICD6, ICC5
	// ICF5 selects the 64-byte RTC across 0x9000-0x9fff.
	map(0x9000, 0x903f).mirror(0x0fc0).rw("rtc", FUNC(mc146818_device::read_direct), FUNC(mc146818_device::write_direct));
	// ICE5 selects ICC6 across 0xc000-0xffff. The CXK5816 only decodes A0-A10.
	map(0xc000, 0xc7ff).mirror(0x3800).ram().share("nvram");
}

void stella8085_state::program_4040_map(address_map &map)
{
	map(0x0000, 0x4fff).rom();
	map(0x5000, 0x5fff).ram().share("nvram");
	map(0x6000, 0x633f).rw("rtc", FUNC(mc146818_device::read_direct), FUNC(mc146818_device::write_direct));
	map(0x7000, 0x7fff).rom();
}

void stella8085_state::io_map(address_map &map)
{
	map(0x00, 0x00).w(FUNC(stella8085_state::io00));
	map(0x50, 0x51).mirror(0x0e).rw(m_kdc, FUNC(i8279_device::read), FUNC(i8279_device::write)); // ICF5 selects 0x50-0x5f
	map(0x60, 0x6f).rw(m_uart, FUNC(i8256_device::read), FUNC(i8256_device::write));
	map(0x70, 0x70).w(FUNC(stella8085_state::io70));
	map(0x71, 0x71).w(FUNC(stella8085_state::io71));
	map(0x72, 0x72).w(FUNC(stella8085_state::sounddev));
	map(0x73, 0x73).nopw(); // programs contain vestigial code to configure the PPI used on earlier boards
	// map(0x80, 0x8f) //Y8 ICC5 empty socket
	map(0x90, 0x9f).rw(FUNC(stella8085_state::io9r),FUNC(stella8085_state::io9w)); // Y9 also selects the 4087's RTC, but that only gets memory strobes, so I/O has no effect
}

void stella8085_state::io_4040_map(address_map &map)
{
	map(0x00, 0x00).w(FUNC(stella8085_state::io00));
	map(0x70, 0x73).rw("ppi", FUNC(i8255_device::read), FUNC(i8255_device::write));
	map(0x80, 0x81).rw(m_kdc, FUNC(i8279_device::read), FUNC(i8279_device::write));
	map(0x90, 0x9f).rw(m_uart, FUNC(i8256_device::read), FUNC(i8256_device::write));
}

void stella8085_state::io_4109_map(address_map &map)
{
	io_map(map);
	// The programs probe register 0xE for an RTC with 8-bit registers first, and
	// fall back to the RTC62421 when the upper nibble can't be written.
	map(0x00, 0x0f).rw("rtc", FUNC(rtc62421_device::read), FUNC(rtc62421_device::write));
}

void stella8085_state::treffasm_io_map(address_map &map)
{
	io_4109_map(map);
	map(0x73, 0x73).w(FUNC(stella8085_state::display_bus_w));
}

/*********************************************
*      I8256 Ports controlling the wheels    *
*                                            *
*********************************************/

// Each wheel is spun by a 2-phase stepper and read back by a coded optical disc on
// its index light barrier (P1.0-P1.3); the per-wheel disc is in DISC_PATTERN.
uint8_t stella8085_state::lw_r()
{
	// P1.0-P1.3 LIW1-4 wheel index optics (active high), P1.4/P1.5 M5A/M5B out,
	// P1.6 always low, P1.7 LIW5
	return 0x30 | (m_optic & 0x8f);
}

// Coded optical disc per wheel, captured from real disc2000 hardware.
// The left (wheel 1) and right (wheel 2) wheels are physically identical discs.
// #...#...#...#..###..#...#...#...#...#...#...#...
static constexpr uint64_t DISC_LR =
	(1ULL<<0)|(1ULL<<4)|(1ULL<<8)|(1ULL<<12)|(1ULL<<15)|(1ULL<<16)|(1ULL<<17)|
	(1ULL<<20)|(1ULL<<24)|(1ULL<<28)|(1ULL<<32)|(1ULL<<36)|(1ULL<<40)|(1ULL<<44);

// The disc is mounted one optic step before the stepper's electrical home, so the
// optic the firmware samples is the disc rotated back by one step. The wheel motor
// self-test relies on the optic toggling when it steps off home; without the offset
// it reads dark both before and after and reports all motors faulty.
static constexpr int DISC_OPTIC_OFFSET = 47; // -1 (mod 48)

static constexpr uint64_t DISC_PATTERN[5] =
{
	DISC_LR, // wheel 1 (left)
	DISC_LR, // wheel 2 (right)
	DISC_LR,
	DISC_LR,
	DISC_LR
};

void stella8085_state::update_optics()
{
	// each wheel's light barrier follows its coded disc as it turns; the reel position
	// (0..95 half-steps) maps to the 48-step disc table. LIW1-4 are P1.0-3, LIW5 is P1.7.
	static constexpr int optic_bit[5] = { 0, 1, 2, 3, 7 };
	for (unsigned n = 0; n < 5; n++)
	{
		const int step = ((m_motor[n]->get_position() >> 1) + DISC_OPTIC_OFFSET) % 48;
		if (BIT(DISC_PATTERN[n], step))
			m_optic |= (1 << optic_bit[n]);
		else
			m_optic &= ~(1 << optic_bit[n]);
	}
}

void stella8085_state::machine1_w(uint8_t data)
{
	// each wheel is a 2-phase stepper motor driven by two coils:
	// P2.0/P2.1 -> motor 1, P2.2/P2.3 -> motor 2, P2.4/P2.5 -> motor 3, P2.6/P2.7 -> motor 4
	m_motor[0]->update( data       & 0x03);
	m_motor[1]->update((data >> 2) & 0x03);
	m_motor[2]->update((data >> 4) & 0x03);
	m_motor[3]->update((data >> 6) & 0x03);

	update_optics();

	// refresh the reel position/scroll outputs so the layout discs animate
	for (auto &motor : m_motor)
		motor->draw();
}

void stella8085_state::machine2_w(uint8_t data)
{
	m_motor[4]->update((data >> 4) & 0x03);

	update_optics();

	// refresh the reel position/scroll outputs so the layout discs animate
	for (auto &motor : m_motor)
		motor->draw();
}

uint8_t stella8085_state::wheel_index_r()
{
	// same connections as lw_r
	uint8_t data = 0x70;
	for (unsigned n = 0; n < 5; n++)
		if (m_wheel[n].found() && m_wheel[n]->index_r())
			data |= 1 << ((n == 4) ? 7 : n);
	return data;
}

uint8_t stella8085_state::wheel_index_mux_r()
{
	// P2.6 selects which three of the six light barriers are connected to P1.0-P1.2.
	// P1.7 is the data input of a serial interface that uses P2.6 and P2.7 as outputs.
	uint8_t data = 0xf8;
	for (unsigned n = 0; n < 3; n++)
		data |= m_wheel[m_wheel_bank + n]->index_r() << n;
	return data;
}

void stella8085_state::wheel_phase_w(uint8_t data)
{
	for (unsigned n = 0; n < 4; n++)
		m_wheel[n]->phase_w(BIT(data, n * 2, 2));
}

void stella8085_state::wheel_phase5_w(uint8_t data)
{
	m_wheel[4]->phase_w(BIT(data, 4, 2));
}

void stella8085_state::sesam_motor_w(uint8_t data)
{
	for (unsigned n = 0; n < 3; n++)
		m_wheel[n]->phase_w(BIT(data, n * 2, 2));
	m_wheel[3]->step_w(BIT(data, 6));
}

void stella8085_state::sesam_motor5_w(uint8_t data)
{
	m_wheel[4]->step_w(BIT(data, 4));
}

void stella8085_state::wheel_step_w(uint8_t data)
{
	for (unsigned n = 0; n < m_wheel.size(); n++)
		if (m_wheel[n].found())
			m_wheel[n]->step_w(BIT(data, n));
	m_wheel_bank = BIT(data, 6) ? 0 : 3;
}

/*********************************************
*      I8279 Keyboard-Disply Interface       *
*                                            *
*********************************************/

void stella8085_state::kbd_sl_w(uint8_t data)
{
	m_kbd_sl = data;

	// SL3 connected through CD4093 NAND to DIP switch connected to RST75
	if (BIT(m_dsw->read(), 0))
		m_maincpu->set_input_line(I8085_RST75_LINE, BIT(data,3) ? CLEAR_LINE : ASSERT_LINE);
	else
		m_maincpu->set_input_line(I8085_RST75_LINE, CLEAR_LINE);
}

void stella8085_state::kbd_bd_w(uint8_t data)
{
	m_kbd_bd = data;
}

uint8_t stella8085_state::kbd_rl_r()
{
	// The 8279 is in 16-character display mode, so its scan counter runs 0-15,
	// but only 8 sensor rows (TZ0-TZ7) exist - mask the scan line to 8.
	const uint8_t row = m_kbd_sl & 7;

	// Row 1 = coin acceptor. The coin inputs only trigger the sequencer, which
	// replays the light barrier levels while the coin passes.
	if (row == 1)
	{
		const uint8_t keys = m_coin->read();
		const uint8_t pressed = keys & ~m_coin_keys;
		m_coin_keys = keys;
		if (!m_short_test && pressed && m_coin_seq == 0)
		{
			m_coin_lim = pressed & (~pressed + 1); // a single denomination
			m_coin_seq = 1;
			m_coin_timer->adjust(attotime::zero);
		}
	}

	// This returns the physical RL pin levels; the i8279 inverts them into its sensor
	// RAM (rl = in_rl ^ 0xff, see i8279.cpp), so the firmware reads the complement.
	// On the 4087, a high level on an input line closes a 4066 switch that pulls RL low.
	return m_tz[row]->read();
}

ioport_value stella8085_state::coin_lim_r() const
{
	// LiM are the upper denomination barriers, high until a coin blocks one
	const uint8_t upper = (m_coin_seq == 2) ? m_coin_lim : 0;
	return m_short_test ? 0x0f : (0x0f & ~upper);
}

ioport_value stella8085_state::coin_lig_r() const
{
	return m_short_test || m_coin_seq < 2;
}

ioport_value stella8085_state::coin_lia_r() const
{
	// LiA is the lower coin-entry barrier (Disc 3000 manual, pp. 29 and 56).
	// With the acceptor powered, the four tube and overflow returns idle low.
	const uint8_t lower = m_coin_seq == 3 ? m_coin_lim : 0;
	return m_short_test ? 0xff : (0x0f & ~(m_payout->barriers() | lower));
}

ioport_value stella8085_state::key_return_r() const
{
	// Rueckgabe, STR and NF switch the common return line (ZE5) from 0 V to +12 V,
	// which pulls RL5 low.
	return !(m_tz[0]->read() & 0x98);
}

template <unsigned Counter>
ioport_value stella8085_state::counter_not_zero_r() const
{
	// The barrier is dark at the zero position, or whenever its emitter is unpowered.
	return !m_short_test && m_count[Counter] != 0;
}

ioport_value stella8085_state::disc2000_lig_r() const
{
	// LiG is at +12 V until a coin blocks it, after the LiM pulse.
	return m_short_test || m_coin_seq >= 3;
}

ioport_value stella8085_state::disc2000_lia_r() const
{
	// LiA are the payout barriers. They are at +12 V until an ejected coin blocks them.
	// The Disc 2000 firmware checks them at 0x4934-0x4967.
	return m_short_test ? 0xef : m_payout->barriers();
}

ioport_value stella8085_state::dicemstr_lia_r() const
{
	// Bits 0-3 are the lower coin barriers, which are high until a coin blocks one. The
	// program only accepts a coin if it blocks the barrier for a short time. Bits 4-7 are
	// the payout barriers.
	const uint8_t lower = (m_coin_seq == 3) ? m_coin_lim : 0;
	return m_short_test ? 0xff : (m_payout->barriers() << 4 | (0x0f & ~lower));
}

ioport_value stella8085_state::electronic_lim_r() const
{
	// Lower coin barriers. A coin blocks its barrier on TZ2 first, then both, then only
	// this one. The programs reject any other order.
	return m_short_test ? 0x0f : (m_coin_seq >= 3) ? m_coin_lim : 0;
}

ioport_value stella8085_state::electronic_lia_r() const
{
	// Bits 0-3 are the upper coin barriers, which also see the coins that are paid out.
	// Bit 5 removes the coin from the tube again, so it is probably the cash box barrier.
	// The programs detect this acceptor by the low level on bits 6 and 7.
	const uint8_t upper = (m_coin_seq == 2 || m_coin_seq == 3) ? m_coin_lim : 0;
	return m_short_test ? 0x6f : (m_payout->barriers() | upper);
}

ioport_value stella8085_state::dual_lia_r() const
{
	// Bits 0-3 are the upper coin barriers and bits 4-7 are the payout barriers
	const uint8_t upper = (m_coin_seq == 2 || m_coin_seq == 3) ? m_coin_lim : 0;
	return m_short_test ? 0xff : (m_payout->barriers() << 4 | upper);
}

TIMER_CALLBACK_MEMBER(stella8085_state::coin_seq_tick)
{
	// Approximate the time taken for a coin to pass each barrier.
	switch (m_coin_seq)
	{
	case 1: // coin passing the upper denomination barrier
		m_coin_seq = 2;
		m_coin_timer->adjust(attotime::from_msec(40));
		break;
	case 2: // coin reaches the lower denomination barrier
		m_coin_seq = 3;
		m_coin_timer->adjust(attotime::from_msec(60));
		break;
	case 3: // lower barrier clears while the last part of the coin passes LIG
		m_coin_seq = 4;
		m_coin_timer->adjust(attotime::from_msec(20));
		break;
	default: // coin has fully passed - back to idle (all lines high)
		m_coin_seq = 0;
		break;
	}
}

void stella8085_state::disp_w(uint8_t data)
{
	if (m_kbd_sl < 8)
	{
		for (int i = 0; i < 8; i++)
		{
			bool lamp_value = BIT(data, i);
			m_lamps[m_kbd_sl][i] = lamp_value;
		}
	}
	else
	{
		output_digit(m_kbd_sl, data);
	}
}

// Treff As drives its point displays through port 0x73. D1 is a common clock and D2 and
// D7 select one of two groups of shift registers. D0 and D3-D6 are five data lines, each
// feeding a 16-bit chain that drives a multiplexed four-digit display. The program changes
// the data while the clock is high, so the registers shift on the falling edge. The latch
// is assumed to follow the falling edge of the group select.
// TODO: the routine at 0x004c also clocks 16 bits into D3-D6 with neither group selected
// and strobes 8256 P2.6 around it. This is probably a lamp driver and is not emulated.
// The program sends the segments of two digits and two digit select bits in each frame:
//   bits 15-9: first digit c, d, e, g, f, a, b
//   bit 8:     high for the second and fourth digit, low for the first and third
//   bits 6-0:  second digit f, a, b, g, d, e, c
void stella8085_state::display_bus_w(uint8_t data)
{
	static constexpr uint8_t SELECT[2] = { 2, 7 };
	static constexpr uint8_t LINE[5] = { 0, 3, 4, 5, 6 };

	const uint8_t falling = m_bus_last & ~data;
	m_bus_last = data;

	for (unsigned group = 0; group < 2; group++)
	{
		if (BIT(falling, 1) && BIT(data, SELECT[group]))
			for (unsigned line = 0; line < 5; line++)
				m_bus_shift[group][line] = (m_bus_shift[group][line] << 1) | BIT(data, LINE[line]);

		if (BIT(falling, SELECT[group]))
		{
			for (unsigned line = 0; line < 5; line++)
			{
				const uint16_t bits = m_bus_shift[group][line];
				const unsigned digit = (group * 5 + line) * 4 + BIT(bits, 8);
				m_bus_digits[digit] = bitswap<7>(bits, 12, 11, 13, 14, 15, 9, 10);
				m_bus_digits[digit + 2] = bitswap<7>(bits, 3, 6, 1, 2, 0, 4, 5);
			}
		}
	}
}

void stella8085_state::output_digit(uint8_t i, uint8_t data)
{
	// Seven-segment encoding for digits 0-9 (abcdefg, no decimal point)
	static const uint8_t bcd_to_7seg[16] =
	{
		0x3f, // 0: 0b00111111
		0x06, // 1: 0b00000110
		0x5b, // 2: 0b01011011
		0x4f, // 3: 0b01001111
		0x66, // 4: 0b01100110
		0x6d, // 5: 0b01101101
		0x7d, // 6: 0b01111101
		0x07, // 7: 0b00000111
		0x7f, // 8: 0b01111111
		0x6f, // 9: 0b01101111

		0x77, // A: 0b01110111
		0x7c, // B: 0b01111100
		0x39, // C: 0b00111001
		0x5e, // D: 0b01011110
		0x79, // E: 0b01111001
		0x71  // F: 0b01110001
	};

	if (i > 7)
	{
		uint8_t cash = data & 0x0f;    // OUT B: main display
		uint8_t service = data >> 4;   // OUT A: service display

		m_digits[i - 8] = bcd_to_7seg[cash];
		m_digits[i] = bcd_to_7seg[service];
	}
}

TIMER_CALLBACK_MEMBER(stella8085_state::sound_stop)
{
	m_beep->set_state(0);
}

void stella8085_state::io00(uint8_t data)
{
	//old boards
}

uint8_t stella8085_state::io9r()
{
	return 0xff; //old boards
}

void stella8085_state::io9w(uint8_t data)
{
	//old boards
}

void stella8085_state::io70(uint8_t data)
{
	const uint8_t ejected = m_payout->eject_w(data);

	const bool AW1 = BIT(data,0);
	const bool AW2 = BIT(data,1);
	const bool AW3 = BIT(data,2);
	const bool AW4 = BIT(data,3);
	const bool MP = BIT(data,4);
	const bool SZ = BIT(data,5);
	const bool D6 = BIT(data,6); // high on startup
	const bool PA7 = BIT(data,7);

	if (ejected)
		popmessage("eject %d%d%d%d MP %d SZ %d D6 %d PA7 %d\n", AW4,AW3,AW2,AW1,MP,SZ,D6,PA7);

	// Energizing the magnet releases the coin gate.
	machine().bookkeeping().coin_lockout_global_w(!MP);
	machine().bookkeeping().coin_counter_w(0,AW1); // coin eject
	machine().bookkeeping().coin_counter_w(1,AW2);
	machine().bookkeeping().coin_counter_w(2,AW3);
	machine().bookkeeping().coin_counter_w(3,AW4);
	machine().bookkeeping().coin_counter_w(5,SZ); // game counter

	// On the 4087, D6 turns on TR65 to ground the coin acceptor. The short
	// test turns TR65 off, which changes the levels read in kbd_rl_r.
	// The same ground feeds the emitters on the TASTEN and counter connectors. The
	// mechanical buttons used by the Disc games switch +12 V and are not affected.
	m_short_test = !D6;
}

void stella8085_state::io71(uint8_t data)
{
	//const bool GONG = BIT(data,1);
	const bool DG = BIT(data,2);
	const bool UG = BIT(data,3);
	const bool DS = BIT(data,4);
	const bool US = BIT(data,5);
	const bool DM = BIT(data,6);
	const bool UM = BIT(data,7);

	const uint8_t rising = data & ~m_io71_last;
	m_io71_last = data;
	// On the 4087, D0 clocks ICF4-2A. Its Q sets ICF4-2B, dropping RST5.5
	// and releasing the counters. ICF4-2B's Q holds A reset while counting.
	if (m_is_4087 && BIT(rising, 0) && m_rst55_latched)
		sound_clock_start();

	// DG (bit2, ICJ6 Q6) drives a muting circuit that suppresses speaker crackle
	m_beep->set_output_gain(ALL_OUTPUTS,!DG);

	/*
	if (GONG)
		popmessage("GONG");*/
	if (US)
		LOG("activating US\n");
	if (UG || DS || DM || UM)
		LOG("UG %d DS %d DM %d UM %d\n", UG,DS,DM,UM);

	// G/M/S up-down counters, shown on the bahia layout's three simplecounters.
	// Each register has a separate up and down coil: a rising edge on the up coil
	// increments it, on the down coil decrements it (clamped to the counter range).
	//   counter0 = G (UG/DG) -> ten_pf_counter (0.10 DM per count)
	//   counter1 = M (UM/DM) -> dm_counter (Munzspeicher)
	//   counter2 = S (US/DS) -> sp_counter (Sonderspiele)
	static const struct { uint8_t up_bit, down_bit; uint16_t max; } s_coils[3] =
	{
		{ 3, 2,  99 }, // G
		{ 7, 6, 999 }, // M
		{ 5, 4,  99 }, // S
	};
	for (int i = 0; i < 3; i++)
	{
		if (BIT(rising, s_coils[i].up_bit) && m_count[i] < s_coils[i].max)
			m_count[i]++;
		if (BIT(rising, s_coils[i].down_bit) && m_count[i] > 0)
			m_count[i]--;
		// The two-digit Geldspeicher display advances in 10 Pfennig steps and
		// rolls over after 90 Pfennig, independently of its stored value.
		m_counters[i] = (i == 0) ? ((m_count[i] * 10) % 100) : m_count[i];
	}
}

void stella8085_state::sounddev(uint8_t data)
{
	LOG("sound %02X (%s)\n", data, machine().describe_context());
	// OUT 0x72 is latched by ICH6 into SOUND_D0..D7: D0-D3 = note (4067 channel),
	// D4-D5 = note-advance tap, D6-D7 = octave (S50240 clock divider).
	m_sound_data = data;
	const uint8_t tone = data & 0x0f;
	const uint8_t octave = (data >> 6) & 0x03;
	const uint8_t channel = (data >> 4) & 0x03;
	if (channel != m_snd_chan)
	{
		m_snd_chan = channel;
		if (m_is_4087 && !m_rst55_latched)
			sound_clock_select();
	}
	if (m_is_4087)
		update_tone();
	else
		makesound(tone, octave, SND_PERIOD_US[m_snd_chan] / 1000);
}

void stella8085_state::update_tone()
{
	// ICF4-2B enables the 4067 from the D0 strobe until the selected 4040 tap rises.
	// Only 4067 channels 1-12 are connected, so 0 and 13-15 are silent.
	const uint8_t tone = m_sound_data & 0x0f;
	const bool enable = !m_rst55_latched && tone >= 1 && tone <= 12;
	if (enable)
		m_beep->set_clock(soundfreq(tone, m_sound_data >> 6));
	m_beep->set_state(enable);
}

void stella8085_state::makesound(uint8_t tone, uint8_t octave, int duration_ms)
{
	// Only 4067 channels 1-12 are semitones; channel 0 is a rest. Channels 13-15 are
	// the firmware's 0xFF idle spray between notes - ignore so the note rings out.
	if (tone > 12)
		return;
	if (tone == 0) // rest
	{
		m_beep->set_state(0);
		return;
	}
	int sfrq = soundfreq(tone, octave);
	LOG("sound freq %d Hz for %d ms\n", sfrq, duration_ms);
	m_beep->set_clock(sfrq);
	m_beep->set_state(1);
	// hold the note until the next one arrives; stop if the tune ended (no refresh)
	m_sound_timer->adjust(attotime::from_msec(duration_ms), 0);
}

void stella8085_state::sound_clock_start()
{
	m_rst55_latched = false;
	m_sound_count_start = machine().time();
	m_rst55_timer->adjust(attotime::from_usec(SND_PERIOD_US[m_snd_chan]));
	update_rst55();
	if (m_is_4087)
		update_tone();
}

void stella8085_state::sound_clock_select()
{
	// The 4051 selects a running 4040 output. Switching to a high tap clocks
	// the latch immediately. A low tap clocks it at that tap's next rising edge.
	const attotime elapsed = machine().time() - m_sound_count_start;
	const uint32_t half_period = SND_PERIOD_US[m_snd_chan];
	const uint64_t phase = elapsed.as_ticks(1'000'000) / half_period;
	m_rst55_timer->adjust(BIT(phase, 0)
		? attotime::zero
		: attotime::from_ticks((phase + 1) * half_period, 1'000'000) - elapsed);
}

TIMER_CALLBACK_MEMBER(stella8085_state::rst55_tick)
{
	// The selected tap clocks ICF4-2B. Its inverted output asserts RST5.5
	// and holds the 4040 counters in reset until the next D0 strobe.
	m_rst55_latched = true;
	update_rst55();
	if (m_is_4087)
		update_tone();
}

void stella8085_state::update_rst55()
{
	m_maincpu->set_input_line(I8085_RST55_LINE, m_rst55_latched && BIT(m_dsw->read(), 3) ? ASSERT_LINE : CLEAR_LINE);
}

IRQ_CALLBACK_MEMBER(stella8085_state::legacy_sound_irq_ack)
{
	if (irqline == I8085_RST55_LINE)
		m_rst55_ack_timer->adjust(attotime::from_usec(1));
	return 0;
}

TIMER_CALLBACK_MEMBER(stella8085_state::rst55_ack_tick)
{
	sound_clock_start();
}

int stella8085_state::soundfreq(uint8_t channel, uint8_t octave)
{
	// MK50240 top-octave divider ratios: one octave of 12 semitones as
	// Clock / ratio, routed to the speaker by the 4067 (ICH8) tone nibble.
	// ch 1=C9 2=B8 3=A8# 4=A8 5=G8# 6=G8 7=F8# 8=F8 9=E8 10=D8# 11=D8 12=C8#
	static const int ratio[13] = { 478, 239, 253, 268, 284, 301, 319, 338, 358, 379, 402, 426, 451 };
	if (channel < 1 || channel > 12)
		return 0;
	// CLK OUT halves the CPU input clock. ICG8-1 divides by six, and SOUND_D6/D7
	// select the divide-by-2, -4, -8 or -16 tap on ICG8-2. This assumes ICG8-2
	// ignores the short pulse during the 74LS290 reset.
	const uint32_t synth_clock = m_maincpu->clock() / (2 * 6 * (2 << octave));
	return synth_clock / ratio[channel];
}

static INPUT_PORTS_START( stella8085_service )
	PORT_START("TZ6") // TASTATUR
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_KEYPAD ) PORT_NAME("Reset")          // TS7
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_KEYPAD ) PORT_NAME("Continuous run") //     Dauerlauf
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_KEYPAD ) PORT_NAME("Game counter")   //     Spielzähler
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_KEYPAD ) PORT_NAME("Coin counter")   //     Münzspeicher
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_KEYPAD ) PORT_NAME("Hardware-Test")
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_KEYPAD ) PORT_NAME("Payout quote")   //     Auszahlquote
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_KEYPAD ) PORT_NAME("Foul")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_KEYPAD ) PORT_NAME("Win")            // TS0 Gewinn

	PORT_START("TZ7") // TASTATUR
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_KEYPAD ) PORT_NAME("Up 1,-")         // TS7 Hoch 1,-
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_KEYPAD ) PORT_NAME("Down 1,-")       //     Runter 1,-
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_KEYPAD ) PORT_NAME("Up Series")      //     Hoch Serie
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_KEYPAD ) PORT_NAME("Down Series")    //     Runter Serie
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_KEYPAD ) PORT_NAME("Up 0,10")        //     Hoch 0,10
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_KEYPAD ) PORT_NAME("Down 0,10")      //     Runter 0,10
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_KEYPAD ) PORT_NAME("Coinage")        //     Münzung
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_KEYPAD ) PORT_NAME("Initialize")     // TS0 Initialisieren
INPUT_PORTS_END

static INPUT_PORTS_START( stella8085_dip )
	PORT_START("DSW")
	PORT_DIPNAME(0x01, 0x01, "8085 RST75") PORT_DIPLOCATION("SW1:4") PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(stella8085_state::dip_changed), 0)
	PORT_DIPSETTING(0x00, DEF_STR(Off))
	PORT_DIPSETTING(0x01, DEF_STR(On))
	PORT_DIPNAME(0x02, 0x00, "8085 HOLD")  PORT_DIPLOCATION("SW1:3") PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(stella8085_state::dip_changed), 0)
	PORT_DIPSETTING(0x00, DEF_STR(Off))
	PORT_DIPSETTING(0x02, DEF_STR(On))
	PORT_DIPNAME(0x04, 0x00, "8085 Reset") PORT_DIPLOCATION("SW1:2") PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(stella8085_state::dip_changed), 0)
	PORT_DIPSETTING(0x00, DEF_STR(Off))
	PORT_DIPSETTING(0x04, DEF_STR(On))
	PORT_DIPNAME(0x08, 0x08, "8085 RST55") PORT_DIPLOCATION("SW1:1") PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(stella8085_state::dip_changed), 0)
	PORT_DIPSETTING(0x00, DEF_STR(Off))
	PORT_DIPSETTING(0x08, DEF_STR(On))
INPUT_PORTS_END

static INPUT_PORTS_START( stella8085_coin )
	PORT_START("COIN")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_COIN4 ) PORT_NAME("DM 0.10")
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_COIN3 ) PORT_NAME("DM 1.00")
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_COIN2 ) PORT_NAME("DM 2.00")
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_COIN1 ) PORT_NAME("DM 5.00")

	PORT_START("TZ1")
	PORT_BIT( 0x0f, IP_ACTIVE_HIGH, IPT_CUSTOM ) PORT_CUSTOM_MEMBER(FUNC(stella8085_state::coin_lim_r)) // LIM1-4
	PORT_BIT( 0x70, IP_ACTIVE_LOW, IPT_UNUSED ) // NC and MK
	PORT_BIT( 0x80, IP_ACTIVE_HIGH, IPT_CUSTOM ) PORT_CUSTOM_MEMBER(FUNC(stella8085_state::coin_lig_r))

	PORT_START("TZ2")
	PORT_BIT( 0xff, IP_ACTIVE_HIGH, IPT_CUSTOM ) PORT_CUSTOM_MEMBER(FUNC(stella8085_state::coin_lia_r))
INPUT_PORTS_END

static INPUT_PORTS_START( servicem )
	PORT_INCLUDE(stella8085_dip)

	PORT_START("TZ0") //TASTEN
	PORT_CONFNAME( 0x01, 0x00, "Door (Türschalter)" ) // TS
	PORT_CONFSETTING(    0x00, "Closed" )
	PORT_CONFSETTING(    0x01, "Open" )
	PORT_BIT( 0xfe, IP_ACTIVE_HIGH, IPT_UNKNOWN )

	PORT_INCLUDE(stella8085_coin)

	PORT_START("TZ3") //ZUSATZ-EINGAENGE
	PORT_BIT( 0xff, IP_ACTIVE_LOW, IPT_UNKNOWN )

	PORT_START("TZ4") //MATRIX-EINGAENGE
	PORT_BIT( 0xff, IP_ACTIVE_LOW, IPT_UNKNOWN )

	PORT_START("TZ5") //MATRIX-EINGAENGE
	PORT_BIT( 0xff, IP_ACTIVE_LOW, IPT_UNKNOWN )

	PORT_INCLUDE(stella8085_service)
INPUT_PORTS_END

static INPUT_PORTS_START( disc )
	PORT_INCLUDE(stella8085_dip)

	PORT_START("TZ0") //TASTEN
	// These are PHYSICAL RL levels; the i8279 inverts them for the firmware. Real-HW
	// rest dump (door open) = firmware reads TZ0 0xFC => physical 0x03: door(bit0) and
	// bit1 idle high, bits 2-7 idle low. Door physically reads HIGH when open, LOW
	// when closed (firmware then reads bit0=1 closed = the working play state).
	PORT_CONFNAME( 0x01, 0x00, "Door (Türschalter)" ) // TS
	PORT_CONFSETTING(    0x00, "Closed" )
	PORT_CONFSETTING(    0x01, "Open" )
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_TILT ) // SK Schlagkontakt / Read data button
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_UNKNOWN ) // LiZG on the 4087
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_GAMBLE_PAYOUT ) // Return
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_SLOT_STOP3 ) // STR
	PORT_BIT( 0x20, IP_ACTIVE_HIGH, IPT_UNKNOWN ) // LiZM on the 4087
	PORT_BIT( 0x40, IP_ACTIVE_HIGH, IPT_UNKNOWN ) // LiZS on the 4087
	PORT_BIT( 0x80, IP_ACTIVE_HIGH, IPT_START ) // NF

	PORT_INCLUDE(stella8085_coin)

	PORT_START("TZ3") //ZUSATZ-EINGAENGE
	// Physical RL (the i8279 inverts these for the firmware). Zusatzeingaenge per the
	// pinout: each input is +12V (active) or 0V. ZE5 is the common key return line
	// (gemeinsame Rueckfuehrungsltg.): 0V at rest, +12V when Rueckgabe / Teilgewinn-
	// Annahme / Spiel-starten is pressed. The Foul self-test row-3 check (FUN_1f3d:
	// RL & 0x2b == 0x20) only passes when bit5 is high and bits 0,1,3 are low at rest;
	// the old real-HW dump (reads 0x33 => physical 0xCC) was a FAULTED unit (stop2 +
	// return line flagged), so a healthy machine idles bit5 high (and bit3 low).
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_GAMBLE_LOW ) // ZE0 Risikotaste Leiter 1
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_GAMBLE_HIGH ) // ZE1 Risikotaste Leiter 2
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_UNKNOWN) // ZE2 Werbeton (original Disc only)
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_SLOT_STOP2 ) // ZE3 Stop-Scheibe 2
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_GAMBLE_BOOK ) // ZE4 Serienuebernahme
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_UNKNOWN ) // ZE5 gemeinsame Rueckfuehrungsltg der Tasten
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_UNKNOWN ) // NC
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_UNKNOWN ) // NC

	PORT_START("TZ4") //MATRIX-EINGAENGE
	PORT_BIT( 0xff, IP_ACTIVE_LOW, IPT_UNKNOWN ) // physical idle high (firmware reads 0x00)

	PORT_START("TZ5") //MATRIX-EINGAENGE
	PORT_BIT( 0xff, IP_ACTIVE_LOW, IPT_UNKNOWN ) // physical idle high (firmware reads 0x00)

	PORT_INCLUDE(stella8085_service)
INPUT_PORTS_END

// Verified against the adp pin assignments for Disc, Disc 2001 and Elite Disc. Disc 2000,
// Doppelpot and Sesam expect the same levels in their self-tests.
static INPUT_PORTS_START( disc2000 )
	PORT_INCLUDE(disc)

	PORT_MODIFY("TZ1")
	PORT_BIT( 0x80, IP_ACTIVE_HIGH, IPT_CUSTOM ) PORT_CUSTOM_MEMBER(FUNC(stella8085_state::disc2000_lig_r))

	PORT_MODIFY("TZ2")
	PORT_BIT( 0xff, IP_ACTIVE_HIGH, IPT_CUSTOM ) PORT_CUSTOM_MEMBER(FUNC(stella8085_state::disc2000_lia_r))

	PORT_MODIFY("TZ3")
	PORT_BIT( 0x20, IP_ACTIVE_HIGH, IPT_CUSTOM ) PORT_CUSTOM_MEMBER(FUNC(stella8085_state::key_return_r)) // ZE5
INPUT_PORTS_END

static INPUT_PORTS_START( elitdisc )
	PORT_INCLUDE(disc2000)

	// The firmware (0x6164-0x61fc) drives the S counter coils until this barrier reports
	// the zero position. It uses the LiZM input, not LiZS. RL5 is low at zero.
	PORT_MODIFY("TZ0")
	PORT_BIT( 0x20, IP_ACTIVE_HIGH, IPT_CUSTOM ) PORT_CUSTOM_MEMBER(FUNC(stella8085_state::counter_not_zero_r<2>))
INPUT_PORTS_END

// The following inputs were derived from the self-tests and the coin handling in the
// programs. Only their rest levels are known, so the button assignments are guesses.

// Acceptor with a second set of coin barriers
static INPUT_PORTS_START( mclub )
	PORT_INCLUDE(disc2000)

	PORT_MODIFY("TZ1")
	PORT_BIT( 0x0f, IP_ACTIVE_HIGH, IPT_CUSTOM ) PORT_CUSTOM_MEMBER(FUNC(stella8085_state::electronic_lim_r))
	PORT_BIT( 0x40, IP_ACTIVE_HIGH, IPT_UNUSED ) // MK

	PORT_MODIFY("TZ2")
	PORT_BIT( 0xff, IP_ACTIVE_HIGH, IPT_CUSTOM ) PORT_CUSTOM_MEMBER(FUNC(stella8085_state::dual_lia_r))
INPUT_PORTS_END

static INPUT_PORTS_START( m21point )
	PORT_INCLUDE(mclub)

	PORT_MODIFY("TZ0")
	PORT_CONFNAME( 0x01, 0x01, "Door (Türschalter)" ) // TS
	PORT_CONFSETTING(    0x01, "Closed" )
	PORT_CONFSETTING(    0x00, "Open" )

	PORT_MODIFY("TZ3")
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_UNKNOWN )
INPUT_PORTS_END

static INPUT_PORTS_START( mmax )
	PORT_INCLUDE(m21point)

	// light barrier buttons, high at rest
	PORT_MODIFY("TZ0")
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_CUSTOM ) PORT_CUSTOM_MEMBER(FUNC(stella8085_state::emitter_r))
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_SLOT_STOP3 ) // STR
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_START ) // NF

	PORT_MODIFY("TZ3")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_GAMBLE_LOW )
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_GAMBLE_HIGH )
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_SLOT_STOP2 )
INPUT_PORTS_END

// Acceptor with one set of coin signals and the LiG barrier on TZ2
static INPUT_PORTS_START( juwel )
	PORT_INCLUDE(disc2000)

	PORT_MODIFY("TZ1")
	PORT_BIT( 0x0f, IP_ACTIVE_HIGH, IPT_CUSTOM ) PORT_CUSTOM_MEMBER(FUNC(stella8085_state::electronic_lim_r))
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_UNUSED )

	PORT_MODIFY("TZ2")
	PORT_BIT( 0xff, IP_ACTIVE_HIGH, IPT_CUSTOM ) PORT_CUSTOM_MEMBER(FUNC(stella8085_state::electronic_lia_r))
INPUT_PORTS_END

static INPUT_PORTS_START( extrbltt )
	PORT_INCLUDE(juwel)

	PORT_MODIFY("TZ3")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_BUTTON1 )
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_BUTTON2 )
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_BUTTON3 )
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_BUTTON4 )
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_BUTTON5 )

	PORT_MODIFY("TZ4")
	PORT_BIT( 0x06, IP_ACTIVE_HIGH, IPT_UNKNOWN )
INPUT_PORTS_END

static INPUT_PORTS_START( sherzas )
	PORT_INCLUDE(extrbltt)

	PORT_MODIFY("TZ4")
	PORT_BIT( 0x07, IP_ACTIVE_HIGH, IPT_UNKNOWN )
INPUT_PORTS_END

// Treff As shares the self-test and button handling with Super Herz As.
static INPUT_PORTS_START( treffasm )
	PORT_INCLUDE(sherzas)

	PORT_MODIFY("TZ3")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_POKER_HOLD1 ) PORT_NAME("Halten 1")
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_POKER_HOLD2 ) PORT_NAME("Halten 2")
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_POKER_HOLD3 ) PORT_NAME("Halten 3")
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_POKER_HOLD4 ) PORT_NAME("Halten 4")
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_POKER_HOLD5 ) PORT_NAME("Halten 5")

	// The program reads both Geben buttons together and ignores them when both are pressed.
	PORT_MODIFY("TZ4")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_UNKNOWN )
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_BUTTON1 ) PORT_NAME("Geben (left)")
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_BUTTON2 ) PORT_NAME("Geben (right)")
INPUT_PORTS_END

static INPUT_PORTS_START( herzas )
	PORT_INCLUDE(extrbltt)

	PORT_MODIFY("TZ0")
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_TILT ) // SK

	PORT_MODIFY("TZ4")
	PORT_BIT( 0x06, IP_ACTIVE_LOW, IPT_UNKNOWN )
INPUT_PORTS_END

static INPUT_PORTS_START( kniffi )
	PORT_INCLUDE(extrbltt)

	PORT_MODIFY("TZ3")
	PORT_BIT( 0x20, IP_ACTIVE_HIGH, IPT_BUTTON6 )

	PORT_MODIFY("TZ4")
	PORT_BIT( 0x06, IP_ACTIVE_LOW, IPT_UNKNOWN )
INPUT_PORTS_END

static INPUT_PORTS_START( sesam )
	PORT_INCLUDE(disc2000)

	PORT_MODIFY("TZ0")
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_TILT ) // SK
INPUT_PORTS_END

static INPUT_PORTS_START( dicemstr )
	PORT_INCLUDE(disc2000)

	PORT_MODIFY("TZ2")
	PORT_BIT( 0xff, IP_ACTIVE_HIGH, IPT_CUSTOM ) PORT_CUSTOM_MEMBER(FUNC(stella8085_state::dicemstr_lia_r))
INPUT_PORTS_END

// Bahia connects ZE4, ZE5 and ZE6 on the auxiliary input row.
static INPUT_PORTS_START( bahia )
	PORT_INCLUDE(stella8085_dip)

	PORT_START("TZ0") //TASTEN
	// Physical RL levels (the i8279 inverts them for the firmware). NF/STR/Rue are
	// the three TASTEN the Foul test checks (display position 6): per the manual they
	// idle at +12V when not pressed. Door bit0 reads HIGH open / LOW closed.
	PORT_CONFNAME( 0x01, 0x00, "Door (Tuerschalter)" ) // TS
	PORT_CONFSETTING(    0x00, "Closed" )
	PORT_CONFSETTING(    0x01, "Open" )
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_TILT ) // SK Schlagkontakt
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_UNKNOWN )
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_GAMBLE_PAYOUT ) PORT_NAME("Rueckgabe (Rue)") // Rue: contact closed to GND at rest (reads low)
	// STR (Risiko) and NF (Start-Stop) are LIGHT BARRIERS (Li<->Ri / Li<->NF), not
	// mechanical switches: the beam idles clear at +12V (physical high) and is broken
	// to actuate. The Foul test flags them as faulty if they don't read clear at rest,
	// so they must idle high (active low).
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_GAMBLE_HIGH ) PORT_NAME("Risiko (STR)")        // STR Risiko-Lichtschranke
	PORT_BIT( 0x20, IP_ACTIVE_HIGH, IPT_UNKNOWN )
	PORT_BIT( 0x40, IP_ACTIVE_HIGH, IPT_UNKNOWN )
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_START ) PORT_NAME("Spiel starten (SST/NF)")    // NF Start-Stop-Lichtschranke

	PORT_INCLUDE(stella8085_coin)

	PORT_START("TZ3") //ZUSATZ-EINGAENGE
	// Per the Bahia manual / wiring only ZE4/ZE5/ZE6 are wired:
	//   ZE4 = Serienuebernahme, idles at +12V (active low)
	//   ZE5 = gemeinsame Rueckfuehrungsleitung, normally +12V; the Rueckgabe contact
	//         (Rue, TZ0) is closed to GND at rest
	//   ZE6 = Bonusuebernahme (the Zusatztaste the Foul test checks, display position 1)
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_UNKNOWN )  // ZE0 (unused on Bahia)
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_UNKNOWN )  // ZE1 (unused)
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_UNKNOWN )  // ZE2 (unused)
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_UNKNOWN )  // ZE3 (unused)
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_GAMBLE_BOOK ) PORT_NAME("Serienuebernahme")  // ZE4 +12V at rest
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_UNKNOWN )  // ZE5 gemeinsame Rueckfuehrungsltg (+12V at rest)
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_GAMBLE_TAKE ) PORT_NAME("Bonus (Bonusuebernahme)") // ZE6
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_UNKNOWN )  // ZE7 (unused)

	PORT_START("TZ4") //MATRIX-EINGAENGE
	PORT_BIT( 0xff, IP_ACTIVE_LOW, IPT_UNKNOWN ) // physical idle high (firmware reads 0x00)

	PORT_START("TZ5") //MATRIX-EINGAENGE
	PORT_BIT( 0xff, IP_ACTIVE_LOW, IPT_UNKNOWN ) // physical idle high (firmware reads 0x00)

	PORT_INCLUDE(stella8085_service)
INPUT_PORTS_END

void stella8085_state::mainboard(machine_config &config, const XTAL &clock)
{
	// The 8256 UART and 8279 KDC are both clocked from the CPU clock divided by two.
	I8085A(config, m_maincpu, clock);
	m_maincpu->set_addrmap(AS_IO, &stella8085_state::io_map);
	STELLA_PAYOUT(config, m_payout);

	I8256(config, m_uart, clock / 2);
	m_uart->int_callback().set_inputline(m_maincpu, I8085_INTR_LINE);
	m_maincpu->in_inta_func().set(m_uart, FUNC(i8256_device::inta_r));

	RS232_PORT(config, m_rs232, default_rs232_devices, nullptr);
	m_uart->txd_handler().set(m_rs232, FUNC(rs232_port_device::write_txd));
	m_rs232->rxd_handler().set(m_uart, FUNC(i8256_device::write_rxd));
	// CTS is gnd

	I8279(config, m_kdc, clock / 2);
	m_kdc->out_sl_callback().set(FUNC(stella8085_state::kbd_sl_w));
	m_kdc->out_bd_callback().set(FUNC(stella8085_state::kbd_bd_w));
	m_kdc->out_disp_callback().set(FUNC(stella8085_state::disp_w));
	m_kdc->in_rl_callback().set(FUNC(stella8085_state::kbd_rl_r));
	m_kdc->out_irq_callback().set_inputline(m_maincpu, I8085_RST65_LINE);

}

void stella8085_state::coded_wheels(machine_config &config)
{
	m_uart->out_p2_callback().set(FUNC(stella8085_state::machine1_w)); //M1-4
	m_uart->in_p1_callback().set(FUNC(stella8085_state::lw_r));
	m_uart->out_p1_callback().set(FUNC(stella8085_state::machine2_w));

	// Wheel stepper motors, each driven by a 2-bit coil pattern. The REEL only
	// provides gray-code decoding/position here; the light barrier is generated
	// in update_optics() from the per-wheel coded disc (DISC_PATTERN).
	REEL(config, m_motor[0], MPU3_48STEP_REEL, 96, 2, 0x00, 2);
	REEL(config, m_motor[1], MPU3_48STEP_REEL, 96, 2, 0x00, 2);
	REEL(config, m_motor[2], MPU3_48STEP_REEL, 96, 2, 0x00, 2);
	REEL(config, m_motor[3], MPU3_48STEP_REEL, 96, 2, 0x00, 2);
	REEL(config, m_motor[4], MPU3_48STEP_REEL, 96, 2, 0x00, 2);
}

void stella8085_state::phase_wheels(machine_config &config, unsigned steps, stella_wheel_device::disc type)
{
	for (unsigned n = 0; n < 5; n++)
		STELLA_WHEEL(config, m_wheel[n], steps, type);
	m_uart->in_p1_callback().set(FUNC(stella8085_state::wheel_index_r));
	m_uart->out_p1_callback().set(FUNC(stella8085_state::wheel_phase5_w));
	m_uart->out_p2_callback().set(FUNC(stella8085_state::wheel_phase_w));
}

void stella8085_state::card_wheels(machine_config &config, unsigned count)
{
	// 60 positions with eight steps each
	for (unsigned n = 0; n < count; n++)
		STELLA_WHEEL(config, m_wheel[n], 60 * 8, stella_wheel_device::disc::LIGHT_MARK);
	m_uart->in_p1_callback().set(FUNC(stella8085_state::wheel_index_r));
	m_uart->out_p2_callback().set(FUNC(stella8085_state::wheel_step_w));
}

void stella8085_state::board_4087(machine_config &config)
{
	m_is_4087 = true;
	mainboard(config, 6.144_MHz_XTAL);
	m_maincpu->set_addrmap(AS_PROGRAM, &stella8085_state::program_4087_map);
	m_maincpu->in_sid_func().set_constant(0); // battery monitor (ICA2), high when the battery is low
	NVRAM(config, "nvram", nvram_device::DEFAULT_ALL_0);

	config.set_default_layout(layout_adpservice);

	MC146818(config, "rtc", 32.768_kHz_XTAL);

	SPEAKER(config, "mono").front_center();
	BEEP(config, m_beep)
		.add_route(ALL_OUTPUTS, "mono", 0.50);
}

void stella8085_state::board_4109(machine_config &config)
{
	mainboard(config, 10.240_MHz_XTAL / 2); // CPU divider not verified
	m_maincpu->set_irq_acknowledge_callback(FUNC(stella8085_state::legacy_sound_irq_ack));
	m_maincpu->set_addrmap(AS_PROGRAM, &stella8085_state::large_program_map);
	m_maincpu->set_addrmap(AS_IO, &stella8085_state::io_4109_map);

	NVRAM(config, "nvram", nvram_device::DEFAULT_ALL_0);

	RTC62421(config, "rtc", 32.768_kHz_XTAL);

	SPEAKER(config, "mono").front_center();
	BEEP(config, m_beep)
		.add_route(ALL_OUTPUTS, "mono", 0.50);
}

void stella8085_state::doppelpot(machine_config &config)
{
	board_4087(config);
	coded_wheels(config);
}

void stella8085_state::herzas(machine_config &config)
{
	board_4087(config);
	card_wheels(config, 5);
}

void stella8085_state::sesam(machine_config &config)
{
	board_4087(config);
	// The program finds the index by counting the timer ticks while the barrier is dark,
	// within each group of four steps. A flag that is wider than one step is seen twice.
	for (unsigned n = 0; n < 3; n++)
		STELLA_WHEEL(config, m_wheel[n], 12 * 4, stella_wheel_device::disc::NARROW_MARK);

	// Two more motors with a single step line each. The program searches up to 1536
	// steps for a mark shorter than 128 steps, so the step count is a guess.
	for (unsigned n = 3; n < 5; n++)
		STELLA_WHEEL(config, m_wheel[n], 60 * 8, stella_wheel_device::disc::DARK_MARK);

	m_uart->in_p1_callback().set(FUNC(stella8085_state::wheel_index_r));
	m_uart->out_p1_callback().set(FUNC(stella8085_state::sesam_motor5_w));
	m_uart->out_p2_callback().set(FUNC(stella8085_state::sesam_motor_w));
}

void stella8085_state::dicemstr(machine_config &config)
{
	board_4109(config);
	phase_wheels(config, 24 * 8, stella_wheel_device::disc::LIGHT_MARK);
	// Two more wheels with 60 * 8 steps are driven by P2.6 and P2.7. Their light barriers
	// are multiplexed onto P1.0 and P1.1, which is not emulated.
}

void stella8085_state::juwel(machine_config &config)
{
	board_4109(config);
	phase_wheels(config, 12 * 4, stella_wheel_device::disc::DARK_MARK);
}

void stella8085_state::kniffi(machine_config &config)
{
	board_4109(config);
	card_wheels(config, 5);
}

void stella8085_state::macao(machine_config &config)
{
	board_4109(config);
	phase_wheels(config, 24 * 8, stella_wheel_device::disc::LIGHT_MARK);
}

void stella8085_state::mastro(machine_config &config)
{
	board_4109(config);
	phase_wheels(config, 30 * 8, stella_wheel_device::disc::LIGHT_MARK);
}

void stella8085_state::mmax(machine_config &config)
{
	board_4109(config);
	card_wheels(config, 6);
	m_uart->in_p1_callback().set(FUNC(stella8085_state::wheel_index_mux_r));
}

void stella8085_state::rasant(machine_config &config)
{
	board_4109(config);
	phase_wheels(config, 24 * 8, stella_wheel_device::disc::SLOTTED);
}

void stella8085_state::superpro(machine_config &config)
{
	board_4109(config);
	phase_wheels(config, 20 * 8, stella_wheel_device::disc::LIGHT_MARK);
}

void stella8085_state::treffasm(machine_config &config)
{
	// Five card flippers with the same drive and light barriers as Kniffi. The program
	// counts 60 cards of eight steps each and needs the index lit for at least four steps.
	kniffi(config);
	m_maincpu->set_addrmap(AS_OPCODES, &stella8085_state::treffasm_opcodes_map);
	m_maincpu->set_addrmap(AS_IO, &stella8085_state::treffasm_io_map);
}

void stella8085_state::excellent(machine_config &config)
{
	i8255_device &ppi(I8255A(config, "ppi"));
	ppi.out_pa_callback().set(FUNC(stella8085_state::io70));
	ppi.out_pb_callback().set(FUNC(stella8085_state::io71));
	ppi.out_pc_callback().set(FUNC(stella8085_state::sounddev));

	doppelpot(config);
	m_is_4087 = false;
	m_maincpu->set_irq_acknowledge_callback(FUNC(stella8085_state::legacy_sound_irq_ack));

	m_maincpu->set_addrmap(AS_PROGRAM, &stella8085_state::program_4040_map);
	m_maincpu->set_addrmap(AS_IO, &stella8085_state::io_4040_map);

}

ROM_START( bahia )
	ROM_REGION( 0x8000, "maincpu", 0 )
	ROM_LOAD( "bahia_pr1", 0x0000, 0x1000, CRC(41e7f89c) SHA1(933334e2f78a91e24ec0132b8e7757da5a9d2e02) )
	ROM_LOAD( "bahia_pr2", 0x1000, 0x1000, CRC(ab06262a) SHA1(435f16002054f010e1349f2dbc998a2e5eb50c70) )
	ROM_LOAD( "bahia_pr3", 0x2000, 0x1000, CRC(6aecba71) SHA1(5a522329b0aeb7707014f3879adfbaf963aed27d) )
	ROM_LOAD( "bahia_pr4", 0x3000, 0x1000, CRC(bf6a989f) SHA1(bdd24b82f6f60ac42f83e5c4b68607c14929028f) )
	ROM_LOAD( "bahia_pr5", 0x4000, 0x1000, CRC(70622047) SHA1(a4e33bfd56c862ca2b130a96828d9d15eae7a5b2) )
	ROM_LOAD( "bahia_pr6", 0x7000, 0x1000, CRC(0373bee7) SHA1(4c0a31feab21872fee7ecd6a04933c0df050b99f) )
ROM_END

ROM_START( dicemstr ) // curiously hand-written stickers say F3 but strings in ROM are F2
	ROM_REGION( 0x10000, "maincpu", 0 )
	ROM_LOAD( "stella_dice_master_f3_i.ice6",  0x0000, 0x8000, CRC(9897fb87) SHA1(bfb18c1370d9bd12ec61622c0ebbad5c0138e1d8) )
	ROM_LOAD( "stella_dice_master_f3_ii.icd6", 0x8000, 0x8000, CRC(9484cf3b) SHA1(e1104882eaba860ab984c1a37e2f97d4bed08829) ) // 0x0000 - 0x1fff is 0xff filled
ROM_END

ROM_START( dpplpot )
	ROM_REGION( 0x9000, "maincpu", 0 )
	ROM_LOAD( "doppelpot.ice6", 0x0000, 0x4000, CRC(b01d3307) SHA1(8364506e8169432ddec275ef5b53660c01dc209e) )
	ROM_LOAD( "doppelpot.icd6", 0x4000, 0x4000, CRC(153708cb) SHA1(3d15b115ec39c1df42d4437226e83413f495c4d9) )
	ROM_LOAD( "doppelpot.icc5", 0x8000, 0x1000, CRC(135dac6b) SHA1(10873ee64579245eac7069bf84d61550684e67de) )
ROM_END

ROM_START( dpplstrt )
	ROM_REGION( 0x8000, "maincpu", 0 )
	ROM_LOAD( "doppel_start_eprom1_2732.bin", 0x0000, 0x1000, CRC(0a90cc49) SHA1(87a2aaa85ecf0525473d02a2121d13c6615b7188) )
	ROM_LOAD( "doppel_start_eprom2_2732.bin", 0x1000, 0x1000, CRC(720c4262) SHA1(da7f6a399093e4596d84798423201e1445ac38a1) )
	ROM_LOAD( "doppel_start_eprom3_2732.bin", 0x2000, 0x1000, CRC(1d26e43a) SHA1(389a5398536097c3dc3e084f4635908aad17c62d) )
	ROM_LOAD( "doppel_start_eprom4_2732.bin", 0x3000, 0x1000, CRC(d0fa1fdd) SHA1(c56df831c0c112762636675a60a76a0f00732ab2) )
	ROM_LOAD( "doppel_start_eprom5_2732.bin", 0x4000, 0x1000, CRC(40079325) SHA1(9e9f5e3853b3b75c89cd9086814f8a762cc3643b) )
	ROM_LOAD( "doppel_start_eprom6_2732.bin", 0x7000, 0x1000, CRC(1b988121) SHA1(7886ad67d62db61588640f95efc679bc26220691) )
ROM_END

ROM_START( disc )
	ROM_REGION( 0x8000, "maincpu", 0 )
	ROM_LOAD( "disc_eprom1_2732.bin", 0x0000, 0x1000, CRC(b9d1f518) SHA1(3a49b248eeb77767e8274a8be523678d7b4aa7d0) )
	ROM_LOAD( "disc_eprom2_2732.bin", 0x1000, 0x1000, CRC(f55fba7c) SHA1(941f2653cb48836bb46f0903f64c3e9d32e67f46) )
	ROM_LOAD( "disc_eprom3_2732.bin", 0x2000, 0x1000, CRC(bd05e77a) SHA1(9e2b5ad6de3eb36cb1f588906a2a10e512b79ce8) )
	ROM_LOAD( "disc_eprom4_2732.bin", 0x3000, 0x1000, CRC(fa8dfac6) SHA1(7e8ba772218f4344070c4fa7e7bc5606b004ddc7) )
	ROM_LOAD( "disc_eprom5_2732.bin", 0x4000, 0x1000, CRC(d036733c) SHA1(f2912f9090b3737ddd1c0702f30a6817fd36ec2c) )
	ROM_LOAD( "disc_eprom6_2732.bin", 0x7000, 0x1000, CRC(d94d5f6e) SHA1(a27df116478b776c549c392297ffa4fdbb073514) )
ROM_END

ROM_START( disc2000 )
	ROM_REGION( 0x9000, "maincpu", 0 )
	ROM_LOAD( "disc2000.ice6", 0x0000, 0x4000, CRC(53a66005) SHA1(a5bb63abe8eb631a0fb09496ef6e0ee6c713985c) )
	ROM_LOAD( "disc2000.icd6", 0x4000, 0x4000, CRC(787b6708) SHA1(be990f95b6d04cbe0b9832603204f2a81b0ace3f) )
ROM_END

ROM_START( disc2001 )
	ROM_REGION( 0x9000, "maincpu", 0 )
	ROM_LOAD( "disc2001.ice6", 0x0000, 0x4000, CRC(4d128fe1) SHA1(2b9b0a1296ff77b281173fb0fcf667ed3e3ece2b) )
	ROM_LOAD( "disc2001.icd6", 0x4000, 0x4000, CRC(72f6560a) SHA1(3fdc3aaafcc2c185a19a27ccd511d8522fbe0c2e) )
ROM_END

ROM_START( disc3000 )
	ROM_REGION( 0x9000, "maincpu", 0 )
	ROM_LOAD( "disc3000.ice6", 0x0000, 0x4000, CRC(6e024e72) SHA1(7198c0cd844d4bc080b2d8654d32d53a04ce8bb4) )
	ROM_LOAD( "disc3000.icd6", 0x4000, 0x4000, CRC(ad88715a) SHA1(660f4044e8f24ad59767ce025966475f9fd56885) )
ROM_END

ROM_START( disciip )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )
	ROM_LOAD( "disc_ii_plus_1-f7m27256f1.ice6", 0x0000, 0x8000, CRC(b2d999f2) SHA1(cb961dfa7d6eec84e742261d6cf66a3e95715101) )
	ROM_LOAD( "disc_ii_plus_2-f7m27256f1.icd6", 0x8000, 0x8000, CRC(c87dd5ce) SHA1(721293fd9ba19bb58b657d6eabd3cd1c7dd74aac) )
ROM_END

ROM_START( discoly )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )
	ROM_LOAD( "olympia_pr1", 0x0000, 0x1000, CRC(531deb63) SHA1(6fddfc5791465c3bcdb554f207de391905085df9) )
	ROM_LOAD( "olympia_pr2", 0x1000, 0x1000, CRC(81e119b2) SHA1(a28eca9394e88b862b15e7bc117b0c4d01d4cf38) )
	ROM_LOAD( "olympia_pr3", 0x2000, 0x1000, CRC(2e156cef) SHA1(e5f145f3e4b7515b949fa7b570ca312c5dd12311) )
	ROM_LOAD( "olympia_pr4", 0x3000, 0x1000, CRC(8f51c072) SHA1(f23fd7d683a5d0765469de8910bb24d0db1b42e2) )
	ROM_LOAD( "olympia_pr5", 0x4000, 0x1000, CRC(f486c0da) SHA1(ebec6f66bffa1057f5fa9b4ab53cedd533036f0a) )
	ROM_LOAD( "olympia_pr6", 0x7000, 0x1000, CRC(e6830d26) SHA1(dbe7a39f24a1dcee298dae3ec1b2d6249a914262) )
ROM_END

ROM_START( discryl )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )
	ROM_LOAD( "disc_royal_1_m27256.ice6", 0x0000, 0x8000, CRC(b286c166) SHA1(08fecc3bf21013f8dbcc08fef3755757c7ff8053) )
	ROM_LOAD( "disc_royal_2_m27256.icd6", 0x8000, 0x8000, CRC(be2a96c2) SHA1(07efc914832fe549b69a2ec0de5fd5725502ee86) )
ROM_END

ROM_START( discrylb )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )
	ROM_LOAD( "disc_royal_dob._i.ice6", 0x0000, 0x8000, CRC(eafe92ca) SHA1(5dc172d7cd4efca7a49ac5884ff30fea7be02a30) )
	ROM_LOAD( "disc_royal_dob.ii.icd6", 0x8000, 0x8000, CRC(ad58476d) SHA1(4565156cac372f45058bce20006692e9afa53ebe) )
ROM_END

ROM_START( elitdisc )
	ROM_REGION( 0x9000, "maincpu", 0 )
	ROM_LOAD( "elitedisc.ice6", 0x0000, 0x4000, CRC(7f7a2f30) SHA1(01e3ce5fce2c9d51d3f4b8aab7dd67ed4b26d8f4) )
	ROM_LOAD( "elitedisc.icd6", 0x4000, 0x4000, CRC(e56f2360) SHA1(691a6762578daca6ce4581418761dcc07c291fab) )
ROM_END

ROM_START( excellnt )
	ROM_REGION( 0x8000, "maincpu", 0 )
	ROM_LOAD( "excellent.ice5", 0x0800, 0x0800, CRC(b4c573b5) SHA1(5b01b68b8abd48bd293bc9aa507c3285a6e7550f) BAD_DUMP ) // underdumped
	ROM_LOAD( "excellent.ice6", 0x1800, 0x0800, CRC(f1d53581) SHA1(7aef66149f3427b287d3e9d86cc198dc1ed40d7c) BAD_DUMP ) // underdumped
	ROM_LOAD( "excellent.icd5", 0x2800, 0x0800, CRC(912a5f59) SHA1(3df3ca7eaef8de8e13e93f6a1e6975f8da7ed7a1) BAD_DUMP ) // underdumped
	ROM_LOAD( "excellent.icd6", 0x3800, 0x0800, CRC(5a2b95b4) SHA1(b0d17b327664e8680b163c872109769c4ae42039) BAD_DUMP ) // underdumped
	ROM_LOAD( "excellent.icc5", 0x4800, 0x0800, CRC(ae424805) SHA1(14e12ceebd9fbf6eba96c168e8e7b797b34f7ca5) BAD_DUMP ) // underdumped
ROM_END

ROM_START( extrbltt )
	ROM_REGION( 0x10000, "maincpu", 0 )
	ROM_LOAD( "extrablatt.ice6", 0x0000, 0x8000, CRC(6885cf89) SHA1(30acd5511fb73cb22ae4230fedcf40f385c0d261) )
	ROM_LOAD( "extrablatt.icd6", 0x8000, 0x8000, CRC(5c0cb9bd) SHA1(673d5f8dec7ccce1c4f39dce6be1e9d1ed699047) )
ROM_END

// The sum of ICD6 does not match the one stored at 0x7ffa, and the program stops there.
ROM_START( fullhous )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )
	ROM_LOAD( "merkur_full_house_ic1.ice6", 0x0000, 0x4000, CRC(4f984add) SHA1(5a31c96475fe12c4f19658133d97e6bf0536b776) )
	ROM_LOAD( "merkur_full_house_ic2.icd6", 0x4000, 0x4000, BAD_DUMP CRC(c0f393a0) SHA1(fa16db49d44e813e68701eb77284d04903cf3ec7) )
ROM_END

ROM_START( herzas )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )
	ROM_LOAD( "herz_as_nr1.ice6", 0x0000, 0x4000, CRC(dd4dbaac) SHA1(7fb3c8ea495d5bf989c4aa807ecbe5601c451a73) )
	ROM_LOAD( "herz_as_nr2.icd6", 0x4000, 0x4000, CRC(f2c6a0c4) SHA1(2dad5f79cb5b21905cbefd56b00db1cce1d0b920) )
	ROM_LOAD( "herz_as_nr3.icc5", 0x8000, 0x1000, CRC(1c8657e8) SHA1(836319901c77037c7f414cf0fddf5ab1bdf90ee5) )
ROM_END

ROM_START( herzasf8 )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )
	ROM_LOAD( "herz_as_f8_1.ice6", 0x0000, 0x4000, CRC(830bada0) SHA1(8c1fc7e8433c986687b68f6de7610a624e9ac707) )
	ROM_LOAD( "herz_as_f8_2.icd6", 0x4000, 0x4000, CRC(77f88503) SHA1(671a7e819a0361101a30327179132f2661388b72) )
	ROM_LOAD( "herz_as_f8_3.icc5", 0x8000, 0x1000, CRC(b343bfac) SHA1(3772045fcaeb9a87459e481149f27873fc713ca7) )
ROM_END

ROM_START( herzasf1 )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )
	ROM_LOAD( "herz_as_f10_1.ice6", 0x0000, 0x4000, CRC(e8342e8b) SHA1(e32ad013cdd1480d350ba2e6db18a4489f152301) )
	ROM_LOAD( "herz_as_f10_2.icd6", 0x4000, 0x4000, CRC(03ba2d03) SHA1(12434a3c862b30e40b7c3187066b25b2b7c4eaa6) )
	ROM_LOAD( "herz_as_f10_3.icc5", 0x8000, 0x1000, CRC(f67d2492) SHA1(a2daad380376d19cd9ca37f530a23c01b8d3ce5c) )
ROM_END

ROM_START( juwel )
	ROM_REGION( 0x10000, "maincpu", 0 )
	ROM_LOAD( "juwel.ice6", 0x0000, 0x8000, CRC(6fd9fd6a) SHA1(2ff982750d87be1bc7757bde706d9e329ac29785) )
	ROM_LOAD( "juwel.icd6", 0x8000, 0x8000, CRC(a9ec9e36) SHA1(f7a2b5866988116e0bbeb8a120cae9083d651c5b) )
ROM_END

// The checksums match, but the opcodes are encrypted (the vectors start with 0xc2, not 0xc3).
ROM_START( karoas )
	ROM_REGION( 0x10000, "maincpu", 0 )
	ROM_LOAD( "karoas.ice6", 0x0000, 0x8000, CRC(71c4c39d) SHA1(b188896838a788d5bfc7b18f1bb423a06fe5fcc6) )
	ROM_LOAD( "karoas.icd6", 0x8000, 0x8000, CRC(e1b131bd) SHA1(dc2fbfaf86fa5b161d17a563eae2bc8fc4d19395) )
ROM_END

ROM_START( kniffi )
	ROM_REGION( 0x10000, "maincpu", 0 )
	ROM_LOAD( "kniffi.ice6", 0x0000, 0x8000, CRC(57df5d69) SHA1(78bc9cabf0b4bec5f8c2578d55011f0adc034798) )
	ROM_LOAD( "kniffi.icd6", 0x8000, 0x8000, CRC(1c129cec) SHA1(bad22f18b94c16dba36995ff8daf4d48f4d082a2) )
ROM_END

ROM_START( m21point )
	ROM_REGION(0x10000, "maincpu", 0)
	ROM_LOAD( "21_point_27c256_f3_i.ice6",  0x0000, 0x8000, CRC(c2b7b030) SHA1(affb317da2f892213556937fa8857186dccac58a) )
	ROM_LOAD( "21_point_27c256_f3_ii.icd6", 0x8000, 0x8000, CRC(a466591c) SHA1(c481fc91055b41c9976ff86785f7ee0ce631bd69) )
ROM_END

ROM_START( macao )
	ROM_REGION( 0x10000, "maincpu", 0 )
	ROM_LOAD( "mega_macao_f1_1.ice6", 0x0000, 0x8000, CRC(b16c9349) SHA1(f07c3dd215bccab088741f95972489284d6a4db9) )
	ROM_LOAD( "mega_macao_f1_2.icd6", 0x8000, 0x8000, CRC(4df216e6) SHA1(28b3ad213f3af9a472c5e7de1c139399677dd825) )
ROM_END

ROM_START(mas)
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )
	ROM_LOAD( "mega_as_f5_eprom1_27256.ice6", 0x0000, 0x8000, CRC(17e22e95) SHA1(6fbc11c41c99ee4aac3dcad6647cede25b73f3da) )
	ROM_LOAD( "mega_as_f5_eprom2_27256.icd6", 0x8000, 0x8000, CRC(12453d57) SHA1(c6c9fa39bdfc7801471bed57e365e37bb02f50b0) )
ROM_END

ROM_START( mastro )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )
	ROM_LOAD( "merkur_astro_pr1.ice6", 0x0000, 0x8000, CRC(b2d61886) SHA1(12d2aed9315fc311929edeacd23a38bceadb69f8) )
	ROM_LOAD( "merkur_astro_pr2.icd6", 0x8000, 0x8000, CRC(1e0e42d0) SHA1(46b1eec99331f6656f7cb1542207a79091bce9d9) )
ROM_END

ROM_START( mbistro )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )
	ROM_LOAD( "merkur_bistro_f1.ice6", 0x0000, 0x8000, CRC(e497eeef) SHA1(a5f621627ee80c11697ee5aa9fcd99023e7b6479) )
	ROM_LOAD( "merkur_bistro_f1.icd6", 0x8000, 0x8000, NO_DUMP )
ROM_END

ROM_START( mclub )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )
	ROM_LOAD( "merkur_club_f1_i_st_m27256f1_original.bin",  0x0000, 0x8000, CRC(c78b19b2) SHA1(79aeeee6e82bf987e2aa936575e1e1b251b1a425) )
	ROM_LOAD( "merkur_club_f1_ii_st_m27256f1_original.bin", 0x8000, 0x8000, CRC(ad3b7d5f) SHA1(317909be8a7853bf83f4f3a2497b1f38a0d954c9) )
ROM_END

ROM_START( mmax )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )
	ROM_LOAD( "mega_max_f4_i_st_m27256f1_ice6",  0x0000, 0x8000, CRC(91aa91ba) SHA1(f6c3a6e2e2edeaa79cf0bcdb6af01ddd50eb5488) )
	ROM_LOAD( "mega_max_f4_ii_st_m27256f1_icd6", 0x8000, 0x8000, CRC(6120080b) SHA1(16209bfe8e75a165ec1e8a5bf2ec7fa078725380) )
ROM_END

ROM_START( mtrio )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )
	// The labels are swapped: the reset vector is in "ic2", and the checksums at the end of "ic1" only match in this order
	ROM_LOAD( "mega_trio_f1_ic1.ice6", 0x8000, 0x8000, CRC(b8c2fc4c) SHA1(ddecd608286eb1f3efc6fccce8806a74ad7ce4b8))
	ROM_LOAD( "mega_trio_f1_ic2.icd6", 0x0000, 0x8000, CRC(9d97fd8c) SHA1(c398610e14c33985a186ae816b759cfdd2b0c6fa))
ROM_END

ROM_START( rasant )
	ROM_REGION( 0x10000, "maincpu", 0 )
	ROM_LOAD( "rasant_pr_1.ice6", 0x0000, 0x8000, CRC(6abef716) SHA1(8ef2999f6c72f7fb134bfa4ad72ab7be7d12af27) )
	ROM_LOAD( "rasant_pr_2.icd6", 0x8000, 0x8000, CRC(c3a95f74) SHA1(87805ca63a93cc9012e7f2ab4d808c48ba93c919) )
ROM_END

ROM_START( sesam )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )
	ROM_LOAD( "sesam_1_27128.ice6", 0x0000, 0x4000, CRC(29a07575) SHA1(d7e3355e32fcb7a064d8d0fd9b4904be860f7eed) )
	ROM_LOAD( "sesam_2_27128.icd6", 0x4000, 0x4000, CRC(dac087d0) SHA1(0776e3db14c9b88140887237b5b3d71396b2e6e9) )
	ROM_LOAD( "sesam_3_2732.icc5",  0x8000, 0x1000, CRC(ec6a2eac) SHA1(6608dd6f477db0df7de3e4262c5b7bcdf1af7ef4) )
ROM_END

ROM_START( sherzas )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )
	ROM_LOAD( "super_herz_as_1.ice6", 0x0000, 0x8000, CRC(4212cfaa) SHA1(c428a2a59ae73a92abd08e2b9b2f4feb8ae4dc31) )
	ROM_LOAD( "super_herz_as_2.icd6", 0x8000, 0x8000, CRC(c5cab1a1) SHA1(d3425c94d898369ad22e969a00697e2f0a1305f9) )
ROM_END

ROM_START( sjackpot )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )
	ROM_LOAD( "super_jackpot_i.ice6",  0x0000, 0x4000, CRC(3f14364a) SHA1(4711e2d1aa76a08478177ad7b1f5509b11649f9d) )
	ROM_LOAD( "super_jackpot_ii.icd6", 0x4000, 0x4000, BAD_DUMP CRC(984d4ca1) SHA1(1da5533f06fb7a1ab8f221c5a58c1afafdd5f862) )
ROM_END

ROM_START( sprmlti )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )
	ROM_LOAD( "super_multi_1.ice6", 0x0000, 0x8000, CRC(fcf126ba) SHA1(89dfd10b6529a92b55d2585c0aa3d0c6b1751550) )
	ROM_LOAD( "super_multi_2.icd6", 0x8000, 0x8000, CRC(0b7a8352) SHA1(ac03b226296085f43634ba96e3e390d3e44c1760) )
ROM_END

ROM_START( sprmltib )
	ROM_REGION( 0x10000, "maincpu", 0 )
	ROM_LOAD( "super_multi_dob_pr1.ice6", 0x0000, 0x8000, CRC(2eb21e6b) SHA1(214f0f26f03551ecda88a64d4e1d75a49f376aae) )
	ROM_LOAD( "super_multi_dob_pr2.icd6", 0x8000, 0x8000, CRC(e3f14918) SHA1(8ba7fc80044b5d27005a53ddbf9e928c74c25d48) )
ROM_END

ROM_START( superpro )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )
	ROM_LOAD( "super_pro_f2_1.ice6", 0x0000, 0x8000, CRC(3294f651) SHA1(3c2dcecda4cbebf29246bbc7705430e96dcafbae) )
	ROM_LOAD( "super_pro_f2_2.icd6", 0x8000, 0x8000, CRC(82802b74) SHA1(8e6ebc429d4e1ccfc5ed6a3bb6fb1747a6a7187a) )
ROM_END

// The CPU is in a potted module that changes the opcodes it fetches.
ROM_START( treffasm )
	ROM_REGION( 0x10000, "maincpu", 0 )
	ROM_LOAD( "treff_as_medaille_1.ice6", 0x0000, 0x8000, CRC(053831b7) SHA1(d534a9a37d1556c366af523c397d1d5cf97b2a12) )
	ROM_LOAD( "treff_as_medaille_2.icd6", 0x8000, 0x8000, CRC(c2576b97) SHA1(d4f3ca7d7565500b66366b04ef6395c20037b380) )

	ROM_REGION( 0x10000, "opcodes", ROMREGION_ERASE00 )
ROM_END

ROM_START( v4assef1 )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )
	ROM_LOAD( "venus_4_asse_f1_i.ice6",  0x0000, 0x8000, CRC(29fd7f6a) SHA1(84a8f744e189f0645410c4b7ac36b65f30aa1cc9) )
	ROM_LOAD( "venus_4_asse_f1_ii.icd6", 0x8000, 0x8000, CRC(314dc36c) SHA1(d076651910c713326fe5f0c617ae6e74b6c15334) )
ROM_END

ROM_START( v4assef2 )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )
	ROM_LOAD( "4asse_f2_1_27256.ice6", 0x0000, 0x8000, CRC(577a1a55) SHA1(b13ac1b761fba6b7e25c18ad3c1edeef8c892089) )
	ROM_LOAD( "4asse_f2_2_27256.icd6", 0x8000, 0x8000, CRC(4f921c1a) SHA1(a6cbca333e29e490306820e2df6c9579a67941c8) )
ROM_END

ROM_START( vmulti )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )
	ROM_LOAD( "venus_multi_1_2732.bin", 0x0000, 0x1000, CRC(3b269798) SHA1(511fb8a86008c124de37d5359681d8379d25891d) )
	ROM_LOAD( "venus_multi_2_2732.bin", 0x1000, 0x1000, CRC(67e22cec) SHA1(8639cb4496012d9f20f2ece89f15290d017ece2e) )
	ROM_LOAD( "venus_multi_3_2732.bin", 0x2000, 0x1000, CRC(64bd9bd8) SHA1(c878bdd147e011f4191b5613455648852d395bf1) )
	ROM_LOAD( "venus_multi_4_2732.bin", 0x3000, 0x1000, CRC(b47e70c1) SHA1(a52cd6568dee16f917c92a41693abd91c4dc2d8c) )
	ROM_LOAD( "venus_multi_5_2732.bin", 0x4000, 0x1000, CRC(c2905422) SHA1(5c8e3f0440671dc16df32b599239b0435f120778) )
	ROM_LOAD( "venus_multi_6_2732.bin", 0x7000, 0x1000, CRC(09dd81e7) SHA1(35e9a96d913678a75851a9bf7e7349f93e337805) )
ROM_END


void stella8085_state::init_treffasm()
{
	// Opcode fetches go through a substitution that depends on A0 and A1. Bits 2, 3, 5
	// and 7 are not changed. Bits 7 and 2 select one of four 4-bit tables for bits 6, 4,
	// 1 and 0. The tables were found by aligning the program with the unencrypted code
	// that it shares with Super Herz As and other Merkur games. A few entries for opcodes
	// that the program rarely or never uses are guesses.
	static constexpr uint8_t sbox[4][4][16] = {
		{ { 0x1, 0x9, 0x5, 0x4, 0xf, 0x6, 0x2, 0xd, 0x7, 0x8, 0x3, 0xa, 0xe, 0x0, 0xb, 0xc },
		  { 0xd, 0xf, 0x6, 0x1, 0x2, 0x3, 0xa, 0x4, 0x0, 0x9, 0x8, 0xb, 0xc, 0x5, 0x7, 0xe },
		  { 0x2, 0x4, 0xc, 0x0, 0x3, 0x7, 0x5, 0xa, 0xe, 0x1, 0x8, 0x6, 0xf, 0xd, 0xb, 0x9 },
		  { 0xf, 0x3, 0x5, 0x2, 0xd, 0xa, 0x1, 0x7, 0xc, 0x9, 0xe, 0x8, 0x4, 0x0, 0xb, 0x6 } },
		{ { 0x3, 0xc, 0x6, 0xe, 0x1, 0x5, 0xd, 0x8, 0x4, 0x7, 0xf, 0x2, 0xa, 0x9, 0xb, 0x0 },
		  { 0x2, 0xc, 0x6, 0x7, 0x8, 0xf, 0xd, 0x5, 0xe, 0x9, 0xb, 0x1, 0x3, 0x0, 0xa, 0x4 },
		  { 0x0, 0xa, 0xd, 0x5, 0x1, 0xc, 0x6, 0x8, 0xe, 0x3, 0xf, 0x7, 0x2, 0x4, 0x9, 0xb },
		  { 0xa, 0x0, 0x1, 0xb, 0xd, 0x8, 0x7, 0x4, 0xf, 0x9, 0x6, 0x3, 0xe, 0x5, 0x2, 0xc } },
		{ { 0x5, 0xb, 0xe, 0x4, 0x1, 0xa, 0x7, 0x6, 0x8, 0x9, 0x2, 0x3, 0x0, 0xc, 0xf, 0xd },
		  { 0xb, 0x1, 0xf, 0x5, 0xd, 0xa, 0x8, 0x6, 0x4, 0x9, 0x0, 0xc, 0x3, 0x2, 0x7, 0xe },
		  { 0xe, 0x7, 0xa, 0x1, 0x0, 0x9, 0x2, 0x8, 0x5, 0xd, 0x3, 0x4, 0xb, 0x6, 0xf, 0xc },
		  { 0x2, 0xb, 0xf, 0xc, 0x1, 0x5, 0x8, 0xd, 0x6, 0x9, 0x0, 0x4, 0x3, 0x7, 0xe, 0xa } },
		{ { 0x0, 0x4, 0x8, 0xa, 0x6, 0xb, 0x5, 0x3, 0x9, 0x1, 0xc, 0xf, 0x2, 0xe, 0xd, 0x7 },
		  { 0x1, 0x5, 0xb, 0x3, 0x8, 0x0, 0x2, 0xd, 0xe, 0x9, 0xa, 0x4, 0xf, 0x6, 0x7, 0xc },
		  { 0x1, 0x3, 0xb, 0x6, 0xe, 0x8, 0xf, 0x5, 0xd, 0x9, 0xa, 0x4, 0x2, 0xc, 0x7, 0x0 },
		  { 0x4, 0x6, 0x2, 0xe, 0x7, 0xf, 0x0, 0x1, 0xa, 0x9, 0xd, 0xb, 0x3, 0x8, 0x5, 0xc } } };

	uint8_t const *const rom = memregion("maincpu")->base();
	uint8_t *const opcodes = memregion("opcodes")->base();
	for (unsigned i = 0; i < 0x10000; i++)
	{
		uint8_t const data = rom[i];
		uint8_t const plain = sbox[i & 3][bitswap<2>(data, 7, 2)][bitswap<4>(data, 6, 4, 1, 0)];
		opcodes[i] = (data & 0xac) | (BIT(plain, 3) << 6) | (BIT(plain, 2) << 4) | (plain & 0x03);
	}
}

} // anonymous namespace

GAMEL( 1982, excellnt,        0, excellent, servicem, stella8085_state, empty_init, ROT0, "ADP",    "Excellent",         MACHINE_IMPERFECT_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_adpservice )
GAMEL( 1983, bahia,           0, excellent, bahia,    stella8085_state, empty_init, ROT0, "ADP",    "Bahia",             MACHINE_IMPERFECT_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_bahia )
GAMEL( 1984, disc,            0, excellent, disc2000, stella8085_state, empty_init, ROT0, "ADP",    "Disc",              MACHINE_IMPERFECT_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_adpservice )
GAMEL( 1985, dpplstrt,        0, excellent, disc2000, stella8085_state, empty_init, ROT0, "Nova",   "Doppelstart",       MACHINE_IMPERFECT_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_adpservice )
GAMEL( 1986, discoly,         0, excellent, disc2000, stella8085_state, empty_init, ROT0, "ADP",    "Disc Olympia",      MACHINE_IMPERFECT_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_disc2000 )
GAMEL( 1986, dpplpot,         0, doppelpot, disc2000, stella8085_state, empty_init, ROT0, "Nova",   "Doppelpot",         MACHINE_IMPERFECT_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_disc2000 )
GAMEL( 1986, elitdisc,        0, doppelpot, elitdisc, stella8085_state, empty_init, ROT0, "ADP",    "Elite Disc",        MACHINE_IMPERFECT_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_disc2000 )
GAMEL( 1986, sjackpot,        0, doppelpot, disc2000, stella8085_state, empty_init, ROT0, "Nova",   "Super Jackpot",     MACHINE_IMPERFECT_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_adpservice )
GAMEL( 1986, vmulti,          0, excellent, disc2000, stella8085_state, empty_init, ROT0, "Venus",  "Multi",             MACHINE_IMPERFECT_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_adpservice )
GAMEL( 1987, disc2000,        0, doppelpot, disc2000, stella8085_state, empty_init, ROT0, "ADP",    "Disc 2000",         MACHINE_IMPERFECT_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_disc2000 )
GAMEL( 1987, disc2001,        0, doppelpot, disc2000, stella8085_state, empty_init, ROT0, "ADP",    "Disc 2001",         MACHINE_IMPERFECT_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_disc2000 )
GAMEL( 1987, fullhous,        0, herzas,    herzas,   stella8085_state, empty_init, ROT0, "Merkur", "Full House",        MACHINE_IMPERFECT_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_adpservice )
GAMEL( 1987, herzas,   herzasf1, herzas,    herzas,   stella8085_state, empty_init, ROT0, "ADP",    "Herz As",           MACHINE_IMPERFECT_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_adpservice )
GAMEL( 1987, herzasf8, herzasf1, herzas,    herzas,   stella8085_state, empty_init, ROT0, "ADP",    "Herz As (F8)",      MACHINE_IMPERFECT_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_adpservice )
GAMEL( 1987, herzasf1,        0, herzas,    herzas,   stella8085_state, empty_init, ROT0, "ADP",    "Herz As (F10)",     MACHINE_IMPERFECT_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_adpservice )
GAMEL( 1987, kniffi,          0, kniffi,    kniffi,   stella8085_state, empty_init, ROT0, "Nova",   "Kniffi",            MACHINE_IMPERFECT_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_disc2000 )
GAMEL( 1987, rasant,          0, rasant,    juwel,    stella8085_state, empty_init, ROT0, "Venus",  "Rasant",            MACHINE_IMPERFECT_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_adpservice )
GAMEL( 1987, sesam,           0, sesam,     sesam,    stella8085_state, empty_init, ROT0, "Merkur", "Sesam",             MACHINE_IMPERFECT_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_disc2000 )
GAMEL( 1987, sprmlti,  sprmltib, macao,     juwel,    stella8085_state, empty_init, ROT0, "Venus",  "Super Multi",       MACHINE_IMPERFECT_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_adpservice )
GAMEL( 1987, sprmltib,        0, macao,     juwel,    stella8085_state, empty_init, ROT0, "Venus",  "Super Multi (DOB)", MACHINE_IMPERFECT_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_adpservice )
GAMEL( 1988, extrbltt,        0, kniffi,    extrbltt, stella8085_state, empty_init, ROT0, "ADP",    "Extrablatt",        MACHINE_IMPERFECT_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_adpservice )
GAMEL( 1988, juwel,           0, juwel,     juwel,    stella8085_state, empty_init, ROT0, "ADP",    "Juwel",             MACHINE_IMPERFECT_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_adpservice )
GAMEL( 1988, mastro,          0, mastro,    juwel,    stella8085_state, empty_init, ROT0, "ADP",    "Astro (Merkur)",    MACHINE_IMPERFECT_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_adpservice )
GAMEL( 1988, sherzas,         0, kniffi,    sherzas,  stella8085_state, empty_init, ROT0, "Merkur", "Super Herz As",     MACHINE_IMPERFECT_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_adpservice )
GAMEL( 1989, disc3000,        0, doppelpot, disc,     stella8085_state, empty_init, ROT0, "ADP",    "Disc 3000",         MACHINE_IMPERFECT_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_disc2000 )
GAMEL( 1989, disciip,         0, juwel,     mclub,    stella8085_state, empty_init, ROT0, "ADP",    "Disc II Plus",      MACHINE_IMPERFECT_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_adpservice )
GAMEL( 1989, discryl,  discrylb, juwel,     mclub,    stella8085_state, empty_init, ROT0, "ADP",    "Disc Royal",        MACHINE_IMPERFECT_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_disc2000 )
GAMEL( 1989, discrylb,        0, juwel,     mclub,    stella8085_state, empty_init, ROT0, "ADP",    "Disc Royal (DOB)",  MACHINE_IMPERFECT_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_disc2000 )
GAMEL( 1989, mas,             0, juwel,     mclub,    stella8085_state, empty_init, ROT0, "MEGA",   "As",                MACHINE_IMPERFECT_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_adpservice )
GAMEL( 1990, v4assef1, v4assef2, kniffi,    mclub,    stella8085_state, empty_init, ROT0, "Venus",  "4 Asse (F1)",       MACHINE_IMPERFECT_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_adpservice )
GAMEL( 1990, v4assef2,        0, kniffi,    mclub,    stella8085_state, empty_init, ROT0, "Venus",  "4 Asse (F2)",       MACHINE_IMPERFECT_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_adpservice )
GAMEL( 1991, macao,           0, macao,     mclub,    stella8085_state, empty_init, ROT0, "MEGA",   "Macao",             MACHINE_IMPERFECT_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_adpservice )
GAMEL( 1991, mbistro,         0, dicemstr,  disc,     stella8085_state, empty_init, ROT0, "MEGA",   "Bistro",            MACHINE_IMPERFECT_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_adpservice )
GAMEL( 1991, mclub,           0, juwel,     mclub,    stella8085_state, empty_init, ROT0, "Merkur", "Club",              MACHINE_IMPERFECT_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_adpservice )
GAMEL( 1991, treffasm,        0, treffasm,  treffasm, stella8085_state, init_treffasm, ROT0, "Merkur", "Treff As (Medaille)", MACHINE_UNEMULATED_PROTECTION | MACHINE_IMPERFECT_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_adpservice )
GAMEL( 1991, superpro,        0, superpro,  mclub,    stella8085_state, empty_init, ROT0, "Merkur", "Super Pro",         MACHINE_IMPERFECT_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_adpservice )
GAMEL( 1992, m21point,        0, juwel,     m21point, stella8085_state, empty_init, ROT0, "MEGA",   "21 Point",          MACHINE_IMPERFECT_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_adpservice )
GAMEL( 1992, karoas,          0, dicemstr,  servicem, stella8085_state, empty_init, ROT0, "ADP",    "Karo As",           MACHINE_IMPERFECT_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_adpservice )
GAMEL( 1992, mmax,            0, mmax,      mmax,     stella8085_state, empty_init, ROT0, "MEGA",   "Max",               MACHINE_IMPERFECT_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_adpservice )
GAMEL( 1992, mtrio,           0, juwel,     mclub,    stella8085_state, empty_init, ROT0, "MEGA",   "Trio",              MACHINE_IMPERFECT_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_adpservice )
// 'STELLA DICE MASTER F2' and 'COPYRIGHT BY ADP LUEBBECKE GERMANY 1993' in ROM
GAMEL( 1993, dicemstr,        0, dicemstr,  dicemstr, stella8085_state, empty_init, ROT0, "Stella", "Dice Master",       MACHINE_IMPERFECT_SOUND | MACHINE_NOT_WORKING | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK, layout_adpservice )
