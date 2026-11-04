#include "../include/rubi_probe.h"
#include "../include/rubi_fmt.h"

const int rubi_probe_partitions[RUBI_PROBE_PARTITIONS] = {1, 2, 4, 5, 8, 9, 11};

int rubi_probe_is_ppsspp(const RubiProbeOps *o, int args)
{
    uint32_t start, size, attr;
    return args == 0 && o->query(o->ctx, 1, &start, &size, &attr) < 0;
}

void rubi_probe(const RubiProbeOps *o, int ppsspp, const char *when)
{
    char line[160];
    int i;
    for (i = 0; i < RUBI_PROBE_PARTITIONS; i++) {
        int p = rubi_probe_partitions[i];
        int32_t total, largest;
        if (!ppsspp) {
            uint32_t start = 0, size = 0, attr = 0;
            int rc = o->query(o->ctx, p, &start, &size, &attr);
            if (rc < 0 || size == 0) {
                rubi_fmt(line, sizeof(line), "memprobe %s p%d: none (query %d, size %u)", when, p, rc, (unsigned)size);
                o->line(o->ctx, line);
                continue;
            }
            total = o->total_free(o->ctx, p);
            largest = o->max_free(o->ctx, p);
            rubi_fmt(line, sizeof(line), "memprobe %s p%d: size %u at 0x%08x attr %u, free %d, largest %d", when, p,
                     (unsigned)size, (unsigned)start, (unsigned)attr, (int)total, (int)largest);
        } else {
            total = o->total_free(o->ctx, p);
            largest = o->max_free(o->ctx, p);
            if (total < 0) {
                rubi_fmt(line, sizeof(line), "memprobe %s p%d: none (0x%08x)", when, p, (unsigned)total);
                o->line(o->ctx, line);
                continue;
            }
            rubi_fmt(line, sizeof(line), "memprobe %s p%d: free %d, largest %d", when, p, (int)total, (int)largest);
        }
        o->line(o->ctx, line);
    }
}
