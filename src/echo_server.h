#pragma once

#include <cstdint>

namespace eeb {

// W1：epoll 回显服务器。
// 验收只要求单客户端，但实现走的是标准事件循环，天然支持多客户端。
// W2 计划：抽出 EventLoop + Connection 状态机，支持半包与写缓冲，
// 并补 epoll vs select/poll、LT vs ET 的设计说明（面试高频）。
class EchoServer {
 public:
  explicit EchoServer(uint16_t port);
  ~EchoServer();

  // 阻塞运行事件循环。
  // Ctrl+C 由 SIGINT 的默认行为终止进程（W2 接优雅退出）。
  void Run();

 private:
  int CreateListenSocket() const;
  void HandleAccept(int epfd);
  void HandleClientData(int epfd, int fd);

  uint16_t port_;
  int listen_fd_ = -1;
};

}  // namespace eeb
