// license:BSD-3-Clause
// copyright-holders:stonedDiscord

#include "emu.h"
#include "jcm_eba11.h"

#include "machine/jcm_eba11.h"

namespace {

class rs232_jcm_eba11_device : public jcm_eba11_device, public device_rs232_port_interface
{
public:
	static auto parent_rom_device_type() { return &JCM_EBA11; }

	rs232_jcm_eba11_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock) :
		jcm_eba11_device(mconfig, RS232_JCM_EBA11, tag, owner, clock),
		device_rs232_port_interface(mconfig, *this)
	{
	}

	virtual void input_txd(int state) override { rxd_w(state); }

protected:
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;
};

void rs232_jcm_eba11_device::device_add_mconfig(machine_config &config)
{
	jcm_eba11_device::device_add_mconfig(config);
	txd_handler().set(FUNC(rs232_jcm_eba11_device::output_rxd));
}

} // anonymous namespace

DEFINE_DEVICE_TYPE_PRIVATE(RS232_JCM_EBA11, device_rs232_port_interface, rs232_jcm_eba11_device, "rs232_jcm_eba11", "JCM EBA-11 bill acceptor (RS-232)")
