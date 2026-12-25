// Reference 67.1
        bool LoadLooseShader(const char* name, const char* suffix, uint8_t* dst, uint32_t bytes, uint32_t crc) {
            char path[192];
            nnlibc::Snprintf(path, sizeof(path), XC3FSR_SD_DIR "/shaders/%s%s", name, suffix);
            nn::fs::FileHandle h;
            if (R_FAILED(nn::fs::OpenFile(&h, path, nn::fs::OpenMode_Read))) { XLOG("shader %s: missing\n", path); return false; }
            long size = 0;
            nn::fs::GetFileSize(&size, h);
            const bool sizeOk = size == (long)bytes;
            const bool read = sizeOk && R_SUCCEEDED(nn::fs::ReadFile(h, 0, dst, bytes));
            nn::fs::CloseFile(h);
            if (!sizeOk) { XLOG("shader %s: %ld bytes, this build expects %u (shaders from another version)\n", path, size, bytes); return false; }
            if (!read) { XLOG("shader %s: read failed\n", path); return false; }
            const uint32_t got = Crc32(dst, bytes);
            if (got != crc) { XLOG("shader %s: CRC32 %08x, this build expects %08x (shaders from another version)\n", path, got, crc); return false; }
            return true;
        }

