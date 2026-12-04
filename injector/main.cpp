#include "mapper.hpp"
#include <tlhelp32.h>

// ibm-inject <process.exe | pid> <module.dll>

namespace {

struct handle {
    HANDLE value = nullptr;

    ~handle() {
        if (value && value != INVALID_HANDLE_VALUE) {
            CloseHandle(value);
        }
    }
};

void say(const char* text, DWORD stream = STD_OUTPUT_HANDLE) {
    DWORD written;
    WriteFile(
        GetStdHandle(stream), text, static_cast<DWORD>(__builtin_strlen(text)), &written, nullptr);
}

void say_number(DWORD value, DWORD stream = STD_OUTPUT_HANDLE) {
    char number[16];
    char* end = number + sizeof(number);
    *--end = '\0';
    *--end = '\n';
    do {
        *--end = static_cast<char>('0' + value % 10);
        value /= 10;
    } while (value);
    *--end = ' ';
    say(end, stream);
}

int fail(const char* what, DWORD error = GetLastError()) {
    say("[-] ", STD_ERROR_HANDLE);
    say(what, STD_ERROR_HANDLE);
    say_number(error, STD_ERROR_HANDLE);
    return 1;
}

DWORD find_pid(const wchar_t* name) {
    handle snapshot{CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0)};
    if (snapshot.value == INVALID_HANDLE_VALUE) {
        return 0;
    }
    handle parents{CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0)};
    if (parents.value == INVALID_HANDLE_VALUE) {
        return 0;
    }
    DWORD found = 0;
    PROCESSENTRY32W entry;
    entry.dwSize = sizeof(entry);
    for (BOOL ok = Process32FirstW(snapshot.value, &entry); ok;
        ok = Process32NextW(snapshot.value, &entry)) {
        if (!lstrcmpiW(entry.szExeFile, name)) {
            const auto candidate = entry;
            PROCESSENTRY32W parent;
            parent.dwSize = sizeof(parent);
            bool is_child = false;
            for (BOOL more = Process32FirstW(parents.value, &parent); more;
                more = Process32NextW(parents.value, &parent)) {
                if (parent.th32ProcessID == candidate.th32ParentProcessID) {
                    is_child = !lstrcmpiW(parent.szExeFile, name);
                    break;
                }
            }
            if (!is_child) {
                if (found) {
                    SetLastError(ERROR_DUP_NAME);
                    return 0;
                }
                found = candidate.th32ProcessID;
            }
        }
    }
    if (!found) {
        SetLastError(ERROR_NOT_FOUND);
    }
    return found;
}

DWORD process_id(const wchar_t* text) {
    DWORD pid = 0;
    for (auto* cursor = text; *cursor; ++cursor) {
        if (*cursor < L'0' || *cursor > L'9') {
            return find_pid(text);
        }
        const DWORD digit = static_cast<DWORD>(*cursor - L'0');
        if (pid > (MAXDWORD - digit) / 10) {
            SetLastError(ERROR_INVALID_PARAMETER);
            return 0;
        }
        pid = pid * 10 + digit;
    }
    if (!pid) {
        SetLastError(ERROR_INVALID_PARAMETER);
    }
    return pid;
}

}

int wmain(int argc, wchar_t** argv) {
    if (argc != 3) {
        say("usage: ibm-inject <process.exe | pid> <module.dll>\n", STD_ERROR_HANDLE);
        return 1;
    }
    handle file{
        CreateFileW(argv[2], GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr)};
    if (file.value == INVALID_HANDLE_VALUE) {
        return fail("open module");
    }
    const DWORD pid = process_id(argv[1]);
    if (!pid) {
        return fail("target missing, use a PID");
    }
    say("[+] target PID");
    say_number(pid);
    handle process{OpenProcess(PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION |
            PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ | PROCESS_DUP_HANDLE,
        FALSE, pid)};
    if (!process.value) {
        return fail("OpenProcess");
    }
    bool resident = false;
    say("[+] mapping, waiting for dll return\n");
    const DWORD status = ibm::map_module(process.value, file.value, nullptr, 0, resident);
    if (status) {
        return fail("remote loader/dll", status);
    }
    say(resident ? "[+] mapped\n" : "[+] dll detached\n");
    return 0;
}
