#include <stdlib.h>
#include <assert.h>

#include <io.h>
#include <bitarray.h>

#define BIT_ARR_FILENAME(_N) "bit_arr" #_N

static void act(bitarray* bit1, bitarray* bit2);

int append_bitarray(void)
{
    bitarray bit_arr1 = {0};
    bitarray bit_arr2 = {0};

    // --- in-mem <- in-mem --- //

    bitarray_init_in_mem(&bit_arr1);
    bitarray_init_in_mem(&bit_arr2);

    act(&bit_arr1, &bit_arr2);

    bitarray_clean(&bit_arr1);
    bitarray_clean(&bit_arr2);

    // --- in-mem <- io --- //

    FILE* bit_arr2_buffer = open_file_write(BIT_ARR_FILENAME(2));

    bitarray_init_in_mem(&bit_arr1);
    bitarray_init_io_buffered(&bit_arr2, bit_arr2_buffer);

    act(&bit_arr1, &bit_arr2);

    bitarray_clean(&bit_arr1);
    bitarray_clean(&bit_arr2);

    // --- io <- in-mem --- //

    FILE* bit_arr1_buffer = open_file_write(BIT_ARR_FILENAME(1));

    bitarray_init_io_buffered(&bit_arr1, bit_arr1_buffer);
    bitarray_init_in_mem(&bit_arr2);

    act(&bit_arr1, &bit_arr2);

    bitarray_clean(&bit_arr1);
    bitarray_clean(&bit_arr2);

    // --- io <- io --- //

    bit_arr1_buffer = open_file_write(BIT_ARR_FILENAME(1));
    bit_arr2_buffer = open_file_write(BIT_ARR_FILENAME(2));

    bitarray_init_io_buffered(&bit_arr1, bit_arr1_buffer);
    bitarray_init_io_buffered(&bit_arr2, bit_arr2_buffer);

    act(&bit_arr1, &bit_arr2);

    bitarray_clean(&bit_arr1);
    bitarray_clean(&bit_arr2);

    remove(BIT_ARR_FILENAME(1));
    remove(BIT_ARR_FILENAME(2));

    return EXIT_SUCCESS;
}

void act(bitarray* bit1, bitarray* bit2)
{
    #define bits1_length 26
    #define bits2_length 9

    bool bits1[bits1_length] = {1, 0, 1, 0, 0, 1, 1, 0, 1, 0, 0, 1, 1, 0, 1, 0, 0, 1, 1, 0, 1, 0, 0, 1, 0, 1};
    bool bits2[bits2_length] = {0, 1, 0, 1, 1, 0, 1, 0, 0};

    assert(bitarray_append_bitarray(bit1, bit2) == false);
    assert(bitarray_length(bit1) == 0);

    assert(bitarray_append_bits(bit1, bits1_length, bits1) == bits1_length);
    assert(bitarray_append_bits(bit2, bits2_length, bits2) == bits2_length);

    assert(bitarray_append_bitarray(bit1, bit2) == true);

    assert(bitarray_length(bit1) == (bits1_length + bits2_length));
    assert(bitarray_append_bit(bit1, 1) == true);
    assert(bitarray_length(bit1) == (bits1_length + bits2_length + 1));
    assert(bitarray_length(bit2) == (bits2_length));

    #undef bits1_length
    #undef bits2_length
}
