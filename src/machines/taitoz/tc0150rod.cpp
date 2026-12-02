#include <cstdint>
#include "machines/taitoz/tc0150rod.h"

namespace vp::taitoz {

static constexpr int X_OFFS = 0xa7; // increasing this shifts the road right

bool TC0150ROD::build_line(int y, const RoadParams& p, uint16_t* out, int sw) const
{
    uint16_t roada_line[512], roadb_line[512];
    const uint16_t road_ctrl = control();
    const int road_A_address = p.y_offs * 4 + ((road_ctrl & 0x0300) << 2);
    const int road_B_address = p.y_offs * 4 + ((road_ctrl & 0x0c00) << 0);
    const int ia = (road_A_address + y * 4) & 0xfff;
    const int ib = (road_B_address + y * 4) & 0xfff;
    const int type = p.type;

    for (int i = 0; i < sw; ++i) { roada_line[i] = 0x8000; roadb_line[i] = 0x8000; }

    int priorities[6] = {1, 1, 2, 3, 3, 4};
    const uint16_t roada_clipr = ram.w(ia), roada_clipl = ram.w(ia + 1), roada_bodyctrl = ram.w(ia + 2);
    const uint16_t roadb_clipr = ram.w(ib), roadb_clipl = ram.w(ib + 1), roadb_bodyctrl = ram.w(ib + 2);

    if (roada_bodyctrl & 0x2000) priorities[2] += 2;
    if (roadb_bodyctrl & 0x2000) priorities[2] += 1;
    if (roada_clipl & 0x2000) priorities[3] -= 1;
    if (roadb_clipl & 0x2000) priorities[3] -= 2;
    if (roada_clipr & 0x2000) priorities[4] -= 1;
    if (roadb_clipr & 0x2000) priorities[4] -= 2;
    if (priorities[4] == 0) priorities[4]++;

    bool line_needs_drawing = false;

    auto pixel_at = [&](int tile, int x_index) -> int {
        const uint16_t g = gfx_word(uint32_t(tile << 8) + uint32_t(x_index >> 3));
        return ((g >> (7 - (x_index % 8) + 8)) & 1) * 2 + ((g >> (7 - (x_index % 8))) & 1);
    };

    // ------------------------------ ROAD A ------------------------------
    {
        const int palroffs = (roada_clipr & 0x1000) >> 11;
        const int palloffs = (roada_clipl & 0x1000) >> 11;
        const int xoffset = roada_bodyctrl & 0x7ff;
        const int paloffs = (roada_bodyctrl & 0x1800) >> 11;
        const int colbank = (ram.w(ia + 3) & 0xf000) >> 10;
        const int tile = ram.w(ia + 3) & 0x3ff;
        int right_over = 0, left_over = 0;

        const int road_center = 0x5ff - ((-xoffset + X_OFFS) & 0x7ff);
        int left_edge = road_center - (roada_clipl & 0x3ff);
        int right_edge = road_center + 1 + (roada_clipr & 0x3ff);
        if (roada_clipl || roada_clipr) line_needs_drawing = true;

        int begin = left_edge + 1;
        if (begin < 0) begin = 0;
        int end = right_edge;
        if (end > sw) end = sw;
        if (right_edge < 0) { right_over = -right_edge; right_edge = 0; }
        if (left_edge >= sw) { left_over = left_edge - sw + 1; left_edge = sw - 1; }
        const bool background_only = road_center > (sw - 2 + 1024 / 2);

        // body
        int color = ((p.palette_offs + colbank + paloffs) << 4) + (type ? 1 : 4);
        int pri = priorities[2] << 12;
        int x_index = (-xoffset + X_OFFS + begin) & 0x7ff;
        uint16_t* ra = roada_line + sw - 1 - begin;
        if (line_needs_drawing && begin < end) {
            for (int i = begin; i < end; ++i) {
                if (tile) {
                    int pixel = pixel_at(tile, x_index);
                    if (pixel || !p.road_trans) {
                        if (type) pixel = (pixel - 1) & 3;
                        *ra-- = uint16_t((color + pixel) | pri);
                    } else {
                        *ra-- = 0xf000;
                    }
                } else {
                    ra--;
                }
                x_index = (x_index + 1) & 0x7ff;
            }
        }

        // left edge
        color = ((p.palette_offs + colbank + palloffs) << 4) + (type ? 1 : 4);
        pri = priorities[0] << 12;
        if (background_only) {
            if (roada_clipl & 0x8000)
                for (int i = 0; i < sw; ++i) roada_line[i] = uint16_t(color + (type ? 3 : 0));
        } else if (left_edge >= 0 && left_edge < sw) {
            x_index = (1024 / 2 - 1 - left_over) & 0x7ff;
            ra = roada_line + sw - 1 - left_edge;
            if (line_needs_drawing) {
                for (int i = left_edge; i >= 0; --i) {
                    int pixel = pixel_at(tile, x_index);
                    const int pixpri = pixel == 0 ? 0 : pri;
                    if (pixel == 0 && !(roada_clipl & 0x8000)) {
                        ra++;
                    } else {
                        if (type) pixel = (pixel - 1) & 3;
                        *ra++ = uint16_t((color + pixel) | pixpri);
                    }
                    x_index = (x_index - 1) & 0x7ff;
                }
            }
        }

        // right edge
        color = ((p.palette_offs + colbank + palroffs) << 4) + (type ? 1 : 4);
        pri = priorities[1] << 12;
        if (right_edge < sw && right_edge >= 0) {
            x_index = (1024 / 2 + right_over) & 0x7ff;
            ra = roada_line + sw - 1 - right_edge;
            if (line_needs_drawing) {
                for (int i = right_edge; i < sw; ++i) {
                    int pixel = pixel_at(tile, x_index);
                    const int pixpri = pixel == 0 ? 0 : pri;
                    if (pixel == 0 && !(roada_clipr & 0x8000)) {
                        ra--;
                    } else {
                        if (type) pixel = (pixel - 1) & 3;
                        *ra-- = uint16_t((color + pixel) | pixpri);
                    }
                    x_index = (x_index + 1) & 0x7ff;
                }
            }
        }
    }

    // ------------------------------ ROAD B ------------------------------
    {
        const int palroffs = (roadb_clipr & 0x1000) >> 11;
        const int palloffs = (roadb_clipl & 0x1000) >> 11;
        const int xoffset = roadb_bodyctrl & 0x7ff;
        const int paloffs = (roadb_bodyctrl & 0x1800) >> 11;
        const int colbank = (ram.w(ib + 3) & 0xf000) >> 10;
        const int tile = ram.w(ib + 3) & 0x3ff;
        int right_over = 0, left_over = 0;

        const int road_center = 0x5ff - ((-xoffset + X_OFFS) & 0x7ff);
        int left_edge = road_center - (roadb_clipl & 0x3ff);
        int right_edge = road_center + 1 + (roadb_clipr & 0x3ff);
        bool draw_top_road_line = false;
        if ((roadb_clipl || roadb_clipr) && ((road_ctrl & 0x800) || type == 2)) {
            draw_top_road_line = true;
            line_needs_drawing = true;
        }

        int begin = left_edge + 1;
        if (begin < 0) begin = 0;
        int end = right_edge;
        if (end > sw) end = sw;
        if (right_edge < 0) { right_over = -right_edge; right_edge = 0; }
        if (left_edge >= sw) { left_over = left_edge - sw + 1; left_edge = sw - 1; }
        const bool background_only = road_center > (sw - 2 + 1024 / 2);

        int color = ((p.palette_offs + colbank + paloffs) << 4) + (type ? 1 : 4);
        int pri = priorities[5] << 12;
        int x_index = (-xoffset + X_OFFS + begin) & 0x7ff;
        if (x_index > 0x3ff) { // second half of gfx contains the road body line
            uint16_t* rb = roadb_line + sw - 1 - begin;
            if (draw_top_road_line && tile && begin < end) {
                for (int i = begin; i < end; ++i) {
                    int pixel = pixel_at(tile, x_index);
                    if (pixel || !p.road_trans) {
                        if (type) pixel = (pixel - 1) & 3;
                        *rb-- = uint16_t((color + pixel) | pri);
                    } else {
                        *rb-- = 0xf000;
                    }
                    x_index = (x_index + 1) & 0x7ff;
                }
            }
        }

        color = ((p.palette_offs + colbank + palloffs) << 4) + (type ? 1 : 4);
        pri = priorities[3] << 12;
        if (background_only) {
            if ((roadb_clipl & 0x8000) && draw_top_road_line)
                for (int i = 0; i < sw; ++i) roadb_line[i] = uint16_t(color + (type ? 3 : 0));
        } else if (left_edge >= 0 && left_edge < sw) {
            x_index = (1024 / 2 - 1 - left_over) & 0x7ff;
            uint16_t* rb = roadb_line + sw - 1 - left_edge;
            if (draw_top_road_line) {
                for (int i = left_edge; i >= 0; --i) {
                    int pixel = pixel_at(tile, x_index);
                    const int pixpri = pixel == 0 ? 0 : pri;
                    if (pixel == 0 && !(roadb_clipl & 0x8000)) {
                        rb++;
                    } else {
                        if (type) pixel = (pixel - 1) & 3;
                        *rb++ = uint16_t((color + pixel) | pixpri);
                    }
                    x_index--;
                    if (x_index < 0) break;
                }
            }
        }

        color = ((p.palette_offs + colbank + palroffs) << 4) + (type ? 1 : 4);
        pri = priorities[4] << 12;
        if (right_edge < sw && right_edge >= 0) {
            x_index = (1024 / 2 + right_over) & 0x7ff;
            uint16_t* rb = roadb_line + sw - 1 - right_edge;
            if (draw_top_road_line) {
                for (int i = right_edge; i < sw; ++i) {
                    int pixel = pixel_at(tile, x_index);
                    const int pixpri = pixel == 0 ? 0 : pri;
                    if (pixel == 0 && !(roadb_clipr & 0x8000)) {
                        rb--;
                    } else {
                        if (type) pixel = (pixel - 1) & 3;
                        *rb-- = uint16_t((color + pixel) | pixpri);
                    }
                    x_index++;
                    if (x_index > 0x3ff) break;
                }
            }
        }
    }

    if (!line_needs_drawing) return false;

    // combine the two lines by pixel priority
    for (int i = 0; i < sw; ++i) {
        uint16_t v;
        if (roada_line[i] == 0x8000) v = roadb_line[i] & 0x8fff;
        else if (roadb_line[i] == 0x8000) v = roada_line[i] & 0x8fff;
        else if ((roadb_line[i] & 0x7000) > (roada_line[i] & 0x7000)) v = roadb_line[i] & 0x8fff;
        else v = roada_line[i] & 0x8fff;
        out[i] = v;
    }
    return true;
}

void TC0150ROD::line_gfx(int y, const RoadParams& p, int& ga, int& gb) const
{
    const uint16_t road_ctrl = control();
    const int ia = (p.y_offs * 4 + ((road_ctrl & 0x0300) << 2) + y * 4) & 0xfff;
    const int ib = (p.y_offs * 4 + ((road_ctrl & 0x0c00) << 0) + y * 4) & 0xfff;
    ga = (ram.w(ia) || ram.w(ia + 1)) ? (ram.w(ia + 3) & 0x3ff) : -1;
    gb = ((ram.w(ib) || ram.w(ib + 1)) && ((road_ctrl & 0x800) || p.type == 2)) ? (ram.w(ib + 3) & 0x3ff) : -1;
}

void TC0150ROD::line_widths(int y, const RoadParams& p, float& wa, float& wb) const
{
    const uint16_t road_ctrl = control();
    const int ia = (p.y_offs * 4 + ((road_ctrl & 0x0300) << 2) + y * 4) & 0xfff;
    const int ib = (p.y_offs * 4 + ((road_ctrl & 0x0c00) << 0) + y * 4) & 0xfff;
    const uint16_t ar = ram.w(ia), al = ram.w(ia + 1);
    const uint16_t br = ram.w(ib), bl = ram.w(ib + 1);
    wa = (ar || al) ? float((al & 0x3ff) + (ar & 0x3ff) + 1) : 0.0f;
    wb = ((br || bl) && ((road_ctrl & 0x800) || p.type == 2)) ? float((bl & 0x3ff) + (br & 0x3ff) + 1) : 0.0f;
}

bool TC0150ROD::line_span(int y, const RoadParams& p, int sw, float& left, float& right) const
{
    const uint16_t road_ctrl = control();
    const int ia = (p.y_offs * 4 + ((road_ctrl & 0x0300) << 2) + y * 4) & 0xfff;
    const int ib = (p.y_offs * 4 + ((road_ctrl & 0x0c00) << 0) + y * 4) & 0xfff;
    int i = ia;
    if (!(ram.w(ia) || ram.w(ia + 1))) {
        if (!((ram.w(ib) || ram.w(ib + 1)) && ((road_ctrl & 0x800) || p.type == 2))) return false;
        i = ib;
    }
    const uint16_t clipr = ram.w(i), clipl = ram.w(i + 1), body = ram.w(i + 2);
    const int road_center = 0x5ff - ((-(body & 0x7ff) + X_OFFS) & 0x7ff);
    const int left_edge = road_center - (clipl & 0x3ff);
    const int right_edge = road_center + 1 + (clipr & 0x3ff);
    // the line is built mirrored: internal x maps to screen sw - 1 - x
    left = float(sw - right_edge);
    right = float(sw - 2 - left_edge);
    return right > left;
}

} // namespace vp::taitoz
