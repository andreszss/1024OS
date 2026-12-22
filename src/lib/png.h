#ifndef PNG_H
#define PNG_H

typedef int (*PngReadAt)(void *context, unsigned int offset, unsigned char *buffer,
                         unsigned int length);
typedef int (*PngRowVisitor)(unsigned int row, unsigned int width, unsigned int height,
                             unsigned char color_type, const unsigned char *pixels,
                             void *context);

int png_decode(PngReadAt read_at, void *read_context, unsigned int file_size,
               PngRowVisitor visit_row, void *visit_context, unsigned int *width,
               unsigned int *height);

#endif
