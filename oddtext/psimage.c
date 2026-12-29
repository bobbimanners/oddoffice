/* Embedded pictures for the native PostScript writer. Send compressed data
 * to standard interpreter filters; do not decompress a raster on the 486. */
#include "oddtext.h"
#include "psimage.h"
#include <ctype.h>
#include <strings.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>

#define IMG_DRAW(tag) NS_DRAW "|" tag
#define IMG_TXT(tag) NS_TXT "|" tag
#define IMG_XLINK(tag) NS_XLINK "|" tag
#define IMG_LIMIT (8u*1024u*1024u)

/* A standalone paragraph with exactly one as-character image can be laid
 * out as a rectangular block. Floating/mixed objects retain placeholders. */
size_t psimage_candidate(Doc *doc, Block *block, size_t *frame)
{
    XmlTree *tree = doc->tree;
    size_t i, node, image = NO_NODE;
    unsigned atom = 0;
    const char *anchor;
    if (!tree || !block->inline_edit || block->table != NO_NODE ||
        block->list != NO_NODE || block->hidden || block->invisible)
        return NO_NODE;
    for (i = 0; i < block->n; i++) {
        unsigned path = path_atom(doc, block->g[i].path);
        if (!path && block->g[i].ch == ' ')
            continue;
        if (!path || doc->paths[path].atom != ATOM_OBJECT || (atom && atom != path))
            return NO_NODE;
        atom = path;
    }
    if (!atom || (node = doc_atom_node(doc, block, atom)) == NO_NODE)
        return NO_NODE;
    if (tree_is(tree, node, IMG_DRAW("frame"))) {
        anchor = xml_attr(&tree->n[node], IMG_TXT("anchor-type"));
        if (anchor && strcmp(anchor, "as-char"))
            return NO_NODE;
        for (i = tree->n[node].first; i != NO_NODE; i = tree->n[i].next) {
            if (tree_is(tree, i, IMG_DRAW("image")) && image == NO_NODE)
                image = i;
            else if (tree->n[i].kind == XN_ELEMENT)
                return NO_NODE;
        }
    } else if (tree_is(tree, node, IMG_DRAW("image")))
        image = node;
    if (image == NO_NODE)
        return NO_NODE;
    *frame = node;
    return image;
}

static uint32_t be32(const unsigned char *p)
{
    return ((uint32_t) p[0] << 24) | ((uint32_t) p[1] << 16) |
        ((uint32_t) p[2] << 8) | (uint32_t) p[3];
}

static unsigned be16(const unsigned char *p)
{
    return ((unsigned) p[0] << 8) | p[1];
}

/* Bound decoded row strings and overall image work on the interpreter. */
static int image_size(uint32_t width, uint32_t height)
{
    return width && height && width <= 8192 && height <= 8192 &&
        width <= 16000000u / height;
}

/* Verify PNG chunk CRCs before forwarding their compressed payload. */
static uint32_t png_crc(const unsigned char *p, size_t len)
{
    uint32_t table[256], crc = 0xffffffffu;
    unsigned i, j;
    for (i = 0; i < 256; i++) {
        uint32_t v = i;
        for (j = 0; j < 8; j++)
            v = (v >> 1) ^ ((v & 1) ? 0xedb88320u : 0);
        table[i] = v;
    }
    while (len--)
        crc = (crc >> 8) ^ table[(crc ^ *p++) & 255];
    return crc ^ 0xffffffffu;
}

/* Support noninterlaced grey/RGB (including alpha) and indexed PNG. Alpha
 * is composited against white in PostScript. tRNS is not yet interpreted. */
static int png_load(const unsigned char *p, size_t len, PsImage *image)
{
    size_t at = 8;
    int header = 0, end = 0, idat = 0, idat_done = 0, type = -1;
    while (at <= len && len - at >= 12) {
        uint32_t n = be32(p + at);
        const unsigned char *tag = p + at + 4, *data = tag + 4;
        if (n > len - at - 12 || png_crc(tag, (size_t) n + 4) != be32(data + n))
            return 0;
        if (memcmp(tag, "IDAT", 4) && idat)
            idat_done = 1;
        if (!memcmp(tag, "IHDR", 4)) {
            uint32_t w, h;
            if (header || at != 8 || n != 13)
                return 0;
            w = be32(data);
            h = be32(data + 4);
            if (!image_size(w, h) || data[10] || data[11] || data[12])
                return 0;
            image->width = (int) w;
            image->height = (int) h;
            image->bits = data[8];
            type = data[9];
            if (type == 0 || type == 3) {
                if (image->bits != 1 && image->bits != 2 && image->bits != 4 && image->bits != 8)
                    return 0;
                image->channels = 1;
            } else if (type == 2 || type == 4 || type == 6) {
                if (image->bits != 8)
                    return 0;
                image->channels = type == 4 ? 2 : type == 6 ? 4 : 3;
                image->alpha = type != 2;
            } else
                return 0;
            header = 1;
        } else if (!header)
            return 0;
        else if (!memcmp(tag, "PLTE", 4)) {
            if (!n || n > 768 || n % 3 || idat || image->palette_count)
                return 0;
            if (type == 3) {
                image->palette_count = (int)(n / 3);
                if (image->palette_count > (1 << image->bits))
                    return 0;
                memcpy(image->palette, data, n);
            }
        } else if (!memcmp(tag, "IDAT", 4)) {
            if (idat_done || n > IMG_LIMIT - image->data.n ||
                (type == 3 && !image->palette_count))
                return 0;
            add(&image->data, (const char *) data, n);
            idat = 1;
        } else if (!memcmp(tag, "IEND", 4)) {
            if (n || !idat || at + 12 != len)
                return 0;
            end = 1;
            break;
        } else if (!memcmp(tag, "tRNS", 4) || !(tag[0] & 32))
            return 0;
        at += (size_t) n + 12;
    }
    if (!end || image->data.n < 6)
        return 0;
    {
        const unsigned char *z = (const unsigned char *) image->data.s;
        if ((z[0] & 15) != 8 || (z[0] >> 4) > 7 ||
            ((unsigned) z[0] * 256 + z[1]) % 31 || (z[1] & 32))
            return 0;
    }
    image->png = 1;
    return 1;
}

/* Parse baseline JPEG dimensions and components. Let DCTDecode perform
 * actual decoding. Progressive/CMYK JPEGs retain a placeholder. */
static int jpeg_load(const unsigned char *p, size_t len, PsImage *image)
{
    size_t at = 2;
    int sof = 0;
    if (len < 4 || p[0] != 0xff || p[1] != 0xd8 ||
        p[len - 2] != 0xff || p[len - 1] != 0xd9)
        return 0;
    while (at < len) {
        unsigned marker, n;
        const unsigned char *data;
        if (p[at++] != 0xff)
            return 0;
        while (at < len && p[at] == 0xff)
            at++;
        if (at >= len)
            return 0;
        marker = p[at++];
        if (marker == 0xda) {
            if (!sof || len - at < 2 || be16(p + at) < 2 || be16(p + at) > len - at)
                return 0;
            add(&image->data, (const char *) p, len);
            return 1;
        }
        if (len - at < 2)
            return 0;
        n = be16(p + at);
        if (n < 2 || n > len - at)
            return 0;
        data = p + at + 2;
        if (marker == 0xc0) {
            unsigned w, h, channels;
            if (sof || n < 8 || data[0] != 8)
                return 0;
            h = be16(data + 1);
            w = be16(data + 3);
            channels = data[5];
            if (!image_size(w, h) || (channels != 1 && channels != 3) || n != 8 + 3*channels)
                return 0;
            image->width = (int) w;
            image->height = (int) h;
            image->channels = (int) channels;
            image->bits = 8;
            sof = 1;
        } else if (marker >= 0xc1 && marker <= 0xcf && marker != 0xc4 && marker != 0xc8 && marker != 0xcc)
            return 0;
        at += n;
    }
    return 0;
}

/* Read and validate one supported embedded picture. Caller owns data only
 * on success; this function always releases the temporary ZIP buffer. */
/* Detect and validate the bounded raster subset used by the printer. */
static int image_parse(const Buf *raw, PsImage *image)
{
    const unsigned char *p = (const unsigned char *) raw->s;
    int ok = 0;
    memset(image, 0, sizeof *image);
    if (raw->n <= IMG_LIMIT) {
        if (raw->n >= 8 && !memcmp(p, "\x89PNG\r\n\x1a\n", 8))
            ok = png_load(p, raw->n, image);
        else
            ok = jpeg_load(p, raw->n, image);
    }
    if (!ok) {
        free(image->data.s);
        memset(image, 0, sizeof *image);
    }
    return ok;
}

/* Strict base64 decoder for a single ODF inline binary-data element.
 * No external references, XML entities beyond the parsed text, or
 * unbounded decoded raster allocation. */
static int base64_value(unsigned char c)
{
    if (c >= 'A' && c <= 'Z')
        return c - 'A';
    if (c >= 'a' && c <= 'z')
        return c - 'a' + 26;
    if (c >= '0' && c <= '9')
        return c - '0' + 52;
    if (c == '+')
        return 62;
    if (c == '/')
        return 63;
    if (c == '=')
        return 64;
    return -1;
}

static int binary_read(XmlTree *tree, size_t image, Buf *raw)
{
    size_t i, j, binary = NO_NODE;
    int n = 0, q[4], finished = 0;
    for (i = tree->n[image].first; i != NO_NODE; i = tree->n[i].next) {
        XmlNode *node = &tree->n[i];
        if (tree_is(tree, i, NS_OFF "|binary-data") && binary == NO_NODE)
            binary = i;
        else if (node->kind != XN_TEXT || !tree_whitespace(tree, node->part, node->start, node->end))
            return 0;
    }
    if (binary == NO_NODE || tree->n[binary].na)
        return 0;
    for (i = tree->n[binary].first; i != NO_NODE; i = tree->n[i].next) {
        XmlNode *node = &tree->n[i];
        if (node->kind != XN_TEXT || node->truncated)
            return 0;
        for (j = 0; node->value[j]; j++) {
            unsigned char c = (unsigned char) node->value[j], bytes[3];
            int v;
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
                continue;
            v = base64_value(c);
            if (finished || v < 0)
                return 0;
            q[n++] = v;
            if (n == 4) {
                size_t count = 3;
                if (q[0] >= 64 || q[1] >= 64)
                    return 0;
                bytes[0] = (unsigned char)((q[0] << 2) | (q[1] >> 4));
                if (q[2] == 64) {
                    if (q[3] != 64 || (q[1]&15))
                        return 0;
                    count = 1;
                } else {
                    bytes[1] = (unsigned char)((q[1] << 4) | (q[2] >> 2));
                    if (q[3] == 64) {
                        if (q[2]&3)
                            return 0;
                        count = 2;
                    } else
                        bytes[2] = (unsigned char)((q[2] << 6) | q[3]);
                }
                if (raw->n + count > IMG_LIMIT)
                    return 0;
                add(raw, (const char *) bytes, count);
                n = 0;
                finished = count < 3;
            }
        }
    }
    return !n && raw->n != 0;
}

int psimage_load_node(Doc *doc, size_t node, PsImage *image)
{
    Buf raw = {0};
    const char *href;
    int ok = 0;
    memset(image, 0, sizeof *image);
    if (!doc->tree || !tree_is(doc->tree, node, IMG_DRAW("image")))
        return 0;
    href = xml_attr(&doc->tree->n[node], IMG_XLINK("href"));
    if (href && *href) {
        /* Do not interpret a mixed external/inline image as a package path. */
        size_t i;
        for (i = doc->tree->n[node].first; i != NO_NODE; i = doc->tree->n[i].next)
            if (doc->tree->n[i].kind == XN_ELEMENT)
                goto done;
        if (!package_picture(doc, href, &raw))
            goto done;
    } else if (!binary_read(doc->tree, node, &raw))
        goto done;
    ok = image_parse(&raw, image);
done:
    free(raw.s);
    return ok;
}

/* JPEG-only pages need Level 2, PNG uses Level 3. Unknown image types
 * pessimistically advertise Level 3 without loading/decompressing them. */
int psimage_level(Doc *doc, size_t node)
{
    const char *name, *mime, *extension;
    if (!doc->tree || !tree_is(doc->tree, node, IMG_DRAW("image")))
        return 2;
    name = xml_attr(&doc->tree->n[node], IMG_XLINK("href"));
    mime = xml_attr(&doc->tree->n[node], IMG_DRAW("mime-type"));
    extension = name ? strrchr(name, '.') : NULL;
    if ((extension && (!strcasecmp(extension, ".jpg") || !strcasecmp(extension, ".jpeg"))) ||
        (!name && mime && !strcmp(mime, "image/jpeg")))
        return 2;
    return 3;
}

/* Read a local regular raster file for insertion/replacement. The smaller
 * inline limit keeps one base64 text node below the native XML text bound
 * and keeps undo/source revisions practical on low-memory hosts. */
int psimage_read_file(const char *path, Buf *raw, PsImage *image)
{
    int fd = open(path, O_RDONLY | O_NONBLOCK), ok = 0;
    struct stat st;
    char buf[4096];
    ssize_t n;
    memset(image, 0, sizeof *image);
    if (fd < 0) {
        err("Cannot open image: %s", strerror(errno));
        return 0;
    }
    if (fstat(fd, &st) < 0 || !S_ISREG(st.st_mode) || st.st_size <= 0 || st.st_size > INLINE_IMAGE_LIMIT) {
        err("Image must be a nonempty regular file up to 512 KiB");
        goto done;
    }
    for (; ;) {
        n = read(fd, buf, sizeof buf);
        if (n < 0 && errno == EINTR)
            continue;
        if (n < 0 || raw->n + (size_t) n > INLINE_IMAGE_LIMIT) {
            err("Cannot read image or image exceeds 512 KiB");
            goto done;
        }
        if (!n)
            break;
        add(raw, buf, (size_t) n);
    }
    if (!image_parse(raw, image)) {
        err("Unsupported or corrupt PNG/JPEG (see README for raster limits)");
        goto done;
    }
    ok = 1;
done:
    close(fd);
    return ok;
}

/* DSC-friendly ASCIIHex avoids binary bytes and long lines in PS files. */
static void hex_data(FILE *out, const unsigned char *p, size_t n)
{
    static const char digits[] = "0123456789abcdef";
    size_t i;
    for (i = 0; i < n; i++) {
        fputc(digits[p[i] >> 4], out);
        fputc(digits[p[i] & 15], out);
        if ((i & 63) == 63)
            fputc('\n', out);
    }
}

/* Emit an image dictionary with the proper predictor and encoding. The
 * alpha-row procedure blends each sample with white, leaving PS Level 3
 * responsible for DEFLATE and predictor decoding. JPEG needs Level 2. */
void psimage_emit(FILE *out, const PsImage *image, double x, double y,
    double width, double height)
{
    int channels = image->channels - image->alpha, i;
    fprintf(out, "%%%%OddtextImage: %d %d\ngsave 16 dict begin\n%.3f %.3f translate %.3f %.3f scale\n",
        image->width, image->height, x, y, width, height);
    if (image->palette_count) {
        fprintf(out, "[/Indexed /DeviceRGB %d <", image->palette_count - 1);
        hex_data(out, image->palette, (size_t) image->palette_count * 3);
        fputs(">] setcolorspace\n", out);
    } else
        fprintf(out, "/Device%s setcolorspace\n", channels == 1 ? "Gray" : "RGB");
    fputs("/RWData currentfile /ASCIIHexDecode filter ", out);
    if (image->png)
        fprintf(out, "<< /Predictor 15 /Colors %d /BitsPerComponent %d /Columns %d >> /FlateDecode filter def\n",
            image->channels, image->bits, image->width);
    else
        fputs("/DCTDecode filter def\n", out);
    if (image->alpha) {
        fprintf(out, "/RWRaw %d string def /RWRow %d string def\n",
            image->width * image->channels, image->width * channels);
        fprintf(out, "/RWRead { RWData RWRaw readstring pop pop\n"
            "0 1 %d { /i exch def /a RWRaw i %d mul %d add get def\n"
            "0 1 %d { /j exch def RWRow i %d mul j add RWRaw i %d mul j add get a mul\n"
            "255 255 a sub mul add 255 idiv put } for } for RWRow } bind def\n",
            image->width - 1, image->channels, channels, channels - 1,
            channels, image->channels);
    }
    fprintf(out, "<< /ImageType 1 /Width %d /Height %d /BitsPerComponent %d /Decode [",
        image->width, image->height, image->bits);
    for (i = 0; i < channels; i++)
        fprintf(out, "0 %d ", image->palette_count ? (1 << image->bits) - 1 : 1);
    fprintf(out, "] /ImageMatrix [%d 0 0 -%d 0 %d] /DataSource %s >> image\n",
        image->width, image->height, image->height, image->alpha ? "{RWRead}" : "RWData");
    hex_data(out, (const unsigned char *) image->data.s, image->data.n);
    fputs(">\nRWData closefile\nend grestore\n", out);
}
