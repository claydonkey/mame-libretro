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
#include "harddriv_instruments.h"
#include "video/vectrx_beam_capture.h"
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
    m_atari_harddriv = type()==HARDDRIV_BOARD && std::string_view(machine().system().name)=="harddriv";
    if ((m_atari_harddriv || (type()==STUNRUN_BOARD && std::string_view(machine().system().name)=="stunrun")) &&
        (machine().options().stunrun_line_preview() || machine().options().stunrun_vector_output() || *machine().options().atari_vector_dump() || vectrx_beam_capture::available()))
	{
		m_atari_preview = std::make_unique<stunrun_preview::capture>(true, m_atari_harddriv ? atari_gsp::harddriv_layout() : atari_gsp::layout{});
        if(m_atari_harddriv) {
            m_atari_text=std::make_unique<atari_text::capture>();
            m_atari_text->reset(m_gsp_vram.bytes(),508*384);
            m_atari_native_frame.assign(508*384,0);
            m_gsp->space(AS_PROGRAM).install_read_tap(0x02000000,0x0200000f,"atari_native_ascii",
                [this](offs_t address,u16 &data,u16 mask) {atari_text_begin();});
        }
		machine().save().register_postload(save_prepost_delegate(FUNC(harddriv_state::atari_preview_reset), this));
		m_gsp->space(AS_PROGRAM).install_write_tap(0xc00000b0, 0xc00000bf, "stunrun_preview_begin",
			[this](offs_t address, u16 &data, u16 mem_mask)
			{
				if (m_gsp->pc() != (m_atari_harddriv ? 0xffc06220U : 0xfff58930U) || mem_mask != 0xffff || data != 0xc0) return;
				m_atari_program_valid = atari_preview_signature();
				if (!m_atari_program_valid) { atari_preview_reset(); return; }
				const u32 base=m_gsp->state_int(TMS34010_B4);
                // A separate 128-row scratch surface holds cached bitmap assets,
                // beyond all three displayed world buffers.
                if (m_atari_harddriv && base==0x02060000U) return;
                m_atari_preview->begin(base+(m_atari_harddriv ? 0x10000U : 0U));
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
    if(m_atari_preview) {
        const auto &view=m_atari_preview->dimensions();
        m_atari_overlay.reset(m_gsp_vram.bytes()/2,(view.max_x+1)*view.output_rows);
        m_atari_dashboard.assign(m_atari_harddriv?(view.max_x+1)*128:0,0);
        m_gsp->space(AS_PROGRAM).install_write_tap(0xff800000,0xffffffff,"atari_font_ownership",
            [this](offs_t address,u16 &data,u16 mask) {
                m_atari_overlay.write(((address-0xff800000U)>>4)&m_vram_mask,mask,false);
                if(m_atari_text)m_atari_text->write(((address-0xff800000U)>>4)&m_vram_mask,mask);
            });
    }

}



/*************************************
 *
 *  Shift register access
 *
 *************************************/

void harddriv_state::atari_preview_reset()
{
	if (m_atari_preview) m_atari_preview->reset();
	m_atari_program_valid = false;
	m_atari_scanout_active = false;
    m_atari_lines.clear();
    m_atari_dashboard_cached.clear();
    m_atari_hud_pose={};m_atari_hud_ready=false;m_atari_hud_lines.clear();
    if(m_atari_text)m_atari_text->reset(m_gsp_vram.bytes(),508*384);
    std::fill(m_atari_native_frame.begin(),m_atari_native_frame.end(),0);

    m_atari_dashboard_lines.clear();
    m_atari_overlay_valid=false;
    if(m_atari_preview) {
        const auto &view=m_atari_preview->dimensions();
        m_atari_overlay.reset(m_gsp_vram.bytes()/2,(view.max_x+1)*view.output_rows);
        m_atari_dashboard.assign(m_atari_harddriv?(view.max_x+1)*128:0,0);
    }

}

bool harddriv_state::atari_font_write()
{
    if(!m_atari_preview || (!m_atari_harddriv && !m_atari_program_valid)) return false;
    const u32 instruction=m_atari_harddriv?0xffc09ea0U:0xfff46590U;
    const u32 pc=m_gsp->pc();
    return (pc==instruction || pc==instruction+16) &&
        m_gsp->space(AS_PROGRAM).read_word(instruction)==0x0fa0;
}

void harddriv_state::atari_text_begin()
{
    if(!m_atari_text || !atari_font_write())return;
    m_atari_text->cancel();
    auto &space=m_gsp->space(AS_PROGRAM);
    const u32 cursor=m_gsp->state_int(TMS34010_A0)-8;
    if(cursor<0xff800000U)return;
    const unsigned code=(space.read_word(cursor&~15U)>>(cursor&8))&0x7f;
    const u32 size=m_gsp->state_int(TMS34010_B7),source=m_gsp->state_int(TMS34010_B0);
    const int w=size&0xffff,h=size>>16;
    const u32 base=m_gsp->state_int(TMS34010_A10),step=m_gsp->state_int(TMS34010_A11);
    const unsigned pitch=m_gsp->state_int(TMS34010_B3);
    if(w<1 || w>128 || h<1 || h>128 || step!=unsigned(w*h) || source!=base+code*step ||
        source<0xff800000U || uint64_t(source)+w*h>0x100000000ULL || pitch<unsigned(w) || pitch>2048)return;
    const u32 xy=m_gsp->state_int(TMS34010_B2),dest=m_gsp->state_int(TMS34010_B4);
    const size_t anchor=(dest-0x02000000U+atari_gsp::signed16(xy)+atari_gsp::signed16(xy>>16)*pitch)&(m_gsp_vram.bytes()-1);
    const auto ink=m_atari_text->shape(source,w,h,[&](u32 address){return space.read_word(address);});
    m_atari_text->begin(char(code),w,h,anchor,pitch,ink);
}

bool harddriv_state::atari_preview_signature()
{
    if (m_atari_harddriv) {
        auto &space=m_gsp->space(AS_PROGRAM);
        return space.read_word(0xffc056d0)==0x0580 && space.read_word(0xffc056e0)==0 &&
            space.read_word(0xffc056f0)==0xf400 && space.read_word(0xffc05700)==0x94a8 &&
            space.read_word(0xffc061f0)==0x0580 && space.read_word(0xffc06200)==0x00b0 &&
            space.read_word(0xffc06210)==0xc000 && space.read_word(0xffc06220)==0x5600;
    }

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
        if(m_atari_preview) m_atari_overlay.copy(address,m_gsp_shiftreg_source-m_gsp_vram.target(),(512*8 >> m_gsp_multisync)/2);
        if(m_atari_text)m_atari_text->copy(address,m_gsp_shiftreg_source-m_gsp_vram.target(),(512*8 >> m_gsp_multisync)/2);
	}

	/* access to normal VRAM area */
	else if (address >= 0xff800000 && address <= 0xffffffff)
	{
		address -= 0xff800000;
		address /= 16;
		address &= m_vram_mask;
		address &= ~255;
		memmove(&m_gsp_vram[address], m_gsp_shiftreg_source, 512);
        if(m_atari_preview) m_atari_overlay.copy(address,m_gsp_shiftreg_source-m_gsp_vram.target(),(512)/2);
        if(m_atari_text)m_atari_text->copy(address,m_gsp_shiftreg_source-m_gsp_vram.target(),(512)/2);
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
	if (m_atari_preview && m_atari_program_valid && offset==0 && mem_mask==0xffff &&
        !(m_atari_harddriv && m_gsp->state_int(TMS34010_B4)==0x02060000U) &&
        (m_atari_harddriv ? m_gsp->pc()==0xffc05700 : (m_gsp->pc()==0xfff45360 || m_gsp->pc()==0xfff45890))) {
        atari_gsp::polygon polygon;
        const u32 ptr=m_gsp->state_int(TMS34010_A5);
        const auto &view=m_atari_preview->dimensions();
        const unsigned header=m_atari_harddriv ? 2 : 0;
        auto read=[this,ptr](unsigned word) { return m_gsp->space(AS_PROGRAM).read_word(ptr+word*16); };
        const bool ok=ptr>=0xffc00000U && ptr<=(m_atari_harddriv ? 0xffffefe0U : 0xfffff000U) && !(ptr&15) &&
            atari_gsp::decode(m_atari_harddriv || m_gsp->pc()==0xfff45360,
                m_atari_harddriv ? read(0) : m_gsp->state_int(TMS34010_B0),
                m_atari_harddriv ? read(1) : m_gsp->state_int(TMS34010_A6),
                m_gsp->state_int(TMS34010_B5),m_gsp->state_int(TMS34010_B6),
                [read,header](unsigned word){return read(word+header);},polygon,view.max_x+1,view.rows,m_atari_harddriv);
        if(ok) m_atari_preview->add(m_gsp->state_int(TMS34010_B4),std::move(polygon));
        else m_atari_preview->reject();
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
    if(m_atari_preview) m_atari_overlay.expanded(offset,data,false,atari_font_write());
    if(m_atari_text)m_atari_text->expanded(offset,data,false,atari_font_write());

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
    if(m_atari_preview) m_atari_overlay.expanded(offset,data,true,atari_font_write());
    if(m_atari_text)m_atari_text->expanded(offset,data,true,atari_font_write());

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



bool harddriv_state::atari_latch(screen_device &screen, u32 origin, int columns, int rows)
{
        const auto &view=m_atari_preview->dimensions();
        m_atari_scanout_active=m_atari_program_valid && columns==view.max_x+1 && rows==view.output_rows;
		m_atari_scanout_active = m_atari_preview->latch(origin) && m_atari_scanout_active;
        std::fill(m_atari_overlay.pixels.begin(),m_atari_overlay.pixels.end(),0);
        if(m_atari_text)m_atari_text->clear_frame();
        std::fill(m_atari_native_frame.begin(),m_atari_native_frame.end(),0);

        std::fill(m_atari_dashboard.begin(),m_atari_dashboard.end(),0);
        // Unsupported/bitmap-only or over-budget world phases retain raster fallback.
        m_atari_overlay_valid=m_atari_harddriv?(m_atari_program_valid && rows==view.output_rows && screen.visible_area().width()==view.max_x+1):(m_atari_scanout_active && !m_atari_preview->scanout_lines.empty());
		int low = 766, high = -1;
		for (unsigned pen = 0; pen < m_palette->entries(); ++pen)
		{
			const rgb_t c = m_palette->pen_color(pen);
			const int brightness = c.r()+c.g()+c.b();
			if (brightness < low) { low=brightness; m_atari_black=pen; }
			if (brightness > high) { high=brightness; m_atari_white=pen; }
		}
		if ((screen.frame_number()%120) == 0)
			osd_printf_verbose("Atari GSP PC preview: %u complete passes, scanout %x, active=%u\n",
				m_atari_preview->completed, origin, unsigned(m_atari_scanout_active));
    return m_atari_scanout_active;
}

void harddriv_state::atari_submit(screen_device &screen)
{
    if(!m_atari_preview) return;
    const auto &view=m_atari_preview->dimensions();
        auto world=m_atari_scanout_active?m_atari_preview->scanout_lines:std::vector<atari_gsp::edge>{};
        std::vector<atari_gsp::edge> text,lines,priority;
        m_atari_hud_lines.clear();m_atari_hud_ready=false;
        if(m_atari_text && m_atari_overlay_valid) {
            const auto cells=m_atari_text->instances(508,384);
            m_atari_hud_pose=atari_text::dashboard_pose(cells,m_atari_hud_pose);
            if(!m_atari_hud_pose.valid) {
                for(int y=0;y<128;++y)for(int x=0;x<508;++x)m_atari_dashboard[y*508+x]=m_atari_native_frame[(y+256)*508+x];
                if(harddriv_hud::layout_present(m_atari_dashboard))m_atari_hud_pose={0,0,true};
            }
            if(m_atari_hud_pose.valid) {
                for(int y=0;y<128;++y)for(int x=0;x<508;++x) {
                    const int sx=x+m_atari_hud_pose.x,sy=y+256+m_atari_hud_pose.y;
                    m_atari_dashboard[y*508+x]=sx>=0 && sx<508 && sy>=0 && sy<384?m_atari_native_frame[sy*508+sx]:0;
                }
                if(m_atari_dashboard_cached!=m_atari_dashboard) {
                    m_atari_dashboard_cached=m_atari_dashboard;
                    harddriv_hud::render(m_atari_dashboard,m_atari_dashboard_lines,4096);
                }
                atari_gsp::polygon viewport{};viewport.x0=viewport.y0=0;viewport.x1=507;viewport.y1=383;
                for(auto e:m_atari_dashboard_lines) {
                    e.ax+=m_atari_hud_pose.x;e.bx+=m_atari_hud_pose.x;e.ay+=m_atari_hud_pose.y;e.by+=m_atari_hud_pose.y;
                    if(atari_gsp::clip(e,viewport))m_atari_hud_lines.push_back(e);
                }
                m_atari_hud_ready=!m_atari_hud_lines.empty();
            }
            m_atari_text->lines(508,384,text,8192);
            if(m_atari_hud_ready)world=atari_text::outside_dashboard(world,m_atari_hud_pose);
            priority=m_atari_hud_lines;
            for(const auto &e:text)if(m_atari_hud_ready && std::min(e.ay,e.by)>=256+m_atari_hud_pose.y)priority.push_back(e);
            for(const auto &e:text)if(!m_atari_hud_ready || std::min(e.ay,e.by)<256+m_atari_hud_pose.y)priority.push_back(e);
            priority.insert(priority.end(),world.begin(),world.end());
            lines=world;lines.insert(lines.end(),text.begin(),text.end());lines.insert(lines.end(),m_atari_hud_lines.begin(),m_atari_hud_lines.end());
            // Preserve native score/time text in the PC raster fallback's HUD.
            if(m_atari_hud_ready)for(auto e:text)if(std::min(e.ay,e.by)>=256+m_atari_hud_pose.y)m_atari_hud_lines.push_back(e);
        } else {
            if(m_atari_overlay_valid)m_atari_overlay.lines(view.max_x+1,view.output_rows,text,atari_gsp::max_output_segments-unsigned(world.size()));
            lines=world;lines.insert(lines.end(),text.begin(),text.end());priority=lines;
        }
        m_atari_lines=lines;
        bool limited=false;
        const auto points=stunrun_output::points(priority,view.max_x,view.output_rows-1,m_atari_harddriv,&limited);
        const char *dump = machine().options().atari_vector_dump();
        if (*dump) {
            std::ofstream out(dump, std::ios::app);
            out << screen.frame_number() << ',' << m_atari_preview->completed << ',' << lines.size() << ',' << points.size() << ',' << unsigned(m_atari_scanout_active);
            if(m_atari_harddriv)out<<','<<text.size()<<','<<m_atari_hud_pose.x<<','<<m_atari_hud_pose.y<<','<<unsigned(m_atari_hud_ready)<<','<<unsigned(limited);
            out<<'\n';
            if (!lines.empty() && !m_atari_dumped) {
                std::ofstream snapshot(std::string(dump)+".points.csv");
                snapshot.precision(9);
                for (const auto &p : points) snapshot << p.x << ',' << p.y << ',' << p.lit << '\n';
                m_atari_dumped=true;
            }
        }
#ifdef VECTRX2020_MAME
        if (auto *output = subdevice<vectrx2020_device>(m_atari_harddriv ? "atari_vectors" : "stunrun_vectors")) {
            std::vector<dvg_pnt> frame; frame.reserve(points.size());
            for (const auto &p : points) frame.push_back({{p.x,p.y},{p.lit,p.lit,p.lit}});
            output->submit_normalized_frame(frame.data(), frame.size());
        }
#endif
}

TMS340X0_SCANLINE_IND16_CB_MEMBER(harddriv_state::scanline_driver)
{
	if (!m_gsp_vram) return;
	uint16_t const *const vram_base = &m_gsp_vram[(params->rowaddr << 11) & m_vram_mask];

	uint16_t *const dest = &bitmap.pix(scanline);
	int coladdr = (params->yoffset << 9) + ((params->coladdr & 0xff) << 4) - 15 + (m_gfx_finescroll & 0x0f);

	if (m_atari_preview && scanline==screen.visible_area().top()) {
        atari_latch(screen,((params->rowaddr<<12)+coladdr)&(m_gsp_vram.bytes()-1),
            params->hsblnk-params->heblnk,screen.visible_area().height());
    }

	for (int x = params->heblnk; x < params->hsblnk; x++)
	{
		int coloridx = coladdr++ & 0xfff;
		uint8_t color;
		if(coloridx & 1)
			color = vram_base[coloridx >> 1] >> 8;
		else
			color = vram_base[coloridx >> 1];

		dest[x] = m_gfx_palettebank * 256 + color;
        if(m_atari_preview && m_atari_overlay_valid) {
            // Hard changes HEBLNK inside the frame; HUD coordinates follow the visible raster.
            const int px=x-(m_atari_harddriv?screen.visible_area().left():params->heblnk), py=scanline-screen.visible_area().top();
            const auto &view=m_atari_preview->dimensions();
            if(px>=0 && px<=view.max_x && py>=0 && py<view.output_rows) {
                const size_t word=size_t(vram_base-m_gsp_vram.target())+(coloridx>>1);
                const rgb_t ink=m_palette->pen_color(dest[x]);
                m_atari_overlay.pixels[py*(view.max_x+1)+px]=
                    m_atari_overlay.owned(word,coloridx&1) && (ink.r() || ink.g() || ink.b());
                if(m_atari_text) {
                    m_atari_native_frame[py*(view.max_x+1)+px]=uint32_t(ink);
                    m_atari_text->sample(py*(view.max_x+1)+px,word,coloridx&1,m_atari_overlay.pixels[py*(view.max_x+1)+px]);
                }
            }
        }

	}

	if (scanline == screen.visible_area().bottom()) {
        atari_submit(screen);
		display_speedups();
    }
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
	if (m_atari_preview && scanline==screen.visible_area().top())
        atari_latch(screen, ((params->rowaddr<<11)+coladdr)&(m_gsp_vram.bytes()-1),
            params->hsblnk-params->heblnk,screen.visible_area().height());

	const bool stunrun_line_preview = m_atari_preview && m_atari_program_valid &&
		m_atari_scanout_active && machine().options().stunrun_line_preview();
	for (int x = params->heblnk; x < params->hsblnk; x++)
	{
		int coloridx = coladdr++ & 0x7ff;
		uint8_t color;
		if(coloridx & 1)
			color = vram_base[coloridx >> 1] >> 8;
		else
			color = vram_base[coloridx >> 1];
		dest[x] = m_gfx_palettebank * 256 + color;
        if(m_atari_preview && m_atari_overlay_valid) {
            // Hard changes HEBLNK inside the frame; HUD coordinates follow the visible raster.
            const int px=x-(m_atari_harddriv?screen.visible_area().left():params->heblnk), py=scanline-screen.visible_area().top();
            const auto &view=m_atari_preview->dimensions();
            if(px>=0 && px<=view.max_x && py>=0 && py<view.output_rows) {
                const size_t word=size_t(vram_base-m_gsp_vram.target())+(coloridx>>1);
                const rgb_t ink=m_palette->pen_color(dest[x]);
                m_atari_overlay.pixels[py*(view.max_x+1)+px]=
                    m_atari_overlay.owned(word,coloridx&1) && (ink.r() || ink.g() || ink.b());
                if(m_atari_text) {
                    m_atari_native_frame[py*(view.max_x+1)+px]=uint32_t(ink);
                    m_atari_text->sample(py*(view.max_x+1)+px,word,coloridx&1,m_atari_overlay.pixels[py*(view.max_x+1)+px]);
                }
            }
        }

		if (stunrun_line_preview)
		{
			const int px = x-params->heblnk, py = scanline-screen.visible_area().top();
			if (px>=0 && px<512 && py>=0 && py<240)
				dest[x] = (m_atari_preview->scanout[py*512+px] || m_atari_overlay.pixels[py*512+px]) ? m_atari_white : m_atari_black;
		}
	}

	if (scanline == screen.visible_area().bottom()) {
        atari_submit(screen);
		display_speedups();
    }
}

// Keep emulation and native scanout unchanged; the render target rasterises
// these endpoints at its actual output resolution instead of scaling line pixels.
uint32_t harddriv_state::preview_screen_update(screen_device &screen, bitmap_ind16 &bitmap, const rectangle &cliprect)
{
    const uint32_t result = m_gsp->tms340x0_ind16(screen, bitmap, cliprect);
    auto &container = screen.container();
    container.empty();
    if (m_atari_preview && m_atari_program_valid && !m_atari_lines.empty() && (!m_atari_harddriv || (m_atari_scanout_active && !m_atari_preview->scanout_lines.empty()))) {
        container.add_rect(0, 0, 1, 1, rgb_t::black(), PRIMFLAG_BLENDMODE(BLENDMODE_NONE));
        for (const auto &line : m_atari_lines)
            container.add_line(float(line.ax/m_atari_preview->dimensions().max_x), float(line.ay/(m_atari_preview->dimensions().output_rows-1)), float(line.bx/m_atari_preview->dimensions().max_x), float(line.by/(m_atari_preview->dimensions().output_rows-1)),
                1.0f/1080.0f, rgb_t::white(), PRIMFLAG_ANTIALIAS(1) | PRIMFLAG_BLENDMODE(BLENDMODE_ALPHA));
    } else {
        // Bitmap-only/invalid phases keep the original raster fallback.
        if (!m_preview_texture) m_preview_texture = machine().render().texture_alloc();
        m_preview_texture->set_bitmap(bitmap, screen.visible_area(), TEXFORMAT_PALETTE16);
        container.add_quad(0, 0, 1, 1, rgb_t::white(), m_preview_texture,
            PRIMFLAG_BLENDMODE(BLENDMODE_NONE) | PRIMFLAG_SCREENTEX(1));
        if(m_atari_harddriv && m_atari_hud_ready) {
            const float left=std::clamp(float(m_atari_hud_pose.x)/507,0.0f,1.0f),top=std::clamp(float(256+m_atari_hud_pose.y)/383,0.0f,1.0f);
            const float right=std::clamp(float(507+m_atari_hud_pose.x)/507,0.0f,1.0f),bottom=std::clamp(float(383+m_atari_hud_pose.y)/383,0.0f,1.0f);
            container.add_rect(left,top,right,bottom,rgb_t::black(),PRIMFLAG_BLENDMODE(BLENDMODE_NONE));
            for(const auto &e:m_atari_hud_lines)container.add_line(float(e.ax/507),float(e.ay/383),float(e.bx/507),float(e.by/383),
                1.0f/1080.0f,rgb_t::white(),PRIMFLAG_ANTIALIAS(1)|PRIMFLAG_BLENDMODE(BLENDMODE_ALPHA));
        }

    }
    return result;
}
