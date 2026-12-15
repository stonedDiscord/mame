// license:BSD-3-Clause
// copyright-holders:stonedDiscord
// ADP Profitech 3000 service keyboard standalone test configuration.

#include "emu.h"
#include "bus/adp/bus.h"

namespace {

class servicet_state : public driver_device
{
public:
	servicet_state(machine_config const &mconfig, device_type type, char const *tag) :
		driver_device(mconfig, type, tag),
		m_service(*this, "service")
	{ }

	void servicet(machine_config &config) ATTR_COLD;
	DECLARE_INPUT_CHANGED_MEMBER(data_w);
	DECLARE_INPUT_CHANGED_MEMBER(enable_w);
	DECLARE_INPUT_CHANGED_MEMBER(clock_w);

private:
	required_device<adp_bus_device> m_service;
};

void servicet_state::servicet(machine_config &config)
{
	ADP_BUS(config, m_service, adp_bus_devices, "servicet");
}

INPUT_CHANGED_MEMBER(servicet_state::data_w)
{
	m_service->data_w(newval);
}

INPUT_CHANGED_MEMBER(servicet_state::enable_w)
{
	m_service->enable_w(newval);
}

INPUT_CHANGED_MEMBER(servicet_state::clock_w)
{
	m_service->clock_w(newval);
}

static INPUT_PORTS_START(servicet)
	PORT_START("HOST")
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_OTHER) PORT_NAME("Host Data") PORT_CODE(KEYCODE_D) PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(servicet_state::data_w), 0)
	PORT_BIT(0x02, IP_ACTIVE_HIGH, IPT_OTHER) PORT_NAME("Host Enable") PORT_CODE(KEYCODE_E) PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(servicet_state::enable_w), 0)
	PORT_BIT(0x04, IP_ACTIVE_HIGH, IPT_OTHER) PORT_NAME("Host Clock") PORT_CODE(KEYCODE_C) PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(servicet_state::clock_w), 0)
INPUT_PORTS_END

ROM_START(servicet)
ROM_END

} // anonymous namespace

GAME( 1992, servicet, 0, servicet, servicet, servicet_state, empty_init, ROT0, "ADP", u8"Merkur Service Testgerät", MACHINE_NOT_WORKING | MACHINE_NO_SOUND_HW )
