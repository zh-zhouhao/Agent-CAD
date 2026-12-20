#pragma once
#include "protocol.h"
#include <Windows.h>

namespace pythonoda::oda::ipc
{
// 一个请求对应一个响应。直接阻塞读写匿名管道，调试器暂停宿主时不依赖 Qt 事件循环。
struct Disconnected
{
};

inline void receive(HANDLE pipe, void *dest, DWORD size)
{
    auto *bytes = static_cast<char *>(dest);
    while (size)
    {
        DWORD count = 0;
        if (!ReadFile(pipe, bytes, size, &count, nullptr) || !count)
            throw Disconnected{};
        bytes += count;
        size -= count;
    }
}

inline QByteArray readPacket(HANDLE pipe)
{
    quint32 length;
    receive(pipe, &length, sizeof(length));
    if (!length || length > maxPacket)
        throw Disconnected{};
    QByteArray bytes(int(length), Qt::Uninitialized);
    receive(pipe, bytes.data(), length);
    return bytes;
}

inline void send(HANDLE pipe, const void *src, DWORD size)
{
    auto *bytes = static_cast<const char *>(src);
    while (size)
    {
        DWORD count = 0;
        if (!WriteFile(pipe, bytes, size, &count, nullptr) || !count)
            throw Disconnected{};
        bytes += count;
        size -= count;
    }
}

inline void writePacket(HANDLE pipe, const QByteArray &data)
{
    const quint32 length = data.size();
    send(pipe, &length, sizeof(length));
    send(pipe, data.constData(), length);
}

} // namespace pythonoda::oda::ipc
