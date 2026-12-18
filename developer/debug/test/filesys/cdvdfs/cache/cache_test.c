/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */
static unsigned checks, failures;
static void check(int okay, const char *message)
{
    checks++;
    if (!okay) { failures++; fprintf(stderr, "FAIL: %s\n", message); }
}
struct Fixture {
    CDROM cd;
    struct FakeProcess process;
    struct FakeVolume volume;
    struct CDVDBase global;
    SectorCacheSlot slots[14];
    UBYTE fallback[SCSI_BUFSIZE];
};
static void setup(struct Fixture *f, unsigned budget)
{
    memset(f, 0, sizeof(*f));
    f->process.pr_Task.tc_State = TS_WAIT;
    f->volume.read_end = 4096;
    f->global.DosProc = &f->process;
    f->global.g_volume = &f->volume;
    f->cd.global = &f->global;
    f->cd.cache_slots = f->slots;
    f->cd.buffer_io = f->fallback;
    f->cd.io_sector = -1;
    f->cd.buffers_cnt = 14;
    f->cd.buffer_sectors = 1;
    f->cd.split_cache = 1;
    f->cd.cache_reclaimed = 2;
    f->cd.cache_memory_type = MEMF_PUBLIC | MEMF_CHIP;
    for (int i = 0; i < 14; i++) {
        f->slots[i].current_sector = -1;
        f->slots[i].sector_count = i < 2 ? 2 : 1;
        f->slots[i].buffer_sector = i < 2 ? 0 : i - 2;
    }
    allocations_left = budget;
    io_count = bad_flags = largest_read = unguarded = fail_next = 0;
    f->volume.cd = &f->cd;
}
static void cleanup(struct Fixture *f)
{
    FreeVec(f->cd.buffer_data);
    FreeVec(f->cd.buffer_file2);
    check(!live_allocations, "all optional cache allocations are released");
}
static int read_sector(struct Fixture *f, long sector, int file)
{
    if (!Read_Chunk_Internal(&f->cd, sector, file)) return 0;
    if (f->cd.buffer_bytes < SCSI_BUFSIZE) return 0;
    for (unsigned i = 0; i < SCSI_BUFSIZE; i++)
        if (f->cd.buffer[i] != expected(sector, i)) return 0;
    return 1;
}
static void stream_test(unsigned direct, unsigned skip, unsigned budget)
{
    enum { batch = 150480, bytes = 2 * batch + 473 };
    struct Fixture f;
    struct FileRecord record = { 201, bytes, 0 };
    CDROM_OBJ file = { &f.global, &f.volume, &record, 0 };
    UBYTE *storage = malloc(bytes + 4);
    UBYTE *out = storage + 2 + skip;
    int valid = 1;

    setup(&f, budget);
    f.global.g_direct_sectors = direct;
    f.global.g_direct_mask = ~(IPTR)1;
    memset(storage, 0x5a, bytes + 4);
    check(Iso_Read_From_File(&file, (char *)out, batch) == batch &&
          Iso_Read_From_File(&file, (char *)out + batch, batch) == batch &&
          Iso_Read_From_File(&file, (char *)out + 2 * batch, batch) == 473 &&
          file.pos == bytes && Iso_Read_From_File(&file, (char *)out, 1) == 0,
          "stream returns both batches and a short final read at EOF");
    for (unsigned i = 0; i < bytes; ++i)
        valid &= out[i] == expected(201 + i / SCSI_BUFSIZE, i % SCSI_BUFSIZE);
    check(valid && out[-1] == 0x5a && out[bytes] == 0x5a,
          "stream preserves byte order, partial sectors and guard bytes");
    check(!unguarded && !f.cd.cache_io_busy, "drive I/O holds and releases cache guard");
    if (direct && !skip)
        check(io_count <= 10 && largest_read <= direct, "stream batches sectors within transfer limit");
    else
        check(largest_read <= 2, "unaligned or non-opted-in buffers use cache");
    cleanup(&f);
    free(storage);
}

static void stream_limits(void)
{
    struct Fixture f;
    struct FileRecord record = { 200, 21 * SCSI_BUFSIZE, 0 };
    CDROM_OBJ file = { &f.global, &f.volume, &record, 0 };
    UBYTE out[24 * SCSI_BUFSIZE];

    setup(&f, 2);
    f.global.g_direct_sectors = 6;
    f.global.g_direct_mask = ~(IPTR)0;
    f.volume.read_end = 221;
    memset(out, 0x5a, sizeof(out));
    check(Iso_Read_From_File(&file, (char *)out, sizeof(out)) == (int)record.data_length &&
          largest_read == 6 && io_count <= 5 && out[record.data_length] == 0x5a &&
          out[record.data_length - 1] == expected(220, SCSI_BUFSIZE - 1),
          "short device limit and odd volume end preserve the final sector");
    file.pos = 0;
    largest_read = 0;
    f.global.g_direct_mask = 0;
    check(Iso_Read_From_File(&file, (char *)out, sizeof(out)) == (int)record.data_length &&
          largest_read <= 2, "inaccessible caller buffer falls back to cache");
    cleanup(&f);
}

static void stream_error(void)
{
    struct Fixture f;
    struct FileRecord record = { 200, 65536, 0 };
    CDROM_OBJ file = { &f.global, &f.volume, &record, 0 };
    UBYTE out[65536];
    setup(&f, 2);
    f.global.g_direct_sectors = 32;
    f.global.g_direct_mask = ~(IPTR)0;
    fail_next = 1;
    check(Iso_Read_From_File(&file, (char *)out, sizeof(out)) == -1 &&
          file.pos == 0 && f.global.iso_errno == ISOERR_SCSI_ERROR &&
          !f.cd.cache_io_busy, "failed stream transfer preserves position and releases cache");
    cleanup(&f);
}

int main(void)
{
    struct Fixture f;
    int okay = 1;
    stream_test(32, 0, 2);
    stream_test(32, 0, 0);
    stream_test(32, 1, 2);
    stream_test(0, 0, 2);
    stream_error();
    stream_limits();
    setup(&f, 2);
    for (unsigned i = 0; i < 1000; i++)
        okay &= read_sector(&f, i & 1 ? 2119 : 2040, 1);
    check(okay, "alternating UFO-pattern reads return correct bytes");
    check(io_count == 2, "recovered cache avoids repeated physical seeks");
    check(f.cd.file_slots == 2, "both small file slots become usable again");
    check(!bad_flags, "recovery preserves DMA flags and prohibits expunging");
    check(read_sector(&f, 22, 0), "uncached metadata still reads correctly");
    unsigned old = io_count;
    check(read_sector(&f, 2040, 1) && io_count == old,
          "metadata reads do not evict the recovered file windows");
    f.cd.cache_io_busy = 1;
    check(CDCacheLowMemHandler(NULL, &f.cd, NULL) == MEM_DID_NOTHING,
          "in-flight I/O protects its buffers from reclamation");
    f.cd.cache_io_busy = 0;
    check(CDCacheLowMemHandler(NULL, &f.cd, NULL) == MEM_TRY_AGAIN &&
          !f.cd.buffer_file2 && f.cd.buffer_data,
          "recovered secondary cache remains reclaimable");
    check(CDCacheLowMemHandler(NULL, &f.cd, NULL) == MEM_TRY_AGAIN &&
          !f.cd.buffer_data, "recovered primary cache remains reclaimable");
    check(CDCacheLowMemHandler(NULL, &f.cd, NULL) == MEM_DID_NOTHING,
          "fully reclaimed cache stops retrying memory handlers");
    allocations_left = 2;
    old = io_count;
    check(read_sector(&f, 2119, 1) && read_sector(&f, 2040, 1) &&
          read_sector(&f, 2119, 1) && io_count == old + 2,
          "cache recovers after a second round of memory pressure");
    cleanup(&f);

    setup(&f, 0);
    check(read_sector(&f, 2040, 1), "allocation failure preserves fallback reads");
    old = io_count;
    check(read_sector(&f, 2040, 1) && io_count == old,
          "repeated fallback sector remains cached without free memory");
    check(!f.cd.buffer_data && !f.cd.buffer_file2 && !bad_flags,
          "failed recovery retains the no-expunge fallback");
    cleanup(&f);

    setup(&f, 1);
    check(read_sector(&f, 2040, 1) && f.cd.file_slots == 1,
          "partial recovery provides a usable primary slot");
    old = io_count;
    allocations_left = 1;
    check(read_sector(&f, 2119, 1) && f.cd.file_slots == 2,
          "secondary slot can recover later");
    check(read_sector(&f, 2040, 1) && io_count == old + 1,
          "secondary recovery preserves valid primary data");
    IO_Buffer(&f.cd);
    check(f.cd.io_sector == -1, "SCSI control use invalidates the fallback tag");
    cleanup(&f);

    setup(&f, 1);
    check(read_sector(&f, 2040, 1), "prepare primary cache before allocator wait");
    UBYTE *primary = f.cd.buffer_data;
    allocation_interrupt = CDCacheLowMemHandler;
    allocation_cd = &f.cd;
    allocations_left = 1;
    recovery_reclaimed = 0;
    check(read_sector(&f, 2119, 1) && !recovery_reclaimed &&
          primary && f.cd.buffer_data == primary,
          "concurrent memory pressure cannot reclaim a cache during recovery");
    check(!f.cd.cache_io_busy, "recovery releases its reclamation guard");
    allocation_interrupt = NULL;
    cleanup(&f);

    setup(&f, 2);
    f.cd.split_cache = 0;
    check(read_sector(&f, 2040, 1) && !f.cd.buffer_data && !live_allocations,
          "non-split configurations keep their original fallback path");
    cleanup(&f);
    printf("CDVDFS CACHE: %u/%u pass, %u failures (pointer size %zu)\n",
           checks - failures, checks, failures, sizeof(IPTR));
    return failures ? 20 : 0;
}
