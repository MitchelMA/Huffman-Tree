#ifndef HUFFMAN_THREADING_H
#define HUFFMAN_THREADING_H

#include <stdio.h>
#include <threads.h>

#include "huffman_node.h"
#include "bitarray.h"

struct concurrent_thread_data {
    const long   starting_offset;
    const size_t max_read_count;

    huffman_node* const tree_root;
    bitarray*     const output_bitarray;

    mtx_t* const shared_mutex;
    FILE*  const shared_fp;
};

int compress_data_concurrent(void* thread_data);

#endif // !HUFFMAN_THREADING_H

