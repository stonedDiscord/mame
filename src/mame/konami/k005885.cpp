// license:BSD-3-Clause
// copyright-holders:Fabio Priuli, Acho A. Tang, R. Belmont, hap
/*

Konami 005885
-------------
Some games use two of these in pair. Jackal even puts together the two 4bpp
tilemaps to form a single 8bpp one.
It manages sprites and two 32x32 tilemaps. The tilemaps can be joined to form
a single 64x32 one (Double Dribble), or one of them can be moved to the side
of the screen (Finalizer).
The chip also generates clock and interrupt signals suitable for a 6809.
It uses 0x2000 bytes of static RAM for the tilemaps and sprite lists, and two
64kx4bit DRAMs, presumably as a double frame buffer. The maximum addressable
ROM is 0x20000 bytes (addressed 16 bits at a time). Tile and sprite data both
come from the same ROM space. Double Dribble and Jackal have external circuitry
to extend the limits and use separated addressing spaces for sprites and tiles.
All games use external circuitry to reuse one or both the tile flip attributes
as an additional address bit.
Two 256x4 lookup PROMs are also used to increase the color combinations.
All tilemap / sprite priority handling is done internally and the chip exports
5 bits of color code, composed of 1 bit indicating tile or sprite, and 4 bits
of ROM data remapped through the PROM.

inputs:
- address lines (A0-A13)
- data lines (DB0-DB7)
- misc interface stuff
- data from the gfx ROMs (RDL0-RDL7, RDU0-RDU7)
- data from the tile lookup PROMs (VCD0-VCD3)
- data from the sprite lookup PROMs (OCD0-OCD3)

outputs:
- address lines for tilemap RAM (AX0-AX12)
- data lines for tilemap RAM (VO0-VO7)
- address lines for the DRAMs (FA0-FA7)
- control lines for the DRAMs (NWR0, NWR1, NRAS, NCAS, NFOE)
- data lines for the DRAMs (FD0-FD7)
- address lines for the gfx ROMs (R0-R15)
- address lines for the tile lookup PROMs (VCF0-VCF3, VCB0-VCB3)
- address lines for the sprite lookup PROMs (OCB0-OCB3, OCF0-OCF3)
- NNMI, NIRQ, NFIR, NCPE, NCPQ, NEQ for the main CPU
- misc interface stuff
- color code to be output on screen (COL0-COL4)


memory map:

0000-0004 control registers
0020-003f scroll RAM (low 8 bits)
0040-005f scroll RAM (high bit)
2000-23ff tilemap #1 attributes
2400-27ff tilemap #1 codes
2800-2bff tilemap #2 attributes
2c00-2fff tilemap #2 codes
3000-37ff sprite list #1
3800-3fff sprite list #2


control registers:

000:          scroll y

001:          scroll x (low 8 bits)

002: -------x scroll x (high bit)
     ------x- enable row/colscroll instead of normal scroll
     -----x-- if above is enabled: 0 = rowscroll, 1 = colscroll
     ----x--- probably selects a single 32x32 tilemap instead of a 64x32 one
              (ironhors, jackal)

003: ------xx bits 10-11 of the tile code
     -----x-- when this is set, 5 columns are added on the left of the screen,
              using tilemap #2 (finalizr)
     ----x--- selects sprite list
     --x----- unknown (ironhors)
     -x------ unknown (ironhors)
     x------- probably chops away the leftmost and rightmost columns, switching
              the visible area from 256 to 240 pixels (ironhors, jackal)

004: -------x NMI enable
     ------x- IRQ enable
     -----x-- FIRQ enable
     ----x--- flip screen
     ---x---- NMI frequency (0 = 8 times per frame, 1 = 4 times) (ironhors)


The sprite list is not limited to a number of sprites, Jackal uses more than
64. All games are consistent with the limit documented for the 007121: 264
sprite blocks of 64 pixels each.

TODO:
- Reg 3 bit 7 is not emulated, the visible area is configured by the drivers.
- Jackal's 8bpp tilemap is drawn from only one chip's video RAM.
- Presumably sprites are delayed by 1 frame due to the framebuffer, like on the
  007121. This needs to be verified on a PCB.
- NMI scanlines need to be verified on a PCB.

*/

#include "emu.h"
#include "k005885.h"

#include "screen.h"


DEFINE_DEVICE_TYPE(K005885, k005885_device, "k005885", "Konami 005885 Video Controller")

k005885_device::k005885_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock) :
	device_t(mconfig, K005885, tag, owner, clock),
	device_gfx_interface(mconfig, *this),
	device_video_interface(mconfig, *this),
	m_videoram(*this, "videoram"),
	m_spriteram(*this, "spriteram"),
	m_irq_cb(*this),
	m_firq_cb(*this),
	m_nmi_cb(*this),
	m_tile_cb(*this),
	m_sprite_cb(*this),
	m_sprite_dx(0),
	m_ctrlram{ 0 },
	m_scrollram{ 0 },
	m_tilemap(nullptr),
	m_overlay_tilemap(nullptr),
	m_scanline_timer(nullptr)
{
}

//-------------------------------------------------
//  device_start - device-specific startup
//-------------------------------------------------

void k005885_device::device_start()
{
	m_tile_cb.resolve();
	m_sprite_cb.resolve();

	// sprite transparency depends on the lookup PROM
	assert(palette().indirect_entries() != 0);

	save_item(NAME(m_ctrlram));
	save_item(NAME(m_scrollram));

	m_tilemap = &machine().tilemap().create(
			*this,
			tilemap_get_info_delegate(*this, FUNC(k005885_device::get_tile_info)),
			tilemap_mapper_delegate(*this, FUNC(k005885_device::tilemap_scan)),
			8, 8, 64, 32);
	m_tilemap->set_transparent_pen(0);

	m_overlay_tilemap = &machine().tilemap().create(
			*this,
			tilemap_get_info_delegate(*this, FUNC(k005885_device::get_overlay_tile_info)),
			TILEMAP_SCAN_ROWS,
			8, 8, 32, 32);

	m_scanline_timer = timer_alloc(FUNC(k005885_device::scanline), this);
	m_scanline_timer->adjust(screen().time_until_pos(0), 0);
}

//-------------------------------------------------
//  device_reset - device-specific reset
//-------------------------------------------------

void k005885_device::device_reset()
{
	for (int i = 0; i < std::size(m_ctrlram); i++)
		ctrl_w(i, 0);
}


/*****************************************************************************
    DEVICE HANDLERS
*****************************************************************************/

void k005885_device::regs_map(address_map &map)
{
	map(0x00, 0x04).rw(FUNC(k005885_device::ctrl_r), FUNC(k005885_device::ctrl_w));
	map(0x20, 0x5f).rw(FUNC(k005885_device::scroll_r), FUNC(k005885_device::scroll_w));
}

void k005885_device::videoram_map(address_map &map)
{
	map(0x000, 0xfff).ram().w(FUNC(k005885_device::videoram_w)).share(m_videoram);
}

void k005885_device::spriteram_map(address_map &map)
{
	map(0x000, 0xfff).ram().share(m_spriteram);
}

void k005885_device::ctrl_w(offs_t offset, uint8_t data)
{
	const uint8_t changed = data ^ m_ctrlram[offset];
	const uint8_t cleared = ~data & m_ctrlram[offset];

	m_ctrlram[offset] = data;

	// tilemap layout or tile bank
	if ((offset == 2 && BIT(changed, 3)) || (offset == 3 && (changed & 0x07)))
	{
		m_tilemap->mark_all_dirty();
		m_overlay_tilemap->mark_all_dirty();
	}

	// clear interrupts
	if (offset == 4)
	{
		if (BIT(cleared, 0))
			m_nmi_cb(CLEAR_LINE);

		if (BIT(cleared, 1))
			m_irq_cb(CLEAR_LINE);

		if (BIT(cleared, 2))
			m_firq_cb(CLEAR_LINE);
	}
}

void k005885_device::videoram_w(offs_t offset, uint8_t data)
{
	m_videoram[offset] = data;

	// both halves of the 64x32 tilemap show the same tiles in single tilemap mode
	offset &= 0x3ff;
	m_tilemap->mark_tile_dirty(offset);
	m_tilemap->mark_tile_dirty(offset + 0x800);
	m_overlay_tilemap->mark_tile_dirty(offset);
}


/*****************************************************************************
    TILEMAPS
*****************************************************************************/

/*
 * Tile Format
 * ------------------
 *
 * Attribute bits (see set_tile_callback for changes by external circuitry)
 * -76543210-+----------------
 *  xx------ | tile code bits 9/8
 *  --x----- | flip y
 *  ---x---- | flip x
 *  ----xxxx | color
 *
 */

void k005885_device::set_tile_info(tile_data &tileinfo, offs_t offset)
{
	const int attr = m_videoram[offset];
	int code = m_videoram[offset + 0x400] | ((attr & 0xc0) << 2) | ((m_ctrlram[3] & 0x03) << 10);
	int color = attr & 0x0f;

	if (!m_tile_cb.isnull())
		m_tile_cb(attr, code, color);

	tileinfo.set(0, code, color, TILE_FLIPYX(BIT(attr, 4, 2)));
}

TILEMAP_MAPPER_MEMBER(k005885_device::tilemap_scan)
{
	return (col & 0x1f) | ((row & 0x1f) << 5) | ((col & 0x20) << 6);
}

TILE_GET_INFO_MEMBER(k005885_device::get_tile_info)
{
	set_tile_info(tileinfo, single_tilemap() ? (tile_index & 0x3ff) : tile_index);
}

TILE_GET_INFO_MEMBER(k005885_device::get_overlay_tile_info)
{
	set_tile_info(tileinfo, tile_index + 0x800);
}

rectangle k005885_device::main_area(const rectangle &cliprect) const
{
	rectangle area = screen().visible_area();

	if (overlay_enabled())
	{
		if (flipscreen())
			area.max_x -= OVERLAY_WIDTH;
		else
			area.min_x += OVERLAY_WIDTH;
	}

	return area & cliprect;
}

void k005885_device::tilemap_draw(screen_device &screen, bitmap_ind16 &bitmap, const rectangle &cliprect, uint32_t flags)
{
	const bool rowscroll = (m_ctrlram[2] & 0x06) == 0x02;
	const bool colscroll = (m_ctrlram[2] & 0x06) == 0x06;
	const int dx = overlay_enabled() ? -OVERLAY_WIDTH : 0;
	const auto scrollram = [this] (int i) { return m_scrollram[i & 0x1f] | (BIT(m_scrollram[(i & 0x1f) | 0x20], 0) << 8); };

	m_tilemap->set_flip(flipscreen() ? (TILEMAP_FLIPX | TILEMAP_FLIPY) : 0);

	m_tilemap->set_scroll_rows(rowscroll ? 32 : 1);
	for (int i = 0; i < m_tilemap->scroll_rows(); i++)
		m_tilemap->set_scrollx(i, (rowscroll ? scrollram(i) : (m_ctrlram[1] | (BIT(m_ctrlram[2], 0) << 8))) + dx);

	m_tilemap->set_scroll_cols(colscroll ? 64 : 1);
	for (int i = 0; i < m_tilemap->scroll_cols(); i++)
		m_tilemap->set_scrolly(i, colscroll ? scrollram(i) : m_ctrlram[0]);

	const rectangle main_clip = main_area(cliprect);
	m_tilemap->draw(screen, bitmap, main_clip, flags);

	if (overlay_enabled())
	{
		rectangle overlay_clip = screen.visible_area();
		if (flipscreen())
			overlay_clip.min_x = overlay_clip.max_x + 1 - OVERLAY_WIDTH;
		else
			overlay_clip.max_x = overlay_clip.min_x - 1 + OVERLAY_WIDTH;

		m_overlay_tilemap->set_flip(flipscreen() ? (TILEMAP_FLIPX | TILEMAP_FLIPY) : 0);
		m_overlay_tilemap->draw(screen, bitmap, overlay_clip & cliprect, flags);
	}
}


/*****************************************************************************
    SPRITES
*****************************************************************************/

/*
 * Sprite Format
 * ------------------
 *
 * Byte | Bit(s)   | Use
 * -----+-76543210-+----------------
 *   0  | xxxxxxxx | sprite code
 *   1  | xxxx---- | color
 *   1  | ----xx-- | sprite code low 2 bits for 16x8/8x16/8x8 sprites
 *   1  | ------xx | sprite code bank bits 1/0
 *   2  | xxxxxxxx | y position
 *   3  | xxxxxxxx | x position (low 8 bits)
 *   4  | x------- | unknown
 *   4  | -x------ | flip y
 *   4  | --x----- | flip x
 *   4  | ---xxx-- | sprite size 000=16x16 001=16x8 010=8x16 011=8x8 1xx=32x32
 *   4  | ------x- | unknown
 *   4  | -------x | x position (high bit)
 *
 */

void k005885_device::sprites_draw(bitmap_ind16 &bitmap, const rectangle &cliprect)
{
	// maximum number of 64-pixel sprite blocks that can be drawn
	constexpr int MAX_SPRITE_BLOCKS = 264;

	static constexpr uint8_t X_OFFSET[4] = { 0x0, 0x1, 0x4, 0x5 };
	static constexpr uint8_t Y_OFFSET[4] = { 0x0, 0x2, 0x8, 0xa };

	const rectangle clip = main_area(cliprect);
	const rectangle &visarea = screen().visible_area();
	const int flip_x = visarea.left() + visarea.right() + 1 - 8;
	const int flip_y = visarea.top() + visarea.bottom() + 1 - 8;
	const int dx = m_sprite_dx + (overlay_enabled() ? OVERLAY_WIDTH : 0);

	const uint8_t *source = &m_spriteram[BIT(m_ctrlram[3], 3) << 11];

	for (int blocks = 0; blocks < MAX_SPRITE_BLOCKS; source += 5)
	{
		const int attr = source[4];
		const bool xflip = BIT(attr, 5);
		const bool yflip = BIT(attr, 6);
		const int sx = source[3] - (BIT(attr, 0) << 8) + dx;
		const int sy = source[2] - ((source[2] >= 240) ? 256 : 0);
		int code = (source[0] << 2) | ((source[1] & 0x03) << 10) | BIT(source[1], 2, 2);
		int color = source[1] >> 4;

		if (!m_sprite_cb.isnull())
			m_sprite_cb(code, color);

		int width, height;
		if (BIT(attr, 4))
		{
			width = height = 4;
			code &= ~0xf;
		}
		else
		{
			width = BIT(attr, 3) ? 1 : 2;
			height = BIT(attr, 2) ? 1 : 2;
			code &= ~((width - 1) | ((height - 1) << 1));
		}
		blocks += width * height;

		// color 0 is transparent, after the lookup PROM
		const pen_t pens = gfx(1)->colorbase() + gfx(1)->granularity() * (color % gfx(1)->colors());
		uint32_t transmask = 0;
		for (int i = 0; i < 16; i++)
		{
			if (!(palette().pen_indirect(pens + i) & 0x0f))
				transmask |= 1 << i;
		}

		for (int y = 0; y < height; y++)
		{
			for (int x = 0; x < width; x++)
			{
				const int ex = xflip ? (width - 1 - x) : x;
				const int ey = yflip ? (height - 1 - y) : y;
				const int destx = sx + x * 8;
				const int desty = sy + y * 8;

				gfx(1)->transmask(bitmap, clip,
						code + X_OFFSET[ex] + Y_OFFSET[ey],
						color,
						xflip ^ flipscreen(), yflip ^ flipscreen(),
						flipscreen() ? (flip_x - destx) : destx,
						flipscreen() ? (flip_y - desty) : desty,
						transmask);
			}
		}
	}
}


/*****************************************************************************
    INTERRUPTS
*****************************************************************************/

TIMER_CALLBACK_MEMBER(k005885_device::scanline)
{
	int scanline = param;

	// NMI 8 or 4 times per frame
	// It can't coincide with vblank: the Finalizer NMI handler starts by disabling all
	// interrupts, which would also clear the pending vblank interrupt.
	// The frame is 264 lines, lines 256 and up are excluded to not get a 9th NMI.
	const uint8_t nmi_mask = BIT(m_ctrlram[4], 4) ? 0x3f : 0x1f;
	if (BIT(m_ctrlram[4], 0) && scanline < 256 && (scanline & nmi_mask) == 0)
		m_nmi_cb(ASSERT_LINE);

	// vblank
	if (scanline == 240)
	{
		// FIRQ once every other frame
		if (BIT(m_ctrlram[4], 2) && (screen().frame_number() & 1))
			m_firq_cb(ASSERT_LINE);

		if (BIT(m_ctrlram[4], 1))
			m_irq_cb(ASSERT_LINE);
	}

	// wait for next line
	scanline += 16;
	if (scanline >= screen().height())
		scanline = 0;

	m_scanline_timer->adjust(screen().time_until_pos(scanline), scanline);
}
