// license:BSD-3-Clause
// copyright-holders:stonedDiscord
/*
    Standalone JCM EBA-11 test configuration.
    Select firmware with -acceptor eba11,bios=v302e (or v310e5, v310e, v310a2).
*/

#include "emu.h"

#include "bus/rs232/rs232.h"

#include "eba11.lh"

namespace {

class eba11_state : public driver_device
{
public:
	eba11_state(const machine_config &mconfig, device_type type, const char *tag) :
		driver_device(mconfig, type, tag)
	{
	}

	void eba11(machine_config &config) ATTR_COLD;
};

static INPUT_PORTS_START( eba11 )
INPUT_PORTS_END

static DEVICE_INPUT_DEFAULTS_START( serial )
	DEVICE_INPUT_DEFAULTS("RS232_TXBAUD", 0xff, RS232_BAUD_9600)
	DEVICE_INPUT_DEFAULTS("RS232_RXBAUD", 0xff, RS232_BAUD_9600)
	DEVICE_INPUT_DEFAULTS("RS232_DATABITS", 0xff, RS232_DATABITS_8)
	DEVICE_INPUT_DEFAULTS("RS232_PARITY", 0xff, RS232_PARITY_EVEN)
	DEVICE_INPUT_DEFAULTS("RS232_STOPBITS", 0xff, RS232_STOPBITS_2)
DEVICE_INPUT_DEFAULTS_END

void eba11_state::eba11(machine_config &config)
{
	rs232_port_device &acceptor(RS232_PORT(config, "acceptor", default_rs232_devices, "eba11"));

	rs232_port_device &serial(RS232_PORT(config, "serial", default_rs232_devices, nullptr));
	serial.set_option_device_input_defaults("null_modem", DEVICE_INPUT_DEFAULTS_NAME(serial));
	serial.rxd_handler().set(acceptor, FUNC(rs232_port_device::write_txd));
	acceptor.rxd_handler().set(serial, FUNC(rs232_port_device::write_txd));

	config.set_default_layout(layout_eba11);
}

ROM_START( eba11 )
ROM_END

} // anonymous namespace

SYST( 200?, eba11, 0, 0, eba11, eba11, eba11_state, empty_init, "Japan Cash Machine", "EBA-11", MACHINE_NOT_WORKING | MACHINE_NO_SOUND )
