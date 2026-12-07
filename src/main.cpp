#include <csignal>
#include <cstdlib>
#include <cstring>
#include <iostream>

#include "echo_server.h"

namespace {

// 用法：eventbus [--port N]，默认 9000。
uint16_t ParsePort(int argc, char** argv) {
  uint16_t port = 9000;
  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], "--port") == 0 && i + 1 < argc) {
      long v = std::strtol(argv[++i], nullptr, 10);
      if (v > 0 && v < 65536) {
        port = static_cast<uint16_t>(v);
      }
    }
  }
  return port;
}

}  // namespace

int main(int argc, char** argv) {
  // 对端断开后继续写 fd 会触发 SIGPIPE，默认行为是杀掉整个进程。
  // 代码里 send 已带 MSG_NOSIGNAL 防了一次，这里全局再兜底（双保险）。
  std::signal(SIGPIPE, SIG_IGN);

  uint16_t port = ParsePort(argc, argv);
  try {
    eeb::EchoServer server(port);
    std::cout << "eventbus listening on 0.0.0.0:" << port << std::endl;
    server.Run();
  } catch (const std::exception& e) {
    std::cerr << "fatal: " << e.what() << std::endl;
    return 1;
  }
  return 0;
}
