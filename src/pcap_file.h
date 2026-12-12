#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
bool pcap_header(FILE *file, uint32_t link_type, uint32_t snapshot);
bool pcap_record(FILE *file, uint32_t seconds, uint32_t micros,
                 const uint8_t *data, uint32_t captured, uint32_t original);
