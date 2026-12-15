// license:BSD-3-Clause
// copyright-holders:stonedDiscord
#ifndef MAME_BUS_ADP_SERIENPLAN_H
#define MAME_BUS_ADP_SERIENPLAN_H

#pragma once

#include "bus.h"

class adp_serienplan_device : public device_t, public device_adp_bus_interface
{
public:
	adp_serienplan_device(machine_config const &mconfig, char const *tag, device_t *owner, uint32_t clock = 0);

	auto latch_callback() { return m_latch_cb.bind(); }
	u8 latched_data() const { return m_latch; }

	virtual void data_w(int state) override;
	virtual void clock_w(int state) override;
	virtual void enable_w(int state) override;

protected:
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

private:
	devcb_write8 m_latch_cb;
	u8 m_shift = 0;
	u8 m_latch = 0;
	u8 m_bits = 0;
	int m_data = 0;
	int m_clock = 0;
	int m_enable = 0;
};

DECLARE_DEVICE_TYPE(ADP_SERIENPLAN, adp_serienplan_device)

#endif // MAME_BUS_ADP_SERIENPLAN_H
