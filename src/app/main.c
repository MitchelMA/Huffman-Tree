#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <locale.h>
#include <assert.h>

#include <command.h>
#include <option.h>
#include <command_tree.h>
#include <builtin-commands/help.h>

#include "utility.h"
#include "huffman_node.h"
#include "huffman_processing.h"
#include "bitarray.h"
#include "io.h"
#include "header.h"
#include "threading.h"

static command_tree_s command_builder();

static int handle_compress(const command_s* command);
static bool parallel_compress(bool is_io_buffered, FILE* input_fp, int parallel_threads, const huffman_node* tree_root, bitarray* final_bitarray);

static int handle_decompress(const command_s* command);

static int handle_entropy_calculation(const command_s* command);
static void format_size_string(char* buffer, size_t buffer_size, size_t byte_count);

int main(int argc, const char* argv[])
{
    setlocale(LC_ALL, "");

    command_tree_s command_tree = command_builder();
    int exit_code = EXIT_SUCCESS;

    if (!command_tree_parse_base(&command_tree, argc, argv))
    {
        print_global_help(stdout, &command_tree);
        exit_code = EXIT_FAILURE;
        goto exit_cleanup;
    }

    command_s* const used_command = command_tree_get_called_command(&command_tree);
    assert(used_command != NULL);

    if (!command_parse(used_command))
    {

        exit_code = EXIT_SUCCESS;
        goto exit_cleanup;
    }

    if (handle_help_command(&command_tree, used_command))
    {
        exit_code = EXIT_SUCCESS;
        goto exit_cleanup;
    }

    if (command_is_of_flag(used_command, "--compress"))
    {
        exit_code = handle_compress(used_command);
        goto exit_cleanup;
    }

    if (command_is_of_flag(used_command, "--decompress"))
    {
        exit_code = handle_decompress(used_command);
        goto exit_cleanup;
    }

    if (command_is_of_flag(used_command, "--entropy"))
    {
        exit_code = handle_entropy_calculation(used_command);
        goto exit_cleanup;
    }

exit_cleanup:
    command_tree_clean(&command_tree);

    return exit_code;
}

command_tree_s
command_builder()
{
    command_tree_s tree = {0};
    command_tree_init(&tree, 4);
    command_tree_add_help(&tree);

    option_s buffered_option = {0};
    option_init(&buffered_option, false, OPTION_TYPE_BOOL, NULL);
    option_set_name(&buffered_option, "--buffered", 1, "-b");
    option_set_description(&buffered_option, "Wether the processing of compressing or decompressing is done through an io-stream, instead of in-memory");

    option_s parallel_option = {0};
    int parallel_default_value = 1;
    option_init(&parallel_option, false, OPTION_TYPE_INT, (void*) &parallel_default_value);
    option_set_name(&parallel_option, "--parallel", 1, "-p");
    option_set_description(&parallel_option, "Numeric value to indicate with how many threads the data will be compressed, defaults to 1");

    option_s section_count_option = {0};
    int section_count_default = 1;
    option_init(&section_count_option, false, OPTION_TYPE_INT, (void*) &section_count_default);
    option_set_name(&section_count_option, "--section-count", 1, "-sc");
    option_set_description(&section_count_option, "The amount of sections in the file that will be checked for entropy, defaults to 1");

    command_s compress_command = {0};
    command_init(&compress_command, 2);
    command_set_name(&compress_command, "--compress", 1, "-c");
    command_add_option(&compress_command, &buffered_option);
    command_add_option(&compress_command, &parallel_option);

    command_tree_add_command(&tree, &compress_command);

    command_s decompress_command = {0};
    command_init(&decompress_command, 1);
    command_set_name(&decompress_command, "--decompress", 1, "-d");
    command_add_option(&decompress_command, &buffered_option);

    command_tree_add_command(&tree, &decompress_command);

    command_s entropy_command = {0};
    command_init(&entropy_command, 1);
    command_set_name(&entropy_command, "--entropy", 1, "-e");
    command_add_option(&entropy_command, &section_count_option);

    command_tree_add_command(&tree, &entropy_command);
    return tree;
}

int
handle_compress(
    const command_s* const command
)
{
    int param_count = 0;
    const char** params = command_get_parameters(command, &param_count);

    const bool is_io_buffered   = command_read_bool_option(command, "--buffered");
    const int parallel_threads  = MAX(command_read_int_option(command, "--parallel"), 1);

    if (param_count <= 0)
        return EXIT_FAILURE;

    const char* const compressed_extension    = ".huff";
    const char* const bitarr_buffer_extension = ".buff";

    int exit_code = EXIT_SUCCESS;
    FILE* input_fp = NULL;
    FILE* output_fp = NULL;
    FILE* bitarr_buffer = NULL;

    huffman_node tree_root = {0};
    bitarray data_bit_array = {0};
    huffman_header header_data = {0};

    const char* const input_filename = params[0];
    char output_filename[256] = {0};
    char buffer_filename[256] = {0};

    uint8_t serialisation_buffer[2048] = {0};
    size_t serialisation_length = 0;

    strcpy(output_filename, input_filename);
    strcat(output_filename, compressed_extension);

    strcpy(buffer_filename, input_filename);
    strcat(buffer_filename, bitarr_buffer_extension);

    printf("output-filename: %s\n", output_filename);
    printf("thread-count:    %d\n", parallel_threads);

    input_fp = open_file_read(input_filename);

    if (input_fp == NULL)
    {
        exit_code = EXIT_FAILURE;
        goto exit_cleanup_compress;
    }

    dlinked_list_node* const symbol_list = huffman_count_stream_table(input_fp);
    rewind(input_fp);
    tree_root = huffman_construct_tree(symbol_list);

    serialisation_length = huffman_serialise_tree(&tree_root, 2048, serialisation_buffer);
    header_data = header_create_empty();
    const bool wrote_header = header_add_entry(&header_data, 3, "sft", serialisation_length, (char*)serialisation_buffer);

    UNUSED(wrote_header);
    assert(wrote_header);

    if (is_io_buffered)
    {
        bitarr_buffer = open_file_write(buffer_filename);
        if (bitarr_buffer == NULL)
        {
            exit_code = EXIT_FAILURE;
            goto exit_cleanup_compress;
        }

        bitarray_init_io_buffered(&data_bit_array, bitarr_buffer);
    }
    else
    {
        bitarray_init_in_mem(&data_bit_array);
    }

    if (parallel_threads <= 1)
    {
        huffman_compress_stream(&tree_root, input_fp, &data_bit_array);
    }
    else
    {
        // No goto; with multithreading, this is unrecoverable.
        if (!parallel_compress(is_io_buffered, input_fp, parallel_threads, &tree_root, &data_bit_array))
            return EXIT_FAILURE;
    }

    output_fp = open_file_write(output_filename);
    if (output_fp == NULL)
    {
        exit_code = EXIT_FAILURE;
        goto exit_cleanup_compress;
    }

    header_flush_stream(&header_data, output_fp);
    bitarray_write_file(&data_bit_array, output_fp, -1);

exit_cleanup_compress:
    bitarray_clean(&data_bit_array);
    huffman_node_clean(&tree_root);
    header_clean(&header_data);

    if (input_fp != NULL)
        fclose(input_fp);
    if (output_fp != NULL)
        fclose(output_fp);
    if (bitarr_buffer != NULL)
        remove(buffer_filename);

    return exit_code;
}

bool
parallel_compress(
    const bool is_io_buffered,
    FILE* const input_fp,
    const int parallel_threads,
    const huffman_node* const tree_root,
    bitarray* const final_bitarray
)
{
    const long total_data_size       = stream_tell_size(input_fp);
    const long per_thread_size       = total_data_size / parallel_threads;
    const long last_thread_remainder = total_data_size % parallel_threads;

    mtx_t shared_mutex = {0};
    mtx_init(&shared_mutex, mtx_plain);

    thrd_t* const threads = malloc(sizeof(thrd_t) * parallel_threads);
    struct concurrent_thread_data* const thread_data = malloc(sizeof(struct concurrent_thread_data) * parallel_threads);

    const size_t file_name_length = 512;
    char* file_names              = NULL;
    FILE** bitarray_buffers       = NULL;

    if (is_io_buffered)
    {
        // continuous string buffer
        file_names = malloc(sizeof(char) * file_name_length * parallel_threads);
        memset(file_names, 0, sizeof(char) * file_name_length * parallel_threads);
        bitarray_buffers = malloc(sizeof(FILE*) * parallel_threads);
    }

    // Prepare thread data and create the background threads.
    for (int i = 0; i < parallel_threads; i++)
    {
        if (is_io_buffered)
        {
            char* const filename = file_names + i * file_name_length;
            sprintf(filename, "%s/%ld.%d", get_temp_folder(), get_process_id(), i);
            bitarray_buffers[i] = open_file_write(filename);
        }

        const size_t thread_size = i == parallel_threads - 1
            ? per_thread_size + last_thread_remainder
            : per_thread_size;

        struct concurrent_thread_data local = {
            .starting_offset = i * per_thread_size,
            .max_read_count  = thread_size,

            .tree_root = tree_root,
            .shared_mutex = &shared_mutex,
            .shared_fp = input_fp,
        };

        if (is_io_buffered)
            bitarray_init_io_buffered(&local.output_bitarray, bitarray_buffers[i]);
        else
            bitarray_init_in_mem(&local.output_bitarray);

        memcpy((void*) &thread_data[i], (void*) &local, sizeof(struct concurrent_thread_data));

        const int create_result = thrd_create(&threads[i], compress_data_concurrent, (void*) &thread_data[i]);

        if (create_result != thrd_success)
        {
            fprintf(stderr, "unable to create thread to compress data\n");
            return false;
        }
    }

    // Wait for the result of the threads in order
    for (int i = 0; i < parallel_threads; i++)
    {
        int result = 0;
        thrd_join(threads[i], &result);

        if (result != 0)
        {
            fprintf(stderr, "Thread exited with non-zero exit-code: %d\n", result);
            return false;
        }

        bitarray_append_bitarray(final_bitarray, &thread_data[i].output_bitarray);
        bitarray_clean(&thread_data[i].output_bitarray);

        if (is_io_buffered)
            remove(file_names + i * file_name_length);
    }

    if (is_io_buffered)
    {
        free(file_names);
        free(bitarray_buffers);
    }

    free(threads);
    free(thread_data);
    mtx_destroy(&shared_mutex);

    return true;
}

int
handle_decompress(
    const command_s* const command
)
{
    int param_count = 0;
    const char** params = command_get_parameters(command, &param_count);

    const bool is_io_buffered = command_read_bool_option(command, "--buffered");

    if (param_count <= 0)
        return EXIT_FAILURE;

    const char* const decompressed_extension  = ".unhuff";
    const char* const bitarr_buffer_extension = ".buff";

    int exit_code = EXIT_SUCCESS;
    FILE* input_fp = NULL;
    FILE* output_fp = NULL;
    FILE* bitarr_buffer = NULL;

    huffman_node tree_root = {0};
    bitarray data_bit_array = {0};
    huffman_header header_data = {0};

    const char* const input_filename = params[0];
    char output_filename[256] = {0};
    char buffer_filename[256] = {0};

    uint8_t serialisation_buffer[2048] = {0};
    size_t serialisation_length = 0;

    strcpy(output_filename, input_filename);
    *strrchr(output_filename, '.') = '\0';
    strcat(output_filename, decompressed_extension);

    strcpy(buffer_filename, input_filename);
    strcat(buffer_filename, bitarr_buffer_extension);

    printf("output-filename: %s\n", output_filename);

    input_fp = open_file_read(input_filename);
    if (input_fp == NULL)
    {
        exit_code = EXIT_FAILURE;
        goto exit_cleanup_decompress;
    }

    header_data = parse_header_stream(input_fp);
    serialisation_length = header_get_value(&header_data, 3, "sft", 2048, (char*) serialisation_buffer);
    tree_root = huffman_deserialise_tree(serialisation_buffer, serialisation_length);

    if (is_io_buffered)
    {
        bitarr_buffer = open_file_write(buffer_filename);
        if (bitarr_buffer == NULL)
        {
            exit_code = EXIT_FAILURE;
            goto exit_cleanup_decompress;
        }

        bitarray_init_io_buffered(&data_bit_array, bitarr_buffer);
    }
    else {
        bitarray_init_in_mem(&data_bit_array);
    }

    bitarray_read_file(&data_bit_array, input_fp, -1);

    output_fp = open_file_write(output_filename);
    if (output_fp == NULL)
    {
        exit_code = EXIT_FAILURE;
        goto exit_cleanup_decompress;
    }

    huffman_decompress_stream(&tree_root, &data_bit_array, output_fp);

exit_cleanup_decompress:

    huffman_node_clean(&tree_root);
    header_clean(&header_data);
    bitarray_clean(&data_bit_array);

    if (input_fp != NULL)
        fclose(input_fp);

    if (output_fp != NULL)
        fclose(output_fp);

    if (bitarr_buffer != NULL)
        remove(buffer_filename);

    return exit_code;
}

int
handle_entropy_calculation(
    const command_s* command
)
{
    int param_count = 0;
    const char** params = command_get_parameters(command, &param_count);

    if (param_count <= 0)
        return EXIT_FAILURE;

    const int section_option      = command_read_int_option(command, "--section-count");
    const uint16_t section_count  = (uint16_t) MIN(MAX(section_option, 1), UINT16_MAX);
    FILE* entropy_file            = open_file_read(params[0]);
    char compressed_size_str[255] = {0};

    if (entropy_file == NULL)
        return EXIT_FAILURE;

    const float reference = 8.f;
    float* entropies = (float*) malloc(sizeof(float) * section_count);
    huffman_calculate_entropy_sections(entropy_file, section_count, entropies);

    rewind(entropy_file);
    const long byte_count = stream_tell_size(entropy_file);
    fclose(entropy_file);

    for (int i = 0; i < section_count; i++)
        printf("section %d:\t%.5f / %.1f\n", i + 1, entropies[i], reference);

    float overall = 0.f;
    for (int i = 0; i < section_count; i++)
        overall += entropies[i] / (float) section_count;

    free(entropies);

    float theo_limit = overall / 8.f;

    format_size_string(compressed_size_str, 255, (size_t) (((double) byte_count) * theo_limit));

    printf("---\navg: %.5f / %.1f\n", overall, reference);
    printf("%.2f%% of theoretical limit\n", theo_limit * 100);
    printf("---\nPossible compressed size: %s\n", compressed_size_str);

    return EXIT_SUCCESS;
}

void
format_size_string(
    char* const buffer,
    const size_t buffer_size,
    const size_t byte_count
)
{
    float decimal_repr = 0.f;
    size_t denom = 1;
    const char* size_form = "Bytes";

    if (byte_count >= MEM_GB)
    {
        denom = MEM_GB;
        size_form = "GiB";
    }
    else if (byte_count >= MEM_MB)
    {
        denom = MEM_MB;
        size_form = "MiB";
    }
    else if (byte_count >= MEM_KB)
    {
        denom = MEM_KB;
        size_form = "KiB";
    }

    decimal_repr = (float) (byte_count / (double) denom);

    snprintf(buffer, buffer_size, "%.1f%s", decimal_repr, size_form);
}
