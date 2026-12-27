// license:BSD-3-Clause
// copyright-holders:stonedDiscord
/*
    Texas Instruments TMS370 8-bit microcontrollers

    Reference: TMS370 Microcontroller Family User's Guide (SPNU127)

    TODO:
    - Only microprocessor mode with external program memory is supported.
    - The timer 1 general-purpose counter, timer 2A, digital ports and data
      EEPROM programming aren't emulated, their registers behave as RAM.
    - The SPI only passes transmitted bytes on, without timing, flags or reception.
    - External interrupts aren't emulated, only the state of the INT1 pin can be read.
    - The watchdog counter can't count external events or pulses.
    - The ADC reference voltage selection isn't emulated.
    - The SCI lacks isosynchronous mode, external clock, multiprocessor modes and
      break detection.
    - Standby and halt modes, wait states and privileged mode aren't emulated.
*/

#include "emu.h"
#include "tms370.h"

#include "370dasm.h"
#include "370ops.h"

#include "machine/nvram.h"

#include <algorithm>

DEFINE_DEVICE_TYPE(TMS370C256A, tms370c256a_device, "tms370c256a", "Texas Instruments TMS370C256A")

tms370_device::tms370_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, u32 clock, unsigned divider, address_map_constructor internal) :
	cpu_device(mconfig, type, tag, owner, clock),
	device_serial_interface(mconfig, *this),
	m_program_config("program", ENDIANNESS_BIG, 8, 16, 0, internal),
	m_divider(divider),
	m_port_e_in(*this, 0),
	m_adc_in(*this, 0),
	m_int1_in(*this, 0),
	m_spi_tx(*this),
	m_txd(*this),
	m_adc_timer(nullptr),
	m_wd_timer(nullptr),
	m_icount(0),
	m_pc(0),
	m_ppc(0),
	m_sp(1),
	m_st(0),
	m_idle(false),
	m_sccr0(0),
	m_int1(0),
	m_sciccr(0),
	m_scictl(0),
	m_baud{ 0, 0 },
	m_txctl(0xc0),
	m_rxctl(0),
	m_rxbuf(0),
	m_txbuf(0),
	m_scipc{ 0, 0 },
	m_scipri(0),
	m_tx_pending(false),
	m_wd_start(0),
	m_wd_base(0),
	m_wd_latch(0),
	m_wd_key(0x55),
	m_wd_reset(false),
	m_t1ctl1(0),
	m_t1ctl2(0),
	m_t1pri(0),
	m_adctl(0),
	m_adstat(0),
	m_addata(0),
	m_adena(0),
	m_adpri(0),
	m_adc_sample(0),
	m_adc_busy(false)
{
}

tms370c256a_device::tms370c256a_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock) :
	tms370_device(mconfig, TMS370C256A, tag, owner, clock, 4, address_map_constructor(FUNC(tms370c256a_device::internal_map), this))
{
}

device_memory_interface::space_config_vector tms370_device::memory_space_config() const
{
	return space_config_vector{ std::make_pair(AS_PROGRAM, &m_program_config) };
}

std::unique_ptr<util::disasm_interface> tms370_device::create_disassembler()
{
	return std::make_unique<tms370_disassembler>();
}

// 1020-102f and 10c0-10ff are on the external bus in microprocessor mode.
void tms370_device::peripheral_map(address_map &map)
{
	map(0x1000, 0x100f).ram();
	map(0x1010, 0x1010).rw(FUNC(tms370_device::sccr0_r), FUNC(tms370_device::sccr0_w));
	map(0x1011, 0x101f).ram(); // system control, interrupts and EEPROM control
	map(0x1017, 0x1017).rw(FUNC(tms370_device::int1_r), FUNC(tms370_device::int1_w));
	map(0x1030, 0x103f).ram(); // SPI
	map(0x1039, 0x1039).w(FUNC(tms370_device::spidat_w));
	map(0x1040, 0x1045).ram(); // timer 1 counter, compare and capture
	map(0x1046, 0x1047).r(FUNC(tms370_device::wdcntr_r)).nopw();
	map(0x1048, 0x1048).w(FUNC(tms370_device::wdrst_w));
	map(0x1049, 0x1049).rw(FUNC(tms370_device::t1ctl1_r), FUNC(tms370_device::t1ctl1_w));
	map(0x104a, 0x104a).rw(FUNC(tms370_device::t1ctl2_r), FUNC(tms370_device::t1ctl2_w));
	map(0x104b, 0x104e).ram(); // timer 1 control and pins
	map(0x104f, 0x104f).rw(FUNC(tms370_device::t1pri_r), FUNC(tms370_device::t1pri_w));
	map(0x1050, 0x1050).rw(FUNC(tms370_device::sciccr_r), FUNC(tms370_device::sciccr_w));
	map(0x1051, 0x1051).rw(FUNC(tms370_device::scictl_r), FUNC(tms370_device::scictl_w));
	map(0x1052, 0x1053).rw(FUNC(tms370_device::baud_r), FUNC(tms370_device::baud_w));
	map(0x1054, 0x1054).rw(FUNC(tms370_device::txctl_r), FUNC(tms370_device::txctl_w));
	map(0x1055, 0x1055).rw(FUNC(tms370_device::rxctl_r), FUNC(tms370_device::rxctl_w));
	map(0x1057, 0x1057).r(FUNC(tms370_device::rxbuf_r)).nopw();
	map(0x1059, 0x1059).rw(FUNC(tms370_device::txbuf_r), FUNC(tms370_device::txbuf_w));
	map(0x105d, 0x105e).rw(FUNC(tms370_device::scipc_r), FUNC(tms370_device::scipc_w));
	map(0x105f, 0x105f).rw(FUNC(tms370_device::scipri_r), FUNC(tms370_device::scipri_w));
	map(0x1060, 0x106f).ram(); // timer 2A
	map(0x1070, 0x1070).rw(FUNC(tms370_device::adctl_r), FUNC(tms370_device::adctl_w));
	map(0x1071, 0x1071).rw(FUNC(tms370_device::adstat_r), FUNC(tms370_device::adstat_w));
	map(0x1072, 0x1072).r(FUNC(tms370_device::addata_r)).nopw();
	map(0x107d, 0x107d).r(FUNC(tms370_device::adin_r)).nopw();
	map(0x107e, 0x107e).rw(FUNC(tms370_device::adena_r), FUNC(tms370_device::adena_w));
	map(0x107f, 0x107f).rw(FUNC(tms370_device::adpri_r), FUNC(tms370_device::adpri_w));
}

void tms370c256a_device::internal_map(address_map &map)
{
	peripheral_map(map);
	map(0x0000, 0x01ff).ram();
	map(0x1e00, 0x1fff).ram().share("eeprom");
}

void tms370c256a_device::device_add_mconfig(machine_config &config)
{
	NVRAM(config, "eeprom", nvram_device::DEFAULT_ALL_0);
}

void tms370_device::device_start()
{
	space(AS_PROGRAM).cache(m_cache);
	space(AS_PROGRAM).specific(m_program);
	m_adc_timer = timer_alloc(FUNC(tms370_device::adc_step), this);
	m_wd_timer = timer_alloc(FUNC(tms370_device::wd_overflow), this);

	// The cold start flag is only set by powering up.
	m_sccr0 = 0x80;

	state_add(STATE_GENPC, "PC", m_pc);
	state_add(STATE_GENPCBASE, "CURPC", m_ppc).noshow();
	state_add(STATE_GENFLAGS, "ST", m_st);
	state_add(1, "SP", m_sp);
	set_icountptr(m_icount);

	save_item(NAME(m_pc));
	save_item(NAME(m_ppc));
	save_item(NAME(m_sp));
	save_item(NAME(m_st));
	save_item(NAME(m_idle));
	save_item(NAME(m_sccr0));
	save_item(NAME(m_int1));
	save_item(NAME(m_sciccr));
	save_item(NAME(m_scictl));
	save_item(NAME(m_baud));
	save_item(NAME(m_txctl));
	save_item(NAME(m_rxctl));
	save_item(NAME(m_rxbuf));
	save_item(NAME(m_txbuf));
	save_item(NAME(m_scipc));
	save_item(NAME(m_scipri));
	save_item(NAME(m_tx_pending));
	save_item(NAME(m_wd_start));
	save_item(NAME(m_wd_base));
	save_item(NAME(m_wd_latch));
	save_item(NAME(m_wd_key));
	save_item(NAME(m_wd_reset));
	save_item(NAME(m_t1ctl1));
	save_item(NAME(m_t1ctl2));
	save_item(NAME(m_t1pri));
	save_item(NAME(m_adctl));
	save_item(NAME(m_adstat));
	save_item(NAME(m_addata));
	save_item(NAME(m_adena));
	save_item(NAME(m_adpri));
	save_item(NAME(m_adc_sample));
	save_item(NAME(m_adc_busy));
}

void tms370_device::device_reset()
{
	m_sccr0 = (m_sccr0 & 0x90) | 0x05;
	m_int1 = 0;

	m_sciccr = m_scictl = 0;
	m_txctl = m_rxctl = 0;
	m_rxbuf = m_txbuf = 0;
	std::fill(std::begin(m_baud), std::end(m_baud), 0);
	std::fill(std::begin(m_scipc), std::end(m_scipc), 0);
	m_scipri = 0;
	sci_configure();

	// The overflow flag tells the program that the watchdog caused the reset.
	m_t1ctl1 = m_t1pri = 0;
	m_t1ctl2 = m_wd_reset ? 0x20 : 0x00;
	m_wd_reset = false;
	m_wd_key = 0x55;
	m_wd_latch = 0;
	wd_restart(0);

	m_adc_timer->adjust(attotime::never);
	m_adctl = m_adstat = m_addata = m_adena = m_adpri = 0;
	m_adc_sample = 0;
	m_adc_busy = false;

	// Reset clears A and B, the rest of the register file is unchanged.
	m_program.write_byte(0, 0);
	m_program.write_byte(1, 0);
	m_sp = 1;
	m_st = 0;
	m_idle = false;
	m_pc = m_ppc = read16(0x7ffe);
}


// System control

u8 tms370_device::sccr0_r()
{
	return m_sccr0;
}

void tms370_device::sccr0_w(u8 data)
{
	// The cold start and oscillator fault flags can only be cleared.
	m_sccr0 = (m_sccr0 & data & 0x90) | (data & 0x60) | 0x05;
}

void tms370_device::spidat_w(u8 data)
{
	// The shift clock isn't emulated, bytes are passed on whole.
	m_spi_tx(data);
}

u8 tms370_device::int1_r()
{
	return m_int1 | (m_int1_in() ? 0x40 : 0x00);
}

void tms370_device::int1_w(u8 data)
{
	m_int1 = data & 0x07;
}

void tms370_device::check_interrupts()
{
	if (!(m_st & (FLAG_IE1 | FLAG_IE2)))
		return;

	// highest priority first (table 5-3)
	struct { bool pending; bool low; u16 vector; } const sources[] =
	{
		{ (m_t1ctl2 & 0x60) == 0x60, bool(BIT(m_t1pri, 6)), 0x7ff4 },
		{ BIT(m_scictl, 5) && (m_rxctl & 0x41) == 0x41, bool(BIT(m_scipri, 5)), 0x7ff2 },
		{ BIT(m_scictl, 5) && (m_txctl & 0x81) == 0x81, bool(BIT(m_scipri, 6)), 0x7ff0 },
		{ (m_adstat & 0x03) == 0x03, bool(BIT(m_adpri, 6)), 0x7fec }
	};

	// Any level 1 request has priority over level 2.
	for (bool const low : { false, true })
	{
		if (!(m_st & (low ? FLAG_IE2 : FLAG_IE1)))
			continue;

		for (auto const &source : sources)
		{
			if (source.pending && source.low == low)
			{
				m_idle = false;
				push(m_st);
				push(m_pc >> 8);
				push(m_pc);
				m_st &= ~(FLAG_IE1 | FLAG_IE2);
				m_pc = read16(source.vector);
				m_icount -= 15;
				return;
			}
		}
	}
}


// Timer 1 watchdog counter (chapter 7)

unsigned tms370_device::wd_prescale() const
{
	switch (BIT(m_t1ctl1, 4, 3))
	{
	case 0: return 1;
	case 4: return 4;
	case 5: return 16;
	case 6: return 64;
	case 7: return 256;
	default: return 0; // pulse accumulation, event input or stopped
	}
}

u16 tms370_device::wd_count() const
{
	unsigned const prescale = wd_prescale();
	u16 const count = m_wd_base + (prescale ? (total_cycles() - m_wd_start) / prescale : 0);
	return count | (BIT(m_t1ctl1, 7) ? 0x8000 : 0);
}

void tms370_device::wd_restart(u16 count)
{
	// The tap select bit forces the top bit of the counter to 1.
	m_wd_base = count | (BIT(m_t1ctl1, 7) ? 0x8000 : 0);
	m_wd_start = total_cycles();
	unsigned const prescale = wd_prescale();
	m_wd_timer->adjust(prescale ? cycles_to_attotime(u64(0x10000 - m_wd_base) * prescale) : attotime::never);
}

void tms370_device::wd_expired()
{
	m_t1ctl2 |= 0x20;
	if (BIT(m_t1ctl2, 7))
	{
		m_wd_reset = true;
		pulse_input_line(INPUT_LINE_RESET, attotime::zero);
	}
}

TIMER_CALLBACK_MEMBER(tms370_device::wd_overflow)
{
	wd_restart(0);
	wd_expired();
}

u8 tms370_device::wdcntr_r(offs_t offset)
{
	// Reading the low byte locks in the high byte.
	if (!offset)
		return m_wd_latch;

	u16 const count = wd_count();
	if (!machine().side_effects_disabled())
		m_wd_latch = count >> 8;
	return count;
}

void tms370_device::wdrst_w(u8 data)
{
	// The key only matters once the watchdog reset is enabled.
	if (BIT(m_t1ctl2, 7))
	{
		if (data != m_wd_key)
		{
			wd_expired();
			return;
		}
		m_wd_key ^= 0xff;
	}
	wd_restart(0);
}

u8 tms370_device::t1ctl1_r()
{
	return m_t1ctl1;
}

void tms370_device::t1ctl1_w(u8 data)
{
	// Enabling the watchdog reset locks the watchdog bits until the next reset.
	if (BIT(m_t1ctl2, 7))
		data = (m_t1ctl1 & 0xf0) | (data & 0x0f);

	u16 const count = wd_count();
	bool const changed = (m_t1ctl1 ^ data) & 0xf0;
	m_t1ctl1 = data;
	if (changed)
		wd_restart(count);
}

u8 tms370_device::t1ctl2_r()
{
	return m_t1ctl2;
}

void tms370_device::t1ctl2_w(u8 data)
{
	// The reset enable can only be set and the overflow flags can only be cleared.
	m_t1ctl2 = (m_t1ctl2 & 0x80) | (data & 0xd0) | (m_t1ctl2 & data & 0x28);
}

u8 tms370_device::t1pri_r()
{
	return m_t1pri;
}

void tms370_device::t1pri_w(u8 data)
{
	m_t1pri = data;
}


// Serial communications interface 1 (chapter 9)

void tms370_device::sci_configure()
{
	if (!BIT(m_scictl, 5))
	{
		receive_register_reset();
		transmit_register_reset();
		m_txctl = (m_txctl & 0x01) | 0xc0;
		m_rxctl &= 0x01;
		m_tx_pending = false;
		m_txd(1);
	}

	set_data_frame(1, BIT(m_sciccr, 0, 3) + 1,
			BIT(m_sciccr, 5) ? (BIT(m_sciccr, 6) ? PARITY_EVEN : PARITY_ODD) : PARITY_NONE,
			BIT(m_sciccr, 7) ? STOP_BITS_2 : STOP_BITS_1);
	unsigned const divisor = (m_baud[0] << 8) | m_baud[1];
	bool const enabled = (m_scictl & 0x30) == 0x30 && BIT(m_sciccr, 4);
	set_rate(enabled ? clock() : 0, (divisor + 1) * 32 * m_divider);
	sci_load();
}

void tms370_device::sci_load()
{
	if (m_tx_pending && (m_scictl & 0x30) == 0x30 && BIT(m_sciccr, 4) && is_transmit_register_empty())
	{
		m_tx_pending = false;
		transmit_register_setup(m_txbuf);
		m_txctl |= 0x80;
	}
}

void tms370_device::tra_callback()
{
	m_txd(transmit_register_get_data_bit());
}

void tms370_device::tra_complete()
{
	sci_load();
	if (is_transmit_register_empty() && BIT(m_txctl, 7))
		m_txctl |= 0x40;
}

void tms370_device::rcv_complete()
{
	receive_register_extract();
	if ((m_scictl & 0x31) != 0x31 || !BIT(m_sciccr, 4))
		return;

	if (BIT(m_rxctl, 6))
		m_rxctl |= 0x88;
	if (is_receive_framing_error())
		m_rxctl |= 0x90;
	if (is_receive_parity_error())
		m_rxctl |= 0x84;
	m_rxbuf = get_received_char();
	m_rxctl |= 0x40;
}

u8 tms370_device::sciccr_r()
{
	return m_sciccr;
}

void tms370_device::sciccr_w(u8 data)
{
	if (data != m_sciccr)
	{
		m_sciccr = data;
		sci_configure();
	}
}

u8 tms370_device::scictl_r()
{
	return m_scictl;
}

void tms370_device::scictl_w(u8 data)
{
	u8 const changed = m_scictl ^ data;
	m_scictl = data;

	// A byte already accepted for transmission is sent even if the transmitter is disabled.
	if (BIT(data, 1) && !BIT(m_txctl, 7))
		m_tx_pending = true;

	// Changing only the transmitter or receiver enable must not reset a frame in progress.
	if (changed & 0x30)
		sci_configure();
	else
		sci_load();
}

u8 tms370_device::baud_r(offs_t offset)
{
	return m_baud[offset];
}

void tms370_device::baud_w(offs_t offset, u8 data)
{
	if (data != m_baud[offset])
	{
		m_baud[offset] = data;
		sci_configure();
	}
}

u8 tms370_device::txctl_r()
{
	return m_txctl;
}

void tms370_device::txctl_w(u8 data)
{
	m_txctl = (m_txctl & 0xc0) | (data & 0x01);
}

u8 tms370_device::rxctl_r()
{
	return m_rxctl;
}

void tms370_device::rxctl_w(u8 data)
{
	m_rxctl = (m_rxctl & 0xfe) | (data & 0x01);
}

u8 tms370_device::rxbuf_r()
{
	if (!machine().side_effects_disabled())
		m_rxctl &= 0x01;
	return m_rxbuf;
}

u8 tms370_device::txbuf_r()
{
	return m_txbuf;
}

void tms370_device::txbuf_w(u8 data)
{
	m_txbuf = data;

	// The flags are frozen while the SCI is held in reset.
	if (BIT(m_scictl, 5))
	{
		m_txctl &= 0x01;
		m_tx_pending = BIT(m_scictl, 1);
		sci_load();
	}
}

u8 tms370_device::scipc_r(offs_t offset)
{
	return m_scipc[offset];
}

void tms370_device::scipc_w(offs_t offset, u8 data)
{
	m_scipc[offset] = data;
}

u8 tms370_device::scipri_r()
{
	return m_scipri;
}

void tms370_device::scipri_w(u8 data)
{
	m_scipri = data;
}


// Analog-to-digital converter 1 (chapter 12)

TIMER_CALLBACK_MEMBER(tms370_device::adc_step)
{
	if (!param)
	{
		// End of sampling, software may select the next channel from here on.
		m_adc_sample = m_adc_in(m_adctl & 0x07);
		m_adctl &= 0x3f;
		m_adc_timer->adjust(cycles_to_attotime(ADC_TOTAL_CYCLES - ADC_SAMPLE_CYCLES), 1);
	}
	else
	{
		m_addata = m_adc_sample;
		m_adstat |= 0x02;
		m_adc_busy = false;
	}
}

u8 tms370_device::adctl_r()
{
	return m_adctl;
}

void tms370_device::adctl_w(u8 data)
{
	m_adctl = data;
	if (BIT(data, 7))
	{
		m_adc_busy = true;
		m_adc_timer->adjust(cycles_to_attotime(ADC_SAMPLE_CYCLES), 0);
	}
	else if (BIT(data, 6))
	{
		// Starting to sample aborts a conversion in progress.
		m_adc_busy = false;
		m_adc_timer->adjust(attotime::never);
	}
}

u8 tms370_device::adstat_r()
{
	return m_adstat | (m_adc_busy ? 0x00 : 0x04);
}

void tms370_device::adstat_w(u8 data)
{
	m_adstat = (m_adstat & data & 0x02) | (data & 0x01);
}

u8 tms370_device::addata_r()
{
	return m_addata;
}

u8 tms370_device::adin_r()
{
	return m_port_e_in() & m_adena;
}

u8 tms370_device::adena_r()
{
	return m_adena;
}

void tms370_device::adena_w(u8 data)
{
	m_adena = data;
}

u8 tms370_device::adpri_r()
{
	return m_adpri;
}

void tms370_device::adpri_w(u8 data)
{
	m_adpri = data;
}


// Instruction execution

u16 tms370_device::read_pair(u8 low)
{
	// The pair selected by R0 is RFF:R0.
	return (m_program.read_byte(u8(low - 1)) << 8) | m_program.read_byte(low);
}

u16 tms370_device::read16(u16 address)
{
	u16 const high = m_program.read_byte(address);
	return (high << 8) | m_program.read_byte(u16(address + 1));
}

void tms370_device::push(u8 value)
{
	m_program.write_byte(++m_sp, value);
}

u8 tms370_device::pop()
{
	return m_program.read_byte(m_sp--);
}

void tms370_device::execute_run()
{
	while (m_icount > 0)
	{
		check_interrupts();
		if (m_idle)
		{
			debugger_wait_hook();
			m_icount = 0;
			return;
		}
		m_ppc = m_pc;
		debugger_instruction_hook(m_pc);
		execute_one();
	}
}

void tms370_device::execute_one()
{
	using namespace tms370;

	auto const code = fetch([this] () { return m_cache.read_byte(m_pc++); });
	auto const op = code.ins.op;
	m_icount -= code.ins.cycles;
	bool const carry = m_st & FLAG_C;
	bool const negative = m_st & FLAG_N;
	bool const zero = m_st & FLAG_Z;
	bool const overflow = m_st & FLAG_V;
	auto const branch = [this, &code] (bool take)
	{
		if (take)
		{
			m_pc += code.displacement;
			m_icount -= 2;
		}
	};

	if (code.ins.op != OP_JMPL && code.ins.op >= OP_JC && code.ins.op <= OP_JZ)
	{
		bool const less = negative != overflow;
		switch (op)
		{
		case OP_JMP: branch(true); break;
		case OP_JN: branch(negative); break;
		case OP_JZ: branch(zero); break;
		case OP_JC: branch(carry); break;
		case OP_JP: branch(!negative && !zero); break;
		case OP_JPZ: branch(!negative); break;
		case OP_JNZ: branch(!zero); break;
		case OP_JNC: branch(!carry); break;
		case OP_JV: branch(overflow); break;
		case OP_JL: branch(less); break;
		case OP_JLE: branch(less || zero); break;
		case OP_JHS: branch(carry || zero); break;
		case OP_JNV: branch(!overflow); break;
		case OP_JGE: branch(!less); break;
		case OP_JG: branch(!less && !zero); break;
		case OP_JLO: branch(!carry && !zero); break;
		default: break;
		}
		return;
	}

	auto const address = [this] (operand arg) -> u16
	{
		switch (arg.type)
		{
		case AM_BREG: return 1;
		case AM_PORT: return 0x1000 + arg.value;
		case AM_STACK: return u8(m_sp + arg.value);
		case AM_INDEXED:
		case AM_WORD_B: return arg.value + m_program.read_byte(1);
		case AM_INDIRECT: return read_pair(arg.value);
		case AM_OFFSET: return s8(arg.value) + read_pair(arg.base);
		default: return arg.value;
		}
	};
	auto const read = [this, op, &address] (operand arg) -> unsigned
	{
		switch (arg.type)
		{
		case AM_STATUS: return m_st;
		case AM_IMM: case AM_WORD: case AM_WORD_B: return address(arg);
		case AM_PAIR: return read_pair(arg.value);
		case AM_OFFSET:
			if (op == OP_MOVW)
				return address(arg);
			break;
		default: break;
		}
		return m_program.read_byte(address(arg));
	};
	auto const flags = [this] (unsigned value, bool c = false, bool v = false)
	{
		m_st = (m_st & 0x0f) | (c ? FLAG_C : 0) | (BIT(value, 7) ? FLAG_N : 0) | (u8(value) ? 0 : FLAG_Z) | (v ? FLAG_V : 0);
	};
	auto const write_pair = [this, &flags] (u8 low, u16 value)
	{
		m_program.write_byte(u8(low - 1), value >> 8);
		m_program.write_byte(low, value);
		flags(value >> 8);
	};

	switch (op)
	{
	case OP_NOP: return;
	case OP_IDLE: m_idle = true; return;
	case OP_LDST: m_st = code.src.value; return;
	case OP_SETC: flags(0, true); return;
	case OP_LDSP: m_sp = m_program.read_byte(1); return;
	case OP_STSP: m_program.write_byte(1, m_sp); return;
	case OP_PUSH:
		{
			u8 const value = read(code.src);
			push(value);
			if (code.src.type != AM_STATUS)
				flags(value);
			return;
		}
	case OP_RTI:
	case OP_RTS:
		m_pc = pop();
		m_pc |= u16(pop()) << 8;
		if (op == OP_RTI)
			m_st = pop();
		return;
	case OP_CALL: case OP_CALLR: case OP_TRAP: case OP_BR: case OP_JMPL:
		{
			u16 const target = (op == OP_TRAP) ? read16(0x7fde - 2 * code.src.value) : address(code.src);
			if (op == OP_CALL || op == OP_CALLR || op == OP_TRAP)
			{
				push(m_pc >> 8);
				push(m_pc);
			}
			m_pc = (op == OP_CALLR || op == OP_JMPL) ? m_pc + target : target;
			return;
		}
	case OP_MOVW: write_pair(code.dst.value, read(code.src)); return;
	case OP_INCW:
		{
			unsigned const old = read(code.dst);
			unsigned const addend = u16(s8(code.src.value));
			unsigned const sum = old + addend;
			write_pair(code.dst.value, sum);
			flags(sum >> 8, sum > 0xffff, BIT(~(old ^ addend) & (old ^ sum), 15));
			return;
		}
	case OP_ILLEGAL:
		logerror("%s: undefined instruction %02x\n", machine().describe_context(), m_cache.read_byte(m_ppc));
		return;
	default: break;
	}

	operand const dest = code.dst.type == AM_NONE ? code.src : code.dst;
	unsigned const src = code.dst.type == AM_NONE ? 0 : read(code.src);
	unsigned const dst = (op == OP_MOV || op == OP_POP) ? 0 : read(dest);
	unsigned result = dst;
	bool c = false, v = false;
	switch (op)
	{
	case OP_MOV: result = src; break;
	case OP_POP:
		result = pop();
		if (dest.type == AM_STATUS)
		{
			m_st = result;
			return;
		}
		break;
	case OP_BTJO:
	case OP_BTJZ:
		result = src & ((op == OP_BTJO) ? dst : ~dst);
		flags(result);
		branch(result != 0);
		return;
	case OP_DJNZ:
		m_program.write_byte(address(dest), dst - 1);
		branch(dst != 1);
		return;
	case OP_CLR: result = 0; break;
	case OP_INV: result = ~dst; break;
	case OP_COMPL: result = u8(-dst); c = !dst; v = result == 0x80; break;
	case OP_SWAP: result = (dst << 4) | (dst >> 4); c = BIT(dst, 4); break;
	case OP_XCHB:
		result = m_program.read_byte(1);
		m_program.write_byte(1, dst);
		break;
	case OP_TST: flags(dst); return;
	case OP_AND: result = dst & src; break;
	case OP_OR: result = dst | src; break;
	case OP_XOR: result = dst ^ src; break;
	case OP_RL: case OP_RLC:
		c = BIT(dst, 7);
		result = (dst << 1) | (((op == OP_RL) ? c : carry) ? 0x01 : 0x00);
		break;
	case OP_RR: case OP_RRC:
		c = BIT(dst, 0);
		result = (dst >> 1) | (((op == OP_RR) ? c : carry) ? 0x80 : 0x00);
		break;
	case OP_MPY: write_pair(1, dst * src); return;
	case OP_DIV:
		{
			unsigned const dividend = read16(0);
			if (!src || dividend / src > 255)
			{
				m_st |= FLAG_C | FLAG_N | FLAG_Z | FLAG_V;
				m_icount += code.ins.cycles - 14;
			}
			else
			{
				m_program.write_byte(0, dividend / src);
				m_program.write_byte(1, dividend % src);
				flags(dividend / src);
			}
			return;
		}
	case OP_DAC: case OP_DSB:
		{
			bool const subtract = op == OP_DSB;
			int const a = (dst >> 4) * 10 + (dst & 15);
			int const b = (src >> 4) * 10 + (src & 15);
			int const decimal = subtract ? (a - b - (carry ? 0 : 1)) : (a + b + (carry ? 1 : 0));
			c = subtract ? decimal >= 0 : decimal >= 100;
			int const digits = (decimal + 200) % 100;
			result = ((digits / 10) << 4) | (digits % 10);
			break;
		}
	case OP_ADD: case OP_ADC: case OP_INC:
		{
			unsigned const rhs = (op == OP_INC) ? 1 : src;
			result = dst + rhs + ((op == OP_ADC && carry) ? 1 : 0);
			c = result > 255;
			v = BIT(~(dst ^ rhs) & (dst ^ result), 7);
			break;
		}
	case OP_SUB: case OP_SBB: case OP_CMP: case OP_DEC:
		{
			unsigned const rhs = (op == OP_DEC) ? 1 : src;
			result = dst - rhs - ((op == OP_SBB && !carry) ? 1 : 0);
			c = result <= 255;
			v = BIT((dst ^ rhs) & (dst ^ result), 7);
			if (op == OP_CMP)
			{
				flags(result, c, v);
				return;
			}
			break;
		}
	default: return;
	}
	flags(result, c, v);
	m_program.write_byte(address(dest), result);
}
