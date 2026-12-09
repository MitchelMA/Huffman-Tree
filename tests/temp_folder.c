#include <stdlib.h>
#include <assert.h>

#include "test_helpers.h"
#include <io.h>

int temp_folder(void)
{
    const char* temp_folder_name = get_temp_folder();

    EXPECT(temp_folder_name != NULL, EXIT_FAILURE, "temp-folder was not expected to be NULL");

    return EXIT_SUCCESS;
}