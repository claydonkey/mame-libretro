// license:BSD-3-Clause
// copyright-holders:Aaron Giles
/***************************************************************************

    Hard Drivin' video hardware

****************************************************************************/

#include "emu.h"
#include "render.h"
#include "emuopts.h"
#include "cpu/tms34010/tms34010.h"
#include "harddriv.h"
#include "stunrun_output.h"
#ifdef VECTRX2020_MAME
#include "video/vectrx2020.h"
#endif

#include <cstdlib>
#include <fstream>

// Opt-in bring-up evidence for the S.T.U.N. Runner adapter. No output changes.
namespace {
class stunrun_code_buffer : public util::disasm_interface::data_buffer {
public:
    explicit stunrun_code_buffer(address_space &space) : m_space(space) {}
    u8 r8(offs_t pc) const override { return m_space.read_byte(pc); }
    u16 r16(offs_t pc) const override { return m_space.read_word(pc); }
    u32 r32(offs_t pc) const override { return m_space.read_dword(pc); }
    u64 r64(offs_t pc) const override { return m_space.read_qword(pc); }
private:
    address_space &m_space;
};
}



/*************************************
 *
 *  Constants and macros
 *
 *************************************/

#define DISPLAY_SPEEDUPS            0

#define MASK(n)         NATIVE_ENDIAN_VALUE_LE_BE(0x000000ffUL << ((n) * 8), 0xff000000UL >> (((n) ^ 1) * 8))



/*************************************
 *
 *  Start/stop routines
 *
 *************************************/

void harddriv_state::init_video()
{
	if (type() == STUNRUN_BOARD && std::string(machine().system().name) == "stunrun" && (machine().options().stunrun_line_preview() || machine().options().stunrun_vector_output() || *machine().options().value("stunrun_vector_dump")))
	{
		m_stunrun_preview = std::make_unique<stunrun_preview::capture>(true);
		machine().save().register_postload(save_prepost_delegate(FUNC(harddriv_state::stunrun_preview_reset), this));
		m_gsp->space(AS_PROGRAM).install_write_tap(0xc00000b0, 0xc00000bf, "stunrun_preview_begin",
			[this](offs_t address, u16 &data, u16 mem_mask)
			{
				if (m_gsp->pc() != 0xfff58930 || mem_mask != 0xffff || data != 0xc0) return;
				m_stunrun_program_valid = stunrun_preview_signature();
				if (!m_stunrun_program_valid) { m_stunrun_preview->reset(); return; }
				m_stunrun_preview->begin(m_gsp->state_int(TMS34010_B4));
			});
	}
	if (type() == STUNRUN_BOARD && std::getenv("VECTRX_STUNRUN_TRACE"))
		m_gsp->space(AS_PROGRAM).install_write_tap(0xc0000000, 0xc00001ff, "stunrun_trace_io",
			[this](offs_t address, u16 &data, u16 mem_mask)
			{
				if (m_screen->frame_number() < 1198 || m_screen->frame_number() > 1202)
					return;
				const char *prefix = std::getenv("VECTRX_STUNRUN_TRACE");
				if (!prefix) return;
				std::ofstream state(std::string(prefix) + ".io.csv", std::ios::app);
				state << std::hex << m_screen->frame_number() << ',' << m_gsp->pc() << ',' << address << ',' << data << ',' << mem_mask;
				for (int reg = TMS34010_A0; reg <= TMS34010_B14; ++reg)
					state << ',' << m_gsp->state_int(reg);
				state << '\n';
			});
	uint32_t *destmask, mask;
	int i;

	/* fill in the mask table */
	destmask = m_mask_table;
	for (i = 0; i < 65536; i++)
		if (m_gsp_multisync)
		{
			mask = 0;
			if (i & 0x0001) mask |= MASK(0);
			if (i & 0x0004) mask |= MASK(1);
			if (i & 0x0010) mask |= MASK(2);
			if (i & 0x0040) mask |= MASK(3);
			*destmask++ = mask;

			mask = 0;
			if (i & 0x0100) mask |= MASK(0);
			if (i & 0x0400) mask |= MASK(1);
			if (i & 0x1000) mask |= MASK(2);
			if (i & 0x4000) mask |= MASK(3);
			*destmask++ = mask;
		}
		else
		{
			mask = 0;
			if (i & 0x0001) mask |= MASK(0);
			if (i & 0x0002) mask |= MASK(1);
			if (i & 0x0004) mask |= MASK(2);
			if (i & 0x0008) mask |= MASK(3);
			*destmask++ = mask;

			mask = 0;
			if (i & 0x0010) mask |= MASK(0);
			if (i & 0x0020) mask |= MASK(1);
			if (i & 0x0040) mask |= MASK(2);
			if (i & 0x0080) mask |= MASK(3);
			*destmask++ = mask;

			mask = 0;
			if (i & 0x0100) mask |= MASK(0);
			if (i & 0x0200) mask |= MASK(1);
			if (i & 0x0400) mask |= MASK(2);
			if (i & 0x0800) mask |= MASK(3);
			*destmask++ = mask;

			mask = 0;
			if (i & 0x1000) mask |= MASK(0);
			if (i & 0x2000) mask |= MASK(1);
			if (i & 0x4000) mask |= MASK(2);
			if (i & 0x8000) mask |= MASK(3);
			*destmask++ = mask;
		}

	/* init VRAM pointers */
	m_vram_mask = m_gsp_vram.bytes()/2 - 1;
}



/*************************************
 *
 *  Shift register access
 *
 *************************************/

void harddriv_state::stunrun_preview_reset()
{
	if (m_stunrun_preview) m_stunrun_preview->reset();
	m_stunrun_program_valid = false;
	m_stunrun_scanout_active = false;
}

bool harddriv_state::stunrun_preview_signature()
{
	// Exact rev-6 native instruction/operand signatures, captured from the
	// validated program. Other sets and changed/self-modified hooks fail closed.
	auto &space = m_gsp->space(AS_PROGRAM);
	return space.read_word(0xfff45330) == 0x0580 && space.read_word(0xfff45340) == 0 &&
		space.read_word(0xfff45350) == 0xf400 && space.read_word(0xfff45360) == 0x94a8 &&
		space.read_word(0xfff45860) == 0x0580 && space.read_word(0xfff45870) == 0 &&
		space.read_word(0xfff45880) == 0xf400 && space.read_word(0xfff45890) == 0x94a8 &&
		space.read_word(0xfff58900) == 0x058b && space.read_word(0xfff58910) == 0x00b0 &&
		space.read_word(0xfff58920) == 0xc000 && space.read_word(0xfff58930) == 0x97eb;
}

TMS340X0_TO_SHIFTREG_CB_MEMBER(harddriv_state::hdgsp_write_to_shiftreg)
{
	/* access to the 1bpp/2bpp area */
	if (address >= 0x02000000 && address <= 0x020fffff)
	{
		address -= 0x02000000;
		address >>= m_gsp_multisync + 1;
		address &= m_vram_mask;
		address &= ~((256*8 >> m_gsp_multisync) - 1);
		m_gsp_shiftreg_source = &m_gsp_vram[address];
	}

	/* access to normal VRAM area */
	else if (address >= 0xff800000 && address <= 0xffffffff)
	{
		address -= 0xff800000;
		address /= 16;
		address &= m_vram_mask;
		address &= ~255;
		m_gsp_shiftreg_source = &m_gsp_vram[address];
	}
	else
		logerror("Unknown shiftreg write %08X\n", address);
}


TMS340X0_FROM_SHIFTREG_CB_MEMBER(harddriv_state::hdgsp_read_from_shiftreg)
{
	if (!m_shiftreg_enable)
		return;

	/* access to the 1bpp/2bpp area */
	if (address >= 0x02000000 && address <= 0x020fffff)
	{
		address -= 0x02000000;
		address >>= m_gsp_multisync + 1;
		address &= m_vram_mask;
		address &= ~((256*8 >> m_gsp_multisync) - 1);
		memmove(&m_gsp_vram[address], m_gsp_shiftreg_source, 512*8 >> m_gsp_multisync);
	}

	/* access to normal VRAM area */
	else if (address >= 0xff800000 && address <= 0xffffffff)
	{
		address -= 0xff800000;
		address /= 16;
		address &= m_vram_mask;
		address &= ~255;
		memmove(&m_gsp_vram[address], m_gsp_shiftreg_source, 512);
	}
	else
		logerror("Unknown shiftreg read %08X\n", address);
}



/*************************************
 *
 *  Palette bank updating
 *
 *************************************/

void harddriv_state::update_palette_bank(int newbank)
{
	screen_device &scr = m_gsp->screen();

	scr.update_partial(scr.vpos());
	m_gfx_palettebank = newbank;
}



/*************************************
 *
 *  Video control registers (lo)
 *
 *************************************/

uint16_t harddriv_state::hdgsp_control_lo_r(offs_t offset)
{
	return m_gsp_control_lo[offset];
}


void harddriv_state::hdgsp_control_lo_w(offs_t offset, uint16_t data, uint16_t mem_mask)
{
	if (m_stunrun_preview && m_stunrun_program_valid && offset == 0 && mem_mask == 0xffff &&
		(m_gsp->pc() == 0xfff45360 || m_gsp->pc() == 0xfff45890))
	{
		stunrun_preview::polygon polygon;
		const u32 ptr = m_gsp->state_int(TMS34010_A5);
		// Commands must remain aligned inside this board's VRAM mirror. The
		// final bounded word must not wrap into emulated I/O or address zero.
		const bool ok = ptr >= 0xffc00000U && ptr <= 0xfffff000U && !(ptr & 15) &&
			stunrun_preview::decode(m_gsp->pc() == 0xfff45360,
			m_gsp->state_int(TMS34010_B0), m_gsp->state_int(TMS34010_A6),
			m_gsp->state_int(TMS34010_B5), m_gsp->state_int(TMS34010_B6),
			[this, ptr](unsigned word) { return m_gsp->space(AS_PROGRAM).read_word(ptr+word*16); }, polygon);
		if (ok) m_stunrun_preview->add(m_gsp->state_int(TMS34010_B4), std::move(polygon));
		else m_stunrun_preview->reject();
	}
	int oldword = m_gsp_control_lo[offset];
	int newword;

	COMBINE_DATA(&m_gsp_control_lo[offset]);
	newword = m_gsp_control_lo[offset];
	if (type() == STUNRUN_BOARD && offset == 0 && m_screen->frame_number() >= 1198 && m_screen->frame_number() <= 1320)
		if (const char *prefix = std::getenv("VECTRX_STUNRUN_TRACE"))
		{
			const std::string frame_prefix = std::string(prefix) + "-" + std::to_string(m_screen->frame_number());
			// Bounded offline validation snapshots, before the first 24 colour
			// writes. They establish native pixel coverage without CPU changes.
			static unsigned snapshot = 0;
			const u64 snapshot_frame = std::getenv("VECTRX_STUNRUN_SNAPSHOT_FRAME")
				? std::strtoull(std::getenv("VECTRX_STUNRUN_SNAPSHOT_FRAME"), nullptr, 10) : 1200;
			if (m_screen->frame_number() == snapshot_frame && snapshot < 24)
			{
				std::ofstream pixels(std::string(prefix) + ".vram-" + std::to_string(snapshot) + ".bin", std::ios::binary);
				pixels.write(reinterpret_cast<const char *>(&m_gsp_vram[0]), m_gsp_vram.bytes());
				std::ofstream state(std::string(prefix) + ".video.csv", std::ios::app);
				state << std::hex << snapshot << ',' << m_gsp->pc() << ',' << newword;
				for (u32 address : { 0xc0000130U, 0xc0000140U, 0xc0000150U })
					state << ',' << m_gsp->space(AS_PROGRAM).read_word(address);
				state << '\n';
			}
			if (m_screen->frame_number() == snapshot_frame) ++snapshot;
			std::ofstream trace(frame_prefix + ".colours.csv", std::ios::app);
			trace << std::hex << m_gsp->pc() << ',' << newword;
			for (int reg = TMS34010_A0; reg <= TMS34010_B14; ++reg)
				trace << ',' << m_gsp->state_int(reg);
			trace << '\n';
			if (m_gsp->pc() == 0xfff47a10)
			{
				std::ofstream rectangle(frame_prefix + ".rectangles.csv", std::ios::app);
				rectangle << std::hex << newword << ',' << m_gsp->state_int(TMS34010_B4);
				u32 ptr = m_gsp->state_int(TMS34010_A5);
				for (int i = 0; i < 4; ++i)
					rectangle << ',' << m_gsp->space(AS_PROGRAM).read_word(ptr + i*16);
				rectangle << '\n';
			}
			if (m_gsp->pc() == 0xfff45360 || m_gsp->pc() == 0xfff45890)
			{
				std::ofstream command(frame_prefix + ".commands.csv", std::ios::app);
				command << std::hex << m_gsp->pc() << ',' << newword << ','
					<< m_gsp->state_int(TMS34010_B0) << ',' << m_gsp->state_int(TMS34010_A6) << ','
					<< m_gsp->state_int(TMS34010_B4) << ',' << m_gsp->state_int(TMS34010_B5) << ',' << m_gsp->state_int(TMS34010_B6);
				u32 ptr = m_gsp->state_int(TMS34010_A5);
				for (int i = 0; i < 256; ++i)
					command << ',' << m_gsp->space(AS_PROGRAM).read_word(ptr + i*16);
				command << '\n';
			}
		}

	if (oldword != newword && offset != 0)
		logerror("GSP:gsp_control_lo(%X)=%04X\n", offset, newword);
}



/*************************************
 *
 *  Video control registers (hi)
 *
 *************************************/

uint16_t harddriv_state::hdgsp_control_hi_r(offs_t offset)
{
	return m_gsp_control_hi[offset];
}


void harddriv_state::hdgsp_control_hi_w(offs_t offset, uint16_t data, uint16_t mem_mask)
{
	int val = (offset >> 3) & 1;

	int oldword = m_gsp_control_hi[offset];
	int newword;

	COMBINE_DATA(&m_gsp_control_hi[offset]);
	newword = m_gsp_control_hi[offset];
	screen_device &scr = m_gsp->screen();

	switch (offset & 7)
	{
		case 0x00:
			m_shiftreg_enable = val;
			break;

		case 0x01:
			data = data & (15 >> m_gsp_multisync);
			scr.update_partial(scr.vpos() - 1);
			m_gfx_finescroll = data;
			break;

		case 0x02:
			update_palette_bank((m_gfx_palettebank & ~1) | val);
			break;

		case 0x03:
			update_palette_bank((m_gfx_palettebank & ~2) | (val << 1));
			break;

		case 0x04:
			if (m_palette->entries() >= 256 * 8)
				update_palette_bank((m_gfx_palettebank & ~4) | (val << 2));
			break;

		case 0x07:
			/* LED */
			break;

		default:
			if (oldword != newword)
				logerror("GSP:gsp_control_hi_w(%X)=%04X\n", offset, newword);
			break;
	}
}



/*************************************
 *
 *  Video RAM expanders
 *
 *************************************/

uint16_t harddriv_state::hdgsp_vram_2bpp_r()
{
	return 0;
}


void harddriv_state::hdgsp_vram_1bpp_w (offs_t offset, uint16_t data)
{
	uint32_t *dest = (uint32_t *)&m_gsp_vram[offset * 8];
	uint32_t *mask = &m_mask_table[data * 4];
	uint32_t color = m_gsp_control_lo[0] & 0xff;
	uint32_t curmask;

	color |= color << 8;
	color |= color << 16;

	curmask = *mask++;
	*dest = (*dest & ~curmask) | (color & curmask);
	dest++;

	curmask = *mask++;
	*dest = (*dest & ~curmask) | (color & curmask);
	dest++;

	curmask = *mask++;
	*dest = (*dest & ~curmask) | (color & curmask);
	dest++;

	curmask = *mask++;
	*dest = (*dest & ~curmask) | (color & curmask);
	dest++;
}


void harddriv_state::hdgsp_vram_2bpp_w(offs_t offset, uint16_t data)
{
	uint32_t *dest = (uint32_t *)&m_gsp_vram[offset * 4];
	uint32_t *mask = &m_mask_table[data * 2];
	uint32_t color = m_gsp_control_lo[0];
	uint32_t curmask;

	color |= color << 16;

	curmask = *mask++;
	*dest = (*dest & ~curmask) | (color & curmask);
	dest++;

	curmask = *mask++;
	*dest = (*dest & ~curmask) | (color & curmask);
	dest++;
}



/*************************************
 *
 *  Palette registers (lo)
 *
 *************************************/

inline void harddriv_state::gsp_palette_change(int offset)
{
	int red = (m_gsp_paletteram_lo[offset] >> 8) & 0xff;
	int green = m_gsp_paletteram_lo[offset] & 0xff;
	int blue = m_gsp_paletteram_hi[offset] & 0xff;
	m_palette->set_pen_color(offset, rgb_t(red, green, blue));
}


uint16_t harddriv_state::hdgsp_paletteram_lo_r(offs_t offset)
{
	/* note that the palette is only accessed via the first 256 entries */
	/* others are selected via the palette bank */
	offset = m_gfx_palettebank * 0x100 + (offset & 0xff);

	return m_gsp_paletteram_lo[offset];
}


void harddriv_state::hdgsp_paletteram_lo_w(offs_t offset, uint16_t data, uint16_t mem_mask)
{
	/* note that the palette is only accessed via the first 256 entries */
	/* others are selected via the palette bank */
	offset = m_gfx_palettebank * 0x100 + (offset & 0xff);

	COMBINE_DATA(&m_gsp_paletteram_lo[offset]);
	gsp_palette_change(offset);
}



/*************************************
 *
 *  Palette registers (hi)
 *
 *************************************/

uint16_t harddriv_state::hdgsp_paletteram_hi_r(offs_t offset)
{
	/* note that the palette is only accessed via the first 256 entries */
	/* others are selected via the palette bank */
	offset = m_gfx_palettebank * 0x100 + (offset & 0xff);

	return m_gsp_paletteram_hi[offset];
}


void harddriv_state::hdgsp_paletteram_hi_w(offs_t offset, uint16_t data, uint16_t mem_mask)
{
	/* note that the palette is only accessed via the first 256 entries */
	/* others are selected via the palette bank */
	offset = m_gfx_palettebank * 0x100 + (offset & 0xff);

	COMBINE_DATA(&m_gsp_paletteram_hi[offset]);
	gsp_palette_change(offset);
}



/*************************************
 *
 *  Core refresh routine
 *
 *************************************/

void harddriv_state::display_speedups()
{
#if DISPLAY_SPEEDUPS
	char temp[200];
	snprintf(temp, std::size(temp), "GSP:%d/%d/%d/%d",
			m_gsp_speedup_count[0], m_gsp_speedup_count[1],
			m_gsp_speedup_count[2], m_gsp_speedup_count[3]);
	ui_draw_text(temp, 0, 0);
	snprintf(temp, std::size(temp), "MSP:%d/%d/%d/%d",
			m_msp_speedup_count[0], m_msp_speedup_count[1],
			m_msp_speedup_count[2], m_msp_speedup_count[3]);
	ui_draw_text(temp, 0, 10);
	snprintf(temp, std::size(temp), "ADSP:%d/%d/%d/%d",
			m_adsp_speedup_count[0], m_adsp_speedup_count[1],
			m_adsp_speedup_count[2], m_adsp_speedup_count[3]);
	ui_draw_text(temp, 0, 20);
#endif
}


TMS340X0_SCANLINE_IND16_CB_MEMBER(harddriv_state::scanline_driver)
{
	if (!m_gsp_vram) return;
	uint16_t const *const vram_base = &m_gsp_vram[(params->rowaddr << 11) & m_vram_mask];

	uint16_t *const dest = &bitmap.pix(scanline);
	int coladdr = (params->yoffset << 9) + ((params->coladdr & 0xff) << 4) - 15 + (m_gfx_finescroll & 0x0f);

	for (int x = params->heblnk; x < params->hsblnk; x++)
	{
		int coloridx = coladdr++ & 0xfff;
		uint8_t color;
		if(coloridx & 1)
			color = vram_base[coloridx >> 1] >> 8;
		else
			color = vram_base[coloridx >> 1];

		dest[x] = m_gfx_palettebank * 256 + color;
	}

	if (scanline == screen.visible_area().bottom())
		display_speedups();
}


TMS340X0_SCANLINE_IND16_CB_MEMBER(harddriv_state::scanline_multisync)
{
	if (type() == STUNRUN_BOARD && screen.frame_number() >= 1199 && screen.frame_number() <= 1202)
		if (const char *prefix = std::getenv("VECTRX_STUNRUN_TRACE"))
		{
			std::ofstream scanout(std::string(prefix) + ".scanout.csv", std::ios::app);
			scanout << std::hex << screen.frame_number() << ',' << scanline << ',' << params->rowaddr
				<< ',' << params->coladdr << ',' << unsigned(params->yoffset) << ',' << params->heblnk
				<< ',' << params->hsblnk << ',' << unsigned(m_gfx_finescroll) << ',' << unsigned(m_gfx_palettebank) << '\n';
		}
	if (type() == STUNRUN_BOARD && scanline == screen.visible_area().bottom() && screen.frame_number() == 1200)
		if (const char *prefix = std::getenv("VECTRX_STUNRUN_TRACE"))
		{
			stunrun_code_buffer code(m_gsp->space(AS_PROGRAM));
			auto &disassembler = m_gsp->get_disassembler();
			std::ofstream listing(std::string(prefix) + ".gsp.asm");
			for (u32 pc = 0xfff00000; pc < 0xfff80000; )
			{
				std::ostringstream instruction;
				u32 length = disassembler.disassemble(instruction, pc, code, code) & util::disasm_interface::LENGTHMASK;
				listing << std::hex << pc << ": " << instruction.str() << '\n';
				pc += std::max(16U, length);
			}
		}
	if (!m_gsp_vram) return;
	uint16_t const *const vram_base = &m_gsp_vram[(params->rowaddr << 10) & m_vram_mask];

	uint16_t *const dest = &bitmap.pix(scanline);
	int coladdr = (params->yoffset << 9) + ((params->coladdr & 0xff) << 3) - 7 + (m_gfx_finescroll & 0x07);
	if (m_stunrun_preview && scanline == screen.visible_area().top())
	{
		const u32 origin = ((params->rowaddr << 11) + coladdr) & (m_gsp_vram.bytes()-1);
		m_stunrun_scanout_active = m_stunrun_program_valid && (params->hsblnk-params->heblnk == 512) &&
			(screen.visible_area().height() == 240) && (origin == 0 || origin == 240*512);
		m_stunrun_scanout_active = m_stunrun_preview->latch(origin) && m_stunrun_scanout_active;
        auto lines = m_stunrun_scanout_active ? m_stunrun_preview->scanout_lines : std::vector<stunrun_preview::edge>{};
        const auto points = stunrun_output::points(lines);
        const char *dump = machine().options().value("stunrun_vector_dump");
        if (*dump) {
            std::ofstream out(dump, std::ios::app);
            out << screen.frame_number() << ',' << m_stunrun_preview->completed << ',' << lines.size() << ',' << points.size() << ',' << unsigned(m_stunrun_scanout_active) << '\n';
            if (!lines.empty() && !m_stunrun_dumped) {
                std::ofstream snapshot(std::string(dump)+".points.csv");
                snapshot.precision(9);
                for (const auto &p : points) snapshot << p.x << ',' << p.y << ',' << p.lit << '\n';
                m_stunrun_dumped=true;
            }
        }
#ifdef VECTRX2020_MAME
        if (auto *output = subdevice<vectrx2020_device>("stunrun_vectors")) {
            std::vector<dvg_pnt> frame; frame.reserve(points.size());
            for (const auto &p : points) frame.push_back({{p.x,p.y},{p.lit,p.lit,p.lit}});
            output->submit_normalized_frame(frame.data(), frame.size());
        }
#endif
		int low = 766, high = -1;
		for (unsigned pen = 0; pen < m_palette->entries(); ++pen)
		{
			const rgb_t c = m_palette->pen_color(pen);
			const int brightness = c.r()+c.g()+c.b();
			if (brightness < low) { low=brightness; m_stunrun_black=pen; }
			if (brightness > high) { high=brightness; m_stunrun_white=pen; }
		}
		if ((screen.frame_number()%120) == 0)
			osd_printf_verbose("S.T.U.N. Runner PC preview: %u complete passes, scanout %x, active=%u\n",
				m_stunrun_preview->completed, origin, unsigned(m_stunrun_scanout_active));
	}

	const bool stunrun_line_preview = m_stunrun_preview && m_stunrun_program_valid &&
		m_stunrun_scanout_active && machine().options().stunrun_line_preview();
	for (int x = params->heblnk; x < params->hsblnk; x++)
	{
		int coloridx = coladdr++ & 0x7ff;
		uint8_t color;
		if(coloridx & 1)
			color = vram_base[coloridx >> 1] >> 8;
		else
			color = vram_base[coloridx >> 1];
		dest[x] = m_gfx_palettebank * 256 + color;
		if (stunrun_line_preview)
		{
			const int px = x-params->heblnk, py = scanline-screen.visible_area().top();
			if (px>=0 && px<512 && py>=0 && py<240)
				dest[x] = m_stunrun_preview->scanout[py*512+px] ? m_stunrun_white : m_stunrun_black;
		}
	}

	if (scanline == screen.visible_area().bottom())
		display_speedups();
}

// Keep emulation and native scanout unchanged; the render target rasterises
// these endpoints at its actual output resolution instead of scaling line pixels.
uint32_t stunrun_board_device_state::preview_screen_update(screen_device &screen, bitmap_ind16 &bitmap, const rectangle &cliprect)
{
    const uint32_t result = m_gsp->tms340x0_ind16(screen, bitmap, cliprect);
    auto &container = screen.container();
    container.empty();
    if (m_stunrun_preview && m_stunrun_program_valid && m_stunrun_scanout_active && !m_stunrun_preview->scanout_lines.empty()) {
        container.add_rect(0, 0, 1, 1, rgb_t::black(), PRIMFLAG_BLENDMODE(BLENDMODE_NONE));
        for (const auto &line : m_stunrun_preview->scanout_lines)
            container.add_line(float(line.ax/511.0), float(line.ay/239.0), float(line.bx/511.0), float(line.by/239.0),
                1.0f/1080.0f, rgb_t::white(), PRIMFLAG_ANTIALIAS(1) | PRIMFLAG_BLENDMODE(BLENDMODE_ALPHA));
    } else {
        // Bitmap-only/invalid phases keep the original raster fallback.
        if (!m_preview_texture) m_preview_texture = machine().render().texture_alloc();
        m_preview_texture->set_bitmap(bitmap, screen.visible_area(), TEXFORMAT_PALETTE16);
        container.add_quad(0, 0, 1, 1, rgb_t::white(), m_preview_texture,
            PRIMFLAG_BLENDMODE(BLENDMODE_NONE) | PRIMFLAG_SCREENTEX(1));
    }
    return result;
}
