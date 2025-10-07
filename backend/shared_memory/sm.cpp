// shared_memory_win.cpp
// Comunicação via memória compartilhada (Windows API) + mutex + semáforos
// Modos: --init, --writer, --reader, --status, --cleanup
// Saída: JSON estruturado em stdout

#include <windows.h>
#include <iostream>
#include <string>
#include <sstream>
#include <chrono>
#include <iomanip>
#include <csignal>
#include <cstdint>
#include <cstring>
#include <algorithm>

static volatile bool g_running = true;
void sigint_handler(int){ g_running = false; }

// --- Funções utilitárias ---
std::string iso_now() {
    SYSTEMTIME st;
    GetLocalTime(&st);
    std::ostringstream oss;
    oss << std::setfill('0')
        << st.wYear << "-" << std::setw(2) << st.wMonth << "-" << std::setw(2) << st.wDay
        << "T" << std::setw(2) << st.wHour << ":" << std::setw(2) << st.wMinute
        << ":" << std::setw(2) << st.wSecond << "." << std::setw(3) << st.wMilliseconds;
    return oss.str();
}

void json_escape(const std::string& s, std::string& out){
    out.push_back('"');
    for(char c: s){
        switch(c){
            case '\\': out += "\\\\"; break;
            case '\"': out += "\\\""; break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            case '\t': out += "\\t";  break;
            default:
                if ((unsigned char)c < 0x20) {
                    char buf[8];
                    sprintf(buf, "\\u%04x", (unsigned char)c);
                    out += buf;
                } else out.push_back(c);
        }
    }
    out.push_back('"');
}

size_t safe_strnlen(const char* s, size_t max) {
    size_t i = 0;
    while (i < max && s[i]) ++i;
    return i;
}

// --- Estrutura da memória ---
#pragma pack(push,1)
struct ShmHeader {
    uint64_t capacity;
    uint64_t msg_size;
    uint64_t head;
    uint64_t tail;
    uint64_t seq;
    uint64_t items_count;
    uint64_t spaces_count;
    uint8_t  initialized;
    uint8_t  pad[7];
};
#pragma pack(pop)

struct IPCHandles {
    HANDLE hMap = nullptr;
    void*  view = nullptr;
    HANDLE hMutex = nullptr;
    HANDLE hItems = nullptr;
    HANDLE hSpaces = nullptr;
};

// --- Helpers ---
std::wstring wname(const std::string& base, const std::string& suffix=""){
    std::wstring w(base.begin(), base.end());
    return L"Global\\" + w + std::wstring(suffix.begin(), suffix.end());
}

// --- Inicialização ---
bool open_ipc(const std::string& base, uint64_t cap, uint64_t msz, IPCHandles& ipc, bool create){
    size_t total = sizeof(ShmHeader) + cap*msz;

    if (create){
        ipc.hMap = CreateFileMappingW(INVALID_HANDLE_VALUE,nullptr,PAGE_READWRITE,
                                      (DWORD)(total>>32),(DWORD)total,wname(base).c_str());
        if (!ipc.hMap) return false;
        ipc.view = MapViewOfFile(ipc.hMap, FILE_MAP_ALL_ACCESS,0,0,total);
        ShmHeader* hdr = (ShmHeader*)ipc.view;
        memset(hdr,0,sizeof(ShmHeader));
        hdr->capacity=cap; hdr->msg_size=msz; hdr->spaces_count=cap; hdr->initialized=1;
        ipc.hMutex  = CreateMutexW(nullptr,FALSE,wname(base,"_MUTEX").c_str());
        ipc.hItems  = CreateSemaphoreW(nullptr,0,(LONG)cap,wname(base,"_ITEMS").c_str());
        ipc.hSpaces = CreateSemaphoreW(nullptr,(LONG)cap,(LONG)cap,wname(base,"_SPACES").c_str());
    } else {
        ipc.hMap = OpenFileMappingW(FILE_MAP_ALL_ACCESS,FALSE,wname(base).c_str());
        if (!ipc.hMap) return false;
        ipc.view = MapViewOfFile(ipc.hMap,FILE_MAP_ALL_ACCESS,0,0,0);
        ShmHeader* hdr = (ShmHeader*)ipc.view;
        if (!hdr->initialized) return false;
        ipc.hMutex  = OpenMutexW(SYNCHRONIZE,FALSE,wname(base,"_MUTEX").c_str());
        ipc.hItems  = OpenSemaphoreW(SYNCHRONIZE|SEMAPHORE_MODIFY_STATE,FALSE,wname(base,"_ITEMS").c_str());
        ipc.hSpaces = OpenSemaphoreW(SYNCHRONIZE|SEMAPHORE_MODIFY_STATE,FALSE,wname(base,"_SPACES").c_str());
    }
    return ipc.hMap && ipc.view && ipc.hMutex && ipc.hItems && ipc.hSpaces;
}

void close_ipc(IPCHandles& ipc){
    if (ipc.view) UnmapViewOfFile(ipc.view);
    if (ipc.hMap) CloseHandle(ipc.hMap);
    if (ipc.hMutex) CloseHandle(ipc.hMutex);
    if (ipc.hItems) CloseHandle(ipc.hItems);
    if (ipc.hSpaces) CloseHandle(ipc.hSpaces);
    ipc = {};
}

// --- Writer ---
bool write_msg(IPCHandles& ipc,const std::string& msg){
    ShmHeader* hdr=(ShmHeader*)ipc.view;
    char* data=(char*)ipc.view+sizeof(ShmHeader);
    WaitForSingleObject(ipc.hSpaces,INFINITE);
    WaitForSingleObject(ipc.hMutex,INFINITE);
    size_t idx=hdr->head%hdr->capacity;
    char* slot=data+idx*hdr->msg_size;
    memset(slot,0,hdr->msg_size);
    size_t n=std::min(msg.size(),(size_t)hdr->msg_size-1);
    memcpy(slot,msg.data(),n);
    hdr->head=(hdr->head+1)%hdr->capacity;
    hdr->seq++; hdr->items_count++; hdr->spaces_count--;
    ReleaseMutex(ipc.hMutex);
    ReleaseSemaphore(ipc.hItems,1,nullptr);
    std::string out="{\"event\":\"write\",\"time\":\""+iso_now()+"\",\"msg\":";
    std::string esc; json_escape(msg,esc); out+=esc; out+="}\n";
    std::cout<<out; return true;
}

// --- Reader ---
bool read_msg(IPCHandles& ipc){
    ShmHeader* hdr=(ShmHeader*)ipc.view;
    char* data=(char*)ipc.view+sizeof(ShmHeader);
    WaitForSingleObject(ipc.hItems,INFINITE);
    WaitForSingleObject(ipc.hMutex,INFINITE);
    size_t idx=hdr->tail%hdr->capacity;
    char* slot=data+idx*hdr->msg_size;
    std::string msg(slot,safe_strnlen(slot,hdr->msg_size));
    hdr->tail=(hdr->tail+1)%hdr->capacity;
    hdr->items_count--; hdr->spaces_count++;
    ReleaseMutex(ipc.hMutex);
    ReleaseSemaphore(ipc.hSpaces,1,nullptr);
    std::string out="{\"event\":\"read\",\"time\":\""+iso_now()+"\",\"msg\":";
    std::string esc; json_escape(msg,esc); out+=esc; out+="}\n";
    std::cout<<out; return true;
}

// --- Status ---
void status_ipc(IPCHandles& ipc){
    ShmHeader* hdr=(ShmHeader*)ipc.view;
    std::ostringstream o;
    o<<"{\"event\":\"status\",\"time\":\""<<iso_now()<<"\","
     <<"\"capacity\":"<<hdr->capacity<<",\"msg_size\":"<<hdr->msg_size
     <<",\"head\":"<<hdr->head<<",\"tail\":"<<hdr->tail
     <<",\"seq\":"<<hdr->seq<<",\"items\":"<<hdr->items_count
     <<",\"spaces\":"<<hdr->spaces_count<<"}\n";
    std::cout<<o.str();
}

// --- Main ---
int main(int argc,char** argv){
    std::signal(SIGINT,sigint_handler);
    std::string mode; std::string msg; std::string name="IPC_SHM";
    for(int i=1;i<argc;i++){
        std::string a=argv[i];
        if(a=="--init") mode="init";
        else if(a=="--writer") mode="writer";
        else if(a=="--reader") mode="reader";
        else if(a=="--status") mode="status";
        else if(a=="--cleanup") mode="cleanup";
        else if(a=="--message" && i+1<argc) msg=argv[++i];
        else if(a=="--name" && i+1<argc) name=argv[++i];
    }

    IPCHandles ipc;
    if(mode=="init"){
        if(open_ipc(name,8,256,ipc,true)){ status_ipc(ipc); close_ipc(ipc); }
    }
    else if(mode=="writer"){
        if(open_ipc(name,8,256,ipc,false)){ write_msg(ipc,msg.empty()?"default":msg); close_ipc(ipc);}
    }
    else if(mode=="reader"){
        if(open_ipc(name,8,256,ipc,false)){ read_msg(ipc); close_ipc(ipc);}
    }
    else if(mode=="status"){
        if(open_ipc(name,8,256,ipc,false)){ status_ipc(ipc); close_ipc(ipc);}
    }
    else if(mode=="cleanup"){
        // basta fechar todos os handles → sistema limpa
        std::cout<<"{\"event\":\"cleanup\",\"time\":\""<<iso_now()<<"\"}\n";
    }
    else {
        std::cerr<<"Uso: "<<argv[0]<<" --init|--writer|--reader|--status|--cleanup [--message txt] [--name NAME]\n";
    }
}
