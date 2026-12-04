#pragma once

#include "script.hpp"

namespace ibm::blink {

class canvas {
public:
    canvas(document& page, element& node) : engine_(*page.engine_) {
        if (!node.is_element() || node.document_id() != page.id()) {
            return;
        }
        text tag{engine_, u"canvas"};
        if (!engine_.at<bool (*)(const void*, const void*)>(engine_.build_.html_tag)(
                &node.node_, &tag.impl_)) {
            return;
        }
        alignas(8) uint8_t attributes[192]{};
        *reinterpret_cast<uintptr_t*>(attributes) =
            engine_.module_.base + engine_.build_.canvas_attrs_vtable;
        attributes[8] = attributes[9] = attributes[160] = attributes[168] = 1;
        *reinterpret_cast<int*>(attributes + 180) = 2;
        void* raw_document =
            engine_.at<void* (*)(const void*)>(engine_.build_.unwrap_document)(&page.node_);
        void* execution =
            engine_.at<void* (*)(const void*)>(engine_.build_.execution_context)(raw_document);
        text kind{engine_, u"2d"};
        context_ = engine_.at<void* (*)(void*, void*, const void*, const void*)>(
            engine_.build_.canvas_context)(node.raw(), execution, &kind.impl_, attributes);
    }

    canvas(const canvas&) = delete;

    [[nodiscard]] explicit operator bool() const {
        return context_ != nullptr;
    }

    void fill_rect(double x, double y, double width, double height) {
        if (*this) {
            engine_.at<void (*)(void*, double, double, double, double)>(engine_.build_.fill_rect)(
                recorder(), x, y, width, height);
        }
    }

    void clear(double x, double y, double width, double height) {
        if (*this) {
            engine_.at<void (*)(void*, double, double, double, double)>(engine_.build_.clear_rect)(
                recorder(), x, y, width, height);
        }
    }

    void begin_path() {
        if (*this) {
            engine_.at<void (*)(void*)>(engine_.build_.begin_path)(recorder());
        }
    }

    void move_to(double x, double y) {
        if (*this) {
            engine_.at<void (*)(void*, double, double)>(engine_.build_.move_to)(recorder(), x, y);
        }
    }

    void line_to(double x, double y) {
        if (*this) {
            engine_.at<void (*)(void*, double, double)>(engine_.build_.line_to)(recorder(), x, y);
        }
    }

    void stroke() {
        if (*this) {
            engine_.at<void (*)(void*)>(engine_.build_.stroke)(recorder());
        }
    }

    void line_width(double width) {
        if (*this) {
            engine_.at<void (*)(void*, double)>(engine_.build_.line_width)(recorder(), width);
        }
    }

    bool fill_style(const char16_t* value) {
        return style(value, engine_.build_.fill_style);
    }

    bool stroke_style(const char16_t* value) {
        return style(value, engine_.build_.stroke_style);
    }

    void fill_text(const char16_t* value, double x, double y) {
        if (!*this) {
            return;
        }
        text input{engine_, value};
        engine_.at<void (*)(void*, const void*, double, double)>(engine_.build_.fill_text)(
            context_, &input.impl_, x, y);
    }

private:
    void* recorder() const {
        return static_cast<uint8_t*>(context_) + 248;
    }

    bool style(const char16_t* value, uint32_t function) {
        if (!*this) {
            return false;
        }
        script_engine::scope handles{engine_};
        if (!handles.isolate) {
            return false;
        }
        detail::exception_state error;

        engine_.at<void (*)(void*, void*, void*, void*)>(function)(
            recorder(), handles.isolate, handles.string(value), &error);
        return !error.had_exception && !handles.has_error();
    }

    const renderer& engine_;
    void* context_ = nullptr;
};
}
