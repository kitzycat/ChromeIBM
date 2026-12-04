#pragma once

#include "blink.hpp"

namespace ibm::blink {

class script_engine {
public:
    enum class result_kind : uint32_t {
        json,
        undefined,
        exception,
        timeout,
        stale
    };

    struct result {
        DWORD status = ERROR_IO_PENDING;
        result_kind kind = result_kind::json;
        size_t length = 0;
    };

    class scope {
    public:
        scope(const scope&) = delete;
        scope& operator=(const scope&) = delete;

        explicit scope(const renderer& engine) : runtime(engine) {
            isolate = runtime.at<void* (*)()>(runtime.build_.isolate)();
            if (!isolate) {
                return;
            }
            auto* data = static_cast<uint8_t*>(isolate) + 0x228;
            storage[0] = isolate;
            storage[1] = *reinterpret_cast<void**>(data);
            storage[2] = *reinterpret_cast<void**>(data + 8);
            ++*reinterpret_cast<int*>(data + 16);
            runtime.at<void (*)(void*, void*)>(runtime.build_.try_construct)(caught, isolate);
        }

        ~scope() {
            if (!isolate) {
                return;
            }
            if (context) {
                runtime.at<void (*)(void*)>(runtime.build_.exit_context)(context);
            }
            runtime.at<void (*)(void*)>(runtime.build_.try_destroy)(caught);
            auto* data = static_cast<uint8_t*>(isolate) + 0x228;
            *reinterpret_cast<void**>(data) = storage[1];
            --*reinterpret_cast<int*>(data + 16);
            if (*reinterpret_cast<void**>(data + 8) != storage[2]) {
                *reinterpret_cast<void**>(data + 8) = storage[2];
                runtime.at<void (*)(void*, void*)>(runtime.build_.scope_extensions)(
                    storage, isolate);
            }
        }

        void enter(void* value) {
            context = value;
            if (context) {
                runtime.at<void (*)(void*)>(runtime.build_.enter_context)(context);
            }
        }

        void* string(const char16_t* source) {
            int length = 0;
            while (source[length]) {
                ++length;
            }
            void* out = nullptr;
            runtime.at<void (*)(void**, void*, const char16_t*, int, int)>(
                runtime.build_.v8_string)(&out, isolate, source, 0, length);
            return out;
        }

        bool has_error() const {
            return runtime.at<bool (*)(const void*)>(runtime.build_.has_caught)(caught);
        }

        void* exception() const {
            void* value = nullptr;
            runtime.at<void (*)(const void*, void**)>(runtime.build_.caught_exception)(
                caught, &value);
            return value;
        }

        void* isolate = nullptr;
        void* context = nullptr;

    private:
        const renderer& runtime;
        void* storage[3]{};
        alignas(8) uint8_t caught[48]{};
    };

    static result evaluate(const renderer& runtime, int document_id, const char16_t* source,
        char16_t* output, size_t capacity, DWORD timeout_ms = 5000) {
        task value{
            &runtime, document_id, source, output, capacity, timeout_ms ? timeout_ms : 1, {}};

        if (capacity) {
            output[0] = 0;
        }
        do {
            const DWORD status = runtime.on_main(run_task, &value);
            if (status) {
                value.outcome.status = status;
                break;
            }
            if (value.outcome.status == ERROR_IO_PENDING) {
                Sleep(10);
            }
        } while (value.outcome.status == ERROR_IO_PENDING);
        if (value.timer) {
            DeleteTimerQueueTimer(nullptr, value.timer, INVALID_HANDLE_VALUE);
        }
        value.cleanup = true;
        runtime.on_main(run_task, &value);
        return value.outcome;
    }

private:
    struct task {
        const renderer* engine;
        int document_id;
        const char16_t* source;
        char16_t* output;
        size_t capacity;
        DWORD timeout;
        result outcome;
        void* context = nullptr;
        void* promise = nullptr;
        void* isolate = nullptr;
        HANDLE timer = nullptr;
        volatile LONG expired = 0, running = 0, terminated = 0;
        bool cleanup = false;
    };

    struct visit_state {
        task* request;
        bool found = false;
    };

    static void* pin(const renderer& runtime, scope& handles, void* value) {
        return runtime.at<void* (*)(void*, uintptr_t)>(runtime.build_.globalize)(
            handles.isolate, *static_cast<uintptr_t*>(value));
    }

    static void serialize(task& request, scope& handles, void* context, void* value, bool error) {
        const auto& runtime = *request.engine;
        void* string = nullptr;
        if (value) {
            if (error) {
                runtime.at<void (*)(void*, void**, void*)>(runtime.build_.to_string)(
                    value, &string, context);
            } else {
                runtime.at<void (*)(void**, void*, void*, void*)>(runtime.build_.stringify)(
                    &string, context, value, nullptr);
            }
        }
        if (!string && !error && handles.has_error()) {
            value = handles.exception();
            error = true;
            if (value) {
                runtime.at<void (*)(void*, void**, void*)>(runtime.build_.to_string)(
                    value, &string, context);
            }
        }
        if (error) {
            request.outcome.kind = result_kind::exception;
        } else if (string) {
            request.outcome.kind = result_kind::json;
        } else {
            request.outcome.kind = result_kind::undefined;
        }
        request.outcome.status = error ? ERROR_INVALID_DATA : 0;
        if (string) {
            const int count = runtime.at<int (*)(const void*)>(runtime.build_.v8_length)(string);
            if (!error && count == 9) {
                char16_t marker[9];
                runtime.at<void (*)(const void*, void*, uint32_t, uint32_t, char16_t*, int)>(
                    runtime.build_.v8_write)(string, handles.isolate, 0, 9, marker, 0);
                size_t i = 0;
                while (i < 9 && marker[i] == u"undefined"[i]) {
                    ++i;
                }
                if (i == 9) {
                    request.outcome.kind = result_kind::undefined;
                    return;
                }
            }
            request.outcome.length = static_cast<size_t>(count);
            if (request.capacity) {
                const size_t length = request.outcome.length < request.capacity - 1
                    ? request.outcome.length
                    : request.capacity - 1;
                runtime.at<void (*)(const void*, void*, uint32_t, uint32_t, char16_t*, int)>(
                    runtime.build_.v8_write)(
                    string, handles.isolate, 0, static_cast<uint32_t>(length), request.output, 0);
                request.output[length] = 0;
            }
            if (!error && request.outcome.length >= request.capacity) {
                request.outcome.status = ERROR_INSUFFICIENT_BUFFER;
            }
        }
    }

    static void CALLBACK expire_task(void* data, BOOLEAN) {
        auto& request = *static_cast<task*>(data);
        InterlockedExchange(&request.expired, 1);
        if (InterlockedCompareExchange(&request.running, 0, 0)) {
            InterlockedExchange(&request.terminated, 1);
            request.engine->at<void (*)(void*)>(request.engine->build_.terminate)(request.isolate);
        }
    }

    static bool evaluate_document(document& page, void* data) {
        auto& visit = *static_cast<visit_state*>(data);
        auto& request = *visit.request;
        if (page.id() != request.document_id) {
            return true;
        }
        visit.found = true;
        const auto& runtime = *request.engine;
        scope handles{runtime};
        if (!handles.isolate) {
            request.outcome.status = ERROR_INVALID_STATE;
            return false;
        }
        request.isolate = handles.isolate;
        void* context = request.context;
        if (!context) {
            runtime.at<void (*)(void*, void**)>(runtime.build_.main_context)(page.frame_, &context);
        }
        if (!context) {
            request.outcome.status = ERROR_INVALID_STATE;
            return false;
        }
        handles.enter(context);
        if (!request.timer &&
            !CreateTimerQueueTimer(&request.timer, nullptr, expire_task, &request, request.timeout,
                0, WT_EXECUTEONLYONCE)) {
            request.outcome.status = GetLastError();
            return false;
        }
        InterlockedExchange(&request.running, 1);
        void* answer = request.promise;
        if (!answer && !InterlockedCompareExchange(&request.expired, 0, 0)) {
            void* source = handles.string(request.source);
            void* script = nullptr;
            runtime.at<void (*)(void**, void*, void*, void*)>(runtime.build_.compile)(
                &script, context, source, nullptr);
            if (script) {
                runtime.at<void (*)(void*, void**, void*)>(runtime.build_.run)(
                    script, &answer, context);
            }
        }
        if (!InterlockedCompareExchange(&request.expired, 0, 0)) {
            runtime.at<void (*)(void*)>(runtime.build_.checkpoint)(handles.isolate);
        }
        if (InterlockedCompareExchange(&request.expired, 0, 0)) {
            request.outcome.status = ERROR_TIMEOUT;
            request.outcome.kind = result_kind::timeout;
        } else if (handles.has_error()) {
            serialize(request, handles, context, handles.exception(), true);
        } else if (answer && runtime.at<bool (*)(const void*)>(runtime.build_.is_promise)(answer)) {
            const int state =
                runtime.at<int (*)(const void*)>(runtime.build_.promise_state)(answer);
            if (!state) {
                if (!request.promise) {
                    request.context = pin(runtime, handles, context);
                    request.promise = pin(runtime, handles, answer);
                }
            } else {
                void* resolved = nullptr;
                runtime.at<void (*)(const void*, void**)>(runtime.build_.promise_result)(
                    answer, &resolved);
                serialize(request, handles, context, resolved, state == 2);
            }
        } else {
            serialize(request, handles, context, answer, false);
        }
        InterlockedExchange(&request.running, 0);
        if (InterlockedCompareExchange(&request.expired, 0, 0)) {
            request.outcome.status = ERROR_TIMEOUT;
            request.outcome.kind = result_kind::timeout;
        }
        return false;
    }

    static DWORD run_task(void* data) {
        auto& request = *static_cast<task*>(data);
        const auto& engine = *request.engine;
        if (request.cleanup) {
            if (request.promise) {
                engine.at<void (*)(void*)>(engine.build_.dispose_global)(request.promise);
            }
            if (request.context) {
                engine.at<void (*)(void*)>(engine.build_.dispose_global)(request.context);
            }
            if (request.isolate && request.terminated) {
                engine.at<void (*)(void*)>(engine.build_.cancel_terminate)(request.isolate);
            }
            return 0;
        }
        visit_state state{&request};
        engine.for_each(evaluate_document, &state);
        if (!state.found) {
            request.outcome.status = ERROR_NOT_FOUND;
            request.outcome.kind = result_kind::stale;
        }
        return 0;
    }
};
}
