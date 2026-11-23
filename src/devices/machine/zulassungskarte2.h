// license:BSD-3-Clause
#ifndef MAME_MACHINE_ZULASSUNGSKARTE2_H
#define MAME_MACHINE_ZULASSUNGSKARTE2_H

#pragma once

#include "emu.h"
#include "cpu/avr8/avr8.h"

// ZLK approval card interface.  The card is an ATmega48 with a simple
// synchronous, one-wire host interface; the MCU implementation is added
// behind this boundary when the card firmware dump is available.
class zulassungskarte2_device : public device_t
{
public:
	zulassungskarte2_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);

	void host_w(int state);
	int data_r() const { return m_data; }
	auto data_cb() { return m_data_cb.bind(); }

protected:
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;
	virtual const tiny_rom_entry *device_rom_region() const override ATTR_COLD;

private:
	required_device<atmega88_device> m_mcu;
	devcb_write_line m_data_cb;
	int m_host;
	int m_data;
};

DECLARE_DEVICE_TYPE(ZULASSUNGSKARTE2, zulassungskarte2_device)

#endif
