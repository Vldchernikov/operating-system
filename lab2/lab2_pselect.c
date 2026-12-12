#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

static volatile sig_atomic_t hangup_pending;
static volatile sig_atomic_t stop_requested;

static void handle_signal(int number)
{
    if (number == SIGHUP) {
        hangup_pending = 1;
    } else {
        stop_requested = 1;
    }
}

static int prepare_signals(sigset_t *wait_mask)
{
    sigset_t blocked;
    sigemptyset(&blocked);
    sigaddset(&blocked, SIGHUP);
    sigaddset(&blocked, SIGINT);
    sigaddset(&blocked, SIGTERM);
    if (sigprocmask(SIG_BLOCK, &blocked, wait_mask) == -1) {
        perror("sigprocmask");
        return -1;
    }

    struct sigaction action = {0};
    action.sa_handler = handle_signal;
    sigemptyset(&action.sa_mask);
    if (sigaction(SIGHUP, &action, NULL) == -1 ||
        sigaction(SIGINT, &action, NULL) == -1 ||
        sigaction(SIGTERM, &action, NULL) == -1) {
        perror("sigaction");
        return -1;
    }

    sigdelset(wait_mask, SIGHUP);
    sigdelset(wait_mask, SIGINT);
    sigdelset(wait_mask, SIGTERM);
    return 0;
}

static int make_nonblocking(int fd)
{
    int flags = fcntl(fd, F_GETFL);
    if (flags == -1) {
        return -1;
    }
    return fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

static int open_listener(int port)
{
    int listener = socket(AF_INET, SOCK_STREAM, 0);
    if (listener == -1) {
        perror("socket");
        return -1;
    }
    if (listener >= FD_SETSIZE) {
        fprintf(stderr, "Дескриптор слушающего сокета превышает предел pselect.\n");
        close(listener);
        return -1;
    }

    struct sockaddr_in address = {
        .sin_family = AF_INET,
        .sin_port = htons(port),
        .sin_addr.s_addr = htonl(INADDR_LOOPBACK)
    };
    int reuse = 1;
    if (setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) == -1 ||
        make_nonblocking(listener) == -1 ||
        bind(listener, (const struct sockaddr *)&address, sizeof(address)) == -1 ||
        listen(listener, SOMAXCONN) == -1) {
        perror("Настройка слушающего сокета");
        close(listener);
        return -1;
    }
    return listener;
}

static int accept_client(int listener, int clients[], size_t *client_count)
{
    int fd = accept(listener, NULL, NULL);
    if (fd == -1) {
        if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR ||
            errno == ECONNABORTED) {
            return 0;
        }
        perror("accept");
        return -1;
    }
    if (fd >= FD_SETSIZE) {
        fprintf(stderr, "Подключение fd=%d отклонено из-за предела pselect.\n", fd);
        close(fd);
        return 0;
    }
    if (make_nonblocking(fd) == -1) {
        perror("fcntl");
        close(fd);
        return 0;
    }

    clients[*client_count] = fd;
    ++(*client_count);
    printf("Клиент подключился, fd=%d.\n", fd);
    return 0;
}

static bool read_client(int fd)
{
    char buffer[4096];
    ssize_t received = recv(fd, buffer, sizeof(buffer), 0);
    if (received > 0) {
        printf("Клиент fd=%d передал байт: %zd.\n", fd, received);
        return true;
    }
    if (received == 0) {
        printf("Клиент отключился, fd=%d.\n", fd);
        return false;
    }
    if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) {
        return true;
    }
    perror("recv");
    return false;
}

static int run_server(int listener, const sigset_t *wait_mask)
{
    int clients[FD_SETSIZE];
    size_t client_count = 0;
    int status = EXIT_SUCCESS;

    for (;;) {
        fd_set readable;
        FD_ZERO(&readable);
        FD_SET(listener, &readable);
        int max_fd = listener;
        for (size_t i = 0; i < client_count; ++i) {
            int fd = clients[i];
            FD_SET(fd, &readable);
            if (fd > max_fd) {
                max_fd = fd;
            }
        }

        int ready = pselect(max_fd + 1, &readable, NULL, NULL, NULL, wait_mask);
        int wait_error = errno;
        if (hangup_pending) {
            hangup_pending = 0;
            puts("Получен сигнал SIGHUP.");
        }
        if (stop_requested) {
            break;
        }
        if (ready == -1) {
            if (wait_error == EINTR) {
                continue;
            }
            errno = wait_error;
            perror("pselect");
            status = EXIT_FAILURE;
            break;
        }

        size_t remaining = 0;
        for (size_t i = 0; i < client_count; ++i) {
            int fd = clients[i];
            if (FD_ISSET(fd, &readable) && !read_client(fd)) {
                close(fd);
            } else {
                clients[remaining] = fd;
                ++remaining;
            }
        }
        client_count = remaining;
        if (FD_ISSET(listener, &readable) &&
            accept_client(listener, clients, &client_count) == -1) {
            status = EXIT_FAILURE;
            break;
        }
    }

    for (size_t i = 0; i < client_count; ++i) {
        close(clients[i]);
    }
    return status;
}

int main(int argc, char *argv[])
{
    long port = 8080;
    if (argc > 2) {
        fprintf(stderr, "Использование: %s [порт]\n", argv[0]);
        return EXIT_FAILURE;
    }
    if (argc == 2) {
        char *end;
        errno = 0;
        port = strtol(argv[1], &end, 10);
        if (errno != 0 || argv[1][0] < '0' || argv[1][0] > '9' ||
            *end != '\0' || port < 1 || port > 65535) {
            fprintf(stderr, "Укажите номер порта от 1 до 65535.\n");
            return EXIT_FAILURE;
        }
    }

    sigset_t wait_mask;
    if (prepare_signals(&wait_mask) == -1) {
        return EXIT_FAILURE;
    }
    int listener = open_listener((int)port);
    if (listener == -1) {
        return EXIT_FAILURE;
    }

    setvbuf(stdout, NULL, _IOLBF, 0);
    printf("Сервер слушает 127.0.0.1:%ld, PID=%ld.\n", port, (long)getpid());
    int status = run_server(listener, &wait_mask);
    close(listener);
    if (status == EXIT_SUCCESS) {
        puts("Сервер остановлен.");
    }
    return status;
}
