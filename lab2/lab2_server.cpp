#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#include <fcntl.h>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cerrno>

namespace {

constexpr int kPortDefault = 8080;
constexpr size_t kBufSize = 4096;

volatile sig_atomic_t g_reload_req = 0;
volatile sig_atomic_t g_terminate = 0;

void signal_dispatcher(int sig) {
    if (sig == SIGHUP) {
        g_reload_req = 1;
    } else {
        g_terminate = 1;
    }
}

int port_from_string(const char *s) {
    char *tail = nullptr;
    errno = 0;
    long value = std::strtol(s, &tail, 10);
    if (errno != 0 || tail == s || *tail != '\0' || value < 1 || value > 65535)
        return -1;
    return static_cast<int>(value);
}

int create_listener(int port) {
    int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd == -1) {
        std::perror("socket");
        return -1;
    }

    int one = 1;
    if (::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one)) == -1) {
        std::perror("setsockopt");
        ::close(fd);
        return -1;
    }

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(static_cast<in_port_t>(port));

    if (::bind(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) == -1) {
        std::perror("bind");
        ::close(fd);
        return -1;
    }

    if (::listen(fd, SOMAXCONN) == -1) {
        std::perror("listen");
        ::close(fd);
        return -1;
    }

    int flags = ::fcntl(fd, F_GETFL, 0);
    if (flags == -1 || ::fcntl(fd, F_SETFL, flags | O_NONBLOCK) == -1) {
        std::perror("fcntl");
        ::close(fd);
        return -1;
    }

    return fd;
}

void format_peer(const sockaddr_in &peer, char *ipbuf, size_t ipbuf_len, unsigned short &port) {
    if (!::inet_ntop(AF_INET, &peer.sin_addr, ipbuf, static_cast<socklen_t>(ipbuf_len))) {
        std::snprintf(ipbuf, ipbuf_len, "?");
    }
    port = ntohs(peer.sin_port);
}

bool transient_accept_error(int error) {
    return error == EINTR || error == EAGAIN || error == EWOULDBLOCK ||
           error == ECONNABORTED || error == ENETDOWN || error == EPROTO ||
           error == ENOPROTOOPT || error == EHOSTDOWN || error == ENONET ||
           error == EHOSTUNREACH || error == EOPNOTSUPP || error == ENETUNREACH;
}

}

int main(int argc, char **argv) {
    int port = kPortDefault;
    if (argc > 2 || (argc == 2 && (port = port_from_string(argv[1])) == -1)) {
        std::fprintf(stderr, "Использование: %s [порт 1-65535]\n", argv[0]);
        return EXIT_FAILURE;
    }

    sigset_t to_block;
    sigemptyset(&to_block);
    sigaddset(&to_block, SIGHUP);
    sigaddset(&to_block, SIGTERM);
    sigaddset(&to_block, SIGINT);

    sigset_t saved_mask;
    if (::sigprocmask(SIG_BLOCK, &to_block, &saved_mask) == -1) {
        std::perror("sigprocmask");
        return EXIT_FAILURE;
    }

    sigset_t pselect_mask = saved_mask;
    sigdelset(&pselect_mask, SIGHUP);
    sigdelset(&pselect_mask, SIGTERM);
    sigdelset(&pselect_mask, SIGINT);

    struct sigaction sa{};
    sa.sa_handler = signal_dispatcher;
    sa.sa_mask = to_block;
    sa.sa_flags = 0;
    if (::sigaction(SIGHUP, &sa, nullptr) == -1 ||
        ::sigaction(SIGTERM, &sa, nullptr) == -1 ||
        ::sigaction(SIGINT, &sa, nullptr) == -1) {
        std::perror("sigaction");
        return EXIT_FAILURE;
    }

    int listener = create_listener(port);
    if (listener == -1) {
        return EXIT_FAILURE;
    }
    if (listener >= FD_SETSIZE) {
        std::fprintf(stderr, "Дескриптор %d не помещается в fd_set\n", listener);
        ::close(listener);
        return EXIT_FAILURE;
    }

    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    std::printf("Сервер слушает порт %d, PID %ld\n", port, static_cast<long>(::getpid()));

    int client_fd = -1;
    char buffer[kBufSize];
    int exit_status = EXIT_SUCCESS;

    while (!g_terminate) {
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(listener, &rfds);
        int max_fd = listener;

        if (client_fd != -1) {
            FD_SET(client_fd, &rfds);
            if (client_fd > max_fd) {
                max_fd = client_fd;
            }
        }

        const int ready = ::pselect(max_fd + 1, &rfds, nullptr, nullptr, nullptr, &pselect_mask);
        const int wait_error = errno;

        if (ready >= 0) {
            sigset_t blocked_mask;
            if (::sigprocmask(SIG_SETMASK, &pselect_mask, &blocked_mask) == -1 ||
                ::sigprocmask(SIG_SETMASK, &blocked_mask, nullptr) == -1) {
                std::perror("sigprocmask");
                exit_status = EXIT_FAILURE;
                break;
            }
        }

        if (g_reload_req) {
            g_reload_req = 0;
            std::printf("Получен сигнал SIGHUP\n");
        }
        if (g_terminate) {
            break;
        }

        if (ready == -1) {
            if (wait_error == EINTR) {
                continue;
            }
            errno = wait_error;
            std::perror("pselect");
            exit_status = EXIT_FAILURE;
            break;
        }

        if (client_fd != -1 && FD_ISSET(client_fd, &rfds)) {
            ssize_t got = ::recv(client_fd, buffer, sizeof(buffer), MSG_DONTWAIT);
            if (got > 0) {
                std::printf("Получено байт: %zd\n", got);
            } else if (got == 0) {
                std::printf("Клиент закрыл соединение\n");
                ::close(client_fd);
                client_fd = -1;
            } else if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
                std::perror("recv");
                ::close(client_fd);
                client_fd = -1;
            }
        }

        if (FD_ISSET(listener, &rfds)) {
            sockaddr_in peer{};
            socklen_t peer_len = sizeof(peer);
            int incoming = ::accept(listener, reinterpret_cast<sockaddr *>(&peer), &peer_len);
            if (incoming == -1) {
                if (!transient_accept_error(errno)) {
                    std::perror("accept");
                    exit_status = EXIT_FAILURE;
                    break;
                }
            } else {
                char ip[INET_ADDRSTRLEN];
                unsigned short peer_port = 0;
                format_peer(peer, ip, sizeof(ip), peer_port);

                std::printf("Новое соединение: %s:%u\n", ip,
                            static_cast<unsigned>(peer_port));

                if (incoming >= FD_SETSIZE) {
                    ::close(incoming);
                    std::printf("Соединение закрыто: дескриптор %d не помещается в fd_set\n",
                                incoming);
                } else if (client_fd == -1) {
                    client_fd = incoming;
                    std::printf("Соединение оставлено\n");
                } else {
                    ::close(incoming);
                    std::printf("Соединение закрыто: клиент уже есть\n");
                }
            }
        }
    }

    if (client_fd != -1) {
        ::close(client_fd);
    }
    ::close(listener);
    ::sigprocmask(SIG_SETMASK, &saved_mask, nullptr);
    std::printf("Завершение работы\n");
    return exit_status;
}
