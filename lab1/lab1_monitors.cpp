#include <charconv>
#include <chrono>
#include <condition_variable>
#include <exception>
#include <iostream>
#include <mutex>
#include <optional>
#include <string_view>
#include <system_error>
#include <thread>

struct Event {
    int number;
    const char* text;
};

class Monitor {
public:
    bool publish(Event event) {
        std::unique_lock<std::mutex> lock(mutex_);
        while (slot_ && !closed_) {
            slot_free_.wait(lock);
        }
        if (closed_) {
            return false;
        }

        slot_ = event;
        event_ready_.notify_one();
        return true;
    }

    std::optional<Event> take() {
        std::unique_lock<std::mutex> lock(mutex_);
        while (!slot_ && !closed_) {
            event_ready_.wait(lock);
        }
        if (!slot_) {
            return std::nullopt;
        }

        Event event = *slot_;
        slot_.reset();
        slot_free_.notify_one();
        return event;
    }

    void close() {
        std::lock_guard<std::mutex> lock(mutex_);
        closed_ = true;
        event_ready_.notify_all();
        slot_free_.notify_all();
    }

private:
    std::mutex mutex_;
    std::condition_variable event_ready_;
    std::condition_variable slot_free_;
    std::optional<Event> slot_;
    bool closed_ = false;
};

int main(int argc, char* argv[]) {
    int count = 5;
    if (argc > 2) {
        std::cerr << "Использование: " << argv[0] << " [число событий]\n";
        return 1;
    }
    if (argc == 2) {
        const std::string_view argument(argv[1]);
        const char* end = argument.data() + argument.size();
        const auto result = std::from_chars(argument.data(), end, count);
        if (result.ec != std::errc{} || result.ptr != end || count <= 0) {
            std::cerr << "Укажите положительное целое число событий.\n";
            return 1;
        }
    }

    Monitor monitor;
    std::thread consumer;
    std::thread producer;

    try {
        consumer = std::thread([&monitor] {
            while (const auto event = monitor.take()) {
                std::cout << "Получено событие " << event->number
                          << ". " << event->text << std::endl;
            }
        });

        producer = std::thread([&monitor, count] {
            for (int index = 0; index < count; ++index) {
                if (index != 0) {
                    std::this_thread::sleep_for(std::chrono::seconds(1));
                }
                if (!monitor.publish({index + 1, "Сообщение поставщика"})) {
                    break;
                }
            }
            monitor.close();
        });
    } catch (const std::exception& error) {
        monitor.close();
        if (consumer.joinable()) {
            consumer.join();
        }
        std::cerr << "Не удалось создать поток. " << error.what() << '\n';
        return 1;
    }

    producer.join();
    consumer.join();
    return 0;
}
