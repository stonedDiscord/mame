// license:BSD-3-Clause
#include "emu.h"
#include "zulassungskarte2.h"

DEFINE_DEVICE_TYPE(ZULASSUNGSKARTE2, zulassungskarte2_device, "zulassungskarte2", "ZLK approval card")

ROM_START(zulassungskarte2)
	// The AVR core's program address space is named "program"; this becomes
	// zlk:mcu:program when the CPU is nested in the card device.
	ROM_REGION(0x2000, "program", ROMREGION_ERASEFF)
	ROM_LOAD("zlk_firmware_v2.bin", 0x0000, 0x1000, CRC(d32d399d) SHA1(de06d5d6ee31599fd6179c9ac0497e5ca7c209f5))
	// Required by the AVR core's EEPROM pointer finder.  A real ZLK is
	// provisioned with a machine serial number; start blank until supplied.
	ROM_REGION(0x100, "eeprom", ROMREGION_ERASEFF)
ROM_END

const tiny_rom_entry *zulassungskarte2_device::device_rom_region() const
{
	return ROM_NAME(zulassungskarte2);
}

zulassungskarte2_device::zulassungskarte2_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: device_t(mconfig, ZULASSUNGSKARTE2, tag, owner, clock)
	, m_mcu(*this, "mcu")
	, m_data_cb(*this)
	, m_host(0)
	, m_data(1)
{
}

void zulassungskarte2_device::device_add_mconfig(machine_config &config)
{
	ATMEGA88(config, m_mcu, clock() ? clock() : 8'000'000U); // ATMEGA48
	m_mcu->set_eeprom_tag("eeprom");
	m_mcu->gpio_in<atmega88_device::GPIOB>().set([this]() { return uint8_t(m_host ? 0x01 : 0x00); });
	m_mcu->gpio_out<atmega88_device::GPIOB>().set([this](uint8_t data) {
		m_data = BIT(data, 0);
		m_data_cb(m_data);
	});
}

void zulassungskarte2_device::device_start()
{
	save_item(NAME(m_host));
	save_item(NAME(m_data));
}

void zulassungskarte2_device::device_reset()
{
	m_host = 0;
	m_data = 1; // pull-up when no card transfer is active
}

void zulassungskarte2_device::host_w(int state)
{
	m_host = state;
	// The MCU firmware is clocked by this line.  Keep the bus idle-high until
	// the firmware-backed implementation is connected.
	m_data_cb(m_data);
}
