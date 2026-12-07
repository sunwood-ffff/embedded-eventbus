#include "echo_server.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

namespace eeb {

EchoServer::EchoServer(uint16_t port) : port_(port) {}

EchoServer::~EchoServer() {
  if (listen_fd_ >= 0) {
    close(listen_fd_);
  }
}

int EchoServer::CreateListenSocket() const {
  // AF_INET + SOCK_STREAM：IPv4 的 TCP socket。
  // SOCK_NONBLOCK：之后的 accept/read/write 都不阻塞事件循环（W2 的前提）。
  // SOCK_CLOEXEC：进程 exec 时自动关闭该 fd，防止被子进程意外继承。
  int fd = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
  if (fd < 0) {
    throw std::runtime_error(std::string("socket: ") + std::strerror(errno));
  }

  // SO_REUSEADDR：重启服务时，旧连接若还处于 TIME_WAIT，
  // 允许立刻重新 bind 同一端口，否则要等约 60 秒（面试常问）。
  int reuse = 1;
  setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));

  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(port_);               // 端口转网络字节序（大端）
  addr.sin_addr.s_addr = htonl(INADDR_ANY);   // 监听本机所有网卡
  if (bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
    close(fd);
    throw std::runtime_error(std::string("bind: ") + std::strerror(errno));
  }

  // backlog=16：内核中"已完成三次握手、等待 accept"的队列长度。
  if (listen(fd, 16) < 0) {
    close(fd);
    throw std::runtime_error(std::string("listen: ") + std::strerror(errno));
  }
  return fd;
}

void EchoServer::Run() {
  listen_fd_ = CreateListenSocket();

  int epfd = epoll_create1(0);
  if (epfd < 0) {
    throw std::runtime_error(std::string("epoll_create1: ") + std::strerror(errno));
  }

  // 把监听 socket 挂进 epoll，关注"可读"（对监听 fd 而言 = 有新连接）。
  epoll_event ev{};
  ev.events = EPOLLIN;
  ev.data.fd = listen_fd_;
  if (epoll_ctl(epfd, EPOLL_CTL_ADD, listen_fd_, &ev) < 0) {
    throw std::runtime_error(std::string("epoll_ctl: ") + std::strerror(errno));
  }

  std::vector<epoll_event> events(64);
  while (true) {
    // 阻塞等待事件；timeout=-1 表示没有事件就一直休眠，不占用 CPU。
    int n = epoll_wait(epfd, events.data(), static_cast<int>(events.size()), -1);
    if (n < 0) {
      if (errno == EINTR) continue;  // 被信号打断不算错误，重来
      throw std::runtime_error(std::string("epoll_wait: ") + std::strerror(errno));
    }

    for (int i = 0; i < n; ++i) {
      if (events[i].data.fd == listen_fd_) {
        HandleAccept(epfd);
      } else {
        HandleClientData(epfd, events[i].data.fd);
      }
    }
  }
}

void EchoServer::HandleAccept(int epfd) {
  // LT 模式下只要还有连接没 accept，监听 fd 会一直报可读，
  // 所以循环 accept 到 EAGAIN，把队列一次收干净。
  while (true) {
    sockaddr_in peer{};
    socklen_t len = sizeof(peer);
    int fd = accept4(listen_fd_, reinterpret_cast<sockaddr*>(&peer), &len,
                     SOCK_NONBLOCK | SOCK_CLOEXEC);
    if (fd < 0) {
      if (errno == EAGAIN || errno == EWOULDBLOCK) break;  // 收干净了
      if (errno == EINTR) continue;
      throw std::runtime_error(std::string("accept4: ") + std::strerror(errno));
    }

    epoll_event cev{};
    cev.events = EPOLLIN;
    cev.data.fd = fd;
    epoll_ctl(epfd, EPOLL_CTL_ADD, fd, &cev);
  }
}

void EchoServer::HandleClientData(int epfd, int fd) {
  char buf[4096];
  while (true) {
    ssize_t n = read(fd, buf, sizeof(buf));
    if (n > 0) {
      // 回显：原样写回。
      // MSG_NOSIGNAL：对端已关闭时 send 不产生 SIGPIPE（否则进程直接被杀）。
      ssize_t off = 0;
      while (off < n) {
        ssize_t w = send(fd, buf + off, static_cast<size_t>(n - off), MSG_NOSIGNAL);
        if (w < 0) {
          if (errno == EINTR) continue;
          // W1 简化：发送缓冲区满（EAGAIN）时放弃本包并断开。
          // W2 引入写缓冲 + EPOLLOUT——这是面试高频追问点，届时补说明。
          break;
        }
        off += w;
      }
      if (off < n) break;  // 没发完 → 走底部清理
      continue;            // 本轮读完，继续读直到 EAGAIN / EOF
    }

    if (n == 0) {
      break;  // read 返回 0 = 对端正常关闭（收到 FIN）
    }

    // n < 0
    if (errno == EAGAIN || errno == EWOULDBLOCK) {
      return;  // 非阻塞 fd 数据读尽了，等下一次事件
    }
    if (errno == EINTR) {
      continue;
    }
    break;  // 其他错误（如 ECONNRESET，对端异常断连）→ 走清理
  }

  // 清理：先摘出 epoll 再 close。不摘的话，若其他地方还持有事件引用，
  // close 后可能命中复用的 fd（EBADF/串连接的经典坑）。
  epoll_ctl(epfd, EPOLL_CTL_DEL, fd, nullptr);
  close(fd);
}

}  // namespace eeb
