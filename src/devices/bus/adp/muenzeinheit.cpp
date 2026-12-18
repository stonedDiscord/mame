// license:BSD-3-Clause
// copyright-holders:stonedDiscord
// ADP Münzeinheit with NRI validator.  Only the idle unit and startup
// exchanges observed in Asian Sun are modelled.  Coin handling, payout
// and the clocked shift chain are still unknown.

#include "emu.h"
#include "bus.h"

namespace {

class adp_muenzeinheit_device : public device_t, public device_adp_bus_interface
{
public:
	adp_muenzeinheit_device(machine_config const &mconfig, char const *tag, device_t *owner, u32 clock);

	// Retain the AW shift history. OutEMP stays idle until coin input is modelled.
	virtual void aw_w(int state) override { m_aw = (m_aw << 1) | state; }
	virtual int outemp_r() const override { return 0; }
	virtual void multidrop_w(u16 word) override;
	virtual void data_w(int state) override { }
	virtual void clock_w(int state) override { }
	virtual void enable_w(int state) override { }

protected:
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

private:
	TIMER_CALLBACK_MEMBER(coin_reply);
	emu_timer *m_timer = nullptr;
	u8 m_aw = 0;
	u8 m_cmd = 0;
	u8 m_sub = 0;
	u8 m_count = 0;
	u8 m_sum = 0;
	u8 m_pos = 0;
	u8 m_length = 0;
};

DEFINE_DEVICE_TYPE_PRIVATE(ADP_MUENZEINHEIT, device_t, adp_muenzeinheit_device, "adp_muenzeinheit", "ADP Münzeinheit (NRI)")

adp_muenzeinheit_device::adp_muenzeinheit_device(machine_config const &mconfig, char const *tag, device_t *owner, u32 clock) :
	device_t(mconfig, ADP_MUENZEINHEIT, tag, owner, clock),
	device_adp_bus_interface(mconfig, *this)
{
}

void adp_muenzeinheit_device::device_start()
{
	m_timer = timer_alloc(FUNC(adp_muenzeinheit_device::coin_reply), this);
	save_item(NAME(m_aw));
	save_item(NAME(m_cmd));
	save_item(NAME(m_sub));
	save_item(NAME(m_count));
	save_item(NAME(m_sum));
	save_item(NAME(m_pos));
	save_item(NAME(m_length));
}

void adp_muenzeinheit_device::device_reset()
{
	m_timer->adjust(attotime::never);
	m_aw = 0;
	m_count = 0;
}

void adp_muenzeinheit_device::multidrop_w(u16 word)
{
	u8 const data = u8(word);
	if (BIT(word, 8))
	{
		m_timer->adjust(attotime::never);
		m_cmd = data;
		m_sub = 0;
		m_sum = data;
		m_count = 1;
		return;
	}

	if (!m_count) // host acknowledgement
		return;

	if (m_count == 1)
		m_sub = data;

	// Number of bytes before the additive checksum, including the address.
	unsigned length;
	switch (m_cmd)
	{
	case 0x78: length = 1; break; // reset
	case 0x79: length = 1; break; // configuration
	case 0x7c: length = 5; break;
	case 0x7e: length = 10; break;
	case 0x7f: length = (m_sub == 2) ? 3 : 2; break;
	default: return;
	}
	if (m_count < length)
	{
		m_sum += data;
		++m_count;
		return;
	}

	m_count = 0;
	if (data != m_sum)
		return;

	m_length = 0; // ACK only
	if (m_cmd == 0x79)
		m_length = 30;
	else if (m_cmd == 0x7f && m_sub == 0)
		m_length = 33;
	else if (m_cmd == 0x7f && m_sub == 4)
		m_length = 1;

	m_pos = 0;
	m_sum = 0;
	m_timer->adjust(attotime::from_msec(4));
}

TIMER_CALLBACK_MEMBER(adp_muenzeinheit_device::coin_reply)
{
	if (m_pos == m_length)
	{
		output_multidrop(0x100 | m_sum);
		return;
	}

	// Report an NRI validator with no coin channels populated.
	u8 data = 0;
	if (m_cmd == 0x7f && m_sub == 0 && m_pos < 3)
		data = "NRI"[m_pos];
	else if (m_cmd == 0x7f && m_sub == 4)
		data = 3; // validator self-test passed

	output_multidrop(data);
	m_sum += data;
	++m_pos;
	m_timer->adjust(attotime::from_ticks(11, 9600));
}

} // anonymous namespace

void adp_muenzeinheit_devices(device_slot_interface &device)
{
	device.option_add("nri", ADP_MUENZEINHEIT);
}
