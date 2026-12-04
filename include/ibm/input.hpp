#pragma once

#include "blink.hpp"

namespace ibm::input {
struct rectangle {
    float x = 0;
    float y = 0;
    float width = 0;
    float height = 0;
};

struct sink_id {
    uint32_t client = 0;
    uint32_t routing = 0;
};

struct target {
    sink_id sink;
    rectangle bounds;
    float screen_x = 0;
    float screen_y = 0;
    float view_width = 0;
    float view_height = 0;
    uint32_t focused = 0;
    uint32_t html_drag = 0;
};

class adapter {
public:
    static bool requires_desktop_drag(blink::element& element) {
        return desktop_drag(element);
    }

    static DWORD resolve(
        blink::document& page, blink::element* element, target& out, bool for_drag = false) {
        const auto& engine = *page.engine_;
        if (!page.active()) {
            return ERROR_NOT_FOUND;
        }
        void* widget = engine.at<void* (*)(void*)>(engine.build_.input_widget)(page.frame_);
        if (!widget) {
            return ERROR_NOT_FOUND;
        }
        out.sink = *engine.at<const sink_id* (*)(void*)>(engine.build_.input_sink)(widget);
        blink::element::rectangle view;
        engine.at<void (*)(void*, void*)>(engine.build_.input_view)(widget, &view);
        out.screen_x = static_cast<float>(view.x);
        out.screen_y = static_cast<float>(view.y);
        out.view_width = static_cast<float>(view.width);
        out.view_height = static_cast<float>(view.height);
        if (element) {
            if (!*element || !element->is_element() || element->document_id() != page.id()) {
                return ERROR_NOT_FOUND;
            }
            const auto layout = element->bounds();
            (void)layout;
            blink::element::rectangle visible;
            engine.at<void (*)(const void*, void*)>(engine.build_.input_visible)(
                &element->node_, &visible);
            rectangle pixels{static_cast<float>(visible.x), static_cast<float>(visible.y),
                static_cast<float>(visible.width), static_cast<float>(visible.height)};
            engine.at<void (*)(void*, rectangle*, const rectangle*)>(engine.build_.input_dips)(
                widget, &out.bounds, &pixels);
            if (out.bounds.width <= 0 || out.bounds.height <= 0) {
                return ERROR_INVALID_STATE;
            }
            blink::detail::node_storage focused;
            engine.at<void (*)(const void*, void*)>(engine.build_.input_focused)(
                &page.node_, &focused);
            out.focused = engine.at<void* (*)(const void*)>(engine.build_.unwrap_node)(&focused) ==
                element->raw();
            engine.at<void (*)(void*)>(engine.build_.reset_node)(&focused);
            if (for_drag) {
                out.html_drag = desktop_drag(*element);
            }
        }
        return out.sink.client && out.sink.routing ? 0 : ERROR_NOT_FOUND;
    }

    static DWORD probe(
        blink::document& page, float x, float y, int ancestor, bool for_drag, uint32_t& html_drag) {
        const auto& engine = *page.engine_;
        void* widget = engine.at<void* (*)(void*)>(engine.build_.input_widget)(page.frame_);
        if (!widget) {
            return ERROR_NOT_FOUND;
        }
        const rectangle dips{x, y, 0, 0};
        rectangle pixels;
        engine.at<void (*)(void*, rectangle*, const rectangle*)>(engine.build_.input_blink)(
            widget, &pixels, &dips);
        const float point[2] = {pixels.x, pixels.y};
        alignas(8) uint8_t hit[32]{};
        engine.at<void (*)(void*, void*, const void*)>(engine.build_.input_hit)(widget, hit, point);
        blink::detail::node_storage node;
        engine.at<void (*)(const void*, void*)>(engine.build_.input_hit_element)(hit, &node);
        engine.at<void (*)(void*)>(engine.build_.input_hit_reset)(hit);
        blink::element actual{engine, blink::element::raw_tag{},
            engine.at<void* (*)(const void*)>(engine.build_.unwrap_node)(&node)};
        engine.at<void (*)(void*)>(engine.build_.reset_node)(&node);
        if (!actual) {
            return ERROR_NOT_FOUND;
        }
        if (ancestor && !inside(actual, ancestor)) {
            return ERROR_RETRY;
        }
        if (for_drag) {
            html_drag = desktop_drag(actual) ||
                engine.at<bool (*)(const void*)>(engine.build_.input_selection)(page.frame_);
        }
        return 0;
    }

private:
    static bool inside(const blink::element& element, int ancestor, unsigned depth = 0) {
        if (element.id() == ancestor) {
            return true;
        }
        if (depth >= 64) {
            return false;
        }
        auto parent = element.parent_or_host();
        return parent && inside(parent, ancestor, depth + 1);
    }

    static bool desktop_drag(blink::element& element, unsigned depth = 0) {
        const auto& engine = *element.engine_;
        auto style = element.computed(u"-webkit-user-drag");
        auto draggable = element.attribute(u"draggable");
        if (!style.equals(u"none") && !draggable.equals(u"false")) {
            blink::text image{engine, u"img"}, link{engine, u"a"};
            const bool image_tag = engine.at<bool (*)(const void*, const void*)>(
                engine.build_.html_tag)(&element.node_, &image.impl_);
            const bool link_tag = engine.at<bool (*)(const void*, const void*)>(
                engine.build_.html_tag)(&element.node_, &link.impl_);
            if (style.equals(u"element") || draggable.equals(u"true") || image_tag ||
                (link_tag && !element.attribute(u"href").is_null())) {
                return true;
            }
        }
        if (depth >= 64) {
            return true;
        }
        auto parent = element.parent_or_host();
        return parent && parent.is_element() && desktop_drag(parent, depth + 1);
    }
};

namespace detail {
struct alignas(8) event {
    uintptr_t vtable = 0;
    float scale = 1;
    float translate_x = 0;
    float translate_y = 0;
    uint32_t padding = 0;
    int64_t timestamp = 0;
    int64_t queued = 0;
    int type = -1;
    int minimum = -1;
    int maximum = -1;
    int modifiers = 0;
    uint8_t latency[24]{};
    bool prevent_counting = false;
    uint8_t tail[7]{};
};

struct pointer {
    int id = 0x7fffffff;
    uint32_t force = 0x7fc00000;
    double tilt_x = 0;
    double tilt_y = 0;
    float tangential = 0;
    int twist = 0;
    int button = -1;
    int type = 1;
    int movement_x = 0;
    int movement_y = 0;
    bool raw = false;
    uint8_t padding[3]{};
    int device = -1;
    float x = 0;
    float y = 0;
    float screen_x = 0;
    float screen_y = 0;
};

struct mouse {
    event base;
    pointer point;
    int clicks = 0;
    int menu = 0;
};

struct wheel {
    mouse base;
    float dx = 0;
    float dy = 0;
    float ticks_x = 0;
    float ticks_y = 0;
    float accel_x = 1;
    float accel_y = 1;
    int phase = 0;
    int momentum = 0;
    int rails = 0;
    int dispatch = 0;
    int action = 1;
    bool synthetic_phase = false;
    uint8_t units = 1;
    uint8_t padding[2]{};
};

static_assert(
    sizeof(event) == 88 && sizeof(pointer) == 72 && sizeof(mouse) == 168 && sizeof(wheel) == 216);
static_assert(offsetof(mouse, point) == 88 && offsetof(wheel, dx) == 168);
}

class dispatcher {
public:
    explicit dispatcher(const blink::contract& build)
        : build_(build), module_(mem::module("chrome.dll")) {}

    DWORD focus(const target& target) const {
        return on_ui(target, focus_widget, nullptr);
    }

    DWORD mouse(const target& target, int type, float x, float y, int modifiers = 0,
        int button = -1, int clicks = 0, int movement_x = 0, int movement_y = 0) const {
        detail::mouse value;
        initialize(value.base, build_.input_mouse_vtable, type, 0, 5, modifiers);
        value.point.x = x;
        value.point.y = y;
        value.point.screen_x = target.screen_x + x;
        value.point.screen_y = target.screen_y + y;
        value.point.button = button;
        value.point.movement_x = movement_x;
        value.point.movement_y = movement_y;
        value.clicks = clicks;
        return on_ui(target, forward_mouse, &value);
    }

    DWORD wheel(
        const target& target, float x, float y, float dx, float dy, int modifiers = 0) const {
        detail::wheel value;
        initialize(value.base.base, build_.input_wheel_vtable, 6, 6, 6, modifiers);
        value.base.point.x = x;
        value.base.point.y = y;
        value.base.point.screen_x = target.screen_x + x;
        value.base.point.screen_y = target.screen_y + y;
        value.dx = -dx;
        value.dy = -dy;
        value.ticks_x = -dx / 120;
        value.ticks_y = -dy / 120;
        return on_ui(target, forward_wheel, &value);
    }

    DWORD key(const target& target, int virtual_key, int modifiers, bool up = false,
        bool character = false, uint32_t codepoint = 0) const {
        key_request value{virtual_key, modifiers, up, character, codepoint};

        return on_ui(target, forward_key, &value);
    }

private:
    struct key_request {
        int key;
        int mods;
        bool up;
        bool character;
        uint32_t codepoint;
    };

    struct dispatch_request {
        const dispatcher* dispatch;
        const ibm::input::target* destination;
        void (*function)(const dispatcher&, void*, void*);
        void* argument;
    };

    static void focus_widget(const dispatcher& dispatch, void* host, void*) {
        dispatch.at<void (*)(void*)>(dispatch.build_.input_focus)(host);
    }

    static void forward_mouse(const dispatcher& dispatch, void* host, void* value) {
        dispatch.at<void (*)(void*, const void*)>(dispatch.build_.input_mouse)(host, value);
    }

    static void forward_wheel(const dispatcher& dispatch, void* host, void* value) {
        dispatch.at<void (*)(void*, const void*)>(dispatch.build_.input_wheel)(host, value);
    }

    static void forward_key(const dispatcher& dispatch, void* host, void* value) {
        const auto& request = *static_cast<key_request*>(value);
        const int code = dispatch.at<int (*)(int)>(dispatch.build_.input_dom_code)(request.key);
        uint32_t dom_key = 0;
        int ignored = 0;
        const int flags = ((request.mods & 1) ? 2 : 0) | ((request.mods & 2) ? 4 : 0) |
            ((request.mods & 4) ? 8 : 0) | ((request.mods & 8) ? 128 : 0);
        dispatch.at<bool (*)(int, int, uint32_t*, int*)>(dispatch.build_.input_dom_key)(
            code, flags, &dom_key, &ignored);
        if (request.codepoint) {
            dom_key = (1u << 22) | request.codepoint;
        }
        int64_t time = 0;
        dispatch.at<void (*)(int64_t*)>(dispatch.build_.input_now)(&time);
        alignas(8) uint8_t ui_key[192]{};
        dispatch.at<void (*)(void*, int, int, int, int, uint32_t, const int64_t*, bool)>(
            dispatch.build_.input_ui_key)(ui_key, request.up ? 8 : 7, request.key, code, flags,
            dom_key, &time, request.character);
        alignas(8) uint8_t native[144]{};
        dispatch.at<void (*)(void*, const void*)>(dispatch.build_.input_native_key)(native, ui_key);
        if (request.character && request.codepoint > 0xffff) {
            auto* text = reinterpret_cast<char16_t*>(native + 106);
            const uint32_t scalar = request.codepoint - 0x10000;
            text[0] = static_cast<char16_t>(0xd800 + (scalar >> 10));
            text[1] = static_cast<char16_t>(0xdc00 + (scalar & 1023));
            auto* unmodified = reinterpret_cast<char16_t*>(native + 114);
            unmodified[0] = text[0];
            unmodified[1] = text[1];
        }
        dispatch.at<void (*)(void*, const void*)>(dispatch.build_.input_key)(host, native);
        dispatch.at<void (*)(void*)>(dispatch.build_.input_native_key_destroy)(native);
        dispatch.at<void (*)(void*)>(dispatch.build_.input_ui_key_destroy)(ui_key);
    }

    static DWORD dispatch_on_ui(void* data) {
        auto& request = *static_cast<dispatch_request*>(data);
        const auto& dispatch = *request.dispatch;
        void* host = dispatch.at<void* (*)(int, int)>(dispatch.build_.input_host)(
            request.destination->sink.client, request.destination->sink.routing);
        if (!host) {
            return ERROR_NOT_FOUND;
        }
        const auto* actual =
            dispatch.at<const sink_id* (*)(void*)>(dispatch.build_.input_host_sink)(host);
        if (actual->client != request.destination->sink.client ||
            actual->routing != request.destination->sink.routing) {
            return ERROR_NOT_FOUND;
        }
        request.function(dispatch, host, request.argument);
        return 0;
    }

    template <class T>
    T at(uint32_t rva) const {
        return reinterpret_cast<T>(module_.base + rva);
    }

    void initialize(detail::event& event, uint32_t vtable, int type, int minimum, int maximum,
        int modifiers) const {
        event.vtable = module_.base + vtable;
        event.type = type;
        event.minimum = minimum;
        event.maximum = maximum;
        event.modifiers = modifiers;
        at<void (*)(int64_t*)>(build_.input_now)(&event.timestamp);
    }

    DWORD on_ui(const target& target, void (*function)(const dispatcher&, void*, void*),
        void* argument) const {
        dispatch_request value{this, &target, function, argument};

        return chrome::bridge{*build_.image}.on_ui(dispatch_on_ui, &value);
    }

    const blink::contract& build_;
    mem::module_info module_;
};

class pointer {
public:
    pointer()
        : random_(static_cast<uint32_t>(GetTickCount64()) ^ GetCurrentThreadId() ^ 0x8f3a9b17) {}

    uint32_t random(uint32_t limit) {
        random_ ^= random_ << 13;
        random_ ^= random_ >> 17;
        random_ ^= random_ << 5;
        return limit ? random_ % limit : 0;
    }

    float variation(float amount) {
        return (static_cast<float>(random(10001)) / 5000 - 1) * amount;
    }

    void point(const target& destination, float& x, float& y) {
        x = destination.bounds.x + destination.bounds.width * (0.5f + variation(0.17f));
        y = destination.bounds.y + destination.bounds.height * (0.5f + variation(0.17f));
    }

    void position(const target& destination, float& x, float& y) const {
        x = screen_x_ - destination.screen_x;
        y = screen_y_ - destination.screen_y;
    }

    DWORD move(const dispatcher& dispatch, const target& destination, float x, float y,
        int modifiers, int button, ULONGLONG deadline, HANDLE cancel = nullptr, DWORD duration = 0,
        DWORD (*validate)(void*) = nullptr, void* validation = nullptr) {
        float start_x = known_ ? screen_x_ - destination.screen_x : 8,
              start_y = known_ ? screen_y_ - destination.screen_y : 8;
        const float dx = x - start_x;
        const float dy = y - start_y;
        float distance = dx * dx + dy * dy;
        if (distance > 0) {
            float estimate = distance > 1 ? distance : 1;
            for (int i = 0; i < 20; ++i) {
                estimate = (estimate + distance / estimate) * 0.5f;
            }
            distance = estimate;
        }
        if (!duration) {
            duration = static_cast<DWORD>(100 + distance * 0.55f) + random(90);
        }
        if (duration > 2200) {
            duration = 2200;
        }
        if (duration < 60) {
            duration = 60;
        }
        const float bend = variation(distance * 0.13f < 45 ? distance * 0.13f : 45);
        const float nx = distance > 0 ? -dy / distance : 0;
        const float ny = distance > 0 ? dx / distance : 0;
        const float a_x = start_x + dx * 0.30f + nx * bend;
        const float a_y = start_y + dy * 0.30f + ny * bend;
        const float b_x = start_x + dx * 0.72f + nx * bend * 0.55f,
                    b_y = start_y + dy * 0.72f + ny * bend * 0.55f;
        const ULONGLONG began = GetTickCount64();
        float last_x = start_x;
        float last_y = start_y;
        for (;;) {
            if (GetTickCount64() >= deadline) {
                return ERROR_TIMEOUT;
            }
            if (cancel && WaitForSingleObject(cancel, 0) == WAIT_OBJECT_0) {
                return ERROR_CANCELLED;
            }
            if (validate) {
                const DWORD status = validate(validation);
                if (status) {
                    return status;
                }
            }
            float t1 = static_cast<float>(GetTickCount64() - began) / duration;
            if (t1 > 1) {
                t1 = 1;
            }
            const float s = t1 * t1 * t1 * (10 + t1 * (-15 + 6 * t1));
            const float u = 1 - s;
            const float px =
                u * u * u * start_x + 3 * u * u * s * a_x + 3 * u * s * s * b_x + s * s * s * x;
            const float py =
                u * u * u * start_y + 3 * u * u * s * a_y + 3 * u * s * s * b_y + s * s * s * y;
            const DWORD status = dispatch.mouse(destination, 2, px, py, modifiers, button, 0,
                static_cast<int>(px - last_x), static_cast<int>(py - last_y));
            if (status) {
                return status;
            }
            known_ = true;
            screen_x_ = destination.screen_x + px;
            screen_y_ = destination.screen_y + py;
            last_x = px;
            last_y = py;
            if (t1 == 1) {
                return 0;
            }
            Sleep(12 + random(8));
        }
    }

private:
    uint32_t random_;
    bool known_ = false;
    float screen_x_ = 0;
    float screen_y_ = 0;
};
}
