#include "pcap_file.h"

static void put32(uint8_t *out, uint32_t value)
{
    for (unsigned i = 0; i < 4; i++) out[i] = value >> (8 * i);
}

bool pcap_header(FILE *file, uint32_t link_type, uint32_t snapshot)
{
    uint8_t bytes[24] = {0xd4, 0xc3, 0xb2, 0xa1, 2, 0, 4, 0};
    put32(bytes + 16, snapshot);
    put32(bytes + 20, link_type);
    return fwrite(bytes, 1, sizeof(bytes), file) == sizeof(bytes);
}

bool pcap_record(FILE *file, uint32_t seconds, uint32_t micros,
                 const uint8_t *data, uint32_t captured, uint32_t original)
{
    if (!data || captured > original || micros >= 1000000) return false;
    uint8_t header[16];
    put32(header, seconds); put32(header + 4, micros);
    put32(header + 8, captured); put32(header + 12, original);
    return fwrite(header, 1, sizeof(header), file) == sizeof(header) &&
           fwrite(data, 1, captured, file) == captured;
}
