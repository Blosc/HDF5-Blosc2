/*
    Copyright (C) 2026  The Blosc Developers <blosc@blosc.org>
    https://blosc.org
    License: BSD 3-Clause (see LICENSE.txt)

    Test that the filter refuses chunks which do not match its filter values.

    The datasets are created before the filter is registered, so that HDF5
    keeps the given filter values, and the chunks are written directly.
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hdf5.h"
#include "../src/blosc2_filter.h"
#include "b2nd.h"

#define FILENAME "test_damaged_chunks.h5"
#define N 100
#define NITEMS (N * N)

static int64_t data[NITEMS];
static int64_t data_out[NITEMS];

/* Create a dataset with a single chunk that holds the given frame. */
static int write_dataset(hid_t fid, const char *name, size_t cd_nelmts,
                         const unsigned cd_values[], const uint8_t *frame, int64_t frame_len) {
    const hsize_t shape[] = {N, N};
    const hsize_t offset[] = {0, 0};
    hid_t sid = H5Screate_simple(2, shape, NULL);
    hid_t plist = H5Pcreate(H5P_DATASET_CREATE);
    H5Pset_chunk(plist, 2, shape);
    H5Pset_filter(plist, FILTER_BLOSC2, H5Z_FLAG_OPTIONAL, cd_nelmts, cd_values);
    hid_t dset = H5Dcreate2(fid, name, H5T_NATIVE_INT64, sid, H5P_DEFAULT, plist, H5P_DEFAULT);
    herr_t r = H5Dwrite_chunk(dset, H5P_DEFAULT, 0, offset, (size_t)frame_len, frame);
    H5Dclose(dset);
    H5Pclose(plist);
    H5Sclose(sid);
    return r < 0 ? -1 : 0;
}

/* Write the first bytes of data as a B2ND array with the given item size. */
static int write_b2nd(hid_t fid, const char *name, size_t cd_nelmts,
                      const unsigned cd_values[], int32_t typesize) {
    const int64_t shape[] = {N, N};
    const int32_t chunkshape[] = {N, N};
    const int32_t blockshape[] = {N / 2, N / 2};
    blosc2_cparams cparams = BLOSC2_CPARAMS_DEFAULTS;
    cparams.typesize = typesize;
    blosc2_storage storage = {.contiguous=true, .cparams=&cparams};
    b2nd_context_t *ctx = b2nd_create_ctx(&storage, 2, shape, chunkshape, blockshape,
                                          NULL, 0, NULL, 0);
    b2nd_array_t *array = NULL;
    uint8_t *frame = NULL;
    int64_t frame_len;
    bool needs_free = false;
    int r = -1;
    if (b2nd_from_cbuffer(ctx, &array, data, (int64_t)NITEMS * typesize) >= 0
        && b2nd_to_cframe(array, &frame, &frame_len, &needs_free) >= 0) {
        r = write_dataset(fid, name, cd_nelmts, cd_values, frame, frame_len);
    }
    if (needs_free) free(frame);
    if (array) b2nd_free(array);
    b2nd_free_ctx(ctx);
    return r;
}

/* Write a super-chunk that has no chunks. */
static int write_empty_schunk(hid_t fid, const char *name, size_t cd_nelmts,
                              const unsigned cd_values[]) {
    blosc2_storage storage = {.contiguous=true};
    blosc2_schunk *schunk = blosc2_schunk_new(&storage);
    uint8_t *frame = NULL;
    bool needs_free = false;
    int64_t frame_len = blosc2_schunk_to_buffer(schunk, &frame, &needs_free);
    int r = -1;
    if (frame_len > 0) {
        r = write_dataset(fid, name, cd_nelmts, cd_values, frame, frame_len);
    }
    if (needs_free) free(frame);
    blosc2_schunk_free(schunk);
    return r;
}

/* Return 0 if reading the dataset succeeds or fails as expected. */
static int check(hid_t fid, const char *name, bool valid) {
    herr_t r;
    hid_t dset = H5Dopen2(fid, name, H5P_DEFAULT);
    memset(data_out, 0, sizeof(data_out));
    H5E_BEGIN_TRY {
        r = H5Dread(dset, H5T_NATIVE_INT64, H5S_ALL, H5S_ALL, H5P_DEFAULT, data_out);
    } H5E_END_TRY
    H5Dclose(dset);
    bool ok = valid ? (r >= 0 && memcmp(data, data_out, sizeof(data)) == 0) : r < 0;
    printf("%s: %s, %s\n", name, r < 0 ? "refused" : "read", ok ? "ok" : "FAILED");
    return ok ? 0 : 1;
}

int main(void) {
    /* Revision, block size, item size, chunk size, level, shuffle, codec, rank, chunk shape */
    const unsigned good[] = {1, 0, 8, 8 * NITEMS, 5, 1, BLOSC_BLOSCLZ, 2, N, N};
    /* The chunk size only fits items of one byte. */
    const unsigned small[] = {1, 0, 8, NITEMS, 5, 1, BLOSC_BLOSCLZ, 2, N, N};
    int nerrors = 0;

    for (int i = 0; i < NITEMS; i++) {
        data[i] = i;
    }

    blosc2_init();
    /* HDF5 must not load an installed plugin while the datasets are created. */
    H5PLset_loading_state(0);

    hid_t fid = H5Fcreate(FILENAME, H5F_ACC_TRUNC, H5P_DEFAULT, H5P_DEFAULT);
    /* With 7 filter values the filter does not know the rank and the chunk shape. */
    if (fid < 0
        || write_b2nd(fid, "valid", 10, good, 8) < 0
        || write_b2nd(fid, "valid, no rank", 7, good, 8) < 0
        || write_b2nd(fid, "item size", 10, good, 1) < 0
        || write_b2nd(fid, "item size, no rank", 7, good, 1) < 0
        || write_b2nd(fid, "item size, small chunk size", 10, small, 1) < 0
        || write_b2nd(fid, "small chunk size", 10, small, 8) < 0
        || write_empty_schunk(fid, "no chunks", 10, good) < 0) {
        fprintf(stderr, "Cannot write the test file\n");
        return 1;
    }
    H5Fclose(fid);

    if (register_blosc2(NULL, NULL) < 0) {
        fprintf(stderr, "Cannot register the filter\n");
        return 1;
    }

    fid = H5Fopen(FILENAME, H5F_ACC_RDONLY, H5P_DEFAULT);
    nerrors += check(fid, "valid", true);
    nerrors += check(fid, "valid, no rank", true);
    nerrors += check(fid, "item size", false);
    nerrors += check(fid, "item size, no rank", false);
    nerrors += check(fid, "item size, small chunk size", false);
    nerrors += check(fid, "small chunk size", false);
    nerrors += check(fid, "no chunks", false);
    H5Fclose(fid);

    blosc2_destroy();
    return nerrors > 0 ? 1 : 0;
}
