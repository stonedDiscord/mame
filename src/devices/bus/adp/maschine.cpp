// license:BSD-3-Clause
// copyright-holders:stonedDiscord

// ADP Maschine on P7. The first six outputs of the 1MA chain drive
// three bipolar motors. OUTMA returns their optical indices, LSB first.

#include "emu.h"
#include "bus.h"

#include "machine/steppers.h"

namespace {

class adp_maschine_device : public device_t, public device_adp_bus_interface
{
public:
	adp_maschine_device(machine_config const &mconfig, char const *tag, device_t *owner, u32 clock);

	void set_geometry(unsigned steps, unsigned width, bool active_low) ATTR_COLD;

	virtual void data_w(int state) override { m_data = state; }
	virtual void clock_w(int state) override;
	virtual void enable_w(int state) override;

protected:
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

private:
	required_device_array<reel_device, 3> m_reels;
	bool m_active_low;
	bool m_data;
	bool m_clock;
	bool m_enable;
	u8 m_drive;
	u8 m_optics;
	u8 m_return;
};

DEFINE_DEVICE_TYPE_PRIVATE(ADP_MASCHINE, device_t, adp_maschine_device, "adp_maschine", "ADP Maschine (three reels)")

adp_maschine_device::adp_maschine_device(machine_config const &mconfig, char const *tag, device_t *owner, u32 clock) :
	device_t(mconfig, ADP_MASCHINE, tag, owner, clock),
	device_adp_bus_interface(mconfig, *this),
	m_reels(*this, "reel%u", 1U),
	m_active_low(true),
	m_data(false),
	m_clock(false),
	m_enable(false),
	m_drive(0),
	m_optics(0),
	m_return(0)
{
}

void adp_maschine_device::device_add_mconfig(machine_config &config)
{
	for (unsigned i = 0; i < m_reels.size(); ++i)
	{
		// The MPU3 drive table has the same two-line phase sequence (0, 2, 3, 1).
		REEL(config, m_reels[i], MPU3_48STEP_REEL, 0, 0, 0, 0);
		m_reels[i]->optic_handler().set([this, i] (int state)
		{
			m_optics = (m_optics & ~(1 << i)) | (state << i);
		});
	}
}

void adp_maschine_device::set_geometry(unsigned steps, unsigned width, bool active_low)
{
	// MAME counts half steps. The optical window ends at phase zero.
	for (auto &finder : m_reels)
	{
		auto *const reel = subdevice<reel_device>(finder.finder_target().second);
		reel->set_max_steps(2 * steps);
		reel->set_start_index(2 * (steps - width) - 1);
	}
	m_active_low = active_low;
}

void adp_maschine_device::device_start()
{
	save_item(NAME(m_data));
	save_item(NAME(m_clock));
	save_item(NAME(m_enable));
	save_item(NAME(m_drive));
	save_item(NAME(m_optics));
	save_item(NAME(m_return));
}

void adp_maschine_device::device_reset()
{
	m_drive = 0;
	m_return = 0;
	m_enable = false;
	output_data(0);
}

void adp_maschine_device::clock_w(int state)
{
	if (state && !m_clock)
	{
		m_drive = (m_drive << 1) | m_data;
		m_return >>= 1;
		output_data(BIT(m_return, 0));
	}
	m_clock = state;
}

void adp_maschine_device::enable_w(int state)
{
	if (state && !m_enable)
	{
		for (unsigned i = 0; i < m_reels.size(); ++i)
		{
			m_reels[i]->update(BIT(m_drive, 2 * i, 2));
			m_reels[i]->draw();
		}
	}
	else if (!state && m_enable)
	{
		m_return = m_optics ^ (m_active_low ? 0x07 : 0x00);
		output_data(BIT(m_return, 0));
	}
	m_enable = state;
}

} // anonymous namespace

void adp_maschine_devices(device_slot_interface &device)
{
	// Step counts and polarity inferred from the homing routines.
	// The optical window widths are provisional.
	auto const add = [&device] (const char *name, unsigned steps, unsigned width, bool active_low)
	{
		device.option_add(name, ADP_MASCHINE).machine_config([steps, width, active_low] (device_t *dev)
		{
			downcast<adp_maschine_device &>(*dev).set_geometry(steps, width, active_low);
		});
	};
	add("disc", 48, 4, true);
	add("reel48", 48, 4, false);
	add("reel96", 96, 8, false);
	add("reel160", 160, 8, false);
	add("reel192", 192, 8, false);
}
