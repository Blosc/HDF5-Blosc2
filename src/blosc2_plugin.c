/*
 * Dynamically loaded filter plugin for HDF5 blosc2 filter.
 *
 * For compiling, use:
 * $ h5cc -fPIC -shared blosc2_plugin.c blosc2_filter.c -o libH5Zblosc2.so -lblosc2
 *
 */


#include "blosc2_plugin.h"
#include "blosc2_filter_private.h"


H5PL_type_t H5PLget_plugin_type(void) { return H5PL_TYPE_FILTER; }


const void* H5PLget_plugin_info(void)
{

    const void *blosc2_H5Filter = NULL;

    /* Initialize blosc2, and do c-blosc2's lazy one-time setup here while HDF5 is still
     * serial */
    init_blosc2_threadsafe();

    /* Get pointer to filter struct */
    blosc2_H5Filter = blosc2_get_filter_struct();
    if (blosc2_H5Filter == NULL){
        PUSH_ERR("H5PLget_plugin_info", H5E_CANTGET, "Can't get blosc2 filter struct");
        return NULL;
    }

    return blosc2_H5Filter;
}
