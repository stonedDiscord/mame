// license:BSD-3-Clause
// copyright-holders:stonedDiscord

#ifndef MAME_ADP_SOUNDKARTE_H
#define MAME_ADP_SOUNDKARTE_H

#pragma once

#include "cpu/avr8/avr8.h"
#include "sound/ymz280b.h"

class adp_soundkarte_device : public device_t
{
public:
	adp_soundkarte_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock = 0);

	void set_sample_region(const char *tag) { subdevice<ymz280b_device>("ymz")->set_device_rom_tag(tag); }
	void duart_output_w(u8 data);
	u8 data_r() { return m_reply; }

protected:
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;
	virtual const tiny_rom_entry *device_rom_region() const override ATTR_COLD;
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

private:
	void mcu_map(address_map &map) ATTR_COLD;
	u8 port_d_r();
	u8 port_b_r();
	void port_d_w(u8 data);
	void port_b_w(u8 data);
	void ymz_irq_w(int state);
	TIMER_CALLBACK_MEMBER(host_lines_w);
	TIMER_CALLBACK_MEMBER(reply_w);

	required_device<at90s2313_device> m_mcu;
	required_device<ymz280b_device> m_ymz;
	u8 m_port_b;
	u8 m_port_d;
	u8 m_read_latch;
	bool m_host_data;
	bool m_host_clock;
	bool m_reply;
	bool m_ymz_irq;
};

DECLARE_DEVICE_TYPE(ADP_SOUNDKARTE, adp_soundkarte_device)

#endif // MAME_ADP_SOUNDKARTE_H
