// license:BSD-3-Clause
// copyright-holders:stonedDiscord
#ifndef MAME_MACHINE_JCM_EBA11_H
#define MAME_MACHINE_JCM_EBA11_H

#pragma once

#include "cpu/m6502/m3886.h"
#include "machine/74165.h"

// Firmware-driven bill acceptor. Serial signals use logic levels, idle high.
// The serial protocol and framing are selected by the acceptor firmware.
// Bind the host UART TX output to rxd_w and txd_handler to the host UART RX input.
// Firmware ROMs are searched in jcm_eba11; set_default_bios_tag selects a variant.
class jcm_eba11_device : public device_t
{
public:
	static constexpr feature_type unemulated_features() { return feature::CONTROLS; }

	jcm_eba11_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock = 0);

	auto txd_handler() { return m_txd_cb.bind(); }
	auto interface_handler() { return m_interface_cb.bind(); } // raw active-low parallel output latch
	void rxd_w(int state);

protected:
	jcm_eba11_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, u32 clock);

	virtual void device_start() override ATTR_COLD;
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;
	virtual ioport_constructor device_input_ports() const override ATTR_COLD;
	virtual const tiny_rom_entry *device_rom_region() const override ATTR_COLD;

private:
	required_device<m38867_device> m_maincpu;
	required_device<ttl165_device> m_dip_shift;
	required_ioport m_dsw;
	required_ioport m_sensors;
	output_finder<8> m_interface_leds;
	output_finder<> m_diagnostic_led;
	output_finder<3> m_motors;
	devcb_write_line m_txd_cb;
	devcb_write8 m_interface_cb;
	bool m_dip_serial;

	void motor_w(u8 data);
	u8 sensor_r();

	void program_map(address_map &map) ATTR_COLD;
	void p5_w(u8 data);
	void interface_w(u8 data);
};

DECLARE_DEVICE_TYPE(JCM_EBA11, jcm_eba11_device)

#endif // MAME_MACHINE_JCM_EBA11_H
