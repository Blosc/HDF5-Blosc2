/*
 * Dynamically loaded filter plugin for HDF5 blosc2 filter.
 *
 * For compiling, use:
 * $ h5cc -fPIC -shared blosc2_plugin.c blosc2_filter.c -o libH5Zblosc2.so -lblosc2
 *
 */


#include "blosc2_plugin.h"
#include "blosc2_filter.h"


H5PL_type_t H5PLget_plugin_type(void) { return H5PL_TYPE_FILTER; }


const void* H5PLget_plugin_info(void)
{
    /* Initialize blosc2, and do c-blosc2's lazy one-time setup here while HDF5 is still
     * serial */
    blosc2_init();
    (void)blosc2_get_io_cb(BLOSC2_IO_FILESYSTEM);
    (void)blosc2_list_compressors();

    return blosc2_H5Filter;
}
