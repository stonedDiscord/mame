// license:BSD-3-Clause
// copyright-holders:stonedDiscord
/*
    Mitsubishi M38867 (3886 group)

    Reference: Mitsubishi 3886 Group datasheet (register map, figures 7, 16,
    19, 20 and 47-49).  Basic GPIO, timer mode and ADC are implemented.

    TODO: synchronous serial I/O1, external-clock serial I/O2, DAC, PWM,
    I2C, data bus buffers, watchdog, external interrupts, timer pulse/event
    modes and low-speed clock operation.
    Timer 1/2 currently restart their shared prescaler independently;
    timer X/Y stop/resume does not preserve the counter/prescaler phase.
*/

#include "emu.h"
#include "m3886.h"

#include <algorithm>
#include <iterator>

DEFINE_DEVICE_TYPE(M38867, m38867_device, "m38867", "Mitsubishi M38867")

m38867_device::m38867_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock) :
	m740_device(mconfig, M38867, tag, owner, clock),
	device_serial_interface(mconfig, *this),
	m_read_port(*this, 0xff),
	m_write_port(*this),
	m_read_analog(*this, 0),
	m_adc_timer(nullptr),
	m_adc_result(0),
	m_adc_control(8),
	m_adc_mode(0),
	m_adc_low(false),
	m_txd(*this),
	m_serial_control(0),
	m_uart_control(0xe0),
	m_brg(0),
	m_serial_status(0x80),
	m_receive_data(0),
	m_transmit_data(0),
	m_sclk2(*this),
	m_sout2(*this),
	m_sio2_timer(nullptr),
	m_sio2_control(0),
	m_sio2_data(0),
	m_sio2_bits(0),
	m_sio2_clock(true),
	m_port{},
	m_direction{},
	m_interrupt{},
	m_cpu_mode(0),
	m_timer_mode(0),
	m_reload{},
	m_timer{}
{
	m_program_config.m_internal_map = address_map_constructor(FUNC(m38867_device::internal_map), this);
}

void m38867_device::internal_map(address_map &map)
{
	map(0x0040, 0x043f).ram();
	map(0x0000, 0x0011).rw(FUNC(m38867_device::port_r), FUNC(m38867_device::port_w));
	map(0x0018, 0x001c).rw(FUNC(m38867_device::serial_r), FUNC(m38867_device::serial_w));
	map(0x001d, 0x001d).lr8(NAME([this] () -> u8 { return m_sio2_control; })).w(FUNC(m38867_device::sio2_control_w));
	map(0x001f, 0x001f).lr8(NAME([this] () -> u8 { return m_sio2_data; })).w(FUNC(m38867_device::sio2_w));
	map(0x0020, 0x0022).rw(FUNC(m38867_device::timer_r), FUNC(m38867_device::timer_w));
	map(0x0023, 0x0023).lr8(NAME([this] () -> u8 { return m_timer_mode; })).w(FUNC(m38867_device::timer_mode_w));
	map(0x0024, 0x0027).lrw8(
		NAME([this] (offs_t offset) -> u8 { return timer_r(offset + 4); }),
		NAME([this] (offs_t offset, u8 data) { timer_w(offset + 4, data); }));
	map(0x0034, 0x0035).rw(FUNC(m38867_device::adc_r), FUNC(m38867_device::adc_w));
	map(0x0038, 0x0038).lrw8(
		NAME([this] () -> u8 { return adc_r(2); }),
		NAME([this] (u8 data) { adc_w(2, data); }));
	map(0x003b, 0x003b).lr8(NAME([this] () -> u8 { return m_cpu_mode; })).w(FUNC(m38867_device::cpu_mode_w));
	map(0x003c, 0x003f).rw(FUNC(m38867_device::interrupt_r), FUNC(m38867_device::interrupt_w));
}

void m38867_device::device_start()
{
	m740_device::device_start();
	for (unsigned i = 0; i < 4; i++)
		m_timer[i] = timer_alloc(FUNC(m38867_device::timer_expired), this);
	m_adc_timer = timer_alloc(FUNC(m38867_device::adc_complete), this);
	m_sio2_timer = timer_alloc(FUNC(m38867_device::sio2_clock), this);

	save_item(NAME(m_port));
	save_item(NAME(m_direction));
	save_item(NAME(m_interrupt));
	save_item(NAME(m_cpu_mode));
	save_item(NAME(m_timer_mode));
	save_item(NAME(m_reload));
	save_item(NAME(m_adc_result));
	save_item(NAME(m_adc_control));
	save_item(NAME(m_adc_mode));
	save_item(NAME(m_adc_low));
	save_item(NAME(m_serial_control));
	save_item(NAME(m_uart_control));
	save_item(NAME(m_brg));
	save_item(NAME(m_serial_status));
	save_item(NAME(m_receive_data));
	save_item(NAME(m_transmit_data));
	save_item(NAME(m_sio2_control));
	save_item(NAME(m_sio2_data));
	save_item(NAME(m_sio2_bits));
	save_item(NAME(m_sio2_clock));
}

void m38867_device::device_reset()
{
	m740_device::device_reset();
	std::fill(std::begin(m_direction), std::end(m_direction), 0);
	std::fill(std::begin(m_interrupt), std::end(m_interrupt), 0);
	std::fill(std::begin(m_reload), std::end(m_reload), 0xff);
	m_timer_mode = 0;
	m_adc_control = 8;
	m_adc_mode = 0;
	m_adc_low = false;
	m_adc_timer->adjust(attotime::never);
	m_serial_control = 0;
	m_uart_control = 0xe0;
	m_serial_status = 0x80;
	transmit_register_reset();
	receive_register_reset();
	update_serial();
	m_txd(1);
	m_sio2_control = 0;
	m_sio2_bits = 0;
	m_sio2_clock = true;
	m_sio2_timer->adjust(attotime::never);
	cpu_mode_w(0x48); // CNVSS low, middle-speed clock
	update_irqs();
	for (unsigned i = 0; i < 4; i++)
		restart_timer(i);
}

u8 m38867_device::port_r(offs_t offset)
{
	unsigned const port = offset >> 1;
	return BIT(offset, 0) ? m_direction[port] :
		(m_port[port] & m_direction[port]) | (m_read_port[port]() & ~m_direction[port]);
}

void m38867_device::port_w(offs_t offset, u8 data)
{
	unsigned const port = offset >> 1;
	if (BIT(offset, 0))
		m_direction[port] = data;
	else
		m_port[port] = data;
	m_write_port[port](m_port[port] & m_direction[port]);
}

void m38867_device::cpu_mode_w(u8 data)
{
	m_cpu_mode = data;
	m_SP = (m_SP & 0xff) | (BIT(data, 2) ? 0x100 : 0);
	// The secondary oscillator is not modelled yet.
	set_clock_scale(BIT(data, 6) ? 0.25 : 1.0);
}

u8 m38867_device::interrupt_r(offs_t offset)
{
	return m_interrupt[offset];
}

void m38867_device::interrupt_w(offs_t offset, u8 data)
{
	// Software can clear requests, but cannot set them.
	if (offset < 2)
		m_interrupt[offset] &= data;
	else
		m_interrupt[offset] = offset == 3 ? data & 0x7f : data;
	update_irqs();
}

void m38867_device::update_irqs()
{
	u16 const pending = (m_interrupt[0] & m_interrupt[2]) | ((m_interrupt[1] & m_interrupt[3] & 0x7f) << 8);
	m_irq_state = bool(pending);
	m_irq_vector = 0xffdc; // BRK when no hardware interrupt is pending
	for (unsigned i = 0; i < 15; i++)
	{
		if (BIT(pending, i))
		{
			m_irq_vector = 0xfffa - 2 * i;
			break;
		}
	}
}

u16 m38867_device::interrupt_vector()
{
	if (!m_irq_taken)
		return 0xffdc;
	u16 const vector = m_irq_vector;
	unsigned const source = (0xfffa - vector) / 2;
	m_interrupt[source / 8] &= ~(1 << (source % 8));
	update_irqs();
	return vector;
}

// Offsets correspond to 0x20-0x27, excluding the mode register at 0x23.
u8 m38867_device::timer_r(offs_t offset)
{
	unsigned const timer = offset < 3 ? (offset == 2 ? 1 : 0) : (offset < 6 ? 2 : 3);
	unsigned const prescaler = timer < 2 ? 0 : (timer == 2 ? 4 : 6);
	if (m_timer[timer]->remaining() == attotime::never)
		return m_reload[offset];
	u64 const clocks = m_timer[timer]->remaining().as_ticks(unscaled_clock());
	u64 const ticks = clocks ? (clocks - 1) / 16 : 0;
	return offset == prescaler ? ticks % (m_reload[prescaler] + 1) : ticks / (m_reload[prescaler] + 1);
}

void m38867_device::timer_w(offs_t offset, u8 data)
{
	m_reload[offset] = data;
	if (offset == 0)
	{
		restart_timer(0);
		restart_timer(1);
	}
	else
		restart_timer(offset < 3 ? offset - 1 : (offset < 6 ? 2 : 3));
}

void m38867_device::timer_mode_w(u8 data)
{
	m_timer_mode = data;
	restart_timer(2);
	restart_timer(3);
}

void m38867_device::restart_timer(unsigned timer)
{
	unsigned const prescaler = timer < 2 ? 0 : (timer == 2 ? 4 : 6);
	unsigned const counter = timer < 2 ? timer + 1 : prescaler + 1;
	unsigned const mode = timer == 2 ? (m_timer_mode & 0x0f) : (m_timer_mode >> 4);
	if (timer >= 2 && (mode & 0x0b))
		m_timer[timer]->adjust(attotime::never);
	else
		m_timer[timer]->adjust(attotime::from_ticks(16 * (m_reload[prescaler] + 1) * (m_reload[counter] + 1), unscaled_clock()), timer);
}

TIMER_CALLBACK_MEMBER(m38867_device::timer_expired)
{
	static constexpr u8 REQUEST[4] = { 0x40, 0x80, 0x10, 0x20 };
	m_interrupt[0] |= REQUEST[param];
	update_irqs();
	restart_timer(param);
}

u8 m38867_device::adc_r(offs_t offset)
{
	if (!offset)
		return m_adc_control;
	if (offset == 2)
	{
		if (!machine().side_effects_disabled())
			m_adc_low = true;
		return m_adc_result >> 8;
	}
	u8 const result = m_adc_low ? m_adc_result : (m_adc_result >> 2);
	if (!machine().side_effects_disabled())
		m_adc_low = false;
	return result;
}

void m38867_device::adc_w(offs_t offset, u8 data)
{
	if (offset == 2)
		m_adc_mode = data & 0x80;
	else if (!offset)
	{
		m_adc_control = data;
		if (!BIT(data, 3))
		{
			m_adc_low = false;
			m_adc_timer->adjust(attotime::from_ticks(BIT(m_adc_mode, 7) ? 100 : 122, unscaled_clock()));
		}
	}
}

TIMER_CALLBACK_MEMBER(m38867_device::adc_complete)
{
	m_adc_result = m_read_analog[m_adc_control & 7]() & 0x3ff;
	if (BIT(m_adc_mode, 7))
		m_adc_result &= 0x3fc;
	m_adc_control |= 8;
	m_interrupt[1] |= 0x40;
	update_irqs();
}

u8 m38867_device::serial_r(offs_t offset)
{
	switch (offset)
	{
	case 0:
		if (!machine().side_effects_disabled())
			m_serial_status &= ~0x02;
		return m_receive_data;
	case 1: return m_serial_status;
	case 2: return m_serial_control;
	case 3: return m_uart_control | 0xe0;
	case 4: return m_brg;
	}
	return 0xff;
}

void m38867_device::serial_w(offs_t offset, u8 data)
{
	switch (offset)
	{
	case 0:
		if ((m_serial_control & 0xd0) == 0x90)
		{
			if (is_transmit_register_empty())
				transmit(data);
			else
			{
				m_transmit_data = data;
				m_serial_status &= ~0x01;
			}
		}
		break;
	case 1:
		m_serial_status &= ~0x78;
		break;
	case 2:
		m_serial_control = data;
		if (!BIT(data, 7))
		{
			m_serial_status = 0x80;
			transmit_register_reset();
			receive_register_reset();
		}
		else if (BIT(data, 4) && is_transmit_register_empty())
			m_serial_status |= 0x05;
		update_serial();
		break;
	case 3:
		m_uart_control = data;
		update_serial();
		break;
	case 4:
		m_brg = data;
		update_serial();
		break;
	}
}

void m38867_device::update_serial()
{
	set_data_frame(1, BIT(m_uart_control, 0) ? 7 : 8,
		BIT(m_uart_control, 1) ? (BIT(m_uart_control, 2) ? PARITY_ODD : PARITY_EVEN) : PARITY_NONE,
		BIT(m_uart_control, 3) ? STOP_BITS_2 : STOP_BITS_1);
	unsigned const divisor = 16 * (BIT(m_serial_control, 0) ? 4 : 1) * (m_brg + 1);
	bool const internal_uart = (m_serial_control & 0xc2) == 0x80;
	set_rcv_rate(internal_uart && BIT(m_serial_control, 5) ? unscaled_clock() : 0, divisor);
	set_tra_rate(internal_uart && BIT(m_serial_control, 4) ? unscaled_clock() : 0, divisor);
}

void m38867_device::transmit(u8 data)
{
	transmit_register_setup(data);
	m_serial_status = (m_serial_status | 0x01) & ~0x04;
	if (!BIT(m_serial_control, 3))
	{
		m_interrupt[0] |= 0x08;
		update_irqs();
	}
}

void m38867_device::tra_callback()
{
	m_txd(transmit_register_get_data_bit());
}

void m38867_device::tra_complete()
{
	if (!BIT(m_serial_status, 0))
		transmit(m_transmit_data);
	else
	{
		m_serial_status |= 0x04;
		if (BIT(m_serial_control, 3))
		{
			m_interrupt[0] |= 0x08;
			update_irqs();
		}
	}
}

void m38867_device::rcv_complete()
{
	receive_register_extract();
	if (is_receive_parity_error())
		m_serial_status |= 0x50;
	if (is_receive_framing_error())
		m_serial_status |= 0x60;
	if (BIT(m_serial_status, 1))
		m_serial_status |= 0x48; // overrun and summing error
	m_receive_data = get_received_char();
	m_serial_status |= 0x02;
	m_interrupt[0] |= 0x04;
	update_irqs();
}

void m38867_device::sio2_control_w(u8 data)
{
	m_sio2_control = data;
	if (!BIT(data, 6))
		m_sio2_timer->adjust(attotime::never);
}

void m38867_device::sio2_w(u8 data)
{
	m_sio2_data = data;
	m_sio2_bits = 8;
	m_sio2_clock = true;
	if (BIT(m_sio2_control, 6))
	{
		static constexpr unsigned DIVISOR[8] = { 8, 16, 32, 64, 0, 0, 128, 256 };
		unsigned const divisor = DIVISOR[m_sio2_control & 7];
		if (divisor)
		{
			attotime const half_period = attotime::from_ticks(divisor / 2, unscaled_clock());
			m_sclk2(1);
			m_sio2_timer->adjust(half_period, 0, half_period);
		}
	}
}

TIMER_CALLBACK_MEMBER(m38867_device::sio2_clock)
{
	m_sio2_clock = !m_sio2_clock;
	if (!m_sio2_clock)
		m_sout2(BIT(m_sio2_data, BIT(m_sio2_control, 5) ? 7 : 0));
	else
	{
		u8 const input = BIT(m_read_port[7](), 0);
		m_sio2_data = BIT(m_sio2_control, 5) ? (m_sio2_data << 1) | input : (m_sio2_data >> 1) | (input << 7);
		if (!--m_sio2_bits)
		{
			m_sio2_timer->adjust(attotime::never);
			m_interrupt[1] |= 0x04;
			update_irqs();
		}
	}
	m_sclk2(m_sio2_clock);
}
