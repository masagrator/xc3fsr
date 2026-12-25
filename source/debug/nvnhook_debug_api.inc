// Reference 56.1
    const void* GpuToCpu(uint64_t gpu, size_t* bytesLeft) {
        static PFNNVNMEMORYPOOLMAPPROC map = nullptr;
        if (!map && realGetProcAddress) map = reinterpret_cast<PFNNVNMEMORYPOOLMAPPROC>(realGetProcAddress(nullptr, "nvnMemoryPoolMap"));
        if (!map) return nullptr;
        const NVNmemoryPool* pool = nullptr; uint64_t base = 0, size = 0;
        while (poolLock.test_and_set(std::memory_order_acquire)) {}
        for (int i = 0; i < poolCount; i++)
            if (!poolMap[i].died && gpu >= poolMap[i].gpu && gpu < poolMap[i].gpu + poolMap[i].size) { pool = poolMap[i].pool; base = poolMap[i].gpu; size = poolMap[i].size; break; }
        poolLock.clear(std::memory_order_release);
        if (!pool) return nullptr;
        const uint8_t* cpu = static_cast<const uint8_t*>(map(pool));
        if (!cpu) return nullptr;
        *bytesLeft = (size_t)(base + size - gpu);
        return cpu + (gpu - base);
    }

