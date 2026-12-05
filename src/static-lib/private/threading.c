#include "threading.h"

#include <assert.h>

#include "io.h"
#include "utility.h"
#include "huffman_processing.h"

int
compress_data_concurrent(
    void* const thread_data
)
{
    #define READ_BUFFER_SIZE (10 * 1024)

    struct concurrent_thread_data* data = (struct concurrent_thread_data*) thread_data;

    size_t read_count = 0;
    uint8_t read_buffer[READ_BUFFER_SIZE] = {0};

    while (read_count < data->max_read_count)
    {
        size_t single_read_amount = MIN(data->max_read_count - read_count, READ_BUFFER_SIZE);

        size_t just_read = atomic_fread(read_buffer,
                                        (long) read_count,
                                        sizeof(char),
                                        single_read_amount,
                                        data->shared_fp,
                                        data->shared_mutex);

        if (just_read < single_read_amount)
            return 1;

        thrd_yield();
        huffman_compress(data->tree_root, just_read, read_buffer, data->output_bitarray);

        read_count += just_read;
    }

    assert(read_count == data->max_read_count);

    return 0;

    #undef READ_BUFFER_SIZE
}
