#include "threading.h"

#include <assert.h>
#include <stdlib.h>

#include "io.h"
#include "utility.h"
#include "huffman_processing.h"

#define KB (1024)
#define MB (KB * KB)

int
compress_data_concurrent(
    void* const thread_data
)
{
    #define READ_BUFFER_SIZE (25 * KB)

    struct concurrent_thread_data* data = (struct concurrent_thread_data*) thread_data;

    size_t read_count = 0;

    tss_t buffer_key;
    tss_create(&buffer_key, free);
    tss_set(buffer_key, malloc(READ_BUFFER_SIZE));

    uint8_t* const read_buffer = (uint8_t*) tss_get(buffer_key);

    while (read_count < data->max_read_count)
    {
        size_t single_read_amount = MIN(data->max_read_count - read_count, READ_BUFFER_SIZE);

        thrd_yield();
        size_t just_read = atomic_fread(read_buffer,
                                        data->starting_offset + (long) read_count,
                                        sizeof(char),
                                        single_read_amount,
                                        data->shared_fp,
                                        data->shared_mutex);

        if (just_read < single_read_amount)
            return 1;

        thrd_yield();
        huffman_compress(data->tree_root, just_read, read_buffer, &data->output_bitarray);

        read_count += just_read;
    }

    assert(read_count == data->max_read_count);

    return 0;

    #undef READ_BUFFER_SIZE
}
