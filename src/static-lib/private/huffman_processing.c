#include "huffman_processing.h"

#include "utility.h"
#include "io.h"
#include "bitarray.h"

#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <limits.h>
#include <assert.h>
#include <math.h>


// --- LOCAL DEFINITIONS --- //

static int compare_symbol_(const void* a, const void* b);

static dlinked_list_node* doublyll_create_(void);

static dlinked_list_node* doublyll_get_head_(dlinked_list_node* node);
static const dlinked_list_node* doublyll_get_head_const_(const dlinked_list_node* node);
static dlinked_list_node* doublyll_get_tail_(dlinked_list_node* node);

static dlinked_list_node* doublyll_insert_before_(dlinked_list_node* target, dlinked_list_node* inserted);
static dlinked_list_node* doublyll_insert_after_(dlinked_list_node* target, dlinked_list_node* inserted);
static dlinked_list_node* doublyll_remove_(dlinked_list_node* removed);

static dlinked_list_node* doublyll_reinsert_before_(dlinked_list_node* target, dlinked_list_node* inserted);
static dlinked_list_node* doublyll_reinsert_after_(dlinked_list_node* target, dlinked_list_node* inserted);

static size_t doublyll_get_length_(const dlinked_list_node* node);

static dlinked_list_node* doublyll_insert_leaf_oncount_(dlinked_list_node* root, const huffman_node* entry);
static dlinked_list_node* doublyll_insert_or_update_(dlinked_list_node* root, uint8_t symbol);

static const uint8_t* calculate_consecutive_(const uint8_t* start, const uint8_t* last, huffman_node* output);

static bool compress_symbol_(const flat_tree_value STATIC_SIZE_ARRAY flat_tree STATIC_SIZE_ARRAY_SIZE(FLAT_TREE_SIZE), uint8_t symbol, bool* out_buffer, size_t buffer_size, int64_t* out_processed);
static int64_t compress_symbols_buffer_(const flat_tree_value STATIC_SIZE_ARRAY flat_tree STATIC_SIZE_ARRAY_SIZE(FLAT_TREE_SIZE), const uint8_t* buffer, size_t buffer_size, bitarray* out_bitarray, bitarray_length_t* out_processed);
static int64_t compress_symbols_io_(const flat_tree_value STATIC_SIZE_ARRAY flat_tree STATIC_SIZE_ARRAY_SIZE(FLAT_TREE_SIZE), FILE* in_stream, bitarray* out_bitarray, int64_t* out_processed);

// --- END LOCAL DEFINITIONS --- //

dlinked_list_node*
huffman_count_text(
    const uint8_t* const text,
    const int64_t length
)
{
    if (text == NULL || length <= 0)
        return NULL;

    uint8_t* const text_copy = malloc(sizeof(uint8_t) * (length + 1));
    if (text_copy == NULL)
        return NULL;

    if (memcpy(text_copy, text, length) != text_copy)
    {
        free(text_copy);
        return NULL;
    }

    qsort(text_copy, length, sizeof(uint8_t), compare_symbol_);

    dlinked_list_node* list_root = doublyll_create_();

    // Manually set the first entry into the linked list
    // to initialize properly

    const uintptr_t end = (uintptr_t)(text_copy + length);
    const uint8_t* after = calculate_consecutive_(text_copy, (uint8_t*)end, &list_root->node);

    // Then exhaustively insert the rest of the found characters as nodes to the linked listed
    while (after != NULL)
    {
        huffman_node symbol_node = {0};
        after = calculate_consecutive_(after, (uint8_t*)end, &symbol_node);
        doublyll_insert_leaf_oncount_(list_root, &symbol_node);
    }

    // Wont need the copy after this point
    free(text_copy);

    list_root = doublyll_get_head_(list_root);

    return list_root;
}

dlinked_list_node*
huffman_count_stream(
    FILE* const stream
)
{
    const long stream_length = stream_tell_size(stream);
    uint8_t* const text_copy = malloc(sizeof(uint8_t) * (stream_length + 1));
    if (text_copy == NULL)
        return NULL;

    if (fread(text_copy, sizeof(uint8_t), stream_length, stream) < (size_t) stream_length)
        return NULL;
    text_copy[stream_length] = '\0';

    qsort(text_copy, stream_length, sizeof(uint8_t), compare_symbol_);

    dlinked_list_node* const list_root = doublyll_create_();

    const uintptr_t end = (uintptr_t)(text_copy + stream_length);
    const uint8_t* after = calculate_consecutive_(text_copy, (uint8_t*)end, &list_root->node);

    while (after != NULL)
    {
        huffman_node symbol_node = {0};
        after = calculate_consecutive_(after, (uint8_t*)end, &symbol_node);
        doublyll_insert_leaf_oncount_(list_root, &symbol_node);
    }

    free(text_copy);

    return doublyll_get_head_(list_root);
}

dlinked_list_node*
huffman_count_stream_onepass(
    FILE* const stream
)
{
    int symbol = fgetc(stream);

    if (symbol == EOF)
        return NULL;

    dlinked_list_node* list_root = doublyll_create_();
    huffman_node_init_leaf(&list_root->node, (uint8_t)symbol, 1);

    while ((symbol = fgetc(stream)) != EOF)
    {
        if (doublyll_insert_or_update_(list_root, (uint8_t)symbol) == NULL)
            break;

        list_root = doublyll_get_head_(list_root);
    }

    return doublyll_get_head_(list_root);
}

dlinked_list_node*
huffman_count_stream_table(
    FILE* const stream
)
{
    #define BUFFER_SIZE (5 * MEM_KB)

    uint8_t read_buffer[BUFFER_SIZE] = {0};
    huffman_node table[UINT8_MAX + 1] = {0};

    do {
        const size_t read = fread(read_buffer, sizeof(uint8_t), BUFFER_SIZE, stream);
        if (read == 0)
            break;

        for (size_t idx = 0; idx < read; idx++)
        {
            const uint8_t symbol = read_buffer[idx];
            table[symbol].is_branching = false;
            table[symbol].leaf.val = symbol;
            table[symbol].leaf.count++;
        }
    } while (true);

    #undef BUFFER_SIZE

    qsort(
        table,
        UINT8_MAX + 1,
        sizeof(huffman_node),
        (int (*) (const void*, const void*))huffman_node_compare);

    dlinked_list_node* current = NULL;
    dlinked_list_node* head    = NULL;

    for(int i = 0; i < UINT8_MAX + 1; i++)
    {
        if (table[i].leaf.count <= 0)
            continue;

        current = doublyll_create_();
        current->node = table[i];

        if (head != NULL)
            doublyll_insert_before_(head, current);

        head = current;
    }

    return head;
}

huffman_node
huffman_construct_tree(
    dlinked_list_node* root
)
{
    while (doublyll_get_length_(root) > 1)
    {
        dlinked_list_node* const    ultimate_node = doublyll_get_tail_(root);
        dlinked_list_node* const penultimate_node = ultimate_node->prev;

        penultimate_node->next = NULL;
        ultimate_node->prev = NULL;

        // Create a branching huffman-node that will be the
        // parent of the ultimate and penultimate nodes

        huffman_node parent = {0};
        huffman_node_init_branching(&parent);
        huffman_node_assign_left(&parent, &penultimate_node->node);
        huffman_node_assign_right(&parent, &ultimate_node->node);

        // Clean up the tail of the list, as this won't be reused
        doublyll_clean(ultimate_node);

        // Copy the branching parent over into the penultimate-node
        memcpy(&penultimate_node->node, &parent, sizeof(huffman_node));

        if (penultimate_node == root)
            break;

        // Find the best fitting reinsert target for the penultimate-node.
        dlinked_list_node* target = penultimate_node->prev;

        while (target != NULL && target->prev != NULL &&
               huffman_node_compare(&penultimate_node->node, &target->node) > 0)
            target = target->prev;

        // Insert *before* the target if the 'to be inserted'-node is
        // larger
        if (huffman_node_compare(&penultimate_node->node, &target->node) > 0)
            doublyll_reinsert_before_(target, penultimate_node);

        // Otherwise it comes *after*
        else
            doublyll_reinsert_after_(target, penultimate_node);

        root = doublyll_get_head_(root);
    }

    const huffman_node huffman_root = root->node;
    doublyll_clean(root);

    return huffman_root;
}

int
huffman_flatten_tree(
    const huffman_node* const root,
    flat_tree_value* const flat
)
{
    int flattened_count = 0;
    for (int symb = 0; symb < FLAT_TREE_SIZE; symb++)
    {
        int64_t path_length = 0;
        const bool* path = huffman_node_path(root, (uint8_t)symb, &path_length);

        if (path == NULL)
        {
            flat[symb].length = 0;
            continue;
        }

        flat[symb].length = (size_t)path_length;
        memcpy(flat[symb].path, path, sizeof(bool) * path_length);
        memrev(flat[symb].path, path_length, sizeof(bool));
        flattened_count += (path_length > 0);
    }

    return flattened_count;
}


huffman_node
huffman_unflatten_tree(
    const flat_tree_value* const flat
)
{

    huffman_node parent = {0};
    huffman_node_init_branching(&parent);

    for (int symb = 0; symb < FLAT_TREE_SIZE; symb++)
    {
        size_t path_length     = flat[symb].length;
        const bool* const path = flat[symb].path;

        if (path_length <= 0)
            continue;

        huffman_node* working_node = &parent;
        for (size_t j = 0; j < path_length - 1; j++)
        {
            assert(working_node != NULL);

            bool branch_direction = path[j];
            // const huffman_node* const sub_node = huffman_node_traverse(working_node, branch_direction);

            if (huffman_node_traverse(working_node, branch_direction) == NULL)
            {
                huffman_node node = {0};
                huffman_node_init_branching(&node);

                if (branch_direction == HUFFMAN_BRANCH_RIGHT)
                    huffman_node_assign_right(working_node, &node);

                if (branch_direction == HUFFMAN_BRANCH_LEFT)
                    huffman_node_assign_left(working_node, &node);
            }

            working_node = huffman_node_traverse(working_node, branch_direction);
        }

        huffman_node symbol_node = {0};
        huffman_node_init_leaf(&symbol_node, symb, 0 /* <- we cannot know the count anymore, that's lost info */);

        if (path[path_length - 1] == HUFFMAN_BRANCH_RIGHT)
            huffman_node_assign_right(working_node, &symbol_node);

        if (path[path_length - 1] == HUFFMAN_BRANCH_LEFT)
            huffman_node_assign_left(working_node, &symbol_node);
    }

    return parent;
}

size_t
huffman_serialise_tree(
    const huffman_node* const root,
    const size_t buffer_size,
    uint8_t* const output_buffer
)
{
    flat_tree_value flattened[FLAT_TREE_SIZE] = {0};
    huffman_flatten_tree(root, flattened);

    bitarray bit_array = {0};
    size_t buffer_pos = 0;

    for (int symb = 0; symb < FLAT_TREE_SIZE && buffer_pos < buffer_size; symb++)
    {
        size_t path_length     = flattened[symb].length;
        const bool* const path = flattened[symb].path;

        // Ignore symbols that aren't part of the tree
        if (path_length <= 0)
            continue;

        bitarray_init_in_mem(&bit_array);

        if (bitarray_append_bits(&bit_array, path_length, path) < (int64_t) path_length)
        {
            assert(false && "Failed to append correct bits to bitarray");
        }

        size_t byte_filling_count = (path_length >> 3) + ((path_length & 0b111) > 0);
        uint8_t* raw_bytes = vector_get_start_addr_(bit_array.in_mem.content);

        assert(path_length < 256);

        if (buffer_pos < buffer_size)
        {
            output_buffer[buffer_pos++] = (uint8_t) symb;
            output_buffer[buffer_pos++] = (uint8_t) path_length;
            memcpy(output_buffer + buffer_pos, raw_bytes, byte_filling_count);
            buffer_pos += byte_filling_count;
        }

        bitarray_clean(&bit_array);
    }

    output_buffer[buffer_pos] = '\0';

    return buffer_pos;
}

huffman_node
huffman_deserialise_tree(
    const uint8_t* const data,
    const size_t buffer_size
)
{
    // Flat tree used for eventual unflattening
    flat_tree_value flat[FLAT_TREE_SIZE] = {0};
    uint8_t byte_values[128] = {0};

    size_t buffer_pos = 0;

    // Read entries in the format <sym><bit-count><bit-path-values>
    bitarray bit_array = {0};
    while (buffer_pos < buffer_size)
    {
        uint8_t symbol    = (uint8_t) data[buffer_pos++];
        uint8_t bit_count = (uint8_t) data[buffer_pos++];
        uint8_t byte_size = (uint8_t) (bit_count >> 3) + ((bit_count & 0b111) > 0);
        memcpy(byte_values, data + buffer_pos, byte_size);
        buffer_pos += byte_size;

        // Unpack bitarray magic
        bit_array.kind = BITARRAY_IN_MEM;
        bit_array.in_mem.content = vector_create_from(sizeof(char), byte_size, (void*) byte_values);
        bit_array.in_mem.bit_offset = bit_count & 0b111;

        flat[symbol].length = bit_count;
        if (bitarray_read_bits(&bit_array, 0, bit_count, flat[symbol].path) < bit_count)
        {
            assert(false && "Failed to get correct amount of bits back during deserialisation");
        }

        bitarray_clean(&bit_array);
        memset(byte_values, 0, 128);
    }

    return huffman_unflatten_tree(flat);
}

bitarray_length_t
huffman_compress(
    const huffman_node* const root,
    const size_t buffer_size,
    const uint8_t* const buffer,
    bitarray* const out_bitarray
)
{
    if (root == NULL || buffer == NULL || buffer_size == 0 || out_bitarray == NULL)
        return 0;

    flat_tree_value flattened[FLAT_TREE_SIZE] = {0};
    huffman_flatten_tree(root, flattened);

    bitarray_length_t processed = 0;
    size_t buffer_idx = 0;
    while (buffer_idx < buffer_size)
    {
        bitarray_length_t bits_appended = 0;
        buffer_idx += compress_symbols_buffer_(
            flattened,
            (buffer + buffer_idx),
            (buffer_size - buffer_idx),
            out_bitarray,
            &bits_appended
        );
        processed += bits_appended;
    }

    return processed;
}

bitarray_length_t
huffman_compress_stream(
    const huffman_node* const root,
    FILE* const in_stream,
    bitarray* const out_bitarray
)
{
    if (root == NULL || in_stream == NULL || out_bitarray == NULL)
        return 0;

    flat_tree_value flattened[FLAT_TREE_SIZE] = {0};
    huffman_flatten_tree(root, flattened);

    bitarray_length_t processed = 0;
    int64_t bits_appended = 0;
    int64_t advanced = 0;

    do
    {
         advanced = compress_symbols_io_(
            flattened,
            in_stream,
            out_bitarray,
            &bits_appended
        );

        processed += bits_appended;
    } while (advanced > 0);

    return processed;
}

#define decompress_(path, root, bit_retrieval, writer, written) \
do { \
    if (path->is_branching) \
    { \
        const bool bit_ = (bit_retrieval); \
        (path) = huffman_node_traverse((path), bit_); \
    } \
    if ((path) == NULL) \
        return (written); \
    if ((path)->is_branching) \
        break; \
    writer \
    (written)++; \
    (path) = (root); \
} while (0)

size_t
huffman_decompress(
    const huffman_node* const root,
    const bitarray* const bit_array,
    const size_t buffer_size,
    uint8_t* const buffer
)
{
    if (root == NULL || bit_array == NULL || buffer_size == 0 || buffer == NULL)
        return 0;

    const bitarray_length_t bit_arr_len = bitarray_length(bit_array);
    size_t buffer_written = 0;
    const huffman_node* path = root;

    #define BUFFER_SIZE (15 * MEM_KB)
    bool process_buffer[BUFFER_SIZE] = {0};
    int64_t process_buffer_working_len = 0;
    bitarray_length_t process_buffer_index = 0;
    bitarray_length_t bitarray_prolonged_index = 0;

    while (buffer_written < (buffer_size - 1))
    {
        bitarray_prolonged_index += process_buffer_working_len;
        process_buffer_working_len = bitarray_read_bits(bit_array,
            bitarray_prolonged_index,
            MIN(BUFFER_SIZE, bit_arr_len - bitarray_prolonged_index),
            process_buffer);

        if (process_buffer_working_len <= 0)
            break;

        process_buffer_index = 0;

        for (; process_buffer_index < (bitarray_length_t) process_buffer_working_len &&
            buffer_written < (buffer_size - 1);
            process_buffer_index++)
        {
            decompress_(
                path,
                root,
                process_buffer[process_buffer_index],
                buffer[buffer_written] = path->leaf.val;,
                buffer_written);
        }
    }

    buffer[buffer_written] = '\0';

    return buffer_written;

    #undef BUFFER_SIZE
}

size_t
huffman_decompress_stream(
    const huffman_node* const root,
    const bitarray* const bit_array,
    FILE* const out_stream
)
{
    if (root == NULL || bit_array == NULL || out_stream == NULL)
        return 0;

    const bitarray_length_t bit_arr_len = bitarray_length(bit_array);
    size_t stream_written = 0;
    const huffman_node* path = root;

    #define BUFFER_SIZE (15 * MEM_KB)
    bool process_buffer[BUFFER_SIZE] = {0};
    int64_t process_buffer_working_len = 0;
    bitarray_length_t process_buffer_index = 0;
    bitarray_length_t bitarray_prolonged_index = 0;

    while (true)
    {
        bitarray_prolonged_index += process_buffer_working_len;
        process_buffer_working_len = bitarray_read_bits(bit_array,
            bitarray_prolonged_index,
            MIN(BUFFER_SIZE, bit_arr_len - bitarray_prolonged_index),
            process_buffer);

        if (process_buffer_working_len <= 0)
            break;

        process_buffer_index = 0;

        for (; process_buffer_index < (bitarray_length_t) process_buffer_working_len;
            process_buffer_index++)
        {
            decompress_(
                path,
                root,
                process_buffer[process_buffer_index],
                if (fputc(path->leaf.val, out_stream) == EOF)
                    return stream_written;,
                stream_written
            );
        }
    }

    #undef BUFFER_SIZE

    return stream_written;
}

#undef decompress_

void
huffman_calculate_entropy_sections(
    FILE* const stream,
    const uint16_t section_count,
    float* const section_results
)
{
    #define BUFFER_SIZE (25 * MEM_KB)
    #define BYTE_UNIQUE_VALUE_COUNT (UINT8_MAX + 1)

    const long total_size     = stream_tell_size(stream);
    const long section_size   = total_size / section_count;
    const long remainder_size = total_size % section_count;

    uint8_t read_buffer[BUFFER_SIZE] = {0};

    for (int section_idx = 0; section_idx < section_count; section_idx++)
    {
        long remainder_read = (section_idx < (section_count - 1))
            ? section_size
            : section_size + remainder_size;

        size_t occurance_table[BYTE_UNIQUE_VALUE_COUNT] = {0};

        const long stream_start         = section_size * section_idx;
        const long current_section_size = remainder_read;

        fseek(stream, stream_start, SEEK_SET);

        while (remainder_read > 0)
        {
            const size_t current_buffer_size = MIN(remainder_read, BUFFER_SIZE);
            const size_t current_file_read   = fread(read_buffer, sizeof(uint8_t), current_buffer_size, stream);

            for (size_t buff_idx = 0; buff_idx < current_file_read; buff_idx++)
                occurance_table[read_buffer[buff_idx]]++;

            remainder_read -= current_file_read;
        }

        float entropy = 0.f;
        for (int table_idx = 0; table_idx < BYTE_UNIQUE_VALUE_COUNT; table_idx++)
        {
            size_t count = occurance_table[table_idx];
            if (count == 0)
                continue;

            float p = (float) count / (float) current_section_size;
            entropy = entropy - p * log2f(p);
        }

        section_results[section_idx] = entropy;
    }

    #undef BUFFER_SIZE
    #undef BYTE_UNIQUE_VALUE_COUNT
}

float
huffman_calculate_entropy(
    FILE* stream
)
{
    float result = 0.f;
    huffman_calculate_entropy_sections(stream, 1, &result);
    return result;
}

void
doublyll_clean(
    dlinked_list_node* root
)
{
    root = doublyll_get_head_(root);

    while (root != NULL)
    {
        dlinked_list_node* next = root->next;
        root->prev = NULL;
        root->next = NULL;

        free(root);

        root = next;
    }
}

// --- LOCAL IMPLEMENTATIONS --- //

int
compare_symbol_(
    const void* const a,
    const void* const b
)
{
    return *(uint8_t*)a - *(uint8_t*)b;
}

dlinked_list_node*
doublyll_create_(
    void
)
{
    dlinked_list_node* const node = malloc(sizeof(dlinked_list_node));

    if (node == NULL)
        return NULL;

    node->prev = NULL;
    node->next = NULL;

    return node;
}

dlinked_list_node*
doublyll_get_head_(
    dlinked_list_node* const node
)
{
    dlinked_list_node* current = node;
    while (current != NULL && current->prev != NULL)
        current = current->prev;

    return current;
}

const dlinked_list_node*
doublyll_get_head_const_(
    const dlinked_list_node* const node
)
{
    const dlinked_list_node* current = node;
    while (current != NULL && current->prev != NULL)
        current = current->prev;

    return current;
}

dlinked_list_node*
doublyll_get_tail_(
    dlinked_list_node* const node
)
{
    dlinked_list_node* current = node;
    while (current != NULL && current->next != NULL)
        current = current->next;

    return current;
}

dlinked_list_node*
doublyll_insert_before_(
    dlinked_list_node* const target,
    dlinked_list_node* const inserted
)
{
    dlinked_list_node* const prev = target->prev;

    if (prev != NULL)
        prev->next = inserted;

    inserted->prev = prev;
    inserted->next = target;
    target->prev = inserted;

    return inserted;
}

dlinked_list_node*
doublyll_insert_after_(
    dlinked_list_node* const target,
    dlinked_list_node* const inserted
)
{
    dlinked_list_node* const next = target->next;

    if (next != NULL)
        next->prev = inserted;

    inserted->next = next;
    inserted->prev = target;
    target->next = inserted;

    return inserted;
}

dlinked_list_node*
doublyll_remove_(
    dlinked_list_node* const removed
)
{
    if (removed == NULL)
        return NULL;

    dlinked_list_node* const old_prev = removed->prev;
    dlinked_list_node* const old_next = removed->next;
    removed->prev = NULL;
    removed->next = NULL;

    if (old_prev != NULL)
        old_prev->next = old_next;
    if (old_next != NULL)
        old_next->prev = old_prev;

    return removed;
}

dlinked_list_node*
doublyll_reinsert_before_(
    dlinked_list_node* const target,
    dlinked_list_node* const inserted
)
{
    if (target == inserted)
        return NULL;

    // First check if target actually exists
    if (target == NULL || inserted == NULL)
        return NULL;

    // Remove the target from the list and reinsert before the target
    return doublyll_insert_before_(target, doublyll_remove_(inserted));
}

dlinked_list_node*
doublyll_reinsert_after_(
    dlinked_list_node* const target,
    dlinked_list_node* const inserted
)
{
    if (target == inserted)
        return NULL;

    // First check if target actually exists
    if (target == NULL || inserted == NULL)
        return NULL;

    // Remove the target from the list and reinsert after the target
    return doublyll_insert_after_(target, doublyll_remove_(inserted));
}

size_t
doublyll_get_length_(
    const dlinked_list_node* const node
)
{
    const dlinked_list_node* root = doublyll_get_head_const_(node);
    size_t count = 1;

    while (root != NULL && root->next != NULL)
    {
        root = root->next;
        count++;
    }

    return count;
}

dlinked_list_node*
doublyll_insert_leaf_oncount_(
    dlinked_list_node* root,
    const huffman_node* const entry
)
{
    const uint64_t entry_count = huffman_node_count(entry);
    if (entry_count == 0)
        return NULL;

    root = doublyll_get_head_(root);
    dlinked_list_node* current = root;

    // Search for the first entry in the list
    // that the new entry is tinier to in comparison.
    while (current != NULL && current->next != NULL &&
           huffman_node_compare(entry, &current->node) < 0)
        current = current->next;

    // Create a new dll-node to contain the huffman-node
    dlinked_list_node* new_entry_node = doublyll_create_();
    if (new_entry_node == NULL)
        return NULL;

    memcpy(&new_entry_node->node, entry, sizeof(huffman_node));

    // Insert the entry through a newly created node into the doubly linked list

    // When the found count is smaller than the entry,
    // we insert *before* the found one
    if (huffman_node_count(&current->node) < entry_count)
        doublyll_insert_before_(current, new_entry_node);

    // Otherwise we insert *after*
    else
        doublyll_insert_after_(current, new_entry_node);

    return new_entry_node;
}

dlinked_list_node*
doublyll_insert_or_update_(
    dlinked_list_node* const root,
    const uint8_t symbol
)
{
    dlinked_list_node* target = root;
    dlinked_list_node* previous = target;

    // First search if this symbol already exists in the list
    while (target != NULL)
    {
        if (target->node.leaf.val == symbol)
            break;

        previous = target;
        target = target->next;
    }

    // If not, create a new one
    if (target == NULL)
    {
        target = doublyll_create_();
        huffman_node_init_leaf(&target->node, symbol, 0);

        // Append the target at the end of the linked list
        previous->next = target;
        target->prev = previous;
    }

    target->node.leaf.count++;

    // Find the place where we should *actually* insert the newly created/updated node
    dlinked_list_node* const newly = target;
    target = target->prev;

    // When 'newly' was already the root of the linked-list
    if (target == NULL)
        return newly;

    // Find the insert place
    while (target != NULL && target->prev != NULL &&
        huffman_node_compare(&newly->node, &target->node) > 0)
        target = target->prev;

    // Insert before or after the target depending on the comparison
    if (huffman_node_compare(&newly->node, &target->node) > 0)
        doublyll_reinsert_before_(target, newly);
    else
        doublyll_reinsert_after_(target, newly);

    return newly;
}

const uint8_t*
calculate_consecutive_(
    const uint8_t* const start,
    const uint8_t* const last,
    huffman_node* output
)
{
    if (start >= last)
        return NULL;

    const uint8_t* current = start;

    if (!huffman_node_init_leaf(output, *current, 0))
        return NULL;

    while (current < last && output->leaf.val == *current)
    {
        output->leaf.count++;
        current++;
    }

    return current;
}


bool
compress_symbol_(
    const flat_tree_value* const flat_tree,
    const uint8_t symbol,
    bool* const out_buffer,
    const size_t buffer_size,
    int64_t* const out_processed
)
{
    // Obtain path-item from symbol
    const flat_tree_value item = flat_tree[symbol];
    const int64_t path_len = (int64_t) item.length;
    const bool* const path = item.path;

    // Assert that the path_len is always greater than 0
    assert(path_len > 0);

    if ((size_t) path_len > buffer_size)
        return false;

    // Insert the path into the output buffer
    memcpy(out_buffer + *out_processed, path, path_len);
    *out_processed += path_len;

    return true;
}

int64_t
compress_symbols_buffer_(
    const flat_tree_value* const flat_tree,
    const uint8_t* const buffer,
    const size_t buffer_size,
    bitarray* const out_bitarray,
    bitarray_length_t* const out_processed
)
{
    int64_t symbols_advanced = 0;

    #define BUFFER_SIZE (5 * MEM_KB)
    bool process_buffer[BUFFER_SIZE] = {0};

    // read into the process buffer
    int64_t read_into_process_buffer = 0;
    for (int64_t i = 0; (size_t) i < buffer_size; i++)
    {
        int64_t processed = 0;
        if (!compress_symbol_(flat_tree,
            buffer[i],
            (process_buffer + read_into_process_buffer),
            (BUFFER_SIZE - read_into_process_buffer),
            &processed))
            break;

        read_into_process_buffer += processed;
        symbols_advanced++;
    }

    // insert the booleans into the out bitarray
    *out_processed = bitarray_append_bits(out_bitarray, read_into_process_buffer, process_buffer);
    return symbols_advanced;

    #undef BUFFER_SIZE
}

int64_t
compress_symbols_io_(
    const flat_tree_value* const flat_tree,
    FILE* const in_stream,
    bitarray* const out_bitarray,
    int64_t* const out_processed
)
{
    #define READ_BUFFER_SIZE    (2 * MEM_KB)
    #define PROCESS_BUFFER_SIZE (8 * READ_BUFFER_SIZE)

    int64_t symbols_advanced                 = 0;
    uint8_t read_buffer[READ_BUFFER_SIZE]    = {0};
    bool process_buffer[PROCESS_BUFFER_SIZE] = {0};

    bitarray_length_t read_into_process_buffer = 0;

    do {
        const size_t read = fread(read_buffer, sizeof(uint8_t), READ_BUFFER_SIZE, in_stream);
        if (read == 0)
            break;

        size_t bytes_left = read;

        while (bytes_left > 0)
        {
            const uint8_t symbol = read_buffer[read-bytes_left];
            int64_t processed = 0;
            if (!compress_symbol_(flat_tree,
                (uint8_t)symbol,
                (process_buffer + read_into_process_buffer),
                (PROCESS_BUFFER_SIZE - read_into_process_buffer),
                &processed))
            {
                break;
            }

            read_into_process_buffer += processed;
            symbols_advanced++;
            bytes_left--;
        }

        if (bytes_left > 0)
        {
            fseek(in_stream, - (long) bytes_left, SEEK_CUR);
            break;
        }
    } while(true);

    *out_processed = bitarray_append_bits(out_bitarray, read_into_process_buffer, process_buffer);
    return symbols_advanced;

    #undef PROCESS_BUFFER_SIZE
    #undef READ_BUFFER_SIZE
}

// --- END LOCAL DEFINITIONS --- //

