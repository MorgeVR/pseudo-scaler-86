#include <string>
#include "video/image.h"

#include <cstdio>
#include "miniz.h"

namespace vp {

bool write_png(const std::string& path, const Image& img)
{
    size_t len = 0;
    void* png = tdefl_write_image_to_png_file_in_memory_ex(img.px.data(), img.w, img.h, 4, &len,
                                                           MZ_DEFAULT_LEVEL, MZ_FALSE);
    if (!png) return false;
    FILE* f = std::fopen(path.c_str(), "wb");
    bool ok = f && std::fwrite(png, 1, len, f) == len;
    if (f) std::fclose(f);
    mz_free(png);
    return ok;
}

} // namespace vp
