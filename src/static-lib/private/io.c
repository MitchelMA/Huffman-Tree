#include "io.h"

#include <stdlib.h>

#if defined(WIN32)
#include <process.h>
#elif defined(__unix__)
#include <unistd.h>
#endif // OS-CHECK

static const char* write_mode  = "w+b";
static const char* append_mode = "a+b";
static const char* read_mode   = "rb";

FILE*
open_file_write(
    const char* const filename
)
{
    return fopen(filename, write_mode);
}

FILE*
open_file_append(
    const char* const filename
)
{
    return fopen(filename, append_mode);
}

FILE*
open_file_read(
    const char* const filename
)
{
    return fopen(filename, read_mode);
}

FILE*
reopen_file_write(
    FILE* const fp
)
{
    return freopen(NULL, write_mode, fp);
}

FILE*
reopen_file_append(
    FILE* const fp
)
{
    return freopen(NULL, append_mode, fp);
}

FILE*
reopen_file_read(
    FILE* const fp
)
{
    return freopen(NULL, read_mode, fp);
}

bool
close_file(
    FILE* const fp
)
{
    return fclose(fp) == 0;
}

long
stream_towards(
    FILE* const fp,
    const long offset,
    const int whence
)
{
    const long current_pos = ftell(fp);

    if (fseek(fp, offset, whence))
        return -1;

    return current_pos;
}

long
stream_begin(
    FILE* const fp
)
{
    return stream_towards(fp, 0, SEEK_SET);
}

long
stream_end(
    FILE* const fp
)
{
    return stream_towards(fp, 0, SEEK_END);
}

long
stream_tell_size(
    FILE* const fp
)
{
    const long initial = stream_end(fp);

    // Failure in moving to end of stream
    if (initial < 0)
        return initial;

    // Restore initial position and return the position at the end (length)
    return stream_towards(fp, initial, SEEK_SET);
}

long
stream_tell_remaining_size(
    FILE* const fp
)
{
    const long start = stream_end(fp);

    if (start < 0)
        return start;

    const long end = stream_towards(fp, start, SEEK_SET);

    if (end < 0)
        return end;

    return end - start;
}

long
get_process_id()
{
#if  defined(_WIN32)
    return (long) _getpid();
#elif defined(__unix__)
    return (long) getpid();
#endif // OS-CHECK
}

const char*
get_temp_folder()
{
    const char* folder_name = getenv("TMPDIR");
    if (folder_name == NULL)
        folder_name = getenv("TEMPDIR");
    if (folder_name == NULL)
        folder_name = getenv("TMP");
    if (folder_name == NULL)
        folder_name = getenv("TEMP");

    return folder_name;
}

size_t
atomic_fread(
    void* restrict const ptr,
    const long offset,
    const size_t size,
    const size_t n,
    FILE* restrict const fp,
    mtx_t* restrict const lock
)
{
    if (mtx_lock(lock) != thrd_success)
        return 0;

    if (fseek(fp, offset, SEEK_SET) < 0)
    {
        mtx_unlock(lock);
        return 0;
    }

    size_t result = fread(ptr, size, n, fp);

    mtx_unlock(lock);
    return result;
}
