#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "pcap_file.h"

static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 |
           (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

int main(void)
{
    const uint32_t links[] = {1, 127};
    for (unsigned i = 0; i < 2; i++) {
        FILE *file = tmpfile();
        assert(file);
        assert(pcap_header(file, links[i], 512));
        uint8_t payload[] = {0x80, 0, 0x12, 0x34, 0xff};
        assert(pcap_record(file, 1700000000, 999999, payload, sizeof(payload), 100));
        long size = ftell(file);
        assert(size == 24 + 16 + sizeof(payload));
        assert(!pcap_record(file, 1, 1000000, payload, 5, 5));
        assert(!pcap_record(file, 1, 0, payload, 5, 4));
        assert(!pcap_record(file, 1, 0, NULL, 0, 0));
        assert(ftell(file) == size);
        rewind(file);
        uint8_t bytes[45];
        assert(fread(bytes, 1, sizeof(bytes), file) == sizeof(bytes));
        assert(le32(bytes) == 0xa1b2c3d4);
        assert(bytes[4] == 2 && bytes[6] == 4);
        assert(le32(bytes + 16) == 512 && le32(bytes + 20) == links[i]);
        assert(le32(bytes + 24) == 1700000000 && le32(bytes + 28) == 999999);
        assert(le32(bytes + 32) == 5 && le32(bytes + 36) == 100);
        assert(!memcmp(bytes + 40, payload, 5));
        fclose(file);
    }
    puts("PCAP: Ethernet/Radiotap headers, timestamps, truncated packets and invalid records PASS");
}
