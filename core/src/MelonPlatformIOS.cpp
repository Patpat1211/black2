#ifdef LEGEND_WITH_MELONDS

#include "MelonDSiOSBridge.h"
#include "Platform.h"

#include <chrono>
#include <condition_variable>
#include <cstdarg>
#include <cstdio>
#include <mutex>
#include <string>
#include <thread>

namespace melonDS::Platform {

struct FileHandle {
    FILE* fp = nullptr;
};

struct Thread {
    std::thread handle;
};

struct Semaphore {
    std::mutex mtx;
    std::condition_variable cv;
    int count = 0;
};

struct Mutex {
    std::mutex mtx;
};

struct DynamicLibrary {};

void SignalStop(StopReason /*reason*/, void* /*userdata*/) {}

std::string GetLocalFilePath(const std::string& filename) {
    return filename;
}

FileHandle* OpenFile(const std::string& path, FileMode mode) {
    const bool read = (mode & FileMode::Read) != 0;
    const bool write = (mode & FileMode::Write) != 0;
    const bool preserve = (mode & FileMode::Preserve) != 0;
    const bool noCreate = (mode & FileMode::NoCreate) != 0;
    const bool append = (mode & FileMode::Append) != 0;

    const char* fmode = "rb";
    if (append) {
        fmode = read ? "a+b" : "ab";
    } else if (read && write) {
        fmode = (preserve || noCreate) ? "r+b" : "w+b";
    } else if (write) {
        fmode = "wb";
    }

    FILE* fp = std::fopen(path.c_str(), fmode);
    if (!fp && read && write && preserve && !noCreate) {
        fp = std::fopen(path.c_str(), "w+b");
    }
    if (!fp) return nullptr;
    auto* h = new FileHandle();
    h->fp = fp;
    return h;
}

FileHandle* OpenLocalFile(const std::string& path, FileMode mode) {
    return OpenFile(path, mode);
}

bool FileExists(const std::string& name) {
    FILE* fp = std::fopen(name.c_str(), "rb");
    if (!fp) return false;
    std::fclose(fp);
    return true;
}

bool LocalFileExists(const std::string& name) {
    return FileExists(name);
}

bool CheckFileWritable(const std::string& filepath) {
    FILE* fp = std::fopen(filepath.c_str(), "ab");
    if (!fp) return false;
    std::fclose(fp);
    return true;
}

bool CheckLocalFileWritable(const std::string& filepath) {
    return CheckFileWritable(filepath);
}

bool CloseFile(FileHandle* file) {
    if (!file) return false;
    int res = file->fp ? std::fclose(file->fp) : 0;
    delete file;
    return res == 0;
}

bool IsEndOfFile(FileHandle* file) {
    return !file || !file->fp || std::feof(file->fp) != 0;
}

bool FileReadLine(char* str, int count, FileHandle* file) {
    return file && file->fp && std::fgets(str, count, file->fp) != nullptr;
}

bool FileSeek(FileHandle* file, s64 offset, FileSeekOrigin origin) {
    if (!file || !file->fp) return false;
    int whence = SEEK_SET;
    switch (origin) {
        case FileSeekOrigin::Start: whence = SEEK_SET; break;
        case FileSeekOrigin::Current: whence = SEEK_CUR; break;
        case FileSeekOrigin::End: whence = SEEK_END; break;
    }
    return std::fseek(file->fp, static_cast<long>(offset), whence) == 0;
}

void FileRewind(FileHandle* file) {
    if (file && file->fp) {
        std::rewind(file->fp);
    }
}

u64 FileRead(void* data, u64 size, u64 count, FileHandle* file) {
    if (!file || !file->fp) return 0;
    return static_cast<u64>(std::fread(data, static_cast<size_t>(size), static_cast<size_t>(count), file->fp));
}

bool FileFlush(FileHandle* file) {
    if (!file || !file->fp) return false;
    return std::fflush(file->fp) == 0;
}

u64 FileWrite(const void* data, u64 size, u64 count, FileHandle* file) {
    if (!file || !file->fp) return 0;
    return static_cast<u64>(std::fwrite(data, static_cast<size_t>(size), static_cast<size_t>(count), file->fp));
}

u64 FileWriteFormatted(FileHandle* file, const char* fmt, ...) {
    if (!file || !file->fp || !fmt) return 0;
    va_list args;
    va_start(args, fmt);
    int written = std::vfprintf(file->fp, fmt, args);
    va_end(args);
    return written > 0 ? static_cast<u64>(written) : 0;
}

u64 FileLength(FileHandle* file) {
    if (!file || !file->fp) return 0;
    long cur = std::ftell(file->fp);
    std::fseek(file->fp, 0, SEEK_END);
    long end = std::ftell(file->fp);
    std::fseek(file->fp, cur, SEEK_SET);
    return end > 0 ? static_cast<u64>(end) : 0;
}

void Log(LogLevel /*level*/, const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    std::vfprintf(stderr, fmt, args);
    va_end(args);
}

Thread* Thread_Create(std::function<void()> func) {
    auto* t = new Thread();
    t->handle = std::thread(std::move(func));
    return t;
}

void Thread_Free(Thread* thread) {
    if (!thread) return;
    if (thread->handle.joinable()) thread->handle.join();
    delete thread;
}

void Thread_Wait(Thread* thread) {
    if (thread && thread->handle.joinable()) thread->handle.join();
}

Semaphore* Semaphore_Create() {
    return new Semaphore();
}

void Semaphore_Free(Semaphore* sema) {
    delete sema;
}

void Semaphore_Reset(Semaphore* sema) {
    if (!sema) return;
    std::lock_guard<std::mutex> lock(sema->mtx);
    sema->count = 0;
}

void Semaphore_Wait(Semaphore* sema) {
    if (!sema) return;
    std::unique_lock<std::mutex> lock(sema->mtx);
    sema->cv.wait(lock, [&] { return sema->count > 0; });
    --sema->count;
}

bool Semaphore_TryWait(Semaphore* sema, int timeout_ms) {
    if (!sema) return false;
    std::unique_lock<std::mutex> lock(sema->mtx);
    if (timeout_ms <= 0) {
        if (sema->count > 0) {
            --sema->count;
            return true;
        }
        return false;
    }
    if (sema->cv.wait_for(lock, std::chrono::milliseconds(timeout_ms), [&] { return sema->count > 0; })) {
        --sema->count;
        return true;
    }
    return false;
}

void Semaphore_Post(Semaphore* sema, int count) {
    if (!sema) return;
    {
        std::lock_guard<std::mutex> lock(sema->mtx);
        sema->count += count;
    }
    sema->cv.notify_all();
}

Mutex* Mutex_Create() {
    return new Mutex();
}

void Mutex_Free(Mutex* mutex) {
    delete mutex;
}

void Mutex_Lock(Mutex* mutex) {
    if (mutex) mutex->mtx.lock();
}

void Mutex_Unlock(Mutex* mutex) {
    if (mutex) mutex->mtx.unlock();
}

bool Mutex_TryLock(Mutex* mutex) {
    return mutex && mutex->mtx.try_lock();
}

void Sleep(u64 usecs) {
    std::this_thread::sleep_for(std::chrono::microseconds(usecs));
}

u64 GetMSCount() {
    return static_cast<u64>(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()
        ).count()
    );
}

u64 GetUSCount() {
    return static_cast<u64>(
        std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now().time_since_epoch()
        ).count()
    );
}

void WriteNDSSave(const u8* /*savedata*/, u32 /*savelen*/, u32 /*writeoffset*/, u32 /*writelen*/, void* userdata) {
    if (userdata) {
        // Mark dirty for debounced flush (~1.5s) instead of synchronously rewriting 512 KB on every 256-byte SPI page!
        auto* bridge = static_cast<legend::MelonDSiOSBridge*>(userdata);
        bridge->NotifySaveWritten();
    }
}

void WriteGBASave(const u8* /*savedata*/, u32 /*savelen*/, u32 /*writeoffset*/, u32 /*writelen*/, void* /*userdata*/) {}
void WriteFirmware(const Firmware& /*firmware*/, u32 /*writeoffset*/, u32 /*writelen*/, void* /*userdata*/) {}
void WriteDateTime(int /*year*/, int /*month*/, int /*day*/, int /*hour*/, int /*minute*/, int /*second*/, void* /*userdata*/) {}

void MP_Begin(void* /*userdata*/) {}
void MP_End(void* /*userdata*/) {}
int MP_SendPacket(u8* /*data*/, int /*len*/, u64 /*timestamp*/, void* /*userdata*/) { return 0; }
int MP_RecvPacket(u8* /*data*/, u64* /*timestamp*/, void* /*userdata*/) { return 0; }
int MP_SendCmd(u8* /*data*/, int /*len*/, u64 /*timestamp*/, void* /*userdata*/) { return 0; }
int MP_SendReply(u8* /*data*/, int /*len*/, u64 /*timestamp*/, u16 /*aid*/, void* /*userdata*/) { return 0; }
int MP_SendAck(u8* /*data*/, int /*len*/, u64 /*timestamp*/, void* /*userdata*/) { return 0; }
int MP_RecvHostPacket(u8* /*data*/, u64* /*timestamp*/, void* /*userdata*/) { return 0; }
u16 MP_RecvReplies(u8* /*data*/, u64 /*timestamp*/, u16 /*aidmask*/, void* /*userdata*/) { return 0; }

int Net_SendPacket(u8* /*data*/, int /*len*/, void* /*userdata*/) { return 0; }
int Net_RecvPacket(u8* /*data*/, void* /*userdata*/) { return 0; }

void Camera_Start(int /*num*/, void* /*userdata*/) {}
void Camera_Stop(int /*num*/, void* /*userdata*/) {}
void Camera_CaptureFrame(int /*num*/, u32* /*frame*/, int /*width*/, int /*height*/, bool /*yuv*/, void* /*userdata*/) {}

bool Addon_KeyDown(KeyType /*type*/, void* /*userdata*/) { return false; }
void Addon_RumbleStart(u32 /*len*/, void* /*userdata*/) {}
void Addon_RumbleStop(void* /*userdata*/) {}
float Addon_MotionQuery(MotionQueryType /*type*/, void* /*userdata*/) { return 0.0f; }

DynamicLibrary* DynamicLibrary_Load(const char* /*lib*/) { return nullptr; }
void DynamicLibrary_Unload(DynamicLibrary* /*lib*/) {}
void* DynamicLibrary_LoadFunction(DynamicLibrary* /*lib*/, const char* /*name*/) { return nullptr; }

} // namespace melonDS::Platform

#endif
