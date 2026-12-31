/*
    Copyright (C) 2026  The Blosc Developers <blosc@blosc.org>
    https://blosc.org
    License: BSD 3-Clause (see LICENSE.txt)

    Test that the filter refuses chunks which do not match its filter values,
    and that it still reads chunks which another filter has changed before.

    The datasets for the first part are created before the filter is registered,
    so that HDF5 keeps the given filter values, and the chunks are written directly.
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

/* Write the first bytes of data as a B2ND array of n x n items with the given size. */
static int write_b2nd(hid_t fid, const char *name, size_t cd_nelmts,
                      const unsigned cd_values[], int32_t typesize, int32_t n) {
    const int64_t shape[] = {n, n};
    const int32_t chunkshape[] = {n, n};
    const int32_t blockshape[] = {n / 2, n / 2};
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
    if (b2nd_from_cbuffer(ctx, &array, data, (int64_t)n * n * typesize) >= 0
        && b2nd_to_cframe(array, &frame, &frame_len, &needs_free) >= 0) {
        r = write_dataset(fid, name, cd_nelmts, cd_values, frame, frame_len);
    }
    if (needs_free) free(frame);
    if (array) b2nd_free(array);
    b2nd_free_ctx(ctx);
    return r;
}

/* Write a super-chunk with the first bytes of data, or without chunks if there are none. */
static int write_schunk(hid_t fid, const char *name, size_t cd_nelmts,
                        const unsigned cd_values[], int32_t nbytes) {
    blosc2_cparams cparams = BLOSC2_CPARAMS_DEFAULTS;
    cparams.typesize = sizeof(int64_t);
    blosc2_storage storage = {.contiguous=true, .cparams=&cparams};
    blosc2_schunk *schunk = blosc2_schunk_new(&storage);
    uint8_t *frame = NULL;
    bool needs_free = false;
    int64_t frame_len = -1;
    int r = -1;
    if (nbytes == 0 || blosc2_schunk_append_buffer(schunk, data, nbytes) >= 0) {
        frame_len = blosc2_schunk_to_buffer(schunk, &frame, &needs_free);
    }
    if (frame_len > 0) {
        r = write_dataset(fid, name, cd_nelmts, cd_values, frame, frame_len);
    }
    if (needs_free) free(frame);
    blosc2_schunk_free(schunk);
    return r;
}

/* Write data through the filter pipeline, with another filter before Blosc2.  Its output is what
 * Blosc2 compresses, so the size in the Blosc2 header is not the chunk size. */
static int write_pipeline(hid_t fid, const char *name, bool fletcher32) {
    const hsize_t shape[] = {N, N};
    hid_t sid = H5Screate_simple(2, shape, NULL);
    hid_t plist = H5Pcreate(H5P_DATASET_CREATE);
    H5Pset_chunk(plist, 2, shape);
    if (fletcher32) {
        H5Pset_fletcher32(plist);
    } else {
        H5Pset_scaleoffset(plist, H5Z_SO_INT, H5Z_SO_INT_MINBITS_DEFAULT);
    }
    H5Pset_filter(plist, FILTER_BLOSC2, H5Z_FLAG_MANDATORY, 0, NULL);
    hid_t dset = H5Dcreate2(fid, name, H5T_NATIVE_INT64, sid, H5P_DEFAULT, plist, H5P_DEFAULT);
    herr_t r = H5Dwrite(dset, H5T_NATIVE_INT64, H5S_ALL, H5S_ALL, H5P_DEFAULT, data);
    H5Dclose(dset);
    H5Pclose(plist);
    H5Sclose(sid);
    return r < 0 ? -1 : 0;
}

enum expected {
    READ,           /* the data is read */
    REFUSED,        /* reading fails */
    REFUSED_OR_ZERO /* reading fails (HDF5 >= 2.2.0), or the missing second half is zero */
};

/* Return 0 if reading the dataset gives the expected result. */
static int check(hid_t fid, const char *name, enum expected expected) {
    const size_t half = sizeof(data) / 2;
    hid_t dset = H5Dopen2(fid, name, H5P_DEFAULT);
    if (dset < 0) {
        printf("%s: cannot open, FAILED\n", name);
        return 1;
    }
    herr_t r;
    memset(data_out, 0xff, sizeof(data_out));
    H5E_BEGIN_TRY {
        r = H5Dread(dset, H5T_NATIVE_INT64, H5S_ALL, H5S_ALL, H5P_DEFAULT, data_out);
    } H5E_END_TRY
    H5Dclose(dset);

    bool ok = r < 0;
    if (expected == READ) {
        ok = r >= 0 && memcmp(data, data_out, sizeof(data)) == 0;
    } else if (expected == REFUSED_OR_ZERO && r >= 0) {
        ok = memcmp(data, data_out, half) == 0;
        for (int i = NITEMS / 2; i < NITEMS; i++) {
            ok = ok && data_out[i] == 0;
        }
    }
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
        data[i] = i + 1;
    }

    blosc2_init();
    /* HDF5 must not load an installed plugin while the datasets are created. */
    H5PLset_loading_state(0);

    hid_t fid = H5Fcreate(FILENAME, H5F_ACC_TRUNC, H5P_DEFAULT, H5P_DEFAULT);
    /* With 7 filter values the filter does not know the rank and the chunk shape. */
    if (fid < 0
        || write_b2nd(fid, "valid", 10, good, 8, N) < 0
        || write_b2nd(fid, "valid, no rank", 7, good, 8, N) < 0
        || write_b2nd(fid, "item size", 10, good, 1, N) < 0
        || write_b2nd(fid, "item size, no rank", 7, good, 1, N) < 0
        || write_b2nd(fid, "item size, small chunk size", 10, small, 1, N) < 0
        || write_b2nd(fid, "small chunk size", 10, small, 8, N) < 0
        || write_b2nd(fid, "small array, no rank", 7, good, 8, N / 10) < 0
        || write_schunk(fid, "not B2ND", 7, good, 8 * NITEMS) < 0
        || write_schunk(fid, "not B2ND, half a chunk", 7, good, 8 * NITEMS / 2) < 0
        || write_schunk(fid, "no chunks", 10, good, 0) < 0) {
        fprintf(stderr, "Cannot write the test file\n");
        return 1;
    }
    H5Fclose(fid);

    if (register_blosc2(NULL, NULL) < 0) {
        fprintf(stderr, "Cannot register the filter\n");
        return 1;
    }

    fid = H5Fopen(FILENAME, H5F_ACC_RDWR, H5P_DEFAULT);
    if (fid < 0
        || write_pipeline(fid, "after Fletcher32", true) < 0
        || write_pipeline(fid, "after scale-offset", false) < 0) {
        fprintf(stderr, "Cannot write with two filters\n");
        return 1;
    }
    H5Fclose(fid);

    fid = H5Fopen(FILENAME, H5F_ACC_RDONLY, H5P_DEFAULT);
    nerrors += check(fid, "valid", READ);
    nerrors += check(fid, "valid, no rank", READ);
    nerrors += check(fid, "item size", REFUSED);
    nerrors += check(fid, "item size, no rank", REFUSED);
    nerrors += check(fid, "item size, small chunk size", REFUSED);
    nerrors += check(fid, "small chunk size", REFUSED);
    nerrors += check(fid, "small array, no rank", REFUSED);
    nerrors += check(fid, "not B2ND", READ);
    nerrors += check(fid, "not B2ND, half a chunk", REFUSED_OR_ZERO);
    nerrors += check(fid, "no chunks", REFUSED);
    nerrors += check(fid, "after Fletcher32", READ);
    nerrors += check(fid, "after scale-offset", READ);
    H5Fclose(fid);
    remove(FILENAME);

    blosc2_destroy();
    return nerrors > 0 ? 1 : 0;
}
