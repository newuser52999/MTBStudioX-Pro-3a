#include "image.hpp"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>

namespace mtb {
namespace {
constexpr long long MAX_PIXELS = 1LL << 30;

void checkSize(long long w, long long h) {
    if (w <= 0 || h <= 0 || w > 65535 || h > 65535 || w * h > MAX_PIXELS) fail("bad image size");
}

std::string ext(const std::string& p) {
    auto i = p.rfind('.');
    std::string e = i == std::string::npos ? "" : p.substr(i + 1);
    for (char& c : e) c = char(std::tolower((unsigned char)c));
    return e;
}

std::vector<uint8_t> readAll(const std::string& path) {
    File f(path, "rb");
    std::vector<uint8_t> d;
    uint8_t buf[1 << 16];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f.f)) > 0) d.insert(d.end(), buf, buf + n);
    return d;
}

uint32_t be32(const uint8_t* p) {
    return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
}

// ---- DEFLATE decoder (RFC 1951) ----
struct Bits {
    const uint8_t* p; size_t n, pos = 0; uint32_t buf = 0; int cnt = 0;
    uint32_t get(int k) {
        while (cnt < k) {
            if (pos >= n) fail("png: truncated data");
            buf |= uint32_t(p[pos++]) << cnt; cnt += 8;
        }
        uint32_t v = buf & ((1u << k) - 1);
        buf >>= k; cnt -= k;
        return v;
    }
};
struct Huff {
    uint16_t count[16]{}, sym[288]{};
    void build(const uint8_t* len, int n) {
        std::memset(count, 0, sizeof count);
        for (int i = 0; i < n; ++i) count[len[i]]++;
        count[0] = 0;
        uint16_t off[16]{};
        for (int i = 1; i < 16; ++i) off[i] = uint16_t(off[i - 1] + count[i - 1]);
        for (int i = 0; i < n; ++i) if (len[i]) sym[off[len[i]]++] = uint16_t(i);
    }
    int decode(Bits& b) const {
        int code = 0, first = 0, index = 0;
        for (int l = 1; l < 16; ++l) {
            code |= int(b.get(1));
            if (code - first < count[l]) return sym[index + code - first];
            index += count[l];
            first = (first + count[l]) << 1;
            code <<= 1;
        }
        fail("png: bad huffman code");
    }
};

void inflate(Bits& b, std::vector<uint8_t>& out, size_t limit) {
    static const int lbase[29] = {3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
    static const int lext[29] = {0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
    static const int dbase[30] = {1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
    static const int dext[30] = {0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};
    bool last = false;
    while (!last) {
        last = b.get(1);
        int type = int(b.get(2));
        if (type == 0) {
            b.buf = 0; b.cnt = 0;
            uint32_t len = b.get(8); len |= b.get(8) << 8;
            b.get(8); b.get(8);
            if (out.size() + len > limit) fail("png: too much data");
            for (uint32_t i = 0; i < len; ++i) out.push_back(uint8_t(b.get(8)));
            continue;
        }
        if (type == 3) fail("png: bad block");
        Huff lit, dist;
        uint8_t len[320]{};
        if (type == 1) {
            for (int i = 0; i < 288; ++i) len[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
            lit.build(len, 288);
            std::memset(len, 5, 30);
            dist.build(len, 30);
        } else {
            int nl = int(b.get(5)) + 257, nd = int(b.get(5)) + 1, nc = int(b.get(4)) + 4;
            if (nl > 286 || nd > 30) fail("png: bad block header");
            static const int order[19] = {16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
            uint8_t cl[19]{};
            for (int i = 0; i < nc; ++i) cl[order[i]] = uint8_t(b.get(3));
            Huff code; code.build(cl, 19);
            for (int i = 0; i < nl + nd;) {
                int s = code.decode(b), rep = 1; uint8_t v = uint8_t(s);
                if (s == 16) { if (!i) fail("png: bad repeat"); v = len[i - 1]; rep = 3 + int(b.get(2)); }
                else if (s == 17) { v = 0; rep = 3 + int(b.get(3)); }
                else if (s == 18) { v = 0; rep = 11 + int(b.get(7)); }
                if (i + rep > nl + nd) fail("png: bad repeat");
                while (rep--) len[i++] = v;
            }
            lit.build(len, nl);
            dist.build(len + nl, nd);
        }
        for (;;) {
            int s = lit.decode(b);
            if (s == 256) break;
            if (s < 256) { if (out.size() >= limit) fail("png: too much data"); out.push_back(uint8_t(s)); continue; }
            s -= 257;
            if (s >= 29) fail("png: bad length");
            size_t l = size_t(lbase[s]) + b.get(lext[s]);
            int d = dist.decode(b);
            if (d >= 30) fail("png: bad distance");
            size_t back = size_t(dbase[d]) + b.get(dext[d]);
            if (back > out.size() || out.size() + l > limit) fail("png: bad back reference");
            for (size_t i = 0; i < l; ++i) out.push_back(out[out.size() - back]);
        }
    }
}

Image loadPng(const std::vector<uint8_t>& d) {
    size_t p = 8;
    int w = 0, h = 0, type = 0, ch = 0;
    std::vector<uint8_t> z, pal;
    while (p + 12 <= d.size()) {
        uint32_t len = be32(&d[p]);
        if (len > d.size() - p - 12) fail("png: bad chunk");
        const uint8_t* c = &d[p + 8];
        if (!std::memcmp(&d[p + 4], "IHDR", 4)) {
            if (len != 13) fail("png: bad header");
            w = int(be32(c)); h = int(be32(c + 4));
            checkSize(w, h);
            type = c[9];
            if (c[8] != 8 || c[12] != 0) fail("png: only 8-bit, non-interlaced files are supported");
            ch = type == 0 ? 1 : type == 2 ? 3 : type == 3 ? 1 : type == 4 ? 2 : type == 6 ? 4 : 0;
            if (!ch) fail("png: unknown colour type");
        } else if (!std::memcmp(&d[p + 4], "PLTE", 4)) pal.assign(c, c + len);
        else if (!std::memcmp(&d[p + 4], "IDAT", 4)) z.insert(z.end(), c, c + len);
        else if (!std::memcmp(&d[p + 4], "IEND", 4)) break;
        p += size_t(len) + 12;
    }
    if (!w || z.size() < 2) fail("png: missing data");
    size_t stride = size_t(w) * ch, need = (stride + 1) * h;
    std::vector<uint8_t> raw; raw.reserve(need);
    Bits b{z.data() + 2, z.size() - 2};
    inflate(b, raw, need);
    if (raw.size() != need) fail("png: wrong data size");
    Image im(w, h);
    std::vector<uint8_t> prev(stride, 0), cur(stride);
    for (int y = 0; y < h; ++y) {
        const uint8_t* src = &raw[y * (stride + 1)];
        int filter = *src++;
        for (size_t i = 0; i < stride; ++i) {
            int a = i >= size_t(ch) ? cur[i - ch] : 0, u = prev[i], c = i >= size_t(ch) ? prev[i - ch] : 0;
            int pred = 0;
            if (filter == 1) pred = a;
            else if (filter == 2) pred = u;
            else if (filter == 3) pred = (a + u) / 2;
            else if (filter == 4) {
                int q = a + u - c, pa = std::abs(q - a), pb = std::abs(q - u), pc = std::abs(q - c);
                pred = pa <= pb && pa <= pc ? a : pb <= pc ? u : c;
            } else if (filter != 0) fail("png: bad filter");
            cur[i] = uint8_t(src[i] + pred);
        }
        uint8_t* o = im.row(y);
        for (int x = 0; x < w; ++x) {
            const uint8_t* s = &cur[size_t(x) * ch];
            for (int k = 0; k < 3; ++k) {
                if (type == 3) {
                    size_t j = size_t(s[0]) * 3 + k;
                    if (j >= pal.size()) fail("png: bad palette index");
                    o[x * 3 + k] = pal[j];
                } else o[x * 3 + k] = ch >= 3 ? s[k] : s[0]; // alpha is dropped
            }
        }
        prev = cur;
    }
    return im;
}

uint32_t crc32(const uint8_t* p, size_t n) {
    static uint32_t t[256];
    static bool ready = [] {
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
        return true;
    }();
    (void)ready;
    uint32_t c = ~0u;
    for (size_t i = 0; i < n; ++i) c = t[(c ^ p[i]) & 255] ^ (c >> 8);
    return ~c;
}
void put32(std::vector<uint8_t>& v, uint32_t x) {
    for (int s = 24; s >= 0; s -= 8) v.push_back(uint8_t(x >> s));
}
void chunk(File& f, const char* name, const std::vector<uint8_t>& data) {
    std::vector<uint8_t> v;
    if (data.size()>0x7fffffffU || data.size()>v.max_size()-12) fail("PNG chunk too large");
    v.reserve(data.size()+12);
    put32(v, uint32_t(data.size()));
    v.insert(v.end(), name, name + 4);
    v.insert(v.end(), data.begin(), data.end());
    put32(v, crc32(v.data() + 4, v.size() - 4));
    f.write(v.data(), v.size());
}
// Stored (uncompressed) deflate: fast and dependency free; files are larger.
void savePng(File& f, const Image& im) {
    f.write("\x89PNG\r\n\x1a\n", 8);
    std::vector<uint8_t> hdr;
    put32(hdr, im.w); put32(hdr, im.h);
    for (int v : {8, 2, 0, 0, 0}) hdr.push_back(uint8_t(v));
    chunk(f, "IHDR", hdr);
    size_t stride = size_t(im.w) * 3;
    std::vector<uint8_t> raw;
    raw.reserve((stride + 1) * im.h);
    for (int y = 0; y < im.h; ++y) { raw.push_back(0); raw.insert(raw.end(), im.row(y), im.row(y) + stride); }
    std::vector<uint8_t> z = {0x78, 0x01};
    for (size_t p = 0; p < raw.size();) {
        size_t n = std::min<size_t>(65535, raw.size() - p);
        z.push_back(p + n == raw.size() ? 1 : 0);
        z.push_back(uint8_t(n)); z.push_back(uint8_t(n >> 8));
        z.push_back(uint8_t(~n)); z.push_back(uint8_t(~n >> 8));
        z.insert(z.end(), raw.begin() + p, raw.begin() + p + n);
        p += n;
    }
    uint32_t a = 1, b = 0;
    for (uint8_t c : raw) { a = (a + c) % 65521; b = (b + a) % 65521; }
    put32(z, b << 16 | a);
    chunk(f, "IDAT", z);
    chunk(f, "IEND", {});
}

int ppmInt(File& f) {
    int c = std::fgetc(f.f);
    while (c != EOF && (std::isspace(c) || c == '#')) {
        if (c == '#') while (c != EOF && c != '\n') c = std::fgetc(f.f);
        c = std::fgetc(f.f);
    }
    long v = 0; bool any = false;
    while (c != EOF && std::isdigit(c)) { v = v * 10 + c - '0'; any = true; if (v > 1000000) fail("ppm: number too big"); c = std::fgetc(f.f); }
    if (!any) fail("ppm: bad header");
    return int(v); // the single whitespace after the number is now consumed
}

int le32(const uint8_t* p) { return int(uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24); }
Image loadBmp(const std::vector<uint8_t>& d) {
    if (d.size() < 54) fail("bmp: too short");
    uint32_t off = uint32_t(le32(&d[10]));
    int w = le32(&d[18]), h = le32(&d[22]), bpp = d[28], comp = le32(&d[30]);
    bool topDown = h < 0;
    long long hh = topDown ? -(long long)h : h;
    checkSize(w, hh);
    if ((bpp != 24 && bpp != 32) || (comp != 0 && !(comp == 3 && bpp == 32))) fail("bmp: only 24/32-bit uncompressed");
    size_t stride = (size_t(w) * bpp / 8 + 3) & ~size_t(3);
    if (off > d.size() || stride * size_t(hh) > d.size() - off) fail("bmp: truncated");
    Image im(w, int(hh));
    for (int y = 0; y < im.h; ++y) {
        const uint8_t* s = &d[off + stride * size_t(topDown ? y : im.h - 1 - y)];
        for (int x = 0; x < w; ++x)
            for (int k = 0; k < 3; ++k) im.row(y)[x * 3 + k] = s[x * (bpp / 8) + 2 - k];
    }
    return im;
}
void saveBmp(File& f, const Image& im) {
    size_t stride = (size_t(im.w) * 3 + 3) & ~size_t(3);
    uint8_t h[54] = {'B', 'M'};
    auto put = [&](int at, uint32_t v) { for (int i = 0; i < 4; ++i) h[at + i] = uint8_t(v >> (8 * i)); };
    put(2, uint32_t(54 + stride * im.h)); put(10, 54); put(14, 40); put(18, im.w); put(22, im.h);
    h[26] = 1; h[28] = 24; put(34, uint32_t(stride * im.h));
    f.write(h, 54);
    std::vector<uint8_t> line(stride, 0);
    for (int y = im.h - 1; y >= 0; --y) {
        for (int x = 0; x < im.w; ++x)
            for (int k = 0; k < 3; ++k) line[x * 3 + k] = im.row(y)[x * 3 + 2 - k];
        f.write(line.data(), stride);
    }
}
} // namespace

PpmReader::PpmReader(const std::string& path) : file(path, "rb") {
    if (std::fgetc(file.f) != 'P' || std::fgetc(file.f) != '6') fail("not a binary PPM (P6)");
    w = ppmInt(file); h = ppmInt(file);
    if (ppmInt(file) != 255) fail("ppm: only 8-bit is supported");
    checkSize(w, h);
}

Image loadImage(const std::string& path) {
    if (path == "-" || ext(path) == "ppm") {
        PpmReader r(path);
        Image im(r.w, r.h);
        for (int y = 0; y < r.h; ++y) r.readRow(im.row(y));
        return im;
    }
    auto d = readAll(path);
    if (d.size() > 8 && !std::memcmp(d.data(), "\x89PNG", 4)) return loadPng(d);
    if (d.size() > 2 && d[0] == 'B' && d[1] == 'M') return loadBmp(d);
    fail("unsupported image (use png, ppm or bmp): " + path);
}

void saveImage(const std::string& path, const Image& im) {
    std::string e = ext(path);
    if (path != "-" && e != "png" && e != "ppm" && e != "bmp") fail("output must end in .png, .ppm or .bmp");
    File f(path, "wb");
    if (e == "png") savePng(f, im);
    else if (e == "bmp") saveBmp(f, im);
    else {
        std::string h = "P6\n" + std::to_string(im.w) + " " + std::to_string(im.h) + "\n255\n";
        f.write(h.data(), h.size());
        f.write(im.px.data(), im.px.size());
    }
}
} // namespace mtb
