// Reference 42.1
    int ProbeRecord(NVNcommandBuffer* cmd, NVNbufferAddress gpu, int max) {
        int n = 0;
        for (int i = 1; i < resCount && n < max; i++, n++) {
            const Res& r = res[i];
            if (!r.used) continue;
            const NVNbufferAddress dst = gpu + (size_t)n * PROBE_BYTES;
            if (r.buffer) { nvn.CommandBufferCopyBufferToBuffer(cmd, r.addr, dst, r.bytes < PROBE_BYTES ? r.bytes : PROBE_BYTES, 0); continue; }
            const NVNtexture* t = r.external ? r.ext : &r.tex;
            if (!t) continue;
            const int w = (int)r.desc.width, h = r.desc.height ? (int)r.desc.height : 1;
            const int bpp = Bpp(r.desc.format);
            int cw = (int)(PROBE_BYTES / bpp); if (cw > 64) cw = 64; if (cw > w) cw = w;
            const NVNcopyRegion line{(w - cw) / 2, h / 2, 0, cw, 1, 1};
            nvn.CommandBufferCopyTextureToBuffer(cmd, t, nullptr, &line, dst, 0);
        }
        return n;
    }
    void ProbeLog(const uint8_t* cpu, int count) {
        for (int i = 1, n = 0; i < resCount && n < count; i++, n++) {
            const Res& r = res[i];
            if (!r.used) continue;
            const uint8_t* p = cpu + (size_t)n * PROBE_BYTES;
            size_t bytes;
            if (r.buffer) bytes = r.bytes < PROBE_BYTES ? r.bytes : PROBE_BYTES;
            else { const int w = (int)r.desc.width, bpp = Bpp(r.desc.format); int cw = (int)(PROBE_BYTES / bpp); if (cw > 64) cw = 64; if (cw > w) cw = w; bytes = (size_t)cw * bpp; }
            size_t nz = 0;
            for (size_t k = 0; k < bytes; k++) nz += p[k] != 0;
            XLOG("fg: probe res %2d %-40s %s %4ux%-4u fmt %2d: nonzero %3lu of %3lu bytes, first %02x%02x%02x%02x %02x%02x%02x%02x\n", i,
                 r.external ? "(external)" : r.name, r.buffer ? "buf" : "tex", (unsigned)r.desc.width, (unsigned)r.desc.height, (int)r.desc.format,
                 (unsigned long)nz, (unsigned long)bytes, p[0], p[1], p[2], p[3], p[4], p[5], p[6], p[7]);
        }
    }

