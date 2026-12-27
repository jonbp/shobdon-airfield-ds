// Platform layer for the headless melonDS frontend (no internet, camera or mic; local wireless between the consoles of one run).
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <mutex>
#include <thread>

#include "Platform.h"
#include "net/LocalMP.h"

static melonDS::LocalMP* air;                                // the wireless link; NULL while there is one console only
void linkSetup(int consoles)
{
    if (consoles < 2) return;
    air = new melonDS::LocalMP();
    air->SetRecvTimeout(getenv("AIRWAIT") ? atoi(getenv("AIRWAIT")) : 60);     // real milliseconds a console waits for another to catch up
}
static std::atomic<bool> heard[16];
bool linkHeard(int inst) { return heard[inst].exchange(false); }
void linkLeave(int inst) { if (air) air->End(inst); }

namespace melonDS::Platform
{
void SignalStop(StopReason r, void*) { printf("!! emulator stop, reason %d\n", (int)r); }

std::string GetLocalFilePath(const std::string& f) { return f; }
FileHandle* OpenFile(const std::string& path, FileMode mode)
{
    FILE* f = (mode & Write) && !(mode & Preserve) ? nullptr : fopen(path.c_str(), (mode & Write) ? "rb+" : "rb");       // (an SD card keeps what is on it)
    return (FileHandle*)(f || !(mode & Write) || (mode & NoCreate) ? f : fopen(path.c_str(), "wb+"));
}
FileHandle* OpenLocalFile(const std::string& path, FileMode mode) { return OpenFile(path, mode); }
bool FileExists(const std::string& n) { FILE* f = fopen(n.c_str(), "rb"); if (f) fclose(f); return f; }
bool LocalFileExists(const std::string& n) { return FileExists(n); }
bool CheckFileWritable(const std::string&) { return false; }
bool CheckLocalFileWritable(const std::string&) { return false; }
bool CloseFile(FileHandle* f) { return fclose((FILE*)f) == 0; }
bool IsEndOfFile(FileHandle* f) { return feof((FILE*)f); }
bool FileReadLine(char* s, int n, FileHandle* f) { return fgets(s, n, (FILE*)f); }
u64 FilePosition(FileHandle* f) { return ftell((FILE*)f); }
bool FileSeek(FileHandle* f, s64 o, FileSeekOrigin w)
{
    return fseek((FILE*)f, o, w == FileSeekOrigin::Start ? SEEK_SET : w == FileSeekOrigin::Current ? SEEK_CUR : SEEK_END) == 0;
}
void FileRewind(FileHandle* f) { rewind((FILE*)f); }
u64 FileRead(void* d, u64 s, u64 c, FileHandle* f) { return fread(d, s, c, (FILE*)f); }
bool FileFlush(FileHandle* f) { return fflush((FILE*)f) == 0; }
u64 FileWrite(const void* d, u64 s, u64 c, FileHandle* f) { u64 n = fwrite(d, s, c, (FILE*)f); fflush((FILE*)f); return n; }       // (the runner leaves without closing anything)
u64 FileWriteFormatted(FileHandle* f, const char* fmt, ...)
{
    va_list a; va_start(a, fmt); int r = vfprintf((FILE*)f, fmt, a); va_end(a); return r;
}
u64 FileLength(FileHandle* f)
{
    long p = ftell((FILE*)f); fseek((FILE*)f, 0, SEEK_END); long n = ftell((FILE*)f); fseek((FILE*)f, p, SEEK_SET); return n;
}

void Log(LogLevel level, const char* fmt, ...)
{
    va_list a; va_start(a, fmt); vprintf(fmt, a); va_end(a);
}

Thread* Thread_Create(std::function<void()> f) { return (Thread*)new std::thread(f); }
void Thread_Free(Thread* t) { auto* s = (std::thread*)t; if (s->joinable()) s->detach(); delete s; }
void Thread_Wait(Thread* t) { auto* s = (std::thread*)t; if (s->joinable()) s->join(); }

struct Sem { std::mutex m; std::condition_variable c; int n = 0; };
Semaphore* Semaphore_Create() { return (Semaphore*)new Sem; }
void Semaphore_Free(Semaphore* s) { delete (Sem*)s; }
void Semaphore_Reset(Semaphore* s) { auto* q = (Sem*)s; std::lock_guard l(q->m); q->n = 0; }
void Semaphore_Wait(Semaphore* s) { auto* q = (Sem*)s; std::unique_lock l(q->m); q->c.wait(l, [&] { return q->n > 0; }); q->n--; }
bool Semaphore_TryWait(Semaphore* s, int ms)
{
    auto* q = (Sem*)s; std::unique_lock l(q->m);
    if (!q->c.wait_for(l, std::chrono::milliseconds(ms), [&] { return q->n > 0; })) return false;
    q->n--; return true;
}
void Semaphore_Post(Semaphore* s, int n) { auto* q = (Sem*)s; { std::lock_guard l(q->m); q->n += n; } q->c.notify_all(); }

Mutex* Mutex_Create() { return (Mutex*)new std::mutex; }
void Mutex_Free(Mutex* m) { delete (std::mutex*)m; }
void Mutex_Lock(Mutex* m) { ((std::mutex*)m)->lock(); }
void Mutex_Unlock(Mutex* m) { ((std::mutex*)m)->unlock(); }
bool Mutex_TryLock(Mutex* m) { return ((std::mutex*)m)->try_lock(); }

void Sleep(u64 us) { std::this_thread::sleep_for(std::chrono::microseconds(us)); }
static auto t0 = std::chrono::steady_clock::now();
u64 GetMSCount() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count(); }
u64 GetUSCount() { return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count(); }

void WriteNDSSave(const u8*, u32, u32, u32, void*) {}
void WriteGBASave(const u8*, u32, u32, u32, void*) {}
void WriteFirmware(const Firmware&, u32, u32, void*) {}
void WriteDateTime(int, int, int, int, int, int, void*) {}
#define WHO ((int)(intptr_t)who)
void MP_Begin(void* who) { if (air) air->Begin(WHO); }
void MP_End(void* who) { if (air) air->End(WHO); }
int MP_SendPacket(u8* d, int n, u64 t, void* who) { return air ? air->SendPacket(WHO, d, n, t) : 0; }
int MP_RecvPacket(u8* d, u64* t, void* who) { return air ? air->RecvPacket(WHO, d, t) : 0; }
int MP_SendCmd(u8* d, int n, u64 t, void* who) { return air ? air->SendCmd(WHO, d, n, t) : 0; }
int MP_SendReply(u8* d, int n, u64 t, u16 aid, void* who) { return air ? air->SendReply(WHO, d, n, t, aid) : 0; }
int MP_SendAck(u8* d, int n, u64 t, void* who) { return air ? air->SendAck(WHO, d, n, t) : 0; }
int MP_RecvHostPacket(u8* d, u64* t, void* who) { heard[WHO] = true; return air ? air->RecvHostPacket(WHO, d, t) : 0; }
u16 MP_RecvReplies(u8* d, u64 t, u16 mask, void* who) { return air ? air->RecvReplies(WHO, d, t, mask) : 0; }
int Net_SendPacket(u8*, int, void*) { return 0; }
int Net_RecvPacket(u8*, void*) { return 0; }
void Camera_Start(int, void*) {}
void Camera_Stop(int, void*) {}
void Camera_CaptureFrame(int, u32*, int, int, bool, void*) {}
void Mic_Start(void*) {}
void Mic_Stop(void*) {}
int Mic_ReadInput(s16*, int, void*) { return 0; }
AACDecoder* AAC_Init() { return nullptr; }
void AAC_DeInit(AACDecoder*) {}
bool AAC_Configure(AACDecoder*, int, int) { return false; }
bool AAC_DecodeFrame(AACDecoder*, const void*, int, void*, int) { return false; }
bool Addon_KeyDown(KeyType, void*) { return false; }
void Addon_RumbleStart(u32, void*) {}
void Addon_RumbleStop(void*) {}
float Addon_MotionQuery(MotionQueryType, void*) { return 0; }
DynamicLibrary* DynamicLibrary_Load(const char*) { return nullptr; }
void DynamicLibrary_Unload(DynamicLibrary*) {}
void* DynamicLibrary_LoadFunction(DynamicLibrary*, const char*) { return nullptr; }
}
