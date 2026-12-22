#include <lib/png.h>

#define PNG_MAX_FILE_SIZE (16u * 1024u * 1024u)
#define PNG_MAX_WIDTH 1920u
#define PNG_MAX_HEIGHT 1080u
#define PNG_MAX_ROW_BYTES (PNG_MAX_WIDTH * 4u)
#define DEFLATE_WINDOW_SIZE 32768u

typedef struct {
    PngReadAt read_at;
    void *context;
    unsigned int file_size;
} PngSource;

typedef struct {
    unsigned short symbol[288];
    unsigned short count[16];
} Huffman;

typedef struct {
    PngSource *source;
    unsigned int offset;
    unsigned int remaining;
    unsigned int chunk_crc;
    unsigned int chunk_length;
    unsigned int pending_length;
    unsigned char pending_type[4];
    unsigned int pending_header_offset;
    unsigned char cache[512];
    unsigned int cache_length;
    unsigned int cache_position;
    int ended;
} IdatStream;

typedef struct {
    IdatStream *stream;
    unsigned int bits;
    unsigned int bit_count;
    int failed;
} BitReader;

typedef struct {
    unsigned int width;
    unsigned int height;
    unsigned int channels;
    unsigned int row_bytes;
    unsigned int produced;
    unsigned int expected;
    unsigned int row_position;
    unsigned int row_index;
    unsigned char *previous;
    unsigned char *current;
    unsigned char *window;
    unsigned int window_position;
    unsigned int adler_a;
    unsigned int adler_b;
    unsigned char color_type;
    PngRowVisitor visit_row;
    void *visit_context;
    int failed;
} Decoder;

static unsigned char decoder_line_a[PNG_MAX_ROW_BYTES];
static unsigned char decoder_line_b[PNG_MAX_ROW_BYTES];
static unsigned char decoder_window[DEFLATE_WINDOW_SIZE];

static int source_read(PngSource *source, unsigned int offset, unsigned char *buffer,
                       unsigned int length) {
    if (offset > source->file_size || length > source->file_size - offset) return 0;
    return source->read_at(source->context, offset, buffer, length) == 0;
}

static unsigned int crc_update(unsigned int crc, const unsigned char *data, unsigned int length) {
    for (unsigned int i = 0; i < length; i++) {
        crc ^= data[i];
        for (unsigned int bit = 0; bit < 8; bit++) {
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
        }
    }
    return crc;
}

static unsigned int read_be32(const unsigned char *p) {
    return ((unsigned int)p[0] << 24) | ((unsigned int)p[1] << 16) |
           ((unsigned int)p[2] << 8) | p[3];
}

static int check_chunk_crc(PngSource *source, unsigned int data_offset, unsigned int length,
                           const unsigned char type[4]) {
    unsigned char buffer[256];
    unsigned int crc = crc_update(0xFFFFFFFFu, type, 4);
    unsigned int offset = data_offset;
    unsigned int remaining = length;
    while (remaining) {
        unsigned int amount = remaining > sizeof(buffer) ? sizeof(buffer) : remaining;
        if (!source_read(source, offset, buffer, amount)) return 0;
        crc = crc_update(crc, buffer, amount);
        offset += amount;
        remaining -= amount;
    }
    unsigned char expected[4];
    if (!source_read(source, offset, expected, sizeof(expected))) return 0;
    return (crc ^ 0xFFFFFFFFu) == read_be32(expected);
}

static int read_chunk_header(PngSource *source, unsigned int offset, unsigned int *length,
                             unsigned char type[4], unsigned int *data_offset) {
    unsigned char header[8];
    if (offset > source->file_size || source->file_size - offset < sizeof(header) ||
        !source_read(source, offset, header, sizeof(header))) {
        return 0;
    }
    *length = read_be32(header);
    if (source->file_size - offset < 12u || *length > source->file_size - offset - 12u)
        return 0;
    for (unsigned int i = 0; i < 4; i++) type[i] = header[4 + i];
    *data_offset = offset + 8;
    return 1;
}

static int stream_start_chunk(IdatStream *stream, unsigned int header_offset,
                              unsigned int length, const unsigned char type[4]) {
    stream->chunk_length = length;
    stream->remaining = length;
    stream->offset = header_offset + 8;
    stream->chunk_crc = crc_update(0xFFFFFFFFu, type, 4);
    return 1;
}

static int stream_advance_idat(IdatStream *stream) {
    unsigned char crc_bytes[4];
    unsigned int crc_offset = stream->offset;
    if (!source_read(stream->source, crc_offset, crc_bytes, sizeof(crc_bytes)) ||
        (stream->chunk_crc ^ 0xFFFFFFFFu) != read_be32(crc_bytes)) {
        return 0;
    }
    unsigned int next_header = crc_offset + 4;
    unsigned int next_length, next_data;
    unsigned char next_type[4];
    if (!read_chunk_header(stream->source, next_header, &next_length, next_type, &next_data))
        return 0;
    if (next_type[0] == 'I' && next_type[1] == 'D' && next_type[2] == 'A' &&
        next_type[3] == 'T') {
        stream_start_chunk(stream, next_header, next_length, next_type);
        return 1;
    }
    stream->pending_length = next_length;
    stream->pending_header_offset = next_header;
    for (unsigned int i = 0; i < 4; i++) stream->pending_type[i] = next_type[i];
    stream->ended = 1;
    return 1;
}

static int idat_read_byte(IdatStream *stream, unsigned char *value) {
    if (stream->cache_position == stream->cache_length) {
        stream->cache_position = 0;
        stream->cache_length = 0;
        if (stream->ended) return 0;
        if (!stream->remaining && !stream_advance_idat(stream)) return 0;
        if (stream->ended) return 0;
        unsigned int amount = stream->remaining > sizeof(stream->cache)
                                  ? sizeof(stream->cache)
                                  : stream->remaining;
        if (!amount || !source_read(stream->source, stream->offset, stream->cache, amount))
            return 0;
        stream->chunk_crc = crc_update(stream->chunk_crc, stream->cache, amount);
        stream->offset += amount;
        stream->remaining -= amount;
        stream->cache_length = amount;
    }
    *value = stream->cache[stream->cache_position++];
    return 1;
}

static int stream_finish(IdatStream *stream) {
    if (stream->remaining || stream->cache_position != stream->cache_length) return 0;
    if (!stream->ended && !stream_advance_idat(stream)) return 0;
    while (stream->ended) {
        unsigned int data_offset = stream->pending_header_offset + 8;
        if (stream->pending_type[0] == 'I' && stream->pending_type[1] == 'E' &&
            stream->pending_type[2] == 'N' && stream->pending_type[3] == 'D') {
            return stream->pending_length == 0 &&
                   check_chunk_crc(stream->source, data_offset, 0, stream->pending_type) &&
                   data_offset + 4 == stream->source->file_size;
        }
        if ((stream->pending_type[0] & 0x20u) == 0 ||
            !check_chunk_crc(stream->source, data_offset, stream->pending_length,
                             stream->pending_type)) {
            return 0;
        }
        unsigned int next_header = data_offset + stream->pending_length + 4;
        stream->ended = 0;
        if (!read_chunk_header(stream->source, next_header, &stream->pending_length,
                               stream->pending_type, &stream->offset)) {
            return 0;
        }
        stream->pending_header_offset = next_header;
        stream->ended = 1;
    }
    return 0;
}

static int get_byte(BitReader *reader, unsigned char *value) {
    return idat_read_byte(reader->stream, value);
}

static unsigned int get_bits(BitReader *reader, unsigned int count) {
    unsigned int value = 0;
    if (count > 24) {
        reader->failed = 1;
        return 0;
    }
    while (reader->bit_count < count) {
        unsigned char byte;
        if (!get_byte(reader, &byte)) {
            reader->failed = 1;
            return 0;
        }
        reader->bits |= (unsigned int)byte << reader->bit_count;
        reader->bit_count += 8;
    }
    value = reader->bits & ((1u << count) - 1u);
    reader->bits >>= count;
    reader->bit_count -= count;
    return value;
}

static void align_byte(BitReader *reader) {
    unsigned int discard = reader->bit_count & 7u;
    reader->bits >>= discard;
    reader->bit_count -= discard;
}

static int huffman_build(Huffman *tree, const unsigned char *lengths, unsigned int symbols) {
    unsigned short offsets[16];
    for (unsigned int i = 0; i < 16; i++) tree->count[i] = 0;
    for (unsigned int i = 0; i < symbols; i++) {
        if (lengths[i] > 15) return 0;
        tree->count[lengths[i]]++;
    }

    int left = 1;
    for (unsigned int len = 1; len <= 15; len++) {
        left <<= 1;
        left -= tree->count[len];
        if (left < 0) return 0;
    }
    if (tree->count[0] == symbols) return 0;

    offsets[1] = 0;
    for (unsigned int len = 1; len < 15; len++) {
        offsets[len + 1] = offsets[len] + tree->count[len];
    }
    for (unsigned int symbol = 0; symbol < symbols; symbol++) {
        if (lengths[symbol]) tree->symbol[offsets[lengths[symbol]]++] = (unsigned short)symbol;
    }
    return 1;
}

static int huffman_decode(BitReader *reader, const Huffman *tree, unsigned int *symbol) {
    unsigned int code = 0, first = 0, index = 0;
    for (unsigned int len = 1; len <= 15; len++) {
        code |= get_bits(reader, 1);
        if (reader->failed) return 0;
        unsigned int count = tree->count[len];
        if (code >= first && code - first < count) {
            *symbol = tree->symbol[index + code - first];
            return 1;
        }
        index += count;
        first = (first + count) << 1;
        code <<= 1;
    }
    return 0;
}

static int decoder_emit(Decoder *decoder, unsigned char value) {
    if (decoder->produced >= decoder->expected || decoder->failed) return 0;
    decoder->window[decoder->window_position] = value;
    decoder->window_position = (decoder->window_position + 1u) & (DEFLATE_WINDOW_SIZE - 1u);
    decoder->adler_a += value;
    if (decoder->adler_a >= 65521u) decoder->adler_a -= 65521u;
    decoder->adler_b += decoder->adler_a;
    if (decoder->adler_b >= 65521u) decoder->adler_b -= 65521u;

    decoder->current[decoder->row_position++] = value;
    decoder->produced++;
    if (decoder->row_position == decoder->row_bytes + 1u) {
        unsigned char filter = decoder->current[0];
        unsigned char *row = decoder->current + 1;
        unsigned char *prev = decoder->previous + 1;
        if (filter > 4) return 0;
        for (unsigned int i = 0; i < decoder->row_bytes; i++) {
            unsigned int left = i >= decoder->channels ? row[i - decoder->channels] : 0;
            unsigned int up = decoder->row_index ? prev[i] : 0;
            unsigned int upper_left =
                decoder->row_index && i >= decoder->channels ? prev[i - decoder->channels] : 0;
            unsigned int predictor = 0;
            if (filter == 1) predictor = left;
            else if (filter == 2) predictor = up;
            else if (filter == 3) predictor = (left + up) >> 1;
            else if (filter == 4) {
                int p = (int)left + (int)up - (int)upper_left;
                int pa = p - (int)left;
                int pb = p - (int)up;
                int pc = p - (int)upper_left;
                if (pa < 0) pa = -pa;
                if (pb < 0) pb = -pb;
                if (pc < 0) pc = -pc;
                predictor = pa <= pb && pa <= pc ? left : pb <= pc ? up : upper_left;
            }
            row[i] = (unsigned char)(row[i] + predictor);
        }
        if (!decoder->visit_row(decoder->row_index, decoder->width, decoder->height,
                                decoder->color_type, row, decoder->visit_context)) {
            return 0;
        }
        unsigned char *swap = decoder->previous;
        decoder->previous = decoder->current;
        decoder->current = swap;
        decoder->row_index++;
        decoder->row_position = 0;
    }
    return 1;
}

static int build_fixed_trees(Huffman *lit, Huffman *dist) {
    unsigned char lengths[288];
    unsigned char distances[32];
    for (unsigned int i = 0; i <= 143; i++) lengths[i] = 8;
    for (unsigned int i = 144; i <= 255; i++) lengths[i] = 9;
    for (unsigned int i = 256; i <= 279; i++) lengths[i] = 7;
    for (unsigned int i = 280; i < 288; i++) lengths[i] = 8;
    for (unsigned int i = 0; i < 32; i++) distances[i] = 5;
    return huffman_build(lit, lengths, 288) && huffman_build(dist, distances, 32);
}

static int build_dynamic_trees(BitReader *reader, Huffman *lit, Huffman *dist) {
    static const unsigned char order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13,
                                             2, 14, 1, 15};
    unsigned int literal_count = get_bits(reader, 5) + 257u;
    unsigned int distance_count = get_bits(reader, 5) + 1u;
    unsigned int code_count = get_bits(reader, 4) + 4u;
    unsigned char code_lengths[19] = {0};
    unsigned char lengths[318];
    Huffman code_tree;
    if (reader->failed || literal_count > 286 || distance_count > 32) return 0;
    for (unsigned int i = 0; i < code_count; i++) code_lengths[order[i]] = (unsigned char)get_bits(reader, 3);
    if (reader->failed || !huffman_build(&code_tree, code_lengths, 19)) return 0;

    unsigned int total = literal_count + distance_count;
    unsigned int at = 0;
    while (at < total) {
        unsigned int symbol;
        if (!huffman_decode(reader, &code_tree, &symbol)) return 0;
        if (symbol < 16) {
            lengths[at++] = (unsigned char)symbol;
        } else if (symbol == 16) {
            if (!at) return 0;
            unsigned int repeat = get_bits(reader, 2) + 3u;
            if (at + repeat > total) return 0;
            unsigned char previous = lengths[at - 1];
            while (repeat--) lengths[at++] = previous;
        } else if (symbol == 17) {
            unsigned int repeat = get_bits(reader, 3) + 3u;
            if (at + repeat > total) return 0;
            while (repeat--) lengths[at++] = 0;
        } else if (symbol == 18) {
            unsigned int repeat = get_bits(reader, 7) + 11u;
            if (at + repeat > total) return 0;
            while (repeat--) lengths[at++] = 0;
        } else {
            return 0;
        }
        if (reader->failed) return 0;
    }
    if (!lengths[256] || !huffman_build(lit, lengths, literal_count) ||
        !huffman_build(dist, lengths + literal_count, distance_count)) {
        return 0;
    }
    return 1;
}

static int inflate_data(BitReader *reader, Decoder *decoder) {
    static const unsigned short length_base[29] = {
        3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27,
        31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
    static const unsigned char length_extra[29] = {
        0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
    static const unsigned short distance_base[30] = {
        1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129,
        193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
    static const unsigned char distance_extra[30] = {
        0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12,
        13, 13};
    int final_block = 0;
    while (!final_block) {
        final_block = (int)get_bits(reader, 1);
        unsigned int block_type = get_bits(reader, 2);
        if (reader->failed || block_type == 3) return 0;
        if (block_type == 0) {
            align_byte(reader);
            unsigned int length = get_bits(reader, 16);
            unsigned int complement = get_bits(reader, 16);
            if (reader->failed || (length ^ 0xFFFFu) != complement) return 0;
            while (length--) {
                unsigned char value;
                if (!get_byte(reader, &value) || !decoder_emit(decoder, value)) return 0;
            }
            continue;
        }

        Huffman literal_tree, distance_tree;
        if (block_type == 1) {
            if (!build_fixed_trees(&literal_tree, &distance_tree)) return 0;
        } else if (!build_dynamic_trees(reader, &literal_tree, &distance_tree)) {
            return 0;
        }

        for (;;) {
            unsigned int symbol;
            if (!huffman_decode(reader, &literal_tree, &symbol)) return 0;
            if (symbol < 256) {
                if (!decoder_emit(decoder, (unsigned char)symbol)) return 0;
            } else if (symbol == 256) {
                break;
            } else {
                if (symbol < 257 || symbol > 285) return 0;
                unsigned int length_index = symbol - 257;
                unsigned int length =
                    length_base[length_index] + get_bits(reader, length_extra[length_index]);
                unsigned int distance_symbol;
                if (reader->failed || !huffman_decode(reader, &distance_tree, &distance_symbol) ||
                    distance_symbol > 29) {
                    return 0;
                }
                unsigned int distance = distance_base[distance_symbol] +
                                        get_bits(reader, distance_extra[distance_symbol]);
                if (reader->failed || distance > decoder->produced || distance > DEFLATE_WINDOW_SIZE) {
                    return 0;
                }
                while (length--) {
                    unsigned int source = (decoder->window_position + DEFLATE_WINDOW_SIZE - distance) &
                                          (DEFLATE_WINDOW_SIZE - 1u);
                    if (!decoder_emit(decoder, decoder->window[source])) return 0;
                }
            }
            if (reader->failed) return 0;
        }
    }
    align_byte(reader);
    return !reader->failed;
}

static int skip_pre_idat_chunk(PngSource *source, unsigned int length, const unsigned char type[4],
                               unsigned int data_offset) {
    if (!check_chunk_crc(source, data_offset, length, type)) return 0;
    return 1;
}

int png_decode(PngReadAt read_at, void *read_context, unsigned int file_size,
               PngRowVisitor visit_row, void *visit_context, unsigned int *width,
               unsigned int *height) {
    static const unsigned char signature[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    PngSource source = {read_at, read_context, file_size};
    if (!read_at || !visit_row || file_size < 33 || file_size > PNG_MAX_FILE_SIZE) return -1;
    unsigned char buffer[256];
    if (!source_read(&source, 0, buffer, sizeof(signature))) return -1;
    for (unsigned int i = 0; i < sizeof(signature); i++) {
        if (buffer[i] != signature[i]) return -1;
    }

    unsigned int offset = 8, image_width = 0, image_height = 0;
    unsigned char color_type = 0;
    int have_header = 0;
    IdatStream stream = {0};
    for (;;) {
        unsigned int length, data_offset;
        unsigned char type[4];
        unsigned int header_offset = offset;
        if (!read_chunk_header(&source, offset, &length, type, &data_offset)) return -1;
        offset = data_offset + length + 4u;
        if (!have_header) {
            if (type[0] != 'I' || type[1] != 'H' || type[2] != 'D' || type[3] != 'R' ||
                length != 13) {
                return -1;
            }
            unsigned char header[13];
            if (!source_read(&source, data_offset, header, sizeof(header)) ||
                !check_chunk_crc(&source, data_offset, length, type)) {
                return -1;
            }
            image_width = read_be32(header);
            image_height = read_be32(header + 4);
            color_type = header[9];
            if (!image_width || !image_height || image_width > PNG_MAX_WIDTH ||
                image_height > PNG_MAX_HEIGHT || header[8] != 8 ||
                (color_type != 2 && color_type != 6) || header[10] || header[11] || header[12]) {
                return -1;
            }
            have_header = 1;
            continue;
        }
        if (type[0] == 'I' && type[1] == 'D' && type[2] == 'A' && type[3] == 'T') {
            stream.source = &source;
            stream_start_chunk(&stream, header_offset, length, type);
            break;
        }
        if (type[0] == 'I' && type[1] == 'E' && type[2] == 'N' && type[3] == 'D') return -1;
        int is_palette = type[0] == 'P' && type[1] == 'L' && type[2] == 'T' && type[3] == 'E';
        if ((!is_palette && (type[0] & 0x20u) == 0) ||
            (is_palette && (length > 768u || length % 3u != 0)) ||
            !skip_pre_idat_chunk(&source, length, type, data_offset))
            return -1;
    }

    Decoder decoder = {0};
    decoder.width = image_width;
    decoder.height = image_height;
    decoder.channels = color_type == 6 ? 4u : 3u;
    decoder.row_bytes = image_width * decoder.channels;
    decoder.expected = (decoder.row_bytes + 1u) * image_height;
    decoder.adler_a = 1;
    decoder.previous = decoder_line_a;
    decoder.current = decoder_line_b;
    decoder.window = decoder_window;
    for (unsigned int i = 0; i < PNG_MAX_ROW_BYTES; i++) {
        decoder.previous[i] = 0;
        decoder.current[i] = 0;
    }
    decoder.color_type = color_type;
    decoder.visit_row = visit_row;
    decoder.visit_context = visit_context;

    unsigned char cmf, flg;
    if (!idat_read_byte(&stream, &cmf) || !idat_read_byte(&stream, &flg) ||
        (cmf & 0x0Fu) != 8 || (cmf >> 4) > 7 || (((unsigned int)cmf << 8) | flg) % 31u ||
        (flg & 0x20u)) {
        return -1;
    }
    BitReader reader = {&stream, 0, 0, 0};
    if (!inflate_data(&reader, &decoder) || decoder.produced != decoder.expected ||
        decoder.row_index != image_height || decoder.row_position != 0) {
        return -1;
    }
    unsigned char adler[4];
    for (unsigned int i = 0; i < 4; i++) {
        if (!idat_read_byte(&stream, &adler[i])) return -1;
    }
    unsigned int expected_adler = ((decoder.adler_b & 0xFFFFu) << 16) | decoder.adler_a;
    if (read_be32(adler) != expected_adler || !stream_finish(&stream)) return -1;
    if (width) *width = image_width;
    if (height) *height = image_height;
    return 0;
}
