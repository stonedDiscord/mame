// license:BSD-3-Clause
// copyright-holders:stonedDiscord
#include "emu.h"
#include "serienplan.h"

DEFINE_DEVICE_TYPE(ADP_SERIENPLAN, adp_serienplan_device, "adp_serienplan", "ADP Serienplan Display Board")

adp_serienplan_device::adp_serienplan_device(machine_config const &mconfig, char const *tag, device_t *owner, uint32_t clock)
	: device_t(mconfig, ADP_SERIENPLAN, tag, owner, clock)
	, device_adp_bus_interface(mconfig, *this)
	, m_latch_cb(*this)
{
}

void adp_serienplan_device::device_start()
{
	save_item(NAME(m_shift));
	save_item(NAME(m_latch));
	save_item(NAME(m_bits));
	save_item(NAME(m_data));
	save_item(NAME(m_clock));
	save_item(NAME(m_enable));
}

void adp_serienplan_device::device_reset()
{
	m_shift = 0;
	m_latch = 0;
	m_bits = 0;
	m_data = 0;
	m_clock = 0;
	m_enable = 0;
}

void adp_serienplan_device::data_w(int state)
{
	m_data = state;
}

void adp_serienplan_device::clock_w(int state)
{
	if (state && !m_clock)
	{
		m_shift = (m_shift << 1) | bool(m_data);
		if (m_bits < 8)
			++m_bits;
	}
	m_clock = state;
}

void adp_serienplan_device::enable_w(int state)
{
	if (state && !m_enable && m_bits == 8)
	{
		m_latch = m_shift;
		m_latch_cb(m_latch);
		output_latch(m_latch);
		output_data(BIT(m_latch, 0));
		m_bits = 0;
	}
	m_enable = state;
}
