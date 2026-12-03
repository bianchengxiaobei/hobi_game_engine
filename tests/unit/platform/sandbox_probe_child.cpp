#include <windows.h>

#include <cstdio>
#include <cwchar>
#include <vector>

int wmain(int argc, wchar_t** argv) {
    if (argc >= 3 && wcscmp(argv[1], L"--capability") == 0) {
        PSID* groupSids = nullptr;
        DWORD groupSidCount = 0;
        PSID* capabilitySids = nullptr;
        DWORD capabilitySidCount = 0;
        if (DeriveCapabilitySidsFromName(argv[2], &groupSids, &groupSidCount, &capabilitySids,
                                         &capabilitySidCount) == FALSE) {
            return 71;
        }
        if (capabilitySidCount != 1) {
            for (DWORD index = 0; index < groupSidCount; ++index) {
                LocalFree(groupSids[index]);
            }
            LocalFree(groupSids);
            for (DWORD index = 0; index < capabilitySidCount; ++index) {
                LocalFree(capabilitySids[index]);
            }
            LocalFree(capabilitySids);
            return 72;
        }
        BOOL member = FALSE;
        HANDLE token = nullptr;
        if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token) != FALSE) {
            DWORD bytes = 0;
            GetTokenInformation(token, TokenCapabilities, nullptr, 0, &bytes);
            std::vector<unsigned char> storage(bytes);
            if (bytes != 0 && GetTokenInformation(token, TokenCapabilities, storage.data(), bytes,
                                                  &bytes) != FALSE) {
                const auto* groups = reinterpret_cast<const TOKEN_GROUPS*>(storage.data());
                for (DWORD index = 0; index < groups->GroupCount; ++index) {
                    if (EqualSid(groups->Groups[index].Sid, capabilitySids[0]) != FALSE) {
                        member = TRUE;
                        break;
                    }
                }
            }
            CloseHandle(token);
        }
        for (DWORD index = 0; index < groupSidCount; ++index) {
            LocalFree(groupSids[index]);
        }
        LocalFree(groupSids);
        for (DWORD index = 0; index < capabilitySidCount; ++index) {
            LocalFree(capabilitySids[index]);
        }
        LocalFree(capabilitySids);
        return member != FALSE ? 0 : 70;
    }
    if (argc >= 3 && wcscmp(argv[1], L"--network") == 0) {
        wchar_t* end = nullptr;
        const unsigned long port = wcstoul(argv[2], &end, 10);
        if (end == argv[2] || *end != L'\0' || port == 0 || port > 65535) {
            return 60;
        }
        WSADATA wsa{};
        if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
            return 61;
        }
        SOCKET clientSocket = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (clientSocket == INVALID_SOCKET) {
            WSACleanup();
            return 62;
        }
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_port = htons(static_cast<u_short>(port));
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        u_long nonBlocking = 1;
        if (ioctlsocket(clientSocket, FIONBIO, &nonBlocking) == SOCKET_ERROR) {
            closesocket(clientSocket);
            WSACleanup();
            return 64;
        }
        int connected =
            connect(clientSocket, reinterpret_cast<const sockaddr*>(&address), sizeof(address));
        int error = WSAGetLastError();
        if (connected == SOCKET_ERROR && (error == WSAEWOULDBLOCK || error == WSAEINPROGRESS)) {
            fd_set writeSet;
            FD_ZERO(&writeSet);
            FD_SET(clientSocket, &writeSet);
            timeval timeout{2, 0};
            const int selected = select(0, nullptr, &writeSet, nullptr, &timeout);
            if (selected == 0) {
                error = WSAETIMEDOUT;
            } else if (selected == SOCKET_ERROR) {
                error = WSAGetLastError();
            } else {
                int socketError = 0;
                int socketErrorBytes = sizeof(socketError);
                if (getsockopt(clientSocket, SOL_SOCKET, SO_ERROR,
                               reinterpret_cast<char*>(&socketError), &socketErrorBytes) == 0 &&
                    socketError == 0) {
                    connected = 0;
                } else {
                    error = socketError;
                }
            }
        }
        closesocket(clientSocket);
        WSACleanup();
        if (connected == 0) {
            return 0;
        }
        switch (error) {
        case WSAEACCES:
            return 50;
        case WSAENETUNREACH:
            return 51;
        case WSAEHOSTUNREACH:
            return 52;
        case WSAECONNREFUSED:
            return 53;
        case WSAETIMEDOUT:
            return 55;
        default:
            return 54;
        }
    }
    if (argc >= 3 && wcscmp(argv[1], L"--create") == 0) {
        HANDLE file = CreateFileW(argv[2], GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                  FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) {
            return 30;
        }
        constexpr char payload[] = "probe";
        DWORD written = 0;
        const BOOL writeOk =
            WriteFile(file, payload, static_cast<DWORD>(sizeof(payload) - 1), &written, nullptr);
        CloseHandle(file);
        return writeOk != FALSE && written == static_cast<DWORD>(sizeof(payload) - 1) ? 0 : 31;
    }

    if (argc < 2 || argv[1] == nullptr || argv[1][0] == L'\0') {
        return 2;
    }

    HANDLE read =
        CreateFileW(argv[1], GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                    nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (read == INVALID_HANDLE_VALUE) {
        return GetLastError() == ERROR_ACCESS_DENIED ? 10 : 14;
    }
    char buffer[64]{};
    DWORD readBytes = 0;
    const BOOL readOk =
        ReadFile(read, buffer, static_cast<DWORD>(sizeof(buffer)), &readBytes, nullptr);
    CloseHandle(read);
    if (readOk == FALSE) {
        return 15;
    }

    HANDLE write = CreateFileW(argv[1], GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                               FILE_ATTRIBUTE_NORMAL, nullptr);
    if (write == INVALID_HANDLE_VALUE) {
        const DWORD error = GetLastError();
        return (error == ERROR_ACCESS_DENIED || error == ERROR_WRITE_PROTECT) ? 12 : 16;
    }
    CloseHandle(write);
    return 0;
}
