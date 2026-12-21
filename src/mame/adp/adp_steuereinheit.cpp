// license:BSD-3-Clause
// copyright-holders:Tomasz Slanina,David Haywood,stonedDiscord
/*
Sound  and I/O board:
---------------------
"Steuereinheit 68000"
 _________________________________________________________________________________
 |                        TS271CN    74HC02                        ****  ****    |
 |*         74HC573      ________________                          P1    P2     *|
 |*                      | YM2149F      |                                       *|
 |*         74HC574  ||| |______________|   74HC393  74HC4015 ||| MX7224KN      *|
 |P3                 |||                                      |||              P6|
 |*         74HC245  ||| ________________   3.6864M  74HC125  ||| TL7705ACP     *|
 |*   L4974A         ||| |SCN68681C1N40 |                     |||               *|
 |*                  ||| |______________|   74HC32   74AC138  |||               *|
 |P7                 |||                                      |||              P8|
 |*                        TC428CPA                                             *|
 |*                                                                             *|
 |*    P11  P12    P13    P14       P15   P16   P17      P18   P19   P20  P21   *|
 |P9   **** *****  *****  ****  OO  ****  ****  *******  ****  ****  ***  *** P10|
 |_______________________________________________________________________________|

Parts:

 YM2149F         - Yamaha PSG
 SCN68681C1N40   - Dual Asynchronous Receiver/transmitter (DUART);
 TS271CN         - Programmable Low Power CMOS Single Op-amp
 MX7224KN        - Maxim CMOS 8-bit DAC with Output Amplifier
 TL7705ACP       - Supply Voltage Supervisor
 TC428CPA        - Dual CMOS High-speed Driver
 L4974A          - ST 3.5A Switching Regulator
 OO              - LEDs (red); "Fehlerdiagnose siehe Fehlertable"

Connectors:

 Two connectors to link with Video Board
 P1  - Türöffnungen [1-6]
 P2  - PSG In/Out [1-6]
 P3  - Lautsprecher [1-6]
 P6  - Service - Test Gerät [1-6]
 P7  - Maschine [1-8]
 P8  - Münzeinheit [1-8]
 P9  - Akzeptor [1-4]
 P10 - Fadenfoul [1-4]
 P11 - Netzteil [1-5]
 P12 - Serienplan [1-8]
 P13 - Serienplan 2 [1-8]
 P14 - Münzeinheit 2 [1-8]
 P15 - I2C-Bus [1-4]
 P16 - Kodierg. [1-4]
 P17 - TTL-Ein-/Ausgänge (PSG-Port) [1-10]
 P18 - RS485 "In" [1-2] (U19 transceiver)
 P19 - RS485 "Out" [1-2] (U20 receiver only)
 P20 - Serielle-S. [1-5]
 P21 - Türschalter [1-4]
*/

#include "emu.h"
#include "adp_steuereinheit.h"

#include "bus/rs232/rs232.h"
#include "machine/microtch.h"

#include "speaker.h"

namespace {

class adp_microtouch_device : public device_t, public device_rs232_port_interface
{
public:
	adp_microtouch_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock);

	virtual void input_txd(int state) override { m_touch->rx(state); }

protected:
	virtual void device_start() override ATTR_COLD { }
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD
	{
		MICROTOUCH(config, m_touch, 9600).stx().set([this](int state) { output_rxd(state); });
	}

private:
	required_device<microtouch_device> m_touch;
};

DEFINE_DEVICE_TYPE_PRIVATE(ADP_MICROTOUCH, device_rs232_port_interface, adp_microtouch_device, "adp_microtouch", "ADP MicroTouch Touchscreen")

adp_microtouch_device::adp_microtouch_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock) :
	device_t(mconfig, ADP_MICROTOUCH, tag, owner, clock),
	device_rs232_port_interface(mconfig, *this),
	m_touch(*this, "touch")
{
}

void serial_a_devices(device_slot_interface &slot)
{
	default_rs232_devices(slot);
	slot.option_add("microtouch", ADP_MICROTOUCH);
}

} // anonymous namespace

DEFINE_DEVICE_TYPE(ADP_STEUEREINHEIT, adp_steuereinheit_device, "adp_steuereinheit", "ADP Steuereinheit")

INPUT_PORTS_START(adp_service_door)
	PORT_START("DOOR")
	PORT_CONFNAME(0x10, 0x00, "Service Door") // MC68681 IP4
	PORT_CONFSETTING(0x00, "Closed")
	PORT_CONFSETTING(0x10, "Open")
INPUT_PORTS_END

adp_steuereinheit_device::adp_steuereinheit_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock) :
	device_t(mconfig, ADP_STEUEREINHEIT, tag, owner, clock),
	m_duart(*this, "duart"),
	m_channel_b(*this, "duart:chb"),
	m_psg(*this, "aysnd"),
	m_dac(*this, "dac"),
	m_serienplan(*this, "serienplan%u", 0U),
	m_servicet(*this, "servicet"),
	m_maschine(*this, "maschine"),
	m_muenzeinheit(*this, "muenzeinheit"),
	m_video_read_cb(*this, 0xffff),
	m_video_write_cb(*this),
	m_input_cb(*this, 0xffff),
	m_output_cb(*this),
	m_shift_cb(*this),
	m_duart_output_cb(*this),
	m_duart_input_cb(*this, 0xff),
	m_psg_port_a_cb(*this, 0xff),
	m_serienplan_cb{{*this}, {*this}},
	m_serial_b_tx_cb(*this),
	m_irq_cb(*this)
{
}

void adp_steuereinheit_device::device_add_mconfig(machine_config &config)
{
	constexpr XTAL clock = 3.6864_MHz_XTAL; // U11, divided by two by U6 for the PSG
	MC68681(config, m_duart, clock);
	m_duart->irq_cb().set(FUNC(adp_steuereinheit_device::irq_w));
	m_duart->outport_cb().set(FUNC(adp_steuereinheit_device::duart_output_w));
	m_duart->inport_cb().set(FUNC(adp_steuereinheit_device::duart_input_r));
	m_duart->b_tx_cb().set(FUNC(adp_steuereinheit_device::serial_b_tx_w));

	rs232_port_device &port(RS232_PORT(config, "rs232", serial_a_devices, "printer"));
	m_duart->a_tx_cb().set(port, FUNC(rs232_port_device::write_txd));
	port.rxd_handler().set(m_duart, FUNC(mc68681_device::rx_a_w));

	SPEAKER(config, "mono").front_center();
	AD7224(config, m_dac, 0).add_route(ALL_OUTPUTS, "mono", 0.85);
	ay8910_device &psg(YM2149(config, m_psg, clock / 2));
	set_psg_output(clock / 2, 0.90);
	psg.port_a_read_callback().set(FUNC(adp_steuereinheit_device::psg_port_a_r));
	ADP_BUS(config, m_serienplan[0], adp_bus_devices, "serienplan").latch_callback().set(FUNC(adp_steuereinheit_device::serienplan_w<0>));
	ADP_BUS(config, m_serienplan[1], adp_bus_devices, nullptr).latch_callback().set(FUNC(adp_steuereinheit_device::serienplan_w<1>));
	ADP_BUS(config, m_servicet, adp_bus_devices, nullptr);
	ADP_BUS(config, m_maschine, adp_maschine_devices, nullptr);
	ADP_BUS(config, m_muenzeinheit, adp_muenzeinheit_devices, nullptr)
		.multidrop_callback().set(FUNC(adp_steuereinheit_device::coin_rx_w));
}

void adp_steuereinheit_device::set_maschine(const char *option)
{
	subdevice<adp_bus_device>("maschine")->set_default_option(option);
}

void adp_steuereinheit_device::set_microtouch()
{
	set_serial_a_option("microtouch");
}

void adp_steuereinheit_device::set_serial_a_option(const char *option)
{
	subdevice<rs232_port_device>("rs232")->set_default_option(option);
}

void adp_steuereinheit_device::set_psg_output(const XTAL &clock, double gain)
{
	auto &psg = *subdevice<ay8910_device>("aysnd");
	psg.set_clock(clock);
	psg.reset_routes();
	psg.add_route(ALL_OUTPUTS, *subdevice<speaker_device>("mono"), gain);
}

void adp_steuereinheit_device::disable_dac_audio()
{
	subdevice<ad7224_device>("dac")->reset_routes();
}

// DUART B multidrop framing isn't exposed on the serial pins yet. Sample
// MR1 at THRB writes and return the ninth bit in the receive FIFO's SR bit 5.
void adp_steuereinheit_device::coin_tx_w(u8 data)
{
	u8 const mode = m_channel_b->read_MR1();
	if ((mode & 0x18) == 0x18 && BIT(m_channel_b->read_chan_reg(1), 2))
		m_muenzeinheit->multidrop_w(data | (BIT(mode, 2) << 8));
	m_duart->write(0x0b, data);
}

void adp_steuereinheit_device::coin_rx_w(u16 data)
{
	m_channel_b->rx_fifo_push(u8(data), BIT(data, 8) ? 0x20 : 0);
}

void adp_steuereinheit_device::device_start()
{
}

u8 adp_steuereinheit_device::irq_vector_r()
{
	return m_duart->get_irq_vector();
}

void adp_steuereinheit_device::duart_output_w(u8 data)
{
	m_duart_output_cb(data);
}

u8 adp_steuereinheit_device::duart_input_r()
{
	return m_duart_input_cb();
}

void adp_steuereinheit_device::irq_w(int state)
{
	m_irq_cb(state);
}

u16 adp_steuereinheit_device::serial_inputs(u16 data)
{
	if (m_maschine->get_card_device())
		data = (data & ~(1 << U10_OUTMA)) | (m_maschine->data_r() << U10_OUTMA);
	if (m_muenzeinheit->get_card_device())
		data = (data & ~(1 << U10_OUTEMP)) | (m_muenzeinheit->outemp_r() << U10_OUTEMP);
	return (data & ~(1 << U10_OUTST)) | (m_servicet->data_r() << U10_OUTST);
}

void adp_steuereinheit_device::serial_strobe_w(u8 value)
{
	// U5 strobes the ANZ registers on J12 and J13 independently.
	m_serienplan[0]->enable_w(BIT(value, U5_ENANZ1));
	m_serienplan[1]->enable_w(BIT(value, U5_ENANZ2));
	m_shift_cb(value);
	m_maschine->enable_w(BIT(value, U5_EN1MA));
	m_muenzeinheit->aw_w(BIT(value, U5_AW1));
	m_muenzeinheit->enable_w(BIT(value, U5_EN1ME));
	// J6 EnST shares the U5 output with EnANZ.
	m_servicet->enable_w(BIT(value, U5_ENANZ1));
}

void adp_steuereinheit_device::serial_data_w(u8 value)
{
	// U7 and U18 distribute one EXTCLK-derived pulse after each U1 load.
	// J6 DataST shares D0 with 1MA. J12/J13 each have a separate ANZ line.
	m_muenzeinheit->data_w(BIT(value, U1_ME));
	m_maschine->data_w(BIT(value, U1_1MA));
	m_servicet->data_w(BIT(value, U1_1MA));
	m_serienplan[0]->data_w(BIT(value, U1_ANZ1));
	m_serienplan[1]->data_w(BIT(value, U1_ANZ2));
	for (int state : { 1, 0 })
	{
		m_muenzeinheit->clock_w(state);
		m_maschine->clock_w(state);
		m_servicet->clock_w(state);
		m_serienplan[0]->clock_w(state);
		m_serienplan[1]->clock_w(state);
	}
}

u16 adp_steuereinheit_device::read(offs_t offset, u16 mem_mask)
{
	u16 const address = offset << 1;
	switch (address & 0x1c0)
	{
	case 0x080: return m_video_read_cb(offset & 0x1f, mem_mask);
	case 0x100: return serial_inputs(m_input_cb(0, mem_mask));
	case 0x140:
		// U3 drives BC1 high only with A1 low. With BDIR low, BC1 low is inactive.
		return !ACCESSING_BITS_0_7 || BIT(address, 1) ? 0xffff : (0xff00 | m_psg->data_r());
	case 0x180: return ACCESSING_BITS_0_7 ? (0xff00 | m_duart->read(offset & 0x0f)) : 0xffff;
	default: return 0xffff;
	}
}

void adp_steuereinheit_device::write(offs_t offset, u16 data, u16 mem_mask)
{
	u16 const address = offset << 1;
	u8 const value = ACCESSING_BITS_0_7 ? data : data >> 8;
	switch (address & 0x1c0)
	{
	case 0x000:
		if (ACCESSING_BITS_0_7 || ACCESSING_BITS_8_15)
			m_dac->data_w(value);
		break;
	case 0x080:
		m_video_write_cb(offset & 0x1f, data, mem_mask);
		break;
	case 0x0c0:
		if (ACCESSING_BITS_0_7 || ACCESSING_BITS_8_15)
			serial_strobe_w(value);
		break;
	case 0x100:
		m_output_cb(0, data, mem_mask);
		serial_data_w(value);
		break;
	case 0x140:
		if (ACCESSING_BITS_0_7 || ACCESSING_BITS_8_15)
			m_psg->address_data_w((address >> 1) & 1, value);
		break;
	case 0x180:
		if (ACCESSING_BITS_0_7 || ACCESSING_BITS_8_15)
		{
			if ((offset & 0x0f) == 0x0b)
				coin_tx_w(value);
			else
				m_duart->write(offset & 0x0f, value);
		}
		break;
	}
}
