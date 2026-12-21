// license:BSD-3-Clause
// copyright-holders:stonedDiscord

#include "emu.h"
#include "soundkarte.h"

#include "speaker.h"

// 2 MB Kleine Soundkarte with AT90S2313 and YMZ280B.
// Port B is the YMZ280B data bus. PD4, PD5 and PD6 are A0, /WR and /RD.
// PD0 and PD3 receive serial data and clock from the host, PD1 sends inverted
// reply data, and PD2 receives the inverted YMZ280B interrupt.

namespace {

ROM_START( soundkarte )
	ROM_REGION( 0x0800, "soundmcu", 0 )
	ROM_LOAD( "main1.bin", 0x0000, 0x0800, CRC(e205ddf1) SHA1(cface8cdbfe355f2ffe5b8ce25de2f7162c5d37d) )

	ROM_REGION( 0x0080, "soundeeprom", 0 )
	ROM_LOAD( "eep1.bin", 0x0000, 0x0080, CRC(9c469ba2) SHA1(1990cca4a6ffd6929a133a323cd17d655e3f10c8) )
ROM_END

} // anonymous namespace

DEFINE_DEVICE_TYPE(ADP_SOUNDKARTE, adp_soundkarte_device, "adp_soundkarte", "ADP Soundkarte")

adp_soundkarte_device::adp_soundkarte_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock)
	: device_t(mconfig, ADP_SOUNDKARTE, tag, owner, clock)
	, m_mcu(*this, "mcu")
	, m_ymz(*this, "ymz")
	, m_port_b(0xff)
	, m_port_d(0xff)
	, m_read_latch(0xff)
	, m_host_data(true)
	, m_host_clock(true)
	, m_reply(false)
	, m_ymz_irq(false)
{
}

const tiny_rom_entry *adp_soundkarte_device::device_rom_region() const
{
	return ROM_NAME(soundkarte);
}

void adp_soundkarte_device::device_add_mconfig(machine_config &config)
{
	// Oscillator frequencies are provisional.
	AT90S2313(config, m_mcu, 8'000'000);
	m_mcu->set_eeprom_tag("soundeeprom");
	m_mcu->set_addrmap(AS_PROGRAM, &adp_soundkarte_device::mcu_map);
	m_mcu->gpio_in<at90s2313_device::GPIOB>().set(FUNC(adp_soundkarte_device::port_b_r));
	m_mcu->gpio_out<at90s2313_device::GPIOB>().set(FUNC(adp_soundkarte_device::port_b_w));
	m_mcu->gpio_in<at90s2313_device::GPIOD>().set(FUNC(adp_soundkarte_device::port_d_r));
	m_mcu->gpio_out<at90s2313_device::GPIOD>().set(FUNC(adp_soundkarte_device::port_d_w));

	SPEAKER(config, "speaker").front_center();
	YMZ280B(config, m_ymz, 16'934'400);
	m_ymz->irq_handler().set(FUNC(adp_soundkarte_device::ymz_irq_w));
	m_ymz->add_route(ALL_OUTPUTS, "speaker", 0.5);
}

void adp_soundkarte_device::mcu_map(address_map &map)
{
	map(0x0000, 0x07ff).rom().region("soundmcu", 0);
}

void adp_soundkarte_device::device_start()
{
	save_item(NAME(m_port_b));
	save_item(NAME(m_port_d));
	save_item(NAME(m_read_latch));
	save_item(NAME(m_host_data));
	save_item(NAME(m_host_clock));
	save_item(NAME(m_reply));
	save_item(NAME(m_ymz_irq));
}

void adp_soundkarte_device::device_reset()
{
	m_port_b = 0xff;
	m_port_d = 0xff;
	m_read_latch = 0xff;
	m_reply = false;
	m_ymz_irq = false;
}

void adp_soundkarte_device::duart_output_w(u8 data)
{
	machine().scheduler().synchronize(timer_expired_delegate(FUNC(adp_soundkarte_device::host_lines_w), this), data);
}

TIMER_CALLBACK_MEMBER(adp_soundkarte_device::reply_w)
{
	m_reply = param;
}

TIMER_CALLBACK_MEMBER(adp_soundkarte_device::host_lines_w)
{
	m_host_data = !BIT(param, 2);
	m_host_clock = !BIT(param, 0);
	m_mcu->pd_w<3>(m_host_clock);
}

u8 adp_soundkarte_device::port_d_r()
{
	return (m_port_d & 0x72) | (m_host_clock << 3) | (!m_ymz_irq << 2) | m_host_data;
}

u8 adp_soundkarte_device::port_b_r()
{
	return BIT(m_port_d, 6) ? m_port_b : m_read_latch;
}

void adp_soundkarte_device::port_b_w(u8 data)
{
	m_port_b = data;
}

void adp_soundkarte_device::port_d_w(u8 data)
{
	const u8 changed = m_port_d ^ data;
	m_port_d = data;
	if (BIT(changed, 1))
		machine().scheduler().synchronize(timer_expired_delegate(FUNC(adp_soundkarte_device::reply_w), this), !BIT(data, 1));
	const unsigned address = BIT(data, 4);
	if (BIT(changed, 5) && BIT(data, 5))
		m_ymz->write(address, m_port_b);
	if (BIT(changed, 6) && !BIT(data, 6))
		m_read_latch = m_ymz->read(address);
}

void adp_soundkarte_device::ymz_irq_w(int state)
{
	m_ymz_irq = bool(state);
	m_mcu->pd_w<2>(!m_ymz_irq);
}
