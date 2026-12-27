// license:BSD-3-Clause
// copyright-holders:OpenAI

// Texas Instruments TMS370, see SPNU127 chapters 3 and 16.
// External memory mode. Peripheral file and register file are mapped by the board.
// TODO: interrupt controller, low-power modes, exact instruction timing.

#include "emu.h"
#include "tms370.h"
#include "370dasm.h"
#include "370ops.h"

DEFINE_DEVICE_TYPE(TMS370, tms370_device, "tms370", "Texas Instruments TMS370")

tms370_device::tms370_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock) :
	cpu_device(mconfig, TMS370, tag, owner, clock),
	device_serial_interface(mconfig, *this),
	m_config("program", ENDIANNESS_BIG, 8, 16, 0, address_map_constructor(FUNC(tms370_device::internal_map), this)),
	m_port_e_in(*this, 0),
	m_adc_in(*this, 0),
	m_txd(*this)
{
}

device_memory_interface::space_config_vector tms370_device::memory_space_config() const
{
	return { { AS_PROGRAM, &m_config } };
}

std::unique_ptr<util::disasm_interface> tms370_device::create_disassembler()
{
	return std::make_unique<tms370_disassembler>();
}

void tms370_device::internal_map(address_map &map)
{
	// External processor mode with MC high. Cold start and fault flags clear on zero.
	map(0x1010, 0x1010).lrw8(
		NAME([this]() -> u8 { return m_sccr0; }),
		NAME([this](u8 data) { m_sccr0 = (m_sccr0 & data & 0x90) | (data & 0x60) | 0x05; }));

	map(0x1050, 0x105f).lrw8(
		NAME([this](offs_t offset) -> u8
		{
			switch (offset)
			{
			case 4: return m_txctl;
			case 5: return m_rxctl;
			case 7:
				if (!machine().side_effects_disabled())
					m_rxctl &= 1;
				break;
			}
			return m_sci[offset];
		}),
		NAME([this](offs_t offset, u8 data)
		{
			switch (offset)
			{
			case 4: m_txctl = (m_txctl & 0xc0) | (data & 1); return;
			case 5: m_rxctl = (m_rxctl & 0xfe) | (data & 1); return;
			case 7: return;
			case 9:
				m_sci[9] = data;
				m_txctl &= 1; // TXBUF now holds a byte, the shift register may still be busy
				sci_load();
				return;
			}
			u8 const changed = m_sci[offset] ^ data;
			m_sci[offset] = data;
			// Changing just TXENA or RXENA must not reset a frame in progress.
			if (offset == 1 && !(changed & 0x30))
				sci_load();
			else if (offset <= 3 && changed)
				sci_configure();
		}));

	map(0x1070, 0x1070).lrw8(
		NAME([this]() -> u8 { return m_adctl; }),
		NAME([this](u8 data)
		{
			m_adctl = data;
			if (BIT(data, 6))
				m_adc_timer->adjust(attotime::never);
			if (BIT(data, 7))
				m_adc_timer->adjust(clocks_to_attotime(164));
		}));
	map(0x1071, 0x1071).lrw8(
		NAME([this]() -> u8 { return m_adstat | (BIT(m_adctl, 7) ? 0 : 4); }),
		NAME([this](u8 data) { m_adstat = (m_adstat & data & 2) | (data & 1); }));
	map(0x1072, 0x1072).lr8(NAME([this]() -> u8 { return m_addata; }));
	map(0x107d, 0x107d).lr8(NAME([this]() -> u8 { return m_port_e_in() & m_adena; }));
	map(0x107e, 0x107e).lrw8(
		NAME([this]() -> u8 { return m_adena; }),
		NAME([this](u8 data) { m_adena = data; }));
}

TIMER_CALLBACK_MEMBER(tms370_device::adc_complete)
{
	m_addata = m_adc_in(m_adctl & 7);
	m_adctl &= 0x3f;
	m_adstat |= 2;
}

void tms370_device::device_start()
{
	m_mem = &space(AS_PROGRAM);
	set_icountptr(m_icount);
	m_adc_timer = timer_alloc(FUNC(tms370_device::adc_complete), this);
	state_add(STATE_GENPC, "PC", m_pc);
	state_add(STATE_GENPCBASE, "CURPC", m_pc).noshow();
	state_add(STATE_GENFLAGS, "ST", m_st);
	state_add(1, "SP", m_sp);
	save_item(NAME(m_pc));
	save_item(NAME(m_sp));
	save_item(NAME(m_st));
	save_item(NAME(m_idle));
	save_item(NAME(m_adctl));
	save_item(NAME(m_adstat));
	save_item(NAME(m_addata));
	save_item(NAME(m_adena));
	save_item(NAME(m_sccr0));
	save_item(NAME(m_txctl));
	save_item(NAME(m_rxctl));
	save_item(NAME(m_sci));
}

u16 tms370_device::read16(u16 address)
{
	u16 const high = m_mem->read_byte(address);
	return (high << 8) | m_mem->read_byte(u16(address + 1));
}

void tms370_device::device_reset()
{
	m_sccr0 = 0x85;
	std::fill_n(m_sci, 16, 0);
	sci_configure();
	m_adc_timer->adjust(attotime::never);
	m_adctl = m_adstat = m_addata = m_adena = 0;
	m_pc = read16(0x7ffe);
	m_sp = 1;
	m_st = 0;
	m_idle = false;
}

void tms370_device::push(u8 value)
{
	m_mem->write_byte(++m_sp, value);
}

u8 tms370_device::pop()
{
	return m_mem->read_byte(m_sp--);
}

// SCI1 asynchronous mode with internal baud generator (SPNU127, chapter 9).
void tms370_device::sci_configure()
{
	u8 const format = m_sci[0];
	if (!BIT(m_sci[1], 5))
	{
		receive_register_reset();
		transmit_register_reset();
		m_txctl = (m_txctl & 1) | 0xc0;
		m_rxctl &= 1;
		m_txd(1);
	}

	set_data_frame(1, (format & 7) + 1,
			BIT(format, 5) ? (BIT(format, 6) ? PARITY_EVEN : PARITY_ODD) : PARITY_NONE,
			BIT(format, 7) ? STOP_BITS_2 : STOP_BITS_1);
	unsigned const divisor = (m_sci[2] << 8) | m_sci[3];
	bool const enabled = (m_sci[1] & 0x30) == 0x30 && BIT(format, 4);
	set_rate(enabled ? clock() : 0, (divisor + 1) * 32);
	sci_load();
}

void tms370_device::sci_load()
{
	if ((m_sci[1] & 0x32) == 0x32 && BIT(m_sci[0], 4)
			&& !BIT(m_txctl, 7) && is_transmit_register_empty())
	{
		transmit_register_setup(m_sci[9]);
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
	if (is_transmit_register_empty())
		m_txctl |= 0x40;
}

void tms370_device::rcv_complete()
{
	receive_register_extract();
	if ((m_sci[1] & 0x31) != 0x31 || !BIT(m_sci[0], 4))
		return;

	if (BIT(m_rxctl, 6))
		m_rxctl |= 0x88;
	if (is_receive_framing_error())
		m_rxctl |= 0x90;
	if (is_receive_parity_error())
		m_rxctl |= 0x84;
	m_sci[7] = get_received_char();
	m_rxctl |= 0x40;
}

void tms370_device::sci_interrupt()
{
	if (!(m_st & 0x0c) || !BIT(m_sci[1], 5) || !((m_txctl | m_rxctl) & 1))
		return;

	// IE1 has priority over IE2. The receiver wins ties within a level.
	for (u8 const enable : { 0x04, 0x08 })
	{
		if (!(m_st & enable))
			continue;

		bool const rx = (m_rxctl & 0x41) == 0x41 && BIT(m_sci[15], 5) == (enable == 8);
		bool const tx = (m_txctl & 0x81) == 0x81 && BIT(m_sci[15], 6) == (enable == 8);
		if (rx || tx)
		{
			m_idle = false;
			push(m_st);
			push(m_pc >> 8);
			push(m_pc);
			m_st &= ~0x0c;
			m_pc = read16(rx ? 0x7ff2 : 0x7ff0);
			m_icount -= 14;
			return;
		}
	}
}

void tms370_device::execute_run()
{
	while (m_icount > 0)
	{
		sci_interrupt();
		if (m_idle)
			break;
		debugger_instruction_hook(m_pc);
		execute_one();
	}
	if (m_idle)
		m_icount = 0;
}

void tms370_device::execute_one()
{
	using namespace tms370;
	constexpr u8 C = 0x80, N = 0x40, Z = 0x20, V = 0x10;
	auto const code = fetch([this]() { return m_mem->read_byte(m_pc++); });
	auto const op = code.ins.op;
	m_icount -= code.ins.cycles;
	bool const carry = m_st & C;
	bool const negative = m_st & N;
	bool const zero = m_st & Z;
	bool const overflow = m_st & V;
	auto branch = [&](bool take)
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

	auto address = [&](operand arg) -> u16
	{
		switch (arg.type)
		{
		case breg: return 1;
		case port: return 0x1000 + arg.value;
		case stack: return u8(m_sp + arg.value);
		case indexed: case word_b: return arg.value + m_mem->read_byte(1);
		case indirect: return read16(u8(arg.value - 1));
		case offset: return arg.value + read16(u8(arg.base - 1));
		default: return arg.value;
		}
	};
	auto read = [&](operand arg) -> unsigned
	{
		switch (arg.type)
		{
		case status: return m_st;
		case imm: case word: case word_b: return address(arg);
		case pair: return read16(u8(arg.value - 1));
		case offset:
			if (op == OP_MOVW)
				return address(arg);
			break;
		default: break;
		}
		return m_mem->read_byte(address(arg));
	};
	auto flags = [&](unsigned value, bool c = false, bool v = false)
	{
		m_st = (m_st & 0x0f) | (c ? C : 0) | (BIT(value, 7) ? N : 0) | (u8(value) ? 0 : Z) | (v ? V : 0);
	};
	auto write_pair = [&](u8 low, u16 value)
	{
		m_mem->write_byte(u8(low - 1), value >> 8);
		m_mem->write_byte(low, value);
		flags(value >> 8);
	};

	switch (op)
	{
	case OP_NOP: return;
	case OP_IDLE: m_idle = true; return;
	case OP_LDST: m_st = code.src.value; return;
	case OP_SETC: flags(0, true); return;
	case OP_LDSP: m_sp = m_mem->read_byte(1); return;
	case OP_STSP: m_mem->write_byte(1, m_sp); return;
	case OP_PUSH:
		{
			u8 const value = read(code.src);
			push(value);
			if (code.src.type != status)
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
			u16 const target = op == OP_TRAP ? read16(0x7fde - 2 * code.src.value) : address(code.src);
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
		logerror("%s: undefined TMS370 instruction\n", machine().describe_context());
		return;
	default: break;
	}

	operand const dest = code.dst.type == none ? code.src : code.dst;
	unsigned const src = code.dst.type == none ? 0 : read(code.src);
	unsigned const dst = (op == OP_MOV || op == OP_POP) ? 0 : read(dest);
	unsigned result = dst;
	bool c = false, v = false;
	switch (op)
	{
	case OP_MOV: result = src; break;
	case OP_POP:
		result = pop();
		if (dest.type == status)
		{
			m_st = result;
			return;
		}
		break;
	case OP_BTJO:
	case OP_BTJZ:
		result = src & (op == OP_BTJO ? dst : ~dst);
		flags(result);
		branch(result != 0);
		return;
	case OP_DJNZ:
		m_mem->write_byte(address(dest), dst - 1);
		branch(dst != 1);
		return;
	case OP_CLR: result = 0; break;
	case OP_INV: result = ~dst; break;
	case OP_COMPL: result = -dst; c = !dst; break;
	case OP_SWAP: result = (dst << 4) | (dst >> 4); break;
	case OP_XCHB:
		result = m_mem->read_byte(1);
		m_mem->write_byte(1, dst);
		break;
	case OP_TST: flags(dst); return;
	case OP_AND: result = dst & src; break;
	case OP_OR: result = dst | src; break;
	case OP_XOR: result = dst ^ src; break;
	case OP_RL: case OP_RLC:
		c = BIT(dst, 7);
		result = (dst << 1) | (op == OP_RL ? c : carry);
		break;
	case OP_RR: case OP_RRC:
		c = BIT(dst, 0);
		result = (dst >> 1) | ((op == OP_RR ? c : carry) << 7);
		break;
	case OP_MPY: write_pair(1, dst * src); return;
	case OP_DIV:
		{
			unsigned const dividend = read16(0);
			if (!src || dividend / src > 255)
				{
				m_st |= C | N | Z | V;
				m_icount += code.ins.cycles - 14;
			}
			else
			{
				m_mem->write_byte(0, dividend / src);
				m_mem->write_byte(1, dividend % src);
				flags(dividend / src);
			}
			return;
		}
	case OP_DAC: case OP_DSB:
		{
			bool const subtract = op == OP_DSB;
			int const a = (dst >> 4) * 10 + (dst & 15);
			int const b = (src >> 4) * 10 + (src & 15);
			int const decimal = subtract ? a - b - !carry : a + b + carry;
			c = subtract ? decimal >= 0 : decimal >= 100;
			int const digits = (decimal + 200) % 100;
			result = ((digits / 10) << 4) | (digits % 10);
			break;
		}
	case OP_ADD: case OP_ADC: case OP_INC:
		{
			unsigned const rhs = op == OP_INC ? 1 : src;
			result = dst + rhs + (op == OP_ADC && carry);
			c = result > 255;
			v = BIT(~(dst ^ rhs) & (dst ^ result), 7);
			break;
		}
	case OP_SUB: case OP_SBB: case OP_CMP: case OP_DEC:
		{
			unsigned const rhs = op == OP_DEC ? 1 : src;
			result = dst - rhs - (op == OP_SBB && !carry);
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
	m_mem->write_byte(address(dest), result);
}
